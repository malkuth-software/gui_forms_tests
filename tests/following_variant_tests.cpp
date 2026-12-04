// Following the framework's states (structure refactor stage B, 2.6):
// a control type that declares it follows pointer over, focus and the focus
// cue presents a specification it already wrote in the new states, when it
// has one, without running its routines.
//
// - Checked: with published checking on, a variant is never made current;
//   the routine runs and its specification must equal the variant's, else
//   the process fails fast. A hover and focus sequence over following
//   buttons, painted after each step, reaches the end.
// - Equal: the same sequence in a retained window and in an immediate one
//   gives the same painter calls at every step.
// - Counted: a following button whose own pointer handlers mark nothing
//   runs its routine once per state it has not been seen in: hovering back
//   and forth after the first visit runs it no more.

#include "gui_forms/basic_controls.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/command_log_painter.hpp"

#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <typeinfo>
#include <utility>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_following_variant_tests: " << message << '\n';
    std::exit(1);
}

// A button that declares it follows the framework's states.
class FollowingButton final : public Button {
public:
    explicit FollowingButton(StableId stable_id) : Button(std::move(stable_id), "Follow") {
        follow_framework_states(typeid(FollowingButton));
        // Like Button, its enablement is a paint mark (declined per type).
        decline_enablement_following();
    }
};

// A following button that counts its routine's runs and whose pointer
// handlers keep no hover of their own and mark nothing.
class CountingButton final : public Button {
public:
    explicit CountingButton(StableId stable_id) : Button(std::move(stable_id), "Count") {
        follow_framework_states(typeid(CountingButton));
        // Like Button, its enablement is a paint mark (declined per type).
        decline_enablement_following();
    }
    void on_paint(Painter& painter, Rect local_damage) override {
        ++runs;
        Button::on_paint(painter, local_damage);
    }
    std::size_t runs{};

protected:
    void on_mouse_enter() override {}
    void on_mouse_leave() override {}
};

void move_pointer(Window& window, Point position) {
    PointerEvent move{PointerAction::move, PointerButton::none, position};
    static_cast<void>(window.dispatch_pointer(move));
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

std::string paint_logged(Window& window) {
    window.perform_layout();
    test_support::CommandLogPainter painter{};
    const Size client = window.client_size();
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, client.width, client.height}));
    static_cast<void>(window.take_damage());
    return painter.log;
}

// The steps, each followed by a paint whose calls are kept in `logs`.
void run_sequence(bool retained, std::vector<std::string>& logs) {
    detail::set_retained_presenting(retained);
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("following.root"));
    std::shared_ptr<FollowingButton> first = make_control<FollowingButton>(StableId("following.first"));
    std::shared_ptr<FollowingButton> second = make_control<FollowingButton>(StableId("following.second"));
    (*first).set_bounds(Rect{8.0, 8.0, 90.0, 28.0});
    (*second).set_bounds(Rect{110.0, 8.0, 90.0, 28.0});
    (*root).add_child(first);
    (*root).add_child(second);
    Window window(root, Size{220.0, 50.0});
    logs.push_back(paint_logged(window));
    const std::vector<Point> path{Point{20.0, 20.0}, Point{150.0, 20.0}, Point{215.0, 45.0},
                                  Point{20.0, 20.0}, Point{215.0, 45.0}, Point{150.0, 20.0}};
    for (const Point point : path) {
        move_pointer(window, point);
        logs.push_back(paint_logged(window));
    }
    press_tab(window);
    logs.push_back(paint_logged(window));
    press_tab(window);
    logs.push_back(paint_logged(window));
    move_pointer(window, Point{20.0, 20.0});
    logs.push_back(paint_logged(window));
    press_tab(window);
    logs.push_back(paint_logged(window));
}

void test_checked_variants() {
    detail::set_published_checking(true);
    std::vector<std::string> logs{};
    run_sequence(true, logs);
    detail::set_published_checking(false);
}

void test_variants_paint_as_the_immediate_path() {
    std::vector<std::string> retained{};
    std::vector<std::string> immediate{};
    run_sequence(true, retained);
    run_sequence(false, immediate);
    require(retained.size() == immediate.size(), "both runs paint every step");
    for (std::size_t step = 0U; step < retained.size(); ++step) {
        require(retained[step] == immediate[step],
                "step " + std::to_string(step) + " paints the same calls retained and immediate");
    }
}

void test_a_seen_state_runs_no_routine() {
    detail::set_retained_presenting(true);
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("counting.root"));
    std::shared_ptr<CountingButton> button = make_control<CountingButton>(StableId("counting.button"));
    (*button).set_bounds(Rect{8.0, 8.0, 90.0, 28.0});
    (*root).add_child(button);
    Window window(root, Size{120.0, 50.0});
    static_cast<void>(paint_logged(window));
    const std::size_t at_rest = (*button).runs;
    require(at_rest >= 1U, "the button is specified once shown");
    move_pointer(window, Point{20.0, 20.0});
    static_cast<void>(paint_logged(window));
    const std::size_t first_hover = (*button).runs;
    require(first_hover == at_rest + 1U, "the first hover runs the routine once");
    move_pointer(window, Point{115.0, 45.0});
    static_cast<void>(paint_logged(window));
    move_pointer(window, Point{20.0, 20.0});
    static_cast<void>(paint_logged(window));
    move_pointer(window, Point{115.0, 45.0});
    static_cast<void>(paint_logged(window));
    require((*button).runs == first_hover, "hovering between seen states runs no routine");
}

} // namespace

int main() {
    test_checked_variants();
    test_variants_paint_as_the_immediate_path();
    test_a_seen_state_runs_no_routine();
    detail::set_retained_presenting(true);
    std::cout << "gui_forms_following_variant_tests: pass\n";
    return 0;
}
