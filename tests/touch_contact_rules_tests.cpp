// The touch and pen contact rules every host feeds (touch_contact_rules.hpp):
// synthesized contact reports, as the Windows host reads them from
// POINTER_INFO (pointerType PT_TOUCH or PT_PEN, POINTER_FLAG_INCONTACT,
// SECONDBUTTON, CANCELED), turned into portable pointer, wheel, gesture and
// context events. No windows.h and no device, so tested on every platform;
// a real touch screen is a hand check (the Gallery's input pane).

#include "src/host/touch/touch_contact_rules.hpp"

#include <cmath>
#include <cstdlib>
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
    require(report.has_context && report.pointer_count == 0U, "a contact held still is a context request");
    require(report.context_position.x == 53.0 && report.context_position.y == 62.0,
            "at the contact's position");
    report = touch_sample(tracker, settings, TouchSampleAction::update, finger(9U, 80.0, 62.0, 1900U),
                          Modifier::none);
    require(report.pointer_count == 0U, "a held contact sends nothing more");
    report = touch_sample(tracker, settings, TouchSampleAction::up, finger(9U, 80.0, 62.0, 2000U, false),
                          Modifier::none);
    require(report.pointer_count == 0U && !report.has_context, "not even a release: no button was pressed");
    report = touch_hold_elapsed(tracker, 2100U * millisecond);
    require(!report.has_context && !report.arm_hold, "a stale wake does nothing");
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
    require(report.cancel_hold, "a drag is never a hold");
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
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(1U, 100.0, 100.0, 0U),
                                   Modifier::none));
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
    static_cast<void>(touch_sample(tracker, settings, TouchSampleAction::down, finger(1U, 100.0, 100.0, 0U),
                                   Modifier::none));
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
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "touch contact rules tests passed\n";
    return EXIT_SUCCESS;
}
