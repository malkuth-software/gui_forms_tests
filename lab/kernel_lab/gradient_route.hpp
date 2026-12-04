#pragma once

// The gradient route (README.md, "Painter kinds"): what gui_forms' frame route
// (src/render/frame/frame_kernel.cpp, draw_gradient) does with a gradient
// item, written here against the same FrameKernelInput so the lab proves the
// code the route runs. The route copy differs only in where the scratch and
// the radii live (the base's input has no gradient_radii: the caller passes
// them).
//
// The old painter's draw it reproduces (SkiaRaster, generate_paint_item's
// fill_gradient): the item's box snapped to whole device pixels (L-Q8) and
// filled without antialiasing for a linear or a conic gradient; for a radial
// or a focal one, the snapped box as a hard clip and the box itself drawn
// antialiased within it; a rounded outline as an antialiased clip around
// either. The colours come from the stops interpolated in linear light
// (interpolate_linear_light, BLENDING_RULE.md section 3), sampled
// gradient::ramp_steps times per span.

#include "src/render/frame/frame_kernel.hpp"

#include "gui_forms/types/linear_light/linear_light.hpp"
#include "stx_skia/blit_kernels.hpp"
#include "stx_skia/generator_kernels.hpp"
#include "stx_skia/gradient_kernels.hpp"

#include "include/core/SkMatrix.h"
#include "include/core/SkRRect.h"
#include "include/core/SkRect.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <optional>
#include <span>
#include <vector>

namespace gui_forms_tests::kernel_lab {

struct GradientRouteScratch final {
    stx_skia::kernels::CoverageScratch outline{};
    std::vector<std::uint8_t> box{};
    std::vector<std::uint8_t> combined{};
    std::array<float, gui_forms::maximum_gradient_stops> offsets{};
    std::array<std::uint32_t, stx_skia::gradient::ramp_sample_count(gui_forms::maximum_gradient_stops)> samples{};
};

// L-Q8: a device edge rounds to the nearest whole pixel, halves upward.
inline double gradient_snap(const double edge) noexcept { return std::floor(edge + 0.5); }

inline std::uint32_t gradient_ramp_word(const gui_forms::Color colour) noexcept {
    return stx_skia::blit::premultiplied_word(
        stx_skia::blit::StraightColour{colour.red, colour.green, colour.blue, colour.alpha});
}

// The ramp of `stops` (valid: 1 to maximum_gradient_stops, offsets in order
// within [0, 1]) into the scratch.
inline stx_skia::gradient::Ramp gradient_ramp(const std::span<const gui_forms::GradientStop> stops,
                                              GradientRouteScratch& scratch) noexcept {
    namespace gradient = stx_skia::gradient;
    for (std::size_t index = 0U; index < stops.size(); ++index) {
        scratch.offsets[index] = static_cast<float>(stops[index].offset);
    }
    std::size_t sample = 0U;
    if (stops.size() == 1U) {
        scratch.samples[sample++] = gradient_ramp_word(stops[0].color);
    }
    for (std::size_t span = 0U; span + 1U < stops.size(); ++span) {
        for (std::uint32_t step = 0U; step <= gradient::ramp_steps; ++step) {
            const std::uint32_t weight =
                gui_forms::linear_light_weight(static_cast<double>(step) / static_cast<double>(gradient::ramp_steps));
            scratch.samples[sample++] =
                gradient_ramp_word(gui_forms::interpolate_linear_light(stops[span].color, stops[span + 1U].color, weight));
        }
    }
    return gradient::Ramp{std::span<const float>(scratch.offsets.data(), stops.size()),
                          std::span<const std::uint32_t>(scratch.samples.data(), sample)};
}

// The field taking a device pixel's centre into the gradient's own space,
// the item's map x' = a x + e, y' = d y + f undone first.
inline stx_skia::gradient::Field gradient_field(const gui_forms::render::frame::FrameKernelInput& in,
                                                const gui_forms::Size radii) noexcept {
    namespace gradient = stx_skia::gradient;
    using gui_forms::detail::PaintGradientKind;
    gradient::Field field{};
    switch (in.spread) {
    case gui_forms::GradientSpreadMode::pad: field.spread = gradient::Spread::pad; break;
    case gui_forms::GradientSpreadMode::repeat: field.spread = gradient::Spread::repeat; break;
    case gui_forms::GradientSpreadMode::reflect: field.spread = gradient::Spread::reflect; break;
    }
    // Own coordinates of device x: (x - e) / a.
    const double own_x0 = -in.map_e / in.map_a;
    const double own_y0 = -in.map_f / in.map_d;
    const gui_forms::Point start = in.gradient_start;
    switch (in.gradient) {
    case PaintGradientKind::linear: {
        const double dx = in.gradient_end.x - start.x;
        const double dy = in.gradient_end.y - start.y;
        const double length = dx * dx + dy * dy;
        field.shape = gradient::Shape::linear;
        field.ux = dx / (in.map_a * length);
        field.uy = dy / (in.map_d * length);
        field.u0 = ((own_x0 - start.x) * dx + (own_y0 - start.y) * dy) / length;
        field.vx = 0.0;
        field.vy = 0.0;
        field.v0 = 0.0;
        break;
    }
    case PaintGradientKind::radial:
    case PaintGradientKind::focal: {
        field.shape = in.gradient == PaintGradientKind::radial ? gradient::Shape::radial : gradient::Shape::focal;
        field.ux = 1.0 / (in.map_a * radii.width);
        field.uy = 0.0;
        field.u0 = (own_x0 - start.x) / radii.width;
        field.vx = 0.0;
        field.vy = 1.0 / (in.map_d * radii.height);
        field.v0 = (own_y0 - start.y) / radii.height;
        if (field.shape == gradient::Shape::focal) {
            field.focus_u = (in.gradient_end.x - start.x) / radii.width;
            field.focus_v = (in.gradient_end.y - start.y) / radii.height;
        }
        break;
    }
    case PaintGradientKind::conic: {
        // The angle from the start angle (degrees, in gradient_radius),
        // clockwise on the y-down surface: the place turned back by it.
        const double turn = std::fmod(in.gradient_radius, 360.0) * (std::numbers::pi / 180.0);
        const double c = std::cos(turn);
        const double s = std::sin(turn);
        field.shape = gradient::Shape::conic;
        field.spread = gradient::Spread::pad;
        field.ux = c / in.map_a;
        field.uy = s / in.map_d;
        field.u0 = c * (own_x0 - start.x) + s * (own_y0 - start.y);
        field.vx = -s / in.map_a;
        field.vy = c / in.map_d;
        field.v0 = -s * (own_x0 - start.x) + c * (own_y0 - start.y);
        break;
    }
    }
    return field;
}

// Whether the route takes the gradient: a map that scales both axes up, a
// finite rectangle, stops the painter draws, a linear gradient of some
// length, radii and a focus the painter draws.
inline bool gradient_route_takes(const gui_forms::render::frame::FrameKernelInput& in,
                                 const gui_forms::Size radii) noexcept {
    using gui_forms::detail::PaintGradientKind;
    if (!(in.map_a > 0.0) || !(in.map_d > 0.0) || !in.axis_aligned || in.shaped_clip || !in.rect.finite() ||
        in.rect.empty() || !gui_forms::valid_gradient_stops(in.stops)) {
        return false;
    }
    switch (in.gradient) {
    case PaintGradientKind::linear: {
        const double dx = in.gradient_end.x - in.gradient_start.x;
        const double dy = in.gradient_end.y - in.gradient_start.y;
        return std::isfinite(dx) && std::isfinite(dy) && dx * dx + dy * dy > 0.0;
    }
    case PaintGradientKind::radial:
        return radii.width > 0.0 && radii.height > 0.0 && std::isfinite(radii.width) && std::isfinite(radii.height);
    case PaintGradientKind::focal: {
        if (!(radii.width > 0.0 && radii.height > 0.0)) return false;
        const double u = (in.gradient_end.x - in.gradient_start.x) / radii.width;
        const double v = (in.gradient_end.y - in.gradient_start.y) / radii.height;
        return u * u + v * v < 1.0;
    }
    case PaintGradientKind::conic: return std::isfinite(in.gradient_radius);
    }
    return false;
}

// Coverage the scratch made over `area`, or none.
inline std::optional<stx_skia::kernels::CoverageView> made_coverage(
    const stx_skia::kernels::GeneratorStatus status, const stx_skia::kernels::CoverageScratch& scratch) noexcept {
    if (status != stx_skia::kernels::GeneratorStatus::written) return std::nullopt;
    return scratch.view();
}

// SkAlphaMul's scale of `value` by a 0..256 fraction.
[[nodiscard]] inline std::uint32_t antialiased_scale(const std::uint32_t value, const std::int32_t scale256) noexcept {
    return (value * static_cast<std::uint32_t>(scale256)) >> 8U;
}

// A 24.8 fixed-point edge of a device coordinate (SkScalarToFixed, then
// rounded to 1/256).
[[nodiscard]] inline std::int32_t antialiased_dot8(const float value) noexcept {
    const std::int32_t fixed = static_cast<std::int32_t>(value * 65536.0F);
    return (fixed + 0x80) >> 8;
}

// The antialiased box's coverage plane over `area`.
struct AntialiasedPlane final {
    SkIRect area{};
    std::uint8_t* out{};
};

inline void antialiased_put(const AntialiasedPlane& plane, const std::int32_t x, const std::int32_t y,
                     const std::int32_t height, const std::uint32_t alpha) noexcept {
    const SkIRect& area = plane.area;
    if (x < area.left() || x >= area.right()) return;
    for (std::int32_t row = std::max(y, area.top()); row < std::min(y + height, area.bottom()); ++row) {
        plane.out[static_cast<std::size_t>(row - area.top()) * static_cast<std::size_t>(area.width()) +
                  static_cast<std::size_t>(x - area.left())] = static_cast<std::uint8_t>(std::min(alpha, 255U));
    }
}

// One row of the box from left_edge to right_edge (24.8) at `alpha`.
inline void antialiased_scanline(const AntialiasedPlane& plane, const std::int32_t left_edge, const std::int32_t row,
                          const std::int32_t right_edge, const std::uint32_t alpha) noexcept {
    if ((left_edge >> 8) == ((right_edge - 1) >> 8)) {
        antialiased_put(plane, left_edge >> 8, row, 1, antialiased_scale(alpha, right_edge - left_edge));
        return;
    }
    std::int32_t left = left_edge >> 8;
    if ((left_edge & 0xFF) != 0) {
        antialiased_put(plane, left, row, 1, antialiased_scale(alpha, 256 - (left_edge & 0xFF)));
        ++left;
    }
    const std::int32_t right = right_edge >> 8;
    for (std::int32_t x = left; x < right; ++x) antialiased_put(plane, x, row, 1, alpha);
    if ((right_edge & 0xFF) != 0) antialiased_put(plane, right, row, 1, antialiased_scale(alpha, right_edge & 0xFF));
}

// Skia's antialiased rectangle (SkScan::AntiFillRect under a rectangular
// clip, SkScan_Antihair.cpp's antifilldot8): `device` within the whole
// pixels `area`, its edges in 24.8 fixed point, a partial row or column
// covered by its fraction of 256, into `plane` (area.width() bytes a row).
// False when nothing is covered.
[[nodiscard]] inline bool antialiased_rect_into(SkRect device, const SkIRect& area, std::vector<std::uint8_t>& plane) {
    plane.assign(static_cast<std::size_t>(area.width()) * static_cast<std::size_t>(area.height()), 0U);
    if (!device.intersect(SkRect::Make(area))) return false;
    const std::int32_t left_edge = antialiased_dot8(device.left());
    const std::int32_t top_edge = antialiased_dot8(device.top());
    const std::int32_t right_edge = antialiased_dot8(device.right());
    const std::int32_t bottom_edge = antialiased_dot8(device.bottom());
    if (left_edge >= right_edge || top_edge >= bottom_edge) return false;
    const AntialiasedPlane out{area, plane.data()};
    std::int32_t top = top_edge >> 8;
    if (top == ((bottom_edge - 1) >> 8)) {
        antialiased_scanline(out, left_edge, top, right_edge, static_cast<std::uint32_t>(bottom_edge - top_edge - 1));
        return true;
    }
    if ((top_edge & 0xFF) != 0) {
        antialiased_scanline(out, left_edge, top, right_edge, static_cast<std::uint32_t>(256 - (top_edge & 0xFF)));
        ++top;
    }
    const std::int32_t bottom = bottom_edge >> 8;
    const std::int32_t height = bottom - top;
    if (height > 0) {
        std::int32_t left = left_edge >> 8;
        if (left == ((right_edge - 1) >> 8)) {
            antialiased_put(out, left, top, height, static_cast<std::uint32_t>(right_edge - left_edge - 1));
        } else {
            if ((left_edge & 0xFF) != 0) {
                antialiased_put(out, left, top, height, static_cast<std::uint32_t>(256 - (left_edge & 0xFF)));
                ++left;
            }
            const std::int32_t right = right_edge >> 8;
            for (std::int32_t x = left; x < right; ++x) antialiased_put(out, x, top, height, 255U);
            if ((right_edge & 0xFF) != 0) {
                antialiased_put(out, right, top, height, static_cast<std::uint32_t>(right_edge & 0xFF));
            }
        }
    }
    if ((bottom_edge & 0xFF) != 0) {
        antialiased_scanline(out, left_edge, bottom, right_edge, static_cast<std::uint32_t>(bottom_edge & 0xFF));
    }
    return true;
}

// A coverage view's byte at device (x, y); 0 outside it.
[[nodiscard]] inline std::uint32_t coverage_at(const stx_skia::kernels::CoverageView& view, const std::int32_t x,
                                        const std::int32_t y) noexcept {
    if (x < view.left || y < view.top || x >= view.left + view.width || y >= view.top + view.height) return 0U;
    return view.pixels[static_cast<std::size_t>(y - view.top) * view.row_bytes + static_cast<std::size_t>(x - view.left)];
}

// Draws the gradient item `in` (its radial radii `radii`, its ramp `ramp`,
// made once with the item: gradient_ramp, as gui_forms' writer keeps it in
// the payload) onto `target` within its clip. True when drawn, nothing
// reached included; false when the route does not take it or a kernel
// refused it, nothing then written.
inline bool draw_gradient_route(const gui_forms::render::frame::FrameKernelInput& in, const gui_forms::Size radii,
                                const stx_skia::gradient::Ramp& ramp,
                                const gui_forms::render::frame::FrameTarget& target, GradientRouteScratch& scratch) {
    namespace blit = stx_skia::blit;
    namespace kernels = stx_skia::kernels;
    namespace gradient = stx_skia::gradient;
    using gui_forms::detail::PaintGradientKind;
    if (!gradient_route_takes(in, radii)) return false;
    // The snapped box, within the snapped clip and the target.
    const gui_forms::Rect rect = in.rect;
    const double left = gradient_snap(rect.x * in.map_a + in.map_e);
    const double top = gradient_snap(rect.y * in.map_d + in.map_f);
    const double right = gradient_snap((rect.x + rect.width) * in.map_a + in.map_e);
    const double bottom = gradient_snap((rect.y + rect.height) * in.map_d + in.map_f);
    const double clip_left = std::max(0.0, gradient_snap(in.clip.x));
    const double clip_top = std::max(0.0, gradient_snap(in.clip.y));
    const double clip_right = std::min(static_cast<double>(target.width), gradient_snap(in.clip.x + in.clip.width));
    const double clip_bottom = std::min(static_cast<double>(target.height), gradient_snap(in.clip.y + in.clip.height));
    const blit::PixelRect clip_pixels{static_cast<std::int64_t>(clip_left), static_cast<std::int64_t>(clip_top),
                                      static_cast<std::int64_t>(std::max(clip_left, clip_right)),
                                      static_cast<std::int64_t>(std::max(clip_top, clip_bottom))};
    blit::PixelRect area{static_cast<std::int64_t>(std::max(left, clip_left)),
                         static_cast<std::int64_t>(std::max(top, clip_top)),
                         static_cast<std::int64_t>(std::min(right, clip_right)),
                         static_cast<std::int64_t>(std::min(bottom, clip_bottom))};
    if (area.right <= area.left || area.bottom <= area.top) return true;
    const SkIRect sk_area = SkIRect::MakeLTRB(static_cast<std::int32_t>(area.left), static_cast<std::int32_t>(area.top),
                                              static_cast<std::int32_t>(area.right),
                                              static_cast<std::int32_t>(area.bottom));
    const std::size_t area_pixels = static_cast<std::size_t>(sk_area.width()) * static_cast<std::size_t>(sk_area.height());
    const kernels::DeviceMap map{static_cast<float>(in.map_a), static_cast<float>(in.map_d),
                                 static_cast<float>(in.map_e), static_cast<float>(in.map_f)};
    const SkRect own = SkRect::MakeXYWH(static_cast<float>(rect.x), static_cast<float>(rect.y),
                                        static_cast<float>(rect.width), static_cast<float>(rect.height));
    // A rounded outline: the antialiased clip of its corners, each at most
    // half the shorter side (to_sk_rrect_corners).
    const gui_forms::PaintCornerRadii& corners = in.radii;
    const bool rounded = in.verbs.empty() && (corners.top_left > 0.0 || corners.top_right > 0.0 ||
                                              corners.bottom_right > 0.0 || corners.bottom_left > 0.0);
    std::optional<kernels::CoverageView> outline{};
    if (rounded) {
        const double limit = std::max(0.0, std::min(rect.width, rect.height) * 0.5);
        const std::array<double, 4> written{corners.top_left, corners.top_right, corners.bottom_right,
                                            corners.bottom_left};
        std::array<SkVector, 4> held{};
        for (std::size_t index = 0U; index < held.size(); ++index) {
            const float radius = static_cast<float>(std::clamp(written[index], 0.0, limit));
            held[index] = SkVector::Make(radius, radius);
        }
        SkRRect shape;
        shape.setRectRadii(own, held.data());
        scratch.outline.reserve(area_pixels, 0U);
        const kernels::GeneratorStatus status =
            kernels::rrect_coverage(map, shape, kernels::Edges::antialiased, sk_area, scratch.outline);
        if (status == kernels::GeneratorStatus::nothing) return true;
        outline = made_coverage(status, scratch.outline);
        if (!outline.has_value()) return false;
    }
    // A radial or focal gradient's box drawn antialiased within the snapped
    // one: partial pixels where its device edges are not whole.
    std::optional<kernels::CoverageView> box{};
    const bool ellipse_space = in.gradient == PaintGradientKind::radial || in.gradient == PaintGradientKind::focal;
    if (ellipse_space) {
        // The box as Skia maps it: drawn in the ellipse's coordinates, the
        // canvas translated to the centre and scaled by the radii.
        SkMatrix ellipse = SkMatrix::MakeAll(static_cast<float>(in.map_a), 0.0F, static_cast<float>(in.map_e), 0.0F,
                                             static_cast<float>(in.map_d), static_cast<float>(in.map_f), 0.0F, 0.0F,
                                             1.0F);
        ellipse.preTranslate(static_cast<float>(in.gradient_start.x), static_cast<float>(in.gradient_start.y));
        ellipse.preScale(static_cast<float>(radii.width), static_cast<float>(radii.height));
        const SkRect local = SkRect::MakeLTRB(static_cast<float>((rect.x - in.gradient_start.x) / radii.width),
                                              static_cast<float>((rect.y - in.gradient_start.y) / radii.height),
                                              static_cast<float>((rect.x + rect.width - in.gradient_start.x) / radii.width),
                                              static_cast<float>((rect.y + rect.height - in.gradient_start.y) / radii.height));
        const SkRect device = ellipse.mapRect(local);
        const bool whole_edges = device.left() == std::floor(device.left()) && device.top() == std::floor(device.top()) &&
                                 device.right() == std::floor(device.right()) &&
                                 device.bottom() == std::floor(device.bottom());
        if (!whole_edges) {
            if (!antialiased_rect_into(device, sk_area, scratch.box)) return true;
            box = kernels::CoverageView{std::span<const std::uint8_t>(scratch.box.data(), scratch.box.size()),
                                        static_cast<std::size_t>(sk_area.width()), sk_area.width(), sk_area.height(),
                                        sk_area.left(), sk_area.top()};
        }
    }
    blit::CoverageSource coverage{};
    if (outline.has_value() && box.has_value()) {
        // Both: the clip's coverage times the box's, as Skia's clip blitter
        // merges them (SkMulDiv255Round), over the area.
        scratch.combined.assign(area_pixels, 0U);
        for (std::int32_t y = sk_area.top(); y < sk_area.bottom(); ++y) {
            for (std::int32_t x = sk_area.left(); x < sk_area.right(); ++x) {
                const std::uint32_t product = coverage_at(*outline, x, y) * coverage_at(*box, x, y) + 128U;
                scratch.combined[static_cast<std::size_t>(y - sk_area.top()) * static_cast<std::size_t>(sk_area.width()) +
                                 static_cast<std::size_t>(x - sk_area.left())] =
                    static_cast<std::uint8_t>((product + (product >> 8U)) >> 8U);
            }
        }
        coverage = blit::CoverageSource{std::span<const std::uint8_t>(scratch.combined.data(), area_pixels),
                                        static_cast<std::uint32_t>(sk_area.width()),
                                        static_cast<std::uint32_t>(sk_area.height()),
                                        static_cast<std::size_t>(sk_area.width()), area.left, area.top};
    } else if (outline.has_value()) {
        coverage = kernels::coverage_source(*outline);
    } else if (box.has_value()) {
        coverage = kernels::coverage_source(*box);
    }
    gradient::GradientRow row{};
    row.field = gradient_field(in, radii);
    row.ramp = ramp;
    row.area = area;
    row.coverage = coverage;
    const blit::BlitTarget blit_target{target.pixels, target.row_bytes, target.width, target.height, target.opaque};
    const blit::BlitStatus status = gradient::fill_gradient(blit_target, blit::clip_of_pixels(clip_pixels),
                                                            std::span<const gradient::GradientRow>(&row, 1U));
    return status == blit::BlitStatus::success;
}

} // namespace gui_forms_tests::kernel_lab
