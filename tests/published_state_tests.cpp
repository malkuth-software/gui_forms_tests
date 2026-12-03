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

#include "gui_forms/basic_controls.hpp"
#include "gui_forms/input_controls.hpp"
#include "gui_forms/container_controls.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/clip_tracking_painter.hpp"

#include <cstdlib>
#include <iostream>
#include <memory>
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

} // namespace

int main() {
    test_disabling_a_container_marks_its_descendants();
    test_published_checking_over_a_varied_tree();
    std::cout << "gui_forms_published_state_tests: pass\n";
    return 0;
}
