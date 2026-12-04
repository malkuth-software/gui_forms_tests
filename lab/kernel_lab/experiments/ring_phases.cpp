// Kernel lab experiment (README.md, "Experiments"): the rectangle and rounded
// rectangle ring routes' two phases timed apart (the generator, then the
// coverage blend), on rings of the corpus's sizes.
#include "include/core/SkRRect.h"
#include "stx_skia/blit_kernels.hpp"
#include "stx_skia/generator_kernels.hpp"
#include <chrono>
#include <cstdio>
#include <vector>
#include <algorithm>

using namespace stx_skia;
static double now() { return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

static void ring(const char* name, SkRect o, SkRect i, float ro, float ri) {
    const int W = int(o.fRight) + 4, H = int(o.fBottom) + 4;
    std::vector<std::uint8_t> pixels(std::size_t(W) * H * 4, 200);
    blit::BlitTarget target{pixels.data(), std::size_t(W) * 4, std::uint32_t(W), std::uint32_t(H), false};
    blit::ClipShape shape{}; shape.rect = blit::ClipArea{0, 0, double(W), double(H)};
    const blit::BlitClip clip = *blit::clip_of_shape(shape);
    SkRRect outer = SkRRect::MakeRectXY(o, ro, ro), inner = SkRRect::MakeRectXY(i, ri, ri);
    const SkIRect area = SkIRect::MakeLTRB(int(o.fLeft) - 1, int(o.fTop) - 1, int(o.fRight) + 1, int(o.fBottom) + 1);
    kernels::CoverageScratch scratch; scratch.reserve(std::size_t(area.width()) * area.height(), 0);
    double gen = 1e30, blend = 1e30;
    for (int k = 0; k < 30; ++k) {
        double a = now();
        (void)kernels::drrect_coverage(kernels::identity_map(), outer, inner, area, scratch);
        double b = now();
        blit::CoverageRow row{}; row.coverage = kernels::coverage_source(scratch.view()); row.colour = {200, 100, 50, 255};
        (void)blit::blend_coverage(target, clip, std::span<const blit::CoverageRow>(&row, 1));
        double c = now();
        gen = std::min(gen, b - a); blend = std::min(blend, c - b);
    }
    std::printf("%-28s area=%7d generator=%9.0f ns blend=%9.0f ns\n", name, area.width() * area.height(), gen, blend);
}

int main() {
    ring("rect ring 500x310 w1", SkRect::MakeLTRB(282, 174, 782, 484), SkRect::MakeLTRB(283, 175, 781, 483), 0, 0);
    ring("rect ring 1000x620 w2", SkRect::MakeLTRB(564, 348, 1564, 968), SkRect::MakeLTRB(566, 350, 1562, 966), 0, 0);
    ring("rect ring 106x54 w1", SkRect::MakeLTRB(1086, 670, 1192, 724), SkRect::MakeLTRB(1087, 671, 1191, 723), 0, 0);
    ring("rrect ring 51x344 r6/3", SkRect::MakeLTRB(660, 160, 711, 504), SkRect::MakeLTRB(663, 163, 708, 501), 6, 3);
    ring("rrect ring 300x40 r12/10", SkRect::MakeLTRB(100, 100, 400, 140), SkRect::MakeLTRB(102, 102, 398, 138), 12, 10);
    return 0;
}
