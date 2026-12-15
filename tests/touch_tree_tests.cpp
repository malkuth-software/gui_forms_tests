// A touch reaching a control through its owned padding in the control tree
// (SurfaceRoot::touch_hit_test; the owner's rulings and grown-size law of
// 2026-12-15). The classes hunted:
// - an invisible click: a mouse press outside every control's box reaching
//   a control through its padding;
// - a touch on one target's box, beyond every other padding, taken by
//   another;
// - a touch that reaches a control that is no touch target
//   (Control::takes_touch_press), or one beyond its padding;
// - a touch in a lone target's padding, over a container that takes no
//   press, that does not reach it;
// - a padding that reaches under a control drawn beside the target that is
//   no part of it.
// Each case has one candidate; the law between candidates is held by
// gui_forms_hit_partition_tests.
//
// Execution context: one thread, the window's UI thread; the window is
// headless (no host session) and owned by the test.

#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/events/mouse_events/mouse_events.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace {
using namespace gui_forms;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

// A control that counts the primary presses it receives.
class Tappable final : public Control {
public:
    Tappable(StableId id, bool target) : Control(std::move(id)) { focusable = target; }

    std::uint32_t presses{};

protected:
    void on_mouse_down(MouseEventArgs& arguments) override {
        if (arguments.button == PointerButton::primary) {
            ++presses;
        }
        Control::on_mouse_down(arguments);
    }
};

struct Scene final {
    std::shared_ptr<Panel> root;
    std::shared_ptr<Tappable> small;
    std::shared_ptr<Tappable> large;
    std::shared_ptr<Tappable> inert;
    std::shared_ptr<Tappable> covered;
    std::shared_ptr<Tappable> cover;
};

// A 16-unit target and a larger one 4 apart, a 16-unit control that takes
// no press, and a 16-unit target with a control that takes none up to 2
// units from it, on a panel that takes none.
Scene make_scene() {
    Scene scene{};
    scene.root = make_control<Panel>(StableId("touch_tree.root"));
    scene.small = make_control<Tappable>(StableId("touch_tree.small"), true);
    scene.large = make_control<Tappable>(StableId("touch_tree.large"), true);
    scene.inert = make_control<Tappable>(StableId("touch_tree.inert"), false);
    (*scene.root).set_requested_bounds({0.0, 0.0, 240.0, 160.0});
    (*scene.small).set_requested_bounds({50.0, 50.0, 16.0, 16.0});
    (*scene.large).set_requested_bounds({70.0, 40.0, 60.0, 40.0});
    (*scene.inert).set_requested_bounds({50.0, 120.0, 16.0, 16.0});
    (*scene.root).add_child(scene.small);
    (*scene.root).add_child(scene.large);
    scene.covered = make_control<Tappable>(StableId("touch_tree.covered"), true);
    scene.cover = make_control<Tappable>(StableId("touch_tree.cover"), false);
    (*scene.covered).set_requested_bounds({150.0, 50.0, 16.0, 16.0});
    (*scene.cover).set_requested_bounds({134.0, 40.0, 14.0, 40.0});
    (*scene.root).add_child(scene.inert);
    (*scene.root).add_child(scene.covered);
    (*scene.root).add_child(scene.cover);
    return scene;
}

void press(Window& window, Point at, std::uint32_t pointer) {
    PointerEvent down{PointerAction::down, PointerButton::primary, at};
    down.pointer_id = pointer;
    window.dispatch_pointer(down);
    PointerEvent up{PointerAction::up, PointerButton::primary, at};
    up.pointer_id = pointer;
    window.dispatch_pointer(up);
}

const std::uint32_t mouse = 1U;
const std::uint32_t finger = contact_pointer_id(3U, false);
const std::uint32_t pen = contact_pointer_id(5U, true);

void test_padding_reaches_only_touch() {
    Scene scene = make_scene();
    Window window(scene.root, {240.0, 160.0});
    window.perform_layout();
    // 2 units left of the small target, over the panel.
    const Point beside{48.0, 58.0};
    press(window, beside, mouse);
    require((*scene.small).presses == 0U, "a mouse press beside the target does not reach it");
    press(window, beside, pen);
    require((*scene.small).presses == 0U, "a pen press beside the target does not reach it");
    press(window, beside, finger);
    require((*scene.small).presses == 1U, "a touch in the lone target's padding reaches it");
    // Beyond the padding nothing is reached.
    press(window, Point{40.0, 58.0}, finger);
    require((*scene.small).presses == 1U && (*scene.large).presses == 0U, "a touch beyond the padding reaches nothing");
}

void test_lone_candidates_are_direct() {
    Scene scene = make_scene();
    Window window(scene.root, {240.0, 160.0});
    window.perform_layout();
    press(window, Point{58.0, 58.0}, finger);
    require((*scene.small).presses == 1U, "a touch on the small target is its");
    press(window, Point{71.0, 58.0}, finger);
    require((*scene.large).presses == 1U && (*scene.small).presses == 1U,
            "a touch on the large target's box, beyond the small one's padding, is the large target's");
    press(window, Point{71.0, 58.0}, mouse);
    require((*scene.large).presses == 2U, "a click there is the large target's too");
}

void test_only_touch_targets_take_padding() {
    Scene scene = make_scene();
    Window window(scene.root, {240.0, 160.0});
    window.perform_layout();
    press(window, Point{48.0, 128.0}, finger);
    require((*scene.inert).presses == 0U, "a control that takes no touch press gets no padding");
    press(window, Point{58.0, 128.0}, finger);
    require((*scene.inert).presses == 1U, "a touch on its box still reaches it, as a click does");
}

void test_padding_stays_under_its_holder() {
    Scene scene = make_scene();
    Window window(scene.root, {240.0, 160.0});
    window.perform_layout();
    press(window, Point{147.0, 58.0}, finger);
    require((*scene.covered).presses == 0U && (*scene.cover).presses == 1U,
            "a touch on a control beside the target, which holds no part of it, stays there");
    press(window, Point{168.0, 58.0}, finger);
    require((*scene.covered).presses == 1U, "a touch in the target's padding over its parent reaches it");
}

} // namespace

int main() {
    try {
        test_padding_reaches_only_touch();
        test_lone_candidates_are_direct();
        test_only_touch_targets_take_padding();
        test_padding_stays_under_its_holder();
        std::cout << "gui_forms_touch_tree_tests: all tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& failure) {
        std::cerr << "gui_forms_touch_tree_tests: " << failure.what() << '\n';
        return EXIT_FAILURE;
    }
}
