// A shaped clip is rasterised once (the PlaySuite shelf's arrows over its
// live scene, 2026-12-05): a paint list's path clip is rasterised when the
// list is written (ClipShapeCoverage, with its 8-bit copy), and the raster
// draws the list again by that coverage, so
// - drawing the list's items on the raster where its pixels follow the
//   picture's by whole pixels rasterises no clip, however often it is drawn,
//   and gives the pixels the same calls give drawn straight on the raster;
// - at a fractional placement the kept clip lands on the nearest whole
//   pixel, where the part raster under it lands, still rasterising nothing;
// - clip_path straight on the raster rasterises a path once, the mask the
//   composites follow shared with Skia's own draws, and inside another path
//   clip Skia follows the path itself (twice);
// - part rasters drawn in place inside such clips are written multiplied by
//   the coverage, with no clip item until an item that needs the clip, and
//   draw what the clips draw.
// Content under the clip: a gradient (a Skia draw) and a part raster (a
// composite through the mask).

#include "gui_forms/engine/part_raster/part_raster.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_path/paint_path.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "skia_raster.hpp"
#include "src/core/display/chunk/display_chunk.hpp"
#include "src/core/display/frame_plan/generate_paint_item.hpp"
#include "src/core/display/paint_list/paint_list.hpp"
#include "src/core/display/recording_painter/recording_painter.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;
using namespace gui_forms::detail;
using gui_forms::render::SkiaRaster;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_kept_clip_raster_tests: " << message << '\n';
    std::exit(1);
}

constexpr Size scene_size{120.0, 100.0};
const Color ground = Color::rgba(240, 240, 240);

// A ten-pointed star in a 60 by 60 box at the origin.
std::vector<Point> star_points() {
    std::vector<Point> points;
    for (int corner = 0; corner < 10; ++corner) {
        const double angle = -1.5707963267948966 + corner * 0.6283185307179586;
        const double radius = corner % 2 == 0 ? 30.0 : 13.0;
        points.push_back(Point{30.0 + radius * std::cos(angle), 30.0 + radius * std::sin(angle)});
    }
    return points;
}

std::shared_ptr<const PartRaster> solid_part() {
    std::shared_ptr<PartRaster> made = PartRaster::create(DeviceExtent{40U, 30U}, DeviceScale{1.0});
    require(made != nullptr, "a part raster is made");
    const PartRasterView view = (*made).view();
    for (std::size_t row = 0U; row < 30U; ++row) {
        for (std::size_t column = 0U; column < 40U; ++column) {
            std::uint8_t* const pixel = view.pixels.data() + row * view.row_bytes + column * 4U;
            pixel[0] = 40U;
            pixel[1] = 90U;
            pixel[2] = 200U;
            pixel[3] = 255U;
        }
    }
    std::shared_ptr<const PartRaster> shared = std::move(made);
    return shared;
}

// The clip and what it holds, in the star's coordinates.
void clipped_content(Painter& painter, const std::vector<Point>& points, PaintPath& path,
                     const std::shared_ptr<const PartRaster>& part) {
    path.clear();
    path.move_to(points.front());
    for (std::size_t at = 1U; at < points.size(); ++at) path.line_to(points[at]);
    path.close();
    painter.save();
    painter.clip_path(path.view(), PolygonFillRule::nonzero);
    const std::array<GradientStop, 2> stops{{GradientStop{0.0, Color::rgba(250, 200, 40)},
                                             GradientStop{1.0, Color::rgba(160, 30, 90)}}};
    painter.fill_linear_gradient(Rect{0.0, 0.0, 60.0, 60.0}, Point{0.0, 0.0}, Point{0.0, 60.0}, stops);
    painter.draw_part_raster(part, Point{10.0, 25.0});
    painter.restore();
}

void begin(SkiaRaster& raster) {
    require(raster.resize(scene_size, 1.0) || raster.pixel_width() != 0U, "the raster has a surface");
    DamageRegion damage;
    damage.add(Rect{0.0, 0.0, scene_size.width, scene_size.height});
    raster.begin_frame(damage);
    raster.fill_rect(Rect{0.0, 0.0, scene_size.width, scene_size.height}, ground);
}

std::vector<std::uint8_t> pixels_of(const SkiaRaster& raster) {
    const std::uint8_t* const bytes = static_cast<const std::uint8_t*>(raster.pixels());
    const std::size_t size = raster.row_bytes() * raster.pixel_height();
    return std::vector<std::uint8_t>(bytes, bytes + size);
}

int most_difference(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
    int most = 0;
    for (std::size_t at = 0U; at < a.size() && at < b.size(); ++at) {
        most = std::max(most, std::abs(static_cast<int>(a[at]) - static_cast<int>(b[at])));
    }
    return most;
}

// The list's items drawn on the raster at `origin`, as Generate draws them.
void draw_items(SkiaRaster& raster, const DisplayChunk& chunk, Point origin) {
    const PaintList& list = chunk.paint_list();
    raster.save();
    raster.translate(origin);
    for (const PaintItem& item : list.items()) {
        require(generate_paint_item(raster, list, item, 1.0), "every item is drawn");
    }
    raster.restore();
}

void test_kept_clip_is_drawn_without_rasterising() {
    const std::vector<Point> points = star_points();
    const std::shared_ptr<const PartRaster> part = solid_part();
    PaintPath path;
    RecordingPainter recorder;
    clipped_content(recorder, points, path, part);
    const std::shared_ptr<const DisplayChunk> chunk =
        recorder.finish(1U, PaintPlane::control, Rect{0.0, 0.0, 60.0, 60.0});
    const PaintList& list = (*chunk).paint_list();
    std::size_t clips = 0U;
    for (const PaintItem& item : list.items()) {
        if (item.kind != PaintItemKind::begin_clip_shape) continue;
        ++clips;
        const std::shared_ptr<const ClipShapeCoverage>& coverage = list.clip_shape(item).coverage;
        require(coverage != nullptr, "the writer builds the star's coverage");
        const ClipShapeCoverage& made = *coverage;
        require(made.width > 0U && made.coverage.size() == made.alpha.size(), "with its 8-bit copy");
        for (std::size_t at = 0U; at < made.coverage.size(); ++at) {
            const std::uint32_t covered = made.coverage[at];
            require(made.alpha[at] == static_cast<std::uint8_t>((covered * 255U + 128U) >> 8U),
                    "the copy is the coverage rounded to 0 to 255");
        }
    }
    require(clips == 1U, "the list holds the star's clip");

    // Straight on the raster: the path is rasterised once.
    SkiaRaster raster;
    begin(raster);
    raster.save();
    raster.translate(Point{30.0, 20.0});
    std::uint64_t before = raster.clip_rasterizations();
    clipped_content(raster, points, path, part);
    require(raster.clip_rasterizations() == before + 1U, "clip_path rasterises its path once");
    raster.restore();
    raster.end_frame();
    const std::vector<std::uint8_t> direct = pixels_of(raster);

    // The list drawn three times over: nothing rasterised, the same pixels.
    for (int round = 0; round < 3; ++round) {
        begin(raster);
        before = raster.clip_rasterizations();
        draw_items(raster, *chunk, Point{30.0, 20.0});
        require(raster.clip_rasterizations() == before, "the kept coverage clips: nothing is rasterised");
        raster.end_frame();
        require(most_difference(pixels_of(raster), direct) <= 1, "the kept clip draws what clip_path draws");
    }

    // At a fractional placement the clip lands on the nearest whole pixel,
    // as the part raster does: nothing rasterised, the pixels drawn at that
    // pixel within a level (the gradient moves half a pixel inside the star).
    begin(raster);
    draw_items(raster, *chunk, Point{31.0, 20.0});
    raster.end_frame();
    const std::vector<std::uint8_t> whole = pixels_of(raster);
    require(most_difference(whole, direct) > 8, "the star moved a pixel");
    begin(raster);
    before = raster.clip_rasterizations();
    draw_items(raster, *chunk, Point{30.6, 20.0});
    require(raster.clip_rasterizations() == before, "a fractional placement rasterises nothing either");
    raster.end_frame();
    require(most_difference(pixels_of(raster), whole) <= 2, "the clip lands on the nearest whole pixel");
}

// What a clip holds in the clipped-part cases below: the star's clip, its
// part rasters, and after them (`then_gradient`) a gradient, which needs
// the clip; `nested`: a second clip, a circle-ish octagon, inside it.
void parts_under_clip(Painter& painter, const std::vector<Point>& points, PaintPath& path,
                      const std::shared_ptr<const PartRaster>& part, const bool then_gradient, const bool nested) {
    path.clear();
    path.move_to(points.front());
    for (std::size_t at = 1U; at < points.size(); ++at) path.line_to(points[at]);
    path.close();
    painter.save();
    painter.clip_path(path.view(), PolygonFillRule::nonzero);
    if (nested) {
        PaintPath inner;
        for (int corner = 0; corner < 8; ++corner) {
            const double angle = corner * 0.7853981633974483;
            const Point at{30.0 + 22.0 * std::cos(angle), 30.0 + 22.0 * std::sin(angle)};
            if (corner == 0) {
                inner.move_to(at);
            } else {
                inner.line_to(at);
            }
        }
        inner.close();
        painter.save();
        painter.clip_path(inner.view(), PolygonFillRule::nonzero);
        painter.draw_part_raster(part, Point{5.0, 5.0});
        painter.restore();
    }
    painter.draw_part_raster(part, Point{10.0, 25.0});
    painter.draw_part_raster(part, Point{-12.0, 2.0});
    if (then_gradient) {
        const std::array<GradientStop, 2> stops{{GradientStop{0.0, Color::rgba(250, 200, 40)},
                                                 GradientStop{1.0, Color::rgba(160, 30, 90)}}};
        painter.fill_linear_gradient(Rect{0.0, 0.0, 60.0, 60.0}, Point{0.0, 0.0}, Point{0.0, 60.0}, stops);
    }
    painter.restore();
}

// The clipped-part product: part rasters drawn in place inside shaped
// clips whose coverage the writer built are written multiplied by it, as
// pixels with no clip item, until an item that needs the clip (a gradient)
// is written; the list then draws what the clips draw straight on the
// raster, within the rounding of an 8-bit multiply, with no clip opened.
void test_parts_under_a_clip_are_written_clipped() {
    const std::vector<Point> points = star_points();
    const std::shared_ptr<const PartRaster> part = solid_part();
    PaintPath path;
    for (int form = 0; form < 3; ++form) {
        const bool then_gradient = form == 1;
        const bool nested = form == 2;
        RecordingPainter recorder;
        parts_under_clip(recorder, points, path, part, then_gradient, nested);
        const std::shared_ptr<const DisplayChunk> chunk =
            recorder.finish(1U, PaintPlane::control, Rect{-20.0, -10.0, 100.0, 80.0});
        const PaintList& list = (*chunk).paint_list();
        std::size_t clips = 0U;
        std::size_t products = 0U;
        for (const PaintItem& item : list.items()) {
            if (item.kind == PaintItemKind::begin_clip_shape) ++clips;
            if (item.kind == PaintItemKind::pixels && list.pixels(item).part_raster != part) {
                require(item.clip_shape == no_paint_index, "a product lies under no shaped clip");
                ++products;
            }
        }
        require(products == (nested ? 3U : 2U), "every part raster under the clips is written as a product");
        require(clips == (then_gradient ? 1U : 0U), "a clip is written only for an item that needs it");

        SkiaRaster raster;
        begin(raster);
        raster.save();
        raster.translate(Point{30.0, 20.0});
        parts_under_clip(raster, points, path, part, then_gradient, nested);
        raster.restore();
        raster.end_frame();
        const std::vector<std::uint8_t> direct = pixels_of(raster);
        begin(raster);
        const std::uint64_t before = raster.clip_rasterizations();
        draw_items(raster, *chunk, Point{30.0, 20.0});
        if (!then_gradient) require(raster.clip_rasterizations() == before, "products open no clip");
        raster.end_frame();
        require(most_difference(pixels_of(raster), direct) <= 2, "the products draw what the clips draw");
    }
}

void test_nested_path_clips() {
    const std::vector<Point> points = star_points();
    const std::shared_ptr<const PartRaster> part = solid_part();
    PaintPath outer;
    outer.move_to(Point{0.0, 0.0});
    outer.line_to(Point{80.0, 10.0});
    outer.line_to(Point{40.0, 90.0});
    outer.close();
    PaintPath path;
    SkiaRaster raster;
    begin(raster);
    raster.save();
    const std::uint64_t before = raster.clip_rasterizations();
    raster.clip_path(outer.view(), PolygonFillRule::nonzero);
    require(raster.clip_rasterizations() == before + 1U, "the outer path is rasterised once");
    raster.translate(Point{20.0, 10.0});
    clipped_content(raster, points, path, part);
    // The inner mask, multiplied by the outer one, and Skia's own path.
    require(raster.clip_rasterizations() == before + 3U, "inside another path clip Skia follows the path");
    raster.restore();
    raster.end_frame();
    const std::vector<std::uint8_t> drawn = pixels_of(raster);
    // Inside both clips the part shows; outside the outer triangle nothing does.
    const std::size_t row_bytes = raster.row_bytes();
    const std::uint8_t* const inside = drawn.data() + 52U * row_bytes + 50U * 4U;
    require(inside[2] == 200U && inside[1] == 90U && inside[0] == 40U, "the part shows inside both clips");
    const std::uint8_t* const outside = drawn.data() + 90U * row_bytes + 100U * 4U;
    require(outside[0] == 240U && outside[1] == 240U && outside[2] == 240U, "nothing past the outer clip");
}
} // namespace

int main() {
    test_kept_clip_is_drawn_without_rasterising();
    test_parts_under_a_clip_are_written_clipped();
    test_nested_path_clips();
    std::cout << "gui_forms_kept_clip_raster_tests passed\n";
    return 0;
}
