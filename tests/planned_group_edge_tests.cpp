// A paint group with fractional device edges through a window's planned
// frame (LEGACY_INVENTORY R1 stage 1, writer A's a4756c40e): the recorder
// writes begin_group/end_group items around the content, the content
// clipped to the group's bounds. Outside transform groups a fractional
// group edge is used as it is, antialiased, not snapped (the coordinator's
// ruling for w36, as kernel-retire rules the composite clip): the recorder
// writes the bounds as a rect clip shape item, drawn by its outline.
//
// The expectation is the exact coverage. The group's edges lie at x = 10.5
// and 50.5 (coverage 1/2 in columns 10 and 50) and y = 8.25 and 38.75
// (coverage 3/4 in rows 8 and 38), a corner pixel the product of the two.
// The content is (30, 120, 200) at group opacity 3/4 over white, so an
// edge channel is 255 - 3/4 * c * (255 - value), within channel_tolerance
// for the raster's coverage steps and roundings.
//
// The evidence that the straight calls are not the reference on the edge:
// SkiaRaster::begin_group sizes the group's surface to its clip rounded out
// and does not clip the content to the bounds there, so the straight draw
// covers columns 10 and 50 and rows 8 and 38 fully (coverage 1); the
// planned frame before the ruling clipped the content aliased, snapping
// 10.5 to 11, and left column 10 white (a difference of 169 = 3/4 * 225
// from the straight draw, w35). Neither is the bounds' coverage. Every
// pixel off the edge is compared with the straight draw exactly.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"
#include "skia_raster.hpp"

#include <cmath>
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
constexpr double group_opacity = 0.75;
constexpr double channel_tolerance = 3.0;
// The content's channels in the raster's order (BGRA).
constexpr std::uint8_t content_channels[4] = {200U, 120U, 30U, 255U};

// The scene's calls: a white ground, then a group at 3/4 opacity whose
// content reaches past its bounds on every side.
void draw_scene(Painter& painter) {
    painter.fill_rect(Rect{0.0, 0.0, window_size.width, window_size.height}, Color{255, 255, 255, 255});
    PaintGroup group{};
    group.bounds = group_bounds;
    group.opacity = group_opacity;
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

// The bounds' coverage of an edge pixel: 1/2 in the columns, 3/4 in the
// rows, their product at a corner.
double edge_coverage(const std::size_t x, const std::size_t y) {
    const double across = x == 10U || x == 50U ? 0.5 : 1.0;
    const double down = y == 8U || y == 38U ? 0.75 : 1.0;
    return across * down;
}

void test_group_edges_take_the_bounds_coverage() {
    const std::vector<std::uint8_t> planned = planned_frame();
    const std::vector<std::uint8_t> direct = direct_frame();
    require(planned.size() == direct.size(), "same sizes");
    const std::size_t width = static_cast<std::size_t>(window_size.width);
    const std::size_t height = planned.size() / (width * 4U);
    // The group shows: the middle is the content blended at 3/4.
    const std::size_t middle = (24U * width + 30U) * 4U;
    require(direct[middle] != 255U || direct[middle + 1U] != 255U || direct[middle + 2U] != 255U,
            "the reference draws the group's content");
    for (std::size_t y = 0U; y < height; ++y) {
        for (std::size_t x = 0U; x < width; ++x) {
            const std::size_t at = (y * width + x) * 4U;
            const std::string where = "pixel (" + std::to_string(x) + ", " + std::to_string(y) + ")";
            if (!edge_pixel(x, y)) {
                for (std::size_t channel = 0U; channel < 4U; ++channel) {
                    require(planned[at + channel] == direct[at + channel],
                            where + " differs from the straight draw off the group's edge");
                }
                continue;
            }
            const double coverage = edge_coverage(x, y);
            for (std::size_t channel = 0U; channel < 4U; ++channel) {
                const double value = static_cast<double>(content_channels[channel]);
                const double expected = 255.0 - group_opacity * coverage * (255.0 - value);
                const double drawn = static_cast<double>(planned[at + channel]);
                require(std::fabs(drawn - expected) <= channel_tolerance,
                        where + " channel " + std::to_string(channel) + " is " + std::to_string(planned[at + channel]) +
                            ", the bounds' coverage gives " + std::to_string(expected));
            }
        }
    }
}

} // namespace

int main() {
    test_group_edges_take_the_bounds_coverage();
    std::cout << "planned group edge checks passed\n";
    return EXIT_SUCCESS;
}
