// State-only marks (structure refactor stage C, SC-8): enablement and
// window activity reach a control as states-only subtree marks, and a
// control's own state change as Control::invalidate_states. For a type that
// follows the framework's states a remembered specification written under
// the same framework facts and published states is made current, its
// routines not run.
// - Reference: a panel of check boxes and radio buttons (which follow) and
//   a button (which declines the enablement half) is disabled and enabled
//   twice and its window deactivated and activated twice, painting after
//   each, once with retained presenting on and once off; the painter calls
//   of every paint must be equal.
// - Published checking: the same sequence with checking on, where a
//   variant is never made current and the routine's specification must
//   equal it; reaching the end is the pass.

#include "gui_forms/basic_controls.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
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
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_state_only_marks_tests: " << message << '\n';
    std::exit(1);
}

// The painter calls of one whole-window paint after a layout.
std::string paint_log(Window& window) {
    window.perform_layout();
    test_support::CommandLogPainter painter{};
    const Size client = window.client_size();
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, client.width, client.height}));
    static_cast<void>(window.take_damage());
    return painter.log;
}

// Every paint's calls of the sequence, in order.
std::vector<std::string> run_sequence(bool retained) {
    detail::set_retained_presenting(retained);
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("states.root"));
    std::shared_ptr<Panel> group = make_control<Panel>(StableId("states.group"));
    std::shared_ptr<CheckBox> check = make_control<CheckBox>(StableId("states.check"));
    std::shared_ptr<RadioButton> radio = make_control<RadioButton>(StableId("states.radio"));
    std::shared_ptr<Button> button = make_control<Button>(StableId("states.button"));
    (*group).set_bounds(Rect{4.0, 4.0, 220.0, 100.0});
    (*check).set_bounds(Rect{4.0, 4.0, 100.0, 24.0});
    (*radio).set_bounds(Rect{4.0, 32.0, 100.0, 24.0});
    (*button).set_bounds(Rect{4.0, 60.0, 100.0, 28.0});
    (*group).add_child(check);
    (*group).add_child(radio);
    (*group).add_child(button);
    (*root).add_child(group);
    Window window(root, Size{240.0, 120.0});
    std::vector<std::string> logs{};
    logs.push_back(paint_log(window));
    for (int round = 0; round < 2; ++round) {
        (*group).enabled = false;
        logs.push_back(paint_log(window));
        (*group).enabled = true;
        logs.push_back(paint_log(window));
        window.set_active(false);
        logs.push_back(paint_log(window));
        window.set_active(true);
        logs.push_back(paint_log(window));
    }
    detail::set_retained_presenting(true);
    return logs;
}

void test_state_only_marks_paint_as_the_routine_would() {
    const std::vector<std::string> retained = run_sequence(true);
    const std::vector<std::string> immediate = run_sequence(false);
    require(retained.size() == immediate.size(), "the sequences differ in length");
    for (std::size_t index = 0U; index < retained.size(); ++index) {
        require(retained[index] == immediate[index], "a paint differs between retained and immediate presenting");
    }
}

void test_state_only_marks_under_checking() {
    detail::set_published_checking(true);
    static_cast<void>(run_sequence(true));
    detail::set_published_checking(false);
}

} // namespace

int main() {
    test_state_only_marks_paint_as_the_routine_would();
    test_state_only_marks_under_checking();
    std::cout << "gui_forms_state_only_marks_tests: pass\n";
    return 0;
}
