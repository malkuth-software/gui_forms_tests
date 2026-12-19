// LiveSurfacePacer and presentation feedback (stage S2, threaded
// sub-surfaces design note sections 7 and 8).

#include "gui_forms/live_surface.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <stxlib/stop_token.hpp>
#include <thread>

namespace {

using namespace gui_forms;

// Throws on failure, so the check runs in every build type (Release defines
// NDEBUG); an uncaught throw fails the test.
void require(const bool condition, const char* const message) {
    if (!condition) throw std::runtime_error(message);
}

std::uint64_t publish_one(LiveSurface& surface) {
    LiveSurfaceWriteLease lease = surface.try_acquire_write();
    require(static_cast<bool>(lease), "a write lease");
    const std::uint64_t generation = lease.publish();
    return generation;
}

constexpr FrameInterval refresh = std::chrono::duration_cast<FrameInterval>(std::chrono::microseconds(16'667));

LiveDisplayTiming phased_at(FrameTime vblank) {
    LiveDisplayTiming timing;
    timing.refresh_period = refresh;
    timing.last_vblank = vblank;
    timing.source = LiveTimingSource::display_phased;
    return timing;
}

// A surface paced by the display (LivePacing::display): the pacer's rules
// below are display pacing's; inventory pacing's frame time leads by a
// refresh (inventory_frame_time_leads_by_a_refresh).
std::shared_ptr<LiveSurface> display_paced(std::uint32_t width, std::uint32_t height) {
    LiveSurfaceDescription description;
    description.width = width;
    description.height = height;
    description.pacing = LivePacing::display;
    std::shared_ptr<LiveSurface> surface = LiveSurface::create(description);
    return surface;
}

class CountWake final {
public:
    explicit CountWake(std::atomic<int>& count) noexcept : count_(&count) {}
    void operator()() const { ++(*count_); }

private:
    std::atomic<int>* count_;
};

// A presenter on its own thread: after `delay`, reports `generation` shown.
class LatePresenter final {
public:
    LatePresenter(std::shared_ptr<LiveSurface> surface, std::uint64_t generation, std::chrono::milliseconds delay)
        : surface_(std::move(surface)), generation_(generation), delay_(delay) {}
    void operator()() const {
        std::this_thread::sleep_for(delay_);
        (*surface_).notify_presented(generation_, phased_at(FrameClock::now()));
    }

private:
    std::shared_ptr<LiveSurface> surface_;
    std::uint64_t generation_{};
    std::chrono::milliseconds delay_{};
};

// Requests a stop after `delay`.
// A new stop source; failing to make one is a test failure.
stxlib::StopSource made_stop_source() {
    stxlib::OperationResult<stxlib::StopSource> made = stxlib::StopSource::create();
    require(made.succeeded(), "a stop source is made");
    return static_cast<stxlib::OperationResult<stxlib::StopSource>&&>(made).take_value();
}

class LateStop final {
public:
    LateStop(stxlib::StopSource& source, std::chrono::milliseconds delay) : source_(&source), delay_(delay) {}
    void operator()() const {
        std::this_thread::sleep_for(delay_);
        static_cast<void>((*source_).request_stop());
    }

private:
    stxlib::StopSource* source_;
    std::chrono::milliseconds delay_{};
};

void plan_follows_reports_and_deadlines() {
    std::shared_ptr<LiveSurface> surface = display_paced(8U, 4U);
    require(static_cast<bool>(surface), "surface");
    LiveSurfacePacer pacer(surface);
    const FrameTime start = FrameClock::now();
    LivePacingResult first = pacer.plan(start);
    require(first.outcome == LivePacingOutcome::frame, "the first frame is never held");
    require(first.frame_time == start, "without display timing the frame time is now");

    const std::uint64_t generation = publish_one(*surface);
    LivePacingResult held = pacer.plan(start);
    require(held.outcome == LivePacingOutcome::pending, "an unshown frame holds the next");
    // The deadline is one and a half of the pacer's 60 Hz fallback period;
    // refresh here is that period rounded to the microsecond, so the two
    // agree within one microsecond (B-gf-tests-07-F2).
    const FrameTime expected_deadline = start + refresh + refresh / 2;
    const FrameInterval tolerance = std::chrono::duration_cast<FrameInterval>(std::chrono::microseconds(1));
    require(held.wake_at >= expected_deadline - tolerance && held.wake_at <= expected_deadline + tolerance,
            "the hold names its deadline, one and a half refreshes on");
    LivePacingResult still = pacer.plan(start + refresh);
    require(still.outcome == LivePacingOutcome::pending, "still held within one and a half refreshes");
    LivePacingResult late = pacer.plan(start + refresh * 5);
    require(late.outcome == LivePacingOutcome::deadline, "a stalled presenter releases at the deadline");
    require(late.missed_frames == 4U, "the refreshes missed past the first");

    // Shown: the report releases the next frame, phased to the display.
    const std::uint64_t second = publish_one(*surface);
    require(pacer.plan(start + refresh * 5).outcome == LivePacingOutcome::pending, "held again");
    const FrameTime vblank = start + refresh * 5;
    (*surface).notify_presented(second, phased_at(vblank));
    const LivePresentationRecord record = (*surface).presentation_record();
    require(record.presented_generation == second && record.presents == 1U, "the record keeps the report");
    (*surface).notify_presented(generation, phased_at(vblank));
    require((*surface).presentation_record().presented_generation == second, "presented generations only grow");
    LivePacingResult shown = pacer.plan(vblank + refresh / 4);
    require(shown.outcome == LivePacingOutcome::frame, "a shown frame releases the next");
    require(shown.frame_time == vblank + refresh, "the frame time is the next vertical blank");
    require(shown.presented_generation == second, "the result names the shown generation");

    // Nothing published since: the next tick releases a frame.
    require(pacer.plan(vblank + refresh / 2).outcome == LivePacingOutcome::pending,
            "no publication waits for a tick");
    (*surface).notify_presented(second, phased_at(vblank + refresh));
    require(pacer.plan(vblank + refresh).outcome == LivePacingOutcome::frame, "a tick releases it");

    pacer.idle();
    const LivePacingResult idle = pacer.plan(vblank + refresh * 9);
    require(idle.outcome == LivePacingOutcome::pending && idle.wake_at == FrameTime::max(),
            "an idle pacer waits without a deadline");
    pacer.arm();
    require(!pacer.is_idle(), "arm ends idle");
    require(pacer.plan(vblank + refresh * 9).outcome == LivePacingOutcome::frame,
            "re-arm after an empty grant needs no presentation report");
    pacer.idle();
    pacer.arm();
    require(pacer.plan(vblank + refresh * 9).outcome == LivePacingOutcome::pending,
            "an empty grant still owns its display frame");
    require(pacer.plan(vblank + refresh * 10).outcome == LivePacingOutcome::frame, "next display frame");
    const std::uint64_t pending = publish_one(*surface);
    pacer.idle();
    pacer.arm();
    require(pacer.plan(vblank + refresh * 11).outcome == LivePacingOutcome::pending,
            "idle does not release a published frame");
    (*surface).notify_presented(pending, phased_at(vblank + refresh * 11));
    require(pacer.plan(vblank + refresh * 11).outcome == LivePacingOutcome::frame,
            "the pending publication still waits for the presenter");
}

void waits_wake_on_reports_and_stops() {
    std::shared_ptr<LiveSurface> surface = LiveSurface::create({8U, 4U});
    LiveSurfacePacer pacer(surface);
    stxlib::StopSource source = made_stop_source();
    require(pacer.wait_for_frame(source.token()).outcome == LivePacingOutcome::frame, "first frame at once");
    const std::uint64_t generation = publish_one(*surface);
    std::thread presenter(LatePresenter(surface, generation, std::chrono::milliseconds(5)));
    const LivePacingResult shown = pacer.wait_for_frame(source.token());
    presenter.join();
    require(shown.outcome == LivePacingOutcome::frame || shown.outcome == LivePacingOutcome::deadline,
            "a report or the deadline ends the wait");
    if (shown.outcome == LivePacingOutcome::frame) {
        require(shown.presented_generation == generation, "the report names the shown frame");
    }

    pacer.idle();
    std::thread stopper(LateStop(source, std::chrono::milliseconds(20)));
    const LivePacingResult stopped = pacer.wait_for_frame(source.token());
    stopper.join();
    require(stopped.outcome == LivePacingOutcome::stopped, "the stop token ends an idle wait");
    require(pacer.wait_for_frame(source.token()).outcome == LivePacingOutcome::stopped,
            "a stopped token answers at once");
}

void presented_wakes_connect_and_disconnect() {
    std::shared_ptr<LiveSurface> surface = LiveSurface::create({8U, 4U});
    std::atomic<int> wakes{};
    LiveSurfaceWakeConnection connection = (*surface).connect_presented_wake(CountWake(wakes));
    require(connection.connected(), "connected");
    const std::uint64_t generation = publish_one(*surface);
    require(wakes.load() == 0, "a publication is not a presentation");
    (*surface).notify_presented(generation, phased_at(FrameClock::now()));
    require(wakes.load() == 1, "a report wakes");
    connection.disconnect();
    (*surface).notify_presented(generation, phased_at(FrameClock::now()));
    require(wakes.load() == 1, "a disconnected wake is not called");
}

// The wake lists are atomic snapshots (LiveSurfaceWakeList): connections
// made and dropped on one thread while another publishes and a third
// reports presentations. A wake connected throughout is called once per
// publication and once per report, whatever lists are replaced meanwhile
// (the class: a reader of a list racing its writer, and a list freed under
// a reader, which a sanitizer build reports).
constexpr int churn_rounds = 2000;

struct ChurnRun final {
    LiveSurface* surface{};
    std::atomic<int>* churned{};
    std::atomic<bool>* stop{};
};

void publish_rounds(LiveSurface* surface) {
    for (int round = 0; round < churn_rounds; ++round) static_cast<void>(publish_one(*surface));
}

void report_rounds(LiveSurface* surface) {
    for (int round = 0; round < churn_rounds; ++round) {
        (*surface).notify_presented(static_cast<std::uint64_t>(round), phased_at(FrameClock::now()));
    }
}

void churn_connections(ChurnRun run) {
    while (!(*run.stop).load(std::memory_order_acquire)) {
        LiveSurfaceWakeConnection published = (*run.surface).connect_presentation_wake(CountWake(*run.churned));
        LiveSurfaceWakeConnection presented = (*run.surface).connect_presented_wake(CountWake(*run.churned));
        published.disconnect();
        presented.disconnect();
    }
}

void wakes_race_connections_and_publications() {
    std::shared_ptr<LiveSurface> surface = display_paced(8U, 4U);
    std::atomic<int> published{};
    std::atomic<int> presented{};
    std::atomic<int> churned{};
    std::atomic<bool> stop{false};
    LiveSurfaceWakeConnection steady = (*surface).connect_presentation_wake(CountWake(published));
    LiveSurfaceWakeConnection steady_presented = (*surface).connect_presented_wake(CountWake(presented));
    std::thread churn(churn_connections, ChurnRun{surface.get(), &churned, &stop});
    std::thread producer(publish_rounds, surface.get());
    std::thread presenter(report_rounds, surface.get());
    producer.join();
    presenter.join();
    stop.store(true, std::memory_order_release);
    churn.join();
    require(published.load() == churn_rounds, "a wake connected throughout missed or repeated a publication");
    require(presented.load() == churn_rounds, "a presented wake connected throughout missed or repeated a report");
}

// The live timing a host reports for its window's display timing: the
// display's own as display_phased, any other paced rate as phased_timer,
// with the latest presentation at or before now as the vertical blank;
// nothing for assumed timing, so the pacer keeps its fallback.
void live_timing_follows_the_window() {
    const FrameTime now{std::chrono::milliseconds(1000)};
    const FrameInterval period = std::chrono::milliseconds(8);
    const LiveDisplayTiming display = live_display_timing(
        DisplayTiming::reported(DisplayTimingSource::display, period, FrameTime{std::chrono::milliseconds(3)}), now);
    require(display.source == LiveTimingSource::display_phased && display.refresh_period == period &&
                display.last_vblank == FrameTime{std::chrono::milliseconds(995)},
            "display timing is display_phased at the latest refresh at or before now");
    const LiveDisplayTiming on_grid =
        live_display_timing(DisplayTiming::fixed_rate(period, FrameTime{std::chrono::milliseconds(0)}), now);
    require(on_grid.source == LiveTimingSource::phased_timer && on_grid.last_vblank == now,
            "a fixed rate is a phased timer, and a refresh at now is the latest");
    const LiveDisplayTiming ahead = live_display_timing(
        DisplayTiming::reported(DisplayTimingSource::measured, period, FrameTime{std::chrono::milliseconds(1100)}), now);
    require(ahead.source == LiveTimingSource::phased_timer && ahead.last_vblank == FrameTime{std::chrono::milliseconds(996)},
            "a phase ahead of now is carried back onto the grid before now");
    const LiveDisplayTiming assumed = live_display_timing(DisplayTiming::assumed(), now);
    require(assumed.source == LiveTimingSource::none && assumed.refresh_period == FrameInterval::zero(),
            "assumed timing reports nothing");

    // The pacer reads the reported timing: its frame time is the next
    // refresh on the window's grid.
    std::shared_ptr<LiveSurface> surface = display_paced(8U, 4U);
    LiveSurfacePacer pacer(surface);
    const std::uint64_t generation = publish_one(*surface);
    (*surface).notify_presented(generation, display);
    require(pacer.display_time(now) == FrameTime{std::chrono::milliseconds(1003)},
            "the pacer's frame time is the window's next refresh");
}

// Inventory pacing (the default): a frame started now is published after
// the next vertical blank while the frame before it waits, so the pacer's
// frame time is one refresh further on. Without a presenter's report there
// is no blank to count from, and no lead.
void inventory_frame_time_leads_by_a_refresh() {
    std::shared_ptr<LiveSurface> surface = LiveSurface::create({8U, 4U});
    require(static_cast<bool>(surface) && (*surface).snapshot().description.pacing == LivePacing::inventory,
            "inventory is the default pacing");
    LiveSurfacePacer pacer(surface);
    const FrameTime start{std::chrono::milliseconds(1000)};
    require(pacer.display_time(start) == start, "no lead before a presenter reports");
    const std::uint64_t generation = publish_one(*surface);
    (*surface).notify_presented(generation, phased_at(start));
    require(pacer.display_time(start + refresh / 4) == start + refresh * 2,
            "the frame time is the vertical blank after the next");
    const LivePacingResult planned = pacer.plan(start + refresh / 4);
    require(planned.frame_time == start + refresh * 2, "plan's frame time leads by the same refresh");

    std::shared_ptr<LiveSurface> display = display_paced(8U, 4U);
    LiveSurfacePacer display_pacer(display);
    const std::uint64_t shown = publish_one(*display);
    (*display).notify_presented(shown, phased_at(start));
    require(display_pacer.display_time(start + refresh / 4) == start + refresh,
            "display pacing's frame time is the next vertical blank");
}

// A producer's cadence (set_frame_interval), across display rates: it is
// asked at every refresh, as a UI-thread producer woken by every report
// would be, and never gets frames closer than its interval (a timer's
// deadline: the first refresh at or after it), nor further apart than its
// interval and one refresh. A pending answer names a time to look again
// that leads to the refresh which then gets the frame.
void cadence_holds_across_display_rates() {
    const int rates_hz[] = {30, 50, 60, 75, 90, 120, 144, 240};
    const int intervals_ms[] = {16, 33, 50, 66, 83, 100};
    const FrameInterval grain = std::chrono::duration_cast<FrameInterval>(std::chrono::milliseconds(1));
    for (const int hz : rates_hz) {
        const FrameInterval period = std::chrono::duration_cast<FrameInterval>(std::chrono::nanoseconds(1'000'000'000 / hz));
        for (const int ms : intervals_ms) {
            const FrameInterval interval = std::chrono::duration_cast<FrameInterval>(std::chrono::milliseconds(ms));
            std::shared_ptr<LiveSurface> surface = display_paced(8U, 4U);
            LiveSurfacePacer pacer(surface);
            pacer.set_frame_interval(interval);
            require(pacer.frame_interval() == interval, "the pacer keeps the interval it was given");
            const FrameTime start{std::chrono::seconds(10)};
            std::uint64_t latest = 0;
            bool have_frame = false;
            FrameTime last_frame{};
            FrameTime asked_again = FrameTime::max();
            int frames = 0;
            const int refreshes = 2 * hz;
            for (int index = 0; index < refreshes; ++index) {
                const FrameTime vblank = start + period * index;
                LiveDisplayTiming timing;
                timing.refresh_period = period;
                timing.last_vblank = vblank;
                timing.source = LiveTimingSource::display_phased;
                // The presenter shows the newest frame at each refresh and reports it.
                (*surface).notify_presented(latest, timing);
                const FrameTime now = vblank + period / 4;
                const LivePacingResult decision = pacer.plan(now);
                if (decision.outcome == LivePacingOutcome::pending) {
                    require(decision.wake_at > now && decision.wake_at != FrameTime::max(),
                            "a producer waiting for its cadence is told when to look again");
                    if (asked_again == FrameTime::max()) asked_again = decision.wake_at;
                    continue;
                }
                require(decision.outcome == LivePacingOutcome::frame, "a shown frame and a due cadence give a frame");
                if (have_frame) {
                    const FrameInterval gap = decision.frame_time - last_frame;
                    require(gap + grain >= interval, "frames never come sooner than the producer's interval");
                    require(gap <= interval + period + grain,
                            "frames come at the first refresh after the interval, not later");
                    // Asked again then, the producer would have been given this
                    // same refresh: within the refresh before it.
                    require(asked_again == FrameTime::max() ||
                                (asked_again > decision.frame_time - period && asked_again < decision.frame_time),
                            "the time to look again leads to the refresh that gets the frame");
                }
                have_frame = true;
                last_frame = decision.frame_time;
                asked_again = FrameTime::max();
                latest = publish_one(*surface);
                ++frames;
            }
            const int most = 2000 / ms + 1;
            require(frames <= most, "the producer keeps its cadence over two seconds");
        }
    }
}

// Preview availability through the pacer (PublicationGate, continual):
// a presenter that shows and reports a frame inside the refresh it was
// granted for (an immediate route) must not win the producer a second
// frame for that refresh, however often the producer asks, at any display
// rate. The class: a UI-thread producer woken by every report rendering
// several frames per refresh that the display never shows. It still gets
// one frame each refresh, and an idle pacer gets none.
void one_frame_per_refresh_for_an_immediate_presenter() {
    const int rates_hz[] = {30, 48, 60, 75, 90, 120, 144, 165, 240, 360};
    for (const int hz : rates_hz) {
        const FrameInterval period = std::chrono::duration_cast<FrameInterval>(std::chrono::nanoseconds(1'000'000'000 / hz));
        std::shared_ptr<LiveSurface> surface = display_paced(8U, 4U);
        LiveSurfacePacer pacer(surface);
        const FrameTime start{std::chrono::seconds(20)};
        LiveDisplayTiming timing;
        timing.refresh_period = period;
        timing.last_vblank = start;
        timing.source = LiveTimingSource::display_phased;
        (*surface).notify_presented(0U, timing);
        const int refreshes = hz;
        int frames = 0;
        for (int index = 0; index < refreshes; ++index) {
            const FrameTime vblank = start + period * index;
            int in_refresh = 0;
            for (int ask = 0; ask < 6; ++ask) {
                const FrameTime now = vblank + period * ask / 6;
                const LivePacingResult decision = pacer.plan(now);
                if (decision.outcome == LivePacingOutcome::pending) {
                    require(decision.wake_at > now, "a producer held for this refresh is told to look again later");
                    continue;
                }
                ++in_refresh;
                ++frames;
                // The presenter shows it at once and reports it in the same
                // refresh.
                const std::uint64_t shown = publish_one(*surface);
                LiveDisplayTiming reported = timing;
                reported.last_vblank = vblank;
                (*surface).notify_presented(shown, reported);
            }
            require(in_refresh <= 1, "no producer is granted more than once per display frame");
        }
        require(frames >= refreshes - 1, "an armed producer is granted every refresh");
        pacer.idle();
        for (int ask = 0; ask < 12; ++ask) {
            const LivePacingResult rest = pacer.plan(start + period * (refreshes + ask));
            require(rest.outcome == LivePacingOutcome::pending && rest.wake_at == FrameTime::max(),
                    "an idle producer receives zero grants and no wake");
        }
    }
}

} // namespace

int main() {
    plan_follows_reports_and_deadlines();
    waits_wake_on_reports_and_stops();
    presented_wakes_connect_and_disconnect();
    wakes_race_connections_and_publications();
    live_timing_follows_the_window();
    inventory_frame_time_leads_by_a_refresh();
    cadence_holds_across_display_rates();
    one_frame_per_refresh_for_an_immediate_presenter();
    return 0;
}
