// The touch and pen contact rules every host feeds (touch_contact_rules.hpp):
// synthesized contact reports, as the Windows host reads them from
// POINTER_INFO (pointerType PT_TOUCH or PT_PEN, POINTER_FLAG_INCONTACT,
// SECONDBUTTON, CANCELED), turned into portable pointer, wheel, gesture and
// context events. No windows.h and no device, so tested on every platform;
// a real touch screen is a hand check (the Gallery's input pane). The
// touch-action branch (pans, the settle's gating of the second finger),
// the pinch's turn and the hold under every touch-action are here too; the
// window's side (the settle, the pan's target, the fling) is
// touch_action_tests. Two classes are hunted across every settle: two
// fingers pinch only under a settle that kept pinch_zoom (every other set,
// automatic included, pans whatever the spread and turn, with or without
// gestures), and a held contact shows its ring at once, completes it at
// the hold time and is a context request only when lifted still after
// that (any move past the slop closes the ring and makes no request), for
// a finger and a pen tip alike.

#include "src/host/touch/touch_contact_rules.hpp"

#include <array>
#include <cmath>
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using namespace gui_forms;
using namespace gui_forms::host::touch_detail;

constexpr std::uint64_t millisecond = 1'000'000U;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

bool near(double value, double expected, double tolerance = 1e-9) { return std::fabs(value - expected) < tolerance; }

TouchSettings settings_for_tests(bool gestures) {
    TouchSettings settings{};
    settings.hold_nanoseconds = 800U * millisecond;
    settings.slop = 8.0;
    settings.double_tap_nanoseconds = 500U * millisecond;
    settings.double_tap_distance = 8.0;
    settings.gestures_requested = gestures;
    return settings;
}

TouchContactSample finger(std::uint32_t id, double x, double y, std::uint64_t milliseconds, bool in_contact = true) {
    TouchContactSample sample{};
    sample.pointer_id = id;
    sample.kind = TouchContactKind::touch;
    sample.in_contact = in_contact;
    sample.position = Point{x, y};
    sample.timestamp_nanoseconds = milliseconds * millisecond;
    return sample;
}

TouchContactSample pen(std::uint32_t id, double x, double y, std::uint64_t milliseconds, bool in_contact,
                       bool barrel) {
    TouchContactSample sample = finger(id, x, y, milliseconds, in_contact);
    sample.kind = TouchContactKind::pen;
    sample.barrel = barrel;
    return sample;
}

// A finger with a settled touch-action (SurfaceRoot::settle_touch_action).
TouchContactSample settled_finger(std::uint32_t id, double x, double y, std::uint64_t milliseconds,
                                  TouchAction action) {
    TouchContactSample sample = finger(id, x, y, milliseconds);
    sample.touch_action = action;
    return sample;
}

// A first finger on a control that declares the pinch with both pans (CSS
// manipulation): the settle kept pinch_zoom.
TouchContactSample pinching_finger(std::uint32_t id, double x, double y, std::uint64_t milliseconds) {
    return settled_finger(id, x, y, milliseconds, touch_action_all);
}

void test_pointer_identities() {
    const std::uint32_t touch = contact_pointer_id(7U, false);
    const std::uint32_t stylus = contact_pointer_id(7U, true);
    require(touch != stylus && touch != 1U, "touch and pen contacts get their own identities");
    require(pointer_source(touch) == PointerSource::touch, "a touch contact's source is touch");
    require(pointer_source(stylus) == PointerSource::pen, "a pen contact's source is pen");
    require(pointer_source(1U) == PointerSource::mouse, "pointer 1 is the mouse");
    // The automation's pointer (session_directory.hpp's model_pointer_id).
    require(pointer_source(0x4D4F444CU) == PointerSource::mouse, "the automation's pointer is no contact");
    require(touch_pointer_identity(7U, TouchContactKind::touch) == touch, "the rules use the public identity");
}

void test_tap_is_primary() {
    TouchTracker tracker{};
    const TouchSettings settings = settings_for_tests(false);
    TouchReport report = touch_sample(tracker, settings, TouchSampleAction::down, finger(5U, 40.0, 30.0, 100U),
                                      Modifier::none);
    require(report.pointer_count == 0U, "a touch's press waits: nothing goes out at the contact");
    require(report.arm_hold && report.hold_deadline_nanoseconds == 900U * millisecond,
            "the contact asks for a wake at its hold deadline");
    require(report.ring_phase == TouchRingPhase::began && report.ring_position.x == 40.0 &&
                report.ring_nanoseconds == 800U * millisecond,
            "and its hold ring begins where it landed, to grow over the hold time");
    report = touch_sample(tracker, settings, TouchSampleAction::update, finger(5U, 42.0, 31.0, 120U),
                          Modifier::none);
    require(report.pointer_count == 0U, "a jitter within the slop sends nothing");
    report = touch_sample(tracker, settings, TouchSampleAction::up, finger(5U, 42.0, 31.0, 180U, false),
                          Modifier::shift);
    require(report.pointer_count == 2U, "a tap is a press and a release");
    const PointerEvent& press = report.pointers[0];
    const PointerEvent& release = report.pointers[1];
    require(press.action == PointerAction::down && press.button == PointerButton::primary,
            "a tap presses the primary button, never the secondary");
    require(release.action == PointerAction::up && release.button == PointerButton::primary,
            "and releases it");
    require(press.position.x == 40.0 && release.position.x == 40.0, "both at the contact's first position");
    require(press.click_count == 1U && press.modifiers == Modifier::shift, "a single tap, with the modifiers");
    require(pointer_source(press.pointer_id) == PointerSource::touch, "the press is the finger's own pointer");
    require(report.cancel_hold && !tracker.hold_pending, "the lift cancels the hold wake");
    require(report.ring_phase == TouchRingPhase::closed && !report.has_context,
            "and closes the hold ring: a tap is no hold");
}

void test_double_tap() {
    TouchTracker tracker{};
    const TouchSettings settings = settings_for_tests(false);
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(1U, 10.0, 10.0, 0U),
                                   Modifier::none));
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::up, finger(1U, 10.0, 10.0, 60U, false),
                                   Modifier::none));
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(2U, 13.0, 12.0, 250U),
                                   Modifier::none));
    TouchReport report = touch_sample(tracker, settings, TouchSampleAction::up, finger(2U, 13.0, 12.0, 300U, false),
                                      Modifier::none);
    require(report.pointer_count == 2U && report.pointers[0].click_count == 2U,
            "a second tap near and soon after the first is a double click");
    // A third tap starts counting again.
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(3U, 13.0, 12.0, 400U),
                                   Modifier::none));
    report = touch_sample(tracker, settings, TouchSampleAction::up, finger(3U, 13.0, 12.0, 450U, false),
                          Modifier::none);
    require(report.pointers[0].click_count == 1U, "the tap after a double tap is a single one");
    // Too far away is no double tap.
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(4U, 60.0, 12.0, 500U),
                                   Modifier::none));
    report = touch_sample(tracker, settings, TouchSampleAction::up, finger(4U, 60.0, 12.0, 520U, false),
                          Modifier::none);
    require(report.pointers[0].click_count == 1U, "a tap far from the last is a single one");
}

void test_hold_is_a_context_request() {
    {
        TouchTracker tracker{};
        const TouchSettings settings = settings_for_tests(false);
        static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(9U, 50.0, 60.0, 1000U),
                                       Modifier::none));
        TouchReport report = touch_hold_elapsed(tracker, 1500U * millisecond);
        require(!report.has_context && report.arm_hold && report.hold_deadline_nanoseconds == 1800U * millisecond,
                "an early wake asks again for the same deadline");
        report = touch_sample(tracker, settings, TouchSampleAction::update, finger(9U, 53.0, 62.0, 1600U),
                              Modifier::none);
        require(report.pointer_count == 0U, "a still contact may tremble within the slop");
        report = touch_hold_elapsed(tracker, 1801U * millisecond);
        require(report.ring_phase == TouchRingPhase::completed && !report.has_context && report.pointer_count == 0U,
                "held still for the hold time, its ring completes: no request yet");
        report = touch_sample(tracker, settings, TouchSampleAction::update, finger(9U, 55.0, 64.0, 1900U),
                              Modifier::none);
        require(report.pointer_count == 0U && report.ring_phase == TouchRingPhase::none,
                "a held contact trembling within the slop keeps its ring");
        report = touch_sample(tracker, settings, TouchSampleAction::up, finger(9U, 55.0, 64.0, 2000U, false),
                              Modifier::none);
        require(report.has_context && report.pointer_count == 0U, "lifted then, it is a context request");
        require(report.context_position.x == 55.0 && report.context_position.y == 64.0,
                "at the contact's position");
        require(report.ring_phase == TouchRingPhase::closed, "and the ring closes before it");
        report = touch_hold_elapsed(tracker, 2100U * millisecond);
        require(!report.has_context && !report.arm_hold, "a stale wake does nothing");
    }
    {
        TouchTracker tracker{};
        const TouchSettings settings = settings_for_tests(false);
        static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(9U, 50.0, 60.0, 0U),
                                       Modifier::none));
        static_cast<void>(touch_hold_elapsed(tracker, 801U * millisecond));
        TouchReport report = touch_sample(tracker, settings, TouchSampleAction::update, finger(9U, 80.0, 62.0, 900U),
                                          Modifier::none);
        require(report.ring_phase == TouchRingPhase::closed && report.pointer_count == 0U,
                "moved past the slop after its ring completed, the ring closes and nothing is pressed");
        report = touch_sample(tracker, settings, TouchSampleAction::up, finger(9U, 80.0, 62.0, 1000U, false),
                              Modifier::none);
        require(report.pointer_count == 0U && !report.has_context, "and its lift makes no request");
    }
}

void test_drag_past_the_slop() {
    TouchTracker tracker{};
    const TouchSettings settings = settings_for_tests(false);
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(3U, 100.0, 100.0, 0U),
                                   Modifier::none));
    TouchReport report = touch_sample(tracker, settings, TouchSampleAction::update, finger(3U, 112.0, 100.0, 50U),
                                      Modifier::none);
    require(report.pointer_count == 2U, "crossing the slop presses and moves");
    require(report.pointers[0].action == PointerAction::down && report.pointers[0].position.x == 100.0 &&
                report.pointers[0].button == PointerButton::primary,
            "the press is at the first position, primary");
    require(report.pointers[1].action == PointerAction::move && report.pointers[1].position.x == 112.0 &&
                report.pointers[1].button == PointerButton::primary,
            "the move reaches the finger");
    require(report.cancel_hold && report.ring_phase == TouchRingPhase::closed,
            "a drag is never a hold: its ring closes");
    report = touch_hold_elapsed(tracker, 900U * millisecond);
    require(!report.has_context, "the hold's wake finds a pressed contact and does nothing");
    report = touch_sample(tracker, settings, TouchSampleAction::update, finger(3U, 120.0, 105.0, 80U),
                          Modifier::none);
    require(report.pointer_count == 1U && report.pointers[0].action == PointerAction::move, "the drag moves");
    report = touch_sample(tracker, settings, TouchSampleAction::up, finger(3U, 121.0, 105.0, 100U, false),
                          Modifier::none);
    require(report.pointer_count == 1U && report.pointers[0].action == PointerAction::up &&
                report.pointers[0].position.x == 121.0,
            "the lift releases where the finger left");
}

void test_tap_then_drag_is_a_double_press() {
    TouchTracker tracker{};
    const TouchSettings settings = settings_for_tests(false);
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(1U, 10.0, 10.0, 0U),
                                   Modifier::none));
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::up, finger(1U, 10.0, 10.0, 50U, false),
                                   Modifier::none));
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(2U, 10.0, 10.0, 200U),
                                   Modifier::none));
    const TouchReport report = touch_sample(tracker, settings, TouchSampleAction::update,
                                            finger(2U, 40.0, 10.0, 260U), Modifier::none);
    require(report.pointer_count == 2U && report.pointers[0].click_count == 2U,
            "tap, then press and drag, is a double press (select and drag)");
}

void test_pen() {
    TouchTracker tracker{};
    const TouchSettings settings = settings_for_tests(false);
    TouchReport report = touch_sample(tracker, settings, TouchSampleAction::update,
                                      pen(4U, 20.0, 20.0, 0U, false, false), Modifier::none);
    require(report.pointer_count == 1U && report.pointers[0].action == PointerAction::move &&
                report.pointers[0].button == PointerButton::none,
            "a hovering pen moves the pointer with no button");
    require(pointer_source(report.pointers[0].pointer_id) == PointerSource::pen, "as the pen's own pointer");
    report = touch_sample(tracker, settings, TouchSampleAction::down, pen(4U, 20.0, 20.0, 10U, true, true),
                          Modifier::none);
    require(report.pointer_count == 1U && report.pointers[0].action == PointerAction::down &&
                report.pointers[0].button == PointerButton::secondary && !report.arm_hold,
            "the barrel button held as the tip touches presses the secondary button at once");
    report = touch_sample(tracker, settings, TouchSampleAction::up, pen(4U, 21.0, 20.0, 40U, false, true),
                          Modifier::none);
    require(report.pointer_count == 1U && report.pointers[0].action == PointerAction::up &&
                report.pointers[0].button == PointerButton::secondary,
            "and releases it");
    // The tip alone is a tap, primary.
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, pen(4U, 30.0, 30.0, 100U, true, false),
                                   Modifier::none));
    report = touch_sample(tracker, settings, TouchSampleAction::up, pen(4U, 30.0, 30.0, 140U, false, false),
                          Modifier::none);
    require(report.pointer_count == 2U && report.pointers[0].button == PointerButton::primary,
            "a pen tap is primary");
}

void test_two_finger_pan() {
    TouchTracker tracker{};
    const TouchSettings settings = settings_for_tests(true);
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(1U, 100.0, 100.0, 0U),
                                   Modifier::none));
    TouchReport report = touch_sample(tracker, settings, TouchSampleAction::down, finger(2U, 200.0, 100.0, 10U),
                                      Modifier::none);
    require(report.pointer_count == 0U && report.cancel_hold && tracker.manipulating,
            "a second finger makes a manipulation and ends the first's hold");
    report = touch_sample(tracker, settings, TouchSampleAction::update, finger(1U, 100.0, 106.0, 20U),
                          Modifier::none);
    require(report.pointer_count == 0U, "half the fingers moving within the slop sends nothing");
    report = touch_sample(tracker, settings, TouchSampleAction::update, finger(2U, 200.0, 120.0, 30U),
                          Modifier::none);
    // Midpoint (150, 100) -> (150, 113): beyond the slop.
    require(report.pointer_count == 1U && !report.has_gesture, "the fingers' travel is a wheel, not a gesture");
    const PointerEvent& began = report.pointers[0];
    require(began.action == PointerAction::wheel && began.wheel_unit == WheelDeltaUnit::pixels &&
                began.wheel_phase == WheelPhase::began,
            "a precise wheel, began");
    require(near(began.wheel_delta.y, 13.0) && near(began.wheel_delta.x, 0.0),
            "carrying all the travel since the fingers landed (content follows the fingers)");
    report = touch_sample(tracker, settings, TouchSampleAction::update, finger(1U, 95.0, 126.0, 40U),
                          Modifier::none);
    // Midpoint (150, 113) -> (147.5, 123); the spread stays within the pinch threshold.
    require(report.pointer_count == 1U && report.pointers[0].wheel_phase == WheelPhase::changed &&
                near(report.pointers[0].wheel_delta.x, -2.5) && near(report.pointers[0].wheel_delta.y, 10.0),
            "then each change of the midpoint");
    report = touch_sample(tracker, settings, TouchSampleAction::up, finger(1U, 95.0, 126.0, 50U, false),
                          Modifier::none);
    require(report.pointer_count == 1U && report.pointers[0].wheel_phase == WheelPhase::ended,
            "a finger lifting ends the pan");
    report = touch_sample(tracker, settings, TouchSampleAction::update, finger(2U, 260.0, 160.0, 60U),
                          Modifier::none);
    require(report.pointer_count == 0U, "the other finger is spent");
    report = touch_sample(tracker, settings, TouchSampleAction::up, finger(2U, 260.0, 160.0, 70U, false),
                          Modifier::none);
    require(report.pointer_count == 0U, "and its lift is no tap");
}

void test_pinch_as_magnify() {
    TouchTracker tracker{};
    const TouchSettings settings = settings_for_tests(true);
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down,
                                   pinching_finger(1U, 100.0, 100.0, 0U), Modifier::none));
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(2U, 200.0, 100.0, 5U),
                                   Modifier::none));
    TouchReport report = touch_sample(tracker, settings, TouchSampleAction::update, finger(2U, 300.0, 100.0, 20U),
                                      Modifier::none);
    require(report.has_gesture && report.gesture.kind == GestureKind::magnify &&
                report.gesture.gesture_phase == GesturePhase::began,
            "a change of spread is a pinch: magnify began, for a window that asks for gestures");
    require(near(report.gesture.scale, 2.0), "with the whole scale since the fingers landed");
    require(near(report.gesture.translation.x, 50.0) && report.gesture.position.x == 200.0,
            "the midpoint's travel and the focal point");
    require(valid_gesture_event(report.gesture), "a valid gesture");
    report = touch_sample(tracker, settings, TouchSampleAction::update, finger(1U, 0.0, 100.0, 30U),
                          Modifier::none);
    require(report.has_gesture && report.gesture.gesture_phase == GesturePhase::changed &&
                near(report.gesture.scale, 1.5) && near(report.gesture.translation.x, -50.0),
            "then each change: spread 200 -> 300, midpoint 200 -> 150");
    report = touch_sample(tracker, settings, TouchSampleAction::up, finger(1U, 0.0, 100.0, 40U, false),
                          Modifier::none);
    require(report.has_gesture && report.gesture.gesture_phase == GesturePhase::ended &&
                report.pointer_count == 0U,
            "a finger lifting ends the pinch");
}

void test_pinch_as_control_wheel() {
    TouchTracker tracker{};
    const TouchSettings settings = settings_for_tests(false);
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down,
                                   pinching_finger(1U, 100.0, 100.0, 0U), Modifier::none));
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(2U, 200.0, 100.0, 5U),
                                   Modifier::none));
    TouchReport report = touch_sample(tracker, settings, TouchSampleAction::update, finger(2U, 300.0, 100.0, 20U),
                                      Modifier::none);
    require(!report.has_gesture && report.pointer_count == 1U, "a window without gestures gets a wheel");
    const PointerEvent& wheel = report.pointers[0];
    require(wheel.action == PointerAction::wheel && wheel.wheel_unit == WheelDeltaUnit::lines &&
                has_modifier(wheel.modifiers, Modifier::control),
            "Ctrl+wheel lines, as Windows synthesized from a pinch");
    const double doubled = std::log(2.0) / std::log(touch_pinch_line_ratio);
    require(near(wheel.wheel_delta.y, doubled), "spreading to twice is log(2) / log(line ratio) lines up");
    report = touch_sample(tracker, settings, TouchSampleAction::update, finger(2U, 200.0, 100.0, 30U),
                          Modifier::none);
    require(report.pointer_count == 1U && near(report.pointers[0].wheel_delta.y, -doubled),
            "back to the first spread returns the lines");
    report = touch_sample(tracker, settings, TouchSampleAction::up, finger(2U, 200.0, 100.0, 40U, false),
                          Modifier::none);
    require(report.pointer_count == 0U && !report.has_gesture, "a lines pinch has no end event");
}

void test_second_finger_during_a_drag_is_ignored() {
    TouchTracker tracker{};
    const TouchSettings settings = settings_for_tests(true);
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(1U, 0.0, 0.0, 0U),
                                   Modifier::none));
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::update, finger(1U, 30.0, 0.0, 10U),
                                   Modifier::none));
    TouchReport report = touch_sample(tracker, settings, TouchSampleAction::down, finger(2U, 100.0, 100.0, 20U),
                                      Modifier::none);
    require(report.pointer_count == 0U && !tracker.manipulating, "a drag in progress keeps its finger");
    report = touch_sample(tracker, settings, TouchSampleAction::update, finger(2U, 150.0, 100.0, 30U),
                          Modifier::none);
    require(report.pointer_count == 0U, "the second finger sends nothing");
    report = touch_sample(tracker, settings, TouchSampleAction::update, finger(1U, 40.0, 0.0, 40U),
                          Modifier::none);
    require(report.pointer_count == 1U && report.pointers[0].action == PointerAction::move, "the drag goes on");
    // A third finger has no slot.
    report = touch_sample(tracker, settings, TouchSampleAction::down, finger(3U, 5.0, 5.0, 50U), Modifier::none);
    require(report.pointer_count == 0U && !report.arm_hold, "a third finger is ignored");
}

void test_cancelled_contacts() {
    TouchTracker tracker{};
    const TouchSettings settings = settings_for_tests(false);
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(1U, 10.0, 10.0, 0U),
                                   Modifier::none));
    TouchContactSample cancelled = finger(1U, 10.0, 10.0, 30U, false);
    cancelled.canceled = true;
    TouchReport report = touch_sample(tracker, settings, TouchSampleAction::up, cancelled, Modifier::none);
    require(report.pointer_count == 0U && report.cancel_hold, "a cancelled pending contact is no tap");
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(2U, 10.0, 10.0, 100U),
                                   Modifier::none));
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::update, finger(2U, 40.0, 10.0, 110U),
                                   Modifier::none));
    // The window lost the contact; Windows no longer says where it is.
    report = touch_sample(tracker, settings, TouchSampleAction::capture_lost, finger(2U, 0.0, 0.0, 120U),
                          Modifier::none);
    require(report.pointer_count == 1U && report.pointers[0].action == PointerAction::up &&
                report.pointers[0].position.x == 40.0,
            "a lost pressed contact releases where it last was");
    report = touch_sample(tracker, settings, TouchSampleAction::up, finger(2U, 40.0, 10.0, 130U, false),
                          Modifier::none);
    require(report.pointer_count == 0U, "its later lift is unknown and ignored");
    TouchContactSample unusable = finger(5U, std::nan(""), 1.0, 140U);
    report = touch_sample(tracker, settings, TouchSampleAction::down, unusable, Modifier::none);
    require(report.pointer_count == 0U && !report.arm_hold, "a position that is not finite is ignored");
}


// The settle is asked for a first contact going down, and for nothing else.
void test_only_a_first_contact_settles() {
    TouchTracker tracker{};
    const TouchSettings settings = settings_for_tests(true);
    const TouchContactSample first = finger(1U, 10.0, 10.0, 0U);
    require(touch_contact_settles(tracker, TouchSampleAction::down, first), "a first contact going down settles");
    require(!touch_contact_settles(tracker, TouchSampleAction::update, first), "a move never settles");
    require(!touch_contact_settles(tracker, TouchSampleAction::down, finger(1U, 10.0, 10.0, 0U, false)),
            "a report out of contact never settles");
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, first, Modifier::none));
    require(!touch_contact_settles(tracker, TouchSampleAction::down, finger(2U, 50.0, 10.0, 5U)),
            "a second finger shares the first's settle");
}

// Every pan family: a one-finger drag on an allowed axis is a precise wheel
// on the finger's own pointer, with no press, no release and no tap.
void test_one_finger_pan() {
    TouchTracker tracker{};
    const TouchSettings settings = settings_for_tests(false);
    const TouchAction vertical = TouchAction::pan_y | TouchAction::pinch_zoom;
    TouchReport report = touch_sample(tracker, settings, TouchSampleAction::down,
                                      settled_finger(4U, 100.0, 100.0, 0U, vertical), Modifier::none);
    require(report.pointer_count == 0U && report.arm_hold, "the contact waits, as any does");
    report = touch_sample(tracker, settings, TouchSampleAction::update, finger(4U, 100.0, 104.0, 10U),
                          Modifier::none);
    require(report.pointer_count == 0U, "within the slop nothing goes out");
    report = touch_sample(tracker, settings, TouchSampleAction::update, finger(4U, 102.0, 80.0, 20U),
                          Modifier::none);
    require(report.pointer_count == 1U && report.cancel_hold, "past the slop on the allowed axis: one event");
    const PointerEvent& began = report.pointers[0];
    require(began.action == PointerAction::wheel && began.wheel_unit == WheelDeltaUnit::pixels &&
                began.wheel_phase == WheelPhase::began,
            "a pan is a precise wheel, began");
    require(near(began.wheel_delta.y, -20.0) && near(began.wheel_delta.x, 0.0),
            "carrying the travel since the finger landed, on the allowed axis only");
    require(pointer_source(began.pointer_id) == PointerSource::touch &&
                began.pointer_id == touch_pointer_identity(4U, TouchContactKind::touch),
            "on the finger's own pointer, so the window can fling it");
    report = touch_sample(tracker, settings, TouchSampleAction::update, finger(4U, 110.0, 70.0, 30U),
                          Modifier::none);
    require(report.pointer_count == 1U && report.pointers[0].wheel_phase == WheelPhase::changed &&
                near(report.pointers[0].wheel_delta.y, -10.0) && near(report.pointers[0].wheel_delta.x, 0.0),
            "then each move's change");
    report = touch_sample(tracker, settings, TouchSampleAction::update, finger(4U, 110.0, 70.0, 40U),
                          Modifier::none);
    require(report.pointer_count == 0U, "a report that does not move sends nothing");
    report = touch_hold_elapsed(tracker, 900U * millisecond);
    require(!report.has_context, "a pan is never a hold");
    report = touch_sample(tracker, settings, TouchSampleAction::up, finger(4U, 110.0, 66.0, 50U, false),
                          Modifier::none);
    require(report.pointer_count == 1U && report.pointers[0].action == PointerAction::wheel &&
                report.pointers[0].wheel_phase == WheelPhase::ended,
            "the lift ends the pan, and is no release and no tap");
    // A tap right after is a single one: the pan was no tap.
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down,
                                   settled_finger(5U, 110.0, 66.0, 60U, vertical), Modifier::none));
    report = touch_sample(tracker, settings, TouchSampleAction::up, finger(5U, 110.0, 66.0, 80U, false),
                          Modifier::none);
    require(report.pointer_count == 2U && report.pointers[0].action == PointerAction::down &&
                report.pointers[0].click_count == 1U,
            "a tap still taps where pans are allowed");
}

// A drag on an axis the touch-action does not allow, a pen, and a host
// that settles nothing all drag as before.
void test_disallowed_axes_drag() {
    const TouchSettings settings = settings_for_tests(false);
    {
        TouchTracker tracker{};
        static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down,
                                       settled_finger(1U, 100.0, 100.0, 0U, TouchAction::pan_y), Modifier::none));
        const TouchReport report = touch_sample(tracker, settings, TouchSampleAction::update,
                                                finger(1U, 130.0, 104.0, 20U), Modifier::none);
        require(report.pointer_count == 2U && report.pointers[0].action == PointerAction::down &&
                    report.pointers[1].action == PointerAction::move,
                "a sideways drag where only vertical pans are allowed presses and drags");
    }
    {
        TouchTracker tracker{};
        TouchContactSample stylus = pen(2U, 100.0, 100.0, 0U, true, false);
        stylus.touch_action = TouchAction::pan_x | TouchAction::pan_y;
        static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, stylus, Modifier::none));
        const TouchReport report = touch_sample(tracker, settings, TouchSampleAction::update,
                                                pen(2U, 100.0, 140.0, 20U, true, false), Modifier::none);
        require(report.pointer_count == 2U && report.pointers[0].action == PointerAction::down,
                "a pen draws, never pans");
    }
    {
        TouchTracker tracker{};
        static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(3U, 100.0, 100.0, 0U),
                                       Modifier::none));
        const TouchReport report = touch_sample(tracker, settings, TouchSampleAction::update,
                                                finger(3U, 100.0, 140.0, 20U), Modifier::none);
        require(report.pointer_count == 2U && report.pointers[0].action == PointerAction::down,
                "a contact the host did not settle (automatic) drags as before touch-action");
    }
}

// A pan the platform cancels, or whose capture is lost, ends cancelled.
void test_cancelled_pan() {
    const TouchSettings settings = settings_for_tests(false);
    TouchTracker tracker{};
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down,
                                   settled_finger(1U, 50.0, 50.0, 0U, TouchAction::pan_x), Modifier::none));
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::update, finger(1U, 80.0, 50.0, 10U),
                                   Modifier::none));
    TouchReport report = touch_sample(tracker, settings, TouchSampleAction::capture_lost,
                                      finger(1U, 0.0, 0.0, 20U), Modifier::none);
    require(report.pointer_count == 1U && report.pointers[0].wheel_phase == WheelPhase::cancelled,
            "a lost pan ends cancelled, so the window does not fling it");
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down,
                                   settled_finger(2U, 50.0, 50.0, 100U, TouchAction::pan_x), Modifier::none));
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::update, finger(2U, 20.0, 50.0, 110U),
                                   Modifier::none));
    TouchContactSample palm = finger(2U, 20.0, 50.0, 120U, false);
    palm.canceled = true;
    report = touch_sample(tracker, settings, TouchSampleAction::up, palm, Modifier::none);
    require(report.pointer_count == 1U && report.pointers[0].wheel_phase == WheelPhase::cancelled,
            "a pan the platform cancels (palm rejection) ends cancelled");
}

// The settled set gates the second finger: none keeps the contacts apart;
// a set without pinch_zoom keeps the manipulation a pan.
void test_touch_action_gates_the_manipulation() {
    const TouchSettings settings = settings_for_tests(true);
    {
        TouchTracker tracker{};
        static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down,
                                       settled_finger(1U, 100.0, 100.0, 0U, TouchAction::none), Modifier::none));
        TouchReport report = touch_sample(tracker, settings, TouchSampleAction::down, finger(2U, 200.0, 100.0, 5U),
                                          Modifier::none);
        require(!tracker.manipulating && !report.cancel_hold, "under none a second finger is ignored");
        report = touch_sample(tracker, settings, TouchSampleAction::update, finger(1U, 100.0, 140.0, 20U),
                              Modifier::none);
        require(report.pointer_count == 2U && report.pointers[0].action == PointerAction::down,
                "and the first drags as its own pointer");
    }
    {
        TouchTracker tracker{};
        static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down,
                                       settled_finger(1U, 100.0, 100.0, 0U, TouchAction::pan_y), Modifier::none));
        static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(2U, 200.0, 100.0, 5U),
                                       Modifier::none));
        require(tracker.manipulating, "a pan-only set still lets two fingers manipulate");
        TouchReport report = touch_sample(tracker, settings, TouchSampleAction::update,
                                          finger(2U, 300.0, 100.0, 20U), Modifier::none);
        require(!report.has_gesture && report.pointer_count == 0U,
                "a spread is no pinch without pinch_zoom, and sideways travel no pan under pan_y");
        report = touch_sample(tracker, settings, TouchSampleAction::update, finger(2U, 300.0, 160.0, 30U),
                              Modifier::none);
        require(!report.has_gesture && report.pointer_count == 1U &&
                    report.pointers[0].wheel_phase == WheelPhase::began &&
                    near(report.pointers[0].wheel_delta.y, 30.0) && near(report.pointers[0].wheel_delta.x, 0.0),
                "the midpoint's travel pans on the allowed axis only");
        require(pointer_source(report.pointers[0].pointer_id) == PointerSource::touch,
                "a two-finger pan rides the first finger's pointer, so it flings too");
    }
}

// A two-finger turn reports rotation and translation with the scale, as a
// trackpad's pinch does.
void test_pinch_with_turn() {
    TouchTracker tracker{};
    const TouchSettings settings = settings_for_tests(true);
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down,
                                   pinching_finger(1U, 100.0, 100.0, 0U), Modifier::none));
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(2U, 200.0, 100.0, 5U),
                                   Modifier::none));
    // The line from finger 1 to finger 2 turns from 0 to 45 degrees
    // counter-clockwise on screen (up and to the right) and shortens.
    TouchReport report = touch_sample(tracker, settings, TouchSampleAction::update, finger(2U, 150.0, 50.0, 20U),
                                      Modifier::none);
    require(report.has_gesture && report.gesture.gesture_phase == GesturePhase::began, "a pinch began");
    require(near(report.gesture.scale, std::sqrt(0.5), 1e-6), "with the spread's ratio");
    require(near(report.gesture.rotation_degrees, 45.0, 1e-6), "the turn since the fingers landed, counter-clockwise");
    require(near(report.gesture.translation.x, -25.0) && near(report.gesture.translation.y, -25.0),
            "and the midpoint's travel");
    require(valid_gesture_event(report.gesture), "a valid gesture");
    report = touch_sample(tracker, settings, TouchSampleAction::update, finger(1U, 100.0, 150.0, 30U),
                          Modifier::none);
    const double turned = std::atan2(100.0, 50.0) * 57.29577951308232 - 45.0;
    require(report.has_gesture && report.gesture.gesture_phase == GesturePhase::changed &&
                near(report.gesture.rotation_degrees, turned, 1e-6) &&
                near(report.gesture.scale, std::hypot(50.0, 100.0) / std::hypot(50.0, 50.0), 1e-6) &&
                near(report.gesture.translation.x, 0.0) && near(report.gesture.translation.y, 25.0),
            "then each change of turn, spread and midpoint");
}

// A turn alone starts the pinch for a window that asks for gestures; for
// one that does not, a turn has no Ctrl+wheel form, so the travel pans
// (the settle allows both pans and the pinch).
void test_a_turn_alone_starts_the_pinch() {
    const double radians = 20.0 / 57.29577951308232;
    const Point turned{100.0 + 100.0 * std::cos(radians), 100.0 - 100.0 * std::sin(radians)};
    {
        TouchTracker tracker{};
        const TouchSettings settings = settings_for_tests(true);
        static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down,
                                       pinching_finger(1U, 100.0, 100.0, 0U), Modifier::none));
        static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(2U, 200.0, 100.0, 5U),
                                       Modifier::none));
        const TouchReport report = touch_sample(tracker, settings, TouchSampleAction::update,
                                                finger(2U, turned.x, turned.y, 20U), Modifier::none);
        require(report.has_gesture && report.gesture.gesture_phase == GesturePhase::began &&
                    near(report.gesture.scale, 1.0, 1e-9) && near(report.gesture.rotation_degrees, 20.0, 1e-6),
                "a 20 degree turn at the same spread is a pinch with rotation and scale 1");
    }
    {
        TouchTracker tracker{};
        const TouchSettings settings = settings_for_tests(false);
        static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down,
                                       pinching_finger(1U, 100.0, 100.0, 0U), Modifier::none));
        static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(2U, 200.0, 100.0, 5U),
                                       Modifier::none));
        const TouchReport report = touch_sample(tracker, settings, TouchSampleAction::update,
                                                finger(2U, turned.x, turned.y, 20U), Modifier::none);
        require(!report.has_gesture && report.pointer_count == 1U &&
                    report.pointers[0].wheel_phase == WheelPhase::began,
                "without gestures the same turn's midpoint travel pans");
    }
}

// The hold, on every path that settles: a still finger under any
// touch-action completes its ring at the hold deadline and is a context
// request when lifted; a pan never is.
void test_hold_under_touch_action() {
    const TouchSettings settings = settings_for_tests(false);
    const std::array<TouchAction, 5U> actions{TouchAction::automatic, TouchAction::none, TouchAction::pan_y,
                                              TouchAction::pan_x | TouchAction::pan_y | TouchAction::pinch_zoom,
                                              TouchAction::pinch_zoom};
    for (const TouchAction action : actions) {
        TouchTracker tracker{};
        TouchReport report = touch_sample(tracker, settings, TouchSampleAction::down,
                                          settled_finger(1U, 40.0, 40.0, 0U, action), Modifier::none);
        require(report.arm_hold && report.hold_deadline_nanoseconds == 800U * millisecond &&
                    report.ring_phase == TouchRingPhase::began,
                "every settled contact asks for its hold wake and shows its ring");
        report = touch_hold_elapsed(tracker, 801U * millisecond);
        require(report.ring_phase == TouchRingPhase::completed && !report.has_context,
                "a still one completes its ring");
        report = touch_sample(tracker, settings, TouchSampleAction::up, finger(1U, 40.0, 40.0, 900U, false),
                              Modifier::none);
        require(report.has_context && report.context_position.x == 40.0, "and lifted is a context request");
    }
    {
        // A pen tip shares the rules: held still, lifted, a context request.
        TouchTracker tracker{};
        TouchReport report = touch_sample(tracker, settings, TouchSampleAction::down,
                                          pen(2U, 60.0, 60.0, 0U, true, false), Modifier::none);
        require(report.ring_phase == TouchRingPhase::began, "a pen tip held shows the ring");
        report = touch_hold_elapsed(tracker, 801U * millisecond);
        require(report.ring_phase == TouchRingPhase::completed, "and completes it");
        report = touch_sample(tracker, settings, TouchSampleAction::up, pen(2U, 60.0, 60.0, 900U, false, false),
                              Modifier::none);
        require(report.has_context && report.pointer_count == 0U, "and its lift is a context request, no tap");
    }
    TouchTracker tracker{};
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down,
                                   settled_finger(1U, 40.0, 40.0, 0U, TouchAction::pan_y), Modifier::none));
    const TouchReport panned = touch_sample(tracker, settings, TouchSampleAction::update,
                                            finger(1U, 40.0, 80.0, 100U), Modifier::none);
    require(panned.cancel_hold && !tracker.hold_pending && panned.ring_phase == TouchRingPhase::closed,
            "a pan cancels the hold wake and closes the ring");
    const TouchReport late = touch_hold_elapsed(tracker, 800U * millisecond);
    require(!late.has_context, "and a stale wake finds nothing to do");
}

// The class: two fingers pinch only under a settle that kept pinch_zoom.
// Under every other settled set (automatic for a host that does not
// settle, a pan on either axis or both), with or without gestures, a
// spread, a turn and a spread with a turn give no magnify and no Ctrl+wheel
// lines; the fingers' travel pans on the allowed axes.
void test_two_fingers_pinch_only_where_declared() {
    const std::array<TouchAction, 4U> pans{TouchAction::automatic, TouchAction::pan_x, TouchAction::pan_y,
                                           TouchAction::pan_x | TouchAction::pan_y};
    const double radians = 30.0 / 57.29577951308232;
    // Finger 2's paths from (200, 100), finger 1 staying at (100, 100): a
    // spread to twice while moving down, a 30 degree turn at the same
    // spread while moving down, and both.
    const std::array<Point, 3U> ends{Point{300.0, 180.0},
                                     Point{100.0 + 100.0 * std::cos(radians), 180.0 - 100.0 * std::sin(radians)},
                                     Point{100.0 + 200.0 * std::cos(radians), 180.0 - 200.0 * std::sin(radians)}};
    for (const bool gestures : {false, true}) {
        const TouchSettings settings = settings_for_tests(gestures);
        for (const TouchAction action : pans) {
            for (const Point end : ends) {
                TouchTracker tracker{};
                static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down,
                                               settled_finger(1U, 100.0, 100.0, 0U, action), Modifier::none));
                static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down,
                                               finger(2U, 200.0, 100.0, 5U), Modifier::none));
                require(tracker.manipulating, "two fingers make a manipulation");
                bool pinched = false;
                bool panned = false;
                for (int step = 1; step <= 10; ++step) {
                    const double part = static_cast<double>(step) / 10.0;
                    const Point at{200.0 + (end.x - 200.0) * part, 100.0 + (end.y - 100.0) * part};
                    const TouchReport report =
                        touch_sample(tracker, settings, TouchSampleAction::update,
                                     finger(2U, at.x, at.y, 5U + 10U * static_cast<std::uint64_t>(step)),
                                     Modifier::none);
                    if (report.has_gesture) pinched = true;
                    for (std::size_t index = 0U; index < report.pointer_count; ++index) {
                        const PointerEvent& event = report.pointers[index];
                        if (event.wheel_unit == WheelDeltaUnit::lines) pinched = true;
                        if (event.wheel_unit == WheelDeltaUnit::pixels && event.wheel_phase == WheelPhase::began) {
                            panned = true;
                        }
                    }
                }
                require(!pinched, "two fingers pinch nowhere a control did not declare pinch_zoom");
                const bool vertical = action == TouchAction::automatic || has_touch_action(action, TouchAction::pan_y);
                require(!vertical || panned, "their travel pans the pane under them instead");
            }
        }
    }
}

// A control that declares pinch_zoom and pans nothing (an image): one
// finger past the slop presses and drags it (the grab), never a pan; two
// fingers' travel alone, at the same spread, is a magnify with the travel
// as its translation and scale 1, for a window with gestures.
void test_a_pinch_only_control_is_grabbed() {
    const TouchSettings settings = settings_for_tests(true);
    {
        TouchTracker tracker{};
        static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down,
                                       settled_finger(1U, 100.0, 100.0, 0U, TouchAction::pinch_zoom), Modifier::none));
        const TouchReport report = touch_sample(tracker, settings, TouchSampleAction::update,
                                                finger(1U, 100.0, 140.0, 20U), Modifier::none);
        require(report.pointer_count == 2U && report.pointers[0].action == PointerAction::down &&
                    report.pointers[1].action == PointerAction::move,
                "one finger on it presses and drags it");
    }
    {
        TouchTracker tracker{};
        static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down,
                                       settled_finger(1U, 100.0, 100.0, 0U, TouchAction::pinch_zoom), Modifier::none));
        static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(2U, 200.0, 100.0, 5U),
                                       Modifier::none));
        // The fingers step down by turns, 4 units each: the midpoint passes
        // the slop (8) at the fifth step, 10 below where it began.
        const std::array<Point, 4U> steps{Point{100.0, 104.0}, Point{200.0, 104.0}, Point{100.0, 108.0},
                                          Point{200.0, 108.0}};
        for (std::size_t step = 0U; step < steps.size(); ++step) {
            const std::uint32_t id = step % 2U == 0U ? 1U : 2U;
            const TouchReport early = touch_sample(tracker, settings, TouchSampleAction::update,
                                                   finger(id, steps[step].x, steps[step].y, 10U + 10U * step),
                                                   Modifier::none);
            require(early.pointer_count == 0U && !early.has_gesture, "within the slop nothing goes out");
        }
        const TouchReport report = touch_sample(tracker, settings, TouchSampleAction::update,
                                                finger(1U, 100.0, 112.0, 60U), Modifier::none);
        require(report.has_gesture && report.gesture.gesture_phase == GesturePhase::began &&
                    near(report.gesture.scale, 1.0, 0.01) && near(report.gesture.translation.y, 10.0) &&
                    report.pointer_count == 0U,
                "two fingers moving together on it are a magnify that moves it, not a wheel");
    }
}

} // namespace

int main() {
    try {
        test_pointer_identities();
        test_tap_is_primary();
        test_double_tap();
        test_hold_is_a_context_request();
        test_drag_past_the_slop();
        test_tap_then_drag_is_a_double_press();
        test_pen();
        test_two_finger_pan();
        test_pinch_as_magnify();
        test_pinch_as_control_wheel();
        test_second_finger_during_a_drag_is_ignored();
        test_cancelled_contacts();
        test_only_a_first_contact_settles();
        test_one_finger_pan();
        test_disallowed_axes_drag();
        test_cancelled_pan();
        test_touch_action_gates_the_manipulation();
        test_pinch_with_turn();
        test_a_turn_alone_starts_the_pinch();
        test_hold_under_touch_action();
        test_two_fingers_pinch_only_where_declared();
        test_a_pinch_only_control_is_grabbed();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "touch contact rules tests passed\n";
    return EXIT_SUCCESS;
}
