// The handover to presenting (structure refactor stage C, SC-2).
//
// - A control being initialized (begin_init without its end_init) is
//   presented from its last specification: a paint mark made meanwhile does
//   not run its routine until end_init, and the next paint after end_init
//   does. With retained presenting off it is painted as before.
// - The model veil is gathered at the handover, before presenting: with the
//   veil shown and published checking on, painting after changes reaches
//   the end (a semantic descriptor asked while presenting fails fast).
// - The presenter's slot (SC-5): a checked radio button and an indicator
//   lamp, whose light-plane composites the presenter now keeps in their
//   records, paint, leave the window (which releases the composites) and
//   come back, and paint again, with published checking on.

#include "gui_forms/basic_controls.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/controls/indicator_lamp.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/clip_tracking_painter.hpp"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string_view>
#include <utility>

namespace {
using namespace gui_forms;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_presenting_handover_tests: " << message << '\n';
    std::exit(1);
}

void paint_all(Window& window) {
    window.perform_layout();
    test_support::ClipTrackingPainter painter{};
    const Size client = window.client_size();
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, client.width, client.height}));
    static_cast<void>(window.take_damage());
}

// A panel that counts the runs of its paint routine.
class CountingPanel final : public Panel {
public:
    explicit CountingPanel(StableId stable_id) : Panel(std::move(stable_id)) {}
    void on_paint(Painter& painter, Rect local_damage) override {
        ++runs_;
        Panel::on_paint(painter, local_damage);
    }
    [[nodiscard]] std::uint64_t runs() const noexcept { return runs_; }

private:
    std::uint64_t runs_{};
};

void test_an_initializing_control_keeps_its_last_specification(bool retained) {
    detail::set_retained_presenting(retained);
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("handover.init.root"));
    std::shared_ptr<CountingPanel> counted = make_control<CountingPanel>(StableId("handover.init.counted"));
    (*counted).set_bounds(Rect{4.0, 4.0, 60.0, 30.0});
    (*root).add_child(counted);
    Window window(root, Size{100.0, 60.0});
    paint_all(window);
    const std::uint64_t first = (*counted).runs();
    require(first > 0U, "the control was never painted");
    // Marked, then initialized before the next paint: the mark stands, but
    // the routine waits for end_init.
    (*counted).invalidate(Dirty::paint);
    (*counted).begin_init();
    paint_all(window);
    if (retained) {
        require((*counted).runs() == first, "an initializing control was specified again before end_init");
    }
    (*counted).end_init();
    paint_all(window);
    require((*counted).runs() > first, "the control was not specified again after end_init");
    detail::set_retained_presenting(true);
}

void test_the_veil_is_gathered_before_presenting() {
    detail::set_published_checking(true);
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("handover.veil.root"));
    std::shared_ptr<Button> button = make_control<Button>(StableId("handover.veil.button"));
    std::shared_ptr<TextBox> text = make_control<TextBox>(StableId("handover.veil.text"));
    (*button).set_bounds(Rect{4.0, 4.0, 80.0, 24.0});
    (*text).set_bounds(Rect{4.0, 40.0, 120.0, 24.0});
    (*root).add_child(button);
    (*root).add_child(text);
    Window window(root, Size{200.0, 80.0});
    window.set_model_veil(true);
    paint_all(window);
    (*button).set_bounds(Rect{8.0, 4.0, 90.0, 24.0});
    paint_all(window);
    (*text).visible = false;
    paint_all(window);
    window.set_model_veil(false);
    paint_all(window);
    detail::set_published_checking(false);
}

void test_the_presenter_keeps_the_light_plane_composites() {
    detail::set_published_checking(true);
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("handover.lamps.root"));
    std::shared_ptr<RadioButton> radio = make_control<RadioButton>(StableId("handover.lamps.radio"));
    std::shared_ptr<IndicatorLamp> lamp = make_control<IndicatorLamp>(StableId("handover.lamps.lamp"));
    (*radio).set_bounds(Rect{4.0, 4.0, 100.0, 24.0});
    (*lamp).set_bounds(Rect{4.0, 40.0, 60.0, 30.0});
    (*root).add_child(radio);
    (*root).add_child(lamp);
    Window window(root, Size{200.0, 80.0});
    (*radio).checked = true;
    paint_all(window);
    paint_all(window);
    const Control::Ptr removed = (*root).remove_child((*radio).runtime_id());
    require(removed != nullptr, "the radio button was not removed");
    paint_all(window);
    (*root).add_child(radio);
    paint_all(window);
    detail::set_published_checking(false);
}

} // namespace

int main() {
    test_an_initializing_control_keeps_its_last_specification(true);
    test_an_initializing_control_keeps_its_last_specification(false);
    test_the_veil_is_gathered_before_presenting();
    test_the_presenter_keeps_the_light_plane_composites();
    std::cout << "gui_forms_presenting_handover_tests: pass\n";
    return 0;
}
