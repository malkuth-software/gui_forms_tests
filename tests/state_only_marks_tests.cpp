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
// - The button family (SC-9): presses of the button (pointer down and up,
//   twice) and checks of the check box and the radio button (by pointer,
//   twice), painting after each, retained against immediate and under
//   checking as above.
// - A real mark under a states-only one (SC fix): in one settle the window
//   is deactivated and a container holding a following control, already
//   seen in both activity states, is marked for paint as a subtree: the
//   control's routine runs (a states-only ancestor covers no real mark).
// - A click's two state changes in one event (SC fix): a following control
//   whose release and check each call invalidate_states, clicked with no
//   paint between, keeps the variant remembered before the click: changed
//   back to that state, it presents it and its routine does not run.
// - State marks are settled, not followed at the write (SC fix): a press
//   and its release before one frame run no routine and add no damage; a
//   click seen before in both states presents its variant and runs no
//   routine; a state mark and a paint mark in one settle run the routine
//   once and drop the variants; enablement over a panel of following
//   controls seen before runs no routine.
// - A localized paint mark (SC fix): after invalidate(Rect) on a following
//   control, the variants written before it are dropped: changed back to
//   an earlier state, its routine runs.
// - A subtree mark after a state decision (SC suite fix): a following
//   control's state mark is decided at a read barrier's settle (its routine
//   to run), and before the frame its container marks its subtree's
//   content; the frame's specification drops the variants: changed back to
//   its earlier state, its routine runs.

#include "gui_forms/basic_controls.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/engine/part_painting/part_painting.hpp"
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

void pointer(Window& window, PointerAction action, Point position) {
    const PointerButton button = action == PointerAction::move ? PointerButton::none : PointerButton::primary;
    PointerEvent event{action, button, position};
    static_cast<void>(window.dispatch_pointer(event));
}

// Every paint's calls of the presses and checks, in order.
std::vector<std::string> run_presses(bool retained) {
    detail::set_retained_presenting(retained);
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("presses.root"));
    std::shared_ptr<CheckBox> check = make_control<CheckBox>(StableId("presses.check"));
    std::shared_ptr<RadioButton> radio = make_control<RadioButton>(StableId("presses.radio"));
    std::shared_ptr<Button> button = make_control<Button>(StableId("presses.button"));
    (*check).set_bounds(Rect{4.0, 4.0, 100.0, 24.0});
    (*radio).set_bounds(Rect{4.0, 32.0, 100.0, 24.0});
    (*button).set_bounds(Rect{4.0, 60.0, 100.0, 28.0});
    (*root).add_child(check);
    (*root).add_child(radio);
    (*root).add_child(button);
    Window window(root, Size{240.0, 120.0});
    std::vector<std::string> logs{};
    logs.push_back(paint_log(window));
    for (int round = 0; round < 2; ++round) {
        pointer(window, PointerAction::move, Point{20.0, 74.0});
        logs.push_back(paint_log(window));
        pointer(window, PointerAction::down, Point{20.0, 74.0});
        logs.push_back(paint_log(window));
        pointer(window, PointerAction::up, Point{20.0, 74.0});
        logs.push_back(paint_log(window));
        pointer(window, PointerAction::move, Point{20.0, 16.0});
        pointer(window, PointerAction::down, Point{20.0, 16.0});
        pointer(window, PointerAction::up, Point{20.0, 16.0});
        logs.push_back(paint_log(window));
        (*radio).checked = round == 0;
        logs.push_back(paint_log(window));
    }
    detail::set_retained_presenting(true);
    return logs;
}

void test_presses_and_checks_paint_as_the_routine_would() {
    const std::vector<std::string> retained = run_presses(true);
    const std::vector<std::string> immediate = run_presses(false);
    require(retained.size() == immediate.size(), "the press sequences differ in length");
    for (std::size_t index = 0U; index < retained.size(); ++index) {
        require(retained[index] == immediate[index], "a press paint differs between retained and immediate presenting");
    }
    detail::set_published_checking(true);
    static_cast<void>(run_presses(true));
    detail::set_published_checking(false);
}

// A control that follows the framework's states and counts its routine's
// runs; it draws one part, so its specification can be remembered.
class CountingFollower final : public Control {
public:
    explicit CountingFollower(StableId stable_id) : Control(std::move(stable_id)) {
        follow_framework_states(typeid(CountingFollower));
    }
    void on_paint(Painter& painter, Rect) override {
        ++runs;
        PartPaint face{};
        face.family = ControlVisualRole::panel;
        face.role = PartRole::face;
        face.bounds = Rect{0.0, 0.0, 40.0, 20.0};
        face.states = anatomy_states();
        paint_part(painter, *this, face);
    }
    std::size_t runs{};
};

void test_a_real_mark_under_a_states_only_one_runs_the_routine() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("covered.root"));
    std::shared_ptr<Panel> container = make_control<Panel>(StableId("covered.container"));
    std::shared_ptr<CountingFollower> follower = make_control<CountingFollower>(StableId("covered.follower"));
    (*container).set_bounds(Rect{4.0, 4.0, 100.0, 60.0});
    (*follower).set_bounds(Rect{4.0, 4.0, 40.0, 20.0});
    (*container).add_child(follower);
    (*root).add_child(container);
    Window window(root, Size{120.0, 80.0});
    static_cast<void>(paint_log(window));
    for (int round = 0; round < 2; ++round) {
        window.set_active(false);
        static_cast<void>(paint_log(window));
        window.set_active(true);
        static_cast<void>(paint_log(window));
    }
    const std::size_t seen = (*follower).runs;
    window.set_active(false);
    (*container).invalidate_subtree(Dirty::paint);
    static_cast<void>(paint_log(window));
    require((*follower).runs > seen, "a real subtree mark under a states-only one did not run the routine");
}

// A following control with a pressed and a checked state of its own, both
// state-only changes, as the button family's are.
class ClickedFollower final : public Control {
public:
    explicit ClickedFollower(StableId stable_id) : Control(std::move(stable_id)) {
        follow_framework_states(typeid(ClickedFollower));
    }
    [[nodiscard]] AnatomyStateSet anatomy_states() const override {
        AnatomyStateSet states = Control::anatomy_states();
        if (pressed_) states.insert(AnatomyState::pressed);
        if (checked_) states.insert(AnatomyState::checked);
        return states;
    }
    void on_paint(Painter& painter, Rect) override {
        ++runs;
        PartPaint face{};
        face.family = ControlVisualRole::button;
        face.role = PartRole::face;
        face.bounds = Rect{0.0, 0.0, 40.0, 20.0};
        face.states = anatomy_states();
        paint_part(painter, *this, face);
    }
    // A click: press, then release and check, in one event.
    void click() {
        pressed_ = true;
        invalidate_states();
        pressed_ = false;
        invalidate_states();
        checked_ = !checked_;
        invalidate_states();
    }
    void set_checked(bool checked) {
        checked_ = checked;
        invalidate_states();
    }
    std::size_t runs{};

private:
    bool pressed_{};
    bool checked_{};
};

void test_a_click_keeps_the_variants() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("click.root"));
    std::shared_ptr<ClickedFollower> follower = make_control<ClickedFollower>(StableId("click.follower"));
    (*follower).set_bounds(Rect{4.0, 4.0, 40.0, 20.0});
    (*root).add_child(follower);
    Window window(root, Size{80.0, 40.0});
    static_cast<void>(paint_log(window));
    (*follower).click();
    static_cast<void>(paint_log(window));
    const std::size_t clicked = (*follower).runs;
    (*follower).set_checked(false);
    static_cast<void>(paint_log(window));
    require((*follower).runs == clicked, "the state before the click was not presented from its variant");
}

void test_state_marks_are_settled_once() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("settled.root"));
    std::shared_ptr<Panel> group = make_control<Panel>(StableId("settled.group"));
    std::shared_ptr<ClickedFollower> first = make_control<ClickedFollower>(StableId("settled.first"));
    std::shared_ptr<ClickedFollower> second = make_control<ClickedFollower>(StableId("settled.second"));
    (*group).set_bounds(Rect{4.0, 4.0, 100.0, 60.0});
    (*first).set_bounds(Rect{4.0, 4.0, 40.0, 20.0});
    (*second).set_bounds(Rect{4.0, 30.0, 40.0, 20.0});
    (*group).add_child(first);
    (*group).add_child(second);
    (*root).add_child(group);
    Window window(root, Size{120.0, 80.0});
    static_cast<void>(paint_log(window));

    // A press and its release before one frame: no routine, no damage.
    std::size_t runs = (*first).runs;
    (*first).set_checked(true);
    (*first).set_checked(false);
    require(window.take_damage().bounds().empty(), "a state change undone before the frame left damage");
    static_cast<void>(paint_log(window));
    require((*first).runs == runs, "a state change undone before the frame ran the routine");

    // Clicks: once to write both states, then a click seen before.
    (*first).click();
    static_cast<void>(paint_log(window));
    (*first).click();
    static_cast<void>(paint_log(window));
    runs = (*first).runs;
    (*first).click();
    static_cast<void>(paint_log(window));
    require((*first).runs == runs, "a click seen before in both states ran the routine");

    // A state mark and a paint mark in one settle: the routine once, and
    // the variants dropped.
    runs = (*first).runs;
    (*first).click();
    (*first).invalidate(Dirty::paint);
    static_cast<void>(paint_log(window));
    require((*first).runs == runs + 1U, "a state mark beside a paint mark ran the routine other than once");
    runs = (*first).runs;
    (*first).click();
    static_cast<void>(paint_log(window));
    require((*first).runs == runs + 1U, "the variants survived a paint mark");

    // Enablement over the panel, seen before: no routine.
    (*group).enabled = false;
    static_cast<void>(paint_log(window));
    (*group).enabled = true;
    static_cast<void>(paint_log(window));
    const std::size_t first_runs = (*first).runs;
    const std::size_t second_runs = (*second).runs;
    (*group).enabled = false;
    static_cast<void>(paint_log(window));
    (*group).enabled = true;
    static_cast<void>(paint_log(window));
    require((*first).runs == first_runs && (*second).runs == second_runs,
            "enablement seen before ran a following control's routine");
}

void test_a_localized_mark_drops_the_variants() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("localized.root"));
    std::shared_ptr<ClickedFollower> follower = make_control<ClickedFollower>(StableId("localized.follower"));
    (*follower).set_bounds(Rect{4.0, 4.0, 40.0, 20.0});
    (*root).add_child(follower);
    Window window(root, Size{80.0, 40.0});
    static_cast<void>(paint_log(window));
    (*follower).set_checked(true);
    static_cast<void>(paint_log(window));
    (*follower).invalidate(Rect{0.0, 0.0, 10.0, 10.0});
    static_cast<void>(paint_log(window));
    const std::size_t marked = (*follower).runs;
    (*follower).set_checked(false);
    static_cast<void>(paint_log(window));
    require((*follower).runs > marked, "a variant written before a localized mark was presented after it");
}

void test_a_subtree_mark_after_a_state_decision_drops_the_variants() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("decided.root"));
    std::shared_ptr<Panel> group = make_control<Panel>(StableId("decided.group"));
    std::shared_ptr<ClickedFollower> follower = make_control<ClickedFollower>(StableId("decided.follower"));
    (*group).set_bounds(Rect{4.0, 4.0, 60.0, 30.0});
    (*follower).set_bounds(Rect{4.0, 4.0, 40.0, 20.0});
    (*group).add_child(follower);
    (*root).add_child(group);
    Window window(root, Size{80.0, 40.0});
    static_cast<void>(paint_log(window));
    // A state not seen before, decided at once (Control::dirty settles):
    // the routine owes a run, and the current specification is to be
    // remembered for it.
    (*follower).set_checked(true);
    static_cast<void>((*follower).dirty());
    // A real mark of the subtree's content before the frame: it is not the
    // followed change's, so the unchecked specification is not kept.
    (*group).invalidate_subtree(invalidation::content);
    static_cast<void>(paint_log(window));
    const std::size_t marked = (*follower).runs;
    (*follower).set_checked(false);
    static_cast<void>(paint_log(window));
    require((*follower).runs > marked, "a variant written before a subtree's content mark was presented after it");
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
    test_presses_and_checks_paint_as_the_routine_would();
    test_a_real_mark_under_a_states_only_one_runs_the_routine();
    test_a_click_keeps_the_variants();
    test_a_localized_mark_drops_the_variants();
    test_a_subtree_mark_after_a_state_decision_drops_the_variants();
    test_state_marks_are_settled_once();
    std::cout << "gui_forms_state_only_marks_tests: pass\n";
    return 0;
}
