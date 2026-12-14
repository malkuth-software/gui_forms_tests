// Touch-action, the window's side (TouchAction, SurfaceRoot::
// settle_touch_action, window_touch_pan.cpp), driven through the shared
// touch rules as every host drives them: the settle at a first contact,
// touch_sample, then each event to the window in order. Headless, plain
// values, no device. The classes hunted:
//   - for every scrolling control family, a one-finger trace scrolls it and
//     presses nothing (so it selects nothing): its pan position moves, no
//     control is ever pressed, its selection is as it was;
//   - a finger on a control that declares its own axis (a track bar, a
//     text box) inside a scroll view works that control and leaves the
//     view alone, and on the other axis pans the view;
//   - a pan that starts on a button never presses or clicks it, while a
//     tap on it still clicks;
//   - a fling decays to rest, stops at the content's edge and stops at a
//     new contact;
//   - for every list family (ListBox, TreeView, ListView, TreeListView,
//     DataGridView), a precise wheel (a trackpad's pixels) moves it by
//     exactly its pixels and, under scroll_snap none, leaves it there; under
//     proximity or mandatory it rests on a row boundary once the scroll
//     ends, proximity only from within its fraction of a row; a notched
//     wheel steps whole rows and lands on a boundary, even from a part-row
//     offset.
//   - a tap on a control the window shows whole never changes any scroll
//     offset, with its scrollers at rest at every corner, alone or nested
//     in an outer scroller that does not show the inner one whole (focus
//     moving to the tapped control reveals nothing);
//   - a control that subscribes to gesture() makes its window ask for
//     gestures, so a two-finger pinch on it arrives as magnify;
//   - for every scrolling family (a scrolling panel and every list
//     family), each subscribed to gesture() so its window asks for
//     gestures, two fingers spreading and turning as they travel scroll it
//     and raise no magnify: only a control that declares pinch_zoom
//     itself pinches;
//   - a press held still is a context request only from touch: a mouse
//     press held past the hold time, for every button but the secondary
//     (whose release is the mouse's own context click), never shows the
//     hold ring and never raises a context request, while a finger held as
//     long shows the ring, completes it, and raises the request at its
//     lift.
// The rules' own cases (axes, cancelled pans, the second finger's gating,
// the pinch's turn, the hold under every touch-action) are
// touch_contact_rules_tests.

#include "src/host/touch/touch_contact_rules.hpp"
#include "src/host/touch/touch_hold_ring_dispatch.hpp"

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/data_grid_view.hpp"
#include "gui_forms/controls/list_box.hpp"
#include "gui_forms/controls/list_view.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/scroll_snap_values.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/controls/track_bar.hpp"
#include "gui_forms/controls/tree_list_view.hpp"
#include "gui_forms/controls/tree_view.hpp"
#include "gui_forms/event/subscription_token/subscription_token.hpp"
#include "gui_forms/events/gesture_events/gesture_events.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/events/mouse_events/mouse_events.hpp"
#include "gui_forms/scheduler/types/scheduler_types.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <stxlib/optional.hpp>

namespace {

using namespace gui_forms;
using namespace gui_forms::host::touch_detail;

constexpr std::uint64_t millisecond = 1'000'000U;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

// A host's touch path in plain values, as the Windows and X11 hosts run
// it: a first contact settles with the window, the rules decide, and each
// event goes to the window in the rules' order; the window is laid out
// after each report, as a frame would. Time is the host's input clock,
// counted in milliseconds from when the host was made. Notes whether any
// control was ever pressed while it fed the window.
class TouchHost final {
public:
    explicit TouchHost(Window& window)
        : window_(window),
          epoch_(static_cast<std::uint64_t>(
              std::chrono::duration_cast<std::chrono::nanoseconds>(FrameClock::now().time_since_epoch()).count())) {
        settings_.slop = 8.0;
        settings_.gestures_requested = window.gesture_input_requested();
    }

    void down(std::uint32_t id, Point at) { send(TouchSampleAction::down, id, at); }
    // The host's hold wake, now on its input clock.
    void hold_wake() {
        const TouchReport report = touch_hold_elapsed(tracker_, epoch_ + now_milliseconds_ * millisecond);
        deliver(report);
    }
    void move(std::uint32_t id, Point at) { send(TouchSampleAction::update, id, at); }
    void up(std::uint32_t id, Point at) { send(TouchSampleAction::up, id, at); }
    void wait(std::uint64_t milliseconds) noexcept { now_milliseconds_ += milliseconds; }

    // One finger from `from` to `to` in `steps` equal moves `step_ms`
    // apart, lifted `rest_ms` after the last move: a rest longer than the
    // window's release span (100 ms) lifts it still, so nothing flings.
    void trace(std::uint32_t id, Point from, Point to, int steps, std::uint64_t step_ms, std::uint64_t rest_ms) {
        down(id, from);
        for (int step = 1; step <= steps; ++step) {
            wait(step_ms);
            const double part = static_cast<double>(step) / static_cast<double>(steps);
            move(id, Point{from.x + (to.x - from.x) * part, from.y + (to.y - from.y) * part});
        }
        wait(rest_ms);
        up(id, to);
        wait(20U);
    }

    // A tap: down and up at one place.
    void tap(std::uint32_t id, Point at) {
        down(id, at);
        wait(40U);
        up(id, at);
        wait(400U);
    }

    [[nodiscard]] bool pressed_seen() const noexcept { return pressed_seen_; }
    void forget_presses() noexcept { pressed_seen_ = false; }

private:
    void send(TouchSampleAction action, std::uint32_t id, Point at) {
        TouchContactSample sample{};
        sample.pointer_id = id;
        sample.kind = TouchContactKind::touch;
        sample.in_contact = action != TouchSampleAction::up;
        sample.position = at;
        sample.timestamp_nanoseconds = epoch_ + now_milliseconds_ * millisecond;
        if (touch_contact_settles(tracker_, action, sample)) sample.touch_action = window_.settle_touch_action(at);
        const TouchReport report = touch_sample(tracker_, settings_, action, sample, Modifier::none);
        deliver(report);
    }

    // The report's events in the rules' order: pointers, gesture, hold ring,
    // context request; then a layout, as a frame would.
    void deliver(const TouchReport& report) {
        for (std::size_t index = 0U; index < report.pointer_count; ++index) {
            static_cast<void>(window_.dispatch_pointer(report.pointers[index]));
            if (window_.pressed_control()) pressed_seen_ = true;
        }
        if (report.has_gesture) static_cast<void>(window_.dispatch_gesture(report.gesture));
        dispatch_touch_hold_ring(window_, report);
        if (report.has_context) {
            static_cast<void>(window_.dispatch_context_request(ContextRequestOrigin::pointer, report.context_position));
        }
        window_.perform_layout();
    }

    Window& window_;
    TouchTracker tracker_{};
    TouchSettings settings_{};
    std::uint64_t epoch_{};
    std::uint64_t now_milliseconds_{};
    bool pressed_seen_{};
};

// Counts a control's MouseDown and Click.
struct CountMouse final {
    std::size_t* count{};
    void operator()(const MouseEventArgs&) const { ++(*count); }
};
struct CountEvent final {
    std::size_t* count{};
    void operator()() const { ++(*count); }
};

// Where `control` stands on its pan axes for a contact at `at`
// (TouchDeclaration::pan_position).
Point pan_position(const Control& control, Point at) {
    const TouchDeclaration declaration = control.touch_declaration(at);
    return declaration.pan_position;
}

// The family check: `view` is the window's root, laid out with content that
// overflows it vertically, and `selection` reads its selection. A finger
// dragged up 120 units over it scrolls it down (its pan position grows),
// presses no control and leaves the selection as it was.
using SelectionReader = std::size_t (*)(const Control&);

void require_one_finger_scrolls(Window& window, Control& view, SelectionReader selection, const std::string& family) {
    window.perform_layout();
    const Point start{60.0, 160.0};
    const TouchDeclaration declared = view.touch_declaration(start);
    require(has_touch_action(declared.pans, TouchAction::pan_y), family + " pans its overflowing rows");
    const Point before = declared.pan_position;
    const std::size_t selected_before = selection(view);
    std::size_t downs = 0U;
    const SubscriptionToken pressed = view.mouse_down().subscribe(CountMouse{&downs});
    TouchHost host(window);
    host.trace(1U, start, Point{60.0, 40.0}, 20, 10U, 150U);
    const Point after = pan_position(view, start);
    require(after.y > before.y, family + ": a one-finger trace scrolls it");
    require(downs == 0U && !host.pressed_seen(), family + ": the trace presses nothing");
    require(selection(view) == selected_before, family + ": and selects nothing");
    require(!window.touch_fling_running(), family + ": a finger lifted still does not fling");
}

std::size_t panel_selection(const Control&) { return 0U; }
std::size_t list_box_selection(const Control& control) {
    return static_cast<const ListBox&>(control).selected_indices().size();
}
std::size_t tree_view_selection(const Control& control) {
    return static_cast<const TreeView&>(control).selected_id.read().size();
}
std::size_t list_view_selection(const Control& control) {
    return static_cast<const ListView&>(control).selected_count();
}
std::size_t tree_list_view_selection(const Control& control) {
    return static_cast<const TreeListView&>(control).selected_id.read().has_value() ? 1U : 0U;
}
std::size_t data_grid_view_selection(const Control& control) {
    return static_cast<const DataGridView&>(control).selected_cells().size();
}

// A scrolling panel whose content is `content_height` tall.
std::shared_ptr<Panel> scrolling_panel(const char* id, double content_height) {
    std::shared_ptr<Panel> panel = make_control<Panel>(StableId(std::string_view(id)));
    (*panel).auto_scroll = true;
    std::shared_ptr<Control> content = make_control<Control>(StableId("touch.content"));
    (*content).set_requested_bounds({0.0, 0.0, 10.0, content_height});
    (*panel).add_child(content);
    return panel;
}

// The list families, each made with rows enough to overflow a 240 by 200
// window.
std::shared_ptr<Control> make_list_box() {
    std::shared_ptr<ListBox> list = make_control<ListBox>(StableId("touch.family.list-box"));
    std::vector<std::string> items;
    for (int item = 0; item < 100; ++item) items.push_back("Item " + std::to_string(item));
    (*list).items = std::move(items);
    return list;
}

std::shared_ptr<Control> make_tree_view() {
    std::shared_ptr<TreeView> tree = make_control<TreeView>(StableId("touch.family.tree-view"));
    std::vector<TreeViewItem> items;
    for (int item = 0; item < 100; ++item) {
        items.push_back({.stable_id = "node-" + std::to_string(item), .text = "Node " + std::to_string(item)});
    }
    (*tree).set_items(std::move(items));
    return tree;
}

std::shared_ptr<Control> make_list_view() {
    std::shared_ptr<ListView> list = make_control<ListView>(StableId("touch.family.list-view"));
    (*list).view = ListViewView::details;
    (*list).set_columns({{.stable_id = "name", .text = "Name", .width = 160.0}});
    std::vector<ListViewItem> items;
    for (int item = 0; item < 100; ++item) {
        items.push_back({.stable_id = "row-" + std::to_string(item), .text = "Row " + std::to_string(item)});
    }
    (*list).set_items(std::move(items));
    return list;
}

std::shared_ptr<Control> make_tree_list_view() {
    std::shared_ptr<TreeListView> view = make_control<TreeListView>(StableId("touch.family.tree-list-view"));
    (*view).set_columns({{.stable_id = "name", .text = "Name", .width = 160.0}});
    std::vector<TreeListNode> nodes;
    for (int node = 0; node < 100; ++node) {
        TreeListNode root;
        root.stable_id = "root-" + std::to_string(node);
        root.text = "Folder " + std::to_string(node);
        nodes.push_back(std::move(root));
    }
    (*view).set_nodes(std::move(nodes));
    return view;
}

std::shared_ptr<Control> make_data_grid_view() {
    std::shared_ptr<DataGridView> grid = make_control<DataGridView>(StableId("touch.family.data-grid-view"));
    std::vector<DataGridViewColumn> columns(1U);
    columns[0].name = "label";
    columns[0].header_text = "Label";
    (*grid).set_columns(std::move(columns));
    (*grid).allow_user_to_add_rows = false;
    (*grid).set_row_count(200U);
    return grid;
}

// Writes a family's scroll_snap: ListBox and TreeView take it from
// ScrollableControl, the others declare it themselves.
template <typename View>
void write_scroll_snap(Control& control, ScrollSnap snap) {
    static_cast<View&>(control).scroll_snap = snap;
}

struct ListFamily final {
    const char* name{};
    std::shared_ptr<Control> (*make)(){};
    SelectionReader selection{};
    void (*set_snap)(Control&, ScrollSnap){};
};

constexpr std::size_t list_family_count = 5U;
const ListFamily list_families[list_family_count] = {
    {"a list box", &make_list_box, &list_box_selection, &write_scroll_snap<ListBox>},
    {"a tree view", &make_tree_view, &tree_view_selection, &write_scroll_snap<TreeView>},
    {"a list view", &make_list_view, &list_view_selection, &write_scroll_snap<ListView>},
    {"a tree list view", &make_tree_list_view, &tree_list_view_selection, &write_scroll_snap<TreeListView>},
    {"a data grid view", &make_data_grid_view, &data_grid_view_selection, &write_scroll_snap<DataGridView>},
};

void test_every_scrolling_family_pans() {
    {
        std::shared_ptr<Panel> panel = scrolling_panel("touch.family.panel", 1000.0);
        Window window(panel, {240.0, 200.0});
        require_one_finger_scrolls(window, *panel, panel_selection, "a scrolling panel");
    }
    for (const ListFamily& family : list_families) {
        std::shared_ptr<Control> view = family.make();
        Window window(view, {240.0, 200.0});
        require_one_finger_scrolls(window, *view, family.selection, family.name);
    }
}

// A track bar inside a scroll view declares its own axis: a finger along
// the bar moves its value and leaves the view; a finger across it pans the
// view and leaves the value.
void test_a_track_bar_in_a_scroll_view() {
    std::shared_ptr<Panel> panel = scrolling_panel("touch.slider.view", 1000.0);
    std::shared_ptr<TrackBar> bar = make_control<TrackBar>(StableId("touch.slider.bar"));
    (*bar).set_requested_bounds({20.0, 60.0, 200.0, 40.0});
    (*bar).set_range(0.0, 100.0);
    (*panel).add_child(bar);
    Window window(panel, {260.0, 200.0});
    window.perform_layout();
    TouchHost host(window);
    host.trace(1U, Point{40.0, 80.0}, Point{200.0, 82.0}, 16, 10U, 150U);
    const double moved_value = (*bar).value.read();
    require(moved_value > 0.0, "a finger along a track bar moves its value");
    require((*panel).scroll_position().y == 0.0, "and does not scroll the view around it");
    host.trace(2U, Point{120.0, 90.0}, Point{120.0, 10.0}, 16, 10U, 150U);
    require((*panel).scroll_position().y > 0.0, "a finger across the bar pans the view");
    require((*bar).value.read() == moved_value, "and leaves the bar's value");
}

// A text box keeps its selection drag: a finger on it presses it, and the
// view around it does not scroll.
void test_a_text_box_keeps_its_drag() {
    std::shared_ptr<Panel> panel = scrolling_panel("touch.text.view", 1000.0);
    std::shared_ptr<TextBox> box = make_control<TextBox>(StableId("touch.text.box"), "Some text to select");
    (*box).set_requested_bounds({20.0, 60.0, 200.0, 24.0});
    (*panel).add_child(box);
    Window window(panel, {260.0, 200.0});
    window.perform_layout();
    std::size_t downs = 0U;
    const SubscriptionToken pressed = (*box).mouse_down().subscribe(CountMouse{&downs});
    TouchHost host(window);
    host.trace(1U, Point{40.0, 72.0}, Point{60.0, 10.0}, 16, 10U, 150U);
    require(downs == 1U, "a finger on a text box presses it, for its selection drag");
    require((*panel).scroll_position().y == 0.0, "and never pans the view around it");
}

// A pan that starts on a button never presses or clicks it; a tap still
// clicks.
void test_a_pan_from_a_button_never_clicks() {
    std::shared_ptr<Panel> panel = scrolling_panel("touch.button.view", 1000.0);
    std::shared_ptr<Button> button = make_control<Button>(StableId("touch.button.go"), "Go");
    (*button).set_requested_bounds({20.0, 100.0, 120.0, 40.0});
    (*panel).add_child(button);
    Window window(panel, {260.0, 200.0});
    window.perform_layout();
    std::size_t clicks = 0U;
    std::size_t downs = 0U;
    const SubscriptionToken clicked = (*button).click().subscribe(CountEvent{&clicks});
    const SubscriptionToken pressed = (*button).mouse_down().subscribe(CountMouse{&downs});
    TouchHost host(window);
    host.tap(1U, Point{80.0, 120.0});
    require(clicks == 1U, "a tap on the button clicks it");
    downs = 0U;
    host.forget_presses();
    host.trace(2U, Point{80.0, 120.0}, Point{80.0, 20.0}, 20, 10U, 150U);
    require((*panel).scroll_position().y > 0.0, "a finger dragged from the button pans the view");
    require(clicks == 1U && downs == 0U && !host.pressed_seen(), "and never presses or clicks the button");
}

// Polls `window` `frames` times, each at its armed wake (a fling's frame
// falls on the display's grid), or 16 ms on when none is armed, recording
// the panel's vertical position after each poll.
std::vector<double> poll_frames(Window& window, const Panel& panel, FrameTime& time, int frames) {
    std::vector<double> positions;
    for (int frame = 0; frame < frames; ++frame) {
        const stxlib::Optional<FrameTime> wake = window.next_wake();
        const FrameTime* const armed = wake.value();
        time = armed != nullptr && *armed > time ? *armed : time + std::chrono::milliseconds(16);
        static_cast<void>(window.poll_frame_schedule(time));
        window.perform_layout();
        positions.push_back(panel.scroll_position().y);
    }
    return positions;
}

// A quick upward flick lifted moving: ten moves of 12 units 8 ms apart,
// lifted 8 ms after the last (about 1350 units a second).
void flick_up(TouchHost& host, std::uint32_t id, Point from) {
    host.trace(id, from, Point{from.x, from.y - 120.0}, 10, 8U, 8U);
}

void test_a_fling_decays_to_rest() {
    std::shared_ptr<Panel> panel = scrolling_panel("touch.fling.rest", 6000.0);
    Window window(panel, {240.0, 200.0});
    window.perform_layout();
    TouchHost host(window);
    flick_up(host, 1U, Point{60.0, 170.0});
    const double lifted = (*panel).scroll_position().y;
    require(window.touch_fling_running(), "a finger lifted moving flings");
    FrameTime time = FrameClock::now();
    const std::vector<double> positions = poll_frames(window, *panel, time, 240);
    require(!window.touch_fling_running(), "the fling comes to rest");
    require(positions.front() > lifted, "momentum carries the content on after the lift");
    double previous = lifted;
    double previous_step = positions.front() - lifted;
    bool slowing = true;
    for (const double position : positions) {
        require(position >= previous, "momentum never turns back");
        const double step = position - previous;
        if (step > previous_step + 1e-9) slowing = false;
        previous_step = step;
        previous = position;
    }
    require(slowing, "each step is no longer than the one before: the momentum decays");
    require(positions.back() == positions[positions.size() - 10U], "and at rest the content stays put");
    require(positions.back() < 6000.0 - 200.0, "the rest is short of the content's end");
}

void test_a_fling_stops_at_the_edge() {
    std::shared_ptr<Panel> panel = scrolling_panel("touch.fling.edge", 360.0);
    Window window(panel, {240.0, 200.0});
    window.perform_layout();
    TouchHost host(window);
    flick_up(host, 1U, Point{60.0, 170.0});
    require(window.touch_fling_running(), "the flick flings");
    FrameTime time = FrameClock::now();
    const std::vector<double> positions = poll_frames(window, *panel, time, 60);
    require(!window.touch_fling_running(), "the fling stops at the content's edge, before it would rest");
    const double stopped = positions.back();
    static_cast<void>((*panel).scroll_to(Point{0.0, 100000.0}));
    window.perform_layout();
    require((*panel).scroll_position().y == stopped, "where the content ends");
}

void test_a_new_contact_stops_the_fling() {
    std::shared_ptr<Panel> panel = scrolling_panel("touch.fling.catch", 6000.0);
    Window window(panel, {240.0, 200.0});
    window.perform_layout();
    TouchHost host(window);
    flick_up(host, 1U, Point{60.0, 170.0});
    FrameTime time = FrameClock::now();
    static_cast<void>(poll_frames(window, *panel, time, 3));
    require(window.touch_fling_running(), "the fling is under way");
    host.down(2U, Point{60.0, 100.0});
    require(!window.touch_fling_running(), "a finger landing stops the fling at once");
    const double caught = (*panel).scroll_position().y;
    const std::vector<double> positions = poll_frames(window, *panel, time, 10);
    require(positions.back() == caught, "and the content stays where the finger caught it");
    host.up(2U, Point{60.0, 100.0});
}

// Where a precise scroll is aimed, inside every family's rows.
constexpr Point wheel_point{60.0, 120.0};

// One wheel event at wheel_point: a trackpad's (pointer 1, the mouse, in
// pixels) or a detented wheel's (in lines).
void send_wheel(Window& window, double delta_y, WheelDeltaUnit unit, WheelPhase phase) {
    PointerEvent wheel{};
    wheel.action = PointerAction::wheel;
    wheel.position = wheel_point;
    wheel.wheel_delta = Point{0.0, delta_y};
    wheel.wheel_unit = unit;
    wheel.wheel_phase = phase;
    wheel.pointer_id = 1U;
    static_cast<void>(window.dispatch_pointer(wheel));
    window.perform_layout();
}

// A two-finger trackpad scroll of `travel` units toward the end, in four
// equal parts, then the fingers lifted with no momentum after them.
void trackpad_scroll(Window& window, double travel) {
    send_wheel(window, 0.0, WheelDeltaUnit::pixels, WheelPhase::began);
    for (int part = 0; part < 4; ++part) {
        send_wheel(window, -travel / 4.0, WheelDeltaUnit::pixels, WheelPhase::changed);
    }
    send_wheel(window, 0.0, WheelDeltaUnit::pixels, WheelPhase::ended);
}

// Polls `window` past the momentum wait and any glide: 60 frames, each at
// its armed wake or 16 ms on.
void settle_frames(Window& window) {
    FrameTime time = FrameClock::now();
    for (int frame = 0; frame < 60; ++frame) {
        const stxlib::Optional<FrameTime> wake = window.next_wake();
        const FrameTime* const armed = wake.value();
        time = armed != nullptr && *armed > time ? *armed : time + std::chrono::milliseconds(16);
        static_cast<void>(window.poll_frame_schedule(time));
        window.perform_layout();
    }
}

double vertical_position(const Control& view) { return pan_position(view, wheel_point).y; }

bool near(double left, double right) { return std::fabs(left - right) < 1e-6; }

// Whether `view` stands on a row boundary: under mandatory it would travel
// nowhere to one. Leaves its scroll_snap as it found it.
bool on_row_boundary(const ListFamily& family, Control& view, ScrollSnap restore) {
    family.set_snap(view, ScrollSnap::mandatory);
    const TouchDeclaration declaration = view.touch_declaration(wheel_point);
    family.set_snap(view, restore);
    const bool boundary = declaration.snap_travel.y == 0.0;
    return boundary;
}

// One family's precise and notched wheels under each scroll_snap.
void require_precise_scrolling(const ListFamily& family) {
    const std::string name = family.name;
    double row = 0.0;
    {
        // A notch is whole rows (three), from a boundary to a boundary;
        // it gives the row's extent the rest of the checks use.
        std::shared_ptr<Control> view = family.make();
        Window window(view, {240.0, 200.0});
        window.perform_layout();
        const double start = vertical_position(*view);
        send_wheel(window, -1.0, WheelDeltaUnit::lines, WheelPhase::none);
        const double notched = vertical_position(*view) - start;
        require(notched > 0.0, name + ": a notched wheel scrolls it");
        require(on_row_boundary(family, *view, ScrollSnap::none), name + ": and lands on a row boundary");
        // From a part-row offset a notch still lands on a boundary.
        trackpad_scroll(window, 5.0);
        require(!on_row_boundary(family, *view, ScrollSnap::none), name + ": a precise scroll leaves part of a row");
        send_wheel(window, -1.0, WheelDeltaUnit::lines, WheelPhase::none);
        require(on_row_boundary(family, *view, ScrollSnap::none), name + ": a notch from there lands on a boundary");
        row = notched / 3.0;
        require(row > 8.0, name + ": its rows are taller than the proximity checks' travel");
    }
    {
        // snap none: the rows move by exactly the pixels and stay.
        std::shared_ptr<Control> view = family.make();
        Window window(view, {240.0, 200.0});
        window.perform_layout();
        const double start = vertical_position(*view);
        trackpad_scroll(window, 5.0);
        require(near(vertical_position(*view), start + 5.0), name + ": a precise scroll moves it by its pixels");
        settle_frames(window);
        require(near(vertical_position(*view), start + 5.0), name + ": and under scroll_snap none it stays there");
        require(!window.scroll_snap_running(), name + ": nothing snaps");
        // Pixels across a boundary are still exact.
        trackpad_scroll(window, row * 1.5);
        require(near(vertical_position(*view), start + 5.0 + row * 1.5), name + ": across rows too");
    }
    {
        // mandatory: the scroll's rest settles on the nearer boundary, past
        // the middle of a row on the next one.
        std::shared_ptr<Control> view = family.make();
        family.set_snap(*view, ScrollSnap::mandatory);
        Window window(view, {240.0, 200.0});
        window.perform_layout();
        const double start = vertical_position(*view);
        trackpad_scroll(window, row * 0.7);
        require(near(vertical_position(*view), start + row * 0.7), name + ": mandatory still scrolls by the pixels");
        settle_frames(window);
        require(!window.scroll_snap_running(), name + ": the mandatory snap comes to rest");
        require(near(vertical_position(*view), start + row), name + ": on the next row's boundary");
        trackpad_scroll(window, row * 0.2);
        settle_frames(window);
        require(near(vertical_position(*view), start + row), name + ": and from near one back onto it");
    }
    {
        // proximity: within its fraction of a row it settles; further from
        // a boundary it stays.
        std::shared_ptr<Control> view = family.make();
        family.set_snap(*view, ScrollSnap::proximity);
        Window window(view, {240.0, 200.0});
        window.perform_layout();
        const double start = vertical_position(*view);
        trackpad_scroll(window, row * 0.15);
        settle_frames(window);
        require(near(vertical_position(*view), start), name + ": proximity settles a rest near a boundary on it");
        trackpad_scroll(window, row * 0.45);
        settle_frames(window);
        require(near(vertical_position(*view), start + row * 0.45), name + ": and leaves one far from it");
        require(!window.scroll_snap_running(), name + ": with nothing left running");
    }
}

void test_precise_scrolling_in_every_list_family() {
    for (const ListFamily& family : list_families) require_precise_scrolling(family);
}

// A grid of buttons, 60 by 30, every 90 units across and 70 down, over a
// scrolling panel's `extent` (the grid itself overflows it): at any scroll
// position some button is shown whole.
std::vector<std::shared_ptr<Button>> button_grid(Panel& panel, Size extent, const std::string& prefix) {
    std::vector<std::shared_ptr<Button>> buttons;
    for (double y = 10.0; y + 30.0 <= extent.height; y += 70.0) {
        for (double x = 10.0; x + 60.0 <= extent.width; x += 90.0) {
            std::shared_ptr<Button> button = make_control<Button>(
                StableId(prefix + "." + std::to_string(buttons.size())), "B");
            (*button).set_requested_bounds({x, y, 60.0, 30.0});
            panel.add_child(button);
            buttons.push_back(button);
        }
    }
    return buttons;
}

// Whether `inner` lies wholly inside `outer`.
bool encloses(Rect outer, Rect inner) {
    return inner.x >= outer.x && inner.y >= outer.y && inner.right() <= outer.right() &&
           inner.bottom() <= outer.bottom();
}

// The first button of `buttons` the window shows whole: inside the window
// and inside the viewport of each of `scrollers` (in window coordinates).
std::shared_ptr<Button> shown_whole(const std::vector<std::shared_ptr<Button>>& buttons,
                                    const std::vector<const Panel*>& scrollers, Size window_size) {
    for (const std::shared_ptr<Button>& button : buttons) {
        const Rect arranged = (*button).committed_arranged_bounds();
        const Rect seen = (*button).rectangle_to_window({0.0, 0.0, arranged.width, arranged.height});
        bool whole = encloses({0.0, 0.0, window_size.width, window_size.height}, seen);
        for (const Panel* scroller : scrollers) {
            whole = whole && encloses((*scroller).rectangle_to_window((*scroller).viewport_rectangle()), seen);
        }
        if (whole) return button;
    }
    return nullptr;
}

// Taps the centre of a button the window shows whole and requires that it
// clicked and that no scroller in `scrollers` moved.
void require_tap_keeps_offsets(Window& window, const std::vector<std::shared_ptr<Button>>& buttons,
                               const std::vector<Panel*>& scrollers, Size window_size, const std::string& where) {
    window.perform_layout();
    std::vector<const Panel*> seen_through;
    std::vector<Point> before;
    for (Panel* scroller : scrollers) {
        seen_through.push_back(scroller);
        before.push_back((*scroller).scroll_position());
    }
    const std::shared_ptr<Button> target = shown_whole(buttons, seen_through, window_size);
    require(target != nullptr, where + ": some button is shown whole");
    std::size_t clicks = 0U;
    const SubscriptionToken clicked = (*target).click().subscribe(CountEvent{&clicks});
    const Rect arranged = (*target).committed_arranged_bounds();
    const Rect seen = (*target).rectangle_to_window({0.0, 0.0, arranged.width, arranged.height});
    TouchHost host(window);
    host.tap(1U, Point{seen.x + seen.width / 2.0, seen.y + seen.height / 2.0});
    settle_frames(window);
    require(clicks == 1U, where + ": the tap clicks the button");
    for (std::size_t index = 0U; index < scrollers.size(); ++index) {
        const Point after = (*scrollers[index]).scroll_position();
        require(near(after.x, before[index].x) && near(after.y, before[index].y),
                where + ": and moves no scroller (scroller " + std::to_string(index) + ")");
    }
}

// The four corners a scroller can rest at, as scroll_to targets (clamped).
constexpr std::size_t corner_count = 4U;
const Point corners[corner_count] = {{0.0, 0.0}, {1.0e6, 0.0}, {0.0, 1.0e6}, {1.0e6, 1.0e6}};
const char* const corner_names[corner_count] = {"top left", "top right", "bottom left", "bottom right"};

void test_a_tap_on_a_shown_control_never_scrolls() {
    const Size window_size{260.0, 200.0};
    for (std::size_t corner = 0U; corner < corner_count; ++corner) {
        // One scroller, its buttons over twice the window each way.
        std::shared_ptr<Panel> panel = make_control<Panel>(StableId("touch.reveal.single"));
        (*panel).auto_scroll = true;
        const std::vector<std::shared_ptr<Button>> buttons =
            button_grid(*panel, {window_size.width * 2.0, window_size.height * 2.0}, "touch.reveal.single");
        Window window(panel, window_size);
        window.perform_layout();
        static_cast<void>((*panel).scroll_to(corners[corner]));
        require_tap_keeps_offsets(window, buttons, {panel.get()}, window_size,
                                  std::string("one scroller at its ") + corner_names[corner]);
    }
    for (std::size_t outer_corner = 0U; outer_corner < corner_count; ++outer_corner) {
        for (std::size_t inner_corner = 0U; inner_corner < corner_count; ++inner_corner) {
            // A pane larger than the outer view, itself scrolling content
            // larger than it: the outer never shows the pane whole.
            std::shared_ptr<Panel> outer = make_control<Panel>(StableId("touch.reveal.outer"));
            (*outer).auto_scroll = true;
            std::shared_ptr<Panel> inner = make_control<Panel>(StableId("touch.reveal.inner"));
            (*inner).auto_scroll = true;
            (*inner).set_requested_bounds({30.0, 30.0, window_size.width * 1.6, window_size.height * 1.6});
            // The margin only widens the outer's content: added first, so
            // the pane lies above it, and transparent to the pointer, so
            // no tap meant for the pane's buttons lands on it.
            std::shared_ptr<Control> margin = make_control<Control>(StableId("touch.reveal.margin"));
            (*margin).set_requested_bounds({0.0, 0.0, window_size.width * 2.0, window_size.height * 2.0});
            (*margin).hit_test_transparent = true;
            (*outer).add_child(margin);
            (*outer).add_child(inner);
            const std::vector<std::shared_ptr<Button>> buttons =
                button_grid(*inner, {window_size.width * 3.0, window_size.height * 3.0}, "touch.reveal.deep");
            Window window(outer, window_size);
            window.perform_layout();
            static_cast<void>((*inner).scroll_to(corners[inner_corner]));
            window.perform_layout();
            static_cast<void>((*outer).scroll_to(corners[outer_corner]));
            require_tap_keeps_offsets(window, buttons, {outer.get(), inner.get()}, window_size,
                                      std::string("a pane at its ") + corner_names[inner_corner] +
                                          " in a view at its " + corner_names[outer_corner]);
        }
    }
}

// Counts a control's magnify gestures by phase.
struct CountGesture final {
    std::size_t* began{};
    double* scale{};
    void operator()(const GestureEventArgs& args) const {
        if (args.kind == GestureKind::magnify && args.gesture_phase == GesturePhase::began) {
            ++(*began);
            *scale = args.scale;
        }
    }
};

void test_a_gesture_subscriber_gets_the_pinch() {
    std::shared_ptr<Panel> panel = make_control<Panel>(StableId("touch.pinch.zone"));
    (*panel).set_touch_action(TouchAction::pinch_zoom);
    std::size_t began = 0U;
    double scale = 0.0;
    const SubscriptionToken gestures = (*panel).gesture().subscribe(CountGesture{&began, &scale});
    Window window(panel, {400.0, 300.0});
    window.perform_layout();
    require(window.gesture_input_requested(), "subscribing to gesture() asks the window for gestures");
    TouchHost host(window);
    host.down(1U, Point{160.0, 150.0});
    host.wait(10U);
    host.down(2U, Point{240.0, 150.0});
    for (int step = 1; step <= 10; ++step) {
        host.wait(10U);
        host.move(1U, Point{160.0 - 6.0 * step, 150.0});
        host.move(2U, Point{240.0 + 6.0 * step, 150.0});
    }
    host.up(1U, Point{100.0, 150.0});
    host.up(2U, Point{300.0, 150.0});
    require(began == 1U && scale > 1.0, "two fingers spreading on it arrive as one magnify that grows");
}

// Counts a control's magnify began events.
struct CountMagnify final {
    std::size_t* began{};
    void operator()(const GestureEventArgs& args) const {
        if (args.kind == GestureKind::magnify && args.gesture_phase == GesturePhase::began) ++(*began);
    }
};

// `view`, the window's root, overflowing vertically and subscribed to
// gesture(): two fingers landing side by side, then travelling up 120
// units while spreading to twice their distance and turning 30 degrees,
// scroll it down and raise no magnify.
void require_two_fingers_scroll(Window& window, Control& view, const std::string& family) {
    std::size_t magnified = 0U;
    const SubscriptionToken gestures = view.gesture().subscribe(CountMagnify{&magnified});
    window.perform_layout();
    require(window.gesture_input_requested(), family + ": its window asks for gestures");
    const Point start{120.0, 150.0};
    const Point before = pan_position(view, start);
    TouchHost host(window);
    host.down(1U, Point{90.0, 150.0});
    host.wait(10U);
    host.down(2U, Point{150.0, 150.0});
    const double radians = 30.0 / 57.29577951308232;
    for (int step = 1; step <= 12; ++step) {
        host.wait(10U);
        const double part = static_cast<double>(step) / 12.0;
        const double half = 30.0 * (1.0 + part);
        const double turn = radians * part;
        const Point centre{120.0, 150.0 - 120.0 * part};
        host.move(1U, Point{centre.x - half * std::cos(turn), centre.y + half * std::sin(turn)});
        host.move(2U, Point{centre.x + half * std::cos(turn), centre.y - half * std::sin(turn)});
    }
    host.wait(150U);
    host.up(1U, Point{68.0, 60.0});
    host.up(2U, Point{172.0, 0.0});
    const Point after = pan_position(view, start);
    require(after.y > before.y, family + ": two fingers travelling up scroll it");
    require(magnified == 0U, family + ": and raise no magnify, spreading and turning as they go");
    require(!host.pressed_seen(), family + ": and press nothing");
}

void test_two_fingers_on_every_scroller_pan() {
    {
        std::shared_ptr<Panel> panel = scrolling_panel("touch.two.panel", 1000.0);
        Window window(panel, {240.0, 200.0});
        require_two_fingers_scroll(window, *panel, "a scrolling panel");
    }
    for (const ListFamily& family : list_families) {
        std::shared_ptr<Control> view = family.make();
        Window window(view, {240.0, 200.0});
        require_two_fingers_scroll(window, *view, family.name);
    }
}

// Counts the context requests a control receives.
struct CountContext final {
    std::size_t* count{};
    void operator()(ContextMenuRequest& request) const {
        ++(*count);
        request.handled = true;
    }
};

void test_only_touch_holds_into_a_context_request() {
    std::shared_ptr<Panel> panel = make_control<Panel>(StableId("touch.hold.target"));
    std::size_t requests = 0U;
    const SubscriptionToken context = (*panel).context_menu_requested().subscribe(CountContext{&requests});
    Window window(panel, {300.0, 200.0});
    window.perform_layout();
    const std::uint64_t epoch = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(FrameClock::now().time_since_epoch()).count());
    const std::array<PointerButton, 2U> buttons{PointerButton::primary, PointerButton::middle};
    for (const PointerButton button : buttons) {
        PointerEvent press{};
        press.action = PointerAction::down;
        press.button = button;
        press.position = Point{150.0, 100.0};
        press.pointer_id = 1U;
        press.timestamp_nanoseconds = epoch;
        static_cast<void>(window.dispatch_pointer(press));
        require(!window.touch_hold_ring_shown(), "a mouse press shows no hold ring");
        PointerEvent tremble = press;
        tremble.action = PointerAction::move;
        tremble.button = PointerButton::none;
        tremble.position = Point{151.0, 101.0};
        tremble.timestamp_nanoseconds = epoch + 1500U * millisecond;
        static_cast<void>(window.dispatch_pointer(tremble));
        PointerEvent release = press;
        release.action = PointerAction::up;
        release.position = tremble.position;
        release.timestamp_nanoseconds = epoch + 3000U * millisecond;
        static_cast<void>(window.dispatch_pointer(release));
        window.perform_layout();
        require(!window.touch_hold_ring_shown(), "a mouse press held past the hold time shows no ring");
        require(requests == 0U, "and raises no context request");
    }
    TouchHost host(window);
    host.down(1U, Point{150.0, 100.0});
    require(window.touch_hold_ring_shown() && !window.touch_hold_ring_completed(),
            "a finger shows the hold ring as it lands");
    host.wait(900U);
    host.hold_wake();
    require(window.touch_hold_ring_completed() && requests == 0U,
            "held still past the hold time, the ring completes and nothing is requested yet");
    host.up(1U, Point{150.0, 100.0});
    require(!window.touch_hold_ring_shown() && requests == 1U, "lifted, the ring goes and the request is raised");
    host.wait(400U);
    host.down(2U, Point{150.0, 100.0});
    host.wait(900U);
    host.hold_wake();
    host.move(2U, Point{190.0, 100.0});
    require(!window.touch_hold_ring_shown(), "moved past the slop after the ring completed, the ring goes");
    host.up(2U, Point{190.0, 100.0});
    require(requests == 1U && !host.pressed_seen(), "and its lift requests nothing and presses nothing");
}

} // namespace

int main() {
    try {
        test_every_scrolling_family_pans();
        test_a_track_bar_in_a_scroll_view();
        test_a_text_box_keeps_its_drag();
        test_a_pan_from_a_button_never_clicks();
        test_a_fling_decays_to_rest();
        test_a_fling_stops_at_the_edge();
        test_a_new_contact_stops_the_fling();
        test_precise_scrolling_in_every_list_family();
        test_a_tap_on_a_shown_control_never_scrolls();
        test_a_gesture_subscriber_gets_the_pinch();
        test_two_fingers_on_every_scroller_pan();
        test_only_touch_holds_into_a_context_request();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "touch action tests passed\n";
    return EXIT_SUCCESS;
}
