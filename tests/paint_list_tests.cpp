// The item, the list and the writer (drawing plan, sub-plan 1): every kind
// written through the writer reads back with its box, flags and payload.
// - Straight through: a solid aligned fill replaces and covers its pixel-
//   aligned box; a translucent one does neither; pixels replace only when
//   solid at full opacity; coverage never replaces.
// - Drawing: shape, gradient, shadow and glyphs read back with their
//   payloads and blend; a gradient carries its ramp, sampled when written;
//   stops that are not valid sample no ramp.
// - Structure: a group's box includes its effect's reach; begin and end
//   name each other; an item under a shaped clip names it and does not
//   replace; an end with no begin is dropped; finish closes what is open.
// - Bad geometry is dropped and counted; clear keeps nothing.
// - Fills merged as written: rows of one colour with the same edges, and
//   spans side by side, become one item (a polygon filled row by row, with
//   its two edge pixels between the rows, keeps one item per column of the
//   same colour); a fill is not merged past an item that shares its pixels,
//   past a scope, into another colour or across a gap, nor into a copy.

#include "src/core/display/chunk/display_chunk.hpp"
#include "src/core/display/paint_list/paint_list.hpp"
#include "src/core/display/paint_list/paint_list_writer.hpp"

#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace gui_forms;
using namespace gui_forms::detail;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_paint_list_tests: " << message << '\n';
    std::exit(1);
}

PaintPlacement at(double x, double y) {
    PaintPlacement placement{};
    placement.map = PaintMap::translation(x, y);
    return placement;
}

void test_straight_through() {
    PaintList list;
    PaintListWriter writer(list, PaintPlane::control);
    require(writer.emit_fill(at(10.0, 20.0), Rect{0.0, 0.0, 30.0, 40.0}, Color{1, 2, 3, 255}), "a fill is written");
    require(writer.emit_fill(at(0.0, 0.0), Rect{0.5, 0.5, 10.0, 10.0}, Color{1, 2, 3, 128}), "a translucent fill");
    PixelsPayload pixels{};
    pixels.source = PixelSource::image;
    pixels.destination = Rect{0.0, 0.0, 8.0, 8.0};
    pixels.opacity = 1.0;
    require(writer.emit_pixels(at(4.0, 4.0), pixels, true), "solid pixels");
    pixels.opacity = 0.5;
    require(writer.emit_pixels(at(4.0, 4.0), pixels, true), "half-opaque pixels");
    CoveragePayload coverage{};
    coverage.origin = Point{1.0, 1.0};
    coverage.color = Color{9, 9, 9, 255};
    // A coverage item is a mask: the writer drops one without (309dbba9f).
    std::shared_ptr<CoverageMask> mask = std::make_shared<CoverageMask>();
    (*mask).width = 5;
    (*mask).height = 5;
    (*mask).stride = 5;
    (*mask).coverage.assign(25U, 255U);
    coverage.mask = mask;
    require(writer.emit_coverage(at(0.0, 0.0), Rect{1.0, 1.0, 5.0, 5.0}, std::move(coverage)), "coverage");
    require(writer.finish(), "nothing open");

    require(list.size() == 5U && list.count_of(PaintItemKind::fill) == 2U &&
                list.count_of(PaintItemKind::pixels) == 2U && list.count_of(PaintItemKind::coverage) == 1U,
            "the items read back in order, counted by kind");
    const PaintItem& fill = list.item(0U);
    require(fill.kind == PaintItemKind::fill && fill.box == Rect{10.0, 20.0, 30.0, 40.0}, "a fill's box is mapped");
    require(fill.solid() && fill.replaces() && fill.has_covers() && fill.covers == fill.box,
            "a solid aligned fill replaces and covers its box");
    require(list.fill(fill).color == Color{1, 2, 3, 255}, "a fill's colour");
    const PaintItem& faint = list.item(1U);
    require(!faint.solid() && !faint.replaces() && !faint.has_covers(), "a translucent fill neither replaces nor covers");
    require(list.item(2U).replaces() && list.item(2U).covers == Rect{4.0, 4.0, 8.0, 8.0},
            "solid pixels at full opacity replace");
    require(list.item(3U).solid() && !list.item(3U).replaces(), "half-opaque pixels are solid but blend");
    require(list.pixels(list.item(2U)).source == PixelSource::image, "a pixels payload");
    require(!list.item(4U).replaces() && list.coverage(list.item(4U)).color == Color{9, 9, 9, 255},
            "coverage blends, with its colour");
}

void test_drawing_kinds() {
    PaintList list;
    PaintListWriter writer(list, PaintPlane::overlay);
    ShapePayload shape{};
    shape.geometry.outline = PaintOutline::rounded_rect;
    shape.geometry.rect = Rect{0.0, 0.0, 20.0, 10.0};
    shape.color = Color{0, 0, 0, 255};
    require(writer.emit_shape(at(0.0, 0.0), Rect{0.0, 0.0, 20.0, 10.0}, std::move(shape)), "a shape");
    GradientPayload gradient{};
    gradient.geometry.rect = Rect{0.0, 0.0, 10.0, 10.0};
    gradient.end = Point{10.0, 0.0};
    gradient.stops = {GradientStop{0.0, Color{0, 0, 0, 255}}, GradientStop{1.0, Color{255, 255, 255, 255}}};
    require(writer.emit_gradient(at(0.0, 0.0), Rect{0.0, 0.0, 10.0, 10.0}, std::move(gradient)), "a gradient");
    ShadowPayload shadow{};
    shadow.rect = Rect{0.0, 0.0, 10.0, 10.0};
    shadow.blur = 4.0;
    require(writer.emit_shadow(at(0.0, 0.0), Rect{-4.0, -4.0, 18.0, 18.0}, shadow), "a shadow");
    GlyphsPayload glyphs{};
    glyphs.rect = Rect{0.0, 0.0, 40.0, 12.0};
    glyphs.text = "Item";
    require(writer.emit_glyphs(at(0.0, 0.0), Rect{0.0, 0.0, 40.0, 12.0}, std::move(glyphs)), "glyphs");
    require(writer.finish(), "nothing open");
    require(list.size() == 4U, "four drawing items");
    for (const PaintItem& item : list.items()) {
        require(item.plane == PaintPlane::overlay && !item.replaces(), "drawing kinds blend, in their plane");
    }
    require(list.shape(list.item(0U)).geometry.outline == PaintOutline::rounded_rect, "a shape payload");
    require(list.item(1U).solid() && list.gradient(list.item(1U)).stops.size() == 2U, "an opaque ramp is solid");
    const std::shared_ptr<const GradientRamp>& ramp = list.gradient(list.item(1U)).ramp;
    // Sampled once when written: two offsets, one span of
    // stx_skia::gradient::ramp_steps + 1 = 65 samples, black to white in
    // linear light (the midpoint lighter than sRGB's 128).
    require(ramp && (*ramp).offsets.size() == 2U && (*ramp).samples.size() == 65U,
            "a gradient item carries its ramp");
    const std::uint32_t middle = ((*ramp).samples[32U] >> 8U) & 0xFFU;
    require(((*ramp).samples.front() >> 8U & 0xFFU) == 0U && ((*ramp).samples.back() >> 8U & 0xFFU) == 255U &&
                middle > 160U,
            "the ramp runs from its first stop to its last in linear light");
    require(list.item(2U).box == Rect{-4.0, -4.0, 18.0, 18.0} && list.shadow(list.item(2U)).blur == 4.0,
            "a shadow's box is its reach");
    require(list.glyphs(list.item(3U)).text == "Item", "a glyphs payload");
}

void test_gradient_ramp() {
    GradientRamp ramp{};
    const std::vector<GradientStop> three{GradientStop{0.0, Color{0, 0, 0, 255}}, GradientStop{0.25, Color{0, 0, 0, 0}},
                                          GradientStop{1.0, Color{255, 255, 255, 255}}};
    sample_gradient_ramp(std::span<const GradientStop>(three.data(), three.size()), ramp);
    require(ramp.offsets.size() == 3U && ramp.offsets[1] == 0.25F && ramp.samples.size() == 130U,
            "three stops: their offsets and two spans of samples");
    require(ramp.samples[64U] == 0U && ramp.samples[65U] == 0U, "a span ends and the next starts on its stop");
    const std::vector<GradientStop> one{GradientStop{0.0, Color{0, 0, 0, 255}}};
    sample_gradient_ramp(std::span<const GradientStop>(one.data(), one.size()), ramp);
    require(ramp.offsets.empty() && ramp.samples.empty(), "stops that are not valid sample nothing");
}

void test_structure() {
    PaintList list;
    PaintListWriter writer(list, PaintPlane::control);
    GroupPayload group{};
    group.bounds = Rect{10.0, 10.0, 20.0, 20.0};
    group.reach = 5.0;
    group.opacity = 0.5;
    require(writer.begin_group(at(0.0, 0.0), group), "a group begins");
    ClipShapePayload clip{};
    clip.geometry.outline = PaintOutline::rounded_rect;
    clip.geometry.rect = Rect{10.0, 10.0, 20.0, 20.0};
    require(writer.begin_clip_shape(at(0.0, 0.0), std::move(clip)), "a shaped clip begins");
    require(writer.emit_fill(at(0.0, 0.0), Rect{10.0, 10.0, 20.0, 20.0}, Color{1, 1, 1, 255}), "a fill inside");
    require(writer.end_clip_shape() && writer.end_group(), "the scopes end");
    require(!writer.end_group(), "an end with no begin is dropped");
    require(writer.finish() && list.closed(), "the list is closed");

    require(list.item(0U).kind == PaintItemKind::begin_group && list.item(0U).box == Rect{5.0, 5.0, 30.0, 30.0},
            "a group's box includes its effect's reach");
    require(list.item(0U).partner == 4U && list.item(4U).partner == 0U, "a group's begin and end name each other");
    require(list.item(1U).partner == 3U && list.item(3U).partner == 1U, "a clip's begin and end name each other");
    require(list.item(2U).clip_shape == 1U && !list.item(2U).replaces() && list.item(2U).solid(),
            "an item under a shaped clip names it and does not replace");
    require(list.group(list.item(0U)).opacity == 0.5, "a group payload");
    require(list.dropped() == 1U, "the stray end is counted");

    PaintList open_list;
    PaintListWriter open_writer(open_list, PaintPlane::control);
    require(open_writer.begin_group(at(0.0, 0.0), group), "a group begins");
    require(!open_writer.finish() && !open_list.closed() && open_list.dropped() == 1U,
            "finish closes an open scope and counts it");
    require(open_list.item(1U).kind == PaintItemKind::end_group, "the closing end is written");
}

// R1 stage 3: the legacy item (the bridge) is removed on purpose; a fill
// stands where it stood, so the bad items around it are still counted
// against a written one.
void test_bad_geometry() {
    PaintList list;
    PaintListWriter writer(list, PaintPlane::backplane);
    require(writer.emit_fill(at(0.0, 0.0), Rect{0.0, 0.0, 50.0, 50.0}, Color{1, 2, 3, 255}), "a fill");
    const double nan = std::numeric_limits<double>::quiet_NaN();
    require(!writer.emit_fill(at(0.0, 0.0), Rect{nan, 0.0, 1.0, 1.0}, Color{}), "a NaN rectangle is dropped");
    require(!writer.emit_fill(at(0.0, 0.0), Rect{0.0, 0.0, 1.0e9, 1.0}, Color{}), "an oversized one is dropped");
    PaintPlacement bad = at(0.0, 0.0);
    bad.map.a = std::numeric_limits<double>::infinity();
    require(!writer.emit_fill(bad, Rect{0.0, 0.0, 1.0, 1.0}, Color{}), "a non-finite map is dropped");
    require(list.size() == 1U && list.dropped() == 3U, "dropped items are counted, not written");
    require(list.item(0U).plane == PaintPlane::backplane, "the written item keeps its plane");
    list.clear();
    require(list.empty() && list.dropped() == 0U && list.count_of(PaintItemKind::fill) == 0U,
            "clear keeps nothing");
}

void test_chunk_holds_its_list() {
    DisplayChunk chunk(1U, PaintPlane::control, Rect{0.0, 0.0, 10.0, 10.0}, DisplayCommandList{});
    PaintListWriter writer(chunk.writable_paint_list(), PaintPlane::control);
    require(writer.emit_fill(at(0.0, 0.0), Rect{0.0, 0.0, 10.0, 10.0}, Color{}), "a fill");
    require(chunk.paint_list().size() == 1U, "a picture holds its list beside its commands");
}

void test_fill_merge() {
    const Color blue{10, 20, 200, 255};
    const Color edge{10, 20, 200, 90};
    {
        PaintList list;
        PaintListWriter writer(list, PaintPlane::control);
        for (int row = 0; row < 10; ++row) {
            require(writer.emit_fill(at(0.0, 0.0), Rect{2.0, static_cast<double>(row), 10.0, 1.0}, blue), "a row");
        }
        require(writer.finish() && list.size() == 1U, "rows with the same edges are one item");
        const PaintItem& rows = list.item(0U);
        require(rows.box == Rect{2.0, 0.0, 10.0, 10.0} && rows.replaces() && rows.has_covers() &&
                    rows.covers == Rect{2.0, 0.0, 10.0, 10.0},
                "over the rows' box, covering it");
    }
    {
        PaintList list;
        PaintListWriter writer(list, PaintPlane::control);
        for (int row = 0; row < 6; ++row) {
            const double top = static_cast<double>(row);
            require(writer.emit_fill(at(0.0, 0.0), Rect{4.0, top, 8.0, 1.0}, blue), "the inner span");
            require(writer.emit_fill(at(0.0, 0.0), Rect{3.0, top, 1.0, 1.0}, edge), "the left pixel");
            require(writer.emit_fill(at(0.0, 0.0), Rect{12.0, top, 1.0, 1.0}, edge), "the right pixel");
        }
        require(writer.finish() && list.size() == 3U, "a polygon's rows keep one item per column");
        require(list.item(0U).box == Rect{4.0, 0.0, 8.0, 6.0} && list.item(1U).box == Rect{3.0, 0.0, 1.0, 6.0} &&
                    list.item(2U).box == Rect{12.0, 0.0, 1.0, 6.0},
                "the inner spans and each edge column");
        require(!list.item(1U).replaces() && !list.item(1U).has_covers(), "a translucent column covers nothing");
    }
    {
        PaintList list;
        PaintListWriter writer(list, PaintPlane::control);
        require(writer.emit_fill(at(0.0, 0.0), Rect{0.0, 0.5, 5.0, 1.0}, blue), "a span");
        require(writer.emit_fill(at(0.0, 0.0), Rect{5.0, 0.5, 4.0, 1.0}, blue), "the span beside it");
        require(writer.finish() && list.size() == 1U && list.item(0U).box == Rect{0.0, 0.5, 9.0, 1.0},
                "spans side by side are one item");
    }
    {
        PaintList list;
        PaintListWriter writer(list, PaintPlane::control);
        require(writer.emit_fill(at(0.0, 0.0), Rect{0.0, 0.0, 10.0, 1.0}, blue), "a row");
        require(writer.emit_fill(at(0.0, 0.0), Rect{0.0, 1.0, 10.0, 1.0}, edge), "another colour on the next row");
        require(writer.emit_fill(at(0.0, 0.0), Rect{0.0, 1.0, 10.0, 1.0}, blue), "the first colour over it");
        require(writer.emit_fill(at(0.0, 0.0), Rect{0.0, 3.0, 10.0, 1.0}, blue), "a row past a gap");
        require(writer.emit_fill(at(0.0, 0.0), Rect{0.0, 4.0, 10.0, 1.0}, edge), "a row in another colour");
        GroupPayload group{};
        group.bounds = Rect{0.0, 0.0, 20.0, 20.0};
        group.opacity = 0.5;
        require(writer.begin_group(at(0.0, 0.0), group), "a group");
        require(writer.emit_fill(at(0.0, 0.0), Rect{0.0, 5.0, 10.0, 1.0}, edge), "a row inside it");
        require(writer.end_group(), "its end");
        require(writer.emit_fill(at(0.0, 0.0), Rect{0.0, 6.0, 10.0, 1.0}, edge), "a row after it");
        require(writer.finish() && list.size() == 9U,
                "no merge past shared pixels, across a gap, into another colour or past a scope");
    }
    {
        PaintList side;
        {
            PaintListWriter writer(side, PaintPlane::control);
            require(writer.emit_fill(at(0.0, 0.0), Rect{0.0, 0.0, 10.0, 1.0}, blue), "a side row");
            require(writer.finish(), "the side list closes");
        }
        PaintList list;
        PaintListWriter writer(list, PaintPlane::control);
        require(writer.append_copy(side, side.item(0U)), "the row copied");
        require(writer.emit_fill(at(0.0, 0.0), Rect{0.0, 1.0, 10.0, 1.0}, blue), "the next row");
        require(writer.finish() && list.size() == 2U, "a copy is not merged into");
    }
}

} // namespace

void test_append_copy() {
    PaintList side;
    {
        PaintListWriter writer(side, PaintPlane::control);
        require(writer.emit_fill(at(0.0, 0.0), Rect{0.0, 0.0, 10.0, 10.0}, Color{1, 2, 3, 255}), "a side fill");
        GroupPayload group{};
        group.bounds = Rect{0.0, 0.0, 20.0, 20.0};
        group.opacity = 0.5;
        require(writer.begin_group(at(0.0, 0.0), group), "a side group");
        require(writer.emit_fill(at(0.0, 0.0), Rect{2.0, 2.0, 4.0, 4.0}, Color{9, 9, 9, 255}), "inside it");
        require(writer.end_group(), "its end");
        require(writer.finish(), "the side list closes");
    }
    PaintList list;
    PaintListWriter writer(list, PaintPlane::overlay);
    ClipShapePayload clip{};
    clip.geometry.outline = PaintOutline::rounded_rect;
    clip.geometry.rect = Rect{0.0, 0.0, 30.0, 30.0};
    require(writer.begin_clip_shape(at(0.0, 0.0), std::move(clip)), "a clip");
    for (const PaintItem& item : side.items()) require(writer.append_copy(side, item), "each item copied");
    require(writer.end_clip_shape(), "the clip ends");
    require(writer.finish() && list.size() == 6U, "the copies sit inside the clip, the list closed");
    const PaintItem& fill = list.item(1U);
    require(fill.kind == PaintItemKind::fill && fill.box == Rect{0.0, 0.0, 10.0, 10.0} && fill.clip_shape == 0U &&
                fill.solid() && !fill.replaces() && !fill.has_covers() && fill.plane == PaintPlane::overlay,
            "a copied fill keeps its box, lies under the clip and no longer replaces");
    require(list.fill(fill).color == Color{1, 2, 3, 255}, "its payload copied");
    require(list.item(2U).partner == 4U && list.item(4U).partner == 2U && list.group(list.item(2U)).opacity == 0.5,
            "a copied group pairs its begin and end here");
    require(list.item(5U).partner == 0U, "the clip's end names its begin");
}

int main() {
    test_straight_through();
    test_drawing_kinds();
    test_gradient_ramp();
    test_structure();
    test_bad_geometry();
    test_chunk_holds_its_list();
    test_append_copy();
    test_fill_merge();
    std::cout << "gui_forms_paint_list_tests: all tests passed\n";
    return EXIT_SUCCESS;
}
