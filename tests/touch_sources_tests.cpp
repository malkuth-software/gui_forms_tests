// The touch sources every host feeds the shared touch rules from
// (touch_contact_rules.hpp), held against one another. The Linux hosts are
// handed contacts by the platform (XI2 touch ids, wl_touch ids, each
// contact its own begin, update and end); the macOS host reads a USB touch
// screen's own reports (touch_digitizer.hpp: one finger a report, the
// device's contact identifiers reused after a lift), gives each contact a
// GUI.Forms identity of its own and routes it to the view it landed on
// (touch_surface_routes.hpp). No platform header and no device, so tested
// on every platform; the panel itself is a hand check.
//
// Classes hunted:
//   - one sequence, two sources: every multi-contact sequence (taps,
//     double taps at the loosened touch measures, drags, holds, a hold
//     moved off, two-finger pans, spreads, turns, a second finger during a
//     drag, a third finger), under every settle and with and without
//     gestures, gives the same events through the macOS path as through
//     the contact path, compared event by event (pointer identities
//     compared by contact, not by value);
//   - identities: a contact's identity is never reused, whatever the
//     device reuses, and stays the contact's to its lift;
//   - scans: a contact a scan leaves out ends as lost, and a device that
//     sets the contact count in every report loses nothing;
//   - capture: a contact stays with the surface it landed on wherever it
//     moves, one that landed on none is refused to its lift, two fingers
//     on two surfaces are two single contacts, and a surface that goes
//     away refuses its contacts' later reports;
//   - one source, many windows: the process's one panel feeds every
//     window; each window's rules see only the contacts that landed on it,
//     a contact dragged onto another window stays with its own, two
//     fingers on one window still make its manipulation while a finger
//     rests on another, and a window that goes away mid-contact gets
//     nothing more;
//   - the panel's display: found by its EDID codes, by its resolution only
//     when exactly one display has it, never by a guess;
//   - echoes: a mouse event is a touch's echo only near a routed contact
//     touching or just lifted.

#include "src/host/touch/touch_contact_rules.hpp"
#include "src/host/touch/touch_digitizer.hpp"
#include "src/host/touch/touch_surface_routes.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace gui_forms;
using namespace gui_forms::host::touch_detail;

constexpr std::uint64_t millisecond = 1'000'000U;
// The surface the sequences run on: the whole panel (1280 x 800 window
// points over the panel's 1280 x 800 logical units).
constexpr TouchSurfaceToken panel_surface = 7U;
constexpr double panel_width = 1280.0;
constexpr double panel_height = 800.0;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

const TouchDigitizerLayout& waveshare_layout() {
    const TouchDigitizerLayout* const layout = touch_digitizer_layout_for(0x0EEFU, 0x0005U);
    require(layout != nullptr, "the WS170120's layout is known");
    return *layout;
}

// One finger as one scan names it: a scenario's finger number (each touch
// its own), touching or lifted, where.
struct FingerReport final {
    std::uint32_t finger{};
    bool tip{};
    double x{};
    double y{};
};

// One scan of the panel at a time, or (wake) the hold wake at that time.
struct Scan final {
    std::uint64_t milliseconds{};
    bool wake{};
    std::vector<FingerReport> fingers;
};

struct Scenario final {
    std::string name;
    std::vector<Scan> scans;
};

Scan scan(std::uint64_t milliseconds, std::vector<FingerReport> fingers) {
    Scan made{};
    made.milliseconds = milliseconds;
    made.fingers = std::move(fingers);
    return made;
}

Scan wake(std::uint64_t milliseconds) {
    Scan made{};
    made.milliseconds = milliseconds;
    made.wake = true;
    return made;
}

FingerReport at(std::uint32_t finger, double x, double y) {
    return FingerReport{finger, true, x, y};
}

FingerReport lift(std::uint32_t finger, double x, double y) {
    return FingerReport{finger, false, x, y};
}

std::vector<Scenario> scenarios() {
    std::vector<Scenario> all;
    all.push_back({"tap", {scan(0U, {at(1U, 400.0, 300.0)}), scan(40U, {at(1U, 402.0, 301.0)}),
                           scan(90U, {lift(1U, 402.0, 301.0)})}});
    // 30 units apart and 400 ms later: a double tap at the touch measures
    // (48 units, 500 ms), not at a mouse's.
    all.push_back({"double tap", {scan(0U, {at(1U, 400.0, 300.0)}), scan(60U, {lift(1U, 400.0, 300.0)}),
                                  scan(400U, {at(2U, 430.0, 330.0)}), scan(450U, {lift(2U, 430.0, 330.0)})}});
    all.push_back({"drag", {scan(0U, {at(1U, 400.0, 300.0)}), scan(50U, {at(1U, 431.0, 303.0)}),
                            scan(80U, {at(1U, 461.0, 305.0)}), scan(120U, {lift(1U, 461.0, 305.0)})}});
    all.push_back({"vertical drag", {scan(0U, {at(1U, 400.0, 300.0)}), scan(50U, {at(1U, 403.0, 331.0)}),
                                     scan(80U, {at(1U, 405.0, 371.0)}), scan(120U, {lift(1U, 405.0, 371.0)})}});
    all.push_back({"hold", {scan(0U, {at(1U, 400.0, 300.0)}), scan(300U, {at(1U, 404.0, 302.0)}), wake(800U),
                            scan(1000U, {lift(1U, 404.0, 302.0)})}});
    all.push_back({"early wake", {scan(0U, {at(1U, 400.0, 300.0)}), wake(500U), wake(800U),
                                  scan(900U, {lift(1U, 400.0, 300.0)})}});
    all.push_back({"hold moved off", {scan(0U, {at(1U, 400.0, 300.0)}), wake(800U),
                                      scan(900U, {at(1U, 441.0, 300.0)}), scan(1000U, {lift(1U, 441.0, 300.0)})}});
    all.push_back({"two-finger pan",
                   {scan(0U, {at(1U, 400.0, 300.0)}), scan(20U, {at(1U, 400.0, 300.0), at(2U, 500.0, 300.0)}),
                    scan(60U, {at(1U, 401.0, 341.0), at(2U, 501.0, 341.0)}),
                    scan(100U, {at(1U, 402.0, 381.0), at(2U, 502.0, 381.0)}),
                    scan(140U, {lift(1U, 402.0, 381.0), lift(2U, 502.0, 381.0)})}});
    all.push_back({"spread",
                   {scan(0U, {at(1U, 400.0, 300.0)}), scan(20U, {at(1U, 400.0, 300.0), at(2U, 500.0, 300.0)}),
                    scan(60U, {at(1U, 350.0, 300.0), at(2U, 550.0, 300.0)}),
                    scan(100U, {at(1U, 300.0, 300.0), at(2U, 600.0, 300.0)}),
                    scan(140U, {lift(1U, 300.0, 300.0), lift(2U, 600.0, 300.0)})}});
    all.push_back({"turn",
                   {scan(0U, {at(1U, 400.0, 300.0)}), scan(20U, {at(1U, 400.0, 300.0), at(2U, 500.0, 300.0)}),
                    scan(60U, {at(1U, 400.0, 300.0), at(2U, 497.0, 326.0)}),
                    scan(100U, {at(1U, 400.0, 300.0), at(2U, 487.0, 350.0)}),
                    scan(140U, {lift(1U, 400.0, 300.0), lift(2U, 487.0, 350.0)})}});
    // The first finger lifts while the second stays, then the second lifts.
    all.push_back({"one finger leaves",
                   {scan(0U, {at(1U, 400.0, 300.0)}), scan(20U, {at(1U, 400.0, 300.0), at(2U, 500.0, 300.0)}),
                    scan(60U, {lift(1U, 400.0, 300.0), at(2U, 500.0, 341.0)}),
                    scan(100U, {at(2U, 500.0, 381.0)}), scan(140U, {lift(2U, 500.0, 381.0)})}});
    all.push_back({"second finger during a drag",
                   {scan(0U, {at(1U, 400.0, 300.0)}), scan(50U, {at(1U, 441.0, 300.0)}),
                    scan(80U, {at(1U, 461.0, 300.0), at(2U, 600.0, 400.0)}),
                    scan(110U, {at(1U, 481.0, 300.0), at(2U, 620.0, 400.0)}),
                    scan(140U, {lift(1U, 481.0, 300.0), lift(2U, 620.0, 400.0)})}});
    all.push_back({"three fingers",
                   {scan(0U, {at(1U, 400.0, 300.0)}), scan(20U, {at(1U, 400.0, 300.0), at(2U, 500.0, 300.0)}),
                    scan(40U, {at(1U, 400.0, 300.0), at(2U, 500.0, 300.0), at(3U, 600.0, 300.0)}),
                    scan(80U, {at(1U, 401.0, 341.0), at(2U, 501.0, 341.0), at(3U, 601.0, 341.0)}),
                    scan(120U, {lift(1U, 401.0, 341.0), lift(2U, 501.0, 341.0), lift(3U, 601.0, 341.0)})}});
    // Two quick taps by two fingers in turn, each landing on the device's
    // contact 0 again.
    all.push_back({"taps in turn", {scan(0U, {at(1U, 200.0, 200.0)}), scan(50U, {lift(1U, 200.0, 200.0)}),
                                    scan(700U, {at(2U, 900.0, 600.0)}), scan(760U, {lift(2U, 900.0, 600.0)}),
                                    scan(1400U, {at(3U, 905.0, 603.0)}), scan(1450U, {lift(3U, 905.0, 603.0)})}});
    return all;
}

// A value to a thousandth, a negative zero made positive: one path's
// rounding may leave -0.000 where the other's has 0.000.
double tidy(double value) {
    const double rounded = std::round(value * 1000.0) / 1000.0;
    return rounded == 0.0 ? 0.0 : rounded;
}

// A report's events as lines, pointer identities by contact (the order
// each first appears), positions to a thousandth: the macOS path carries
// positions through a fraction of the panel and back.
class EventLog final {
public:
    void record(const TouchReport& report) {
        for (std::size_t index = 0U; index < report.pointer_count; ++index) {
            const PointerEvent& event = report.pointers[index];
            char line[200];
            static_cast<void>(std::snprintf(line, sizeof line,
                "pointer %d button %d at %.3f,%.3f wheel %.3f,%.3f unit %d phase %d contact %u source %d clicks %u t %llu",
                static_cast<int>(event.action), static_cast<int>(event.button), tidy(event.position.x), tidy(event.position.y),
                tidy(event.wheel_delta.x), tidy(event.wheel_delta.y), static_cast<int>(event.wheel_unit),
                static_cast<int>(event.wheel_phase), contact_of(event.pointer_id),
                static_cast<int>(pointer_source(event.pointer_id)), event.click_count,
                static_cast<unsigned long long>(event.timestamp_nanoseconds)));
            lines.emplace_back(line);
        }
        if (report.has_gesture) {
            const GestureEvent& gesture = report.gesture;
            char line[200];
            static_cast<void>(std::snprintf(line, sizeof line,
                "gesture %d phase %d at %.3f,%.3f scale %.3f turn %.3f moved %.3f,%.3f",
                static_cast<int>(gesture.kind), static_cast<int>(gesture.gesture_phase), tidy(gesture.position.x),
                tidy(gesture.position.y), tidy(gesture.scale), tidy(gesture.rotation_degrees),
                tidy(gesture.translation.x), tidy(gesture.translation.y)));
            lines.emplace_back(line);
        }
        if (report.ring_phase != TouchRingPhase::none) {
            char line[120];
            static_cast<void>(std::snprintf(line, sizeof line, "ring %d at %.3f,%.3f over %llu",
                                            static_cast<int>(report.ring_phase), tidy(report.ring_position.x),
                                            tidy(report.ring_position.y),
                                            static_cast<unsigned long long>(report.ring_nanoseconds)));
            lines.emplace_back(line);
        }
        if (report.has_context) {
            char line[120];
            static_cast<void>(std::snprintf(line, sizeof line, "context at %.3f,%.3f", tidy(report.context_position.x),
                                            tidy(report.context_position.y)));
            lines.emplace_back(line);
        }
        if (report.cancel_hold) {
            lines.emplace_back("cancel hold");
        }
        if (report.arm_hold) {
            char line[80];
            static_cast<void>(std::snprintf(line, sizeof line, "arm hold %llu",
                                            static_cast<unsigned long long>(report.hold_deadline_nanoseconds)));
            lines.emplace_back(line);
        }
    }

    std::vector<std::string> lines;

private:
    unsigned contact_of(std::uint32_t pointer_id) {
        const std::map<std::uint32_t, unsigned>::const_iterator found = contacts_.find(pointer_id);
        if (found != contacts_.end()) {
            return (*found).second;
        }
        const unsigned next = static_cast<unsigned>(contacts_.size());
        contacts_.emplace(pointer_id, next);
        return next;
    }

    std::map<std::uint32_t, unsigned> contacts_;
};

struct Conditions final {
    TouchAction settle{TouchAction::automatic};
    bool gestures{};
};

TouchSettings settings_for(const Conditions& conditions) {
    TouchSettings settings{};
    settings.gestures_requested = conditions.gestures;
    return settings;
}

// One sample into the rules, settled as a host settles a first contact.
void feed(TouchTracker& tracker, const Conditions& conditions, TouchSampleAction action, TouchContactSample sample,
          EventLog& log) {
    if (touch_contact_settles(tracker, action, sample)) {
        sample.touch_action = conditions.settle;
    }
    const TouchReport report = touch_sample(tracker, settings_for(conditions), action, sample, Modifier::none);
    log.record(report);
}

void feed_wake(TouchTracker& tracker, std::uint64_t milliseconds, EventLog& log) {
    if (!tracker.hold_pending) {
        return;
    }
    const TouchReport report = touch_hold_elapsed(tracker, milliseconds * millisecond);
    log.record(report);
}

// The contact path, as the X11 and Wayland hosts read their platform's
// contacts: each finger its own id, a begin, its updates and an end.
std::vector<std::string> through_contacts(const Scenario& scenario, const Conditions& conditions) {
    EventLog log;
    TouchTracker tracker{};
    std::map<std::uint32_t, bool> touching;
    for (const Scan& step : scenario.scans) {
        if (step.wake) {
            feed_wake(tracker, step.milliseconds, log);
            continue;
        }
        for (const FingerReport& finger : step.fingers) {
            const bool known = touching.count(finger.finger) != 0U;
            if (!finger.tip && !known) {
                continue;
            }
            const TouchSampleAction action = !finger.tip ? TouchSampleAction::up
                                             : known      ? TouchSampleAction::update
                                                          : TouchSampleAction::down;
            TouchContactSample sample{};
            // An XI2 touch id: the platform's own numbering.
            sample.pointer_id = 9000U + finger.finger;
            sample.kind = TouchContactKind::touch;
            sample.in_contact = finger.tip;
            sample.position = Point{finger.x, finger.y};
            sample.timestamp_nanoseconds = step.milliseconds * millisecond;
            feed(tracker, conditions, action, sample, log);
            if (finger.tip) {
                touching[finger.finger] = true;
            } else {
                touching.erase(finger.finger);
            }
        }
    }
    return log.lines;
}

// The WS170120's report for one finger: tip, contact, pressure, X, Y,
// scan time, contact count.
std::array<std::uint8_t, 10> panel_report(bool tip, std::uint32_t device_contact, double x, double y,
                                          std::uint32_t count, std::uint64_t milliseconds) {
    const std::uint32_t raw_x = static_cast<std::uint32_t>(std::lround(x));
    const std::uint32_t raw_y = static_cast<std::uint32_t>(std::lround(y));
    const std::uint32_t scan_time = static_cast<std::uint32_t>(milliseconds * 10U) & 0xFFFFU;
    std::array<std::uint8_t, 10> bytes{};
    bytes[0] = tip ? 0x01U : 0x00U;
    bytes[1] = static_cast<std::uint8_t>(device_contact);
    bytes[2] = tip ? 0x40U : 0x00U;
    bytes[3] = static_cast<std::uint8_t>(raw_x & 0xFFU);
    bytes[4] = static_cast<std::uint8_t>(raw_x >> 8U);
    bytes[5] = static_cast<std::uint8_t>(raw_y & 0xFFU);
    bytes[6] = static_cast<std::uint8_t>(raw_y >> 8U);
    bytes[7] = static_cast<std::uint8_t>(scan_time & 0xFFU);
    bytes[8] = static_cast<std::uint8_t>(scan_time >> 8U);
    bytes[9] = static_cast<std::uint8_t>(count);
    return bytes;
}

// The panel's side of a scenario: which device contact each finger holds
// (the lowest free, reused after a lift, as digitizers number them).
class PanelFingers final {
public:
    std::uint32_t device_contact(std::uint32_t finger) {
        const std::map<std::uint32_t, std::uint32_t>::const_iterator found = held_.find(finger);
        if (found != held_.end()) {
            return (*found).second;
        }
        std::uint32_t candidate = 0U;
        bool taken = true;
        while (taken) {
            taken = false;
            for (const std::pair<const std::uint32_t, std::uint32_t>& entry : held_) {
                if (entry.second == candidate) {
                    taken = true;
                    ++candidate;
                    break;
                }
            }
        }
        held_.emplace(finger, candidate);
        return candidate;
    }

    void lifted(std::uint32_t finger) { held_.erase(finger); }

private:
    std::map<std::uint32_t, std::uint32_t> held_;
};

// The macOS path: the panel's reports (hybrid: the count in each scan's
// first report), the digitizer's contacts, the route to the surface the
// contact landed on, then the rules on that surface's tracker with the
// position the view gets.
std::vector<std::string> through_panel(const Scenario& scenario, const Conditions& conditions) {
    EventLog log;
    const TouchDigitizerLayout& layout = waveshare_layout();
    TouchDigitizerContacts contacts{};
    TouchRoutes routes{};
    TouchTracker tracker{};
    PanelFingers fingers;
    for (const Scan& step : scenario.scans) {
        if (step.wake) {
            feed_wake(tracker, step.milliseconds, log);
            continue;
        }
        for (std::size_t index = 0U; index < step.fingers.size(); ++index) {
            const FingerReport& finger = step.fingers[index];
            const std::uint32_t count = index == 0U ? static_cast<std::uint32_t>(step.fingers.size()) : 0U;
            const std::uint32_t device_contact = fingers.device_contact(finger.finger);
            const std::array<std::uint8_t, 10> bytes =
                panel_report(finger.tip, device_contact, finger.x, finger.y, count, step.milliseconds);
            if (!finger.tip) {
                fingers.lifted(finger.finger);
            }
            const std::optional<TouchDigitizerReport> read =
                read_touch_digitizer_report(layout, 1U, std::span<const std::uint8_t>{bytes});
            require(read.has_value(), scenario.name + ": the panel's report reads");
            const TouchDigitizerSamples samples = touch_digitizer_report(contacts, layout, *read);
            for (std::size_t sample_index = 0U; sample_index < samples.count; ++sample_index) {
                const TouchDigitizerSample& taken = samples.samples[sample_index];
                const TouchSurfaceToken surface = route_touch_sample(routes, taken, panel_surface);
                if (surface != panel_surface) {
                    continue;
                }
                TouchContactSample sample{};
                sample.pointer_id = taken.identity;
                sample.kind = TouchContactKind::touch;
                sample.in_contact =
                    taken.action == TouchSampleAction::down || taken.action == TouchSampleAction::update;
                sample.position = Point{taken.x_fraction * panel_width, taken.y_fraction * panel_height};
                sample.timestamp_nanoseconds = step.milliseconds * millisecond;
                feed(tracker, conditions, taken.action, sample, log);
            }
        }
    }
    return log.lines;
}

std::string describe(const Conditions& conditions) {
    return "settle " + std::to_string(static_cast<int>(conditions.settle)) +
           (conditions.gestures ? " with gestures" : " without gestures");
}

void test_one_sequence_two_sources() {
    const std::array<TouchAction, 7> settles{
        TouchAction::automatic, TouchAction::none, TouchAction::pan_x, TouchAction::pan_y,
        TouchAction::pan_x | TouchAction::pan_y, TouchAction::pinch_zoom, touch_action_all};
    std::size_t compared = 0U;
    for (const Scenario& scenario : scenarios()) {
        for (const TouchAction settle : settles) {
            for (const bool gestures : {false, true}) {
                Conditions conditions{};
                conditions.settle = settle;
                conditions.gestures = gestures;
                const std::vector<std::string> contacts = through_contacts(scenario, conditions);
                const std::vector<std::string> panel = through_panel(scenario, conditions);
                const std::string where = scenario.name + ", " + describe(conditions);
                require(!contacts.empty(), where + ": the sequence makes events");
                const std::size_t shorter = std::min(contacts.size(), panel.size());
                for (std::size_t index = 0U; index < shorter; ++index) {
                    require(contacts[index] == panel[index], where + ": event " + std::to_string(index) +
                                                                 " differs: contacts '" + contacts[index] +
                                                                 "', panel '" + panel[index] + "'");
                }
                require(contacts.size() == panel.size(),
                        where + ": the panel gives " + std::to_string(panel.size()) + " events, the contacts " +
                            std::to_string(contacts.size()));
                ++compared;
            }
        }
    }
    require(compared == scenarios().size() * settles.size() * 2U, "every sequence ran under every condition");
}

bool has_line(const std::vector<std::string>& lines, const std::string& start) {
    for (const std::string& line : lines) {
        if (line.rfind(start, 0U) == 0U) {
            return true;
        }
    }
    return false;
}

std::size_t count_lines(const std::vector<std::string>& lines, const std::string& start) {
    std::size_t count = 0U;
    for (const std::string& line : lines) {
        if (line.rfind(start, 0U) == 0U) {
            ++count;
        }
    }
    return count;
}

const Scenario& scenario_named(std::vector<Scenario>&& all, const std::string& name) = delete;
const Scenario& scenario_named(const std::vector<Scenario>& all, const std::string& name) {
    for (const Scenario& scenario : all) {
        if (scenario.name == name) {
            return scenario;
        }
    }
    throw std::runtime_error("no scenario " + name);
}

// What the panel's sequences become (the macOS path; the contact path is
// the same by the test above): the owner's touch rulings hold on the Mac.
void test_the_panel_follows_the_touch_rulings() {
    const std::vector<Scenario> all = scenarios();
    Conditions plain{};
    plain.settle = TouchAction::pan_x | TouchAction::pan_y;
    Conditions pinching{};
    pinching.settle = touch_action_all;
    pinching.gestures = true;

    const std::vector<std::string> tap = through_panel(scenario_named(all, "tap"), plain);
    require(count_lines(tap, "pointer 1 button 1") == 1U && count_lines(tap, "pointer 2 button 1") == 1U,
            "a tap is one primary press and release");
    const std::vector<std::string> taps = through_panel(scenario_named(all, "double tap"), plain);
    require(has_line(taps, "pointer 1 button 1 at 430.000,330.000"), "the second tap presses where it touched");
    bool doubled = false;
    for (const std::string& line : taps) {
        if (line.rfind("pointer 1 button 1 at 430.000,330.000", 0U) == 0U && line.find("clicks 2") != std::string::npos) {
            doubled = true;
        }
    }
    require(doubled, "two taps 30 units and 400 ms apart are a double tap at the touch measures");

    const std::vector<std::string> pan = through_panel(scenario_named(all, "two-finger pan"), plain);
    require(has_line(pan, "pointer 3") && !has_line(pan, "gesture"),
            "two fingers pan by default: wheels, never a magnify");
    const std::vector<std::string> spread = through_panel(scenario_named(all, "spread"), plain);
    require(!has_line(spread, "gesture"), "a spread where nothing declares the pinch is no pinch");
    const std::vector<std::string> pinch = through_panel(scenario_named(all, "spread"), pinching);
    require(has_line(pinch, "gesture"), "a spread on a control that takes gestures and declares the pinch pinches");
    const std::vector<std::string> turn = through_panel(scenario_named(all, "turn"), pinching);
    require(has_line(turn, "gesture"), "and so does a turn");

    const std::vector<std::string> hold = through_panel(scenario_named(all, "hold"), plain);
    require(has_line(hold, "ring 1 at 400.000,300.000 over 800000000"), "a contact shows the growing ring");
    require(has_line(hold, "ring 2"), "held still to the hold time, the ring completes");
    require(has_line(hold, "context at 404.000,302.000") && !has_line(hold, "pointer"),
            "and the lift is the context request, with no press");
    const std::vector<std::string> moved = through_panel(scenario_named(all, "hold moved off"), plain);
    require(has_line(moved, "ring 3") && !has_line(moved, "context"),
            "moving past the slop after the ring completed closes it and makes no request");
}

// Identities: never reused, whatever the device reuses, kept to the lift.
void test_identities_are_never_reused() {
    const TouchDigitizerLayout& layout = waveshare_layout();
    TouchDigitizerContacts contacts{};
    std::uint32_t last = 0U;
    for (std::uint32_t touch = 0U; touch < 1000U; ++touch) {
        TouchDigitizerReport down{};
        down.tip = true;
        down.device_contact = 0U;
        down.x = 640U;
        down.y = 400U;
        down.contact_count = 1U;
        const TouchDigitizerSamples landed = touch_digitizer_report(contacts, layout, down);
        require(landed.count == 1U && landed.samples[0].action == TouchSampleAction::down,
                "each touch of the device's contact 0 lands a contact");
        require(landed.samples[0].identity > last, "its identity is new, never one issued before");
        last = landed.samples[0].identity;
        const TouchDigitizerSamples moved = touch_digitizer_report(contacts, layout, down);
        require(moved.count == 1U && moved.samples[0].identity == last, "and the contact keeps it while it moves");
        TouchDigitizerReport up = down;
        up.tip = false;
        const TouchDigitizerSamples lifted = touch_digitizer_report(contacts, layout, up);
        require(lifted.count == 1U && lifted.samples[0].action == TouchSampleAction::up &&
                    lifted.samples[0].identity == last,
                "and to its lift");
    }
    TouchDigitizerContacts spent{};
    spent.next_identity = contact_identity_mask + 1U;
    TouchDigitizerReport down{};
    down.tip = true;
    down.contact_count = 1U;
    require(touch_digitizer_report(spent, layout, down).count == 0U,
            "spent identities take no contact rather than wrap");
    TouchDigitizerContacts many{};
    for (std::uint32_t finger = 0U; finger < 11U; ++finger) {
        TouchDigitizerReport report{};
        report.tip = true;
        report.device_contact = finger;
        report.contact_count = finger == 0U ? 11U : 0U;
        const TouchDigitizerSamples samples = touch_digitizer_report(many, layout, report);
        require(samples.count == (finger < touch_digitizer_contact_capacity ? 1U : 0U),
                "ten fingers land, an eleventh is ignored");
    }
}

TouchDigitizerReport finger_report(std::uint32_t device_contact, bool tip, std::uint32_t count) {
    TouchDigitizerReport report{};
    report.tip = tip;
    report.device_contact = device_contact;
    report.x = 100U + device_contact * 100U;
    report.y = 200U;
    report.contact_count = count;
    return report;
}

// Scans: a contact a whole scan leaves out ends as lost; a device that sets
// the count in every report of a scan loses nothing.
void test_scans_find_lost_contacts() {
    const TouchDigitizerLayout& layout = waveshare_layout();
    {
        TouchDigitizerContacts contacts{};
        static_cast<void>(touch_digitizer_report(contacts, layout, finger_report(0U, true, 2U)));
        static_cast<void>(touch_digitizer_report(contacts, layout, finger_report(1U, true, 0U)));
        // The next scan names only contact 0: contact 1's lift was lost.
        static_cast<void>(touch_digitizer_report(contacts, layout, finger_report(0U, true, 1U)));
        const TouchDigitizerSamples next = touch_digitizer_report(contacts, layout, finger_report(0U, true, 1U));
        require(next.count == 2U && next.samples[0].action == TouchSampleAction::capture_lost &&
                    next.samples[1].action == TouchSampleAction::update,
                "a contact a whole scan left out ends as lost before the next scan's report");
    }
    {
        TouchDigitizerContacts contacts{};
        for (std::uint32_t round = 0U; round < 20U; ++round) {
            const TouchDigitizerSamples first = touch_digitizer_report(contacts, layout, finger_report(0U, true, 2U));
            const TouchDigitizerSamples second = touch_digitizer_report(contacts, layout, finger_report(1U, true, 2U));
            require(first.count == 1U && second.count == 1U &&
                        first.samples[0].action != TouchSampleAction::capture_lost &&
                        second.samples[0].action != TouchSampleAction::capture_lost,
                    "a device that sets the count in every report of a scan loses no contact");
        }
    }
    {
        TouchDigitizerContacts contacts{};
        static_cast<void>(touch_digitizer_report(contacts, layout, finger_report(0U, true, 2U)));
        static_cast<void>(touch_digitizer_report(contacts, layout, finger_report(1U, true, 0U)));
        const TouchDigitizerSamples gone = touch_digitizer_lost(contacts);
        require(gone.count == 2U && gone.samples[0].action == TouchSampleAction::capture_lost &&
                    gone.samples[1].action == TouchSampleAction::capture_lost,
                "a panel that goes away ends every contact as lost");
    }
    // A lost contact through the rules: a pressed button is released, so
    // nothing stays pressed.
    {
        TouchDigitizerContacts contacts{};
        TouchTracker tracker{};
        const TouchSettings settings{};
        TouchDigitizerReport report = finger_report(0U, true, 1U);
        TouchDigitizerSamples samples = touch_digitizer_report(contacts, layout, report);
        TouchContactSample sample{};
        sample.pointer_id = samples.samples[0].identity;
        sample.in_contact = true;
        sample.touch_action = TouchAction::none;
        sample.position = Point{100.0, 200.0};
        static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, sample, Modifier::none));
        sample.position = Point{160.0, 200.0};
        const TouchReport pressed = touch_sample(tracker, settings, TouchSampleAction::update, sample, Modifier::none);
        require(pressed.pointer_count == 2U && pressed.pointers[0].action == PointerAction::down,
                "a drag presses");
        samples = touch_digitizer_lost(contacts);
        require(samples.count == 1U, "the panel loses the contact");
        const TouchReport released =
            touch_sample(tracker, settings, samples.samples[0].action, sample, Modifier::none);
        require(released.pointer_count == 1U && released.pointers[0].action == PointerAction::up,
                "and the rules release its button");
    }
}

void test_reports_read_by_layout() {
    const TouchDigitizerLayout& layout = waveshare_layout();
    const std::array<std::uint8_t, 10> bytes = panel_report(true, 3U, 1280.0, 0.0, 1U, 5U);
    const std::optional<TouchDigitizerReport> read =
        read_touch_digitizer_report(layout, 1U, std::span<const std::uint8_t>{bytes});
    require(read.has_value() && (*read).tip && (*read).device_contact == 3U && (*read).x == 1280U &&
                (*read).y == 0U && (*read).contact_count == 1U,
            "the WS170120's ten bytes read as tip, contact, X, Y and count");
    std::array<std::uint8_t, 11> with_id{};
    with_id[0] = 1U;
    for (std::size_t index = 0U; index < bytes.size(); ++index) {
        with_id[index + 1U] = bytes[index];
    }
    const std::optional<TouchDigitizerReport> prefixed =
        read_touch_digitizer_report(layout, 1U, std::span<const std::uint8_t>{with_id});
    require(prefixed.has_value() && (*prefixed).device_contact == 3U, "with its report ID first too");
    require(!read_touch_digitizer_report(layout, 2U, std::span<const std::uint8_t>{bytes}).has_value(),
            "another report ID is not a contact");
    require(!read_touch_digitizer_report(layout, 1U, std::span<const std::uint8_t>{bytes}.first(9U)).has_value(),
            "nor is a short report");
    TouchDigitizerReport far{};
    far.tip = true;
    far.x = 5000U;
    far.y = 400U;
    far.contact_count = 1U;
    TouchDigitizerContacts contacts{};
    const TouchDigitizerSamples samples = touch_digitizer_report(contacts, layout, far);
    require(samples.count == 1U && samples.samples[0].x_fraction == 1.0 && samples.samples[0].y_fraction == 0.5,
            "a position past the panel's extent is held to its edge");
    require(touch_digitizer_layout_for(0x0EEFU, 0x0006U) == nullptr, "an unknown panel has no layout");
}

TouchDigitizerSample digitizer_sample(TouchSampleAction action, std::uint32_t identity) {
    TouchDigitizerSample sample{};
    sample.action = action;
    sample.identity = identity;
    return sample;
}

// Capture: a contact belongs to the surface it landed on, to its lift.
void test_contacts_stay_with_their_surface() {
    constexpr TouchSurfaceToken left = 11U;
    constexpr TouchSurfaceToken right = 12U;
    TouchRoutes routes{};
    require(route_touch_sample(routes, digitizer_sample(TouchSampleAction::down, 1U), left) == left,
            "a contact goes to the surface it landed on");
    require(route_touch_sample(routes, digitizer_sample(TouchSampleAction::update, 1U), right) == left,
            "moved over another surface, it stays with its own: the landing surface is not read again");
    require(route_touch_sample(routes, digitizer_sample(TouchSampleAction::down, 2U), right) == right,
            "a second finger on another surface goes there");
    require(route_touch_sample(routes, digitizer_sample(TouchSampleAction::up, 1U), right) == left,
            "the lift goes where the contact landed");
    require(route_touch_sample(routes, digitizer_sample(TouchSampleAction::update, 1U), left) == 0U,
            "and the route is forgotten after it");
    require(route_touch_sample(routes, digitizer_sample(TouchSampleAction::down, 3U), 0U) == 0U,
            "a contact that landed on no surface goes nowhere");
    require(route_touch_sample(routes, digitizer_sample(TouchSampleAction::update, 3U), left) == 0U,
            "even when it moves onto one");
    require(route_touch_sample(routes, digitizer_sample(TouchSampleAction::up, 3U), left) == 0U,
            "to its lift");
    require(withdraw_touch_routes(routes, right) == 1U, "a surface that goes away withdraws its contact");
    require(route_touch_sample(routes, digitizer_sample(TouchSampleAction::update, 2U), right) == 0U &&
                route_touch_sample(routes, digitizer_sample(TouchSampleAction::up, 2U), right) == 0U,
            "whose later reports then go nowhere");

    // Two fingers on two surfaces are two single contacts: each surface's
    // rules see one finger and tap; neither sees a manipulation.
    TouchRoutes split{};
    TouchTracker on_left{};
    TouchTracker on_right{};
    const TouchSettings settings{};
    std::size_t taps = 0U;
    const std::array<std::pair<TouchSampleAction, std::uint32_t>, 4> sequence{{
        {TouchSampleAction::down, 1U}, {TouchSampleAction::down, 2U}, {TouchSampleAction::up, 1U},
        {TouchSampleAction::up, 2U}}};
    for (const std::pair<TouchSampleAction, std::uint32_t>& step : sequence) {
        const TouchSurfaceToken landed = step.second == 1U ? left : right;
        const TouchSurfaceToken surface = route_touch_sample(split, digitizer_sample(step.first, step.second), landed);
        TouchTracker& tracker = surface == left ? on_left : on_right;
        TouchContactSample sample{};
        sample.pointer_id = step.second;
        sample.in_contact = step.first == TouchSampleAction::down;
        sample.position = Point{50.0, 50.0};
        sample.timestamp_nanoseconds = 10U * millisecond;
        const TouchReport report = touch_sample(tracker, settings, step.first, sample, Modifier::none);
        require(!tracker.manipulating, "no surface makes a manipulation of fingers on two surfaces");
        if (report.pointer_count == 2U && report.pointers[1].action == PointerAction::up) {
            ++taps;
        }
    }
    require(taps == 2U, "each surface's finger taps");
}

// One process-wide source feeding two windows: the left half of the panel
// is window A, the right half window B. Hybrid reports (the count in each
// scan's first report) carry fingers on both at once.
struct TwoWindows final {
    static constexpr TouchSurfaceToken a = 21U;
    static constexpr TouchSurfaceToken b = 22U;
    TouchDigitizerContacts contacts{};
    TouchRoutes routes{};
    TouchTracker on_a{};
    TouchTracker on_b{};
    bool b_open{true};
    EventLog log_a;
    EventLog log_b;
};

TouchSurfaceToken window_under(const TwoWindows& windows, double x) {
    if (x < panel_width / 2.0) {
        return TwoWindows::a;
    }
    return windows.b_open ? TwoWindows::b : 0U;
}

void two_window_scan(TwoWindows& windows, std::uint64_t milliseconds, const std::vector<FingerReport>& fingers) {
    const TouchDigitizerLayout& layout = waveshare_layout();
    Conditions conditions{};
    conditions.settle = TouchAction::pan_x | TouchAction::pan_y;
    for (std::size_t index = 0U; index < fingers.size(); ++index) {
        const FingerReport& finger = fingers[index];
        const std::uint32_t count = index == 0U ? static_cast<std::uint32_t>(fingers.size()) : 0U;
        const std::array<std::uint8_t, 10> bytes =
            panel_report(finger.tip, finger.finger, finger.x, finger.y, count, milliseconds);
        const std::optional<TouchDigitizerReport> read =
            read_touch_digitizer_report(layout, 1U, std::span<const std::uint8_t>{bytes});
        require(read.has_value(), "the panel's report reads");
        const TouchDigitizerSamples samples = touch_digitizer_report(windows.contacts, layout, *read);
        for (std::size_t sample_index = 0U; sample_index < samples.count; ++sample_index) {
            const TouchDigitizerSample& taken = samples.samples[sample_index];
            const double x = taken.x_fraction * panel_width;
            const TouchSurfaceToken surface = route_touch_sample(windows.routes, taken, window_under(windows, x));
            if (surface == 0U) {
                continue;
            }
            require(surface == TwoWindows::a || windows.b_open, "nothing reaches a window that went away");
            TouchContactSample sample{};
            sample.pointer_id = taken.identity;
            sample.in_contact =
                taken.action == TouchSampleAction::down || taken.action == TouchSampleAction::update;
            // Each window's own coordinates: B's origin is the panel's middle.
            const double origin = surface == TwoWindows::a ? 0.0 : panel_width / 2.0;
            sample.position = Point{x - origin, taken.y_fraction * panel_height};
            sample.timestamp_nanoseconds = milliseconds * millisecond;
            TouchTracker& tracker = surface == TwoWindows::a ? windows.on_a : windows.on_b;
            EventLog& log = surface == TwoWindows::a ? windows.log_a : windows.log_b;
            feed(tracker, conditions, taken.action, sample, log);
        }
    }
}

void test_one_source_feeds_every_window() {
    {
        // A finger on each window at once: each window's finger taps; no
        // window sees a manipulation.
        TwoWindows windows;
        two_window_scan(windows, 0U, {at(0U, 300.0, 300.0), at(1U, 900.0, 300.0)});
        require(!windows.on_a.manipulating && !windows.on_b.manipulating,
                "two fingers on two windows are no manipulation");
        two_window_scan(windows, 60U, {lift(0U, 300.0, 300.0), lift(1U, 900.0, 300.0)});
        require(count_lines(windows.log_a.lines, "pointer 2 button 1") == 1U &&
                    count_lines(windows.log_b.lines, "pointer 2 button 1") == 1U,
                "each window's finger taps");
        require(has_line(windows.log_b.lines, "pointer 1 button 1 at 260.000,300.000"),
                "in that window's own coordinates");
    }
    {
        // A finger dragged from A across onto B stays with A, to its lift.
        TwoWindows windows;
        two_window_scan(windows, 0U, {at(0U, 500.0, 300.0)});
        two_window_scan(windows, 50U, {at(0U, 700.0, 300.0)});
        two_window_scan(windows, 90U, {at(0U, 900.0, 300.0)});
        two_window_scan(windows, 130U, {lift(0U, 900.0, 300.0)});
        require(windows.log_b.lines.empty(), "the window the finger crossed onto hears nothing of it");
        require(has_line(windows.log_a.lines, "pointer 3"), "the window it landed on pans with it");
        bool ended_there = false;
        for (const std::string& line : windows.log_a.lines) {
            if (line.rfind("pointer 3", 0U) == 0U && line.find("at 900.000,300.000") != std::string::npos) {
                ended_there = true;
            }
        }
        require(ended_there, "in its own coordinates, past its own edge");
    }
    {
        // Two fingers on A pan A while a finger rests on B.
        TwoWindows windows;
        two_window_scan(windows, 0U, {at(2U, 900.0, 300.0)});
        two_window_scan(windows, 20U, {at(2U, 900.0, 300.0), at(0U, 200.0, 300.0)});
        two_window_scan(windows, 40U, {at(2U, 900.0, 300.0), at(0U, 200.0, 300.0), at(1U, 300.0, 300.0)});
        require(windows.on_a.manipulating && !windows.on_b.manipulating,
                "the window with two fingers makes its manipulation; the other keeps its single finger");
        two_window_scan(windows, 80U, {at(2U, 900.0, 300.0), at(0U, 200.0, 341.0), at(1U, 300.0, 341.0)});
        require(has_line(windows.log_a.lines, "pointer 3"), "and the two fingers pan it");
    }
    {
        // A window that goes away mid-contact: its finger's later reports go
        // nowhere, the other window's go on.
        TwoWindows windows;
        two_window_scan(windows, 0U, {at(0U, 300.0, 300.0), at(1U, 900.0, 300.0)});
        require(withdraw_touch_routes(windows.routes, TwoWindows::b) == 1U, "B's contact is withdrawn with it");
        windows.b_open = false;
        windows.on_b = TouchTracker{};
        const std::size_t heard = windows.log_b.lines.size();
        two_window_scan(windows, 40U, {at(0U, 341.0, 300.0), at(1U, 941.0, 300.0)});
        two_window_scan(windows, 80U, {lift(0U, 341.0, 300.0), lift(1U, 941.0, 300.0)});
        require(windows.log_b.lines.size() == heard, "nothing more reaches the window that went away");
        require(has_line(windows.log_a.lines, "pointer 3"), "and A's finger goes on panning A");
        // B's finger lifted: a new finger on its place finds no window there.
        two_window_scan(windows, 120U, {at(1U, 900.0, 300.0)});
        require(windows.log_b.lines.size() == heard, "a new finger where B was lands on nothing");
    }
}

TouchDisplayCandidate display(std::uint32_t vendor, std::uint32_t model, double width, double height,
                              double scale) {
    TouchDisplayCandidate candidate{};
    candidate.edid_vendor = vendor;
    candidate.edid_model = model;
    candidate.width_points = width;
    candidate.height_points = height;
    candidate.width_pixels = width * scale;
    candidate.height_pixels = height * scale;
    return candidate;
}

// The panel's display: EDID codes first, resolution only when it names one.
void test_the_panel_finds_its_display() {
    TouchDigitizerLayout layout = waveshare_layout();
    layout.display_vendor = 0x5A63U;
    layout.display_model = 0x1234U;
    const std::array<TouchDisplayCandidate, 3> displays{
        display(0x0610U, 0xA050U, 1512.0, 982.0, 2.0), display(0x5A63U, 0x1234U, 1280.0, 800.0, 1.0),
        display(0x1111U, 0x2222U, 1280.0, 800.0, 1.0)};
    TouchDisplayMatch match = match_touch_panel_display(layout, 0x0EEFU, 0x0005U, displays);
    require(match.rule == TouchDisplayRule::layout_edid && match.index == 1U,
            "the display with the panel's EDID codes, though another has its size");
    const std::array<TouchDisplayCandidate, 2> shared{display(0x0610U, 0xA050U, 1512.0, 982.0, 2.0),
                                                      display(0x0EEFU, 0x0005U, 1920.0, 1080.0, 1.0)};
    match = match_touch_panel_display(waveshare_layout(), 0x0EEFU, 0x0005U, shared);
    require(match.rule == TouchDisplayRule::device_edid && match.index == 1U,
            "a display whose EDID codes are the digitizer's own identities");
    const std::array<TouchDisplayCandidate, 2> by_size{display(0x0610U, 0xA050U, 1512.0, 982.0, 2.0),
                                                       display(0x1111U, 0x2222U, 640.0, 400.0, 2.0)};
    match = match_touch_panel_display(waveshare_layout(), 0x0EEFU, 0x0005U, by_size);
    require(match.rule == TouchDisplayRule::resolution && match.index == 1U,
            "with no EDID match, the only display of the panel's size (here in pixels)");
    const std::array<TouchDisplayCandidate, 3> two_sizes{display(0x0610U, 0xA050U, 1512.0, 982.0, 2.0),
                                                         display(0x1111U, 0x2222U, 1280.0, 800.0, 1.0),
                                                         display(0x3333U, 0x4444U, 1280.0, 800.0, 1.0)};
    match = match_touch_panel_display(waveshare_layout(), 0x0EEFU, 0x0005U, two_sizes);
    require(match.rule == TouchDisplayRule::none, "two displays of the panel's size: no guess");
    const std::array<TouchDisplayCandidate, 1> only{display(0x0610U, 0xA050U, 1512.0, 982.0, 2.0)};
    match = match_touch_panel_display(waveshare_layout(), 0x0EEFU, 0x0005U, only);
    require(match.rule == TouchDisplayRule::none, "a lone display that is not the panel is not taken for it");
    // The WS170120's own display, by the EDID codes its layout records
    // (0x0481 "ADA", model 4), beside a built-in display and a second
    // display of the same 1280 x 800 size.
    const std::array<TouchDisplayCandidate, 3> waveshare{display(0x0610U, 0xA050U, 1512.0, 982.0, 2.0),
                                                         display(0x1111U, 0x2222U, 1280.0, 800.0, 1.0),
                                                         display(0x0481U, 0x0004U, 1280.0, 800.0, 1.0)};
    match = match_touch_panel_display(waveshare_layout(), 0x0EEFU, 0x0005U, waveshare);
    require(match.rule == TouchDisplayRule::layout_edid && match.index == 2U,
            "the WaveShare panel's display is found by its EDID codes, not its size");
    require(match_touch_panel_display(waveshare_layout(), 0x0EEFU, 0x0005U, {}).rule == TouchDisplayRule::none,
            "no display, no match");
}

// Echoes: only near a routed contact touching or just lifted.
void test_mouse_echoes() {
    TouchEchoes echoes{};
    const std::uint64_t start = 5'000U * millisecond;
    require(!touch_echoes_mouse(echoes, Point{100.0, 100.0}, start), "with no contact, the mouse is the mouse");
    note_touch_echo(echoes, TouchSampleAction::update, 1U, Point{100.0, 100.0}, start);
    require(!touch_echoes_mouse(echoes, Point{100.0, 100.0}, start), "an update of a contact never landed notes nothing");
    note_touch_echo(echoes, TouchSampleAction::down, 1U, Point{100.0, 100.0}, start);
    require(touch_echoes_mouse(echoes, Point{104.0, 97.0}, start + 2'000U * millisecond),
            "a mouse event at a touching contact is its echo, however long it has been held");
    require(!touch_echoes_mouse(echoes, Point{120.0, 100.0}, start), "one away from every contact is not");
    note_touch_echo(echoes, TouchSampleAction::up, 1U, Point{100.0, 100.0}, start + 3'000U * millisecond);
    require(touch_echoes_mouse(echoes, Point{100.0, 100.0}, start + 3'000U * millisecond + touch_mouse_echo_nanoseconds),
            "and one at the lifted contact's place just after the lift");
    require(!touch_echoes_mouse(echoes, Point{100.0, 100.0},
                                start + 3'000U * millisecond + touch_mouse_echo_nanoseconds + 1U),
            "but no longer after the echo time");
    for (std::uint32_t identity = 10U; identity < 10U + touch_digitizer_contact_capacity + 3U; ++identity) {
        note_touch_echo(echoes, TouchSampleAction::down, identity, Point{static_cast<double>(identity) * 50.0, 10.0},
                        start + static_cast<std::uint64_t>(identity) * millisecond);
        note_touch_echo(echoes, TouchSampleAction::up, identity, Point{static_cast<double>(identity) * 50.0, 10.0},
                        start + static_cast<std::uint64_t>(identity) * millisecond);
    }
    const std::uint32_t newest = 10U + static_cast<std::uint32_t>(touch_digitizer_contact_capacity) + 2U;
    require(touch_echoes_mouse(echoes, Point{static_cast<double>(newest) * 50.0, 10.0},
                               start + static_cast<std::uint64_t>(newest) * millisecond),
            "more contacts than places: the newest lifts are kept");
}

} // namespace

int main() {
    try {
        test_one_sequence_two_sources();
        test_the_panel_follows_the_touch_rulings();
        test_identities_are_never_reused();
        test_scans_find_lost_contacts();
        test_reports_read_by_layout();
        test_contacts_stay_with_their_surface();
        test_one_source_feeds_every_window();
        test_the_panel_finds_its_display();
        test_mouse_echoes();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "touch sources tests passed\n";
    return EXIT_SUCCESS;
}
