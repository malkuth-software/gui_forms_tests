// The recorder's paint list (drawing plan, sub-plans 2, 4 and 7): what
// RecordingPainter::finish writes into the chunk's list.
// - Sub-plan 2: a picture's commands are covered by legacy items in order,
//   with its extent (in its device space) and the state at their first
//   command; an empty recording writes none.
// - Sub-plan 4: aligned fills, part rasters, baked materials, images, kept
//   text and kept shadows become fill, pixels and coverage items; the legacy
//   item splits around each, so order is kept; anything inside a paint
//   group stays legacy; an unfolded range never restores below the depth
//   it starts at.
// - Sub-plan 7: shapes, gradients, shadows and glyphs become items of their
//   own; a shaped clip becomes begin_clip_shape and end_clip_shape items
//   with coverage built at write, a nested clip's multiplied by its
//   enclosing one's; a transform group's content carries its map, its
//   bounds a clip (a clip shape under a turn); a transform holding a call
//   with no kind, and a paint group, stay whole in a legacy range.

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

#include <cstdint>
#include <cstdlib>
#include <array>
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

// Every command of `chunk` lies in exactly one legacy item, or is a state
// call, a scope delimiter or an item's call; ranges never overlap and keep
// the commands' order.
bool legacy_ranges_ordered(const DisplayChunk& chunk) {
    const PaintList& list = chunk.paint_list();
    std::uint32_t next = 0U;
    for (const PaintItem& item : list.items()) {
        if (item.kind != PaintItemKind::legacy) continue;
        const LegacyPayload& legacy = list.legacy(item);
        if (legacy.first < next || legacy.end < legacy.first || legacy.end > chunk.commands().size()) return false;
        next = legacy.end;
    }
    return true;
}

// `rect` times `scale`.
Rect scaled(Rect rect, double scale) {
    return Rect{rect.x * scale, rect.y * scale, rect.width * scale, rect.height * scale};
}

// A drawing no sub-plan maps (a pattern has no kind): it stays legacy.
void draw_checker(RecordingPainter& recorder, Rect rect) {
    CheckerPattern pattern{};
    pattern.cell = 4.0;
    pattern.first = Color{0, 0, 0, 255};
    pattern.second = Color{255, 255, 255, 255};
    recorder.fill_checker(rect, pattern);
}

void test_one_legacy_item_per_picture() {
    {
        RecordingPainter recorder;
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        require((*chunk).paint_list().empty() && (*chunk).paint_list().closed(),
                "an empty recording writes no item");
    }
    for (const bool folded : {true, false}) {
        RecordingPainter recorder;
        recorder.set_folding(folded);
        recorder.save();
        recorder.translate(Point{5.0, 5.0});
        recorder.clip_rect(Rect{0.0, 0.0, 50.0, 50.0});
        draw_checker(recorder, Rect{0.0, 0.0, 20.0, 20.0});
        recorder.restore();
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        const PaintList& list = (*chunk).paint_list();
        require(list.size() == 1U && list.count_of(PaintItemKind::legacy) == 1U && list.closed() &&
                    list.dropped() == 0U,
                "one legacy item for the picture");
        const PaintItem& item = list.item(0U);
        const LegacyPayload& legacy = list.legacy(item);
        require(legacy.first == 0U && legacy.end == (*chunk).commands().size(), "it covers every command");
        require((*chunk).extent().has_value() && item.box == *(*chunk).extent(), "its box is the picture's extent");
        require(item.plane == PaintPlane::control && !item.replaces() && !item.has_covers(),
                "a legacy item blends");
        if (folded) {
            require(legacy.state_offset == Point{5.0, 5.0} && legacy.state_clipped &&
                        legacy.state_clip == Rect{5.0, 5.0, 50.0, 50.0},
                    "folded: the state at its first command, in the picture's coordinates");
        } else {
            require(legacy.state_offset == Point{} && !legacy.state_clipped,
                    "unfolded: the range starts from no state, its state calls inside it");
        }
        require(legacy_ranges_ordered(*chunk), "the range lies within the commands");
    }
    {
        RecordingPainter recorder(nullptr, DeviceScale{2.0});
        draw_checker(recorder, Rect{10.0, 10.0, 20.0, 20.0});
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        const PaintList& list = (*chunk).paint_list();
        require(list.size() == 1U && (*chunk).extent().has_value() &&
                    list.item(0U).box == scaled(*(*chunk).extent(), 2.0),
                "the box is in the picture's device space");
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

void test_straight_through_kinds_split_legacy() {
    const Color red{200, 0, 0, 255};
    using K = PaintItemKind;
    for (const bool folded : {true, false}) {
        {
            RecordingPainter recorder;
            recorder.set_folding(folded);
            draw_checker(recorder, Rect{0.0, 0.0, 10.0, 10.0});
            recorder.fill_rect(Rect{20.0, 20.0, 30.0, 10.0}, red);
            draw_checker(recorder, Rect{60.0, 0.0, 10.0, 10.0});
            const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
            const PaintList& list = (*chunk).paint_list();
            require(kinds_are(*chunk, {K::legacy, K::fill, K::legacy}), "an aligned fill splits the legacy item");
            require(list.legacy(list.item(0U)).first == 0U && list.legacy(list.item(0U)).end == 1U &&
                        list.legacy(list.item(2U)).first == 2U && list.legacy(list.item(2U)).end == 3U,
                    "the ranges before and after it, in order");
            const PaintItem& fill = list.item(1U);
            require(fill.box == Rect{20.0, 20.0, 30.0, 10.0} && fill.replaces() && fill.covers == fill.box &&
                        list.fill(fill).color == red,
                    "the fill replaces and covers its box");
            require(legacy_ranges_ordered(*chunk), "ranges in order");
        }
        {
            RecordingPainter recorder;
            recorder.set_folding(folded);
            draw_checker(recorder, Rect{0.0, 0.0, 10.0, 10.0});
            recorder.fill_rect(Rect{20.5, 20.0, 30.0, 10.0}, red);
            const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
            require(kinds_are(*chunk, {K::legacy, K::shape}) &&
                        (*chunk).paint_list().legacy((*chunk).paint_list().item(0U)).end == 1U,
                    "an unaligned fill is not a fill item (sub-plan 7 makes it a rect shape)");
        }
        {
            RecordingPainter recorder;
            recorder.set_folding(folded);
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
            recorder.set_folding(folded);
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
            require(kinds_are(*chunk, {K::legacy, K::begin_clip_shape, K::fill, K::end_clip_shape}),
                    "a paint group stays legacy; a shaped clip is an item around the fill it clips");
            const PaintItem& fill = (*chunk).paint_list().item(2U);
            require(fill.clip_shape == 1U && !fill.replaces(), "the fill lies under the clip and blends");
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
        recorder.set_folding(false);
        recorder.save();
        recorder.translate(Point{5.0, 5.0});
        draw_checker(recorder, Rect{0.0, 0.0, 10.0, 10.0});
        recorder.restore();
        recorder.fill_rect(Rect{0.0, 0.0, 4.0, 4.0}, red);
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        const PaintList& list = (*chunk).paint_list();
        require(kinds_are(*chunk, {K::legacy, K::fill}), "unfolded: a range, then the fill");
        const LegacyPayload& legacy = list.legacy(list.item(0U));
        require(legacy.first == 2U && legacy.end == 3U && legacy.state_offset == Point{5.0, 5.0},
                "unfolded: the range opens at its first drawing with the state there and ends before the "
                "restore below it");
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
    for (const bool folded : {true, false}) {
        RecordingPainter recorder;
        recorder.set_folding(folded);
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
        require(kinds_are(*chunk, {K::shape, K::shape, K::shape, K::shape, K::shape, K::shape, K::gradient,
                                   K::gradient, K::gradient, K::glyphs, K::legacy}),
                "shapes, gradients and glyphs are items; an elliptical radial gradient stays legacy");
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
        require(list.gradient(list.item(6U)).gradient == PaintGradientKind::linear &&
                    list.gradient(list.item(7U)).gradient == PaintGradientKind::radial &&
                    list.gradient(list.item(7U)).radius == 5.0 &&
                    list.gradient(list.item(8U)).gradient == PaintGradientKind::conic,
                "linear, radial and conic gradients");
        const GlyphsPayload& glyphs = list.glyphs(list.item(9U));
        require(glyphs.text == "up" && glyphs.orientation == TextOrientation::bottom_to_top &&
                    glyphs.origin == Point{10.0, 30.0},
                "turned text is glyphs");
        require(legacy_ranges_ordered(*chunk) && list.closed(), "ranges in order, the list closed");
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
    for (const bool folded : {true, false}) {
        RecordingPainter recorder;
        recorder.set_folding(folded);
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
        std::vector<PaintItemKind> found = kinds(*chunk);
        // The unfolded form's first save opens no range: nothing is drawn
        // before the clip.
        require(found == std::vector<PaintItemKind>({K::begin_clip_shape, K::begin_clip_shape, K::fill, K::legacy,
                                                     K::end_clip_shape, K::end_clip_shape}),
                "nested clips around a fill and a legacy range");
        const PaintItem& outer = list.item(0U);
        const PaintItem& inner = list.item(1U);
        require(inner.clip_shape == 0U && list.item(2U).clip_shape == 1U && list.item(3U).clip_shape == 1U &&
                    outer.partner == 5U && inner.partner == 4U,
                "each item names its innermost clip; each begin its end");
        const std::shared_ptr<const ClipShapeCoverage>& outer_coverage = list.clip_shape(outer).coverage;
        const std::shared_ptr<const ClipShapeCoverage>& inner_coverage = list.clip_shape(inner).coverage;
        require(outer_coverage != nullptr && inner_coverage != nullptr, "coverage built at write");
        require(coverage_at(*outer_coverage, 10, 10) == 256U && coverage_at(*outer_coverage, 0, 0) == 0U,
                "the outer clip covers its middle, not its rounded corner");
        require(coverage_at(*inner_coverage, 15, 10) == 256U && coverage_at(*inner_coverage, 25, 10) == 0U &&
                    coverage_at(*inner_coverage, 5, 10) == 0U,
                "the inner clip is multiplied by the outer");
        const LegacyPayload& legacy = list.legacy(list.item(3U));
        require((*chunk).commands()[legacy.first].operation == DisplayOperation::fill_checker &&
                    legacy.end == legacy.first + 1U,
                "the range holds only the checker, not the clips' calls");
    }
}

void test_transform_groups() {
    using K = PaintItemKind;
    const Color red{200, 0, 0, 255};
    for (const bool folded : {true, false}) {
        {
            RecordingPainter recorder;
            recorder.set_folding(folded);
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
            recorder.set_folding(folded);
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
            require(kinds_are(*chunk, {K::begin_clip_shape, K::shadow, K::glyphs, K::end_clip_shape}),
                    "under a turn: the bounds a clip shape, kept shadows and text drawn as shadow and glyphs");
            const PaintList& list = (*chunk).paint_list();
            require(!list.item(1U).map.axis_aligned() && list.clip_shape(list.item(0U)).coverage != nullptr,
                    "the items carry the turn; the clip's coverage is built");
        }
        {
            RecordingPainter recorder;
            recorder.set_folding(folded);
            PaintTransformGroup group{};
            group.bounds = Rect{0.0, 0.0, 20.0, 20.0};
            group.transform.xx = 2.0;
            group.transform.yy = 2.0;
            recorder.begin_transform(group);
            recorder.fill_rect(Rect{0.0, 0.0, 10.0, 10.0}, red);
            draw_checker(recorder, Rect{0.0, 0.0, 10.0, 10.0});
            recorder.end_transform();
            const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
            require(kinds_are(*chunk, {K::legacy}), "a transform holding a call with no kind stays legacy whole");
        }
    }
}

} // namespace

int main() {
    test_one_legacy_item_per_picture();
    test_straight_through_kinds_split_legacy();
    test_pixels_and_coverage();
    test_drawing_kinds();
    test_shaped_clips();
    test_transform_groups();
    return 0;
}
