// Termination of content (owner decisions 2026-11-13, "What this asks of
// GUI.Forms", item 2): cooperative cancel of a content operation; close,
// replacement, departure from the window and destruction never join a hung
// content thread: a bounded wait, then a kill on a ManagedThread (the
// default, content_execution.hpp) or abandonment on a GUI.Forms thread.

#include "gui_forms/content/frame_sink/content_frame_sink.hpp"
#include "gui_forms/content/operation/content_operation.hpp"
#include "gui_forms/content/types/content_types.hpp"
#include "gui_forms/drawing_c_api.h"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/content_surface.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/window/window.hpp"
#include "gui_forms/allocation/library_memory/library_containers.hpp"
#include "gui_forms/allocation/library_memory/library_memory.hpp"
#include "gui_forms/detail/process_static.hpp"
#include "src/core/allocation/process_scope/process_lock.hpp"
#include "src/core/content/channel/content_channel.hpp"
#include "src/core/content/execution/library_thread_key.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <future>
#include <iostream>
#include <memory>
#include <stxlib/managed_thread.hpp>
#include <stxlib/stop_token.hpp>
#include <stxlib/threads.hpp>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace gui_forms;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// One 8 by 8 frame, published by the programs below.
ContentPublishResult publish_square(ContentFrameSink& sink, std::uint8_t value) {
    std::vector<std::byte> pixels(8U * 8U * 4U, static_cast<std::byte>(value));
    ContentFrame frame;
    frame.width = 8U;
    frame.height = 8U;
    frame.row_bytes = 32U;
    frame.opaque = true;
    frame.pixels = std::span<const std::byte>(pixels.data(), pixels.size());
    const ContentPublishResult result = sink.publish(frame);
    return result;
}

// Publishes a frame per request and honours the stop.
class CooperativeProgram final : public ContentProgram {
public:
    explicit CooperativeProgram(std::shared_ptr<std::atomic<bool>> saw_stop) : saw_stop_(std::move(saw_stop)) {}
    void run(ContentContext& context) override {
        std::uint64_t seen = 0U;
        std::uint8_t shade = 0U;
        while (!context.stop_requested()) {
            static_cast<void>(publish_square(context.sink(), shade));
            ++shade;
            const ContentRequest request = context.wait_for_request(seen, std::chrono::milliseconds(20));
            seen = request.generation;
        }
        (*saw_stop_).store(true);
    }

private:
    std::shared_ptr<std::atomic<bool>> saw_stop_;
};

// What a hung program waits on: released only by the test, at the end.
struct HangLatch final {
    std::mutex mutex;
    std::condition_variable changed;
    bool released{};
    std::promise<void> destroyed;

    void release() {
        {
            const std::scoped_lock lock(mutex);
            released = true;
        }
        changed.notify_all();
    }
};

// Publishes one frame, then ignores the stop until the latch is released;
// publishes once more after that (which must find the channel revoked). On
// a GUI.Forms thread (the library's key), so a stop abandons it: the latch
// is a host condition variable, which a ManagedThread's kill would leave
// inconsistent.
class HungProgram final : public ContentProgram {
public:
    HungProgram(std::shared_ptr<HangLatch> latch, std::shared_ptr<ContentPublishResult> late)
        : latch_(std::move(latch)), late_(std::move(late)) {}
    ~HungProgram() override { (*latch_).destroyed.set_value(); }
    ContentExecution execution() const override {
        const ContentExecution result = gui_forms::detail::library_thread();
        return result;
    }
    // The library's key itself (library_thread_key.hpp): the value alone
    // would not be honored.
    const gui_forms::detail::LibraryThreadKey* library_thread_key() const noexcept override {
        return &gui_forms::detail::library_key();
    }
    void run(ContentContext& context) override {
        static_cast<void>(publish_square(context.sink(), 0x40U));
        std::unique_lock<std::mutex> lock((*latch_).mutex);
        while (!(*latch_).released) (*latch_).changed.wait(lock);
        lock.unlock();
        *late_ = publish_square(context.sink(), 0x80U);
    }

private:
    std::shared_ptr<HangLatch> latch_;
    std::shared_ptr<ContentPublishResult> late_;
};

// How a program on a ManagedThread hangs once it published its first frame,
// never looking at its stop again: each is a way user code stays out of
// reach of a cooperative stop.
enum class Hang : std::uint8_t {
    // Computes, outside every safe point, until the test releases it.
    spin,
    // Sleeps in an STXlib sleep for ever (a safe point).
    sleep,
    // Waits on an STXlib condition that is never signalled (a safe point).
    wait,
};

constexpr Hang every_hang[] = {Hang::spin, Hang::sleep, Hang::wait};

// Whether a kill reaches the run while it hangs this way. Safe points only
// (stxlib/managed_thread.hpp): a spin is never cut. It is abandoned at once
// (the owner is let go and reports killed, stxlib::ManagedThreadState::
// abandoned_unsafe), and its root reclaims it once it reaches a safe point.
bool reclaimed_at_once(Hang hang) { return hang != Hang::spin; }

// A fault is taken by the run's own handler, unless a sanitizer's comes
// first and ends the process.
#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
#define GF_TEST_SANITIZER_TAKES_FAULTS 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define GF_TEST_SANITIZER_TAKES_FAULTS 1
#endif

const char* hang_name(Hang hang) {
    switch (hang) {
    case Hang::spin: return "spin";
    case Hang::sleep: return "sleep";
    case Hang::wait: return "wait";
    }
    return "unknown";
}

// What the test sees of a managed program: it started hanging, and whether
// its destructor ran (it must not, after a kill).
struct ManagedWitness final {
    std::atomic<bool> hanging{false};
    std::atomic<bool> destroyed{false};
    // Ends a spin: the run goes on to a safe point, where it is taken.
    std::atomic<bool> released{false};
};

bool never(const void*) noexcept { return false; }

class ManagedHungProgram final : public ContentProgram {
public:
    ManagedHungProgram(Hang hang, std::shared_ptr<ManagedWitness> witness, ContentBudget budget = ContentBudget{})
        : hang_(hang), witness_(std::move(witness)), budget_(budget) {}
    ~ManagedHungProgram() override { (*witness_).destroyed.store(true); }
    ContentExecution execution() const override {
        const ContentExecution result = ContentExecution::managed_thread(budget_);
        return result;
    }
    void run(ContentContext& context) override {
        static_cast<void>(publish_square(context.sink(), 0x40U));
        (*witness_).hanging.store(true);
        if (hang_ == Hang::wait) {
            stxlib::Mutex mutex;
            stxlib::ConditionVariable never_signalled;
            stxlib::ScopedLock lock(mutex);
            never_signalled.wait(lock, &never, nullptr);
        }
        volatile std::uint64_t counter = 0U;
        if (hang_ == Hang::spin) {
            while (!(*witness_).released.load(std::memory_order_acquire)) counter = counter + 1U;
        }
        for (;;) stxlib::sleep_for(stxlib::Duration::milliseconds(1000));
    }

private:
    Hang hang_;
    std::shared_ptr<ManagedWitness> witness_;
    ContentBudget budget_;
};

// Faults once it published its first frame.
class CrashingProgram final : public ContentProgram {
public:
    void run(ContentContext& context) override {
        static_cast<void>(publish_square(context.sink(), 0x20U));
        volatile int* nowhere = nullptr;
        *nowhere = 1;
    }
};

// Polls (bounded) until the program's run is in `state`.
template <typename Owner>
bool wait_managed_state(const Owner& owner, const stxlib::ManagedThreadState state) {
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < deadline) {
        if (owner.managed_diagnostics().state == state) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

// Polls (bounded) until the program is reclaimed: its diagnostics say
// killed.
template <typename Owner>
bool wait_reclaimed(const Owner& owner) {
    return wait_managed_state(owner, stxlib::ManagedThreadState::killed);
}

// A spin is abandoned, not cut; released, it reaches a safe point and is
// reclaimed there.
template <typename Owner>
bool release_spin(const Owner& owner, ManagedWitness& witness) {
    const bool abandoned = wait_managed_state(owner, stxlib::ManagedThreadState::abandoned_unsafe);
    witness.released.store(true, std::memory_order_release);
    return abandoned;
}

bool wait_hanging(const ManagedWitness& witness) {
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!witness.hanging.load() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return witness.hanging.load();
}

class ThrowingProgram final : public ContentProgram {
public:
    void run(ContentContext&) override { throw std::runtime_error("renderer lost its device"); }
};

// Releases a hung program and waits (bounded) for it to be destroyed on its
// own thread, then for the abandoned count to fall back.
void release_and_wait(HangLatch& latch, std::uint64_t abandoned_before) {
    std::future<void> destroyed = latch.destroyed.get_future();
    latch.release();
    require(destroyed.wait_for(std::chrono::seconds(10)) == std::future_status::ready,
            "the released program is destroyed on its own thread");
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (abandoned_content_workers() > abandoned_before && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::yield();
    }
    require(abandoned_content_workers() == abandoned_before, "the abandoned thread leaves the count when it ends");
}

struct Fixture final {
    std::shared_ptr<Panel> root;
    std::shared_ptr<ContentSurface> surface;
    std::unique_ptr<Window> window;
};

Fixture make_fixture(const char* id) {
    Fixture fixture;
    fixture.root = make_control<Panel>(StableId(std::string(id) + ".root"));
    fixture.surface = make_control<ContentSurface>(StableId(std::string(id) + ".surface"));
    (*fixture.surface).set_requested_bounds({0.0, 0.0, 120.0, 80.0});
    (*fixture.root).add_child(fixture.surface);
    fixture.window = std::make_unique<Window>(fixture.root, Size{200.0, 120.0});
    (*fixture.window).perform_layout();
    return fixture;
}

// Drains posted work and checks the surface until it reaches `wanted` or
// five seconds pass.
bool settle(Fixture& fixture, ContentSurfaceStatus wanted) {
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline) {
        static_cast<void>((*fixture.window).drain_posted_work());
        (*fixture.surface).check_watchdog(FrameClock::now());
        if ((*fixture.surface).status() == wanted) return true;
        std::this_thread::yield();
    }
    return false;
}

void worker_honours_a_cooperative_stop() {
    std::shared_ptr<ContentSurface> surface = make_control<ContentSurface>(StableId("termination.worker"));
    std::shared_ptr<std::atomic<bool>> saw_stop = std::make_shared<std::atomic<bool>>(false);
    ContentWorker worker(std::make_unique<CooperativeProgram>(saw_stop), (*surface).open_content(true));
    require(worker.state() == ContentWorkerState::running, "a new worker runs");
    require(worker.stop(std::chrono::seconds(5)) == ContentWorkerState::finished, "a cooperative program finishes");
    require((*saw_stop).load(), "the program saw the stop through its context");
    require(worker.stop(std::chrono::seconds(5)) == ContentWorkerState::finished, "stop is idempotent");
}

// The class: a program on a ManagedThread that ignores its stop is killed
// within the bounded wait, however it hangs (computing, asleep in an
// STXlib sleep, blocked in an STXlib wait), and reclaimed: its channel is
// revoked, its destructor does not run, no GUI.Forms thread is abandoned,
// and its arena comes back whole. A spin is reclaimed only once it reaches
// a safe point.
void worker_kills_a_hung_program() {
    for (const Hang hang : every_hang) {
        std::shared_ptr<ContentSurface> surface = make_control<ContentSurface>(StableId("termination.killed"));
        ContentFrameSink sink = (*surface).open_content(true);
        std::shared_ptr<ManagedWitness> witness = std::make_shared<ManagedWitness>();
        const std::uint64_t before = abandoned_content_workers();
        ContentWorker worker(std::make_unique<ManagedHungProgram>(hang, witness), sink);
        require(wait_hanging(*witness), hang_name(hang));
        const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
        require(worker.stop(std::chrono::milliseconds(50)) == ContentWorkerState::killed,
                "a managed program that ignores the stop is killed after the bounded wait");
        require(std::chrono::steady_clock::now() - started < std::chrono::seconds(3), "the stop waited a bounded time");
        require(sink.revoked(), "the kill revokes the channel");
        require(abandoned_content_workers() == before, "nothing is abandoned");
        require(!(*witness).destroyed.load(), "a killed program's destructor does not run");
        if (!reclaimed_at_once(hang)) require(release_spin(worker, *witness), "a spin is abandoned, not cut");
        require(wait_reclaimed(worker), "the run is reclaimed");
        const stxlib::ManagedThreadDiagnostics seen = worker.managed_diagnostics();
        require(seen.state == stxlib::ManagedThreadState::killed &&
                    seen.reason == stxlib::ManagedThreadReason::condemned,
                "the diagnostics say killed, by the stop");
        require(seen.arena_bytes_in_use == 0U && seen.arena_bytes_committed == 0U, "the arena came back whole");
        require(worker.stop(std::chrono::seconds(5)) == ContentWorkerState::killed, "stop is idempotent");
    }
}

// The class: what a killed run lent its frames is given back by ownership,
// never by frames a kill skips: once the worker, the surface and the
// consumer's sink are gone, the channel (and the LiveSurface and buffers it
// holds) is destroyed, for every way a run hangs. A count held in the run's
// frames kept it for the process's life. The control: while the consumer's
// sink is held after the kill, the channel is alive (the observation sees a
// held channel).
void a_killed_program_gives_back_its_channel() {
    for (const Hang hang : every_hang) {
        std::weak_ptr<detail::ContentChannel> watched{};
        {
            std::shared_ptr<ContentSurface> surface = make_control<ContentSurface>(StableId("termination.gives-back"));
            ContentFrameSink sink = (*surface).open_content(true);
            watched = detail::ContentSinkAccess::channel(sink);
            std::shared_ptr<ManagedWitness> witness = std::make_shared<ManagedWitness>();
            {
                ContentWorker worker(std::make_unique<ManagedHungProgram>(hang, witness), sink);
                require(wait_hanging(*witness), hang_name(hang));
                require(worker.stop(std::chrono::milliseconds(50)) == ContentWorkerState::killed,
                        "the hung program is killed");
                if (!reclaimed_at_once(hang)) require(release_spin(worker, *witness), "a spin is abandoned, not cut");
                require(wait_reclaimed(worker), "the run is reclaimed");
            }
            surface.reset();
            require(!watched.expired(), "the control: a held sink keeps its channel");
        }
        require(watched.expired(), "a killed program's channel is destroyed once its holders are gone");
    }
}

// The same class through the budgets: a hung program is killed by its
// deadline and by a missed heartbeat, without a stop. It hangs in an STXlib
// sleep, a safe point that never beats, so the budget's kill takes it (a
// spin outside every safe point is abandoned instead, worker_kills_a_hung_
// program's spin case).
void budgets_kill_a_hung_program() {
    ContentBudget deadline{};
    deadline.deadline = std::chrono::milliseconds(100);
    ContentBudget heartbeat{};
    heartbeat.heartbeat = std::chrono::milliseconds(100);
    const ContentBudget budgets[] = {deadline, heartbeat};
    const stxlib::ManagedThreadReason reasons[] = {stxlib::ManagedThreadReason::deadline,
                                                   stxlib::ManagedThreadReason::heartbeat_missed};
    for (std::size_t index = 0U; index < 2U; ++index) {
        Fixture fixture = make_fixture("termination.budget");
        ContentSurface& surface = *fixture.surface;
        std::shared_ptr<ManagedWitness> witness = std::make_shared<ManagedWitness>();
        surface.start_program(std::make_unique<ManagedHungProgram>(Hang::sleep, witness, budgets[index]), true);
        require(settle(fixture, ContentSurfaceStatus::killed), "a program past its budget is killed");
        require(wait_reclaimed(surface), "and reclaimed");
        require(surface.managed_diagnostics().reason == reasons[index], "the diagnostics name the budget");
        require(surface.live_surface() && (*surface.live_surface()).snapshot().has_frame,
                "the last good frame stays, veiled");
    }
}

#if !defined(__EMSCRIPTEN__) && !defined(GF_TEST_SANITIZER_TAKES_FAULTS)
// A fault in a program stays in its run: the surface reports crashed with
// the fault, and the process goes on. A fault is no safe point: the run is
// abandoned (stxlib::ManagedThreadState::crashed_abandoned), never
// reclaimed.
void surface_reports_a_crashed_program() {
    Fixture fixture = make_fixture("termination.crashed");
    ContentSurface& surface = *fixture.surface;
    surface.start_program(std::make_unique<CrashingProgram>(), false);
    require(settle(fixture, ContentSurfaceStatus::crashed), "a program that faults crashes, alone");
    require(!surface.failure().empty(), "the failure names the fault");
    require(wait_managed_state(surface, stxlib::ManagedThreadState::crashed_abandoned), "the crashed run is abandoned");
    require(surface.managed_diagnostics().crash_code != 0, "the diagnostics carry the host's code");
    require(surface.status_caption(ContentSurfaceStatus::crashed) == "Failed", "the crashed caption");
}
#endif

void worker_abandons_a_hung_program() {
    std::shared_ptr<ContentSurface> surface = make_control<ContentSurface>(StableId("termination.hung"));
    ContentFrameSink sink = (*surface).open_content(true);
    std::shared_ptr<HangLatch> latch = std::make_shared<HangLatch>();
    std::shared_ptr<ContentPublishResult> late = std::make_shared<ContentPublishResult>(ContentPublishResult::published);
    const std::uint64_t before = abandoned_content_workers();
    {
        ContentWorker worker(std::make_unique<HungProgram>(latch, late), sink);
        const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
        require(worker.stop(std::chrono::milliseconds(50)) == ContentWorkerState::abandoned,
                "a program that ignores the stop is abandoned after the bounded wait");
        const std::chrono::steady_clock::duration waited = std::chrono::steady_clock::now() - started;
        require(waited < std::chrono::seconds(3), "the stop waited a bounded time");
        require(sink.revoked(), "abandoning revokes the channel");
        require(abandoned_content_workers() == before + 1U, "the abandoned thread is counted");
    }
    release_and_wait(*latch, before);
    require(*late == ContentPublishResult::revoked, "what the abandoned program publishes later reaches nothing");
}

void surface_terminates_a_cooperative_program() {
    Fixture fixture = make_fixture("termination.cooperative");
    ContentSurface& surface = *fixture.surface;
    std::shared_ptr<std::atomic<bool>> saw_stop = std::make_shared<std::atomic<bool>>(false);
    surface.start_program(std::make_unique<CooperativeProgram>(saw_stop), true);
    require(surface.program_running(), "the surface runs the program");
    require(settle(fixture, ContentSurfaceStatus::live), "the program's frames make the surface live");
    surface.terminate();
    require(settle(fixture, ContentSurfaceStatus::ended), "a terminated program that stops ends the surface");
    require(!surface.program_running() && (*saw_stop).load(), "the program stopped and was reaped");
    require(surface.live_surface() && (*surface.live_surface()).snapshot().has_frame,
            "the last frame stays after the end");
}

void surface_abandons_a_hung_program() {
    Fixture fixture = make_fixture("termination.abandon");
    ContentSurface& surface = *fixture.surface;
    surface.set_termination_grace(std::chrono::milliseconds(50));
    std::shared_ptr<HangLatch> latch = std::make_shared<HangLatch>();
    std::shared_ptr<ContentPublishResult> late = std::make_shared<ContentPublishResult>(ContentPublishResult::published);
    const std::uint64_t before = abandoned_content_workers();
    surface.start_program(std::make_unique<HungProgram>(latch, late), true);
    require(settle(fixture, ContentSurfaceStatus::live), "the hung program's first frame shows");
    const FrameTime asked = FrameClock::now();
    surface.terminate();
    require(surface.status() == ContentSurfaceStatus::terminating, "terminate returns at once, terminating");
    require(has_semantic_state(surface.semantic_descriptor().states, SemanticState::busy), "terminating is busy");
    surface.check_watchdog(asked);
    require(surface.status() == ContentSurfaceStatus::terminating, "within the grace it is still terminating");
    surface.check_watchdog(asked + std::chrono::seconds(1));
    require(surface.status() == ContentSurfaceStatus::abandoned, "past the grace the program is abandoned");
    require(!surface.program_running() && abandoned_content_workers() == before + 1U, "the thread was let go");
    require(surface.live_surface() && (*surface.live_surface()).snapshot().has_frame,
            "the last good frame stays, veiled");
    require(surface.status_caption(ContentSurfaceStatus::abandoned) == "Stopped", "the abandoned caption");
    release_and_wait(*latch, before);
    require(*late == ContentPublishResult::revoked, "the abandoned program's late frame is refused");
}

// The surface's own path of the class: terminate, then the grace, kills a
// managed program however it hangs.
void surface_kills_a_hung_program() {
    for (const Hang hang : every_hang) {
        Fixture fixture = make_fixture("termination.surface-kill");
        ContentSurface& surface = *fixture.surface;
        surface.set_termination_grace(std::chrono::milliseconds(50));
        std::shared_ptr<ManagedWitness> witness = std::make_shared<ManagedWitness>();
        const std::uint64_t before = abandoned_content_workers();
        surface.start_program(std::make_unique<ManagedHungProgram>(hang, witness), true);
        require(settle(fixture, ContentSurfaceStatus::live), hang_name(hang));
        require(wait_hanging(*witness), "the program hangs");
        const FrameTime asked = FrameClock::now();
        surface.terminate();
        require(surface.status() == ContentSurfaceStatus::terminating, "terminate returns at once, terminating");
        surface.check_watchdog(asked + std::chrono::seconds(1));
        require(surface.status() == ContentSurfaceStatus::killed, "past the grace the program is killed");
        require(!surface.program_running() && abandoned_content_workers() == before, "nothing was abandoned");
        require(surface.status_caption(ContentSurfaceStatus::killed) == "Stopped", "the killed caption");
        require(!(*witness).destroyed.load(), "the killed program's destructor does not run");
        if (!reclaimed_at_once(hang)) require(release_spin(surface, *witness), "a spin is abandoned, not cut");
        require(wait_reclaimed(surface), "the run is reclaimed");
    }
}

// And the departure path: closing the window kills a hung managed program
// within the grace, never joins it.
void closing_the_window_kills_a_hung_program() {
    for (const Hang hang : every_hang) {
        Fixture fixture = make_fixture("termination.close-kill");
        std::shared_ptr<ContentSurface> surface = fixture.surface;
        (*surface).set_termination_grace(std::chrono::milliseconds(50));
        std::shared_ptr<ManagedWitness> witness = std::make_shared<ManagedWitness>();
        const std::uint64_t before = abandoned_content_workers();
        (*surface).start_program(std::make_unique<ManagedHungProgram>(hang, witness), true);
        require(wait_hanging(*witness), hang_name(hang));
        const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
        fixture.window.reset();
        fixture.root.reset();
        fixture.surface.reset();
        surface.reset();
        require(std::chrono::steady_clock::now() - started < std::chrono::seconds(3),
                "closing the window waited only the bounded grace");
        require(abandoned_content_workers() == before, "the hung program was killed, not abandoned");
        require(!(*witness).destroyed.load(), "its destructor does not run");
        // A spin, let go with the window, is ended so its slot comes back.
        (*witness).released.store(true, std::memory_order_release);
    }
}

void surface_reports_a_failed_program() {
    Fixture fixture = make_fixture("termination.failed");
    ContentSurface& surface = *fixture.surface;
    surface.start_program(std::make_unique<ThrowingProgram>(), false);
    require(settle(fixture, ContentSurfaceStatus::failed), "a program that throws fails the surface");
    require(surface.failure() == "renderer lost its device", "the failure carries what it threw");
    require(!surface.program_running(), "the failed program is reaped");
}

void closing_the_window_never_joins_a_hung_program() {
    Fixture fixture = make_fixture("termination.close");
    std::shared_ptr<ContentSurface> surface = fixture.surface;
    (*surface).set_termination_grace(std::chrono::milliseconds(50));
    std::shared_ptr<HangLatch> latch = std::make_shared<HangLatch>();
    std::shared_ptr<ContentPublishResult> late = std::make_shared<ContentPublishResult>(ContentPublishResult::published);
    const std::uint64_t before = abandoned_content_workers();
    (*surface).start_program(std::make_unique<HungProgram>(latch, late), true);
    const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
    fixture.window.reset();
    fixture.root.reset();
    fixture.surface.reset();
    surface.reset();
    const std::chrono::steady_clock::duration waited = std::chrono::steady_clock::now() - started;
    require(waited < std::chrono::seconds(3), "closing the window waited only the bounded grace");
    require(abandoned_content_workers() == before + 1U, "the hung program was abandoned, not joined");
    release_and_wait(*latch, before);
}

void terminating_consumer_threads_revokes_at_once() {
    Fixture fixture = make_fixture("termination.raw");
    ContentSurface& surface = *fixture.surface;
    ContentFrameSink sink = surface.open_content(true);
    const stxlib::StopToken token = sink.stop_token();
    require(!token.stop_requested(), "no stop before terminate");
    surface.terminate();
    require(token.stop_requested() && sink.stop_requested(), "terminate fires the sink's stop token");
    require(sink.revoked(), "content on the consumer's threads is revoked at once");
    require(surface.status() == ContentSurfaceStatus::ended, "and the surface ends");
    surface.terminate();
    require(surface.status() == ContentSurfaceStatus::ended, "a second terminate changes nothing");
}

} // namespace

// The class: a structure that outlives the run filling it (a cache, a
// registry, a ProcessStatic). Each kind of process-scope call fills one on
// a ManagedThread with values whose own storage is separate (strings past
// the small-string size); the run is killed, its arena decommitted, and
// every one is read whole afterwards. A fill that took arena memory faults
// or reads garbage here.
struct ProcessTable final {
    stxlib::Mutex mutex;
    std::vector<std::string> values;
};

using HeldProcessTable = gui_forms::detail::ProcessStatic<std::vector<std::string>>;

ProcessTable& process_table() {
    static gui_forms::detail::ProcessStatic<ProcessTable> table{};
    return table.get();
}

std::vector<std::string>& built_on_the_run() {
    static HeldProcessTable held{};
    return held.get();
}

struct ProcessFills final {
    std::atomic<int> reached{0};
    std::shared_ptr<std::vector<std::string>> shared;
    gui_forms::ProcessVector<gui_forms::ProcessString> grown;
    void* raw{nullptr};
};

std::string long_value(const int index) {
    std::string value(96U, static_cast<char>('a' + index % 26));
    return value;
}

void fills_process_structures(const stxlib::StopSignal& stop, void* const context) noexcept {
    static_cast<void>(stop);
    ProcessFills& fills = *static_cast<ProcessFills*>(context);
    try {
        {
            ProcessTable& table = process_table();
            const gui_forms::detail::ProcessLock lock(table.mutex);
            for (int index = 0; index < 64; ++index) table.values.push_back(long_value(index));
        }
        {
            std::vector<std::string>& first = built_on_the_run();
            const gui_forms::detail::ProcessMemoryScope scope;
            first.push_back(long_value(1));
        }
        fills.shared = gui_forms::detail::make_process_shared<std::vector<std::string>>(32U, long_value(2));
        for (int index = 0; index < 64; ++index) {
            const std::string value = long_value(index);
            gui_forms::ProcessString kept(value.size(), 'x');
            fills.grown.push_back(kept);
        }
        fills.raw = gui_forms::detail::library_allocate(4096U, 16U, gui_forms::detail::MemoryScope::process);
        if (fills.raw != nullptr) static_cast<void>(std::memset(fills.raw, 0x5a, 4096U));
    } catch (...) {
        return;
    }
    fills.reached.store(1, std::memory_order_release);
    // At a safe point (Safe points only, stxlib/managed_thread.hpp): a
    // spin outside one is abandoned, never reclaimed, and the reclaim is
    // what this test reads after.
    for (;;) static_cast<void>(stxlib::ManagedThread::stop_point());
}

// The class: what a process-wide handle names is the process's. A GUI.Drawing
// object a run makes through the C ABI may be worked on from another thread
// (the serialized handoff) when the run is killed, so neither it nor what
// its operations grow may be the run's arena. The run makes a bitmap and
// draws into it: its arena does not grow. The control: a block the run
// allocates outside a process scope does grow it. After the kill the handle
// is stale, as before. The run is a ContentWorker's, the runner that keeps
// the run's one record and lets it go at the kill (content_run.hpp: a run
// has one record, its runner's; gui_forms 49461224b: the handle still goes
// stale with its run).
struct DrawingRun final {
    std::atomic<int> step{0};
    std::atomic<int> go{0};
    gd_api_v0 api{};
    gd_handle bitmap{};
    void* kept{nullptr};
};

void wait_go(const DrawingRun& run, const int wanted) noexcept {
    while (run.go.load(std::memory_order_acquire) < wanted) {
        static_cast<void>(stxlib::ManagedThread::stop_point());
        stxlib::sleep_for(stxlib::Duration::milliseconds(1));
    }
}

// Makes its drawing objects on cue, then its own block, then ignores its
// stop at safe points until it is killed.
class DrawingProgram final : public ContentProgram {
public:
    explicit DrawingProgram(DrawingRun& run) : run_(&run) {}
    ContentExecution execution() const override {
        const ContentExecution result = ContentExecution::managed_thread(ContentBudget{});
        return result;
    }
    void run(ContentContext& context) override {
        static_cast<void>(context);
        DrawingRun& run = *run_;
        run.step.store(1, std::memory_order_release);
        wait_go(run, 1);
        if (run.api.bitmap_create(256U, 256U, GD_PIXEL_BGRA32_PREMULTIPLIED, &run.bitmap) == GD_OK) {
            static_cast<void>(run.api.bitmap_set_pixel(run.bitmap, 3U, 4U, gd_color{0xff336699U, 0U}));
        }
        run.step.store(2, std::memory_order_release);
        wait_go(run, 2);
        run.kept = gui_forms::detail::library_allocate(65536U, 16U, gui_forms::detail::MemoryScope::run);
        run.step.store(3, std::memory_order_release);
        for (;;) static_cast<void>(stxlib::ManagedThread::stop_point());
    }

private:
    DrawingRun* run_;
};

bool wait_step(const DrawingRun& run, const int wanted) {
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (run.step.load(std::memory_order_acquire) < wanted) {
        if (std::chrono::steady_clock::now() >= deadline) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

void drawing_objects_are_never_the_runs() {
    DrawingRun run;
    run.api.struct_size = sizeof(gd_api_v0);
    require(gd_get_api_v0(GD_ABI_VERSION_1_0, &run.api) == GD_OK, "the drawing table");
    std::shared_ptr<ContentSurface> surface = make_control<ContentSurface>(StableId("termination.drawing"));
    ContentFrameSink sink = (*surface).open_content(true);
    ContentWorker worker(std::make_unique<DrawingProgram>(run), sink);
    require(wait_step(run, 1), "the drawing run is ready");
    const std::uint64_t before = worker.managed_diagnostics().arena_bytes_in_use;
    run.go.store(1, std::memory_order_release);
    require(wait_step(run, 2), "the drawing run made its bitmap");
    const std::uint64_t made = worker.managed_diagnostics().arena_bytes_in_use;
    require(run.bitmap.slot != 0U, "the bitmap was made");
    require(made == before, "nothing of a drawing object a run makes is in its arena");
    run.go.store(2, std::memory_order_release);
    require(wait_step(run, 3), "the drawing run made its own block");
    require(worker.managed_diagnostics().arena_bytes_in_use > made,
            "the control: the run's own block is in its arena");
    require(worker.stop(std::chrono::milliseconds(50)) == ContentWorkerState::killed,
            "the drawing run, ignoring its stop, is killed");
    require(wait_reclaimed(worker), "the drawing run is reclaimed");
    std::uint32_t state = 0U;
    require(run.api.object_state(run.bitmap, &state) == GD_ERROR_STALE_HANDLE, "the killed run's handle is stale");
}

void process_structures_outlive_a_killed_run() {
    ProcessFills fills;
    stxlib::ManagedThread thread;
    require(thread.start(&fills_process_structures, &fills, stxlib::ManagedThreadBudget{}).succeeded(),
            "the filling run starts");
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (fills.reached.load(std::memory_order_acquire) == 0) {
        require(std::chrono::steady_clock::now() < deadline, "the run fills its structures");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    thread.condemn();
    while (!thread.reclaimed()) {
        require(std::chrono::steady_clock::now() < deadline + std::chrono::seconds(5), "the run is reclaimed");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ProcessTable& table = process_table();
    {
        const gui_forms::detail::ProcessLock lock(table.mutex);
        require(table.values.size() == 64U, "the locked table keeps its values");
        for (int index = 0; index < 64; ++index) {
            require(table.values[static_cast<std::size_t>(index)] == long_value(index), "a locked value reads whole");
        }
    }
    require(built_on_the_run().size() == 1U && built_on_the_run()[0] == long_value(1),
            "a ProcessStatic built on the run reads whole");
    require(fills.shared && (*fills.shared).size() == 32U && (*fills.shared)[31] == long_value(2),
            "a process shared object reads whole");
    require(fills.grown.size() == 64U && fills.grown[63].size() == 96U, "a process container reads whole");
    require(fills.raw != nullptr && static_cast<unsigned char*>(fills.raw)[4095] == 0x5aU,
            "a process block reads whole");
    gui_forms::detail::library_release(fills.raw);
}

int main() {
    try {
        process_structures_outlive_a_killed_run();
        drawing_objects_are_never_the_runs();
        worker_honours_a_cooperative_stop();
        worker_kills_a_hung_program();
        a_killed_program_gives_back_its_channel();
        worker_abandons_a_hung_program();
        budgets_kill_a_hung_program();
        surface_terminates_a_cooperative_program();
        surface_kills_a_hung_program();
        surface_abandons_a_hung_program();
        surface_reports_a_failed_program();
#if !defined(__EMSCRIPTEN__) && !defined(GF_TEST_SANITIZER_TAKES_FAULTS)
        surface_reports_a_crashed_program();
#endif
        closing_the_window_kills_a_hung_program();
        closing_the_window_never_joins_a_hung_program();
        terminating_consumer_threads_revokes_at_once();
    } catch (const std::exception& error) {
        std::cerr << "content termination tests failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "content termination tests passed\n";
    return 0;
}
