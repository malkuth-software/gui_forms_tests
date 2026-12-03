// Content marks (structure refactor E-0): a control's kept resolutions stand
// on what its parts are made of, not on its paint marks.
// - A paint mark (a state's or a value's) leaves the control's content-mark
//   count, and its kept recipes and plans are found again without being
//   cleared.
// - A write that changes what the parts are made of marks Dirty::style: an
//   ancestor's back colour clears the control's kept table at the next
//   resolution (the write advances the inherited generation the table
//   stands on), and advances the control's content-mark count when the
//   ancestor's subtree mark settles (write, record, settle).
// - Published checking: hovers, presses and a back-colour change, painting
//   after each, compare every kept answer used with a fresh one; reaching
//   the end is the pass.

#include "gui_forms/basic_controls.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/tracker/record/record.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/window/window.hpp"
#include "src/core/control/control/control_tree_access.hpp"
#include "src/core/resolver/kept_resolutions.hpp"
#include "support/command_log_painter.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stxlib/optional.hpp>
#include <string_view>

namespace {
using namespace gui_forms;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_content_marks_tests: " << message << '\n';
    std::exit(1);
}

void paint_all(Window& window) {
    window.perform_layout();
    test_support::CommandLogPainter painter{};
    const Size client = window.client_size();
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, client.width, client.height}));
    static_cast<void>(window.take_damage());
}

std::uint64_t content_marks_of(const Control& control) {
    return detail::tracker::style_marks(detail::ControlTreeAccess::record(control)).content_marks;
}

std::size_t kept_count(const Control& control) {
    const detail::KeptResolutions& kept = detail::kept_storage_of(control);
    return kept.recipes.size() + kept.plans.size();
}

void pointer(Window& window, PointerAction action, PointerButton button, Point position) {
    PointerEvent event{action, button, position};
    static_cast<void>(window.dispatch_pointer(event));
}

void test_paint_mark_keeps_resolutions() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("content.root"));
    (*root).set_requested_bounds(Rect{0.0, 0.0, 200.0, 100.0});
    std::shared_ptr<Button> button = make_control<Button>(StableId("content.button"));
    (*button).set_requested_bounds(Rect{10.0, 10.0, 80.0, 24.0});
    (*root).add_child(button);
    Window window(root, Size{200.0, 100.0});
    paint_all(window);
    const std::size_t kept = kept_count(*button);
    require(kept > 0U, "painting the button keeps resolutions");
    const std::uint64_t content = content_marks_of(*button);

    (*button).invalidate(Dirty::paint);
    require(content_marks_of(*button) == content, "a paint mark takes no content mark");
    static_cast<void>(detail::kept_resolutions_of(*button));
    require(kept_count(*button) == kept, "a paint mark leaves the kept resolutions");
    paint_all(window);
    require(kept_count(*button) >= kept, "the repaint finds its kept resolutions");

    // The write records a subtree mark on the ancestor; the button's
    // content mark is applied when it settles. Before that, the kept table
    // stands on the inherited generation the write advanced.
    (*root).back_color = stxlib::Optional<Color>::of(Color{30, 60, 90, 255});
    static_cast<void>(detail::kept_resolutions_of(*button));
    require(kept_count(*button) == 0U, "an ancestor's back colour clears the kept resolutions");
    // A read barrier settles the marks (Control::dirty), without a layout or
    // a routine that would fill the table again.
    static_cast<void>((*button).dirty());
    require(content_marks_of(*button) > content, "an ancestor's back colour is a content mark on the button");
    paint_all(window);
    require(kept_count(*button) > 0U, "the repaint keeps resolutions again");
}

void test_checked_kept_answers() {
    detail::set_published_checking(true);
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("checked.root"));
    (*root).set_requested_bounds(Rect{0.0, 0.0, 200.0, 100.0});
    std::shared_ptr<Button> first = make_control<Button>(StableId("checked.first"));
    std::shared_ptr<Button> second = make_control<Button>(StableId("checked.second"));
    (*first).set_requested_bounds(Rect{10.0, 10.0, 80.0, 24.0});
    (*second).set_requested_bounds(Rect{100.0, 10.0, 80.0, 24.0});
    (*root).add_child(first);
    (*root).add_child(second);
    Window window(root, Size{200.0, 100.0});
    paint_all(window);
    const Point over_first{50.0, 22.0};
    const Point over_second{140.0, 22.0};
    for (int round = 0; round < 2; ++round) {
        pointer(window, PointerAction::move, PointerButton::none, over_first);
        paint_all(window);
        pointer(window, PointerAction::down, PointerButton::primary, over_first);
        paint_all(window);
        pointer(window, PointerAction::up, PointerButton::primary, over_first);
        paint_all(window);
        pointer(window, PointerAction::move, PointerButton::none, over_second);
        paint_all(window);
        const Color shade{static_cast<std::uint8_t>(40 + round * 40), 60, 90, 255};
        (*root).back_color = stxlib::Optional<Color>::of(shade);
        paint_all(window);
    }
    detail::set_published_checking(false);
}

} // namespace

int main() {
    test_paint_mark_keeps_resolutions();
    test_checked_kept_answers();
    std::cout << "gui_forms_content_marks_tests: all tests passed\n";
    return EXIT_SUCCESS;
}
