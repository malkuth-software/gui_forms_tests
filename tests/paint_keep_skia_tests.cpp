// The Skia product maker (drawing plan, sub-plan 11): the keeper's
// generators on stx_skia's generator kernels.
// - Shapes: a rounded rectangle's coverage is full inside, partial at its
//   corners and empty outside; a path's fill follows its outline; a stroke
//   covers its edge and leaves its middle.
// - Shadows: an outer blurred shadow is full in its middle and fades to
//   nothing across its blur; an inset shadow is dark at its edge, clear in
//   its middle, and nothing outside its outline.
// - Gradients: the ramp runs along its axis within its outline's coverage.
// - Keeper: with this maker, a kept shadow's coverage matches the maker's.
// - Kept equals drawn: a shadow's kept coverage, blended by Generate's
//   coverage kernel, gives the bytes Generate's shadow kernel draws, outer
//   and inset, at a fractional scale and phase (the keeper's product and
//   the frame's draw share one geometry, frame_shadow.hpp).

#include "src/core/display/paint_list/direct_emission.hpp"
#include "src/core/display/paint_list/paint_keeper.hpp"
#include "src/render/frame/frame_kernel.hpp"
#include "src/render/frame/frame_kernel_scratch.hpp"
#include "src/render/skia/raster/paint_product_maker_skia.hpp"

#include "gui_forms/engine/part_raster/part_raster.hpp"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;
using namespace gui_forms::detail;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_paint_keep_skia_tests: " << message << '\n';
    std::exit(1);
}

const PaintProductMaker& maker() {
    return gui_forms::render::skia_paint_product_maker();
}

PaintDeviceBox box_of(std::int64_t left, std::int64_t top, std::uint32_t width, std::uint32_t height) {
    PaintDeviceBox box{};
    box.left = left;
    box.top = top;
    box.width = width;
    box.height = height;
    return box;
}

CoverageMask mask_for(const PaintDeviceBox& box) {
    CoverageMask mask{};
    mask.width = static_cast<int>(box.width);
    mask.height = static_cast<int>(box.height);
    mask.stride = static_cast<int>(box.width);
    mask.coverage.assign(static_cast<std::size_t>(box.width) * box.height, 0U);
    return mask;
}

std::uint8_t at(const CoverageMask& mask, const PaintDeviceBox& box, std::int64_t x, std::int64_t y) {
    const std::size_t index = static_cast<std::size_t>(y - box.top) * static_cast<std::size_t>(mask.stride) +
                              static_cast<std::size_t>(x - box.left);
    return mask.coverage[index];
}

void test_shapes() {
    std::unique_ptr<PaintProductScratch> scratch = maker().make_scratch();
    const PaintMap identity{};
    ShapePayload rounded{};
    rounded.geometry.outline = PaintOutline::rounded_rect;
    rounded.geometry.rect = Rect{2.0, 2.0, 40.0, 30.0};
    rounded.geometry.radii = PaintCornerRadii{8.0, 8.0, 8.0, 8.0};
    const PaintDeviceBox box = box_of(0, 0, 48U, 36U);
    CoverageMask mask = mask_for(box);
    require(maker().shape_coverage(rounded, identity, box, *scratch, mask), "a rounded rectangle is generated");
    require(at(mask, box, 20, 15) == 255U, "full inside");
    require(at(mask, box, 2, 2) < 64U, "nearly empty at its rounded corner");
    require(at(mask, box, 45, 15) == 0U, "empty outside");

    ShapePayload triangle{};
    triangle.geometry.outline = PaintOutline::path;
    triangle.geometry.verbs = {PaintPathVerb::move_to, PaintPathVerb::line_to, PaintPathVerb::line_to,
                               PaintPathVerb::close};
    triangle.geometry.points = {Point{0.0, 0.0}, Point{40.0, 0.0}, Point{0.0, 30.0}};
    CoverageMask path_mask = mask_for(box);
    require(maker().shape_coverage(triangle, identity, box, *scratch, path_mask), "a path is generated");
    require(at(path_mask, box, 5, 5) == 255U && at(path_mask, box, 35, 25) == 0U, "its fill follows its outline");

    ShapePayload stroke = rounded;
    stroke.stroked = true;
    stroke.stroke.width = 2.0;
    CoverageMask stroke_mask = mask_for(box);
    require(maker().shape_coverage(stroke, identity, box, *scratch, stroke_mask), "a stroke is generated");
    require(at(stroke_mask, box, 20, 2) > 100U && at(stroke_mask, box, 20, 15) == 0U,
            "it covers the edge and leaves the middle");

    stroke.stroke.join = StrokeJoin::round;
    stroke.stroke.dash_count = 2U;
    stroke.stroke.dashes[0] = 4.0;
    stroke.stroke.dashes[1] = 4.0;
    CoverageMask dashed = mask_for(box);
    require(maker().shape_coverage(stroke, identity, box, *scratch, dashed), "a dashed stroke is generated");
    int covered = 0;
    int clear = 0;
    for (std::int64_t x = 12; x < 34; ++x) {
        if (at(dashed, box, x, 2) > 128U) ++covered;
        if (at(dashed, box, x, 2) < 32U) ++clear;
    }
    require(covered > 4 && clear > 4, "its dashes alternate along the edge");
}

void test_shadows() {
    std::unique_ptr<PaintProductScratch> scratch = maker().make_scratch();
    const PaintMap identity{};
    ShadowPayload outer{};
    outer.rect = Rect{0.0, 0.0, 40.0, 40.0};
    outer.radii = PaintCornerRadii{6.0, 6.0, 6.0, 6.0};
    outer.blur = 8.0;
    const Rect bounds = shadow_item_bounds(outer);
    const PaintDeviceBox box = box_of(static_cast<std::int64_t>(bounds.x), static_cast<std::int64_t>(bounds.y),
                                      static_cast<std::uint32_t>(bounds.width),
                                      static_cast<std::uint32_t>(bounds.height));
    CoverageMask mask = mask_for(box);
    require(maker().shadow_coverage(outer, identity, box, *scratch, mask), "an outer shadow is generated");
    require(at(mask, box, 20, 20) > 250U, "full in its middle");
    require(at(mask, box, box.left, 20) < 8U, "nothing at the edge of its reach");
    require(at(mask, box, -4, 20) < at(mask, box, 0, 20) && at(mask, box, 0, 20) < at(mask, box, 4, 20),
            "fading across its blur");

    ShadowPayload inset = outer;
    inset.inset = true;
    inset.blur = 4.0;
    const PaintDeviceBox inset_box = box_of(0, 0, 40U, 40U);
    CoverageMask inset_mask = mask_for(inset_box);
    require(maker().shadow_coverage(inset, identity, inset_box, *scratch, inset_mask), "an inset shadow is generated");
    require(at(inset_mask, inset_box, 20, 20) < 8U, "clear in its middle");
    require(at(inset_mask, inset_box, 20, 0) > 64U, "dark at its edge");
    require(at(inset_mask, inset_box, 0, 0) < 64U, "cut by its rounded outline");
}

void test_gradient() {
    std::unique_ptr<PaintProductScratch> scratch = maker().make_scratch();
    GradientPayload gradient{};
    gradient.geometry.outline = PaintOutline::rounded_rect;
    gradient.geometry.rect = Rect{0.0, 0.0, 64.0, 16.0};
    gradient.geometry.radii = PaintCornerRadii{6.0, 6.0, 6.0, 6.0};
    gradient.start = Point{0.0, 0.0};
    gradient.end = Point{64.0, 0.0};
    gradient.stops = {GradientStop{0.0, Color{0, 0, 0, 255}}, GradientStop{1.0, Color{255, 255, 255, 255}}};
    const PaintDeviceBox box = box_of(0, 0, 64U, 16U);
    std::shared_ptr<PartRaster> raster = PartRaster::create(DeviceExtent{64U, 16U}, DeviceScale{1.0});
    require(static_cast<bool>(raster), "a raster is made");
    require(maker().gradient_pixels(gradient, PaintMap{}, box, *scratch, *raster), "a gradient is generated");
    const PartRasterView view = (*raster).view();
    const std::size_t row = 8U * view.row_bytes;
    const std::uint8_t left = view.pixels[row + 8U * 4U + 2U];
    const std::uint8_t middle = view.pixels[row + 32U * 4U + 2U];
    const std::uint8_t right = view.pixels[row + 56U * 4U + 2U];
    require(left < middle && middle < right, "the ramp runs along its axis");
    require(view.pixels[row + 32U * 4U + 3U] == 255U, "opaque within its outline");
    require(view.pixels[3U] < 64U, "and fading at its rounded corner");
}

void test_keeper() {
    PaintKeeper keeper(1U << 22U, &maker());
    ShadowPayload shadow{};
    shadow.rect = Rect{0.0, 0.0, 40.0, 40.0};
    shadow.radii = PaintCornerRadii{6.0, 6.0, 6.0, 6.0};
    shadow.blur = 8.0;
    PaintPlacement placement{};
    placement.map = PaintMap::translation(10.0, 10.0);
    const KeptPaintProduct kept = keeper.keep_shadow(placement, shadow_item_bounds(shadow), shadow);
    require(kept.form == KeptPaintProduct::Form::coverage && kept.mask, "the keeper keeps the maker's coverage");
    const CoverageMask& mask = *kept.mask;
    const std::size_t middle = static_cast<std::size_t>(mask.height / 2) * static_cast<std::size_t>(mask.stride) +
                               static_cast<std::size_t>(mask.width / 2);
    require(mask.coverage[middle] > 250U && mask.coverage[0] < 8U, "full in the middle, nothing at the corner");
}

// The shadow drawn by Generate's shadow kernel onto a transparent target,
// and its kept coverage blended there by the coverage kernel: the same
// bytes. Both at the same device placement, as in a frame (the keeper
// makes the product at the item's map and box; the frame draws at that
// map on the window's target): the target starts at device pixel (0, 0)
// and reaches past the product's box, and the kept coverage is blended at
// the box's top-left.
//
// Both routes blend through one stx_skia::blit::blend_coverage, the draw a
// row at a time from the walk (shadow_kernels.cpp, sink_row), the kept form
// from the mask that walk stored: the arithmetic is one. What may differ is
// the coverage when the two are made at different placements: a rounded
// shadow's mask is its outline rasterized where it lies, and the outline's
// curve points round at the magnitude of their coordinates. Drawn at the
// box's origin while kept at the item's map, as this test had it, the
// outer shadow of four different radii (made by whole_mask) differed (w35);
// the arithmetic being one, the placement is the difference left. stx_skia's
// own test proves kept equals drawn at one placement (tests/shadow_kernels).
void require_kept_is_drawn(const ShadowPayload& shadow, std::string_view name) {
    namespace frame = gui_forms::render::frame;
    const double scale = 1.5;
    // A phase of 1/4, and the item moved well inside the target.
    const double phase = 40.25;
    PaintMap map{};
    map.a = scale;
    map.d = scale;
    map.e = phase;
    map.f = phase;
    const Rect bounds = shadow_item_bounds(shadow);
    const std::int64_t left = static_cast<std::int64_t>(std::floor(bounds.x * scale + phase));
    const std::int64_t top = static_cast<std::int64_t>(std::floor(bounds.y * scale + phase));
    const std::int64_t right = static_cast<std::int64_t>(std::ceil(bounds.right() * scale + phase));
    const std::int64_t bottom = static_cast<std::int64_t>(std::ceil(bounds.bottom() * scale + phase));
    require(left >= 0 && top >= 0, "the product's box lies within the target");
    const PaintDeviceBox box =
        box_of(left, top, static_cast<std::uint32_t>(right - left), static_cast<std::uint32_t>(bottom - top));
    std::unique_ptr<PaintProductScratch> scratch = maker().make_scratch();
    CoverageMask mask = mask_for(box);
    require(maker().shadow_coverage(shadow, map, box, *scratch, mask), "the kept shadow is made");

    // The target: device pixels (0, 0) to the box's bottom-right and a pixel more.
    const std::uint32_t width = static_cast<std::uint32_t>(right + 1);
    const std::uint32_t height = static_cast<std::uint32_t>(bottom + 1);
    const std::size_t row_bytes = static_cast<std::size_t>(width) * 4U;
    std::vector<std::uint8_t> drawn(row_bytes * height, 0U);
    std::vector<std::uint8_t> blended(row_bytes * height, 0U);
    const Rect whole{0.0, 0.0, static_cast<double>(width), static_cast<double>(height)};
    const Rect box_rect{static_cast<double>(left), static_cast<double>(top), static_cast<double>(box.width),
                        static_cast<double>(box.height)};
    frame::FrameKernelScratch kernels{};

    // The draw is held to the product's box, as the keeper's product is.
    frame::FrameKernelInput draw{};
    draw.kind = frame::FrameRouteKind::shadow;
    draw.map_a = scale;
    draw.map_d = scale;
    draw.map_e = phase;
    draw.map_f = phase;
    draw.box = box_rect;
    draw.clip = box_rect;
    draw.colour = shadow.color;
    draw.rect = shadow.rect;
    draw.radii = shadow.radii;
    draw.shadow_offset = shadow.offset;
    draw.shadow_blur = shadow.blur;
    draw.shadow_spread = shadow.spread;
    draw.inset = shadow.inset;
    frame::FrameTarget drawn_target{drawn.data(), row_bytes, width, height, false, false, {}};
    require(frame::frame_kernel_takes(draw), "the shadow kernel takes it");
    require(frame::draw_frame_kernel_input(draw, drawn_target, 0.0, static_cast<double>(height), kernels),
            "the shadow kernel draws it");

    frame::FrameKernelInput blend{};
    blend.kind = frame::FrameRouteKind::coverage_mask;
    blend.box = box_rect;
    blend.clip = whole;
    blend.colour = shadow.color;
    blend.left = left;
    blend.top = top;
    blend.source = std::span<const std::uint8_t>(mask.coverage.data(), mask.coverage.size());
    blend.source_width = box.width;
    blend.source_height = box.height;
    blend.source_row_bytes = static_cast<std::size_t>(mask.stride);
    frame::FrameTarget blended_target{blended.data(), row_bytes, width, height, false, false, {}};
    require(frame::frame_kernel_takes(blend), "the coverage kernel takes the kept shadow");
    require(frame::draw_frame_kernel_input(blend, blended_target, 0.0, static_cast<double>(height), kernels),
            "the coverage kernel blends it");
    bool reached = false;
    for (const std::uint8_t byte : drawn) reached = reached || byte != 0U;
    require(reached, std::string(name) + ": the shadow kernel draws something");
    std::size_t differing = 0U;
    std::size_t largest = 0U;
    for (std::size_t at = 0U; at < drawn.size(); ++at) {
        const std::size_t difference = drawn[at] > blended[at] ? drawn[at] - blended[at] : blended[at] - drawn[at];
        if (difference == 0U) continue;
        ++differing;
        if (difference > largest) largest = difference;
    }
    require(differing == 0U, std::string(name) + ": " + std::to_string(differing) + " bytes differ, by up to " +
                                 std::to_string(largest));
}

void test_kept_is_drawn() {
    ShadowPayload outer{};
    outer.rect = Rect{4.0, 6.0, 40.0, 28.0};
    outer.radii = PaintCornerRadii{6.0, 2.0, 8.0, 0.0};
    outer.offset = Point{2.0, 3.0};
    outer.blur = 9.0;
    outer.spread = 1.5;
    outer.color = Color{20, 30, 40, 160};
    require_kept_is_drawn(outer, "a kept outer shadow blends as the shadow kernel draws it");
    ShadowPayload inset = outer;
    inset.inset = true;
    inset.blur = 5.0;
    require_kept_is_drawn(inset, "a kept inset shadow blends as the shadow kernel draws it");
}

} // namespace

int main() {
    test_shapes();
    test_shadows();
    test_gradient();
    test_keeper();
    test_kept_is_drawn();
    return 0;
}
