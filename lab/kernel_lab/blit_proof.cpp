// The kernel lab's blit proof (README.md): fills, part rasters in place and coverage masks, linked with
// stx_skia's blit_kernels.cpp compiled from GUI_FORMS_KERNEL_LAB_STX_SKIA_SOURCE.
//
// The declaration below states principles 1-7 for blit_kernels.cpp once a lab
// coder has read the kernel against PERFORMANCE_FOCUS_STUDIES.md §2 (as
// ~/Developer/work/conv/PERFORMANCE_REVIEW.md reads the CONV kernels);
// until then they print as unassessed. 8 and 9 are measured by the driver.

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
    {FrameRouteKind::fill_store, 6U},
    {FrameRouteKind::fill_blend, 6U},
    {FrameRouteKind::pixels_in_place, 6U},
    {FrameRouteKind::coverage_mask, 6U},
}};

constexpr gui_forms_tests::kernel_lab::ProofSpec spec{
    "blit_proof",
    {"blit_kernels.cpp",
     {Holds::unassessed, Holds::unassessed, Holds::unassessed, Holds::unassessed, Holds::unassessed,
      Holds::unassessed, Holds::unassessed, Holds::unassessed, Holds::unassessed}},
    kinds,
};
} // namespace

int main(int argc, char** argv) {
    return gui_forms_tests::kernel_lab::run_proof(spec, argc, argv);
}
