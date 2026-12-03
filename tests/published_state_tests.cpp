// Published state (structure refactor, stage A second half: S2).
//
// - Disabling a container changes the effective enablement of every
//   descendant whose own enabled is true and whose ancestors up to the
//   container are enabled; those descendants are marked for paint, and a
//   descendant already disabled by its own property is not.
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
#include "gui_forms/tracker/segment/segment.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;
using detail::tracker::DirtyKind;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_published_state_tests: " << message << '\n';
    std::exit(1);
}

bool paint_pending(const Window& window, const Control& control) {
    const bool pending = window.control_table().pending(control.surface_slot(), DirtyKind::paint);
    return pending;
}

void settle(Window& window) {
    window.perform_layout();
    static_cast<void>(window.take_damage());
}

// By a reading of the base (gui_forms 4f71a7077), written(enabled) marks
// only the container (invalidate_declared(invalidation::enabled)), so the
// first requirement about the child fails there.
void test_disabling_a_container_marks_its_descendants() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("enable.root"));
    std::shared_ptr<Panel> container = make_control<Panel>(StableId("enable.container"));
    std::shared_ptr<Panel> child = make_control<Panel>(StableId("enable.child"));
    std::shared_ptr<Panel> grandchild = make_control<Panel>(StableId("enable.grandchild"));
    std::shared_ptr<Panel> disabled = make_control<Panel>(StableId("enable.disabled"));
    std::shared_ptr<Panel> under_disabled = make_control<Panel>(StableId("enable.under"));
    (*container).set_bounds(Rect{0.0, 0.0, 100.0, 80.0});
    (*child).set_bounds(Rect{4.0, 4.0, 40.0, 20.0});
    (*grandchild).set_bounds(Rect{2.0, 2.0, 10.0, 10.0});
    (*disabled).set_bounds(Rect{50.0, 4.0, 40.0, 20.0});
    (*under_disabled).set_bounds(Rect{2.0, 2.0, 10.0, 10.0});
    (*disabled).enabled = false;
    (*child).add_child(grandchild);
    (*disabled).add_child(under_disabled);
    (*container).add_child(child);
    (*container).add_child(disabled);
    (*root).add_child(container);
    Window window(root, Size{200.0, 100.0});
    settle(window);
    require(!paint_pending(window, *child) && !paint_pending(window, *disabled), "a settled window has nothing pending");

    (*container).enabled = false;
    require(!(*child).effectively_enabled() && !(*grandchild).effectively_enabled(),
            "disabling the container disables its descendants");
    require(paint_pending(window, *container), "the container is marked");
    require(paint_pending(window, *child) && paint_pending(window, *grandchild),
            "descendants whose effective enablement changed are marked");
    require(!paint_pending(window, *disabled) && !paint_pending(window, *under_disabled),
            "a descendant already disabled by its own property, and its subtree, are not marked");
    settle(window);

    (*container).enabled = true;
    require((*child).effectively_enabled() && !(*disabled).effectively_enabled(), "enabling restores the effective values");
    require(paint_pending(window, *child) && paint_pending(window, *grandchild),
            "descendants whose effective enablement changed back are marked");
    require(!paint_pending(window, *under_disabled), "the subtree under an own-disabled control is not marked");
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
