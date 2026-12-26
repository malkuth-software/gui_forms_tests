// The recorder's paint list (drawing plan, sub-plans 2, 4 and 7, and
// LEGACY_INVENTORY R1 stage 1): what RecordingPainter::finish writes into
// the chunk's list.
// - An empty recording writes no item; a pattern (a checker) is the fills
//   Painter's default draws it as, under the translation and clip in force
//   (R1: the checker's legacy range is gone on purpose).
// - Sub-plan 4: aligned fills, part rasters, baked materials and images
//   become fill and pixels items, in order; kept text is a glyphs item
//   carrying its command's cache; a box shadow is a shadow item (the
//   keeper keeps its blur).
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
//   and turned, kept text through its cache, items under a rectangle
//   clip), a coverage item with no mask is dropped, a window chunk of items
//   only; a snapshot carries the list
//   and its bake draws it.

#include "gui_forms/display/types/display_types.hpp"
#include "gui_forms/types/engine_types/engine_types.hpp"
#include "gui_forms/live_surface/surface/live_surface.hpp"
#include "gui_forms/live_surface/types/live_surface_types.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_marks/paint_marks.hpp"
#include "gui_forms/types/paint_path/paint_path.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "src/core/display/chunk/display_chunk.hpp"
#include "src/core/display/paint_list/paint_list.hpp"
#include "src/core/display/paint_list/paint_list_recording.hpp"
#include "src/core/display/paint_list/paint_list_writer.hpp"
#include "gui_forms/types/part_raster/part_raster.hpp"
#include "src/core/display/recording_painter/recording_painter.hpp"
#include "src/core/display/frame_plan/generate_paint_item.hpp"
#include "src/core/display/paint_list/direct_emission.hpp"
#include "src/core/display/snapshot/display_snapshot.hpp"
#include "gui_forms/allocation/library_memory/library_memory.hpp"

#include <cmath>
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
        require(list.size() == 13U && all_fills(list, 0U, 13U) && list.closed() && list.dropped() == 0U,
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
            // The cells are anchored at the origin: the first checker is
            // 1 + 4 fills, the second (columns 15 to 17) 1 + 5, the fill
            // between them one: 12 (Painter::fill_checker's count; 11 was
            // miscounted).
            require(list.size() == 12U && all_fills(list, 0U, 12U),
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
        require(list.size() == 6U && all_fills(list, 0U, 6U),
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
    require(kinds_are(*chunk, {K::pixels, K::pixels, K::pixels, K::glyphs, K::shadow}),
            "rasters, images, kept text and shadows are items of their own");
    const PixelsPayload& part = list.pixels(list.item(0U));
    require(part.source == PixelSource::part_raster && part.part_raster == raster &&
                part.destination == Rect{3.0, 4.0, 4.0, 3.0} && part.command == 0U,
            "a part raster's pixels, from its command");
    require(!list.item(0U).replaces(), "a raster not recorded opaque blends");
    const PixelsPayload& image = list.pixels(list.item(1U));
    require(image.source == PixelSource::image && image.image == ImageId{7U} && image.opacity == 0.5,
            "an image's pixels");
    require(list.pixels(list.item(2U)).source_region == Rect{1.0, 1.0, 2.0, 2.0}, "an image region");
    // Kept text is glyphs carrying the command's cache, whose coverage
    // Generate's glyph kernel blends.
    const GlyphsPayload& text = list.glyphs(list.item(3U));
    require(text.retained != nullptr && text.origin == Point{10.0, 30.0} && text.text == "kept" &&
                list.source_command(3U) == 3U,
            "kept text as glyphs with its cache, drawn by its call");
    // A shadow is a shadow whatever its cache: the keeper keeps its blur
    // (none here: the recorder has no keeper).
    const ShadowPayload& shadow = list.shadow(list.item(4U));
    require(shadow.rect == Rect{20.0, 20.0, 30.0, 30.0} && shadow.blur == 6.0 && list.source_command(4U) == 4U,
            "a shadow as a shadow, drawn by its call");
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
        require(list.closed(), "no range, the list closed");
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
        require(list.size() == 28U && all_fills(list, 0U, 28U),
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
        require(!writer.emit_coverage(PaintPlacement{}, Rect{0.0, 0.0, 2.0, 2.0}, CoveragePayload{}),
                "a coverage item with no mask is dropped");
        require(list.size() == 1U, "only the mask is written");
        RecordingPainter target;
        require(generate_paint_item(target, list, list.item(0U), 1.0), "Generate draws a coverage mask");
        const std::shared_ptr<const DisplayChunk> drawn = finish(target);
        const std::size_t raster = first_of(*drawn, DisplayOperation::draw_part_raster_scaled);
        require(first_of(*drawn, DisplayOperation::clip_rect) < raster, "under the item's clip");
        require(raster < (*drawn).commands().size() && (*drawn).commands()[raster].part_raster &&
                    (*drawn).commands()[raster].rect == Rect{4.0, 4.0, 2.0, 2.0},
                "the mask in its colour over its rectangle");
        const std::span<const std::uint8_t> pixels =
            gui_forms::unchecked_view((*(*drawn).commands()[raster].part_raster).pixels());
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
        // A window chunk of items only, and kept text with no call behind
        // it drawn from its payload, through its cache.
        std::shared_ptr<DisplayChunk> chunk = make_library_shared<DisplayChunk>(
            1U, PaintPlane::control, Rect{0.0, 0.0, 200.0, 100.0}, DisplayCommandList{}, std::nullopt, false,
            std::nullopt, 0U, false, false);
        {
            PaintListWriter writer((*chunk).writable_paint_list(), PaintPlane::control);
            FontSpec font{};
            font.size = 10.0;
            GlyphsPayload kept{};
            kept.origin = Point{0.0, 10.0};
            kept.rect = Rect{0.0, 0.0, 30.0, 12.0};
            kept.text = "kept";
            kept.font = font;
            kept.color = red;
            kept.retained = make_library_shared<RetainedDrawCache>();
            PaintPlacement placed{};
            placed.map = PaintMap::translation(5.0, 0.0);
            require(writer.emit_glyphs(placed, Rect{0.0, 0.0, 30.0, 12.0}, std::move(kept)), "kept text item");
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
                "the kept text drawn from its payload, then the window's item");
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

// LEGACY_INVENTORY R1 stage 1: one case per mapping that replaced a legacy
// range, each recording the call and reading its items back.

// Paint groups: a begin_group and an end_group item around the group's
// mapped content, nested groups pairing in order, the payload the call's.
void test_paint_group_items() {
    using K = PaintItemKind;
    RecordingPainter recorder;
    PaintGroup outer{};
    outer.bounds = Rect{0.0, 0.0, 80.0, 60.0};
    outer.opacity = 0.5;
    recorder.begin_group(outer);
    recorder.fill_rect(Rect{0.0, 0.0, 10.0, 10.0}, Color{200, 0, 0, 255});
    PaintGroup inner{};
    inner.bounds = Rect{10.0, 10.0, 20.0, 20.0};
    inner.composite = PaintGroupComposite::copy;
    recorder.begin_group(inner);
    recorder.fill_rounded_rect(Rect{10.0, 10.0, 20.0, 20.0}, 4.0, Color{0, 0, 200, 255});
    recorder.end_group();
    recorder.end_group();
    const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
    const PaintList& list = (*chunk).paint_list();
    require(kinds_are(*chunk, {K::begin_group, K::fill, K::begin_group, K::shape, K::end_group, K::end_group}),
            "two groups' items around their content, in order");
    require(list.item(0U).partner == 5U && list.item(5U).partner == 0U && list.item(2U).partner == 4U &&
                list.item(4U).partner == 2U,
            "each begin names its end, the inner pair inside the outer");
    const GroupPayload& first = list.group(list.item(0U));
    require(first.bounds == Rect{0.0, 0.0, 80.0, 60.0} && first.opacity == 0.5 &&
                first.composite == PaintGroupComposite::source_over,
            "the outer group's bounds and opacity");
    require(list.item(0U).box == Rect{0.0, 0.0, 80.0, 60.0}, "its box is its bounds (no effect reaches past them)");
    const GroupPayload& second = list.group(list.item(2U));
    require(second.bounds == Rect{10.0, 10.0, 20.0, 20.0} && second.composite == PaintGroupComposite::copy,
            "the inner group's bounds and composite");
    require(list.shape(list.item(3U)).geometry.outline == PaintOutline::rounded_rect,
            "the content is mapped as outside a group");
    require(list.closed() && list.dropped() == 0U, "no range, the list closed");
}

// fill_rects and fill_rects_each: one item per rectangle in order, however
// many and whatever their alpha (the translucency rule and the 256 cap are
// gone: Painter's default draws one fill_rect per rectangle in order, and
// overlapping items land on different levels of the plan). An empty
// rectangle is skipped, as the painter skips it.
void test_rect_batches() {
    {
        RecordingPainter recorder;
        const Color glass{0, 0, 200, 128};
        const std::array<Rect, 4> overlapping{
            {{0.0, 0.0, 20.0, 20.0}, {10.0, 10.0, 20.0, 20.0}, {}, {20.0, 20.0, 20.0, 20.0}}};
        recorder.fill_rects(overlapping, glass);
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        const PaintList& list = (*chunk).paint_list();
        require(list.size() == 3U && all_fills(list, 0U, 3U) && fills_in(list, glass) == 3U,
                "three translucent overlapping rectangles are three fills, the empty one skipped");
        require(list.item(0U).box == overlapping[0] && list.item(1U).box == overlapping[1] &&
                    list.item(2U).box == overlapping[3],
                "in the batch's order");
        require(!list.item(0U).replaces() && !list.item(2U).replaces(), "translucent fills blend");
    }
    {
        RecordingPainter recorder;
        std::vector<Rect> bars;
        bars.reserve(300U);
        for (std::size_t index = 0U; index < 300U; ++index) {
            bars.push_back(Rect{static_cast<double>(index) * 2.0, 0.0, 1.0, 10.0});
        }
        recorder.fill_rects(bars, Color{10, 20, 30, 255});
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        const PaintList& list = (*chunk).paint_list();
        require(list.size() == 300U && all_fills(list, 0U, 300U),
                "a batch of 300 rectangles is 300 fills");
        require(list.item(299U).box == Rect{598.0, 0.0, 1.0, 10.0}, "the last one last");
    }
    {
        RecordingPainter recorder;
        const std::array<Rect, 2> cells{{{0.0, 0.0, 20.0, 20.0}, {10.0, 0.0, 20.0, 20.0}}};
        const std::array<Color, 2> colours{{{200, 0, 0, 128}, {0, 200, 0, 128}}};
        recorder.fill_rects_each(cells, colours);
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        const PaintList& list = (*chunk).paint_list();
        require(list.size() == 2U && all_fills(list, 0U, 2U),
                "two translucent cells in their own colours are two fills");
        require(list.fill(list.item(0U)).color == colours[0] && list.fill(list.item(1U)).color == colours[1],
                "each in its colour, in order");
    }
}

// fill_checker and fill_grid_pattern: the fills Painter's default draws
// them as (painter_marks.cpp), in its order.
void test_checker_and_grid() {
    {
        RecordingPainter recorder;
        draw_checker(recorder, Rect{0.0, 0.0, 8.0, 8.0});
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        const PaintList& list = (*chunk).paint_list();
        require(list.size() == 3U && all_fills(list, 0U, 3U),
                "an 8 by 8 checker of 4-unit cells is three fills");
        require(list.item(0U).box == Rect{0.0, 0.0, 8.0, 8.0} && list.fill(list.item(0U)).color == checker_first,
                "the whole rectangle in the first colour");
        require(list.item(1U).box == Rect{4.0, 0.0, 4.0, 4.0} && list.item(2U).box == Rect{0.0, 4.0, 4.0, 4.0} &&
                    fills_in(list, checker_second) == 2U,
                "then the second colour's cells, row by row");
    }
    {
        // A cell narrower than one unit: the average of the two colours over
        // the rectangle, as the default draws it.
        RecordingPainter recorder;
        CheckerPattern fine{};
        fine.cell = 0.5;
        fine.first = checker_first;
        fine.second = checker_second;
        recorder.fill_checker(Rect{0.0, 0.0, 8.0, 8.0}, fine);
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        const PaintList& list = (*chunk).paint_list();
        require(list.size() == 1U && list.item(0U).kind == PaintItemKind::fill &&
                    list.item(0U).box == Rect{0.0, 0.0, 8.0, 8.0} && list.fill(list.item(0U)).color != checker_first &&
                    list.fill(list.item(0U)).color != checker_second,
                "a checker too fine to draw is one fill of the average colour");
    }
    {
        // Lines 10 units apart through (5, 5), every second one major, 2
        // wide, over a 40 by 40 rectangle: columns and rows at 5, 15, 25 and
        // 35, minors (15, 35) first, columns then rows, then majors (5, 25).
        RecordingPainter recorder;
        GridPattern grid{};
        grid.origin = Point{5.0, 5.0};
        grid.spacing = 10.0;
        grid.major_every = 2U;
        grid.minor = Color{100, 100, 100, 255};
        grid.major = Color{20, 20, 20, 255};
        grid.line_width = 2.0;
        recorder.fill_grid_pattern(Rect{0.0, 0.0, 40.0, 40.0}, grid);
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        const PaintList& list = (*chunk).paint_list();
        require(list.size() == 8U && all_fills(list, 0U, 8U), "eight grid lines are eight fills");
        const std::array<Rect, 8> expected{{{14.0, 0.0, 2.0, 40.0},
                                            {34.0, 0.0, 2.0, 40.0},
                                            {0.0, 14.0, 40.0, 2.0},
                                            {0.0, 34.0, 40.0, 2.0},
                                            {4.0, 0.0, 2.0, 40.0},
                                            {24.0, 0.0, 2.0, 40.0},
                                            {0.0, 4.0, 40.0, 2.0},
                                            {0.0, 24.0, 40.0, 2.0}}};
        bool in_order = true;
        for (std::size_t index = 0U; index < expected.size(); ++index) {
            const Color colour = index < 4U ? grid.minor : grid.major;
            if (list.item(index).box != expected[index] || list.fill(list.item(index)).color != colour) {
                in_order = false;
            }
        }
        require(in_order, "minor lines first, columns then rows, then the major lines");
    }
    {
        // Lines on the rectangle's edges are cut to it: the default draws
        // them under clip_rect(rect).
        RecordingPainter recorder;
        GridPattern grid{};
        grid.origin = Point{0.0, 0.0};
        grid.spacing = 20.0;
        grid.major_every = 1U;
        grid.minor = Color{100, 100, 100, 255};
        grid.major = Color{20, 20, 20, 255};
        grid.line_width = 2.0;
        recorder.fill_grid_pattern(Rect{0.0, 0.0, 40.0, 40.0}, grid);
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        const PaintList& list = (*chunk).paint_list();
        require(list.size() == 6U && all_fills(list, 0U, 6U) && fills_in(list, grid.major) == 6U,
                "every line major: three columns and three rows");
        require(list.item(0U).box == Rect{0.0, 0.0, 1.0, 40.0} && list.item(1U).box == Rect{19.0, 0.0, 2.0, 40.0} &&
                    list.item(2U).box == Rect{39.0, 0.0, 1.0, 40.0},
                "the edge columns cut to the rectangle");
    }
}

// fill_band: one filled path along `upper` and back along `lower`, closed,
// non-zero; stroke_segments: one stroked path of one contour per segment
// (as SkiaRaster draws them, so caps and dashes restart per segment).
void test_band_and_segments() {
    {
        RecordingPainter recorder;
        const std::array<Point, 3> upper{{{0.0, 10.0}, {10.0, 5.0}, {20.0, 8.0}}};
        const std::array<Point, 3> lower{{{0.0, 20.0}, {10.0, 20.0}, {20.0, 20.0}}};
        const Color colour{0, 120, 200, 160};
        recorder.fill_band(upper, lower, colour);
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        const PaintList& list = (*chunk).paint_list();
        require(list.size() == 1U && list.item(0U).kind == PaintItemKind::shape,
                "a band is one shape");
        const ShapePayload& band = list.shape(list.item(0U));
        const std::vector<PaintPathVerb> verbs{PaintPathVerb::move_to, PaintPathVerb::line_to, PaintPathVerb::line_to,
                                               PaintPathVerb::line_to, PaintPathVerb::line_to, PaintPathVerb::line_to,
                                               PaintPathVerb::close};
        const std::vector<Point> points{upper[0], upper[1], upper[2], lower[2], lower[1], lower[0]};
        require(band.geometry.outline == PaintOutline::path && !band.stroked && band.color == colour &&
                    band.geometry.fill_rule == PolygonFillRule::nonzero,
                "a filled non-zero path in the band's colour");
        require(band.geometry.verbs == verbs && band.geometry.points == points,
                "along the upper line, back along the lower, closed");
    }
    {
        RecordingPainter recorder;
        const std::array<PaintSegment, 3> segments{
            {{{0.0, 0.0}, {10.0, 0.0}}, {{0.0, 5.0}, {10.0, 5.0}}, {{0.0, 10.0}, {10.0, 10.0}}}};
        StrokeStyle style{};
        style.color = Color{30, 30, 30, 255};
        style.width = 2.0;
        style.cap = StrokeCap::round;
        recorder.stroke_segments(segments, style);
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        const PaintList& list = (*chunk).paint_list();
        require(list.size() == 1U && list.item(0U).kind == PaintItemKind::shape,
                "segments are one shape");
        const ShapePayload& stroked = list.shape(list.item(0U));
        const std::vector<PaintPathVerb> verbs{PaintPathVerb::move_to, PaintPathVerb::line_to, PaintPathVerb::move_to,
                                               PaintPathVerb::line_to, PaintPathVerb::move_to, PaintPathVerb::line_to};
        const std::vector<Point> points{segments[0].from, segments[0].to, segments[1].from,
                                        segments[1].to,   segments[2].from, segments[2].to};
        require(stroked.geometry.outline == PaintOutline::path && stroked.stroked &&
                    stroked.stroke.width == 2.0 && stroked.stroke.cap == StrokeCap::round &&
                    stroked.stroke.color == style.color,
                "a stroked path with the style's stroke");
        require(stroked.geometry.verbs == verbs && stroked.geometry.points == points, "one contour per segment");
    }
}

// The shapes of `list` that are filled (or stroked) with `outline`.
std::size_t shapes_of(const PaintList& list, PaintOutline outline, bool stroked) {
    std::size_t found = 0U;
    for (const PaintItem& item : list.items()) {
        if (item.kind != PaintItemKind::shape) continue;
        const ShapePayload& shape = list.shape(item);
        if (shape.geometry.outline == outline && shape.stroked == stroked) ++found;
    }
    return found;
}

// draw_markers: per marker a fill shape and an edge stroke (a circle its
// oval as a path of four quarter arcs, as the raster's marker path is
// built, the other filled shapes marker_outline's path), and the stroked
// markers marker_lines' lines.
void test_markers() {
    {
        RecordingPainter recorder;
        const std::array<Point, 2> centres{{{10.0, 10.0}, {30.0, 10.0}}};
        MarkerStyle style{};
        style.shape = MarkerShape::circle;
        style.size = 6.0;
        style.fill = Color{200, 0, 0, 255};
        style.edge = Color{0, 0, 0, 255};
        style.edge_width = 1.0;
        recorder.draw_markers(centres, style);
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        const PaintList& list = (*chunk).paint_list();
        require(list.size() == 4U && list.count_of(PaintItemKind::shape) == 4U,
                "two circles with fill and edge are four shapes");
        require(shapes_of(list, PaintOutline::path, false) == 2U && shapes_of(list, PaintOutline::path, true) == 2U,
                "a filled and a stroked oval path each");
        const std::vector<PaintPathVerb> oval{PaintPathVerb::arc_to, PaintPathVerb::arc_to, PaintPathVerb::arc_to,
                                              PaintPathVerb::arc_to, PaintPathVerb::close};
        bool placed = false;
        for (const PaintItem& item : list.items()) {
            const ShapePayload& shape = list.shape(item);
            if (shape.stroked) continue;
            // Each quarter arc is its centre, its radii and its start and
            // sweep in degrees.
            const bool centred = shape.geometry.points.size() == 12U &&
                                 shape.geometry.points[0] == Point{30.0, 10.0} &&
                                 shape.geometry.points[1] == Point{3.0, 3.0} &&
                                 shape.geometry.points[2] == Point{0.0, 90.0};
            if (centred && shape.geometry.verbs == oval && shape.color == style.fill) placed = true;
        }
        require(placed, "the second circle's fill is its oval about its point, of half its size's radius");
    }
    {
        RecordingPainter recorder;
        const std::array<Point, 1> centre{{{20.0, 20.0}}};
        MarkerStyle style{};
        style.shape = MarkerShape::square;
        style.size = 6.0;
        style.fill = Color{0, 0, 200, 255};
        // No edge: a transparent one (Color{} is opaque black).
        style.edge = Color{0, 0, 0, 0};
        recorder.draw_markers(centre, style);
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        const PaintList& list = (*chunk).paint_list();
        std::array<Point, maximum_marker_vertices> outline{};
        const std::size_t count = marker_outline(MarkerShape::square, centre[0], 6.0, outline);
        require(list.size() == 1U && shapes_of(list, PaintOutline::path, false) == 1U,
                "a square with no edge is one filled path");
        const PaintGeometry& geometry = list.shape(list.item(0U)).geometry;
        require(geometry.points.size() == count && geometry.points.front() == outline[0] &&
                    geometry.verbs.back() == PaintPathVerb::close,
                "marker_outline's vertices, closed");
    }
    {
        RecordingPainter recorder;
        const std::array<Point, 1> centre{{{20.0, 20.0}}};
        MarkerStyle style{};
        style.shape = MarkerShape::cross;
        style.size = 8.0;
        style.edge = Color{0, 0, 0, 255};
        style.edge_width = 2.0;
        recorder.draw_markers(centre, style);
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        const PaintList& list = (*chunk).paint_list();
        std::array<PaintSegment, maximum_marker_lines> lines{};
        const std::size_t count = marker_lines(MarkerShape::cross, centre[0], 8.0, lines);
        require(count > 0U && list.size() == 1U && shapes_of(list, PaintOutline::path, true) == 1U,
                "a cross is one stroked path of its lines");
        const ShapePayload& path = list.shape(list.item(0U));
        bool joined = path.geometry.verbs.size() == count * 2U && path.geometry.points.size() == count * 2U;
        for (std::size_t at = 0U; joined && at < count; ++at) {
            joined = path.geometry.verbs[at * 2U] == PaintPathVerb::move_to &&
                     path.geometry.verbs[at * 2U + 1U] == PaintPathVerb::line_to &&
                     path.geometry.points[at * 2U] == lines[at].from &&
                     path.geometry.points[at * 2U + 1U] == lines[at].to;
        }
        require(joined && path.stroke.width == 2.0 && path.color == style.edge,
                "marker_lines' lines, each a move and a line, at the edge width and colour");
    }
}

// An invalid clip path clips everything away until its restore, as the
// painter's does: an empty clip, and nothing under it shows.
void test_invalid_clip_path() {
    RecordingPainter recorder;
    const std::array<PaintPathVerb, 1> verbs{{PaintPathVerb::move_to}};
    const PaintPathView invalid{std::span<const PaintPathVerb>(verbs.data(), verbs.size()), std::span<const Point>()};
    require(!valid_paint_path(invalid), "a move with no point is not a path");
    recorder.save();
    recorder.clip_path(invalid, PolygonFillRule::nonzero);
    recorder.fill_rect(Rect{0.0, 0.0, 10.0, 10.0}, Color{200, 0, 0, 255});
    recorder.fill_rounded_rect(Rect{0.0, 0.0, 10.0, 10.0}, 2.0, Color{200, 0, 0, 255});
    recorder.restore();
    recorder.fill_rect(Rect{20.0, 0.0, 10.0, 10.0}, Color{0, 200, 0, 255});
    const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
    const PaintList& list = (*chunk).paint_list();
    require(!list.empty(), "no range for an invalid clip");
    const PaintItem& last = list.item(list.size() - 1U);
    require(last.kind == PaintItemKind::fill && last.box == Rect{20.0, 0.0, 10.0, 10.0},
            "the fill after the restore is drawn whole");
    bool hidden = true;
    for (std::size_t index = 0U; index + 1U < list.size(); ++index) {
        if (!list.item(index).box.empty()) hidden = false;
    }
    require(hidden, "everything under the invalid clip has an empty box");
}

// Degenerate calls (a polygon or polyline of one point, an invalid path)
// draw nothing in the painter: no item, each counted in the write's
// RecordedListCounts::dropped_calls (the writer's own PaintList::dropped
// counts only items it refused, so it stays zero).
void test_degenerate_calls_are_dropped() {
    RecordingPainter recorder;
    const std::array<Point, 1> one{{{1.0, 1.0}}};
    const std::array<PaintPathVerb, 1> verbs{{PaintPathVerb::move_to}};
    const PaintPathView invalid{std::span<const PaintPathVerb>(verbs.data(), verbs.size()), std::span<const Point>()};
    StrokeStyle stroke{};
    stroke.color = Color{0, 0, 0, 255};
    recorder.fill_polygon(one, Color{0, 0, 0, 255}, PolygonFillRule::nonzero);
    recorder.stroke_polyline(one, stroke);
    recorder.fill_path(invalid, Color{0, 0, 0, 255}, PolygonFillRule::nonzero);
    recorder.stroke_path(invalid, stroke);
    recorder.fill_rect(Rect{0.0, 0.0, 10.0, 10.0}, Color{0, 0, 0, 255});
    const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
    const PaintList& list = (*chunk).paint_list();
    require(kinds_are(*chunk, {PaintItemKind::fill}), "only the fill is an item");
    require(list.dropped() == 0U, "no item was refused by the writer");
    require(list.dropped_calls() == 4U, "the recorder noted the four calls left out on the list");
    PaintList again;
    RecordingPainter measurer;
    const RecordedListCounts counts = write_recorded_paint_list((*chunk).commands(), PaintPlane::control,
                                                                Rect{0.0, 0.0, 200.0, 100.0}, 1.0, measurer, again);
    require(counts.dropped_calls == 4U && again.size() == 1U, "the four degenerate calls are counted as dropped");
}

// draw_live_surface: a live placeholder (emit_live) with the surface, its
// destination and opacity; never solid, replacing or covering when written.
void test_live_placeholder() {
    LiveSurfaceDescription description{};
    description.width = 32U;
    description.height = 32U;
    description.pixel_format = LiveSurfacePixelFormat::bgra32_premultiplied_srgb;
    description.opaque = true;
    const std::shared_ptr<LiveSurface> surface = LiveSurface::create(description);
    require(surface != nullptr, "a live surface");
    RecordingPainter recorder;
    recorder.draw_live_surface(surface, Rect{10.0, 10.0, 32.0, 32.0}, 0.75);
    const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
    const PaintList& list = (*chunk).paint_list();
    require(kinds_are(*chunk, {PaintItemKind::live}), "a live surface is a live placeholder");
    const LivePayload& live = list.live(list.item(0U));
    require(live.surface == surface && live.destination == Rect{10.0, 10.0, 32.0, 32.0} && live.opacity == 0.75,
            "with its surface, destination and opacity");
    require(!list.item(0U).replaces() && !list.item(0U).has_covers(), "its cover is asked at Gather, not written");
}

// Elliptical radial gradients, plain, spread and focal: gradient items with
// both radii (GradientPayload::radii).
void test_elliptical_gradients() {
    RecordingPainter recorder;
    const std::array<GradientStop, 2> stops{{{0.0, Color{255, 255, 255, 255}}, {1.0, Color{0, 0, 0, 255}}}};
    recorder.fill_radial_gradient_spread(Rect{0.0, 0.0, 40.0, 20.0}, Point{20.0, 10.0}, Size{8.0, 4.0}, stops,
                                         GradientSpreadMode::reflect);
    recorder.fill_focal_radial_gradient(Rect{0.0, 0.0, 40.0, 20.0}, Point{20.0, 10.0}, Size{20.0, 10.0},
                                        Point{24.0, 10.0}, stops, GradientSpreadMode::pad);
    const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
    const PaintList& list = (*chunk).paint_list();
    require(kinds_are(*chunk, {PaintItemKind::gradient, PaintItemKind::gradient}), "two gradient items");
    const GradientPayload& spread = list.gradient(list.item(0U));
    require(spread.gradient == PaintGradientKind::radial && spread.radii == Size{8.0, 4.0} &&
                spread.spread == GradientSpreadMode::reflect && spread.start == Point{20.0, 10.0},
            "a spread radial gradient keeps its radii and spread");
    const GradientPayload& focal = list.gradient(list.item(1U));
    require(focal.gradient == PaintGradientKind::focal && focal.radii == Size{20.0, 10.0} &&
                focal.start == Point{20.0, 10.0} && focal.end == Point{24.0, 10.0},
            "a focal gradient keeps its radii, centre and focus");
}

// fill_image_pattern and fill_hatch: tiled pixels (PixelsPayload::tiled),
// the image with its tile and source sizes, wrap and opacity, the hatch
// with its pattern (PixelSource::hatch).
void test_patterns_are_tiled_pixels() {
    RecordingPainter recorder;
    recorder.fill_image_pattern(ImageId{7U}, Size{16.0, 16.0}, Rect{0.0, 0.0, 64.0, 32.0}, Size{8.0, 8.0},
                                ImagePatternWrap::mirror, 0.5);
    HatchPattern hatch{};
    hatch.style = HatchStyle::diagonal_cross;
    hatch.cell = 8.0;
    hatch.fore = Color{0, 0, 0, 255};
    hatch.back = Color{240, 240, 240, 255};
    recorder.fill_hatch(Rect{0.0, 40.0, 64.0, 24.0}, hatch);
    const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
    const PaintList& list = (*chunk).paint_list();
    require(kinds_are(*chunk, {PaintItemKind::pixels, PaintItemKind::pixels}), "two pixels items");
    const PixelsPayload& image = list.pixels(list.item(0U));
    require(image.tiled && image.source == PixelSource::image && image.image == ImageId{7U} &&
                image.destination == Rect{0.0, 0.0, 64.0, 32.0},
            "an image pattern is tiled image pixels over its rectangle");
    require(image.tile_size == Size{8.0, 8.0} && image.source_pixel_size == Size{16.0, 16.0} &&
                image.wrap == ImagePatternWrap::mirror && image.opacity == 0.5,
            "with its tile size, source size, wrap and opacity");
    require(!list.item(0U).replaces(), "a pattern at half opacity blends");
    const PixelsPayload& hatched = list.pixels(list.item(1U));
    require(hatched.tiled && hatched.source == PixelSource::hatch && hatched.hatch == hatch &&
                hatched.destination == Rect{0.0, 40.0, 64.0, 24.0},
            "a hatch is tiled hatch pixels with its pattern");
}

// A window chunk that has commands and a list (a window piece the window
// recorded, its list written by the recorder) is drawn from its list: no
// window-chunk command is replayed.
void test_window_chunk_from_its_list() {
    const Color red{200, 0, 0, 255};
    RecordingPainter source;
    source.fill_rect(Rect{0.0, 0.0, 8.0, 8.0}, red);
    const std::shared_ptr<const DisplayChunk> chunk =
        source.finish(1U, PaintPlane::backplane, Rect{0.0, 0.0, 200.0, 100.0});
    require(!(*chunk).commands().empty() && kinds_are(*chunk, {PaintItemKind::fill}), "commands and a list");
    std::array<FrameBatchItem, 1U> batched{};
    batched[0].kind = FrameBatchItemKind::window_chunk;
    batched[0].chunk = chunk.get();
    FrameGenerateCounts counts{};
    FrameBatch batch{};
    batch.items = std::span<const FrameBatchItem>(batched.data(), batched.size());
    batch.generated = &counts;
    RecordingPainter target;
    static_cast<void>(target.draw_frame(batch));
    const std::shared_ptr<const DisplayChunk> drawn = finish(target);
    require(first_of(*drawn, DisplayOperation::fill_rect) < (*drawn).commands().size(), "the fill is drawn");
    require(counts.window_chunk_commands == 0U && counts.legacy_items == 0U && counts.dropped == 0U,
            "from its list: no window-chunk command replayed");
}

// Whether `found` lies within 1e-6 of `expected` on both axes.
bool near_point(Point found, Point expected) {
    return std::fabs(found.x - expected.x) <= 1.0e-6 && std::fabs(found.y - expected.y) <= 1.0e-6;
}

// The marks of the first clip_path `chunk` recorded, or null.
const DisplayMarks* first_clip_path(const DisplayChunk& chunk) {
    const std::size_t at = first_of(chunk, DisplayOperation::clip_path);
    if (at >= chunk.commands().size()) return nullptr;
    return chunk.commands()[at].marks.get();
}

// A clip shape of `geometry` placed by `map` at picture scale 1, drawn by
// Generate's default (its begin and its end) into a recorder.
std::shared_ptr<const DisplayChunk> generate_clip_shape(PaintGeometry geometry, const PaintMap& map) {
    PaintList list;
    PaintListWriter writer(list, PaintPlane::control);
    PaintPlacement placement{};
    placement.map = map;
    ClipShapePayload clip{};
    clip.geometry = std::move(geometry);
    require(writer.begin_clip_shape(placement, std::move(clip)) && writer.end_clip_shape() && writer.finish(),
            "a clip shape item and its end");
    RecordingPainter target;
    require(generate_paint_item(target, list, list.item(0U), 1.0), "Generate opens the clip shape");
    require(generate_paint_item(target, list, list.item(1U), 1.0), "and closes it");
    return finish(target);
}

// Generate takes a clip path's arcs to cubics in the path's own coordinates
// before mapping (claude/legacy-r1-b, 35e08b3a2): a full-circle arc_to of
// centre (10, 10), radii (10, 10), angles 0 to 360, under x' = 2x + 5,
// y' = y, clips to the ellipse of centre (25, 10) and radii (20, 10): a
// move to its start and four quarter cubics with the control length
// 4/3 tan(pi / 8) = 0.5522847..., closed. After a move_to the arc joins
// from the current point by a line to its start. A rounded rectangle under
// a scale that differs across and down clips by its mapped outline, so its
// corners are elliptical.
void test_clip_path_arcs_under_a_map() {
    const PaintMap stretch{2.0, 0.0, 0.0, 1.0, 5.0, 0.0};
    const std::array<Point, 13> ellipse{{{45.0, 10.0},
                                         {45.0, 15.5228475},
                                         {36.0456950, 20.0},
                                         {25.0, 20.0},
                                         {13.9543050, 20.0},
                                         {5.0, 15.5228475},
                                         {5.0, 10.0},
                                         {5.0, 4.4771525},
                                         {13.9543050, 0.0},
                                         {25.0, 0.0},
                                         {36.0456950, 0.0},
                                         {45.0, 4.4771525},
                                         {45.0, 10.0}}};
    {
        PaintGeometry geometry{};
        geometry.outline = PaintOutline::path;
        geometry.rect = Rect{0.0, 0.0, 20.0, 20.0};
        geometry.verbs = {PaintPathVerb::arc_to, PaintPathVerb::close};
        geometry.points = {Point{10.0, 10.0}, Point{10.0, 10.0}, Point{0.0, 360.0}};
        const std::shared_ptr<const DisplayChunk> drawn = generate_clip_shape(std::move(geometry), stretch);
        const DisplayMarks* const marks = first_clip_path(*drawn);
        require(marks != nullptr, "the arc clips by clip_path");
        const std::vector<PaintPathVerb> verbs{PaintPathVerb::move_to, PaintPathVerb::cubic_to,
                                               PaintPathVerb::cubic_to, PaintPathVerb::cubic_to,
                                               PaintPathVerb::cubic_to, PaintPathVerb::close};
        require((*marks).fill_rule == PolygonFillRule::nonzero && (*marks).path_verbs == verbs,
                "non-zero, a move and four cubics, closed");
        bool on_ellipse = (*marks).points.size() == ellipse.size();
        for (std::size_t index = 0U; on_ellipse && index < ellipse.size(); ++index) {
            if (!near_point((*marks).points[index], ellipse[index])) on_ellipse = false;
        }
        require(on_ellipse, "the mapped cubics of the ellipse of centre (25, 10) and radii (20, 10)");
    }
    {
        PaintGeometry geometry{};
        geometry.outline = PaintOutline::path;
        geometry.rect = Rect{0.0, 0.0, 20.0, 20.0};
        geometry.verbs = {PaintPathVerb::move_to, PaintPathVerb::arc_to, PaintPathVerb::close};
        geometry.points = {Point{20.0, 10.0}, Point{10.0, 10.0}, Point{10.0, 10.0}, Point{0.0, 360.0}};
        const std::shared_ptr<const DisplayChunk> drawn = generate_clip_shape(std::move(geometry), stretch);
        const DisplayMarks* const marks = first_clip_path(*drawn);
        require(marks != nullptr, "the moved arc clips by clip_path");
        const std::vector<PaintPathVerb> verbs{PaintPathVerb::move_to,  PaintPathVerb::line_to,
                                               PaintPathVerb::cubic_to, PaintPathVerb::cubic_to,
                                               PaintPathVerb::cubic_to, PaintPathVerb::cubic_to,
                                               PaintPathVerb::close};
        require((*marks).path_verbs == verbs, "after a move_to the arc's first verb is a line_to");
        bool on_ellipse = (*marks).points.size() == ellipse.size() + 1U &&
                          near_point((*marks).points[0], Point{45.0, 10.0});
        for (std::size_t index = 0U; on_ellipse && index < ellipse.size(); ++index) {
            if (!near_point((*marks).points[index + 1U], ellipse[index])) on_ellipse = false;
        }
        require(on_ellipse, "the line to the arc's start, then the same ellipse");
    }
    {
        // A 20 by 20 rectangle rounded by 5 under x' = 2x: its top-right
        // corner runs from (30, 0) to (40, 5), 10 across and 5 down.
        PaintGeometry geometry{};
        geometry.outline = PaintOutline::rounded_rect;
        geometry.rect = Rect{0.0, 0.0, 20.0, 20.0};
        geometry.radii = PaintCornerRadii{5.0, 5.0, 5.0, 5.0};
        const std::shared_ptr<const DisplayChunk> drawn =
            generate_clip_shape(std::move(geometry), PaintMap{2.0, 0.0, 0.0, 1.0, 0.0, 0.0});
        require(first_of(*drawn, DisplayOperation::clip_rounded_rect_corners) == (*drawn).commands().size(),
                "not clipped as a rounded rectangle with circular corners");
        const DisplayMarks* const marks = first_clip_path(*drawn);
        require(marks != nullptr && (*marks).path_verbs.size() > 2U && (*marks).points.size() > 4U,
                "clipped by its mapped outline");
        require((*marks).path_verbs[0] == PaintPathVerb::move_to && (*marks).path_verbs[2] == PaintPathVerb::cubic_to &&
                    near_point((*marks).points[0], Point{10.0, 0.0}) &&
                    near_point((*marks).points[1], Point{30.0, 0.0}) &&
                    near_point((*marks).points[4], Point{40.0, 5.0}),
                "the top-right corner a quarter ellipse 10 across and 5 down");
    }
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
    // R1 stage 3: no range is left to replay; FrameGenerateCounts'
    // legacy counters stay public and read zero.
    require(counts.dropped == 0U && counts.legacy_items == 0U && counts.legacy_commands == 0U,
            "nothing dropped, no range replayed");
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
    test_paint_group_items();
    test_rect_batches();
    test_checker_and_grid();
    test_band_and_segments();
    test_markers();
    test_invalid_clip_path();
    test_degenerate_calls_are_dropped();
    test_live_placeholder();
    test_elliptical_gradients();
    test_patterns_are_tiled_pixels();
    test_window_chunk_from_its_list();
    test_clip_path_arcs_under_a_map();
    return 0;
}
