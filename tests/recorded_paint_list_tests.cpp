// The recorder's paint list (drawing plan, sub-plans 2, 4 and 7, and
// LEGACY_INVENTORY R1 stage 1): what RecordingPainter::finish writes into
// the chunk's list.
// - An empty recording writes no item; a pattern (a checker) is the fills
//   Painter's default draws it as, under the translation and clip in force
//   (R1: the checker's legacy range is gone on purpose).
// - Sub-plan 4: aligned fills, part rasters, baked materials, images, kept
//   text and kept shadows become fill, pixels and coverage items, in order.
// - Sub-plan 7: shapes, gradients (an elliptical radial one with its radii),
//   shadows and glyphs become items of their own; a shaped clip becomes
//   begin_clip_shape and end_clip_shape items with coverage built at write,
//   a nested clip's multiplied by its enclosing one's; a transform group's
//   content carries its map, its bounds a clip; a transform that turns is
//   mapped like any other, its bounds a clip shape; a paint group is a
//   begin_group and end_group item around its mapped content (R1: the
//   paint group's, the turned transform's and the pattern's legacy routes
//   are removed on purpose).
// - The join: items an emitter writes straight to the recorder's side list
//   (RecordingPainter::direct_target) are placed in command order and add
//   their reach to the extent, and none is handed out inside a group, a
//   transform or a shaped clip; Generate's default draws every kind the
//   recorder emits (coverage masks, any raster, glyphs from their origin
//   and turned, items under a rectangle clip), a kept call with no mask by
//   its command, a window chunk of items only; a snapshot carries the list
//   and its bake draws it.

#include "gui_forms/display/types/display_types.hpp"
#include "gui_forms/engine/types/engine_types.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_marks/paint_marks.hpp"
#include "gui_forms/types/paint_path/paint_path.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "src/core/display/chunk/display_chunk.hpp"
#include "src/core/display/paint_list/paint_list.hpp"
#include "src/core/display/paint_list/paint_list_writer.hpp"
#include "gui_forms/engine/part_raster/part_raster.hpp"
#include "src/core/display/recording_painter/recording_painter.hpp"
#include "src/core/display/frame_plan/generate_paint_item.hpp"
#include "src/core/display/paint_list/direct_emission.hpp"
#include "src/core/display/snapshot/display_snapshot.hpp"
#include "gui_forms/allocation/library_memory/library_memory.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <array>
#include <span>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;
using namespace gui_forms::detail;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_recorded_paint_list_tests: " << message << '\n';
    std::exit(1);
}

std::shared_ptr<const DisplayChunk> finish(RecordingPainter& recorder) {
    return recorder.finish(1U, PaintPlane::control, Rect{0.0, 0.0, 200.0, 100.0});
}

// Whether the recorder left no legacy range in `chunk`'s list (R1 stage 1:
// every painter call has a kind).
bool no_legacy(const DisplayChunk& chunk) {
    return chunk.paint_list().count_of(PaintItemKind::legacy) == 0U;
}

// How many fill items of `list` are in `color`.
std::size_t fills_in(const PaintList& list, Color color) {
    std::size_t found = 0U;
    for (const PaintItem& item : list.items()) {
        if (item.kind == PaintItemKind::fill && list.fill(item).color == color) ++found;
    }
    return found;
}

// Whether every item of `list` from `first` to `end` is a fill.
bool all_fills(const PaintList& list, std::size_t first, std::size_t end) {
    if (end > list.size()) return false;
    for (std::size_t index = first; index < end; ++index) {
        if (list.item(index).kind != PaintItemKind::fill) return false;
    }
    return true;
}

// `rect` times `scale`.
Rect scaled(Rect rect, double scale) {
    return Rect{rect.x * scale, rect.y * scale, rect.width * scale, rect.height * scale};
}

// A checker of 4-unit cells anchored at the origin, black first and white
// second. Painter's default draws it as one fill of `rect` in black, then
// each white cell cut to `rect`, row by row: a 10 by 10 rectangle at the
// origin is 1 + 4 fills, a 20 by 20 one 1 + 12, one at (20, 0) 1 + 13, a
// 40 by 40 one 1 + 50. The recorder writes the same fills (R1).
const Color checker_first{0, 0, 0, 255};
const Color checker_second{255, 255, 255, 255};

void draw_checker(RecordingPainter& recorder, Rect rect) {
    CheckerPattern pattern{};
    pattern.cell = 4.0;
    pattern.first = checker_first;
    pattern.second = checker_second;
    recorder.fill_checker(rect, pattern);
}

// R1: a checker was one legacy range carrying the state at its command;
// that route is removed on purpose. Its fills now carry the state: the
// translation in their boxes, the clip as their clip.
void test_pattern_takes_the_state() {
    {
        RecordingPainter recorder;
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        require((*chunk).paint_list().empty() && (*chunk).paint_list().closed(),
                "an empty recording writes no item");
    }
    {
        RecordingPainter recorder;
        recorder.save();
        recorder.translate(Point{5.0, 5.0});
        recorder.clip_rect(Rect{0.0, 0.0, 50.0, 50.0});
        draw_checker(recorder, Rect{0.0, 0.0, 20.0, 20.0});
        recorder.restore();
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        const PaintList& list = (*chunk).paint_list();
        require(list.size() == 13U && all_fills(list, 0U, 13U) && list.closed() && list.dropped() == 0U &&
                    no_legacy(*chunk),
                "a checker is its fills: the black rectangle and its twelve white cells");
        const PaintItem& first = list.item(0U);
        require(first.box == Rect{5.0, 5.0, 20.0, 20.0} && list.fill(first).color == checker_first,
                "the black rectangle first, moved by the translation in force");
        require(first.clip == Rect{5.0, 5.0, 50.0, 50.0}, "under the clip in force, in device space");
        require(fills_in(list, checker_second) == 12U, "then the white cells");
        require((*chunk).extent().has_value() && (*(*chunk).extent()).contains(first.box),
                "the picture's extent holds the fills");
    }
    {
        RecordingPainter recorder(nullptr, DeviceScale{2.0});
        draw_checker(recorder, Rect{10.0, 10.0, 20.0, 20.0});
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        const PaintList& list = (*chunk).paint_list();
        require(!list.empty() && (*chunk).extent().has_value() &&
                    list.item(0U).box == scaled(*(*chunk).extent(), 2.0),
                "the fills are in the picture's device space");
    }
}

// The kinds of `chunk`'s items, in order.
std::vector<PaintItemKind> kinds(const DisplayChunk& chunk) {
    std::vector<PaintItemKind> found;
    for (const PaintItem& item : chunk.paint_list().items()) found.push_back(item.kind);
    return found;
}

bool kinds_are(const DisplayChunk& chunk, std::initializer_list<PaintItemKind> expected) {
    const std::vector<PaintItemKind> found = kinds(chunk);
    return found == std::vector<PaintItemKind>(expected);
}

void test_straight_through_kinds() {
    const Color red{200, 0, 0, 255};
    using K = PaintItemKind;
    {
        {
            RecordingPainter recorder;
            draw_checker(recorder, Rect{0.0, 0.0, 10.0, 10.0});
            recorder.fill_rect(Rect{20.0, 20.0, 30.0, 10.0}, red);
            draw_checker(recorder, Rect{60.0, 0.0, 10.0, 10.0});
            const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
            const PaintList& list = (*chunk).paint_list();
            // R1: the checkers were legacy ranges the fill split; that route
            // is removed on purpose, and the order is now the items' own.
            require(list.size() == 11U && all_fills(list, 0U, 11U) && no_legacy(*chunk),
                    "an aligned fill between two checkers' fills");
            require(Rect{0.0, 0.0, 10.0, 10.0}.contains(list.item(4U).box) &&
                        Rect{60.0, 0.0, 10.0, 10.0}.contains(list.item(6U).box),
                    "the first checker's fills before it, the second's after");
            const PaintItem& fill = list.item(5U);
            require(fill.box == Rect{20.0, 20.0, 30.0, 10.0} && fill.replaces() && fill.covers == fill.box &&
                        list.fill(fill).color == red,
                    "the fill replaces and covers its box");
        }
        {
            RecordingPainter recorder;
            draw_checker(recorder, Rect{0.0, 0.0, 10.0, 10.0});
            recorder.fill_rect(Rect{20.5, 20.0, 30.0, 10.0}, red);
            const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
            require(kinds_are(*chunk, {K::fill, K::fill, K::fill, K::fill, K::fill, K::shape}),
                    "an unaligned fill is not a fill item (sub-plan 7 makes it a rect shape)");
        }
        {
            RecordingPainter recorder;
            recorder.save();
            recorder.translate(Point{10.0, 10.0});
            recorder.clip_rect(Rect{0.0, 0.0, 5.0, 5.0});
            recorder.fill_rect(Rect{0.0, 0.0, 20.0, 20.0}, red);
            recorder.restore();
            const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
            const PaintList& list = (*chunk).paint_list();
            require(list.count_of(K::fill) == 1U, "a translated, clipped fill is mapped");
            for (const PaintItem& item : list.items()) {
                if (item.kind == K::fill) require(item.box == Rect{10.0, 10.0, 5.0, 5.0}, "cut by its clip");
            }
        }
        {
            RecordingPainter recorder;
            PaintGroup group{};
            group.bounds = Rect{0.0, 0.0, 100.0, 100.0};
            group.opacity = 0.5;
            recorder.begin_group(group);
            recorder.fill_rect(Rect{0.0, 0.0, 10.0, 10.0}, red);
            recorder.end_group();
            recorder.save();
            recorder.clip_rounded_rect(Rect{0.0, 0.0, 50.0, 50.0}, 8.0);
            recorder.fill_rect(Rect{0.0, 0.0, 10.0, 10.0}, red);
            recorder.restore();
            const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
            // R1: the paint group was one legacy range; that route is removed
            // on purpose, and the group is a scope of items.
            require(kinds_are(*chunk, {K::begin_group, K::fill, K::end_group, K::begin_clip_shape, K::fill,
                                       K::end_clip_shape}),
                    "a paint group is a group item around its fill; a shaped clip is an item around the fill it clips");
            const PaintList& list = (*chunk).paint_list();
            require(list.item(0U).partner == 2U && list.item(2U).partner == 0U &&
                        list.group(list.item(0U)).opacity == 0.5,
                    "the group's begin and end name each other, its opacity kept");
            const PaintItem& fill = list.item(4U);
            require(fill.clip_shape == 3U && !fill.replaces(), "the fill lies under the clip and blends");
        }
    }
    {
        RecordingPainter recorder(nullptr, DeviceScale{2.0});
        recorder.fill_rect(Rect{0.5, 0.5, 10.0, 10.0}, red);
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        require(kinds_are(*chunk, {K::fill}) && (*chunk).paint_list().item(0U).box == Rect{1.0, 1.0, 20.0, 20.0},
                "aligned in device pixels at the raster's scale");
    }
    {
        RecordingPainter recorder;
        recorder.save();
        recorder.translate(Point{5.0, 5.0});
        draw_checker(recorder, Rect{0.0, 0.0, 10.0, 10.0});
        recorder.restore();
        recorder.fill_rect(Rect{0.0, 0.0, 4.0, 4.0}, red);
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        const PaintList& list = (*chunk).paint_list();
        // R1: the checker was a range carrying the translation; that route is
        // removed on purpose, and its fills carry it instead.
        require(list.size() == 6U && all_fills(list, 0U, 6U) && no_legacy(*chunk),
                "the checker's fills, then the fill");
        require(list.item(0U).box == Rect{5.0, 5.0, 10.0, 10.0} && list.item(5U).box == Rect{0.0, 0.0, 4.0, 4.0},
                "the checker's fills under the translation, the fill after the restore without it");
    }
}

void test_pixels_and_coverage() {
    using K = PaintItemKind;
    const std::shared_ptr<PartRaster> raster = PartRaster::create(DeviceExtent{4U, 3U}, DeviceScale{1.0});
    require(raster != nullptr, "a raster");
    RecordingPainter recorder;
    recorder.draw_part_raster(raster, Point{3.0, 4.0}, 1.0);
    recorder.draw_image(ImageId{7U}, Rect{0.0, 0.0, 8.0, 8.0}, 0.5);
    recorder.draw_image_region(ImageId{7U}, Rect{1.0, 1.0, 2.0, 2.0}, Rect{10.0, 10.0, 4.0, 4.0}, 1.0);
    FontSpec font{};
    font.size = 12.0;
    recorder.draw_text_utf8(Point{10.0, 30.0}, "kept", font, Color{0, 0, 0, 255});
    recorder.draw_box_shadow(Rect{20.0, 20.0, 30.0, 30.0}, 4.0, Point{0.0, 2.0}, 6.0, 0.0, Color{0, 0, 0, 80});
    const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
    const PaintList& list = (*chunk).paint_list();
    require(kinds_are(*chunk, {K::pixels, K::pixels, K::pixels, K::coverage, K::coverage}),
            "rasters, images, kept text and kept shadows are items of their own");
    const PixelsPayload& part = list.pixels(list.item(0U));
    require(part.source == PixelSource::part_raster && part.part_raster == raster &&
                part.destination == Rect{3.0, 4.0, 4.0, 3.0} && part.command == 0U,
            "a part raster's pixels, from its command");
    require(!list.item(0U).replaces(), "a raster not recorded opaque blends");
    const PixelsPayload& image = list.pixels(list.item(1U));
    require(image.source == PixelSource::image && image.image == ImageId{7U} && image.opacity == 0.5,
            "an image's pixels");
    require(list.pixels(list.item(2U)).source_region == Rect{1.0, 1.0, 2.0, 2.0}, "an image region");
    const CoveragePayload& text = list.coverage(list.item(3U));
    require(text.source == CoverageSource::kept_text && text.retained != nullptr && text.command == 3U &&
                text.origin == Point{10.0, 30.0},
            "kept text as coverage through its cache");
    const CoveragePayload& shadow = list.coverage(list.item(4U));
    require(shadow.source == CoverageSource::kept_shadow && shadow.retained != nullptr && shadow.command == 4U,
            "a kept shadow as coverage through its cache");
}

void test_drawing_kinds() {
    using K = PaintItemKind;
    const Color blue{0, 0, 200, 255};
    {
        RecordingPainter recorder;
        recorder.fill_rect(Rect{0.5, 0.0, 10.0, 10.0}, blue);
        recorder.stroke_rect(Rect{0.0, 0.0, 10.0, 10.0}, blue, 2.0);
        recorder.fill_rounded_rect(Rect{0.0, 0.0, 20.0, 10.0}, 3.0, blue);
        recorder.draw_line(Point{0.0, 0.0}, Point{10.0, 10.0}, blue, 1.0);
        const std::array<Point, 3> triangle{{{0.0, 0.0}, {10.0, 0.0}, {0.0, 10.0}}};
        recorder.fill_polygon(triangle, blue, PolygonFillRule::nonzero);
        StrokeStyle stroke{};
        stroke.color = blue;
        stroke.width = 2.0;
        recorder.stroke_polyline(triangle, stroke);
        const std::array<GradientStop, 2> stops{{{0.0, Color{0, 0, 0, 255}}, {1.0, Color{255, 255, 255, 255}}}};
        recorder.fill_linear_gradient(Rect{0.0, 0.0, 10.0, 10.0}, Point{0.0, 0.0}, Point{10.0, 0.0}, stops);
        recorder.fill_radial_gradient(Rect{0.0, 0.0, 10.0, 10.0}, Point{5.0, 5.0}, Size{5.0, 5.0}, stops);
        recorder.fill_conic_gradient(Rect{0.0, 0.0, 10.0, 10.0}, Point{5.0, 5.0}, 30.0, stops);
        FontSpec font{};
        font.size = 12.0;
        recorder.draw_turned_text_utf8(Point{10.0, 30.0}, "up", font, blue, TextOrientation::bottom_to_top);
        recorder.fill_radial_gradient(Rect{0.0, 0.0, 10.0, 10.0}, Point{5.0, 5.0}, Size{5.0, 3.0}, stops);
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        const PaintList& list = (*chunk).paint_list();
        // R1: the elliptical radial gradient was legacy; that route is
        // removed on purpose, and the gradient carries its radii.
        require(kinds_are(*chunk, {K::shape, K::shape, K::shape, K::shape, K::shape, K::shape, K::gradient,
                                   K::gradient, K::gradient, K::glyphs, K::gradient}),
                "shapes, gradients and glyphs are items, an elliptical radial gradient too");
        const ShapePayload& unaligned = list.shape(list.item(0U));
        require(unaligned.geometry.outline == PaintOutline::rect && !unaligned.stroked && unaligned.color == blue,
                "an unaligned fill is a rect shape");
        require(list.shape(list.item(1U)).stroked && list.shape(list.item(1U)).stroke.width == 2.0,
                "a stroked rectangle");
        require(list.shape(list.item(2U)).geometry.outline == PaintOutline::rounded_rect &&
                    list.shape(list.item(2U)).geometry.radii.top_left == 3.0,
                "a rounded rectangle");
        require(list.shape(list.item(3U)).geometry.outline == PaintOutline::line, "a line");
        const ShapePayload& polygon = list.shape(list.item(4U));
        require(polygon.geometry.outline == PaintOutline::path && polygon.geometry.verbs.size() == 4U &&
                    polygon.geometry.verbs.back() == PaintPathVerb::close,
                "a polygon is a closed path");
        require(list.shape(list.item(5U)).stroked && list.shape(list.item(5U)).geometry.verbs.size() == 3U,
                "a polyline is an open stroked path");
        // A radial gradient's ellipse is read through its radii
        // (GradientPayload::radii; the writer fills them from a circle's
        // radius), so the circle is checked there.
        require(list.gradient(list.item(6U)).gradient == PaintGradientKind::linear &&
                    list.gradient(list.item(7U)).gradient == PaintGradientKind::radial &&
                    list.gradient(list.item(7U)).radii == Size{5.0, 5.0} &&
                    list.gradient(list.item(8U)).gradient == PaintGradientKind::conic,
                "linear, radial and conic gradients");
        const GradientPayload& ellipse = list.gradient(list.item(10U));
        require(ellipse.gradient == PaintGradientKind::radial && ellipse.radii == Size{5.0, 3.0} &&
                    ellipse.start == Point{5.0, 5.0},
                "an elliptical radial gradient keeps both radii about its centre");
        const GlyphsPayload& glyphs = list.glyphs(list.item(9U));
        require(glyphs.text == "up" && glyphs.orientation == TextOrientation::bottom_to_top &&
                    glyphs.origin == Point{10.0, 30.0},
                "turned text is glyphs");
        require(no_legacy(*chunk) && list.closed(), "no range, the list closed");
    }
}

// `coverage` at device pixel (x, y), 0 outside it.
std::uint16_t coverage_at(const ClipShapeCoverage& coverage, std::int64_t x, std::int64_t y) {
    if (x < coverage.left || y < coverage.top || x >= coverage.left + coverage.width ||
        y >= coverage.top + coverage.height) {
        return 0U;
    }
    const std::size_t at = static_cast<std::size_t>(y - coverage.top) * coverage.width +
                           static_cast<std::size_t>(x - coverage.left);
    return coverage.coverage[at];
}

void test_shaped_clips() {
    using K = PaintItemKind;
    const Color green{0, 160, 0, 255};
    {
        RecordingPainter recorder;
        recorder.save();
        recorder.clip_rounded_rect(Rect{0.0, 0.0, 20.0, 20.0}, 6.0);
        recorder.save();
        recorder.clip_rounded_rect(Rect{10.0, 0.0, 20.0, 20.0}, 0.0);
        recorder.fill_rect(Rect{0.0, 0.0, 40.0, 40.0}, green);
        draw_checker(recorder, Rect{0.0, 0.0, 40.0, 40.0});
        recorder.restore();
        recorder.restore();
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        const PaintList& list = (*chunk).paint_list();
        // R1: the checker was a legacy range under the clips; that route is
        // removed on purpose, and its 51 fills lie under the inner clip.
        const std::vector<PaintItemKind> found = kinds(*chunk);
        require(found.size() == 56U && found[0] == K::begin_clip_shape && found[1] == K::begin_clip_shape &&
                    all_fills(list, 2U, 54U) && found[54] == K::end_clip_shape && found[55] == K::end_clip_shape,
                "nested clips around a fill and the checker's fills");
        const PaintItem& outer = list.item(0U);
        const PaintItem& inner = list.item(1U);
        bool under_inner = true;
        for (std::size_t index = 2U; index < 54U; ++index) {
            if (list.item(index).clip_shape != 1U) under_inner = false;
        }
        require(inner.clip_shape == 0U && under_inner && outer.partner == 55U && inner.partner == 54U,
                "each item names its innermost clip; each begin its end");
        const std::shared_ptr<const ClipShapeCoverage>& outer_coverage = list.clip_shape(outer).coverage;
        const std::shared_ptr<const ClipShapeCoverage>& inner_coverage = list.clip_shape(inner).coverage;
        require(outer_coverage != nullptr && inner_coverage != nullptr, "coverage built at write");
        require(coverage_at(*outer_coverage, 10, 10) == 256U && coverage_at(*outer_coverage, 0, 0) == 0U,
                "the outer clip covers its middle, not its rounded corner");
        require(coverage_at(*inner_coverage, 15, 10) == 256U && coverage_at(*inner_coverage, 25, 10) == 0U &&
                    coverage_at(*inner_coverage, 5, 10) == 0U,
                "the inner clip is multiplied by the outer");
        require(fills_in(list, green) == 1U && fills_in(list, checker_first) == 1U &&
                    fills_in(list, checker_second) == 50U,
                "the green fill, then the checker's black rectangle and its fifty white cells");
    }
}

void test_transform_groups() {
    using K = PaintItemKind;
    const Color red{200, 0, 0, 255};
    {
        {
            RecordingPainter recorder;
            PaintTransformGroup group{};
            group.bounds = Rect{0.0, 0.0, 50.0, 50.0};
            group.transform.xx = 2.0;
            group.transform.yy = 2.0;
            group.transform.dx = 10.0;
            recorder.begin_transform(group);
            recorder.fill_rect(Rect{0.0, 0.0, 10.0, 10.0}, red);
            recorder.end_transform();
            const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
            const PaintList& list = (*chunk).paint_list();
            require(kinds_are(*chunk, {K::shape}), "a scaled transform's fill is a shape carrying the map");
            const PaintItem& item = list.item(0U);
            require(item.map.a == 2.0 && item.map.d == 2.0 && item.map.e == 10.0 &&
                        item.clip == Rect{10.0, 0.0, 100.0, 100.0},
                    "the item's map is the group's; its bounds clip it");
        }
        {
            RecordingPainter recorder;
            PaintTransformGroup group{};
            group.bounds = Rect{0.0, 0.0, 20.0, 20.0};
            group.transform.xx = 0.0;
            group.transform.yx = 1.0;
            group.transform.xy = -1.0;
            group.transform.yy = 0.0;
            group.transform.dx = 40.0;
            recorder.begin_transform(group);
            recorder.draw_box_shadow(Rect{0.0, 0.0, 10.0, 10.0}, 2.0, Point{}, 4.0, 0.0, Color{0, 0, 0, 80});
            FontSpec font{};
            font.size = 10.0;
            recorder.draw_text_utf8(Point{0.0, 10.0}, "turned", font, red);
            recorder.end_transform();
            const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
            // R1: a transform that turns stayed legacy whole; that route is
            // removed on purpose (Generate draws items under any valid map).
            require(kinds_are(*chunk, {K::begin_clip_shape, K::shadow, K::glyphs, K::end_clip_shape}),
                    "a transform that turns is mapped: its bounds a clip shape around a shadow and glyphs");
            const PaintList& list = (*chunk).paint_list();
            const PaintItem& shadow = list.item(1U);
            require(shadow.map.a == 0.0 && shadow.map.b == 1.0 && shadow.map.c == -1.0 && shadow.map.d == 0.0 &&
                        shadow.map.e == 40.0 && shadow.map.f == 0.0,
                    "the items carry the turned map");
            require(shadow.clip_shape == 0U && list.item(2U).clip_shape == 0U && list.item(0U).partner == 3U,
                    "both lie under the group's bounds");
        }
        {
            RecordingPainter recorder;
            PaintTransformGroup group{};
            group.bounds = Rect{0.0, 0.0, 20.0, 20.0};
            group.transform.xx = 2.0;
            group.transform.yy = 2.0;
            recorder.begin_transform(group);
            recorder.fill_rect(Rect{0.0, 0.0, 10.0, 10.0}, red);
            draw_checker(recorder, Rect{0.0, 0.0, 10.0, 10.0});
            recorder.end_transform();
            const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
            // R1: a checker had no kind, so its transform stayed legacy whole;
            // that route is removed on purpose. Under the scale every fill is
            // a rect shape: the fill, the checker's black rectangle and its
            // four white cells.
            require(kinds_are(*chunk, {K::shape, K::shape, K::shape, K::shape, K::shape, K::shape}),
                    "a transform holding a checker is mapped: six rect shapes carrying the map");
            require((*chunk).paint_list().item(5U).map.a == 2.0, "the last carries the group's scale");
        }
    }
}

// The index of the first command of `chunk` with `operation`, or its size.
std::size_t first_of(const DisplayChunk& chunk, DisplayOperation operation) {
    for (std::size_t index = 0U; index < chunk.commands().size(); ++index) {
        if (chunk.commands()[index].operation == operation) return index;
    }
    return chunk.commands().size();
}

void test_direct_target() {
    using K = PaintItemKind;
    const Color red{200, 0, 0, 255};
    {
        RecordingPainter recorder(nullptr, DeviceScale{2.0});
        draw_checker(recorder, Rect{0.0, 0.0, 20.0, 20.0});
        const DirectPaintTarget target = recorder.direct_target();
        require(target.open(), "a side writer outside every scope");
        require((*target.writer).emit_fill(target.placement, Rect{150.0, 80.0, 20.0, 10.0}, red), "a direct fill");
        draw_checker(recorder, Rect{20.0, 0.0, 20.0, 20.0});
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        // R1: the checkers were legacy runs the direct item split; that route
        // is removed on purpose. The direct fill lies between the first
        // checker's 13 fills and the second's 14.
        const PaintList& list = (*chunk).paint_list();
        require(list.size() == 28U && all_fills(list, 0U, 28U) && no_legacy(*chunk),
                "the direct fill among the checkers' fills");
        require(list.splices().size() == 1U && list.splices()[0].command == 1U && list.splices()[0].first == 13U &&
                    list.splices()[0].end == 14U,
                "placed before the second checker's command, after the first checker's fills");
        require(list.item(13U).box == Rect{300.0, 160.0, 40.0, 20.0}, "placed at the picture's scale");
        require((*chunk).extent().has_value() && (*(*chunk).extent()).contains(Rect{150.0, 80.0, 20.0, 10.0}),
                "its reach joins the picture's extent");
    }
    {
        RecordingPainter recorder(nullptr, DeviceScale{2.0});
        recorder.save();
        recorder.translate(Point{5.0, 5.0});
        recorder.clip_rect(Rect{0.0, 0.0, 30.0, 30.0});
        const DirectPaintTarget target = recorder.direct_target();
        require(target.open() && target.placement.map.e == 10.0 && target.placement.map.f == 10.0 &&
                    target.placement.clip == Rect{10.0, 10.0, 60.0, 60.0},
                "under a translation and a rectangle clip: placed and clipped there");
        recorder.restore();
    }
    {
        RecordingPainter recorder;
        PaintGroup group{};
        group.bounds = Rect{0.0, 0.0, 50.0, 50.0};
        recorder.begin_group(group);
        require(!recorder.direct_target().open(), "none inside a paint group");
        recorder.end_group();
        PaintTransformGroup turned{};
        turned.bounds = Rect{0.0, 0.0, 50.0, 50.0};
        turned.transform.xx = 2.0;
        turned.transform.yy = 2.0;
        recorder.begin_transform(turned);
        require(!recorder.direct_target().open(), "none inside a transform group");
        recorder.end_transform();
        recorder.save();
        recorder.clip_rounded_rect(Rect{0.0, 0.0, 40.0, 40.0}, 6.0);
        require(!recorder.direct_target().open(), "none under a shaped clip");
        recorder.restore();
        require(recorder.direct_target().open(), "one again once the shaped clip is restored");
    }
    {
        RecordingPainter recorder;
        const DirectPaintTarget target = recorder.direct_target();
        require((*target.writer).emit_fill(target.placement, Rect{0.0, 0.0, 10.0, 10.0}, red), "a direct fill");
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        require(kinds_are(*chunk, {K::fill}) && (*chunk).commands().empty(),
                "a picture of direct items only: its list, no command");
    }
    {
        RecordingPainter recorder;
        static_cast<void>(recorder.direct_target());
        static_cast<void>(finish(recorder));
        recorder.reset(nullptr, DeviceScale{1.0});
        draw_checker(recorder, Rect{0.0, 0.0, 10.0, 10.0});
        const std::shared_ptr<const DisplayChunk> second = finish(recorder);
        require((*second).paint_list().size() == 5U && (*second).paint_list().splices().empty() &&
                    all_fills((*second).paint_list(), 0U, 5U),
                "a new recording starts with no side items");
    }
}

void test_generate_routes() {
    const Color red{200, 0, 0, 255};
    {
        PaintList list;
        PaintListWriter writer(list, PaintPlane::control);
        GlyphsPayload glyphs{};
        glyphs.origin = Point{10.0, 30.0};
        glyphs.rect = Rect{10.0, 20.0, 12.0, 30.0};
        glyphs.text = "up";
        glyphs.font.size = 10.0;
        glyphs.color = red;
        glyphs.orientation = TextOrientation::bottom_to_top;
        require(writer.emit_glyphs(PaintPlacement{}, glyphs.rect, glyphs), "turned glyphs");
        RecordingPainter target;
        require(generate_paint_item(target, list, list.item(0U), 1.0), "Generate draws glyphs");
        const std::shared_ptr<const DisplayChunk> drawn = finish(target);
        const std::size_t text = first_of(*drawn, DisplayOperation::draw_text_utf8);
        require(text < (*drawn).commands().size() && (*drawn).commands()[text].first == Point{10.0, 30.0} &&
                    (*drawn).commands()[text].text_orientation == TextOrientation::bottom_to_top,
                "from the baseline origin, turned as recorded");
    }
    {
        PaintList list;
        PaintListWriter writer(list, PaintPlane::control);
        std::shared_ptr<CoverageMask> mask = make_library_shared<CoverageMask>();
        (*mask).width = 2;
        (*mask).height = 2;
        (*mask).stride = 2;
        (*mask).coverage = {255U, 0U, 0U, 255U};
        CoveragePayload coverage{};
        coverage.origin = Point{4.0, 4.0};
        coverage.color = red;
        coverage.mask = mask;
        PaintPlacement clipped{};
        clipped.clip = Rect{0.0, 0.0, 5.0, 5.0};
        require(writer.emit_coverage(clipped, Rect{4.0, 4.0, 2.0, 2.0}, std::move(coverage)), "a coverage mask");
        CoveragePayload kept{};
        kept.source = CoverageSource::kept_text;
        kept.command = 0U;
        require(writer.emit_coverage(PaintPlacement{}, Rect{0.0, 0.0, 2.0, 2.0}, std::move(kept)), "kept text");
        RecordingPainter target;
        require(generate_paint_item(target, list, list.item(0U), 1.0), "Generate draws a coverage mask");
        require(!generate_paint_item(target, list, list.item(1U), 1.0),
                "kept text with no mask is left to its command");
        const std::shared_ptr<const DisplayChunk> drawn = finish(target);
        const std::size_t raster = first_of(*drawn, DisplayOperation::draw_part_raster_scaled);
        require(first_of(*drawn, DisplayOperation::clip_rect) < raster, "under the item's clip");
        require(raster < (*drawn).commands().size() && (*drawn).commands()[raster].part_raster &&
                    (*drawn).commands()[raster].rect == Rect{4.0, 4.0, 2.0, 2.0},
                "the mask in its colour over its rectangle");
        const std::span<const std::uint8_t> pixels = (*(*drawn).commands()[raster].part_raster).pixels();
        require(pixels.size() == 16U && pixels[2] == 200U && pixels[3] == 255U && pixels[7] == 0U,
                "premultiplied by the coverage");
    }
    {
        PaintList list;
        PaintListWriter writer(list, PaintPlane::backplane);
        const std::shared_ptr<PartRaster> raster = PartRaster::create(DeviceExtent{2U, 2U}, DeviceScale{1.0});
        PixelsPayload pixels{};
        pixels.source = PixelSource::backplane;
        pixels.destination = Rect{0.0, 0.0, 2.0, 2.0};
        pixels.part_raster = raster;
        require(writer.emit_pixels(PaintPlacement{}, std::move(pixels), false), "a backplane raster");
        RecordingPainter target;
        require(generate_paint_item(target, list, list.item(0U), 1.0), "Generate draws any raster");
    }
    {
        // A window chunk of items only, and a kept call with no mask drawn
        // by its command.
        RecordingPainter source;
        FontSpec font{};
        font.size = 10.0;
        source.draw_text_utf8(Point{0.0, 10.0}, "kept", font, red);
        const std::shared_ptr<const DisplayChunk> recorded = finish(source);
        DisplayCommandList commands = (*recorded).commands();
        std::shared_ptr<DisplayChunk> chunk = make_library_shared<DisplayChunk>(
            1U, PaintPlane::control, Rect{0.0, 0.0, 200.0, 100.0}, std::move(commands), std::nullopt, false,
            std::nullopt, 0U, false, false);
        {
            PaintListWriter writer((*chunk).writable_paint_list(), PaintPlane::control);
            CoveragePayload kept{};
            kept.source = CoverageSource::kept_text;
            kept.command = 0U;
            PaintPlacement placed{};
            placed.map = PaintMap::translation(5.0, 0.0);
            require(writer.emit_coverage(placed, Rect{0.0, 0.0, 30.0, 12.0}, std::move(kept)), "kept text item");
            static_cast<void>(writer.finish());
        }
        std::shared_ptr<DisplayChunk> items = make_library_shared<DisplayChunk>(
            1U, PaintPlane::overlay, Rect{0.0, 0.0, 200.0, 100.0}, DisplayCommandList{}, std::nullopt, false,
            std::nullopt, 0U, false, false);
        {
            PaintListWriter writer((*items).writable_paint_list(), PaintPlane::overlay);
            require(writer.emit_fill(PaintPlacement{}, Rect{0.0, 0.0, 8.0, 8.0}, red), "a window item");
            static_cast<void>(writer.finish());
        }
        std::array<FrameBatchItem, 2U> batched{};
        batched[0].kind = FrameBatchItemKind::paint_item;
        batched[0].chunk = chunk.get();
        batched[0].paint_index = 0U;
        batched[0].local_clip = Rect{0.0, 0.0, 200.0, 100.0};
        batched[1].kind = FrameBatchItemKind::window_chunk;
        batched[1].chunk = items.get();
        FrameGenerateCounts counts{};
        FrameBatch batch{};
        batch.items = std::span<const FrameBatchItem>(batched.data(), batched.size());
        batch.generated = &counts;
        RecordingPainter target;
        static_cast<void>(target.draw_frame(batch));
        const std::shared_ptr<const DisplayChunk> drawn = finish(target);
        require(first_of(*drawn, DisplayOperation::draw_text_utf8) < first_of(*drawn, DisplayOperation::fill_rect) &&
                    first_of(*drawn, DisplayOperation::fill_rect) < (*drawn).commands().size(),
                "the kept text drawn by its command, then the window's item");
        require(counts.dropped == 0U, "nothing dropped");
    }
}

void test_snapshot_carries_the_list() {
    using K = PaintItemKind;
    const Color red{200, 0, 0, 255};
    RecordingPainter recorder;
    const std::shared_ptr<PartRaster> raster = PartRaster::create(DeviceExtent{4U, 4U}, DeviceScale{1.0});
    recorder.draw_part_raster(raster, Point{0.0, 0.0}, 1.0);
    const DirectPaintTarget target = recorder.direct_target();
    require((*target.writer).emit_fill(target.placement, Rect{10.0, 0.0, 4.0, 4.0}, red), "a direct fill");
    const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
    const DisplaySnapshotResult made = make_display_snapshot(*chunk, Size{20.0, 10.0}, DeviceScale{1.0});
    require(made.snapshot != nullptr, "a snapshot");
    const DisplayChunk& copied = (*made.snapshot).chunk();
    require(kinds_are(copied, {K::pixels, K::fill}), "its list copied with the direct item");
    const PaintList& list = copied.paint_list();
    require(list.pixels(list.item(0U)).part_raster == copied.commands()[0].part_raster &&
                list.pixels(list.item(0U)).part_raster != (*chunk).commands()[0].part_raster,
                "a mapped raster is the snapshot's own copy");
    RecordingPainter baked;
    static_cast<void>(draw_display_snapshot(*made.snapshot, baked));
    const std::shared_ptr<const DisplayChunk> drawn = finish(baked);
    require(first_of(*drawn, DisplayOperation::fill_rect) < (*drawn).commands().size(),
            "the bake draws the direct item through the list");
}


// A painter that logs the calls an item reaches it by: a raster in place
// or stretched, a fill, a rounded fill.
class CallLogPainter final : public Painter {
public:
    void save() override {}
    void restore() override {}
    void translate(Point offset) override { translated = Point{translated.x + offset.x, translated.y + offset.y}; }
    void clip_rect(Rect) override {}
    void fill_rect(Rect, Color) override { ++fills; }
    void fill_rounded_rect(Rect, double, Color) override { ++rounded_fills; }
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    void draw_image(ImageId, Rect, double) override {}
    void draw_part_raster(const std::shared_ptr<const PartRaster>&, Point at, double) override {
        ++in_place;
        last_at = at;
    }
    void draw_part_raster_scaled(const std::shared_ptr<const PartRaster>&, Rect, double) override { ++stretched; }
    std::size_t fills{};
    std::size_t rounded_fills{};
    std::size_t in_place{};
    std::size_t stretched{};
    Point last_at{};
    Point translated{};
};

// A part raster keeps the call it was handed over as (in place or
// stretched), an item mapped from one call keeps that call and the state it
// was recorded in, and Painter::draw_frame's default draws such an item by
// that call (the join's fix: a painter that counts its calls sees the
// picture's calls, not the item's generated form).
void test_items_keep_their_call() {
    using K = PaintItemKind;
    const std::shared_ptr<PartRaster> raster = PartRaster::create(DeviceExtent{4U, 3U}, DeviceScale{1.0});
    require(raster != nullptr, "a raster");
    RecordingPainter recorder;
    recorder.draw_part_raster(raster, Point{3.0, 4.0}, 1.0);
    recorder.draw_part_raster_scaled(raster, Rect{10.0, 10.0, 8.0, 6.0}, 1.0);
    recorder.save();
    recorder.translate(Point{5.0, 6.0});
    recorder.clip_rect(Rect{0.0, 0.0, 50.0, 50.0});
    recorder.fill_rounded_rect(Rect{0.0, 0.0, 20.0, 10.0}, 3.0, Color{0, 0, 200, 255});
    recorder.restore();
    const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
    const PaintList& list = (*chunk).paint_list();
    require(list.size() >= 3U && list.item(0U).kind == K::pixels && list.item(1U).kind == K::pixels,
            "two rasters first");
    require(list.pixels(list.item(0U)).in_place && !list.pixels(list.item(1U)).in_place,
            "a raster drawn in place stays in place; a stretched one stretched");
    require(list.source_command(0U) == 0U && list.source_command(1U) == 1U, "each raster keeps its command");
    std::size_t shape = list.size();
    for (std::size_t index = 0U; index < list.size(); ++index) {
        if (list.item(index).kind == K::shape) shape = index;
    }
    require(shape < list.size(), "the rounded fill is a shape item");
    const PaintSourceCall* const call = list.source_call(shape);
    require(call != nullptr && (*call).offset == Point{5.0, 6.0} && (*call).clipped &&
                (*call).clip == Rect{0.0, 0.0, 50.0, 50.0},
            "the shape keeps its call with the translation and clip it was recorded under");

    std::vector<FrameBatchItem> items;
    for (std::size_t index = 0U; index < list.size(); ++index) {
        FrameBatchItem item{};
        item.kind = FrameBatchItemKind::paint_item;
        item.chunk = chunk.get();
        item.clip = Rect{0.0, 0.0, 200.0, 100.0};
        item.local_clip = item.clip;
        item.paint_index = static_cast<std::uint32_t>(index);
        items.push_back(item);
    }
    std::vector<std::uint8_t> stale(items.size(), 0U);
    FrameBatch batch{};
    batch.items = std::span<const FrameBatchItem>(items);
    batch.scale = 1.0;
    batch.stale = std::span<std::uint8_t>(stale);
    CallLogPainter painter;
    static_cast<void>(painter.Painter::draw_frame(batch));
    require(painter.in_place == 1U && painter.stretched == 1U && painter.last_at == Point{3.0, 4.0},
            "the default draws each raster by its own call");
    require(painter.rounded_fills == 1U && painter.fills == 0U, "and the rounded fill as the rounded fill it was");
}

// Several items from one call keep no call: the default cannot draw one of
// them by a call that draws them all.
void test_one_call_many_items_keeps_none() {
    PaintList list;
    PaintListWriter writer(list, PaintPlane::control);
    PaintSourceCall call{};
    call.command = 4U;
    writer.set_source_command(call);
    const std::shared_ptr<PartRaster> raster = PartRaster::create(DeviceExtent{2U, 2U}, DeviceScale{1.0});
    require(raster != nullptr, "a raster");
    PixelsPayload first{};
    first.part_raster = raster;
    first.destination = Rect{0.0, 0.0, 2.0, 2.0};
    PixelsPayload second = first;
    second.destination = Rect{4.0, 0.0, 2.0, 2.0};
    require(writer.emit_pixels(PaintPlacement{}, first, false) && writer.emit_pixels(PaintPlacement{}, second, false),
            "two items under one call");
    require(writer.end_source_command() == 2U, "both counted");
    require(list.source_call(0U) == nullptr && list.source_call(1U) == nullptr, "neither keeps the call");
    writer.set_source_command(call);
    PixelsPayload alone = first;
    require(writer.emit_pixels(PaintPlacement{}, alone, false), "one item under one call");
    require(writer.end_source_command() == 1U && list.source_command(2U) == 4U, "a single item keeps its call");
    require(writer.finish(), "closed");
}
} // namespace

// A chunk holding a direct item, drawn whole as a chunk item (a frame that
// keeps the walk: one taking the transaction), is drawn from its list: the
// direct fill reaches the painter between the two checkers' fills, which
// its commands alone would leave out. R1: the checkers are fills now, not
// legacy ranges replayed as fill_checker (that route removed on purpose).
void test_chunk_item_draws_direct_items() {
    const Color red{200, 0, 0, 255};
    RecordingPainter recorder(nullptr, DeviceScale{1.0});
    draw_checker(recorder, Rect{0.0, 0.0, 20.0, 20.0});
    const DirectPaintTarget target = recorder.direct_target();
    require(target.open(), "a side writer for the direct fill");
    require((*target.writer).emit_fill(target.placement, Rect{150.0, 80.0, 20.0, 10.0}, red), "a direct fill");
    draw_checker(recorder, Rect{20.0, 0.0, 20.0, 20.0});
    const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
    require(!(*chunk).paint_list().splices().empty(), "the direct fill is spliced among the commands");
    FrameBatchItem item{};
    item.kind = FrameBatchItemKind::chunk;
    item.chunk = chunk.get();
    item.clip = Rect{0.0, 0.0, 200.0, 100.0};
    item.local_clip = item.clip;
    const std::array<FrameBatchItem, 1> items{item};
    FrameBatch batch{};
    batch.items = std::span<const FrameBatchItem>(items.data(), items.size());
    FrameGenerateCounts counts{};
    batch.generated = &counts;
    RecordingPainter drawn(nullptr, DeviceScale{1.0});
    Painter& painter = drawn;
    static_cast<void>(painter.Painter::draw_frame(batch));
    const std::shared_ptr<const DisplayChunk> result = finish(drawn);
    std::size_t fills = 0U;
    std::size_t red_at = (*result).commands().size();
    std::size_t first_black = (*result).commands().size();
    std::size_t last_black = 0U;
    for (std::size_t index = 0U; index < (*result).commands().size(); ++index) {
        const DisplayCommand& command = (*result).commands()[index];
        if (command.operation != DisplayOperation::fill_rect) continue;
        ++fills;
        if (command.color == red) red_at = index;
        if (command.color == checker_first && first_black == (*result).commands().size()) first_black = index;
        if (command.color == checker_first) last_black = index;
    }
    require(fills == 28U, "both checkers' fills and the direct fill are drawn");
    require(first_black < red_at && red_at < last_black, "the direct fill between the two checkers");
    require(counts.dropped == 0U && counts.legacy_items == 0U, "nothing dropped, no range replayed");
}

int main() {
    test_pattern_takes_the_state();
    test_straight_through_kinds();
    test_pixels_and_coverage();
    test_drawing_kinds();
    test_shaped_clips();
    test_transform_groups();
    test_direct_target();
    test_chunk_item_draws_direct_items();
    test_generate_routes();
    test_snapshot_carries_the_list();
    test_items_keep_their_call();
    test_one_call_many_items_keeps_none();
    return 0;
}
