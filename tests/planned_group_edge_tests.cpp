// A paint group with fractional device edges through a window's planned
// frame (LEGACY_INVENTORY R1 stage 1, writer A's a4756c40e): the recorder
// writes begin_group/end_group items around the content, the content
// clipped to the group's bounds, where the painter's own begin_group clips
// it once. Writer A expects the edge to be clipped twice (045cccdf4's
// risks), so the frame is compared with the same calls drawn straight on
// the CPU raster within a bound, on the bounds' edge pixels only; every
// other pixel is exact.
//
// The bound: the group's edges lie at x = 10.5 and 50.5 (coverage 1/2 in
// columns 10 and 50) and y = 8.25 and 38.75 (coverage 3/4 in rows 8 and
// 38), a corner pixel the product of the two. Clipped twice, a coverage c
// becomes c * c; c - c * c is at most 1/4 (at c = 1/2). The content is
// (30, 120, 200) at group opacity 3/4 over white, so a channel moves by
// 3/4 * c * (255 - value): the largest difference is 3/4 * 1/4 * 225 =
// 42.2, plus 1 for rounding: 43. The edge pixels are columns 10 and 50 over
// rows 8 to 38 (31 each) and rows 8 and 38 over columns 10 to 50 (41 each),
// 144 less the 4 corners counted twice: at most 140 pixels differ.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"
#include "skia_raster.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace gui_forms;
using gui_forms::render::SkiaRaster;

void require(const bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << "gui_forms_planned_group_edge_tests: " << message << '\n';
    std::exit(1);
}

constexpr Size window_size{64.0, 48.0};
constexpr Rect group_bounds{10.5, 8.25, 40.0, 30.5};
constexpr std::size_t channel_bound = 43U;
constexpr std::size_t count_bound = 140U;

// The scene's calls: a white ground, then a group at 3/4 opacity whose
// content reaches past its bounds on every side.
void draw_scene(Painter& painter) {
    painter.fill_rect(Rect{0.0, 0.0, window_size.width, window_size.height}, Color{255, 255, 255, 255});
    PaintGroup group{};
    group.bounds = group_bounds;
    group.opacity = 0.75;
    painter.begin_group(group);
    painter.fill_rect(Rect{4.0, 4.0, 56.0, 40.0}, Color{30, 120, 200, 255});
    painter.end_group();
}

class SceneControl final : public Control {
public:
    explicit SceneControl(StableId id) : Control(std::move(id)) {}
    void on_paint(Painter& painter, Rect) override { draw_scene(painter); }
};

DamageRegion whole_window() {
    DamageRegion full;
    full.add(Rect{0.0, 0.0, window_size.width, window_size.height});
    return full;
}

// The raster's rows, packed (BGRA, no padding).
std::vector<std::uint8_t> read_rows(const SkiaRaster& raster) {
    const std::uint8_t* const first = static_cast<const std::uint8_t*>(raster.pixels());
    require(first != nullptr, "the raster has pixels");
    std::vector<std::uint8_t> pixels;
    for (std::uint32_t row = 0U; row < raster.pixel_height(); ++row) {
        const std::uint8_t* const line = first + row * raster.row_bytes();
        pixels.insert(pixels.end(), line, line + raster.pixel_width() * 4U);
    }
    return pixels;
}

std::vector<std::uint8_t> planned_frame() {
    const std::shared_ptr<SceneControl> scene = make_control<SceneControl>(StableId("group-edge.scene"));
    (*scene).set_requested_bounds(Rect{0.0, 0.0, window_size.width, window_size.height});
    Window window(scene, window_size);
    window.perform_layout();
    SkiaRaster raster;
    require(raster.resize(window_size, 1.0), "the raster resizes");
    const DamageRegion full = whole_window();
    raster.begin_frame(full);
    static_cast<void>(window.paint(raster, full.rectangles()));
    raster.end_frame();
    const FrameDrawCounts drawn = window.frame_draw_counts();
    require(drawn.through_plan && !drawn.through_transaction, "the window's frame is planned");
    require(drawn.legacy_items == 0U, "the group is items, not a legacy range");
    return read_rows(raster);
}

std::vector<std::uint8_t> direct_frame() {
    SkiaRaster raster;
    require(raster.resize(window_size, 1.0), "the raster resizes");
    raster.begin_frame(whole_window());
    draw_scene(raster);
    raster.end_frame();
    return read_rows(raster);
}

bool edge_pixel(const std::size_t x, const std::size_t y) {
    const bool column = (x == 10U || x == 50U) && y >= 8U && y <= 38U;
    const bool row = (y == 8U || y == 38U) && x >= 10U && x <= 50U;
    return column || row;
}

void test_group_edges_within_the_bound() {
    const std::vector<std::uint8_t> planned = planned_frame();
    const std::vector<std::uint8_t> direct = direct_frame();
    require(planned.size() == direct.size(), "same sizes");
    const std::size_t width = static_cast<std::size_t>(window_size.width);
    const std::size_t height = planned.size() / (width * 4U);
    // The group shows: the middle is the content blended at 3/4.
    const std::size_t middle = (24U * width + 30U) * 4U;
    require(direct[middle] != 255U || direct[middle + 1U] != 255U || direct[middle + 2U] != 255U,
            "the reference draws the group's content");
    std::size_t differing = 0U;
    for (std::size_t y = 0U; y < height; ++y) {
        for (std::size_t x = 0U; x < width; ++x) {
            const std::size_t at = (y * width + x) * 4U;
            std::size_t largest = 0U;
            for (std::size_t channel = 0U; channel < 4U; ++channel) {
                const std::uint8_t a = planned[at + channel];
                const std::uint8_t b = direct[at + channel];
                const std::size_t difference = a > b ? a - b : b - a;
                if (difference > largest) largest = difference;
            }
            if (largest == 0U) continue;
            ++differing;
            const std::string where = "pixel (" + std::to_string(x) + ", " + std::to_string(y) + ")";
            require(edge_pixel(x, y), where + " differs off the group's edge by " + std::to_string(largest));
            require(largest <= channel_bound, where + " differs by " + std::to_string(largest));
        }
    }
    require(differing <= count_bound, std::to_string(differing) + " pixels differ");
}

} // namespace

int main() {
    test_group_edges_within_the_bound();
    std::cout << "planned group edge checks passed\n";
    return EXIT_SUCCESS;
}
