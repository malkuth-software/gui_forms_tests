#pragma once

// The shadow route (README.md, "Painter kinds"): what gui_forms' frame route
// (src/render/frame/frame_kernel.cpp, draw_shadow) does with a shadow item,
// written against the same FrameKernelInput so the lab proves the code the
// route runs.
//
// The old painter's draws it reproduces (SkiaRaster::draw_box_shadow and
// draw_inset_box_shadow, Skia's blur mask filter of sigma blur / 2 device
// pixels whatever the scale):
// - outer: the rectangle moved by the offset and grown by the spread, its
//   corners grown by the spread (none below zero), blurred;
// - inset: under the rectangle's antialiased rounded clip, the even-odd
//   complement of the hole (the rectangle moved by the offset and shrunk by
//   the spread, its corners shrunk by it) within a rectangle wide enough that
//   its edge never shows, blurred (the route's is narrower than the
//   painter's, still beyond the blur's reach into the clip).
// The painter takes one radius (the top-left); the route takes the payload's
// four, so the two agree where the four are equal. An unblurred shadow (blur
// 0) is left to the painter (shadow_route_takes).

#include "src/render/frame/frame_kernel.hpp"

#include "stx_skia/blit_kernels.hpp"
#include "stx_skia/shadow_kernels.hpp"

#include "include/core/SkMatrix.h"
#include "include/core/SkRRect.h"
#include "include/core/SkRect.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace gui_forms_tests::kernel_lab {

// A rounded rectangle in own coordinates, each corner `grow` larger (held at
// zero) and at most half the shorter side (to_sk_rrect's hold).
inline SkRRect shadow_rrect(const gui_forms::Rect rect, const gui_forms::PaintCornerRadii& radii,
                            const double grow) noexcept {
    const double limit = std::max(0.0, std::min(rect.width, rect.height) * 0.5);
    const std::array<double, 4> written{radii.top_left, radii.top_right, radii.bottom_right, radii.bottom_left};
    std::array<SkVector, 4> held{};
    for (std::size_t index = 0U; index < held.size(); ++index) {
        const float radius = static_cast<float>(std::clamp(written[index] + grow, 0.0, limit));
        held[index] = SkVector::Make(radius, radius);
    }
    SkRRect result;
    result.setRectRadii(SkRect::MakeXYWH(static_cast<float>(rect.x), static_cast<float>(rect.y),
                                         static_cast<float>(rect.width), static_cast<float>(rect.height)),
                        held.data());
    return result;
}

// A clip edge on whole pixels, halves upward (the painter's aliased clip).
inline double shadow_snap(const double edge) noexcept { return std::floor(edge + 0.5); }

// Whether the route takes the shadow: a map that scales both axes up, a
// finite rectangle that is not empty, a colour that shows, a positive finite
// blur.
inline bool shadow_route_takes(const gui_forms::render::frame::FrameKernelInput& in) noexcept {
    return in.map_a > 0.0 && in.map_d > 0.0 && in.axis_aligned && !in.shaped_clip && in.rect.finite() &&
           !in.rect.empty() && in.colour.alpha != 0U && std::isfinite(in.shadow_blur) && in.shadow_blur > 0.0 &&
           std::isfinite(in.shadow_spread) && std::isfinite(in.shadow_offset.x) && std::isfinite(in.shadow_offset.y);
}

// Where a kept shadow's coverage goes: `mask` over the device pixels `box`.
struct KeptMask final {
    std::vector<std::uint8_t>* mask{};
    SkIRect box{};
};

// One shadow kernel call for the item `in`: drawn onto `target` under
// `clip` (bounds `clip_bounds`), or, given `kept`, its coverage made over
// (*kept).box (clip_bounds then that box).
inline stx_skia::shadow::ShadowStatus shadow_route_call(const gui_forms::render::frame::FrameKernelInput& in,
                                                        const stx_skia::blit::BlitTarget& target,
                                                        const stx_skia::blit::BlitClip& clip,
                                                        const SkIRect& clip_bounds, const SkMatrix& matrix,
                                                        const KeptMask* const kept,
                                                        stx_skia::shadow::ShadowScratch& scratch) {
    namespace blit = stx_skia::blit;
    namespace shadow = stx_skia::shadow;
    const float sigma = static_cast<float>(in.shadow_blur * 0.5);
    const blit::StraightColour colour{in.colour.red, in.colour.green, in.colour.blue, in.colour.alpha};
    const gui_forms::Rect rect = in.rect;
    const double spread = in.shadow_spread;
    const gui_forms::Point offset = in.shadow_offset;
    if (!in.inset) {
        const gui_forms::Rect grown{rect.x + offset.x - spread, rect.y + offset.y - spread, rect.width + spread * 2.0,
                                    rect.height + spread * 2.0};
        if (grown.empty()) return shadow::ShadowStatus::nothing;
        const std::optional<SkRRect> device = shadow_rrect(grown, in.radii, spread).transform(matrix);
        if (!device.has_value()) return shadow::ShadowStatus::invalid;
        const shadow::OuterShadow outer{*device, sigma, colour};
        if (kept != nullptr) {
            return shadow::outer_shadow_coverage((*kept).box, outer, *(*kept).mask,
                                                 static_cast<std::size_t>((*kept).box.width()), scratch);
        }
        return shadow::draw_outer_shadow(target, clip, clip_bounds, outer, scratch);
    }
    const gui_forms::Rect hole{rect.x + offset.x + spread, rect.y + offset.y + spread, rect.width - spread * 2.0,
                               rect.height - spread * 2.0};
    // The outer rectangle need only lie beyond everything the blur carries
    // into the clip: the hole and the blur's margin (the painter's reach,
    // max(w, h) + |offset| + |spread| + 3 blur + 1, is far wider; its edges
    // never show either way, and a narrower one keeps Skia's nine-patch
    // small).
    const double margin =
        static_cast<double>(shadow::box_blur_margin(sigma) + 2) / std::min(in.map_a, in.map_d);
    const double reach = std::abs(offset.x) + std::abs(offset.y) + std::abs(spread) + margin + 1.0;
    const SkRect outside = SkRect::MakeXYWH(static_cast<float>(rect.x - reach), static_cast<float>(rect.y - reach),
                                            static_cast<float>(rect.width + reach * 2.0),
                                            static_cast<float>(rect.height + reach * 2.0));
    const std::optional<SkRRect> device_clip = shadow_rrect(rect, in.radii, 0.0).transform(matrix);
    std::optional<SkRRect> device_hole = SkRRect{};
    if (!hole.empty()) device_hole = shadow_rrect(hole, in.radii, -spread).transform(matrix);
    if (!device_clip.has_value() || !device_hole.has_value()) return shadow::ShadowStatus::invalid;
    const shadow::InsetShadow inset{*device_clip, *device_hole, matrix.mapRect(outside), sigma, colour};
    if (kept != nullptr) {
        return shadow::inset_shadow_coverage((*kept).box, inset, *(*kept).mask,
                                             static_cast<std::size_t>((*kept).box.width()), scratch);
    }
    return shadow::draw_inset_shadow(target, clip, clip_bounds, inset, scratch);
}

// Draws the shadow item `in` onto `target` within its clip (snapped to whole
// pixels, as the painter's aliased clip is). True when drawn, nothing
// reached included; false when the route does not take it or the kernel
// refused it, nothing then written. Reserves `scratch` as the kernel asks.
inline bool draw_shadow_route(const gui_forms::render::frame::FrameKernelInput& in,
                              const gui_forms::render::frame::FrameTarget& target,
                              stx_skia::shadow::ShadowScratch& scratch) {
    namespace blit = stx_skia::blit;
    namespace shadow = stx_skia::shadow;
    if (!shadow_route_takes(in)) return false;
    const double clip_left = std::max(0.0, shadow_snap(in.clip.x));
    const double clip_top = std::max(0.0, shadow_snap(in.clip.y));
    const double clip_right = std::min(static_cast<double>(target.width), shadow_snap(in.clip.x + in.clip.width));
    const double clip_bottom = std::min(static_cast<double>(target.height), shadow_snap(in.clip.y + in.clip.height));
    if (clip_right <= clip_left || clip_bottom <= clip_top) return true;
    const blit::PixelRect clip_pixels{static_cast<std::int64_t>(clip_left), static_cast<std::int64_t>(clip_top),
                                      static_cast<std::int64_t>(clip_right), static_cast<std::int64_t>(clip_bottom)};
    const SkIRect clip_bounds = SkIRect::MakeLTRB(static_cast<std::int32_t>(clip_left),
                                                  static_cast<std::int32_t>(clip_top),
                                                  static_cast<std::int32_t>(clip_right),
                                                  static_cast<std::int32_t>(clip_bottom));
    const SkMatrix matrix = SkMatrix::MakeAll(static_cast<float>(in.map_a), 0.0F, static_cast<float>(in.map_e), 0.0F,
                                              static_cast<float>(in.map_d), static_cast<float>(in.map_f), 0.0F, 0.0F,
                                              1.0F);
    const blit::BlitTarget blit_target{target.pixels, target.row_bytes, target.width, target.height, target.opaque};
    const blit::BlitClip clip = blit::clip_of_pixels(clip_pixels);
    // A call that needs more scratch says how much; a route that needs more
    // after it (a second mask) asks again.
    for (int attempt = 0; attempt < 4; ++attempt) {
        const shadow::ShadowStatus status =
            shadow_route_call(in, blit_target, clip, clip_bounds, matrix, nullptr, scratch);
        if (status == shadow::ShadowStatus::drawn || status == shadow::ShadowStatus::nothing) return true;
        if (status != shadow::ShadowStatus::scratch_too_small) return false;
        scratch.reserve(scratch.needed_pixels(), scratch.needed_side());
    }
    return false;
}

// The kept form: the shadow's coverage over `box` (device pixels), made
// once, as gui_forms' keeper makes it when the picture is written
// (paint_product_maker_skia.cpp, shadow_coverage). True when made.
inline bool make_kept_shadow(const gui_forms::render::frame::FrameKernelInput& in, const SkIRect& box,
                             std::vector<std::uint8_t>& mask, stx_skia::shadow::ShadowScratch& scratch) {
    namespace shadow = stx_skia::shadow;
    if (!shadow_route_takes(in) || box.isEmpty()) return false;
    mask.assign(static_cast<std::size_t>(box.width()) * static_cast<std::size_t>(box.height()), 0U);
    const SkMatrix matrix = SkMatrix::MakeAll(static_cast<float>(in.map_a), 0.0F, static_cast<float>(in.map_e), 0.0F,
                                              static_cast<float>(in.map_d), static_cast<float>(in.map_f), 0.0F, 0.0F,
                                              1.0F);
    KeptMask out{&mask, box};
    for (int attempt = 0; attempt < 4; ++attempt) {
        const shadow::ShadowStatus status =
            shadow_route_call(in, stx_skia::blit::BlitTarget{}, stx_skia::blit::BlitClip{}, box, matrix, &out, scratch);
        if (status == shadow::ShadowStatus::drawn || status == shadow::ShadowStatus::nothing) return true;
        if (status != shadow::ShadowStatus::scratch_too_small) return false;
        scratch.reserve(scratch.needed_pixels(), scratch.needed_side());
    }
    return false;
}

// A kept shadow drawn: its mask blended in its colour within the item's
// clip (snapped as the painter's is), the frame's whole work.
inline bool blend_kept_shadow(const gui_forms::render::frame::FrameKernelInput& in, const SkIRect& box,
                              const std::vector<std::uint8_t>& mask,
                              const gui_forms::render::frame::FrameTarget& target) {
    namespace blit = stx_skia::blit;
    const double clip_left = std::max(0.0, shadow_snap(in.clip.x));
    const double clip_top = std::max(0.0, shadow_snap(in.clip.y));
    const double clip_right = std::min(static_cast<double>(target.width), shadow_snap(in.clip.x + in.clip.width));
    const double clip_bottom = std::min(static_cast<double>(target.height), shadow_snap(in.clip.y + in.clip.height));
    if (clip_right <= clip_left || clip_bottom <= clip_top) return true;
    const blit::BlitClip clip = blit::clip_of_pixels(
        blit::PixelRect{static_cast<std::int64_t>(clip_left), static_cast<std::int64_t>(clip_top),
                        static_cast<std::int64_t>(clip_right), static_cast<std::int64_t>(clip_bottom)});
    const blit::BlitTarget blit_target{target.pixels, target.row_bytes, target.width, target.height, target.opaque};
    blit::CoverageRow row{};
    row.coverage = blit::CoverageSource{std::span<const std::uint8_t>(mask.data(), mask.size()),
                                        static_cast<std::uint32_t>(box.width()),
                                        static_cast<std::uint32_t>(box.height()),
                                        static_cast<std::size_t>(box.width()), box.left(), box.top()};
    row.colour = blit::StraightColour{in.colour.red, in.colour.green, in.colour.blue, in.colour.alpha};
    return blit::blend_coverage(blit_target, clip, std::span<const blit::CoverageRow>(&row, 1U)) ==
           blit::BlitStatus::success;
}

} // namespace gui_forms_tests::kernel_lab
