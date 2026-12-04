// The recorder's paint list (drawing plan, sub-plans 2, 4 and 7): what
// RecordingPainter::finish writes into the chunk's list.
// - Sub-plan 2: a picture's commands are covered by legacy items in order,
//   with its extent (in its device space) and the state at their first
//   command; an empty recording writes none.
// - Sub-plan 4: aligned fills, part rasters, baked materials, images, kept
//   text and kept shadows become fill, pixels and coverage items; the legacy
//   item splits around each, so order is kept; an unaligned fill, and
//   anything inside a paint group or a shaped clip, stays legacy; an
//   unfolded range never restores below the depth it starts at.

#include "gui_forms/display/types/display_types.hpp"
#include "gui_forms/engine/types/engine_types.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_marks/paint_marks.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "src/core/display/chunk/display_chunk.hpp"
#include "src/core/display/paint_list/paint_list.hpp"
#include "src/core/display/paint_list/paint_list_writer.hpp"
#include "gui_forms/engine/part_raster/part_raster.hpp"
#include "src/core/display/recording_painter/recording_painter.hpp"

#include <cstdint>
#include <cstdlib>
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
            require(kinds_are(*chunk, {K::legacy}) &&
                        (*chunk).paint_list().legacy((*chunk).paint_list().item(0U)).end == 2U,
                    "an unaligned fill stays in the legacy range");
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
            require(kinds_are(*chunk, {K::legacy}), "inside a paint group or a shaped clip, nothing is mapped");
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

} // namespace

int main() {
    test_one_legacy_item_per_picture();
    test_straight_through_kinds_split_legacy();
    test_pixels_and_coverage();
    return 0;
}
