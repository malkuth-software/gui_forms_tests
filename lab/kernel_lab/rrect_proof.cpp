// The kernel lab's rrect proof (README.md): filled and stroked rectangles and rounded rectangles (rrect and drrect coverage), linked with
// stx_skia's generator_kernels.cpp compiled from GUI_FORMS_KERNEL_LAB_STX_SKIA_SOURCE.
//
// The declaration below states principles 1-7 for generator_kernels.cpp's
// rrect_coverage and drrect_coverage, read against PERFORMANCE_FOCUS_STUDIES.md
// §2 (2026-12-04, the whole-rows kernel). Where in the kernel:
//   1 unmet: fill_whole_rows classifies each row once (straight_row) and the
//     straight rows' loops test nothing, but the corner bands run Skia's
//     analytic scan converter (convert_band), which updates its edges and
//     blits runs per scanline.
//   2 met: no ring and no shift; a straight row is copied from the first row
//     of its kind, read in place (copy_row from made[kind]).
//   3 met: the pattern is a whole row, made once per kind and read flat.
//   4 unmet: the generator knows its runs but writes a dense plane, and the
//     blend finds the clear and full blocks again by scanning (the
//     CoverageView interface carries no runs).
//   5 unmet: the row loop decides straight or corner per row, and the
//     converter decides per edge; only the straight rows' copy is fixed.
//   6 unmet: each band conversion builds the outline's edges again (two
//     bands, two builds).
//   7 unmet: the converter walks one edge list per scanline; the straight
//     rows are stores, with no chains to overlap.
// 8 and 9 are measured by the driver.

#include "kernel_lab.hpp"

#include <array>

namespace {
using gui_forms::render::frame::FrameRouteKind;
using gui_forms_tests::kernel_lab::Holds;
using gui_forms_tests::kernel_lab::KindBound;

// The bound the gui_forms_tests generator tests hold (frame_generate_tests):
// 6 per channel, where Skia's and the kernels' antialiased coverage may
// round apart. A lab coder tightens a kind's bound once its proof shows less.
constexpr std::array<KindBound, 4> kinds{{
    {FrameRouteKind::rect_fill, 6U, true},
    {FrameRouteKind::rounded_rect_fill, 6U, true},
    {FrameRouteKind::rect_stroke, 6U, true},
    {FrameRouteKind::rounded_rect_stroke, 6U, true},
}};

constexpr gui_forms_tests::kernel_lab::ProofSpec spec{
    "rrect_proof",
    {"generator_kernels.cpp",
     {Holds::unmet, Holds::met, Holds::met, Holds::unmet, Holds::unmet, Holds::unmet, Holds::unmet,
      Holds::unassessed, Holds::unassessed}},
    kinds,
};
} // namespace

int main(int argc, char** argv) {
    return gui_forms_tests::kernel_lab::run_proof(spec, argc, argv);
}
