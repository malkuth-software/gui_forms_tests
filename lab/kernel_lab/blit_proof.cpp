// The kernel lab's blit proof (README.md): fills, part rasters in place and coverage masks, linked with
// stx_skia's blit_kernels.cpp compiled from GUI_FORMS_KERNEL_LAB_STX_SKIA_SOURCE.
//
// The declaration below states principles 1-7 for blit_kernels.cpp's coverage
// blend (blend_coverage: draw_coverage_row, coverage_row), the kernel the
// fill_blend, the coverage_mask and every shape route draw through, read
// against PERFORMANCE_FOCUS_STUDIES.md §2 (2026-12-04, the sorted-blocks
// kernel); fill_blend's and coverage_mask's lines carry it. The store and
// the part raster are not read yet: their lines print 1-7 unassessed. Where:
//   1 met: a block of 64 pixels, then a group of 16, is sorted once
//     (block_coverage: clear, wholly covered or mixed) and its arithmetic
//     (coverage_bytes) tests nothing per pixel. The clip's fractional edge
//     pixels take the per-pixel path (coverage_edge_span); a clip on whole
//     pixels has none.
//   2 met: no ring and no shift; rows are read in place.
//   3 met: the colour is a pattern one block long, made once per coverage row
//     (fill_pattern), and the wholly covered block's alpha lanes likewise
//     (fill_full_alphas); both are read flat.
//   4 unmet: the coverage arrives as a dense plane, and clear blocks are
//     found by scanning it.
//   5 met: block and group lengths are constants; the colour's opacity and
//     the target's are tested per block, not per pixel.
//   6 unmet: a mixed group's coverage is read twice, once to sort it and once
//     for its weights.
//   7 met: coverage_bytes works 16-bit lanes with no carried dependency, so
//     the lanes' chains overlap.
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
constexpr std::array<KindBound, 5> kinds{{
    {FrameRouteKind::fill_store, 6U},
    {FrameRouteKind::fill_blend, 6U, true},
    {FrameRouteKind::pixels_in_place, 6U},
    {FrameRouteKind::pixels_other, 6U},
    {FrameRouteKind::coverage_mask, 6U, true},
}};

constexpr gui_forms_tests::kernel_lab::ProofSpec spec{
    "blit_proof",
    {"blit_kernels.cpp",
     {Holds::met, Holds::met, Holds::met, Holds::unmet, Holds::met, Holds::unmet, Holds::met, Holds::unassessed,
      Holds::unassessed}},
    kinds,
};
} // namespace

int main(int argc, char** argv) {
    return gui_forms_tests::kernel_lab::run_proof(spec, argc, argv);
}
