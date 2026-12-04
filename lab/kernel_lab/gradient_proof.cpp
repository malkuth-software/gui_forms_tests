// The kernel lab's gradient proof (README.md, "Painter kinds"): gradient
// fills, linked with stx_skia's gradient_kernels.cpp (and the generator and
// blit kernels it shares) compiled from GUI_FORMS_KERNEL_LAB_STX_SKIA_SOURCE.
//
// The corpus holds three gradients (linear, padded, three stops), so the
// proof makes its own: per set, items at scales 1, 1.5 and 2 with random
// rectangles, stops (two to five, a hard stop among them), spreads, colours
// (opaque and translucent) and rounded outlines, each drawn by the old
// painter (SkiaRaster's gradient calls as generate_paint_item makes them)
// and by gradient_route.hpp's route. The corpus's own gradients are proved
// too, when a corpus is given.
//
// The declaration below states principles 1-7 for gradient_kernels.cpp's
// fill_gradient, read against PERFORMANCE_FOCUS_STUDIES.md section 2
// (2026-12-04). Where in the kernel:
//   1 met: shade_chunk is instantiated per shape and spread, and the row is
//     shaded in chunks of 256 pixels; the chunk loop holds no test of shape,
//     spread or coverage (blend_covered is chosen once per row).
//   2 unmet: no window: each pixel's t is computed afresh from the field
//     (one multiply-add per axis, stepped by ux per pixel); a sliding form
//     would carry the radial's square incrementally.
//   3 met: the ramp is (stops - 1) * 65 words made once per item by the
//     caller and read flat; a span's samples are contiguous.
//   4 unmet: the coverage, where there is any, is a plane the generator
//     writes and the gradient reads by position (no runs).
//   5 met: shape and spread are template parameters fixed before the row;
//     the full-coverage fast path is chosen per row.
//   6 met: each destination pixel is read once and written once; the ramp
//     sample pair is loaded once per pixel.
//   7 unmet: the ramp lookup's span search is a dependent chain per pixel
//     (a while loop over offsets); the field steps are independent but the
//     lookup serialises them.
// 8 and 9 are measured by the driver.

#include "gradient_route.hpp"
#include "painter_cases.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace {
using gui_forms::render::frame::FrameKernelInput;
using gui_forms::render::frame::FrameRouteKind;
using gui_forms::render::frame::FrameTarget;
using gui_forms::detail::PaintGradientKind;
using gui_forms_tests::kernel_lab::CaseRandom;
using gui_forms_tests::kernel_lab::GradientRouteScratch;
using gui_forms_tests::kernel_lab::Holds;
using gui_forms_tests::kernel_lab::KindBound;
using gui_forms_tests::kernel_lab::KindTally;
using gui_forms_tests::kernel_lab::PainterFrame;

// The painter interpolates premultiplied sRGB between stops expanded in
// linear light (expand_linear_light_stops), within about a step and a half
// of the linear-light colour; the kernel samples it 64 times per span. The
// generator tests' 6 per channel holds both and the edges' antialiasing.
constexpr std::array<KindBound, 1> kinds{{{FrameRouteKind::gradient, 6U, true}}};

constexpr gui_forms_tests::kernel_lab::ProofSpec spec{
    "gradient_proof",
    {"gradient_kernels.cpp",
     {Holds::met, Holds::unmet, Holds::met, Holds::unmet, Holds::met, Holds::met, Holds::unmet, Holds::unassessed,
      Holds::unassessed}},
    kinds,
};

enum class Set : std::uint8_t { linear, radial_circle, radial_ellipse, focal, conic, conic_turned };
constexpr std::array<const char*, 6> set_names{"linear", "radial_circle", "radial_ellipse", "focal", "conic",
                                               "conic_turned"};
constexpr std::size_t items_per_scale = 40U;
constexpr std::array<double, 3> scales{1.0, 1.5, 2.0};
constexpr std::uint32_t frame_width = 192U;
constexpr std::uint32_t frame_height = 144U;

std::vector<gui_forms::GradientStop> make_stops(CaseRandom& random, const bool translucent) {
    // valid_gradient_stops: 0 first, 1 last, strictly increasing; a near-hard
    // stop (a thousandth apart) now and then.
    const std::uint32_t count = 2U + random.below(4U);
    std::vector<gui_forms::GradientStop> stops(count);
    std::vector<double> inner;
    for (std::uint32_t index = 1U; index + 1U < count; ++index) inner.push_back(random.between(0.02, 0.98));
    std::sort(inner.begin(), inner.end());
    for (std::size_t index = 1U; index < inner.size(); ++index) {
        if (random.below(5U) == 0U) inner[index] = inner[index - 1U] + 0.001;
        inner[index] = std::max(inner[index], inner[index - 1U] + 0.001);
    }
    for (std::uint32_t index = 0U; index < count; ++index) {
        stops[index].offset = index == 0U ? 0.0 : index + 1U == count ? 1.0 : std::min(0.999, inner[index - 1U]);
        stops[index].color = random.colour(translucent && random.below(2U) == 0U);
    }
    return stops;
}

struct MadeGradient final {
    FrameKernelInput input{};
    std::vector<gui_forms::GradientStop> stops;
    gui_forms::Size radii{};
    std::string label;
};

MadeGradient make_gradient(CaseRandom& random, const Set set, const double scale, const std::size_t index) {
    MadeGradient made{};
    FrameKernelInput& in = made.input;
    const double logical_width = frame_width / scale;
    const double logical_height = frame_height / scale;
    in.kind = FrameRouteKind::gradient;
    in.map_a = scale;
    in.map_d = scale;
    in.clip = gui_forms::Rect{0.0, 0.0, static_cast<double>(frame_width), static_cast<double>(frame_height)};
    const double x = random.between(-8.0, logical_width * 0.6);
    const double y = random.between(-8.0, logical_height * 0.6);
    in.rect = gui_forms::Rect{x, y, random.between(6.0, logical_width * 0.7), random.between(6.0, logical_height * 0.7)};
    if (random.below(3U) == 0U) {
        const double radius = random.between(1.0, 14.0);
        if (random.below(2U) == 0U) {
            in.radii = gui_forms::PaintCornerRadii{radius, radius, radius, radius};
        } else {
            in.radii = gui_forms::PaintCornerRadii{radius, random.between(0.0, 14.0), 0.0, random.between(0.0, 14.0)};
        }
    }
    made.stops = make_stops(random, true);
    in.spread = static_cast<gui_forms::GradientSpreadMode>(random.below(3U));
    const gui_forms::Point centre{in.rect.x + random.between(0.0, in.rect.width),
                                  in.rect.y + random.between(0.0, in.rect.height)};
    switch (set) {
    case Set::linear:
        in.gradient = PaintGradientKind::linear;
        in.gradient_start = centre;
        in.gradient_end = gui_forms::Point{centre.x + random.between(-60.0, 60.0), centre.y + random.between(-40.0, 40.0)};
        if (random.below(4U) == 0U) in.gradient_end.y = centre.y;
        break;
    case Set::radial_circle:
    case Set::radial_ellipse:
    case Set::focal: {
        in.gradient = set == Set::focal ? PaintGradientKind::focal : PaintGradientKind::radial;
        in.gradient_start = centre;
        const double radius = random.between(6.0, 60.0);
        in.gradient_radius = radius;
        made.radii = set == Set::radial_circle ? gui_forms::Size{radius, radius}
                                               : gui_forms::Size{radius, random.between(6.0, 60.0)};
        if (set == Set::focal) {
            const double angle = random.between(0.0, 6.283185307179586);
            const double reach = random.between(0.0, 0.85);
            in.gradient_end = gui_forms::Point{centre.x + std::cos(angle) * reach * made.radii.width,
                                               centre.y + std::sin(angle) * reach * made.radii.height};
        }
        break;
    }
    case Set::conic:
    case Set::conic_turned:
        in.gradient = PaintGradientKind::conic;
        in.gradient_start = centre;
        in.gradient_radius = set == Set::conic ? 0.0 : random.between(-300.0, 300.0);
        in.spread = gui_forms::GradientSpreadMode::pad;
        break;
    }
    in.stops = std::span<const gui_forms::GradientStop>(made.stops.data(), made.stops.size());
    in.box = gui_forms::Rect{in.rect.x * scale, in.rect.y * scale, in.rect.width * scale, in.rect.height * scale};
    made.label = std::string(set_names[static_cast<std::size_t>(set)]) + "#" + std::to_string(index) +
                 " scale=" + std::to_string(scale) + " rect=(" + std::to_string(in.rect.x) + "," +
                 std::to_string(in.rect.y) + "," + std::to_string(in.rect.width) + "," + std::to_string(in.rect.height) +
                 ") stops=" + std::to_string(made.stops.size()) + " spread=" +
                 std::to_string(static_cast<int>(in.spread)) + " rounded=" + std::to_string(in.radii.top_left);
    return made;
}

// The old painter's draw of the item: generate_paint_item's fill_gradient,
// under the rounded outline's clip when it has one (the radii as Writer B's
// payload carries them).
void paint_gradient(gui_forms::render::SkiaRaster& painter, const MadeGradient& made);

// A made gradient's two draws (prove_made_item).
// The ramp is made before the clock, once with the item (gui_forms keeps
// it in the payload when the picture is written).
struct GradientCase final {
    const MadeGradient& made;
    GradientRouteScratch& scratch;
    stx_skia::gradient::Ramp ramp{};
    void paint(gui_forms::render::SkiaRaster& painter) const { paint_gradient(painter, made); }
    [[nodiscard]] bool kernel(const FrameTarget& target) const {
        return gui_forms_tests::kernel_lab::draw_gradient_route(made.input, made.radii, ramp, target, scratch);
    }
};

// The corpus's gradients through the route (prove_corpus_items). The
// base's corpus records a circle's radius only.
struct GradientCorpusRoute final {
    GradientRouteScratch& scratch;
    [[nodiscard]] bool draw(const FrameKernelInput& in, const FrameTarget& target) const {
        if (!gui_forms::valid_gradient_stops(in.stops)) return false;
        const stx_skia::gradient::Ramp ramp = gui_forms_tests::kernel_lab::gradient_ramp(in.stops, scratch);
        return gui_forms_tests::kernel_lab::draw_gradient_route(
            in, gui_forms::Size{in.gradient_radius, in.gradient_radius}, ramp, target, scratch);
    }
};

void paint_gradient(gui_forms::render::SkiaRaster& painter, const MadeGradient& made) {
    const FrameKernelInput& in = made.input;
    const bool rounded = in.radii.top_left > 0.0 || in.radii.top_right > 0.0 || in.radii.bottom_right > 0.0 ||
                         in.radii.bottom_left > 0.0;
    if (rounded) {
        painter.save();
        painter.clip_rounded_rect_corners(in.rect, in.radii);
    }
    const std::span<const gui_forms::GradientStop> stops(made.stops.data(), made.stops.size());
    switch (in.gradient) {
    case PaintGradientKind::linear:
        painter.fill_linear_gradient_spread(in.rect, in.gradient_start, in.gradient_end, stops, in.spread);
        break;
    case PaintGradientKind::radial:
        painter.fill_radial_gradient_spread(in.rect, in.gradient_start, made.radii, stops, in.spread);
        break;
    case PaintGradientKind::conic:
        painter.fill_conic_gradient(in.rect, in.gradient_start, in.gradient_radius, stops);
        break;
    case PaintGradientKind::focal:
        painter.fill_focal_radial_gradient(in.rect, in.gradient_start, made.radii, in.gradient_end, stops, in.spread);
        break;
    }
    if (rounded) painter.restore();
}
} // namespace

// Usage: gradient_proof [<corpus file | split folder>]. Returns 0 when every
// set but conic_turned (the painter's sweep clamps where the contract turns
// a whole turn: README.md, "Findings") is equivalent, 1 otherwise, 2 on a
// corpus error.
int main(int argc, char** argv) {
    using gui_forms_tests::kernel_lab::print_line;
    GradientRouteScratch scratch{};
    CaseRandom random(0x6772616469656E74ULL);
    bool equivalent = true;
    for (std::size_t set_index = 0U; set_index < set_names.size(); ++set_index) {
        const Set set = static_cast<Set>(set_index);
        KindTally tally{};
        for (const double scale : scales) {
            PainterFrame frame(frame_width, frame_height, scale);
            if (!frame.ready()) {
                std::cerr << "gradient_proof: the painter's raster was not made\n";
                return 2;
            }
            for (std::size_t index = 0U; index < items_per_scale; ++index) {
                const MadeGradient made = make_gradient(random, set, scale, index);
                GradientCase item{made, scratch};
                if (gui_forms::valid_gradient_stops(made.input.stops)) {
                    item.ramp = gui_forms_tests::kernel_lab::gradient_ramp(made.input.stops, scratch);
                }
                gui_forms_tests::kernel_lab::prove_made_item(frame, made.label, kinds[0].bound, item, tally,
                                                             static_cast<std::size_t>(frame_width) * 5U);
            }
        }
        print_line(spec, kinds[0], tally, set_names[set_index]);
        if (set != Set::conic_turned && tally.within != tally.items) equivalent = false;
    }
    if (argc >= 2) {
        KindTally tally{};
        GradientCorpusRoute route{scratch};
        const bool read = gui_forms_tests::kernel_lab::prove_corpus_items(argv[1], FrameRouteKind::gradient,
                                                                          kinds[0].bound, route, tally);
        if (!read) return 2;
        print_line(spec, kinds[0], tally, "corpus");
        if (tally.within != tally.items) equivalent = false;
    }
    return equivalent ? 0 : 1;
}
