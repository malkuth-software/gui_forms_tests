// Groups as items (drawing plan, sub-plan 8, groups only): a group's nested
// list is generated into per-thread scratch, its effect applied there, and
// its result drawn onto the raster beneath as a pixels item.
// - A group that does not isolate (source-over at full opacity, no effect)
//   is generated straight into the raster beneath.
// - Opacity: an opaque red group at half opacity leaves half-alpha red.
// - Composite: a copy group replaces what lies beneath within its bounds,
//   transparent where it drew nothing, and leaves the rest.
// - Effect: a blurred group spreads past its items' edge, within its reach.
// - Bounds: a group's items are clipped to its bounds.
// - Depth: a group past maximum_paint_group_depth is drawn without isolation
//   and counted as refused.
// - Nothing shown is empty; an item that does not begin a group is refused.
// The inner generator here fills rectangles; the frame's Generate is the
// frame-side coder's.

#include "src/core/display/paint_list/direct_emission.hpp"
#include "src/core/display/paint_list/paint_list.hpp"
#include "src/core/display/paint_list/paint_list_writer.hpp"
#include "src/render/skia/raster/paint_group_generation.hpp"

#include "gui_forms/surface_material.hpp"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;
using namespace gui_forms::detail;
using gui_forms::render::PaintGroupResult;
using gui_forms::render::PaintGroupScratch;
using gui_forms::render::PaintRangeGenerator;
using gui_forms::render::PaintRaster;
using stx_skia::blit::PixelRect;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_paint_group_items_tests: " << message << '\n';
    std::exit(1);
}

constexpr std::uint32_t side = 64U;

PaintPlacement origin() {
    PaintPlacement placement{};
    return placement;
}

// A raster's pixels, premultiplied BGRA8, `side` x `side` at device (0, 0).
class Canvas final {
public:
    explicit Canvas(std::uint32_t fill) : pixels(static_cast<std::size_t>(side) * side * 4U, 0U) {
        for (std::size_t index = 0U; index < pixels.size(); index += 4U) {
            pixels[index] = static_cast<std::uint8_t>(fill & 0xFFU);
            pixels[index + 1U] = static_cast<std::uint8_t>((fill >> 8U) & 0xFFU);
            pixels[index + 2U] = static_cast<std::uint8_t>((fill >> 16U) & 0xFFU);
            pixels[index + 3U] = static_cast<std::uint8_t>((fill >> 24U) & 0xFFU);
        }
    }
    [[nodiscard]] PaintRaster raster() {
        PaintRaster raster{};
        raster.pixels = pixels.data();
        raster.row_bytes = static_cast<std::size_t>(side) * 4U;
        raster.width = side;
        raster.height = side;
        return raster;
    }
    // Channel `channel` (0 blue, 1 green, 2 red, 3 alpha) of pixel (x, y).
    [[nodiscard]] std::uint8_t at(std::uint32_t x, std::uint32_t y, std::size_t channel) const {
        return pixels[(static_cast<std::size_t>(y) * side + x) * 4U + channel];
    }

    std::vector<std::uint8_t> pixels;
};

PixelRect whole() {
    const PixelRect rect{0, 0, static_cast<std::int64_t>(side), static_cast<std::int64_t>(side)};
    return rect;
}

// Fills (opaque colours replace, as source-over of an opaque colour does)
// and generates nested groups through generate_paint_group.
class FillGenerator final : public PaintRangeGenerator {
public:
    void generate_range(const PaintList& list, std::uint32_t first, std::uint32_t end, const PaintRaster& target,
                        const PixelRect& clip, PaintGroupScratch& scratch) override {
        for (std::uint32_t index = first; index < end; ++index) {
            const PaintItem& item = list.item(index);
            if (item.kind == PaintItemKind::begin_group) {
                const PixelRect local{clip.left - target.left, clip.top - target.top, clip.right - target.left,
                                      clip.bottom - target.top};
                static_cast<void>(gui_forms::render::generate_paint_group(
                    list, index, target, clip, stx_skia::blit::clip_of_pixels(local), *this, scratch));
                index = item.partner;
                continue;
            }
            if (item.kind != PaintItemKind::fill) continue;
            const Color color = list.fill(item).color;
            const std::int64_t left = std::max<std::int64_t>(static_cast<std::int64_t>(item.box.x), clip.left);
            const std::int64_t top = std::max<std::int64_t>(static_cast<std::int64_t>(item.box.y), clip.top);
            const std::int64_t right = std::min<std::int64_t>(static_cast<std::int64_t>(item.box.right()), clip.right);
            const std::int64_t bottom =
                std::min<std::int64_t>(static_cast<std::int64_t>(item.box.bottom()), clip.bottom);
            for (std::int64_t y = top; y < bottom; ++y) {
                for (std::int64_t x = left; x < right; ++x) {
                    const std::int64_t column = x - target.left;
                    const std::int64_t row = y - target.top;
                    if (column < 0 || row < 0 || column >= target.width || row >= target.height) continue;
                    std::uint8_t* const pixel = target.pixels + static_cast<std::size_t>(row) * target.row_bytes +
                                                static_cast<std::size_t>(column) * 4U;
                    pixel[0] = color.blue;
                    pixel[1] = color.green;
                    pixel[2] = color.red;
                    pixel[3] = color.alpha;
                }
            }
        }
    }
};

const Color red{255, 0, 0, 255};

GroupPayload group_of(Rect bounds, double opacity, PaintGroupComposite composite) {
    PaintGroup group{};
    group.bounds = bounds;
    group.opacity = opacity;
    group.composite = composite;
    return paint_group_payload(group);
}

void write_group(PaintList& list, const GroupPayload& group, Rect fill) {
    PaintListWriter writer(list, PaintPlane::control);
    require(writer.begin_group(origin(), group), "a group begins");
    require(writer.emit_fill(origin(), fill, red), "a fill");
    require(writer.end_group(), "a group ends");
    require(writer.finish(), "nothing open");
}

PaintGroupResult run(const PaintList& list, Canvas& canvas, PaintGroupScratch& scratch) {
    FillGenerator inner;
    const PaintGroupResult result = gui_forms::render::generate_paint_group(
        list, 0U, canvas.raster(), whole(), stx_skia::blit::clip_of_pixels(whole()), inner, scratch);
    return result;
}

void test_direct_and_bounds() {
    PaintList list;
    write_group(list, group_of(Rect{0.0, 0.0, 10.0, 10.0}, 1.0, PaintGroupComposite::source_over),
                Rect{0.0, 0.0, 20.0, 20.0});
    Canvas canvas(0U);
    PaintGroupScratch scratch;
    require(run(list, canvas, scratch) == PaintGroupResult::direct, "a plain group is generated in place");
    require(canvas.at(5U, 5U, 2U) == 255U && canvas.at(5U, 5U, 3U) == 255U, "its items are drawn");
    require(canvas.at(15U, 15U, 3U) == 0U, "and clipped to its bounds");
    require(scratch.counts().direct == 1U && scratch.depth() == 0U, "counted, its depth restored");
}

void test_opacity() {
    PaintList list;
    write_group(list, group_of(Rect{0.0, 0.0, 20.0, 20.0}, 0.5, PaintGroupComposite::source_over),
                Rect{0.0, 0.0, 20.0, 20.0});
    Canvas canvas(0U);
    PaintGroupScratch scratch;
    require(run(list, canvas, scratch) == PaintGroupResult::isolated, "a half-opaque group is isolated");
    const std::uint8_t alpha = canvas.at(10U, 10U, 3U);
    require(alpha >= 127U && alpha <= 128U && canvas.at(10U, 10U, 2U) == alpha, "it leaves half-alpha red");
    require(canvas.at(30U, 30U, 3U) == 0U, "and nothing past its bounds");
}

void test_copy() {
    PaintList list;
    write_group(list, group_of(Rect{0.0, 0.0, 20.0, 20.0}, 1.0, PaintGroupComposite::copy),
                Rect{0.0, 0.0, 10.0, 20.0});
    Canvas canvas(0xFF0000FFU);
    PaintGroupScratch scratch;
    require(run(list, canvas, scratch) == PaintGroupResult::isolated, "a copy group is isolated");
    require(canvas.at(5U, 5U, 2U) == 255U && canvas.at(5U, 5U, 0U) == 0U, "it replaces what lies beneath");
    require(canvas.at(15U, 5U, 3U) == 0U, "transparent where it drew nothing, within its bounds");
    require(canvas.at(30U, 5U, 0U) == 255U && canvas.at(30U, 5U, 3U) == 255U, "and leaves the rest");
}

void test_effect() {
    PaintGroup group{};
    group.bounds = Rect{20.0, 20.0, 20.0, 20.0};
    PaintGroupEffect effect{};
    effect.blur = 2.0;
    group.effect = std::make_shared<const PaintGroupEffect>(effect);
    PaintList list;
    write_group(list, paint_group_payload(group), Rect{20.0, 20.0, 20.0, 20.0});
    require(list.item(0U).box.x < 20.0, "the group's box includes its effect's reach");
    Canvas canvas(0U);
    PaintGroupScratch scratch;
    require(run(list, canvas, scratch) == PaintGroupResult::isolated, "a group with an effect is isolated");
    require(scratch.counts().effects_refused == 0U, "its effect is applied");
    require(canvas.at(18U, 30U, 3U) > 0U, "the blur spreads past its items' edge");
    require(canvas.at(30U, 30U, 3U) > 200U, "and keeps its middle");
    require(canvas.at(2U, 30U, 3U) == 0U, "within its reach");
}

void test_depth_empty_and_refused() {
    PaintList list;
    {
        PaintListWriter writer(list, PaintPlane::control);
        GroupPayload isolated = group_of(Rect{0.0, 0.0, 30.0, 30.0}, 1.0, PaintGroupComposite::source_over);
        isolated.isolated = true;
        for (std::size_t level = 0U; level <= maximum_paint_group_depth; ++level) {
            require(writer.begin_group(origin(), isolated), "a nested group begins");
        }
        require(writer.emit_fill(origin(), Rect{0.0, 0.0, 30.0, 30.0}, red), "the innermost fill");
        for (std::size_t level = 0U; level <= maximum_paint_group_depth; ++level) {
            require(writer.end_group(), "a nested group ends");
        }
        require(writer.finish(), "nothing open");
    }
    Canvas canvas(0U);
    PaintGroupScratch scratch;
    require(run(list, canvas, scratch) == PaintGroupResult::isolated, "the outer group is isolated");
    require(scratch.counts().refused == 1U && scratch.counts().isolated == maximum_paint_group_depth,
            "the group past the depth bound is refused by name");
    require(canvas.at(10U, 10U, 2U) == 255U && canvas.at(10U, 10U, 3U) == 255U, "and still drawn");

    PaintList faint;
    write_group(faint, group_of(Rect{0.0, 0.0, 20.0, 20.0}, 0.0, PaintGroupComposite::source_over),
                Rect{0.0, 0.0, 20.0, 20.0});
    Canvas untouched(0U);
    require(run(faint, untouched, scratch) == PaintGroupResult::empty && untouched.at(5U, 5U, 3U) == 0U,
            "a transparent group shows nothing");

    PaintList plain;
    {
        PaintListWriter writer(plain, PaintPlane::control);
        require(writer.emit_fill(origin(), Rect{0.0, 0.0, 4.0, 4.0}, red), "a fill");
        require(writer.finish(), "nothing open");
    }
    require(run(plain, untouched, scratch) == PaintGroupResult::refused, "a fill does not begin a group");
}

} // namespace

int main() {
    test_direct_and_bounds();
    test_opacity();
    test_copy();
    test_effect();
    test_depth_empty_and_refused();
    return 0;
}
