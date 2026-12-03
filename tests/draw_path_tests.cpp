// The draw's paths (the draw engine, D-1): an ordinary frame draws straight
// into the host painter; a frame the blend study counts takes the
// transaction (recorded, then replayed). Both issue the same calls to the
// painter, in the same order.

#include "gui_forms/basic_controls.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/diagnostics/blend_study/blend_study.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/command_log_painter.hpp"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <stxlib/optional.hpp>
#include <string>
#include <string_view>

namespace {
using namespace gui_forms;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_draw_path_tests: " << message << '\n';
    std::exit(1);
}

std::string paint_log(Window& window) {
    static_cast<void>(window.take_damage());
    gui_forms::test_support::CommandLogPainter painter{};
    const Size client = window.client_size();
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, client.width, client.height}));
    return painter.log;
}

void test_paths() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("path.root"));
    std::shared_ptr<Button> button = make_control<Button>(StableId("path.button"), "Draw");
    std::shared_ptr<Label> label = make_control<Label>(StableId("path.label"), "Straight");
    (*button).set_requested_bounds(Rect{10.0, 10.0, 90.0, 26.0});
    (*label).set_requested_bounds(Rect{10.0, 50.0, 120.0, 20.0});
    (*root).add_child(button);
    (*root).add_child(label);
    Window window(root, Size{200.0, 100.0});
    const std::string direct = paint_log(window);
    require(!window.frame_draw_counts().through_transaction, "an ordinary frame draws straight into the painter");
    require(window.frame_draw_counts().commands > 0U, "the direct frame counts its commands");
    window.set_blend_study(stxlib::Optional<BlendStudyMode>::of(BlendStudyMode::counters));
    const std::string counted = paint_log(window);
    require(window.frame_draw_counts().through_transaction, "a frame the blend study counts takes the transaction");
    window.set_blend_study(stxlib::Optional<BlendStudyMode>::of(BlendStudyMode::off));
    require(direct == counted, "both paths issue the same calls in the same order");
}

} // namespace

int main() {
    test_paths();
    std::cout << "gui_forms_draw_path_tests: all tests passed\n";
    return EXIT_SUCCESS;
}
