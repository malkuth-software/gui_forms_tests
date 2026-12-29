// A paint group's effect stage (capability review decision 1, owner
// 2026-11-16): PaintGroupEffect's validation, reach and mask material, and
// apply_group_effect's stages on an image, each byte worked by hand. The
// vector mask stage hunts its class: every mode, a clip's union of rules
// where joining the shapes into one path would not give it, clips
// multiplied, a region, a frame scaling one axis, a gradient layer, the
// kept weights and a refusal that changes no pixel.

#include "src/core/display/group_effect/group_effect.hpp"

#include "gui_forms/surface_material.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <span>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << "gui_forms_group_effect_tests: " << message << '\n';
    std::exit(1);
}

// An image of `width` × `height` pixels, BGRA in memory, every pixel the
// premultiplied (red, green, blue, alpha).
struct TestImage final {
    std::vector<std::uint8_t> bytes{};
    std::uint32_t width{};
    std::uint32_t height{};

    detail::GroupEffectImage view() {
        const detail::GroupEffectImage image{.pixels = std::span<std::uint8_t>(bytes.data(), bytes.size()),
                                             .width = width,
                                             .height = height,
                                             .row_bytes = static_cast<std::size_t>(width) * 4U};
        return image;
    }
    std::array<std::uint8_t, 4> pixel(std::uint32_t x, std::uint32_t y) const {
        const std::size_t offset = (static_cast<std::size_t>(y) * width + x) * 4U;
        const std::array<std::uint8_t, 4> read{bytes[offset + 2U], bytes[offset + 1U], bytes[offset], bytes[offset + 3U]};
        return read;
    }
    void set(std::uint32_t x, std::uint32_t y, std::array<std::uint8_t, 4> rgba) {
        const std::size_t offset = (static_cast<std::size_t>(y) * width + x) * 4U;
        bytes[offset] = rgba[2];
        bytes[offset + 1U] = rgba[1];
        bytes[offset + 2U] = rgba[0];
        bytes[offset + 3U] = rgba[3];
    }
};

TestImage image_of(std::uint32_t width, std::uint32_t height, std::array<std::uint8_t, 4> rgba) {
    TestImage made{};
    made.width = width;
    made.height = height;
    made.bytes.reserve(static_cast<std::size_t>(width) * height * 4U);
    for (std::size_t index = 0U; index < static_cast<std::size_t>(width) * height; ++index) {
        made.bytes.push_back(rgba[2]);
        made.bytes.push_back(rgba[1]);
        made.bytes.push_back(rgba[0]);
        made.bytes.push_back(rgba[3]);
    }
    return made;
}

detail::GroupEffectPlacement placed(std::int64_t left, std::int64_t top, Size size) {
    const detail::GroupEffectPlacement placement{
        .bounds_left = left, .bounds_top = top, .bounds_size = size, .scale = DeviceScale{1.0}};
    return placement;
}

void validation_and_reach() {
    PaintGroupEffect effect{};
    require(valid_paint_group_effect(effect), "an empty effect is valid");
    require(paint_group_effect_reach(effect) == 0.0, "without a blur it reaches nothing");
    effect.blur = 4.0;
    require(valid_paint_group_effect(effect) && paint_group_effect_reach(effect) == 9.0,
            "a blur of 4 reaches 1.5 × 4 + 3 logical units");
    effect.blur = maximum_paint_group_effect_blur + 1.0;
    require(!valid_paint_group_effect(effect), "a blur past the cap is refused");
    effect.blur = std::numeric_limits<double>::quiet_NaN();
    require(!valid_paint_group_effect(effect), "a blur that is not a number is refused");
    effect.blur = 0.0;
    effect.masks.push_back(MaterialMaskLayer{.source = MaterialFillLayer::solid(Color::rgba(0, 0, 0, 128))});
    require(valid_paint_group_effect(effect), "a solid mask is valid");
    const SurfaceMaterial material = paint_group_effect_mask_material(effect);
    require(material.fills.size() == 1U && material.masks == effect.masks, "the mask material is white under the masks");
    PaintGroupEffect imaged{};
    MaterialMaskLayer image_layer{};
    image_layer.source.kind = MaterialFillKind::image;
    imaged.masks.push_back(image_layer);
    require(!valid_paint_group_effect(imaged), "an image mask is refused");
    PaintGroupEffect crowded{};
    crowded.masks.assign(SurfaceMaterial::maximum_mask_layers + 1U, effect.masks[0]);
    require(!valid_paint_group_effect(crowded), "more mask layers than a material holds are refused");
}

// A glyph shadow is the alpha image behind the original glyph. It
// must neither tint opaque ink nor fill the glyph's bounding rectangle.
void alpha_shadow_stage() {
    PaintGroupEffect effect{};
    MaterialDropShadow shadow{.offset = {1.0, 0.0}, .blur_radius = 0.0, .color = Color::rgba(20, 60, 100)};
    effect.drop_shadow.set(shadow);
    require(valid_paint_group_effect(effect) && paint_group_effect_reach(effect) >= 1.0, "a sharp shadow has reach");
    const std::shared_ptr<const PaintGroupEffect> sharp = std::make_shared<const PaintGroupEffect>(effect);
    detail::GroupEffectWork work{};
    const std::array<std::uint8_t, 4> ink{17U, 38U, 72U, 255U};
    const std::array<std::uint8_t, 4> clear{};
    for (const double scale : {1.0, 1.25, 1.5, 2.0, 3.0}) {
        TestImage image = image_of(14U, 8U, clear);
        image.set(4U, 3U, ink);
        image.set(4U, 4U, {16U, 24U, 36U, 128U});
        detail::GroupEffectPlacement placement = placed(0, 0, Size{14.0 / scale, 8.0 / scale});
        placement.scale = DeviceScale{scale};
        require(detail::apply_group_effect(sharp, image.view(), placement, work) == detail::GroupEffectStatus::applied,
                "a contact shadow takes the glyph alpha");
        const std::uint32_t x = 4U + static_cast<std::uint32_t>(std::floor(scale + 0.5));
        require(image.pixel(4U, 3U) == ink && image.pixel(x, 2U) == clear, "ink stays sharp and a clear row stays clear");
        require(image.pixel(x, 3U) == (std::array<std::uint8_t, 4>{20U, 60U, 100U, 255U}),
                "the shadow follows the scaled offset");
        require(image.pixel(x, 4U) == (std::array<std::uint8_t, 4>{10U, 30U, 50U, 128U}),
                "the shadow uses fractional glyph coverage once");
    }
    shadow.offset = {0.0, 0.0};
    shadow.blur_radius = 2.0;
    shadow.color = Color::rgba(255, 255, 255);
    effect.drop_shadow.set(shadow);
    const std::shared_ptr<const PaintGroupEffect> halo = std::make_shared<const PaintGroupEffect>(effect);
    TestImage image = image_of(7U, 7U, clear);
    image.set(3U, 3U, ink);
    const detail::GroupEffectPlacement placement = placed(0, 0, Size{7.0, 7.0});
    require(detail::apply_group_effect(halo, image.view(), placement, work) == detail::GroupEffectStatus::applied,
            "the same storage can blur a later shadow");
    require(image.pixel(3U, 3U) == ink && image.pixel(3U, 0U) == (std::array<std::uint8_t, 4>{2U, 2U, 2U, 2U}),
            "the three-box alpha response spreads beneath the opaque glyph");
    shadow.offset.x = maximum_paint_group_shadow_offset + 1.0;
    effect.drop_shadow.set(shadow);
    const std::vector<std::uint8_t> before = image.bytes;
    require(detail::apply_group_effect(std::make_shared<const PaintGroupEffect>(effect), image.view(), placement, work) ==
                detail::GroupEffectStatus::refused && image.bytes == before,
            "the offset check fails before any stage mutates the group");
    shadow.offset.x = std::numeric_limits<double>::quiet_NaN();
    effect.drop_shadow.set(shadow);
    require(!valid_paint_group_effect(effect), "a non-finite shadow offset is refused");
    shadow.offset.x = 0.0;
    shadow.blur_radius = maximum_paint_group_effect_blur + 1.0;
    effect.drop_shadow.set(shadow);
    require(!valid_paint_group_effect(effect), "a shadow beyond the blur limit is refused");
}

// Independent reference for the logarithmic spread passes. Scan the
// clipped square at every sample, then composite black over white in
// integers. Every image here is small enough for the index sums to fit.
std::array<std::uint8_t, 4> shadow_pixel(const TestImage& image, std::uint32_t x,
                                         std::uint32_t y, std::uint32_t radius) {
    const std::uint32_t first_x = std::max(x, radius) - radius;
    const std::uint32_t first_y = std::max(y, radius) - radius;
    const std::uint32_t end_x = std::min(x + radius + 1U, image.width);
    const std::uint32_t end_y = std::min(y + radius + 1U, image.height);
    std::uint8_t maximum{};
    for (std::uint32_t row = first_y; row < end_y; ++row) {
        for (std::uint32_t column = first_x; column < end_x; ++column) {
            const std::array<std::uint8_t, 4> sample = image.pixel(column, row);
            maximum = std::max(maximum, sample[3]);
        }
    }
    const std::array<std::uint8_t, 4> centre = image.pixel(x, y);
    const std::uint32_t remaining = 255U - centre[3];
    const std::uint8_t white = static_cast<std::uint8_t>((maximum * remaining + 127U) / 255U);
    const std::uint8_t alpha = static_cast<std::uint8_t>(centre[3] + white);
    return {white, white, white, alpha};
}

void check_spread(const TestImage& source, double scale, detail::GroupEffectWork& work) {
    detail::GroupEffectPlacement placement = placed(0, 0, Size{source.width / scale, source.height / scale});
    placement.scale = DeviceScale{scale};
    PaintGroupEffect effect{};
    const MaterialDropShadow shadow{.offset = {}, .blur_radius = 0.0, .color = Color::rgba(255, 255, 255)};
    effect.drop_shadow.set(shadow);
    TestImage image = source;
    for (const double spread : {0.0, 0.5, 1.0, 2.0, 3.0, 4.0, 5.0, 7.5, 8.0}) {
        effect.shadow_spread = spread;
        image.bytes = source.bytes;
        const std::shared_ptr<const PaintGroupEffect> held = std::make_shared<const PaintGroupEffect>(effect);
        require(detail::apply_group_effect(held, image.view(), placement, work) == detail::GroupEffectStatus::applied,
                "the shadow spread fits the alpha work area");
        const std::uint32_t radius = static_cast<std::uint32_t>(std::floor(spread * scale + 0.5));
        require(paint_group_effect_reach(effect) * scale >= radius, "the effect's reach covers every spread pixel");
        for (std::uint32_t row = 0U; row < source.height; ++row) {
            for (std::uint32_t column = 0U; column < source.width; ++column) {
                const std::array<std::uint8_t, 4> expected = shadow_pixel(source, column, row, radius);
                const std::array<std::uint8_t, 4> actual = image.pixel(column, row);
                if (actual != expected) {
                    std::cerr << "spread " << spread << " at " << scale << "x over " << source.width << "x"
                              << source.height << " pixel " << column << "," << row << " expected red/alpha "
                              << static_cast<int>(expected[0]) << "/" << static_cast<int>(expected[3])
                              << " saw " << static_cast<int>(actual[0]) << "/" << static_cast<int>(actual[3]) << '\n';
                    require(false, "the separable spread matches the full square");
                }
            }
        }
    }
}

void spread_stage() {
    PaintGroupEffect effect{};
    effect.shadow_spread = 1.0;
    require(!valid_paint_group_effect(effect), "spread requires a shadow");
    effect.drop_shadow.set(MaterialDropShadow{});
    effect.shadow_spread = maximum_paint_group_shadow_spread + 1.0;
    require(!valid_paint_group_effect(effect), "oversized spread refused");
    effect.shadow_spread = std::numeric_limits<double>::quiet_NaN();
    require(!valid_paint_group_effect(effect), "non-finite spread refused");
    TestImage thin = image_of(1U, 9U, {});
    thin.set(0U, 4U, {0U, 0U, 0U, 138U});
    TestImage field = image_of(29U, 15U, {});
    // At radius four, (2, 0) still sees (0, 1). Steps of one then
    // three would require the intermediate column -1 and miss it.
    field.set(0U, 1U, {0U, 0U, 0U, 45U});
    field.set(7U, 7U, {0U, 0U, 0U, 206U});
    field.set(14U, 7U, {0U, 0U, 0U, 128U});
    field.set(17U, 10U, {0U, 0U, 0U, 255U});
    field.set(28U, 14U, {0U, 0U, 0U, 170U});
    detail::GroupEffectWork work{};
    for (const double scale : {0.5, 1.0, 1.25, 1.5, 2.0, 3.0, 8.0}) {
        check_spread(thin, scale, work);
        check_spread(field, scale, work);
    }
}

void colour_stage() {
    PaintGroupEffect fill{};
    fill.colour_filter = MaterialColourFilter(MaterialColourMatrix::fill(Color::rgba(10, 20, 30)));
    const std::shared_ptr<const PaintGroupEffect> shared = std::make_shared<const PaintGroupEffect>(fill);
    TestImage image = image_of(2U, 1U, {100U, 50U, 25U, 255U});
    image.set(1U, 0U, {64U, 32U, 16U, 128U});
    detail::GroupEffectWork work{};
    require(detail::apply_group_effect(shared, image.view(), placed(0, 0, Size{2.0, 1.0}), work) ==
                detail::GroupEffectStatus::applied,
            "a colour effect applies");
    require(image.pixel(0U, 0U) == (std::array<std::uint8_t, 4>{10U, 20U, 30U, 255U}), "fill replaces the colour");
    // Straight (10, 20, 30) at alpha 128/255, premultiplied and rounded:
    // 10 × 128 / 255 = 5.02, 20 × 128 / 255 = 10.04, 30 × 128 / 255 = 15.06.
    require(image.pixel(1U, 0U) == (std::array<std::uint8_t, 4>{5U, 10U, 15U, 128U}), "and keeps the alpha");
}

void blur_stage() {
    // One opaque white pixel in the middle of 7 × 7; a blur of 2 at scale 1
    // is three boxes of half width 1. Along an axis the passes give, with
    // each average (sum + 1) / 3: 85 85 85, then 28 57 85 57 28, then
    // 9 28 57 66 57 28 9; down the middle column 66 gives 22, then 15 22,
    // then 17 at the centre and 2 at the edge.
    PaintGroupEffect soft{};
    soft.blur = 2.0;
    const std::shared_ptr<const PaintGroupEffect> shared = std::make_shared<const PaintGroupEffect>(soft);
    TestImage image = image_of(7U, 7U, {0U, 0U, 0U, 0U});
    image.set(3U, 3U, {255U, 255U, 255U, 255U});
    detail::GroupEffectWork work{};
    require(detail::apply_group_effect(shared, image.view(), placed(0, 0, Size{7.0, 7.0}), work) ==
                detail::GroupEffectStatus::applied,
            "a blur applies");
    require(image.pixel(3U, 3U) == (std::array<std::uint8_t, 4>{17U, 17U, 17U, 17U}), "the centre keeps 17");
    require(image.pixel(3U, 0U) == (std::array<std::uint8_t, 4>{2U, 2U, 2U, 2U}), "the spread reaches the edge");
    require(image.pixel(0U, 0U) == (std::array<std::uint8_t, 4>{0U, 0U, 0U, 0U}), "the corner stays clear");
    require(image.pixel(3U, 2U) == image.pixel(2U, 3U) && image.pixel(4U, 3U) == image.pixel(3U, 4U),
            "the blur is symmetric");
}

void mask_stage() {
    // A half-alpha solid mask over the bounds (columns 1 and 2 of 4): each
    // channel × 128 / 255, rounded as (v × 128 + 127) / 255; 0 beyond.
    PaintGroupEffect masked{};
    masked.masks.push_back(MaterialMaskLayer{.source = MaterialFillLayer::solid(Color::rgba(0, 0, 0, 128))});
    const std::shared_ptr<const PaintGroupEffect> shared = std::make_shared<const PaintGroupEffect>(masked);
    TestImage image = image_of(4U, 2U, {200U, 100U, 50U, 255U});
    detail::GroupEffectWork work{};
    require(detail::apply_group_effect(shared, image.view(), placed(1, 0, Size{2.0, 2.0}), work) ==
                detail::GroupEffectStatus::applied,
            "a mask applies");
    require(image.pixel(1U, 0U) == (std::array<std::uint8_t, 4>{100U, 50U, 25U, 128U}) &&
                image.pixel(2U, 1U) == (std::array<std::uint8_t, 4>{100U, 50U, 25U, 128U}),
            "within the bounds the mask's alpha weights each channel");
    require(image.pixel(0U, 0U) == (std::array<std::uint8_t, 4>{0U, 0U, 0U, 0U}) &&
                image.pixel(3U, 1U) == (std::array<std::uint8_t, 4>{0U, 0U, 0U, 0U}),
            "beyond the bounds the mask is 0");
    const std::shared_ptr<const PartRaster> first = work.mask;
    TestImage again = image_of(4U, 2U, {200U, 100U, 50U, 255U});
    static_cast<void>(detail::apply_group_effect(shared, again.view(), placed(1, 0, Size{2.0, 2.0}), work));
    require(work.mask == first && again.bytes == image.bytes, "the same effect and size reuse the baked mask");
}

// A rectangle's path, kept alive by its own owner (SharedPaintPath);
// `reversed` winds it the other way.
struct RectPath final {
    std::array<PaintPathVerb, 5> verbs{PaintPathVerb::move_to, PaintPathVerb::line_to, PaintPathVerb::line_to,
                                       PaintPathVerb::line_to, PaintPathVerb::close};
    std::array<Point, 4> points{};
};

SharedPaintPath rect_path(double x, double y, double width, double height, bool reversed) {
    std::shared_ptr<RectPath> held = std::make_shared<RectPath>();
    const Point top_right{x + width, y};
    const Point bottom_left{x, y + height};
    (*held).points[0] = Point{x, y};
    (*held).points[1] = reversed ? bottom_left : top_right;
    (*held).points[2] = Point{x + width, y + height};
    (*held).points[3] = reversed ? top_right : bottom_left;
    const PaintPathView view{std::span<const PaintPathVerb>((*held).verbs.data(), (*held).verbs.size()),
                             std::span<const Point>((*held).points.data(), (*held).points.size())};
    std::shared_ptr<const RectPath> kept = std::move(held);
    const SharedPaintPath shared{std::move(kept), view};
    return shared;
}

PaintGroupMaskShape rect_shape(double x, double y, double width, double height, bool reversed,
                               PolygonFillRule rule) {
    PaintGroupMaskShape shape{};
    shape.path = rect_path(x, y, width, height, reversed);
    shape.rule = rule;
    return shape;
}

// An effect of `mask` alone.
std::shared_ptr<const PaintGroupEffect> effect_of(const PaintGroupMask& mask) {
    PaintGroupEffect effect{};
    effect.vector_mask = std::make_shared<const PaintGroupMask>(mask);
    const std::shared_ptr<const PaintGroupEffect> shared = std::make_shared<const PaintGroupEffect>(effect);
    return shared;
}

// The alpha `effect` leaves at (x, y) on an 8 × 8 opaque white image.
std::uint8_t masked_alpha(const std::shared_ptr<const PaintGroupEffect>& effect, detail::GroupEffectPlacement placement,
                          detail::GroupEffectWork& work, std::uint32_t x, std::uint32_t y) {
    TestImage image = image_of(8U, 8U, {255U, 255U, 255U, 255U});
    require(detail::apply_group_effect(effect, image.view(), placement, work) == detail::GroupEffectStatus::applied,
            "a vector mask applies");
    return image.pixel(x, y)[3];
}

void vector_mask_stage() {
    detail::GroupEffectWork work{};
    const detail::GroupEffectPlacement whole = placed(0, 0, Size{8.0, 8.0});

    // Alpha: the layer's coverage.
    PaintGroupMask left_half{};
    left_half.mode = PaintGroupMaskMode::alpha;
    left_half.shapes.push_back(rect_shape(0.0, 0.0, 4.0, 8.0, false, PolygonFillRule::nonzero));
    const std::shared_ptr<const PaintGroupEffect> alpha = effect_of(left_half);
    require(masked_alpha(alpha, whole, work, 1U, 3U) == 255U && masked_alpha(alpha, whole, work, 6U, 3U) == 0U,
            "an alpha mask keeps what its shapes cover and nothing else");
    require(work.vector_mask.mask == (*alpha).vector_mask, "the drawn mask is kept by identity");

    // Luminance: mid grey weighs every channel by 128 / 255.
    PaintGroupMask grey{};
    grey.mode = PaintGroupMaskMode::luminance;
    grey.shapes.push_back(rect_shape(0.0, 0.0, 8.0, 8.0, false, PolygonFillRule::nonzero));
    grey.shapes[0].colour = Color::rgba(128, 128, 128);
    require(masked_alpha(effect_of(grey), whole, work, 3U, 3U) == 128U, "a luminance mask reads grey as its weight");
    // Luminance reads colour, not coverage: opaque black hides.
    grey.shapes[0].colour = Color::rgba(0, 0, 0);
    require(masked_alpha(effect_of(grey), whole, work, 3U, 3U) == 0U, "a luminance mask hides under black");

    // Coverage: a clip of two overlapping shapes wound against each other
    // is their union (joined into one nonzero path, the overlap would
    // cancel); two clips multiply.
    PaintGroupMask clipped{};
    clipped.mode = PaintGroupMaskMode::coverage;
    PaintGroupMaskClip both{};
    both.shapes.push_back(rect_shape(0.0, 0.0, 6.0, 8.0, false, PolygonFillRule::nonzero));
    both.shapes.push_back(rect_shape(2.0, 0.0, 6.0, 8.0, true, PolygonFillRule::nonzero));
    clipped.clips.push_back(both);
    const std::shared_ptr<const PaintGroupEffect> united = effect_of(clipped);
    require(masked_alpha(united, whole, work, 4U, 4U) == 255U && masked_alpha(united, whole, work, 7U, 4U) == 255U &&
                masked_alpha(united, whole, work, 0U, 4U) == 255U,
            "a clip is the union of its shapes under their own rules");
    PaintGroupMaskClip top{};
    top.shapes.push_back(rect_shape(0.0, 0.0, 8.0, 4.0, false, PolygonFillRule::even_odd));
    PaintGroupMaskClip left{};
    left.shapes.push_back(rect_shape(0.0, 0.0, 4.0, 8.0, false, PolygonFillRule::nonzero));
    PaintGroupMask crossed{};
    crossed.mode = PaintGroupMaskMode::coverage;
    crossed.clips.push_back(top);
    crossed.clips.push_back(left);
    const std::shared_ptr<const PaintGroupEffect> corner = effect_of(crossed);
    require(masked_alpha(corner, whole, work, 1U, 1U) == 255U && masked_alpha(corner, whole, work, 6U, 1U) == 0U &&
                masked_alpha(corner, whole, work, 1U, 6U) == 0U,
            "clips multiply");
    PaintGroupMask nothing{};
    nothing.mode = PaintGroupMaskMode::coverage;
    nothing.clips.push_back(PaintGroupMaskClip{});
    require(masked_alpha(effect_of(nothing), whole, work, 3U, 3U) == 0U, "a clip of no shapes covers nothing");

    // A region: the weight is 0 outside it.
    PaintGroupMask regioned{};
    regioned.mode = PaintGroupMaskMode::coverage;
    regioned.has_region = true;
    regioned.region = std::array<Point, 4>{Point{0.0, 0.0}, Point{2.0, 0.0}, Point{2.0, 2.0}, Point{0.0, 2.0}};
    const std::shared_ptr<const PaintGroupEffect> region = effect_of(regioned);
    require(masked_alpha(region, whole, work, 1U, 1U) == 255U && masked_alpha(region, whole, work, 3U, 3U) == 0U,
            "a region bounds the weight");

    // The bounds' device rectangle scales each axis apart: logical 8 × 8
    // onto 8 × 4 pixels puts the shape's rows 0 to 4 on pixel rows 0 to 2.
    detail::GroupEffectPlacement squashed = whole;
    squashed.device_bounds = Rect{0.0, 0.0, 8.0, 4.0};
    PaintGroupMask upper{};
    upper.mode = PaintGroupMaskMode::alpha;
    upper.shapes.push_back(rect_shape(0.0, 0.0, 8.0, 4.0, false, PolygonFillRule::nonzero));
    const std::shared_ptr<const PaintGroupEffect> squash = effect_of(upper);
    require(masked_alpha(squash, squashed, work, 1U, 1U) == 255U && masked_alpha(squash, squashed, work, 1U, 3U) == 0U,
            "the mask follows the bounds' device rectangle on each axis");

    // A gradient layer: opaque white at the start fading to transparent.
    struct Ramp final {
        std::array<float, 2> offsets{0.0F, 1.0F};
        std::array<std::uint32_t, gradient_ramp_steps + 1U> samples{};
    };
    std::shared_ptr<Ramp> ramp = std::make_shared<Ramp>();
    for (std::uint32_t step = 0U; step <= gradient_ramp_steps; ++step) {
        const std::uint32_t level = 255U - (255U * step + gradient_ramp_steps / 2U) / gradient_ramp_steps;
        (*ramp).samples[step] = (level << 24U) | (level << 16U) | (level << 8U) | level;
    }
    PaintGroupMask faded{};
    faded.mode = PaintGroupMaskMode::alpha;
    faded.shapes.push_back(rect_shape(0.0, 0.0, 8.0, 8.0, false, PolygonFillRule::nonzero));
    PaintGroupMaskGradient& gradient = faded.shapes[0].gradient;
    gradient.kind = PreparedGradientKind::linear;
    gradient.start = Point{0.0, 0.0};
    gradient.end = Point{8.0, 0.0};
    gradient.ramp = PreparedGradientRamp{ramp, std::span<const float>((*ramp).offsets.data(), 2U),
                                         std::span<const std::uint32_t>((*ramp).samples.data(), (*ramp).samples.size())};
    const std::shared_ptr<const PaintGroupEffect> fade = effect_of(faded);
    const std::uint8_t start = masked_alpha(fade, whole, work, 0U, 4U);
    const std::uint8_t middle = masked_alpha(fade, whole, work, 4U, 4U);
    const std::uint8_t end = masked_alpha(fade, whole, work, 7U, 4U);
    require(start > 220U && middle > 100U && middle < 150U && end < 40U, "a gradient shape weighs along its ramp");

    // An invalid mask is refused and changes no pixel.
    PaintGroupMask broken = left_half;
    broken.shapes[0].opacity = std::numeric_limits<double>::quiet_NaN();
    require(!valid_paint_group_mask(broken), "a shape of no opacity is not valid");
    TestImage image = image_of(8U, 8U, {255U, 255U, 255U, 255U});
    const std::vector<std::uint8_t> before = image.bytes;
    require(detail::apply_group_effect(effect_of(broken), image.view(), whole, work) ==
                    detail::GroupEffectStatus::refused &&
                image.bytes == before,
            "an invalid vector mask is refused and changes no pixel");
}

void refusals() {
    detail::GroupEffectWork work{};
    TestImage image = image_of(2U, 2U, {10U, 20U, 30U, 255U});
    const std::vector<std::uint8_t> before = image.bytes;
    require(detail::apply_group_effect(nullptr, image.view(), placed(0, 0, Size{2.0, 2.0}), work) ==
                detail::GroupEffectStatus::refused,
            "no effect is refused");
    PaintGroupEffect invalid{};
    invalid.blur = -1.0;
    invalid.colour_filter = MaterialColourFilter(MaterialColourMatrix::fill(Color::rgba(1, 2, 3)));
    require(detail::apply_group_effect(std::make_shared<const PaintGroupEffect>(invalid), image.view(),
                                       placed(0, 0, Size{2.0, 2.0}), work) == detail::GroupEffectStatus::refused,
            "an invalid effect is refused");
    PaintGroupEffect valid{};
    valid.colour_filter = MaterialColourFilter(MaterialColourMatrix::fill(Color::rgba(1, 2, 3)));
    detail::GroupEffectImage short_rows = image.view();
    short_rows.row_bytes = 4U;
    require(detail::apply_group_effect(std::make_shared<const PaintGroupEffect>(valid), short_rows,
                                       placed(0, 0, Size{2.0, 2.0}), work) == detail::GroupEffectStatus::refused,
            "rows narrower than the image are refused");
    detail::GroupEffectImage truncated = image.view();
    truncated.pixels = truncated.pixels.first(12U);
    require(detail::apply_group_effect(std::make_shared<const PaintGroupEffect>(valid), truncated,
                                       placed(0, 0, Size{2.0, 2.0}), work) == detail::GroupEffectStatus::refused,
            "an image past its span is refused");
    require(image.bytes == before, "a refusal changes no pixel");
}

} // namespace

int main() {
    validation_and_reach();
    alpha_shadow_stage();
    spread_stage();
    colour_stage();
    blur_stage();
    mask_stage();
    vector_mask_stage();
    refusals();
    std::cout << "group effects: validation, reach, colour, blur, mask, vector mask and refusals passed\n";
    return EXIT_SUCCESS;
}
