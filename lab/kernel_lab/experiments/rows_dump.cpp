// Kernel lab experiment (README.md, "Experiments"): rrect_coverage and
// drrect_coverage over deterministic random rounded rectangles and rings on
// whole pixels (radii whole, half and fractional, areas cutting the shape or
// not, both edge kinds), every coverage byte written to the file named, so two
// builds of generator_kernels.cpp can be compared byte for byte.
#include "include/core/SkRRect.h"
#include "stx_skia/generator_kernels.hpp"
#include <cstdio>
#include <cstdint>
#include <random>
#include <cstring>

using namespace stx_skia;

// A deterministic source of the cases.
struct Random final {
    std::mt19937 engine;
    int uniform(const int low, const int high) { return std::uniform_int_distribution<int>(low, high)(engine); }
    // No radius, a whole one, a half one or a fractional one, at most `limit`.
    float radius(const float limit) {
        const int pick = uniform(0, 4);
        float value = 0.0F;
        if (pick == 1) value = float(uniform(1, 12));
        if (pick == 2) value = float(uniform(1, 24)) * 0.5F;
        if (pick >= 3) value = std::uniform_real_distribution<float>(0.0F, 14.0F)(engine);
        return std::min(value, limit);
    }
};

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::FILE* out = std::fopen(argv[1], "wb");
    Random random{std::mt19937(12345U)};
    kernels::CoverageScratch scratch;
    scratch.reserve(400U * 400U, 0U);
    std::uint64_t cases = 0, written = 0;
    for (int index = 0; index < 20000; ++index) {
        const int left = random.uniform(0, 40), top = random.uniform(0, 40);
        const int width = random.uniform(1, 200), height = random.uniform(1, 200);
        const SkRect bounds = SkRect::MakeXYWH(float(left), float(top), float(width), float(height));
        const float limit = std::min(width, height) * 0.5F;
        SkVector radii[4];
        for (SkVector& r : radii) { const float rx = random.radius(limit); r = SkVector::Make(random.uniform(0, 3) == 0 ? random.radius(limit) : rx, rx); }
        SkRRect outer; outer.setRectRadii(bounds, radii);
        SkIRect area = SkIRect::MakeLTRB(left - 1, top - 1, left + width + 1, top + height + 1);
        if (random.uniform(0, 3) == 0) area = SkIRect::MakeLTRB(left + random.uniform(-1, width), top + random.uniform(-1, height), left + width + 1, top + height + 1 - random.uniform(0, height));
        if (area.isEmpty()) continue;
        const int kind = random.uniform(0, 2);
        kernels::GeneratorStatus status{};
        char text[512];
        int wdump = 0, edges = 0;
        if (kind == 0) {
            edges = random.uniform(0, 1);
            status = kernels::rrect_coverage(kernels::identity_map(), outer, edges ? kernels::Edges::antialiased : kernels::Edges::hard, area, scratch);
        } else {
            const int w = random.uniform(1, 6);
            wdump = w;
            SkRect inner_bounds = bounds.makeInset(float(w), float(w));
            SkVector inner_radii[4];
            for (int c = 0; c < 4; ++c) inner_radii[c] = SkVector::Make(std::max(0.0F, radii[c].fX - w * (random.uniform(0, 1) ? 1.0F : 0.5F)), std::max(0.0F, radii[c].fY - w * 0.5F));
            SkRRect inner; inner.setRectRadii(inner_bounds.isEmpty() ? SkRect::MakeEmpty() : inner_bounds, inner_radii);
            status = kernels::drrect_coverage(kernels::identity_map(), outer, inner, area, scratch);
        }
        ++cases;
        std::snprintf(text, sizeof(text), "case %d kind=%d edges=%d w=%d bounds=(%d,%d,%d,%d) area=(%d,%d,%d,%d) radii=(%g,%g %g,%g %g,%g %g,%g)",
                      index, kind, edges, wdump, left, top, width, height, area.fLeft, area.fTop, area.fRight, area.fBottom,
                      radii[0].fX, radii[0].fY, radii[1].fX, radii[1].fY, radii[2].fX, radii[2].fY, radii[3].fX, radii[3].fY);
        const std::uint32_t text_size = std::uint32_t(std::strlen(text));
        std::fwrite(&text_size, 4, 1, out);
        std::fwrite(text, 1, text_size, out);
        const std::int32_t dims[2] = {area.width(), area.height()};
        std::fwrite(dims, 4, 2, out);
        std::fwrite(&status, sizeof(status), 1, out);
        if (status == kernels::GeneratorStatus::written) {
            const kernels::CoverageView view = scratch.view();
            std::fwrite(view.pixels.data(), 1, view.pixels.size(), out);
            written += view.pixels.size();
        }
    }
    std::fclose(out);
    std::printf("cases=%llu bytes=%llu\n", (unsigned long long)cases, (unsigned long long)written);
    return 0;
}
