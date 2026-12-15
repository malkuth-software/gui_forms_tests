// GUI.Forms preview availability (PublicationGate, PublicationHandle,
// FramePublication): the producer holds a need to publish open, the host
// grants one opportunity whenever it can take a frame, and neither side can
// demand (owner, 2026-12-11 and 2026-12-12). The classes hunted here:
// - a producer granted more than once for one display frame, at any display
//   rate or input rate (hundreds of previews sent at intervals too small to
//   see: Plan Paint's rectangle, 2026-12-12);
// - an idle producer that is granted, or costs a wake;
// - a producer that outlived its control or its window and is granted;
// - a producer that forces a paint, or a host that pulls content without a
//   need;
// - a grant that propagates into more than one paint of its damage.
// The pacer's half of the same gate is in live_surface_pacer_tests.cpp.

#include "gui_forms/animation.hpp"
#include "gui_forms/basic_controls.hpp"
#include "gui_forms/scheduler/publication_gate/publication_gate.hpp"
#include "gui_forms/window.hpp"
#include "support/frame_wake.hpp"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <map>
#include <memory>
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

FrameInterval period_of(int hz) {
    const FrameInterval period = std::chrono::duration_cast<FrameInterval>(std::chrono::nanoseconds(1'000'000'000 / hz));
    return period;
}

// -- the gate alone -------------------------------------------------------

void gate_refuses_without_a_need() {
    PublicationGate gate(PublicationMode::retained);
    const FrameTime start{std::chrono::seconds(5)};
    for (int frame = 0; frame < 1000; ++frame) {
        require(!gate.wants_opportunity(), "a gate at rest asks the host for nothing");
        require(!gate.grant(start + 16ms * frame), "the host cannot pull without a need");
    }
    require(gate.grants() == 0U, "an idle producer receives zero grants");

    gate.need();
    require(gate.grants() == 0U && !gate.outstanding(), "a need grants nothing by itself");
    const PublicationTicket first = gate.grant(start);
    require(static_cast<bool>(first) && !gate.needed(), "a retained grant answers the need it found");
    gate.need();
    require(!gate.wants_opportunity() && !gate.grant(start + 16ms),
            "a newer need waits behind the outstanding grant");
    require(!gate.release(PublicationTicket{}) && !gate.release(PublicationTicket{first.value + 1U}),
            "only the outstanding ticket releases");
    require(gate.release(first) && !gate.release(first), "a ticket releases once");
    require(!gate.grant(start), "the frame already granted is not granted again");
    const PublicationTicket second = gate.grant(start + 16ms);
    require(static_cast<bool>(second) && second.value != first.value, "tickets are never reused");

    gate.revoke();
    require(!gate.needed() && !gate.outstanding() && !gate.release(second),
            "a revoke ends the need and the outstanding grant for good");
    gate.need();
    require(!gate.grant(start + 16ms), "the frame guard survives a revoke");
    require(static_cast<bool>(gate.grant(start + 32ms)), "and the next frame is granted");

    PublicationGate continual(PublicationMode::continual);
    continual.need();
    const PublicationTicket shown = continual.grant(start);
    require(static_cast<bool>(shown) && continual.needed(), "a continual need stays open across grants");
    require(continual.release(shown) && static_cast<bool>(continual.grant(start + 16ms)), "and is granted each frame");
    continual.withdraw();
    require(!continual.wants_opportunity(), "withdrawn, it asks for nothing");
}

// A producer at `input_hz` and a host at `display_hz` that asks several
// times inside each refresh. An eager consumer releases inside the grant
// (a decline, or content taken at once); a latent one at the next refresh.
// Never two grants for one display frame, never more grants than frames.
void gate_grants_once_per_frame(int display_hz, int input_hz, PublicationMode mode, bool eager) {
    PublicationGate gate(mode);
    const FrameInterval refresh = period_of(display_hz);
    const FrameInterval input = period_of(input_hz);
    const FrameTime start{std::chrono::seconds(10)};
    const FrameTime end = start + std::chrono::seconds(1);
    std::map<FrameTime, int> per_frame;
    FrameTime next_input = start;
    PublicationTicket held{};
    int frames = 0;
    for (FrameTime vblank = start; vblank < end; vblank += refresh) {
        ++frames;
        if (!eager && held) {
            static_cast<void>(gate.release(held));
            held = PublicationTicket{};
        }
        // Input samples up to this refresh, each one replacing the last.
        while (next_input <= vblank) {
            gate.need();
            next_input += input;
        }
        for (int ask = 0; ask < 4; ++ask) {
            const PublicationTicket ticket = gate.grant(vblank);
            if (!ticket) {
                continue;
            }
            ++per_frame[vblank];
            if (eager) {
                static_cast<void>(gate.release(ticket));
                gate.need();
            } else {
                held = ticket;
            }
        }
    }
    std::uint64_t granted = 0U;
    for (const std::pair<const FrameTime, int>& entry : per_frame) {
        require(entry.second == 1, "no producer is granted more than once per display frame");
        granted += static_cast<std::uint64_t>(entry.second);
    }
    require(granted == gate.grants() && granted <= static_cast<std::uint64_t>(frames),
            "never more grants than display frames");
    require(granted > 0U, "an active producer is granted");
}

void gate_across_display_rates() {
    const int displays[] = {24, 30, 48, 50, 60, 75, 90, 120, 144, 165, 240, 360};
    const int inputs[] = {30, 125, 180, 500, 1000, 8000};
    for (const int display : displays) {
        for (const int input : inputs) {
            gate_grants_once_per_frame(display, input, PublicationMode::retained, true);
            gate_grants_once_per_frame(display, input, PublicationMode::retained, false);
            gate_grants_once_per_frame(display, input, PublicationMode::continual, true);
            gate_grants_once_per_frame(display, input, PublicationMode::continual, false);
        }
    }
}

// -- a control's publication on its window -------------------------------

struct Sample final {
    int value;
};

// A control whose preview follows submitted samples: each grant applies the
// newest sample and damages the control, or declines when `declining`.
class Probe final : public Control {
public:
    explicit Probe(StableId id) : Control(std::move(id)) {}

    using Publication = FramePublication<Probe, Sample>;

    void apply(Publication::Grant grant, FrameTime frame_time) {
        ++grants;
        last = grant.value.value;
        ++per_frame[frame_time];
        if (declining) {
            publication.release(grant.ticket);
            // A reentrant need inside the grant belongs to a later frame.
            static_cast<void>(publication.submit(Sample{last + 1}));
            return;
        }
        invalidate(Dirty::paint);
    }

    // What on_paint does; the tests call it as the window's paint would.
    void painted() {
        ++paints;
        const PublicationTicket seen = publication.outstanding();
        publication.note_painted(seen);
    }
    // The preview shows the applied sample, so each grant changes what is
    // drawn: retained presenting damages only what a paint changed.
    void on_paint(Painter& painter, Rect) override {
        const std::uint8_t shade = static_cast<std::uint8_t>(last % 256);
        painter.fill_rect(Rect{0.0, 0.0, 40.0, 20.0}, Color::rgba(shade, 0, 0));
        painted();
    }

    Publication publication{*this, &Probe::apply};
    std::map<FrameTime, int> per_frame;
    int grants{};
    int paints{};
    int last{};
    bool declining{};
};

std::shared_ptr<Probe> make_probe(const char* id) {
    std::shared_ptr<Probe> probe = make_control<Probe>(StableId(std::string_view(id)));
    (*probe).set_requested_bounds({0.0, 0.0, 40.0, 20.0});
    return probe;
}

void require_once_per_frame(const Probe& probe) {
    for (const std::pair<const FrameTime, int>& entry : probe.per_frame) {
        require(entry.second == 1, "no producer is granted more than once per display frame");
    }
}

// The newest sample wins, a grant is never synchronous, and the window
// grants at most once per display frame however often it is polled, for a
// consumer that paints each grant and one that declines each.
void window_grants_once_per_frame(int display_hz, bool declining) {
    const std::shared_ptr<Probe> probe = make_probe("publication.rates");
    Window window(probe, {40.0, 20.0});
    window.perform_layout();
    require(window.set_display_timing(DisplayTiming::fixed_rate(period_of(display_hz))), "fixed display timing");
    (*probe).declining = declining;
    int submitted = 0;
    for (int frame = 0; frame < 48; ++frame) {
        const int before = (*probe).grants;
        for (int sample = 0; sample < 6; ++sample) {
            ++submitted;
            require((*probe).publication.submit(Sample{submitted}), "a control in a window holds its need");
        }
        require((*probe).grants == before, "submit never calls the producer back");
        const FrameTime due = armed_wake(window);
        static_cast<void>(window.poll_frame_schedule(due));
        static_cast<void>(window.poll_frame_schedule(due));
        static_cast<void>(window.poll_frame_schedule(due + FrameInterval{1}));
        if (!declining) {
            require((*probe).last == submitted || (*probe).grants == before, "a grant applies the newest sample");
            (*probe).painted();
        }
    }
    require_once_per_frame(*probe);
    require((*probe).grants > 0, "an active producer is granted");
    require(static_cast<std::uint64_t>((*probe).grants) == (*probe).publication.grants(),
            "every grant reached the producer");
}

void window_across_display_rates() {
    const int displays[] = {30, 60, 120, 144, 240};
    for (const int display : displays) {
        window_grants_once_per_frame(display, false);
        window_grants_once_per_frame(display, true);
    }
}

// An idle producer receives zero grants and costs no wake; after its last
// grant is painted, nothing more is scheduled.
void idle_producer_costs_nothing() {
    const std::shared_ptr<Probe> probe = make_probe("publication.idle");
    Window window(probe, {40.0, 20.0});
    window.perform_layout();
    require(window.next_wake().absent(), "a window whose producer never submitted holds no wake");
    static_cast<void>(window.poll_frame_schedule(FrameClock::now() + 1s));
    require((*probe).grants == 0, "and grants nothing");

    require((*probe).publication.submit(Sample{1}), "submit");
    static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
    require((*probe).grants == 1 && (*probe).last == 1, "one grant for one need");
    (*probe).painted();
    require(window.next_wake().absent(), "a painted grant with no newer need leaves no wake");
    for (int frame = 0; frame < 30; ++frame) {
        static_cast<void>(window.poll_frame_schedule(FrameClock::now() + 16ms * (frame + 2)));
        (*probe).painted();
    }
    require((*probe).grants == 1, "an idle producer receives zero grants");
}

// Takes the window's damage as a host does before its paint, and paints
// it: with retained presenting the frame's describe runs the probe's
// on_paint inside take_damage; otherwise the probe is painted here, as the
// host's paint would. Returns whether there was damage.
bool take_and_paint(Window& window, Probe& probe) {
    const int before = probe.paints;
    const bool damaged = !window.take_damage().empty();
    if (damaged && probe.paints == before) {
        probe.painted();
    }
    return damaged;
}

// Neither side forces: a submit does not paint or damage, the host does not
// grant without a need, and a granted producer whose content was not taken
// (no paint) cannot obtain another grant by submitting.
void neither_side_forces() {
    const std::shared_ptr<Probe> probe = make_probe("publication.force");
    Window window(probe, {40.0, 20.0});
    window.perform_layout();
    static_cast<void>(take_and_paint(window, *probe));
    const int paints = (*probe).paints;
    require((*probe).publication.submit(Sample{1}), "submit");
    require((*probe).grants == 0 && (*probe).paints == paints, "a need neither calls back, nor paints");
    require(window.take_damage().empty() && (*probe).paints == paints, "nor damages");
    static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
    require((*probe).grants == 1, "the grant applies");
    for (int sample = 2; sample < 40; ++sample) {
        require((*probe).publication.submit(Sample{sample}), "submit behind an outstanding grant");
    }
    require(window.next_wake().absent(), "a producer behind an untaken grant cannot make the host wake");
    static_cast<void>(window.poll_frame_schedule(FrameClock::now() + 1s));
    require((*probe).grants == 1, "nor make it grant");
    require(take_and_paint(window, *probe), "the grant damages");
    // The released need takes the next display frame the gate has not
    // granted: the armed wake can still fall in the first grant's frame
    // (the host's clock has barely moved), and a frame already granted
    // keeps the request for the one after it.
    static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
    if ((*probe).grants == 1) {
        static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
    }
    require((*probe).grants == 2 && (*probe).last == 39, "the paint releases it, and the next grant is the newest");
}

// One grant yields at most one paint of its damage: the damage of a grant is
// taken once, and no second grant (and so no second damage) comes before it
// is painted, however often the host polls.
void bounded_propagation() {
    const std::shared_ptr<Probe> probe = make_probe("publication.bounded");
    Window window(probe, {40.0, 20.0});
    window.perform_layout();
    require(window.set_display_timing(DisplayTiming::fixed_rate(period_of(120))), "fixed display timing");
    static_cast<void>(take_and_paint(window, *probe));
    require((*probe).publication.submit(Sample{1}), "submit");
    static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
    require((*probe).grants == 1, "the need is granted");
    const FrameTime start = FrameClock::now();
    for (int frame = 1; frame < 20; ++frame) {
        // Two display frames (120 Hz) per step: one polled before the
        // grant's damage is taken, one after it is painted.
        const FrameTime step = start + 20ms * frame;
        // The host polls without taking the grant's damage: no second grant.
        require((*probe).publication.submit(Sample{frame + 1}), "submit");
        static_cast<void>(window.poll_frame_schedule(step));
        require((*probe).grants == frame, "no second grant before the first is painted");
        // The grant's damage is taken, and painted, once.
        require(take_and_paint(window, *probe), "the grant damages");
        require(window.take_damage().empty(), "and its damage is taken once");
        static_cast<void>(window.poll_frame_schedule(step + 10ms));
        require((*probe).grants == frame + 1 && (*probe).last == frame + 1,
                "the paint releases it, and the next grant is the newest");
    }
    require_once_per_frame(*probe);
}

// A producer that outlives its control or its window is never granted.
void dead_producers_are_never_granted() {
    // The window goes while a need is open.
    {
        const std::shared_ptr<Probe> probe = make_probe("publication.window-gone");
        std::unique_ptr<Window> window = std::make_unique<Window>(probe, Size{40.0, 20.0});
        (*window).perform_layout();
        require((*probe).publication.submit(Sample{1}), "submit");
        window.reset();
        require(!(*probe).publication.submit(Sample{2}), "a control whose window is gone holds no need");
        require((*probe).grants == 0 && !(*probe).publication.outstanding(), "and is never granted");
    }
    // The control leaves its window while a need is open.
    {
        const std::shared_ptr<Panel> root = make_control<Panel>(StableId("publication.root"));
        const std::shared_ptr<Probe> probe = make_probe("publication.detached");
        (*root).add_child(probe);
        Window window(root, {40.0, 20.0});
        window.perform_layout();
        require((*probe).publication.submit(Sample{1}), "submit");
        static_cast<void>((*root).remove_child((*probe).runtime_id()));
        static_cast<void>(window.poll_frame_schedule(FrameClock::now() + 1s));
        require((*probe).grants == 0, "a control that left its window is never granted there");
        require(!(*probe).publication.submit(Sample{2}), "nor holds a need outside a window");
        // Back in the same window: a fresh need, nothing from before.
        (*root).add_child(probe);
        window.perform_layout();
        require((*probe).publication.submit(Sample{3}), "a need in the window it came back to");
        static_cast<void>(window.poll_frame_schedule(armed_wake(window)));
        require((*probe).grants == 1 && (*probe).last == 3, "is granted the new content only");
    }
    // A handle that outlives its control.
    {
        PublicationHandle handle;
        int granted = 0;
        struct Count final {
            int* granted;
            void operator()(PublicationGrant) const { ++(*granted); }
        };
        std::shared_ptr<Panel> root = make_control<Panel>(StableId("publication.outlived"));
        std::unique_ptr<Window> window = std::make_unique<Window>(root, Size{40.0, 20.0});
        (*window).perform_layout();
        handle.bind(*root, PublicationMode::continual, PublicationHandle::Grant(Count{&granted}));
        require(handle.need() && handle.scheduled(), "a bound need is offered to the window");
        window.reset();
        root.reset();
        require(!handle.need() && !handle.scheduled() && !handle.outstanding(),
                "a handle whose control is gone holds no need and no request");
        require(granted == 0 && handle.grants() == 0U, "and is never granted");
    }
}

} // namespace

int main() {
    try {
        gate_refuses_without_a_need();
        gate_across_display_rates();
        window_across_display_rates();
        idle_producer_costs_nothing();
        neither_side_forces();
        bounded_propagation();
        dead_producers_are_never_granted();
    } catch (const std::exception& error) {
        std::cerr << "gui_forms_publication_tests: " << error.what() << '\n';
        return 1;
    }
    std::cout << "gui_forms_publication_tests: all tests passed\n";
    return 0;
}
