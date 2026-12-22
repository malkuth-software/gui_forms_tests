// A killed sub-surface domain leaves nothing registered on live objects
// (HandleRegistry::abandon_domain). A ManagedThread run takes a domain,
// as a sub-surface's thread does, and registers what a client can: a
// subscription on an object of its own, a subscription attempt on the UI
// thread's object, and a callback posted to the UI thread's object. The run
// is killed and its domain abandoned. The class: whatever the dead domain
// registered outside itself must never call into the reclaimed run. Its
// posted callback is dropped from the UI thread's queue, unrun and
// unreleased; a subscription outside the domain was never admitted
// (find_component's domain rule), so none is left to revoke; the UI's
// object lives on and is released as any other.
//
// The GUI.Drawing handles (gui_forms/drawing_c_api.h) of a killed
// sub-surface or content program end with its run: every use answers
// GD_ERROR_STALE_HANDLE, while those of a run that ended by itself stay
// valid. The run's owner marks them (SubSurfaceThread, ContentWorker).
#include "gui_forms/c/gf_abi.h"
#include "gui_forms/content/execution/content_execution.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/drawing_c_api.h"
#include "gui_forms/live_surface/surface/live_surface.hpp"
#include "gui_forms/surface_root/sub_surface/sub_surface.hpp"
#include "gui_forms/theme/theme/theme.hpp"

#include "src/abi/stable/registry/abi_registry.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <stxlib/managed_thread.hpp>
#include <stxlib/stop_token.hpp>
#include <stxlib/threads.hpp>
#include <thread>

namespace {

using gui_forms::abi1::registry;
using gui_forms::abi1::ThreadDomain;

void require(const bool condition, const char* const message) {
    if (!condition) throw std::runtime_error(message);
}

void require_ok(const gf_status status, const std::string_view call) {
    if (status != GF_STATUS_OK) {
        throw std::runtime_error(std::string(call) + " failed with status " + std::to_string(status));
    }
}

gf_utf8_view text_view(const std::string_view text) {
    gf_utf8_view view{};
    view.data = text.data();
    view.size = text.size();
    return view;
}

struct Tables final {
    gf_objects_table objects{};
    gf_events_table events{};
    gf_dispatch_table dispatch{};
};

// Waits on a run that other code lets go of or reclaims.
constexpr std::chrono::seconds longest_wait{10};

// What the dead run's callbacks did: none of it may happen after the kill.
// Process memory (the test's), so the counts stay readable.
struct Calls final {
    std::atomic<int> invoked{0};
    std::atomic<int> released{0};
};

void GF_CALL count_invoke(void* const context, gf_event* const event) {
    static_cast<void>(event);
    Calls& calls = *static_cast<Calls*>(context);
    calls.invoked.fetch_add(1, std::memory_order_acq_rel);
}

void GF_CALL count_release(void* const context) {
    Calls& calls = *static_cast<Calls*>(context);
    calls.released.fetch_add(1, std::memory_order_acq_rel);
}

gf_callback counting(Calls& calls) {
    gf_callback callback{};
    callback.struct_size = sizeof(gf_callback);
    callback.invoke = &count_invoke;
    callback.release = &count_release;
    callback.context = &calls;
    return callback;
}

struct Doomed final {
    const Tables* tables = nullptr;
    gf_object ui_target = 0U;
    Calls posted;
    Calls own_subscription;
    Calls outside_subscription;
    std::uint32_t domain = 0U;
    gf_status own_create = GF_STATUS_INTERNAL;
    gf_status own_subscribe = GF_STATUS_INTERNAL;
    gf_status outside_subscribe = GF_STATUS_INTERNAL;
    gf_status post = GF_STATUS_INTERNAL;
    std::atomic<int> reached{0};
};

// The run: a domain of its own, its registrations, then a wait at a safe
// point until killed.
void registers_then_hangs(const stxlib::StopSignal& stop, void* const context) noexcept {
    static_cast<void>(stop);
    Doomed& doomed = *static_cast<Doomed*>(context);
    const Tables& tables = *doomed.tables;
    try {
        doomed.domain = registry().begin_domain().value;
    } catch (...) {
        return;
    }
    gf_object own = 0U;
    doomed.own_create = tables.objects.create(text_view("Button"), text_view("abandoned.own"), &own);
    gf_subscription own_subscription = 0U;
    const gf_callback own_callback = counting(doomed.own_subscription);
    doomed.own_subscribe = tables.events.subscribe(own, text_view("click"), &own_callback, &own_subscription);
    gf_subscription outside_subscription = 0U;
    const gf_callback outside_callback = counting(doomed.outside_subscription);
    doomed.outside_subscribe =
        tables.events.subscribe(doomed.ui_target, text_view("click"), &outside_callback, &outside_subscription);
    const gf_callback posted_callback = counting(doomed.posted);
    doomed.post = tables.dispatch.begin_invoke(doomed.ui_target, &posted_callback);
    doomed.reached.store(1, std::memory_order_release);
    // At a safe point (Safe points only, stxlib/managed_thread.hpp): a
    // spin outside one is abandoned, never reclaimed, and the reclaim is
    // what this test reads after.
    for (;;) static_cast<void>(stxlib::ManagedThread::stop_point());
}

void a_killed_domain_leaves_nothing_on_live_objects() {
    Tables tables;
    tables.objects.struct_size = sizeof(gf_objects_table);
    tables.events.struct_size = sizeof(gf_events_table);
    tables.dispatch.struct_size = sizeof(gf_dispatch_table);
    require_ok(gf_abi_get_table(GF_TABLE_OBJECTS, GF_ABI_MAJOR, GF_ABI_MINOR, &tables.objects, sizeof(tables.objects)),
               "objects table");
    require_ok(gf_abi_get_table(GF_TABLE_EVENTS, GF_ABI_MAJOR, GF_ABI_MINOR, &tables.events, sizeof(tables.events)),
               "events table");
    require_ok(gf_abi_get_table(GF_TABLE_DISPATCH, GF_ABI_MAJOR, GF_ABI_MINOR, &tables.dispatch,
                                sizeof(tables.dispatch)),
               "dispatch table");
    Doomed doomed;
    doomed.tables = &tables;
    require_ok(tables.objects.create(text_view("Button"), text_view("abandoned.ui"), &doomed.ui_target),
               "create the UI thread's object");
    stxlib::ManagedThread thread;
    require(thread.start(&registers_then_hangs, &doomed, stxlib::ManagedThreadBudget{}).succeeded(),
            "the registering run starts");
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (doomed.reached.load(std::memory_order_acquire) == 0) {
        require(std::chrono::steady_clock::now() < deadline, "the run registers");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    require(doomed.domain != 0U, "the run takes a domain");
    require(doomed.own_create == GF_STATUS_OK, "the run creates an object of its own");
    require(doomed.own_subscribe == GF_STATUS_OK, "the run subscribes to its own object");
    require(doomed.outside_subscribe == GF_STATUS_WRONG_THREAD,
            "a subscription on another domain's object is never admitted");
    require(doomed.post == GF_STATUS_OK, "the run posts a callback to the UI thread's object");
    thread.condemn();
    while (!thread.reclaimed()) {
        require(std::chrono::steady_clock::now() < deadline + std::chrono::seconds(5), "the run is reclaimed");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    registry().abandon_domain(ThreadDomain{doomed.domain});
    std::uint64_t invoked = 0U;
    require_ok(tables.dispatch.run_pending(&invoked), "run the UI thread's posted callbacks");
    require(invoked == 0U, "the UI thread runs nothing the killed domain posted");
    require(doomed.posted.invoked.load() == 0 && doomed.posted.released.load() == 0,
            "the killed domain's posted callback is neither run nor released");
    require(doomed.own_subscription.invoked.load() == 0 && doomed.own_subscription.released.load() == 0,
            "the killed domain's own subscription is neither run nor released");
    require(doomed.outside_subscription.invoked.load() == 0 && doomed.outside_subscription.released.load() == 0,
            "the refused subscription took nothing");
    gf_object_state state = GF_OBJECT_STATE_DISPOSED;
    require_ok(tables.objects.state(doomed.ui_target, &state), "read the UI thread's object");
    require(state == GF_OBJECT_STATE_ALIVE, "the UI thread's object lives on");
    require_ok(tables.objects.release(doomed.ui_target), "release the UI thread's object");
    require_ok(tables.dispatch.run_pending(&invoked), "run the UI thread's posted callbacks again");
    require(invoked == 0U && doomed.posted.invoked.load() == 0, "still nothing of the killed domain runs");
}

gd_api_v0 drawing_table() {
    gd_api_v0 table{};
    table.struct_size = sizeof(gd_api_v0);
    require(gd_get_api_v0(GD_ABI_VERSION_1_0, &table) == GD_OK, "the drawing table");
    return table;
}

// The class: whatever entry it is given to, a killed run's drawing handle
// is stale, before and after its slot is used again.
void require_stale(const gd_api_v0& api, const gd_handle handle) {
    std::uint32_t value = 0U;
    require(api.retain(handle) == GD_ERROR_STALE_HANDLE, "retain of a killed run's drawing handle is stale");
    require(api.object_state(handle, &value) == GD_ERROR_STALE_HANDLE, "its state is stale");
    require(api.object_kind(handle, &value) == GD_ERROR_STALE_HANDLE, "its kind is stale");
    require(api.dispose(handle) == GD_ERROR_STALE_HANDLE, "its dispose is stale");
    require(api.pen_set_width(handle, 2.0) == GD_ERROR_STALE_HANDLE, "an operation on it is stale");
    require(api.recorder_translate(handle, 1.0, 1.0) == GD_ERROR_STALE_HANDLE, "a recording on it is stale");
    require(api.release(handle) == GD_ERROR_STALE_HANDLE, "its release is stale and harmless");
}

// How a run goes on once it made its handles.
enum class ProgramEnd : std::uint8_t {
    returns,
    // At a safe point, where a kill takes it.
    waits,
    // Outside every safe point until the test releases it: a kill lets it
    // go while it runs.
    spins,
};

struct ProgramMaker final {
    const gd_api_v0* api = nullptr;
    ProgramEnd end = ProgramEnd::returns;
    gd_handle pen{};
    gd_handle recorder{};
    bool made = false;
    std::atomic<int> reached{0};
    std::atomic<int> released{0};
};

void GF_CALL program_makes_handles(void* const context, gf_event* const event) {
    static_cast<void>(event);
    ProgramMaker& maker = *static_cast<ProgramMaker*>(context);
    const gd_api_v0& api = *maker.api;
    const bool pen = api.pen_create(gd_color{}, 1.0, &maker.pen) == GD_OK;
    const bool recorder = api.recorder_create(&maker.recorder) == GD_OK;
    maker.made = pen && recorder;
    maker.reached.store(1, std::memory_order_release);
    if (maker.end == ProgramEnd::returns) return;
    volatile unsigned long long counter = 0;
    while (maker.end == ProgramEnd::spins && maker.released.load(std::memory_order_acquire) == 0) {
        counter = counter + 1;
    }
    for (;;) static_cast<void>(stxlib::ManagedThread::stop_point());
}

void GF_CALL release_nothing(void* const context) { static_cast<void>(context); }

void wait_for_program_state(const gf_content_table& content, const gf_object surface, const gf_managed_state wanted) {
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + longest_wait;
    for (;;) {
        gf_managed_diagnostics seen{};
        seen.struct_size = sizeof(gf_managed_diagnostics);
        require_ok(content.program_diagnostics(surface, &seen), "read the program's diagnostics");
        if (seen.state == wanted) return;
        require(std::chrono::steady_clock::now() < deadline, "the program's run reaches its end");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

gf_object start_drawing_program(const Tables& tables, const gf_content_table& content, ProgramMaker& maker,
                                const std::uint64_t deadline_ms) {
    gf_object surface = 0U;
    require_ok(tables.objects.create(text_view("content_surface"), text_view("abandoned.program"), &surface),
               "create a content surface");
    gf_content_program program{};
    program.struct_size = sizeof(gf_content_program);
    program.run.struct_size = sizeof(gf_callback);
    program.run.invoke = &program_makes_handles;
    program.run.release = &release_nothing;
    program.run.context = &maker;
    program.deadline_ms = deadline_ms;
    require_ok(content.start_program(surface, &program), "start the content program");
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + longest_wait;
    while (maker.reached.load(std::memory_order_acquire) == 0) {
        require(std::chrono::steady_clock::now() < deadline, "the content program makes its handles");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    require(maker.made, "the program makes a pen and a recorder");
    return surface;
}

// The same class through a content program's run, which has no registry
// domain: every way it is lost ends its drawing handles, its own return
// does not.
void a_killed_content_program_leaves_no_usable_drawing_handle() {
    const gd_api_v0 api = drawing_table();
    Tables tables;
    tables.objects.struct_size = sizeof(gf_objects_table);
    require_ok(gf_abi_get_table(GF_TABLE_OBJECTS, GF_ABI_MAJOR, GF_ABI_MINOR, &tables.objects, sizeof(tables.objects)),
               "objects table");
    gf_content_table content{};
    content.struct_size = sizeof(gf_content_table);
    require_ok(gf_abi_get_table(GF_TABLE_CONTENT, GF_ABI_MAJOR, GF_ABI_MINOR, &content, sizeof(content)),
               "content table");

    // Its budget kills it: nobody but the run's own root sees the end.
    ProgramMaker overdue;
    overdue.api = &api;
    overdue.end = ProgramEnd::waits;
    const gf_object overdue_surface = start_drawing_program(tables, content, overdue, 2000U);
    wait_for_program_state(content, overdue_surface, GF_MANAGED_STATE_KILLED);
    require_stale(api, overdue.pen);
    require_stale(api, overdue.recorder);
    require_ok(tables.objects.release(overdue_surface), "release its surface");

    // Its owner kills it, and it goes on running.
    ProgramMaker spinning;
    spinning.api = &api;
    spinning.end = ProgramEnd::spins;
    const gf_object spinning_surface = start_drawing_program(tables, content, spinning, 0U);
    require_ok(content.close_content(spinning_surface), "close the content of a program that ignores its stop");
    require_stale(api, spinning.pen);
    require_stale(api, spinning.recorder);
    spinning.released.store(1, std::memory_order_release);
    wait_for_program_state(content, spinning_surface, GF_MANAGED_STATE_KILLED);
    require_stale(api, spinning.pen);
    require_ok(tables.objects.release(spinning_surface), "release its surface");

    ProgramMaker orderly;
    orderly.api = &api;
    const gf_object orderly_surface = start_drawing_program(tables, content, orderly, 0U);
    wait_for_program_state(content, orderly_surface, GF_MANAGED_STATE_ENDED);
    require_ok(tables.objects.release(orderly_surface), "release its surface");
    require(api.pen_set_width(orderly.pen, 2.0) == GD_OK, "a handle outlives a program that returned");
    require(api.release(orderly.pen) == GD_OK && api.release(orderly.recorder) == GD_OK, "and is released");
}

// A C++ sub-surface's content, making the handles as it builds its root.
class DrawingContent final : public gui_forms::SubSurfaceContent {
public:
    DrawingContent(ProgramMaker& maker, const gui_forms::ContentBudget budget) : maker_(&maker), budget_(budget) {}
    [[nodiscard]] gui_forms::ContentExecution execution() const override {
        const gui_forms::ContentExecution result = gui_forms::ContentExecution::managed_thread(budget_);
        return result;
    }
    [[nodiscard]] gui_forms::Control::Ptr build_root() override {
        program_makes_handles(maker_, nullptr);
        const gui_forms::Control::Ptr root =
            gui_forms::make_control<gui_forms::Panel>(gui_forms::StableId("abandoned.sub_surface"));
        return root;
    }

private:
    ProgramMaker* maker_;
    gui_forms::ContentBudget budget_;
};

std::unique_ptr<gui_forms::SubSurfaceThread> start_drawing_sub_surface(ProgramMaker& maker,
                                                                       const std::chrono::milliseconds deadline) {
    gui_forms::ContentBudget budget{};
    budget.deadline = deadline;
    std::unique_ptr<gui_forms::SubSurfaceThread> thread = std::make_unique<gui_forms::SubSurfaceThread>(
        std::make_unique<DrawingContent>(maker, budget), gui_forms::LiveSurface::create({8U, 8U}),
        gui_forms::default_theme(), nullptr);
    const std::chrono::steady_clock::time_point limit = std::chrono::steady_clock::now() + longest_wait;
    while (maker.reached.load(std::memory_order_acquire) == 0) {
        require(std::chrono::steady_clock::now() < limit, "the sub-surface makes its handles");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    require(maker.made, "the sub-surface makes a pen and a recorder");
    return thread;
}

void wait_for_sub_surface_run(const gui_forms::SubSurfaceThread& thread, const stxlib::ManagedThreadState wanted) {
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + longest_wait;
    while (thread.managed_diagnostics().state != wanted) {
        require(std::chrono::steady_clock::now() < deadline, "the sub-surface's run reaches its end");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

// The same class through a sub-surface's run, whose SubSurfaceThread keeps
// the record for C and C++ content alike.
void a_killed_sub_surface_leaves_no_usable_drawing_handle() {
    const gd_api_v0 api = drawing_table();

    // Its budget kills it, and nobody asks for its state: only the run's own
    // root sees the end.
    ProgramMaker overdue;
    overdue.api = &api;
    overdue.end = ProgramEnd::waits;
    const std::unique_ptr<gui_forms::SubSurfaceThread> overdue_thread =
        start_drawing_sub_surface(overdue, std::chrono::milliseconds(2000));
    require(api.retain(overdue.pen) == GD_OK, "a live run's handle may be used by another thread");
    wait_for_sub_surface_run(*overdue_thread, stxlib::ManagedThreadState::killed);
    require_stale(api, overdue.pen);
    // Never asked for before the next object is made: its slot is taken back
    // there.
    gd_handle pen{};
    require(api.pen_create(gd_color{}, 1.0, &pen) == GD_OK, "the UI thread makes a pen after the kill");
    gd_handle second{};
    require(api.pen_create(gd_color{}, 1.0, &second) == GD_OK, "and another");
    require_stale(api, overdue.pen);
    require_stale(api, overdue.recorder);
    require(api.pen_set_width(pen, 2.0) == GD_OK && api.pen_set_width(second, 2.0) == GD_OK,
            "the UI thread's pens are its own");
    require(api.release(pen) == GD_OK && api.release(second) == GD_OK, "and are released");

    // Its owner kills it, and it goes on running.
    ProgramMaker spinning;
    spinning.api = &api;
    spinning.end = ProgramEnd::spins;
    const std::unique_ptr<gui_forms::SubSurfaceThread> spinning_thread =
        start_drawing_sub_surface(spinning, std::chrono::milliseconds(0));
    (*spinning_thread).stop();
    require_stale(api, spinning.pen);
    require_stale(api, spinning.recorder);
    spinning.released.store(1, std::memory_order_release);
    wait_for_sub_surface_run(*spinning_thread, stxlib::ManagedThreadState::killed);
    require_stale(api, spinning.pen);

    ProgramMaker orderly;
    orderly.api = &api;
    const std::unique_ptr<gui_forms::SubSurfaceThread> orderly_thread =
        start_drawing_sub_surface(orderly, std::chrono::milliseconds(0));
    // Longer than the build of its root may take on a busy machine.
    (*orderly_thread).set_termination_grace(gui_forms::maximum_sub_surface_termination_grace);
    (*orderly_thread).stop();
    wait_for_sub_surface_run(*orderly_thread, stxlib::ManagedThreadState::ended);
    require(api.pen_set_width(orderly.pen, 2.0) == GD_OK, "a handle outlives a sub-surface that stopped");
    require(api.release(orderly.pen) == GD_OK && api.release(orderly.recorder) == GD_OK, "and is released");
}

// The class: a run let go while it holds the registry's lock (it may never
// let go of it) must never hold the UI thread. Its domain's objects answer
// stale before any lock, their release is queued, and the bookkeeping waits
// for a free lock on a later turn.
struct Holder final {
    const Tables* tables = nullptr;
    gf_object ui_target = 0U;
    gf_object own = 0U;
    Calls posted;
    std::uint32_t domain = 0U;
    gf_status own_create = GF_STATUS_INTERNAL;
    gf_status post = GF_STATUS_INTERNAL;
    std::atomic<int> holding{0};
    std::atomic<int> let_go_of_lock{0};
};

// The run: a domain, an object and a post, then the registry's lock held in
// a spin (no safe point: the kill abandons it), until the test lets it go.
void holds_the_registry_lock(const stxlib::StopSignal& stop, void* const context) noexcept {
    static_cast<void>(stop);
    Holder& holder = *static_cast<Holder*>(context);
    const Tables& tables = *holder.tables;
    try {
        holder.domain = registry().begin_domain().value;
    } catch (...) {
        return;
    }
    holder.own_create = tables.objects.create(text_view("Button"), text_view("held.own"), &holder.own);
    const gf_callback posted_callback = counting(holder.posted);
    holder.post = tables.dispatch.begin_invoke(holder.ui_target, &posted_callback);
    {
        const stxlib::ScopedLock lock(registry().lock_for_tests());
        holder.holding.store(1, std::memory_order_release);
        volatile unsigned long long counter = 0;
        while (holder.let_go_of_lock.load(std::memory_order_acquire) == 0) counter = counter + 1;
    }
    for (;;) static_cast<void>(stxlib::ManagedThread::stop_point());
}

// Ends the process when the UI thread is held: a wait on the stuck run
// would otherwise hang the test until its timeout.
void watch_the_ui_thread(const std::atomic<int>* const done) {
    const std::chrono::steady_clock::time_point limit = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while ((*done).load(std::memory_order_acquire) == 0) {
        if (std::chrono::steady_clock::now() > limit) {
            std::cerr << "gui_forms_abi_abandoned_domain: the UI thread waited on a let-go run's lock\n";
            std::_Exit(1);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

void a_let_go_run_holding_the_lock_never_holds_the_ui_thread() {
    Tables tables;
    tables.objects.struct_size = sizeof(gf_objects_table);
    tables.events.struct_size = sizeof(gf_events_table);
    tables.dispatch.struct_size = sizeof(gf_dispatch_table);
    require_ok(gf_abi_get_table(GF_TABLE_OBJECTS, GF_ABI_MAJOR, GF_ABI_MINOR, &tables.objects, sizeof(tables.objects)),
               "objects table");
    require_ok(gf_abi_get_table(GF_TABLE_EVENTS, GF_ABI_MAJOR, GF_ABI_MINOR, &tables.events, sizeof(tables.events)),
               "events table");
    require_ok(gf_abi_get_table(GF_TABLE_DISPATCH, GF_ABI_MAJOR, GF_ABI_MINOR, &tables.dispatch,
                                sizeof(tables.dispatch)),
               "dispatch table");
    Holder holder;
    holder.tables = &tables;
    require_ok(tables.objects.create(text_view("Button"), text_view("held.ui"), &holder.ui_target),
               "create the UI thread's object");
    stxlib::ManagedThread thread;
    require(thread.start(&holds_the_registry_lock, &holder, stxlib::ManagedThreadBudget{}).succeeded(),
            "the holding run starts");
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (holder.holding.load(std::memory_order_acquire) == 0) {
        require(std::chrono::steady_clock::now() < deadline, "the run holds the registry's lock");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    require(holder.own_create == GF_STATUS_OK && holder.post == GF_STATUS_OK,
            "the run registers before it holds");
    thread.condemn();
    while (!thread.let_go()) {
        require(std::chrono::steady_clock::now() < deadline, "the run holding a lock is let go");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    require(!thread.reclaimed(), "a run holding a lock is abandoned, not reclaimed");

    std::atomic<int> done{0};
    std::thread watchdog(&watch_the_ui_thread, &done);
    registry().abandon_domain(ThreadDomain{holder.domain});
    gf_object_state state = GF_OBJECT_STATE_ALIVE;
    const gf_status read = tables.objects.state(holder.own, &state);
    Calls refused;
    const gf_callback refused_callback = counting(refused);
    const gf_status posted = tables.dispatch.begin_invoke(holder.own, &refused_callback);
    const gf_status released = tables.objects.release(holder.own);
    done.store(1, std::memory_order_release);
    watchdog.join();
    require(read == GF_STATUS_STALE_HANDLE, "a let-go domain's object is stale while its run holds the lock");
    require(posted == GF_STATUS_STALE_HANDLE, "nothing is posted to it");
    require(released == GF_STATUS_OK, "its release is taken (queued)");

    // The run lets go of the lock and is reclaimed at its safe point; the
    // next UI turn does the bookkeeping that waited for the lock.
    holder.let_go_of_lock.store(1, std::memory_order_release);
    while (!thread.reclaimed()) {
        require(std::chrono::steady_clock::now() < deadline + std::chrono::seconds(5), "the run is reclaimed");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    std::uint64_t invoked = 0U;
    require_ok(tables.dispatch.run_pending(&invoked), "a UI turn");
    require(invoked == 0U && holder.posted.invoked.load() == 0 && holder.posted.released.load() == 0,
            "the let-go domain's post is dropped, unrun and unreleased");
    require(tables.objects.state(holder.own, &state) == GF_STATUS_STALE_HANDLE, "the object stays stale");
    require_ok(tables.objects.state(holder.ui_target, &state), "read the UI thread's object");
    require(state == GF_OBJECT_STATE_ALIVE, "the UI thread's object lives on");
    require_ok(tables.objects.release(holder.ui_target), "release the UI thread's object");
}

} // namespace

int main() {
    try {
        a_killed_domain_leaves_nothing_on_live_objects();
        a_let_go_run_holding_the_lock_never_holds_the_ui_thread();
        a_killed_sub_surface_leaves_no_usable_drawing_handle();
        a_killed_content_program_leaves_no_usable_drawing_handle();
    } catch (const std::exception& failure) {
        std::cerr << "gui_forms_abi_abandoned_domain: " << failure.what() << '\n';
        return 1;
    }
    std::cout << "gui_forms_abi_abandoned_domain passed\n";
    return 0;
}
