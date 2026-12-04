// The kernel lab's shadow proof (README.md, "Painter kinds"): outer and inset
// blurred shadows of a rounded rectangle, linked with stx_skia's
// shadow_kernels.cpp (and the generator and blit kernels it calls) compiled
// from GUI_FORMS_KERNEL_LAB_STX_SKIA_SOURCE.
//
// The corpus holds no shadows, so the proof makes its own: per set, items at
// scales 1, 1.5 and 2 with random rectangles, corners, offsets, spreads,
// colours and blurs from below Skia's smallest (sigma under 1/3: no blur)
// through its fixed-point Gaussian (sigma under 2) to its box blurs and past
// its 128-pixel cut, each drawn by the old painter (SkiaRaster's
// draw_box_shadow and draw_inset_box_shadow, as generate_paint_item calls
// them) and by shadow_route.hpp's route.
//
// The declaration below states principles 1-7 for shadow_kernels.cpp, read
// against PERFORMANCE_FOCUS_STUDIES.md section 2 (2026-12-04). Where in the
// kernel:
//   1 met: the nine-patch's rows are assembled once per row band (nine_row
//     fills a row from the patch's three columns) and blended a row at a
//     time; nothing is decided per pixel outside the blur's own loops.
//   2 met: the box blurs are Skia's sliding sums (box_line: one add and one
//     subtract per pixel over a window of the box's width).
//   3 unmet: the analytic rectangle profile is a table as long as the blur's
//     reach, but each row's scanline is made again from it (blurred_scanline)
//     rather than kept per patch.
//   4 met: the blur writes the mask in the layout the blend reads (rows of
//     coverage, the clip's rows beside them); the nine-patch is never laid
//     out as a plane.
//   5 unmet: the route (rects, rounded nine-patch, whole mask) and the blur
//     (small Gaussian, box) are chosen per call, but the row assembly tests
//     which band a row lies in.
//   6 unmet: the box blur reads each row three times (three passes), as
//     Skia's does, and transposes between the axes.
//   7 unmet: each box pass is one running sum, a single dependent chain per
//     row; rows are not interleaved.
// 8 and 9 are measured by the driver.

#include "painter_cases.hpp"
#include "shadow_route.hpp"

#include <array>
#include <string>

namespace {
using gui_forms::render::frame::FrameKernelInput;
using gui_forms::render::frame::FrameRouteKind;
using gui_forms::render::frame::FrameTarget;
using gui_forms_tests::kernel_lab::CaseRandom;
using gui_forms_tests::kernel_lab::Holds;
using gui_forms_tests::kernel_lab::KindBound;
using gui_forms_tests::kernel_lab::KindTally;
using gui_forms_tests::kernel_lab::PainterFrame;

// The kernel computes Skia's blurred coverage with Skia's arithmetic, and
// blends it with the shared integer composite where Skia's mask blitter
// rounds its own way; the proof shows them at most 4 apart (3 in a shadow's
// smooth fall-off, 4 where an inset clip's antialiased corner meets it).
// The generator tests' 6 per channel holds both.
constexpr std::array<KindBound, 1> kinds{{{FrameRouteKind::shadow, 6U, true}}};

constexpr gui_forms_tests::kernel_lab::ProofSpec spec{
    "shadow_proof",
    {"shadow_kernels.cpp",
     {Holds::met, Holds::met, Holds::unmet, Holds::met, Holds::unmet, Holds::unmet, Holds::unmet, Holds::unassessed,
      Holds::unassessed}},
    kinds,
};

enum class Set : std::uint8_t { outer_square, outer_rounded, inset_square, inset_rounded, outer_corners };
constexpr std::array<const char*, 5> set_names{"outer_square", "outer_rounded", "inset_square", "inset_rounded",
                                               "outer_corners"};
constexpr std::size_t items_per_scale = 40U;
constexpr std::array<double, 3> scales{1.0, 1.5, 2.0};
constexpr std::uint32_t frame_width = 240U;
constexpr std::uint32_t frame_height = 180U;

// A blur across Skia's routes: none (sigma under 1/3), the fixed-point
// Gaussian (sigma under 2), the box blurs, now and then past the cut.
double make_blur(CaseRandom& random) {
    switch (random.below(5U)) {
    case 0U: return random.between(0.05, 0.66);
    case 1U: return random.between(0.67, 4.0);
    case 2U: return random.between(4.0, 16.0);
    case 3U: return random.between(16.0, 48.0);
    default: return random.below(4U) == 0U ? random.between(250.0, 300.0) : std::floor(random.between(1.0, 24.0));
    }
}

struct MadeShadow final {
    FrameKernelInput input{};
    std::string label;
};

MadeShadow make_shadow(CaseRandom& random, const Set set, const double scale, const std::size_t index) {
    MadeShadow made{};
    FrameKernelInput& in = made.input;
    const double logical_width = frame_width / scale;
    const double logical_height = frame_height / scale;
    in.kind = FrameRouteKind::shadow;
    in.map_a = scale;
    in.map_d = scale;
    in.clip = gui_forms::Rect{0.0, 0.0, static_cast<double>(frame_width), static_cast<double>(frame_height)};
    in.rect = gui_forms::Rect{random.between(-10.0, logical_width * 0.5), random.between(-10.0, logical_height * 0.5),
                              random.between(4.0, logical_width * 0.6), random.between(4.0, logical_height * 0.6)};
    if (random.below(4U) == 0U) {
        // Whole device pixels, as most controls place them.
        in.rect = gui_forms::Rect{std::floor(in.rect.x), std::floor(in.rect.y), std::floor(in.rect.width),
                                  std::floor(in.rect.height)};
    }
    const bool square = set == Set::outer_square || set == Set::inset_square;
    const double radius = square ? 0.0 : random.between(0.5, 18.0);
    in.radii = gui_forms::PaintCornerRadii{radius, radius, radius, radius};
    if (set == Set::outer_corners) {
        in.radii = gui_forms::PaintCornerRadii{radius, random.between(0.0, 18.0), random.between(0.0, 18.0), 0.0};
    }
    in.inset = set == Set::inset_square || set == Set::inset_rounded;
    in.shadow_offset = gui_forms::Point{random.between(-8.0, 8.0), random.between(-8.0, 8.0)};
    if (random.below(3U) == 0U) in.shadow_offset = gui_forms::Point{0.0, std::floor(random.between(0.0, 6.0))};
    in.shadow_blur = make_blur(random);
    in.shadow_spread = random.below(2U) == 0U ? 0.0 : random.between(-4.0, 6.0);
    in.colour = random.below(3U) == 0U ? random.colour(true)
                                       : gui_forms::Color{0, 0, 0, static_cast<std::uint8_t>(30U + random.below(160U))};
    in.box = in.clip;
    made.label = std::string(set_names[static_cast<std::size_t>(set)]) + "#" + std::to_string(index) +
                 " scale=" + std::to_string(scale) + " rect=(" + std::to_string(in.rect.x) + "," +
                 std::to_string(in.rect.y) + "," + std::to_string(in.rect.width) + "," + std::to_string(in.rect.height) +
                 ") radius=" + std::to_string(radius) + " offset=(" + std::to_string(in.shadow_offset.x) + "," +
                 std::to_string(in.shadow_offset.y) + ") blur=" + std::to_string(in.shadow_blur) +
                 " spread=" + std::to_string(in.shadow_spread) + " alpha=" + std::to_string(in.colour.alpha);
    return made;
}

// The old painter's draw: generate_paint_item's, with the top-left radius.
void paint_shadow(gui_forms::render::SkiaRaster& painter, const FrameKernelInput& in) {
    if (in.inset) {
        painter.draw_inset_box_shadow(in.rect, in.radii.top_left, in.shadow_offset, in.shadow_blur, in.shadow_spread,
                                      in.colour);
    } else {
        painter.draw_box_shadow(in.rect, in.radii.top_left, in.shadow_offset, in.shadow_blur, in.shadow_spread,
                                in.colour);
    }
}

// A made shadow's two draws (prove_made_item). Kept: its coverage made
// before the clock over the frame (as the keeper makes it when the picture
// is written), the timed draw only its blend.
struct ShadowCase final {
    const MadeShadow& made;
    stx_skia::shadow::ShadowScratch& scratch;
    bool kept{};
    std::vector<std::uint8_t> mask{};
    SkIRect box{};
    void paint(gui_forms::render::SkiaRaster& painter) const { paint_shadow(painter, made.input); }
    [[nodiscard]] bool kernel(const FrameTarget& target) const {
        if (kept) return gui_forms_tests::kernel_lab::blend_kept_shadow(made.input, box, mask, target);
        return gui_forms_tests::kernel_lab::draw_shadow_route(made.input, target, scratch);
    }
};
} // namespace

// Usage: shadow_proof. Returns 0 when every set but outer_corners (the
// painter takes one radius: README.md, "Findings") is equivalent, else 1.
int main() {
    using gui_forms_tests::kernel_lab::print_line;
    stx_skia::shadow::ShadowScratch scratch{};
    bool equivalent = true;
    // Drawn, then kept: the same items (the same seed) each way.
    for (const bool kept : {false, true}) {
    CaseRandom random(0x736861646F77ULL);
    for (std::size_t set_index = 0U; set_index < set_names.size(); ++set_index) {
        const Set set = static_cast<Set>(set_index);
        KindTally tally{};
        for (const double scale : scales) {
            PainterFrame frame(frame_width, frame_height, scale);
            if (!frame.ready()) {
                std::cerr << "shadow_proof: the painter's raster was not made\n";
                return 2;
            }
            for (std::size_t index = 0U; index < items_per_scale; ++index) {
                const MadeShadow made = make_shadow(random, set, scale, index);
                ShadowCase item{made, scratch};
                item.kept = kept;
                item.box = SkIRect::MakeWH(static_cast<std::int32_t>(frame.width()),
                                           static_cast<std::int32_t>(frame.height()));
                if (kept && !gui_forms_tests::kernel_lab::make_kept_shadow(made.input, item.box, item.mask, scratch)) {
                    item.mask.assign(static_cast<std::size_t>(item.box.width()) * item.box.height(), 0U);
                }
                gui_forms_tests::kernel_lab::prove_made_item(frame, made.label, kinds[0].bound, item, tally,
                                                             static_cast<std::size_t>(frame_width) * 6U);
            }
        }
        const std::string name = std::string(set_names[set_index]) + (kept ? "_kept" : "");
        print_line(spec, kinds[0], tally, name);
        if (set != Set::outer_corners && tally.within != tally.items) equivalent = false;
    }
    }
    return equivalent ? 0 : 1;
}
