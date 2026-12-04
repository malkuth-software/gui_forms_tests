// Kernel lab experiment (README.md, "Experiments"): blend_coverage over
// deterministic random coverage (clear, wholly covered and mixed blocks and
// groups, thin rings), colours (alpha 0, 255 and between), both modes, opaque
// targets or not, plain and rounded and fractional clips; every target byte
// written to the file named, so two builds of blit_kernels.cpp can be compared
// byte for byte.
#include "stx_skia/blit_kernels.hpp"
#include <array>
#include <cstdio>
#include <cstdint>
#include <random>
#include <vector>

using namespace stx_skia;

// A deterministic source of the cases.
struct Random final {
    std::mt19937 engine;
    int uniform(const int low, const int high) { return std::uniform_int_distribution<int>(low, high)(engine); }
};

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::FILE* out = std::fopen(argv[1], "wb");
    Random random{std::mt19937(777U)};
    const int W = 300, H = 120;
    std::vector<std::uint8_t> target_pixels(std::size_t(W) * H * 4);
    std::vector<std::uint8_t> coverage;
    for (int index = 0; index < 6000; ++index) {
        const bool opaque = random.uniform(0, 1) == 1;
        for (std::size_t at = 0; at < target_pixels.size(); at += 4) {
            const std::uint8_t a = opaque ? 255 : std::uint8_t(random.uniform(0, 255));
            target_pixels[at] = std::uint8_t(random.uniform(0, a)); target_pixels[at + 1] = std::uint8_t(random.uniform(0, a));
            target_pixels[at + 2] = std::uint8_t(random.uniform(0, a)); target_pixels[at + 3] = a;
        }
        const int cw = random.uniform(1, 280), ch = random.uniform(1, 100);
        coverage.assign(std::size_t(cw) * ch, 0);
        const int style = random.uniform(0, 3);
        for (int y = 0; y < ch; ++y) {
            for (int x = 0; x < cw; ++x) {
                std::uint8_t value = 0;
                if (style == 0) value = std::uint8_t(random.uniform(0, 3) == 0 ? random.uniform(0, 255) : random.uniform(0, 1) * 255);
                if (style == 1) value = (x < 2 || x >= cw - 2 || y < 2 || y >= ch - 2) ? 255 : 0;  // ring
                if (style == 2) value = (x < 3 || x >= cw - 3) ? std::uint8_t(random.uniform(0, 255)) : (y % 7 == 0 ? 0 : 255);
                if (style == 3) value = std::uint8_t((x / 16 + y) % 3 == 0 ? 0 : (x / 16 + y) % 3 == 1 ? 255 : random.uniform(0, 255));
                coverage[std::size_t(y) * cw + x] = value;
            }
        }
        blit::CoverageRow row{};
        row.coverage = blit::CoverageSource{std::span<const std::uint8_t>(coverage), std::uint32_t(cw), std::uint32_t(ch), std::size_t(cw), random.uniform(-5, 30), random.uniform(-5, 30)};
        const int alpha_pick = random.uniform(0, 3);
        row.colour = {std::uint8_t(random.uniform(0, 255)), std::uint8_t(random.uniform(0, 255)), std::uint8_t(random.uniform(0, 255)),
                      std::uint8_t(alpha_pick == 0 ? 255 : alpha_pick == 1 ? 0 : random.uniform(0, 255))};
        row.mode = random.uniform(0, 3) == 0 ? blit::CoverageMode::source : blit::CoverageMode::source_over;
        blit::ClipShape shape{};
        const bool fractional = random.uniform(0, 1) == 1;
        std::array<double, 4> edges{double(random.uniform(0, 40)), double(random.uniform(0, 30)),
                                    double(random.uniform(100, 260)), double(random.uniform(40, 90))};
        if (fractional) {
            for (double& edge : edges) edge += random.uniform(0, 255) / 256.0;
        }
        shape.rect = blit::ClipArea{edges[0], edges[1], edges[2], edges[3]};
        if (random.uniform(0, 4) == 0) shape.rounded = blit::RoundedClipArea{shape.rect, double(random.uniform(0, 20))};
        const std::optional<blit::BlitClip> clip = blit::clip_of_shape(shape);
        if (!clip) continue;
        blit::BlitTarget target{target_pixels.data(), std::size_t(W) * 4, std::uint32_t(W), std::uint32_t(H), opaque};
        const blit::BlitStatus status = blit::blend_coverage(target, *clip, std::span<const blit::CoverageRow>(&row, 1));
        std::fwrite(&index, sizeof(index), 1, out);
        std::fwrite(&status, sizeof(status), 1, out);
        std::fwrite(target_pixels.data(), 1, target_pixels.size(), out);
    }
    std::fclose(out);
    return 0;
}
