// The settle's scale step (Control::on_scale_settled): scale-dependent work
// done once per scale change, at the next settle and before its layout
// pass, never inside arrange. The tests hunt the class: a control that
// rebakes or rebuilds for a new scale sees one call per change, with the
// last scale, before any arrange of the pass, and children it adds in the
// step are reached in the same step.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"

#include <cstddef>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace gui_forms;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

using Log = std::vector<std::string>;

std::string joined(const Log& log) {
    std::string text;
    for (const std::string& entry : log) {
        if (!text.empty()) text += ", ";
        text += entry;
    }
    return text;
}

void require_log(const Log& log, const Log& expected, const std::string& message) {
    require(log == expected, message + " (got: " + joined(log) + ")");
}

// Logs its scale steps and arranges; with `grow` set, adds a child of its
// own in its first scale step, as a control rebuilding its parts does.
class ScaleProbe final : public Panel {
public:
    ScaleProbe(StableId stable_id, std::string name, Log& log)
        : Panel(std::move(stable_id)), name_(std::move(name)), log_(log) {}

    bool grow{};

    void on_scale_settled(double scale) override {
        log_.push_back("scale:" + name_ + "@" + std::to_string(static_cast<int>(scale * 10.0)));
        if (grow) {
            grow = false;
            std::shared_ptr<ScaleProbe> child =
                make_control<ScaleProbe>(StableId("scale." + name_ + ".grown"), name_ + ".grown", log_);
            (*child).set_requested_bounds(Rect{0.0, 0.0, 10.0, 10.0});
            add_child(child);
        }
    }

    void arrange(Rect final_bounds) override {
        log_.push_back("arrange:" + name_);
        Panel::arrange(final_bounds);
    }

private:
    std::string name_;
    Log& log_;
};

struct Tree final {
    Log log;
    std::shared_ptr<ScaleProbe> root;
    std::shared_ptr<ScaleProbe> child;
};

std::unique_ptr<Tree> make_tree() {
    std::unique_ptr<Tree> tree = std::make_unique<Tree>();
    (*tree).root = make_control<ScaleProbe>(StableId("scale.root"), "root", (*tree).log);
    (*(*tree).root).set_requested_bounds(Rect{0.0, 0.0, 200.0, 100.0});
    (*tree).child = make_control<ScaleProbe>(StableId("scale.child"), "child", (*tree).log);
    (*(*tree).child).set_requested_bounds(Rect{10.0, 10.0, 80.0, 24.0});
    (*(*tree).root).add_child((*tree).child);
    return tree;
}

// Whether every scale step in `log` comes before its first arrange.
bool steps_before_arranges(const Log& log) {
    bool arranged = false;
    for (const std::string& entry : log) {
        if (entry.rfind("arrange:", 0) == 0) arranged = true;
        if (entry.rfind("scale:", 0) == 0 && arranged) return false;
    }
    return true;
}

std::size_t count_steps(const Log& log) {
    std::size_t steps = 0U;
    for (const std::string& entry : log) {
        if (entry.rfind("scale:", 0) == 0) ++steps;
    }
    return steps;
}

void test_one_step_per_change_before_layout() {
    std::unique_ptr<Tree> tree = make_tree();
    Window window((*tree).root, Size{200.0, 100.0});
    window.perform_layout();
    require(count_steps((*tree).log) == 0U, "no scale step without a scale change");
    (*tree).log.clear();

    window.set_scale(2.0);
    require((*tree).log.empty(), "the scale step waits for the settle");
    window.perform_layout();
    require(steps_before_arranges((*tree).log), "every scale step precedes the pass's arranges (got: " +
                                                    joined((*tree).log) + ")");
    require(count_steps((*tree).log) == 2U, "one step per control (got: " + joined((*tree).log) + ")");
    require((*tree).log[0] == "scale:root@20" && (*tree).log[1] == "scale:child@20",
            "parents before children, with the new scale (got: " + joined((*tree).log) + ")");

    (*tree).log.clear();
    window.perform_layout();
    require(count_steps((*tree).log) == 0U, "a settled scale owes no second step");
    window.set_scale(2.0);
    window.perform_layout();
    require(count_steps((*tree).log) == 0U, "the same scale owes no step");
}

void test_changes_before_a_settle_give_one_step() {
    std::unique_ptr<Tree> tree = make_tree();
    Window window((*tree).root, Size{200.0, 100.0});
    window.perform_layout();
    (*tree).log.clear();
    window.set_scale(1.5);
    window.set_scale(3.0);
    window.perform_layout();
    std::vector<std::string> steps;
    for (const std::string& entry : (*tree).log) {
        if (entry.rfind("scale:", 0) == 0) steps.push_back(entry);
    }
    require_log(steps, {"scale:root@30", "scale:child@30"}, "two changes before a settle give one step, the last");
}

void test_children_added_in_the_step_are_reached() {
    std::unique_ptr<Tree> tree = make_tree();
    Window window((*tree).root, Size{200.0, 100.0});
    window.perform_layout();
    (*tree).log.clear();
    (*(*tree).root).grow = true;
    window.set_scale(2.0);
    window.perform_layout();
    require(steps_before_arranges((*tree).log), "a rebuilt subtree is stepped before layout (got: " +
                                                    joined((*tree).log) + ")");
    require(count_steps((*tree).log) == 3U && (*(*tree).root).child_count() == 2U,
            "a child added in the scale step is stepped in the same step (got: " + joined((*tree).log) + ")");
}

} // namespace

int main() {
    try {
        test_one_step_per_change_before_layout();
        test_changes_before_a_settle_give_one_step();
        test_children_added_in_the_step_are_reached();
    } catch (const std::exception& error) {
        std::cerr << "gui_forms_scale_settle_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "gui_forms_scale_settle_tests: all tests passed\n";
    return EXIT_SUCCESS;
}
