// LiveSurfaceTicker: the class of producer-clock defects it exists to rule
// out, on a headless window with a fixed display rate and the window's
// present tick played by the test (acquire_for_presentation, then
// notify_presented, as a host does).
//
// - More frames drawn than the display shows: a fixed-period timer beating
//   against the refresh (16 ms against 16.667 ms draws 62.5 frames a second
//   for 60 shown), several ticks inside one refresh, or a frame drawn while
//   the last one still waits for the window.
// - Work while nothing is shown or nothing moves: ticks or wakes after
//   stop, for a hidden owner, or in an occluded window.
// - Motion stepped by tick count instead of display time: held refreshes
//   and multi-refresh intervals must show up in LiveTick::elapsed.
// - A clock that waits on its control's paint: a directly presented surface
//   reaches the screen without one, so the ticker must run indefinitely
//   while visible and resume from visibility (an ancestor shown again), not
//   from on_paint.
// - Motion that never starts: a change (input, the owner shown again) that
//   starts the ticker while it rests must tick at the next refresh and run
//   until the content rests, without waiting for a paint a retained window
//   need not make.
#include "gui_forms/animation.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/event.hpp"
#include "gui_forms/event/subscription_token/subscription_token.hpp"
#include "gui_forms/live_surface.hpp"
#include "gui_forms/window.hpp"
#include "support/frame_wake.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <memory>
#include <ratio>
#include <stdexcept>
#include <utility>

using gui_forms::test_support::armed_wake;

namespace {

using namespace gui_forms;
using namespace std::chrono_literals;

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

// A producer as a game's view is one: a control that owns a ticker and a
// live surface, and draws one frame per tick while its content moves.
class SurfaceProbe final : public Control {
public:
    explicit SurfaceProbe(StableId id) : Control(std::move(id)) {}

    // Makes the ticker at `interval` and the surface it holds back for.
    void begin(FrameInterval interval) {
        ticker = std::make_unique<LiveSurfaceTicker>(*this, interval);
        subscription = (*ticker).tick().subscribe(
            *this, Delegate<const LiveTick&>::bind<SurfaceProbe, &SurfaceProbe::on_tick>(*this));
        LiveSurfaceDescription description;
        description.width = 8U;
        description.height = 4U;
        description.opaque = true;
        surface = LiveSurface::create(description);
        (*ticker).set_surface(surface);
    }

    void on_tick(const LiveTick& tick) {
        ++ticks;
        if (ticks == 1) first_tick = tick.display_time;
        last_tick = tick;
        elapsed_total += tick.elapsed;
        if (!moving) {
            // At rest: the producer stops its clock until the next change.
            (*ticker).stop();
            return;
        }
        LiveSurfaceWriteLease lease = (*surface).try_acquire_write();
        if (!lease) {
            ++refused;
            return;
        }
        static_cast<void>(lease.publish());
        ++drawn;
    }

    std::unique_ptr<LiveSurfaceTicker> ticker;
    std::shared_ptr<LiveSurface> surface;
    SubscriptionToken subscription;
    int ticks{};
    int drawn{};
    int refused{};
    bool moving{true};
    FrameTime first_tick{};
    LiveTick last_tick{};
    FrameInterval elapsed_total{};
};

// The window's present tick for the probe's surface: takes the newest frame
// and reports it shown. Zero when there was none.
std::uint64_t present(SurfaceProbe& probe) {
    const LiveSurfaceFrame frame = (*probe.surface).acquire_for_presentation(&probe);
    if (!frame) return 0U;
    (*probe.surface).notify_presented(frame.generation(), LiveDisplayTiming{});
    return frame.generation();
}

// A 16 ms producer on a 60 Hz display (16.667 ms): one tick and one frame
// per refresh, every frame shown, never more ticks than refreshes however
// often the window polls, and motion stepped by display time.
void test_ticker_draws_at_most_one_frame_per_refresh() {
    std::shared_ptr<SurfaceProbe> probe = make_control<SurfaceProbe>(StableId("live_ticker.refresh"));
    (*probe).set_requested_bounds({0.0, 0.0, 40.0, 20.0});
    Window window(probe, {40.0, 20.0});
    const FrameInterval refresh = 16667us;
    const FrameInterval phase = 2ms;
    require(window.set_display_timing(DisplayTiming::fixed_rate(refresh, FrameTime{phase})),
            "a 60 Hz display rate is accepted");

    bool rejected = false;
    try {
        LiveSurfaceTicker refused_ticker(*probe, 500us);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    require(rejected, "an interval below one millisecond is rejected");

    (*probe).begin(16ms);
    require(!(*(*probe).ticker).enabled() && window.next_wake().absent(), "a made ticker is stopped");
    (*(*probe).ticker).start();
    const FrameTime first = armed_wake(window);
    require((first.time_since_epoch() - phase) % refresh == FrameInterval::zero(),
            "the first tick falls on the display's grid");

    constexpr int refreshes = 120;
    for (int refresh_index = 0; refresh_index < refreshes; ++refresh_index) {
        const FrameTime due = armed_wake(window);
        // The window polls several times inside one refresh (input turns).
        static_cast<void>(window.poll_frame_schedule(due));
        static_cast<void>(window.poll_frame_schedule(due + 1ms));
        static_cast<void>(window.poll_frame_schedule(due + 9ms));
        require(armed_wake(window) == due + refresh, "the next tick is one refresh on");
        static_cast<void>(present(*probe));
    }
    const LiveSurfaceSnapshot snapshot = (*(*probe).surface).snapshot();
    const LivePresentationRecord record = (*(*probe).surface).presentation_record();
    require((*probe).ticks == refreshes && (*probe).drawn == refreshes,
            "a 16 ms ticker on a 60 Hz display ticks and draws once a refresh, not 62.5 times a second");
    require(snapshot.skipped_frames == 0U && record.presents == static_cast<std::uint64_t>(refreshes) &&
                (*(*probe).ticker).counts().held == 0U,
            "every frame drawn is shown");
    require((*probe).last_tick.elapsed == refresh &&
                (*probe).elapsed_total == (*probe).last_tick.display_time - (*probe).first_tick,
            "motion is stepped by display time: a refresh a tick, summing to the span shown");

    // An interval of two refreshes ticks every other refresh, and says so.
    (*(*probe).ticker).set_interval(33ms);
    const FrameTime paired = armed_wake(window);
    static_cast<void>(window.poll_frame_schedule(paired));
    static_cast<void>(present(*probe));
    const FrameTime next = armed_wake(window);
    static_cast<void>(window.poll_frame_schedule(next));
    require(next - paired == refresh * 2 && (*probe).last_tick.elapsed == refresh * 2,
            "a 33 ms interval ticks at two refreshes and steps two refreshes of motion");
    (*(*probe).ticker).stop();
}

// A frame still waiting for the window holds the next refresh back, up to
// the hold limit; the held time reaches the producer as elapsed display
// time.
void test_ticker_holds_back_for_an_untaken_frame() {
    std::shared_ptr<SurfaceProbe> probe = make_control<SurfaceProbe>(StableId("live_ticker.hold"));
    (*probe).set_requested_bounds({0.0, 0.0, 40.0, 20.0});
    Window window(probe, {40.0, 20.0});
    const FrameInterval refresh = 16ms;
    require(window.set_display_timing(DisplayTiming::fixed_rate(refresh, FrameTime{1ms})), "a rate is accepted");
    (*probe).begin(1ms);
    (*(*probe).ticker).start();

    // Before any present nothing is held: no window has taken a frame.
    static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
    static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
    require((*probe).ticks == 2 && (*(*probe).ticker).counts().held == 0U,
            "a surface no window presented yet holds nothing back");
    static_cast<void>(present(*probe));
    static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
    require((*probe).ticks == 3, "a shown frame lets the next refresh tick");

    // The window does not take that frame: two refreshes are held back.
    // (The first two frames, drawn before any present, replaced each other:
    // a surface nothing presented keeps only its newest.)
    const std::uint64_t skipped_before = (*(*probe).surface).snapshot().skipped_frames;
    static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
    static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
    require((*probe).ticks == 3 && (*(*probe).ticker).counts().held == live_ticker_hold_limit &&
                (*(*probe).surface).snapshot().skipped_frames == skipped_before,
            "refreshes at which the last frame waits are held back, and no frame is drawn unseen");
    static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
    require((*probe).ticks == 4 && (*(*probe).ticker).counts().forced == 1U &&
                (*probe).last_tick.elapsed == refresh * 3,
            "past the hold limit the ticker ticks anyway, stepping the held refreshes");
    static_cast<void>(present(*probe));
    static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
    require((*probe).ticks == 5 && (*probe).last_tick.elapsed == refresh, "after a present it ticks each refresh");
    (*(*probe).ticker).stop();
}

// No tick, no wake and no frame while stopped, while the owner is hidden,
// while the window is occluded, or once the content rests; each resumes on
// the grid.
void test_ticker_rests_when_idle_or_hidden() {
    std::shared_ptr<SurfaceProbe> probe = make_control<SurfaceProbe>(StableId("live_ticker.rest"));
    (*probe).set_requested_bounds({0.0, 0.0, 40.0, 20.0});
    Window window(probe, {40.0, 20.0});
    const FrameInterval refresh = 16ms;
    const FrameInterval phase = 5ms;
    require(window.set_display_timing(DisplayTiming::fixed_rate(refresh, FrameTime{phase})), "a rate is accepted");
    (*probe).begin(1ms);

    // Stopped.
    (*(*probe).ticker).start();
    static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
    static_cast<void>(present(*probe));
    (*(*probe).ticker).stop();
    const int stopped_at = (*probe).ticks;
    static_cast<void>(window.poll_frame_schedule(FrameClock::now() + 100ms));
    require(window.next_wake().absent() && (*probe).ticks == stopped_at && !(*(*probe).ticker).enabled(),
            "a stopped ticker holds no wake and gives no tick");

    // Occluded: resting, with no wake; shown again, on the grid.
    (*(*probe).ticker).start();
    window.set_occluded(true, FrameClock::now());
    require(window.next_wake().absent() && (*(*probe).ticker).enabled() && !window.wants_display_frames(),
            "in an occluded window the ticker rests and holds no wake");
    static_cast<void>(window.poll_frame_schedule(FrameClock::now() + 200ms));
    require((*probe).ticks == stopped_at && (*probe).drawn == stopped_at,
            "an occluded window's ticker gives no tick and draws nothing");
    window.set_occluded(false, FrameClock::now());
    const FrameTime resumed = armed_wake(window);
    require((resumed.time_since_epoch() - phase) % refresh == FrameInterval::zero() && resumed > FrameClock::now() - refresh,
            "shown again, the ticker resumes on the display's grid");
    static_cast<void>(window.poll_frame_schedule(resumed));
    require((*probe).ticks == stopped_at + 1 && (*probe).last_tick.elapsed == FrameInterval::zero(),
            "the first tick after start counts no elapsed time");
    static_cast<void>(present(*probe));

    // Hidden owner: one tick finds it hidden and rests; its paint resumes it.
    (*probe).visible = false;
    static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
    const int hidden_at = (*probe).ticks;
    require(window.next_wake().absent() && (*(*probe).ticker).counts().rests == 1U &&
                (*(*probe).ticker).enabled() && !(*(*probe).ticker).ticking(),
            "a hidden owner's ticker rests, holding no wake");
    (*probe).visible = true;
    (*(*probe).ticker).note_painted();
    require((*(*probe).ticker).ticking(), "the owner's paint starts a resting ticker");
    static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
    require((*probe).ticks == hidden_at + 1 && (*probe).last_tick.elapsed == FrameInterval::zero(),
            "after a rest for a hidden owner the first tick counts no elapsed time");
    static_cast<void>(present(*probe));

    // The content rests: the producer stops its ticker from the tick.
    (*probe).moving = false;
    const int drawn_before = (*probe).drawn;
    static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
    static_cast<void>(window.poll_frame_schedule(FrameClock::now() + 100ms));
    require(window.next_wake().absent() && (*probe).drawn == drawn_before && !(*(*probe).ticker).enabled(),
            "content at rest draws nothing and holds no wake");

    // A scheduled change: start_at holds no earlier wake.
    (*probe).moving = true;
    const FrameTime later = FrameClock::now() + 250ms;
    (*(*probe).ticker).start_at(later);
    const FrameTime due = armed_wake(window);
    require(due >= later && due - later <= refresh && (due.time_since_epoch() - phase) % refresh == FrameInterval::zero(),
            "start_at ticks at the first grid point after its deadline");
    (*(*probe).ticker).stop();
}


// A glide a producer steps by display time: one unit a millisecond toward
// its target; the probe stops its ticker once it arrives.
struct Glide {
    SurfaceProbe* probe{};
    double position{};
    double target{};
    int moves{};
};

struct GlideStep {
    Glide* glide{};
    void operator()(const LiveTick& tick) const {
        Glide& moving = *glide;
        const double step = std::chrono::duration<double, std::milli>(tick.elapsed).count();
        moving.position = std::min(moving.target, moving.position + step);
        ++moving.moves;
        (*moving.probe).moving = moving.position < moving.target;
    }
};

// Input-driven motion on a ticker that rested: the owner hidden and shown
// again with no paint, or a change that calls start() while it rests, ticks
// at the next refresh, and the motion runs on each refresh to rest.
void test_ticker_motion_started_by_input_runs_to_rest() {
    std::shared_ptr<SurfaceProbe> probe = make_control<SurfaceProbe>(StableId("live_ticker.input"));
    (*probe).set_requested_bounds({0.0, 0.0, 40.0, 20.0});
    Window window(probe, {40.0, 20.0});
    const FrameInterval refresh = 16ms;
    const FrameInterval phase = 3ms;
    require(window.set_display_timing(DisplayTiming::fixed_rate(refresh, FrameTime{phase})), "a rate is accepted");
    (*probe).begin(16ms);
    (*(*probe).ticker).start();
    static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
    static_cast<void>(present(*probe));

    // Hidden: the next tick rests. Shown again, with no paint: the next
    // refresh ticks.
    (*probe).visible = false;
    static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
    require(window.next_wake().absent() && (*(*probe).ticker).counts().rests == 1U, "a hidden owner rests");
    (*probe).visible = true;
    require((*(*probe).ticker).ticking(), "the owner shown again resumes its ticker without a paint");
    const int shown_at = (*probe).ticks;
    const FrameTime shown_due = armed_wake(window);
    require(shown_due > FrameClock::now() - refresh && shown_due - FrameClock::now() <= refresh,
            "the resumed ticker ticks at the next refresh");
    static_cast<void>(window.poll_frame_schedule(shown_due));
    require((*probe).ticks == shown_at + 1, "the owner shown again ticks once at the next refresh");
    static_cast<void>(present(*probe));

    // Hidden again; a change calls start() while it rests: nothing while
    // the owner is hidden, a tick at the next refresh once it is visible.
    (*probe).visible = false;
    static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
    (*(*probe).ticker).start();
    require(!(*(*probe).ticker).ticking() && window.next_wake().absent(),
            "start() while the owner is hidden still holds no wake");

    // Input moves the content a set distance at a set speed; the producer
    // steps it by display time, and stops its ticker when it arrives.
    Glide glide{};
    glide.probe = probe.get();
    SubscriptionToken stepping = (*(*probe).ticker).tick().subscribe(
        Event<const LiveTick&>::Callback(GlideStep{&glide}));
    (*probe).visible = true;
    glide.target = 160.0;
    (*probe).moving = true;
    (*(*probe).ticker).start();
    const int input_at = (*probe).ticks;
    for (int refresh_index = 0; refresh_index < 40 && (*(*probe).ticker).enabled(); ++refresh_index) {
        static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
        static_cast<void>(present(*probe));
    }
    require(glide.position == glide.target, "motion started by input runs to its end");
    // 160 units at one unit a millisecond is ten 16 ms refreshes after the
    // first tick, which counts no elapsed time; one more tick finds it at
    // rest and stops the ticker.
    require((*probe).ticks - input_at == 12 && glide.moves == 12,
            "the motion ticks once a refresh from the next refresh until it rests");
    require(!(*(*probe).ticker).enabled() && window.next_wake().absent(), "at rest it holds no wake");
    stepping.disconnect();
}

// The container a probe sits in, so an ancestor can hide it.
class Holder final : public Control {
public:
    explicit Holder(StableId id) : Control(std::move(id)) {}
};

// A directly presented surface: the window takes each frame and nothing
// paints the probe. The ticker runs as long as the probe is visible, and an
// ancestor hiding and showing it rests and resumes it with no paint.
void test_ticker_runs_without_its_controls_paint() {
    std::shared_ptr<Holder> holder = make_control<Holder>(StableId("live_ticker.holder"));
    std::shared_ptr<SurfaceProbe> probe = make_control<SurfaceProbe>(StableId("live_ticker.direct"));
    (*probe).set_requested_bounds({0.0, 0.0, 40.0, 20.0});
    (*holder).add_child(probe);
    Window window(holder, {40.0, 20.0});
    const FrameInterval refresh = 16ms;
    require(window.set_display_timing(DisplayTiming::fixed_rate(refresh, FrameTime{4ms})), "a rate is accepted");
    (*probe).begin(16ms);
    (*(*probe).ticker).start();

    constexpr int refreshes = 300;
    for (int refresh_index = 0; refresh_index < refreshes; ++refresh_index) {
        static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
        static_cast<void>(present(*probe));
    }
    require((*probe).ticks == refreshes && (*probe).drawn == refreshes && (*(*probe).ticker).ticking(),
            "a directly presented surface ticks every refresh while visible, with no paint of its control");

    // An ancestor hides the probe: the next tick rests, holding no wake.
    (*holder).visible = false;
    static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
    require(window.next_wake().absent() && (*(*probe).ticker).counts().rests == 1U && (*(*probe).ticker).enabled(),
            "hidden by an ancestor, the ticker rests");
    // Shown again, with no paint and no start(): it ticks at the next refresh.
    (*holder).visible = true;
    require((*(*probe).ticker).ticking(), "the ancestor shown again resumes the ticker without a paint");
    const int shown_at = (*probe).ticks;
    for (int refresh_index = 0; refresh_index < 60; ++refresh_index) {
        static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
        static_cast<void>(present(*probe));
    }
    require((*probe).ticks == shown_at + 60, "and runs on every refresh after");
    (*(*probe).ticker).stop();
}

} // namespace

int main() {
    try {
        test_ticker_draws_at_most_one_frame_per_refresh();
        test_ticker_holds_back_for_an_untaken_frame();
        test_ticker_rests_when_idle_or_hidden();
        test_ticker_motion_started_by_input_runs_to_rest();
        test_ticker_runs_without_its_controls_paint();
        std::cout << "gui_forms_live_surface_ticker_tests: all tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "gui_forms_live_surface_ticker_tests: " << error.what() << '\n';
        return 1;
    }
}
