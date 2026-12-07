// The invalidation fixes (structure refactor S2, from INVALIDATION_STUDY.md):
// the marks and the region after each event, against the old whole-root
// behaviour.
// - A1 (C1): a window occluded and unoccluded (a minimised Windows window
//   now reports occlusion, not a 1x1 size) describes nothing and collects
//   no region: its pictures stand.
// - A2 (C2): an activation change describes a control whose kept results
//   may read the window's activity (one that resolved nothing is not
//   known, so it may), and not one the resolver found reads none.
// - A3 (C4): a change of the double-click time alone marks nothing; a text
//   scale change still describes every control.
// - A4 (C9): a container shown again describes none of its descendants;
//   the subtree's place is the region.
// - A6 (C7): removing an image describes the control that drew it and not
//   one that did not.
// A5 (the hosts copying their kept raster on re-expose) runs only in the
// Linux and Windows hosts.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/presentation/presentation_types.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/tracker/record/record.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"
#include "src/core/control/control/control_tree_access.hpp"
#include "support/command_log_painter.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <span>
#include <string_view>
#include <utility>

namespace {
using namespace gui_forms;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_invalidation_fixes_tests: " << message << '\n';
    std::exit(1);
}

// Fills its box, and draws an image when given one; counts its routine's
// runs.
class Square final : public Control {
public:
    explicit Square(StableId id) : Control(std::move(id)) {}
    void on_paint(Painter& painter, Rect /*local_damage*/) override {
        ++runs;
        painter.fill_rect(Rect{2.0, 2.0, 10.0, 10.0}, Color{20, 40, 60, 255});
        if (image.value != 0U) painter.draw_image(image, Rect{14.0, 2.0, 10.0, 10.0}, 1.0);
    }
    std::uint64_t runs{};
    ImageId image{};
};

struct Scene final {
    std::shared_ptr<Panel> root;
    std::shared_ptr<Panel> holder;
    std::shared_ptr<Square> square;
    std::shared_ptr<Square> other;
    std::unique_ptr<Window> window;
};

void settle(Window& window) {
    static_cast<void>(window.take_damage());
    test_support::CommandLogPainter painter{};
    const Size client = window.client_size();
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, client.width, client.height}));
}

Scene make_scene() {
    Scene scene;
    scene.root = make_control<Panel>(StableId("fixes.root"));
    (*scene.root).set_requested_bounds(Rect{0.0, 0.0, 300.0, 200.0});
    scene.holder = make_control<Panel>(StableId("fixes.holder"));
    (*scene.holder).set_requested_bounds(Rect{100.0, 50.0, 100.0, 100.0});
    scene.square = make_control<Square>(StableId("fixes.square"));
    (*scene.square).set_requested_bounds(Rect{10.0, 10.0, 40.0, 40.0});
    scene.other = make_control<Square>(StableId("fixes.other"));
    (*scene.other).set_requested_bounds(Rect{10.0, 10.0, 40.0, 40.0});
    (*scene.holder).add_child(scene.square);
    (*scene.root).add_child(scene.holder);
    (*scene.root).add_child(scene.other);
    scene.window = std::make_unique<Window>(scene.root, Size{300.0, 200.0});
    settle(*scene.window);
    return scene;
}

// Marks `control`'s kept results as found reading no activity, as the
// resolver does when every entry it kept resolves the same under both.
void found_reading_no_activity(Control& control) {
    detail::tracker::Record& record = detail::ControlTreeAccess::record(control);
    detail::tracker::writable_activity_reading(record).free_at_content_marks =
        detail::tracker::style_marks(record).content_marks;
}

void test_occlusion_keeps_pictures() {
    Scene scene = make_scene();
    const std::uint64_t before = (*scene.square).runs + (*scene.other).runs;
    (*scene.window).set_occluded(true, FrameClock::now());
    (*scene.window).set_occluded(false, FrameClock::now());
    const DamageRegion region = (*scene.window).take_damage();
    require((*scene.square).runs + (*scene.other).runs == before, "occlusion and its end describe nothing");
    require((*scene.window).frame_engine_counts().described == 0U, "the describe engine has nothing owed");
    require(region.empty(), "occlusion and its end collect no region");
    require((*scene.window).client_size() == Size{300.0, 200.0}, "the model keeps its size");
}

void test_activation_paints_only_readers() {
    Scene scene = make_scene();
    found_reading_no_activity(*scene.other);
    const std::uint64_t square_before = (*scene.square).runs;
    const std::uint64_t other_before = (*scene.other).runs;
    (*scene.window).set_active(false);
    static_cast<void>((*scene.window).take_damage());
    require((*scene.square).runs == square_before + 1U,
            "a control whose kept results are not known is described on deactivation");
    require((*scene.other).runs == other_before,
            "a control the resolver found reads no activity keeps its picture (was: every control)");
    settle(*scene.window);
    found_reading_no_activity(*scene.other);
    (*scene.window).set_active(true);
    static_cast<void>((*scene.window).take_damage());
    require((*scene.other).runs == other_before, "and on reactivation");
}

void test_input_settings_mark_nothing() {
    Scene scene = make_scene();
    const std::uint64_t before = (*scene.square).runs;
    PresentationSettings settings = (*scene.window).presentation_settings();
    settings.double_click_milliseconds = 650U;
    (*scene.window).set_presentation_settings(settings);
    const DamageRegion region = (*scene.window).take_damage();
    require((*scene.window).presentation_settings().double_click_milliseconds == 650U, "the setting is stored");
    require((*scene.square).runs == before && region.empty(),
            "a double-click time change describes nothing and collects nothing (was: the whole root)");
    settings.text_scale = 1.25;
    (*scene.window).set_presentation_settings(settings);
    static_cast<void>((*scene.window).take_damage());
    require((*scene.square).runs == before + 1U, "a text scale change still describes every control");
}

void test_shown_subtree_keeps_pictures() {
    Scene scene = make_scene();
    (*scene.holder).visible = false;
    settle(*scene.window);
    const std::uint64_t before = (*scene.square).runs;
    (*scene.holder).visible = true;
    const DamageRegion region = (*scene.window).take_damage();
    require((*scene.square).runs == before,
            "a descendant of a container shown again keeps its picture (was: described)");
    require(!region.empty() && Rect::intersection(region.bounds(), Rect{100.0, 50.0, 100.0, 100.0}) ==
                                   Rect{100.0, 50.0, 100.0, 100.0},
            "the subtree's place is the region");
}

void test_image_removal_marks_its_drawers() {
    Scene scene = make_scene();
    std::array<std::byte, 16> pixels{};
    pixels.fill(std::byte{0xff});
    const ImageLoadResult loaded =
        (*scene.window).load_bgra32_premultiplied(2U, 2U, 8U, std::span<const std::byte>(pixels));
    require(loaded.error == ImageResourceError::none, "an image is loaded");
    (*scene.square).image = loaded.image;
    (*scene.square).invalidate(Dirty::paint);
    settle(*scene.window);
    const std::uint64_t square_before = (*scene.square).runs;
    const std::uint64_t other_before = (*scene.other).runs;
    require((*scene.window).remove_image(loaded.image), "the image is removed");
    static_cast<void>((*scene.window).take_damage());
    require((*scene.square).runs == square_before + 1U, "the control that drew the image is described");
    require((*scene.other).runs == other_before, "a control that did not keeps its picture (was: every control)");
}

} // namespace

int main() {
    test_occlusion_keeps_pictures();
    test_activation_paints_only_readers();
    test_input_settings_mark_nothing();
    test_shown_subtree_keeps_pictures();
    test_image_removal_marks_its_drawers();
    std::cout << "gui_forms_invalidation_fixes_tests: all tests passed\n";
    return EXIT_SUCCESS;
}
