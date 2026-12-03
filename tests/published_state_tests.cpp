// Published state (structure refactor, stage A second half: S2).
//
// - Disabling a container changes the effective enablement of its
//   descendants; they are marked for paint (one subtree mark of the
//   container), and a control outside the container is not.
// - The published-checking switch (detail::set_published_checking): with it
//   on, every read of a sampled answer also asks the control's virtual and
//   ends the process on a difference. A varied tree of stock controls is
//   attached, laid out, painted, hovered, focused, moved between windows and
//   restyled with the switch on; reaching the end is the pass.
// - Published control states (stage B, SB-1): a control's anatomy states are
//   sampled at the settle of each paint mark and at the framework's hover
//   and focus changes, and read in the paint pass in place of the virtual.
//   With checking on, each read in the paint pass is compared with a fresh
//   anatomy_states(): hovering, pressing, focusing by pointer and by key
//   (the focus cue), disabling, specimen states and the visual status are
//   driven over a varied tree and painted after each; reaching the end is
//   the pass.
// - Published geometry reports (stage C, SC-1): a control's visual outsets
//   and child viewport are sampled at its marks, its arrange and after its
//   routines, and read in the paint pass in place of the virtuals. With
//   checking on, sizes, presses, a window resize and a hand-presented
//   business card (whose outsets follow the window) are painted after
//   each; reaching the end is the pass.

#include "gui_forms/basic_controls.hpp"
#include "gui_forms/input_controls.hpp"
#include "gui_forms/container_controls.hpp"
#include "gui_forms/components/business_card/business_card.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/tracker/record/record.hpp"
#include "gui_forms/tracker/segment/segment.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/clip_tracking_painter.hpp"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_published_state_tests: " << message << '\n';
    std::exit(1);
}

// A layout pass, a paint of the whole client (which clears the painted
// controls' paint marks) and the damage taken.
void settle(Window& window) {
    window.perform_layout();
    test_support::ClipTrackingPainter painter{};
    const Size client = window.client_size();
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, client.width, client.height}));
    static_cast<void>(window.take_damage());
}

bool paint_dirty(const Control& control) {
    // dirty() settles the window first, so the container's subtree mark has
    // reached its descendants.
    const bool dirty = has_dirty(control.dirty(), Dirty::paint);
    return dirty;
}

// By a reading of the base (gui_forms 4f71a7077), written(enabled) marks
// only the container (invalidate_declared(invalidation::enabled)), so the
// requirement about the child and grandchild fails there. The fix marks
// the container's subtree once, so a descendant already disabled by its own
// property is marked too and repaints unchanged.
void test_disabling_a_container_marks_its_descendants() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("enable.root"));
    std::shared_ptr<Panel> container = make_control<Panel>(StableId("enable.container"));
    std::shared_ptr<Panel> child = make_control<Panel>(StableId("enable.child"));
    std::shared_ptr<Panel> grandchild = make_control<Panel>(StableId("enable.grandchild"));
    std::shared_ptr<Panel> sibling = make_control<Panel>(StableId("enable.sibling"));
    (*container).set_bounds(Rect{0.0, 0.0, 100.0, 80.0});
    (*child).set_bounds(Rect{4.0, 4.0, 40.0, 20.0});
    (*grandchild).set_bounds(Rect{2.0, 2.0, 10.0, 10.0});
    (*sibling).set_bounds(Rect{110.0, 4.0, 40.0, 20.0});
    (*child).add_child(grandchild);
    (*container).add_child(child);
    (*root).add_child(container);
    (*root).add_child(sibling);
    Window window(root, Size{200.0, 100.0});
    settle(window);
    require(!paint_dirty(*child) && !paint_dirty(*grandchild), "a settled window has nothing dirty");

    (*container).enabled = false;
    require(!(*child).effectively_enabled() && !(*grandchild).effectively_enabled(),
            "disabling the container disables its descendants");
    require(paint_dirty(*container), "the container is marked");
    require(paint_dirty(*child) && paint_dirty(*grandchild), "its descendants are marked");
    require(!paint_dirty(*sibling), "a control outside the container is not marked");
    settle(window);

    (*container).enabled = true;
    require((*child).effectively_enabled(), "enabling restores the effective values");
    require(paint_dirty(*child) && paint_dirty(*grandchild), "its descendants are marked again");
}

// The focused record in a window's segment header never names a record
// that segment does not index: it is null, or the record of the window's
// focused control, which the segment indexes.
void require_focused_record_sound(const Window& window, std::string_view message) {
    const detail::tracker::Segment& segment = window.control_table();
    const detail::tracker::Record* const focused = segment.surface_facts().focused;
    if (focused == nullptr) return;
    const Control::Ptr control = window.focused_control();
    require(control != nullptr && (*control).is_alive(), message);
    require(segment.record_at((*control).surface_slot()) == focused, message);
}

// A window whose focus is on `target`, a button inside `parent`.
struct FocusFixture final {
    std::shared_ptr<Panel> root;
    std::shared_ptr<Panel> parent;
    std::shared_ptr<Button> target;
    std::unique_ptr<Window> window;
};

FocusFixture focused_fixture(std::string_view name) {
    FocusFixture fixture{};
    fixture.root = make_control<Panel>(StableId(std::string(name) + ".root"));
    fixture.parent = make_control<Panel>(StableId(std::string(name) + ".parent"));
    fixture.target = make_control<Button>(StableId(std::string(name) + ".target"));
    (*fixture.parent).set_bounds(Rect{0.0, 0.0, 120.0, 80.0});
    (*fixture.target).set_bounds(Rect{4.0, 4.0, 80.0, 24.0});
    (*fixture.parent).add_child(fixture.target);
    (*fixture.root).add_child(fixture.parent);
    fixture.window = std::make_unique<Window>(fixture.root, Size{200.0, 100.0});
    settle(*fixture.window);
    require((*fixture.window).request_focus(fixture.target), "the target takes focus");
    require((*fixture.window).control_table().surface_facts().focused != nullptr, "the header names the focus");
    require_focused_record_sound(*fixture.window, "the focused record is the target's");
    return fixture;
}

void test_the_focused_record_cannot_dangle() {
    {
        FocusFixture fixture = focused_fixture("dangle.detach");
        Control::Ptr removed = (*fixture.parent).remove_child((*fixture.target).runtime_id());
        require_focused_record_sound(*fixture.window, "(a) detaching the focused control");
        require((*fixture.window).control_table().surface_facts().focused == nullptr, "(a) no focused record");
    }
    {
        FocusFixture fixture = focused_fixture("dangle.parent");
        Control::Ptr removed = (*fixture.root).remove_child((*fixture.parent).runtime_id());
        require_focused_record_sound(*fixture.window, "(b) detaching the focused control's parent");
    }
    {
        FocusFixture fixture = focused_fixture("dangle.move");
        std::shared_ptr<Panel> other_root = make_control<Panel>(StableId("dangle.move.other"));
        Window other(other_root, Size{200.0, 100.0});
        Control::Ptr removed = (*fixture.parent).remove_child((*fixture.target).runtime_id());
        (*other_root).add_child(std::move(removed));
        settle(other);
        require_focused_record_sound(*fixture.window, "(c) moving the focused control to another window");
        require_focused_record_sound(other, "(c) the other window");
    }
    {
        FocusFixture fixture = focused_fixture("dangle.dispose");
        (*fixture.target).dispose();
        require_focused_record_sound(*fixture.window, "(d) disposing the focused control");
    }
    {
        FocusFixture fixture = focused_fixture("dangle.window");
        fixture.window.reset();
        // The header ended with the window's segment; the control it named
        // is indexed by no segment.
        require(!(*fixture.target).surface_slot().assigned(), "(e) the window's end unindexes its controls");
    }
}

// The switch's own test: a varied tree with the switch on.
void test_published_checking_over_a_varied_tree() {
    detail::set_published_checking(true);
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("checking.root"));
    std::shared_ptr<Button> button = make_control<Button>(StableId("checking.button"));
    std::shared_ptr<CheckBox> check = make_control<CheckBox>(StableId("checking.check"));
    std::shared_ptr<Label> label = make_control<Label>(StableId("checking.label"));
    std::shared_ptr<TextBox> text = make_control<TextBox>(StableId("checking.text"));
    std::shared_ptr<ListBox> list = make_control<ListBox>(StableId("checking.list"));
    std::shared_ptr<GroupBox> group = make_control<GroupBox>(StableId("checking.group"));
    std::shared_ptr<Panel> inner = make_control<Panel>(StableId("checking.inner"));
    (*button).set_bounds(Rect{4.0, 4.0, 80.0, 24.0});
    (*check).set_bounds(Rect{4.0, 32.0, 80.0, 24.0});
    (*label).set_bounds(Rect{4.0, 60.0, 80.0, 20.0});
    (*text).set_bounds(Rect{90.0, 4.0, 100.0, 24.0});
    (*list).set_bounds(Rect{90.0, 32.0, 100.0, 60.0});
    (*group).set_bounds(Rect{200.0, 4.0, 100.0, 90.0});
    (*inner).set_bounds(Rect{8.0, 20.0, 60.0, 40.0});
    (*group).add_child(inner);
    (*root).add_child(button);
    (*root).add_child(check);
    (*root).add_child(label);
    (*root).add_child(text);
    (*root).add_child(list);
    (*root).add_child(group);
    Window window(root, Size{320.0, 120.0});
    settle(window);
    static_cast<void>(window.request_focus(button));
    settle(window);
    static_cast<void>(window.request_focus(text));
    (*check).enabled = false;
    (*label).visible = false;
    settle(window);
    (*label).visible = true;
    (*group).set_bounds(Rect{200.0, 4.0, 110.0, 100.0});
    settle(window);

    std::shared_ptr<Panel> other_root = make_control<Panel>(StableId("checking.other"));
    Window other(other_root, Size{200.0, 100.0});
    Control::Ptr moved = (*root).remove_child((*group).runtime_id());
    (*other_root).add_child(std::move(moved));
    settle(other);
    settle(window);
    detail::set_published_checking(false);
}

void move_pointer(Window& window, Point position) {
    PointerEvent move{PointerAction::move, PointerButton::none, position};
    static_cast<void>(window.dispatch_pointer(move));
}

void press_pointer(Window& window, Point position) {
    move_pointer(window, position);
    PointerEvent down{PointerAction::down, PointerButton::primary, position};
    static_cast<void>(window.dispatch_pointer(down));
    settle(window);
    PointerEvent up{PointerAction::up, PointerButton::primary, position};
    static_cast<void>(window.dispatch_pointer(up));
}

void press_tab(Window& window) {
    KeyEvent tab{};
    tab.action = KeyAction::down;
    tab.physical_key = PhysicalKey::tab;
    static_cast<void>(window.dispatch_key(tab));
    KeyEvent release = tab;
    release.action = KeyAction::up;
    static_cast<void>(window.dispatch_key(release));
}

// Every change of a control's states the framework or the control makes,
// each followed by a paint, with checking on: a published sample that is
// stale when the paint pass reads it fails fast.
void test_published_states_follow_every_change() {
    detail::set_published_checking(true);
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("states.root"));
    std::shared_ptr<Button> button = make_control<Button>(StableId("states.button"));
    std::shared_ptr<CheckBox> check = make_control<CheckBox>(StableId("states.check"));
    std::shared_ptr<RadioButton> radio = make_control<RadioButton>(StableId("states.radio"));
    std::shared_ptr<TextBox> text = make_control<TextBox>(StableId("states.text"));
    std::shared_ptr<Label> label = make_control<Label>(StableId("states.label"));
    std::shared_ptr<GroupBox> group = make_control<GroupBox>(StableId("states.group"));
    std::shared_ptr<Button> inner = make_control<Button>(StableId("states.inner"));
    (*button).set_bounds(Rect{4.0, 4.0, 80.0, 24.0});
    (*check).set_bounds(Rect{4.0, 32.0, 80.0, 24.0});
    (*radio).set_bounds(Rect{4.0, 60.0, 80.0, 24.0});
    (*text).set_bounds(Rect{90.0, 4.0, 100.0, 24.0});
    (*label).set_bounds(Rect{90.0, 32.0, 100.0, 20.0});
    (*group).set_bounds(Rect{200.0, 4.0, 110.0, 90.0});
    (*inner).set_bounds(Rect{8.0, 24.0, 80.0, 24.0});
    (*group).add_child(inner);
    (*root).add_child(button);
    (*root).add_child(check);
    (*root).add_child(radio);
    (*root).add_child(text);
    (*root).add_child(label);
    (*root).add_child(group);
    Window window(root, Size{320.0, 120.0});
    settle(window);

    // Hover: over the button, over a label (whose anatomy may not declare
    // hot: sampled at the hover itself), over the inner button, and off.
    move_pointer(window, Point{20.0, 12.0});
    settle(window);
    move_pointer(window, Point{100.0, 40.0});
    settle(window);
    move_pointer(window, Point{230.0, 40.0});
    settle(window);
    move_pointer(window, Point{318.0, 118.0});
    settle(window);

    // Press and focus by pointer, then by key (the focus cue).
    press_pointer(window, Point{20.0, 40.0});
    settle(window);
    press_pointer(window, Point{20.0, 12.0});
    settle(window);
    press_tab(window);
    settle(window);
    press_tab(window);
    settle(window);
    static_cast<void>(window.request_focus(inner));
    settle(window);

    // Enablement from above, the control's own value states, specimen
    // states and the visual status.
    (*group).enabled = false;
    settle(window);
    (*group).enabled = true;
    (*check).checked = true;
    (*radio).checked = true;
    settle(window);
    AnatomyStateSet shown{};
    shown.insert(AnatomyState::hot);
    shown.insert(AnatomyState::pressed);
    (*button).set_specimen_states(shown);
    settle(window);
    (*button).set_specimen_states(AnatomyStateSet{});
    (*text).set_visual_status(ControlVisualStatus::invalid);
    settle(window);
    (*text).set_visual_status(ControlVisualStatus::normal);
    settle(window);
    detail::set_published_checking(false);
}

// Every change that moves a control's geometry reports, each followed by a
// paint, with checking on: a published outset or child viewport that is
// stale when the paint pass reads it fails fast.
void test_published_geometry_reports_follow_every_change() {
    detail::set_published_checking(true);
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("reports.root"));
    std::shared_ptr<Button> button = make_control<Button>(StableId("reports.button"));
    std::shared_ptr<Panel> holder = make_control<Panel>(StableId("reports.holder"));
    std::shared_ptr<Button> inner = make_control<Button>(StableId("reports.inner"));
    std::shared_ptr<BusinessCard> card =
        make_control<BusinessCard>(StableId("reports.card"), BusinessCardPresentation::hand);
    (*button).set_bounds(Rect{4.0, 4.0, 80.0, 24.0});
    (*holder).set_bounds(Rect{100.0, 4.0, 120.0, 80.0});
    (*inner).set_bounds(Rect{4.0, 4.0, 60.0, 24.0});
    (*card).set_bounds(Rect{230.0, 10.0, 80.0, 50.0});
    (*holder).add_child(inner);
    (*root).add_child(button);
    (*root).add_child(holder);
    (*root).add_child(card);
    Window window(root, Size{320.0, 120.0});
    settle(window);

    // Sizes: a committed size changes with no paint mark.
    (*button).set_bounds(Rect{4.0, 4.0, 90.0, 30.0});
    settle(window);
    (*holder).set_bounds(Rect{100.0, 4.0, 110.0, 70.0});
    settle(window);
    // A press and a hover, whose outsets follow the button's states.
    press_pointer(window, Point{20.0, 12.0});
    settle(window);
    move_pointer(window, Point{110.0, 12.0});
    settle(window);
    // The window resized, and the card moved in it: the card's outsets
    // reach the window's edges.
    window.resize(Size{360.0, 140.0});
    settle(window);
    (*card).set_bounds(Rect{240.0, 20.0, 80.0, 50.0});
    settle(window);
    detail::set_published_checking(false);
}

} // namespace

int main() {
    test_disabling_a_container_marks_its_descendants();
    test_the_focused_record_cannot_dangle();
    test_published_checking_over_a_varied_tree();
    test_published_states_follow_every_change();
    test_published_geometry_reports_follow_every_change();
    std::cout << "gui_forms_published_state_tests: pass\n";
    return 0;
}
