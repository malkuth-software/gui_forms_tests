// Same bytes (K-1b): the same random content, recorded folded (each command
// naming its chain of state calls, replayed only where the state changes)
// and recorded unfolded (the state calls as commands, as before K-1), is
// replayed into two Skia rasters at scales 1, 1.5, 2 and 3, and every byte
// of the two is equal. The content translates by thirds and tenths (not
// exact in float), clips with rectangles that cut and that do not, nests
// saves, rounded clips and groups, and fills, strokes and draws lines.

#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "skia_raster.hpp"
#include "src/core/display/chunk/display_chunk.hpp"
#include "src/core/display/frame_batch/frame_sweep.hpp"
#include "src/core/display/recording_painter/recording_painter.hpp"
#include "src/core/display/replay/replay_display_chunk.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;
using gui_forms::render::SkiaRaster;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_skia_folded_bytes_tests: " << message << '\n';
    std::exit(1);
}

constexpr Size scene_size{120.0, 90.0};

// A fixed-seed linear congruential generator. Owner: the test case.
struct Random final {
    std::uint64_t state{};

    std::uint32_t next(std::uint32_t bound) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        const std::uint32_t high = static_cast<std::uint32_t>(state >> 33U);
        const std::uint32_t result = high % bound;
        return result;
    }
    // Thirds and tenths: not exact in float.
    double inexact() {
        const double base = static_cast<double>(next(90U));
        const double result = next(2U) == 0U ? base / 3.0 : base * 0.1;
        return result;
    }
    Rect rect() {
        const Rect result{inexact(), inexact(), inexact() + 1.0, inexact() + 1.0};
        return result;
    }
};

// recursion-bound: 3 (depth); stack 200 bytes per level
void scene(Painter& painter, Random& random, std::size_t depth) {
    const std::array<Color, 3> inks{{Color{200U, 30U, 40U, 255U}, Color{20U, 120U, 220U, 180U}, Color{0U, 0U, 0U, 255U}}};
    for (std::size_t step = 0U; step < 8U; ++step) {
        const Color ink = inks[random.next(3U)];
        const std::uint32_t kind = random.next(depth < 3U ? 10U : 6U);
        if (kind == 0U) {
            painter.fill_rect(random.rect(), ink);
        } else if (kind == 1U) {
            painter.stroke_rect(random.rect(), ink, 1.0 + random.inexact() * 0.1);
        } else if (kind == 2U) {
            painter.draw_line(Point{random.inexact(), random.inexact()}, Point{random.inexact(), random.inexact()}, ink,
                              1.5);
        } else if (kind == 3U) {
            painter.fill_rounded_rect(random.rect(), 3.0, ink);
        } else if (kind == 4U) {
            painter.translate(Point{random.inexact() - 10.0, random.inexact() - 10.0});
        } else if (kind == 5U) {
            const Rect clip = random.next(2U) == 0U ? Rect{-200.0, -200.0, 600.0, 600.0} : random.rect();
            painter.clip_rect(clip);
        } else if (kind == 6U || kind == 7U) {
            painter.save();
            scene(painter, random, depth + 1U);
            painter.restore();
        } else if (kind == 8U) {
            painter.save();
            painter.clip_rounded_rect(random.rect(), 4.0);
            scene(painter, random, depth + 1U);
            painter.restore();
        } else {
            PaintGroup group{};
            group.bounds = random.rect();
            group.opacity = 0.75;
            painter.begin_group(group);
            scene(painter, random, depth + 1U);
            painter.end_group();
        }
    }
}

std::shared_ptr<const detail::DisplayChunk> record(std::uint64_t seed, double scale, bool folded) {
    detail::RecordingPainter recorder(nullptr, DeviceScale{scale});
    recorder.set_folding(folded);
    Random random{};
    random.state = seed;
    scene(recorder, random, 0U);
    std::shared_ptr<const detail::DisplayChunk> chunk =
        recorder.finish(1U, PaintPlane::control, Rect{0.0, 0.0, scene_size.width, scene_size.height});
    return chunk;
}

std::vector<std::uint8_t> draw(const detail::DisplayChunk& chunk, double scale) {
    SkiaRaster raster;
    require(raster.resize(scene_size, scale) || raster.pixel_width() != 0U, "the raster must have a surface");
    DamageRegion damage;
    damage.add(Rect{0.0, 0.0, scene_size.width, scene_size.height});
    raster.begin_frame(damage);
    raster.fill_rect(Rect{0.0, 0.0, scene_size.width, scene_size.height}, Color{255U, 255U, 255U, 255U});
    static_cast<void>(detail::replay_display_chunk(chunk, raster));
    raster.end_frame();
    std::vector<std::uint8_t> bytes(raster.byte_size());
    std::memcpy(bytes.data(), raster.pixels(), bytes.size());
    return bytes;
}

void test_folded_and_unfolded_draw_the_same_bytes() {
    const std::array<double, 4> scales{{1.0, 1.5, 2.0, 3.0}};
    for (std::uint64_t seed = 1U; seed <= 40U; ++seed) {
        for (const double scale : scales) {
            const std::shared_ptr<const detail::DisplayChunk> folded = record(seed, scale, true);
            const std::shared_ptr<const detail::DisplayChunk> unfolded = record(seed, scale, false);
            const std::vector<std::uint8_t> folded_bytes = draw(*folded, scale);
            const std::vector<std::uint8_t> unfolded_bytes = draw(*unfolded, scale);
            if (folded_bytes != unfolded_bytes) {
                std::cerr << "seed " << seed << " scale " << scale << '\n';
            }
            require(folded_bytes == unfolded_bytes, "folded and unfolded replays draw the same bytes");
        }
    }
}

// K-4: a frame of overlapping chunks drawn through draw_frame with the
// sweep (hidden commands skipped) and without it gives the same bytes.
std::vector<std::uint8_t> draw_frame_bytes(const std::vector<std::shared_ptr<const detail::DisplayChunk>>& chunks,
                                           double scale, bool swept, std::uint64_t& skipped) {
    std::vector<FrameBatchItem> items{};
    for (const std::shared_ptr<const detail::DisplayChunk>& chunk : chunks) {
        FrameBatchItem item{};
        item.kind = FrameBatchItemKind::chunk;
        item.chunk = chunk.get();
        item.clip = Rect{0.0, 0.0, scene_size.width, scene_size.height};
        item.local_clip = item.clip;
        items.push_back(item);
    }
    std::vector<std::uint8_t> stale(items.size(), 0U);
    detail::FrameSweepScratch scratch{};
    FrameBatch batch{};
    batch.items = std::span<const FrameBatchItem>(items);
    batch.stale = std::span<std::uint8_t>(stale);
    batch.scale = scale;
    if (swept) batch.sweep = &scratch;
    SkiaRaster raster;
    require(raster.resize(scene_size, scale) || raster.pixel_width() != 0U, "the raster must have a surface");
    DamageRegion damage;
    damage.add(Rect{0.0, 0.0, scene_size.width, scene_size.height});
    raster.begin_frame(damage);
    raster.fill_rect(Rect{0.0, 0.0, scene_size.width, scene_size.height}, Color{255U, 255U, 255U, 255U});
    static_cast<void>(raster.draw_frame(batch));
    raster.end_frame();
    skipped = scratch.counts.commands_skipped;
    std::vector<std::uint8_t> bytes(raster.byte_size());
    std::memcpy(bytes.data(), raster.pixels(), bytes.size());
    return bytes;
}

void test_the_sweep_keeps_the_bytes() {
    const std::array<double, 4> scales{{1.0, 1.5, 2.0, 3.0}};
    std::uint64_t total_skipped = 0U;
    for (std::uint64_t seed = 1U; seed <= 20U; ++seed) {
        for (const double scale : scales) {
            std::vector<std::shared_ptr<const detail::DisplayChunk>> chunks{};
            for (std::uint64_t part = 0U; part < 4U; ++part) chunks.push_back(record(seed * 10U + part, scale, true));
            // An opaque plate over part of the scene, so that something is hidden.
            detail::RecordingPainter plate(nullptr, DeviceScale{scale});
            plate.fill_rect(Rect{10.0, 10.0, 60.0, 50.0}, Color{30U, 30U, 30U, 255U});
            chunks.insert(chunks.begin() + 2, plate.finish(1U, PaintPlane::control,
                                                           Rect{0.0, 0.0, scene_size.width, scene_size.height}));
            std::uint64_t skipped = 0U;
            std::uint64_t unused = 0U;
            const std::vector<std::uint8_t> swept = draw_frame_bytes(chunks, scale, true, skipped);
            const std::vector<std::uint8_t> whole = draw_frame_bytes(chunks, scale, false, unused);
            total_skipped += skipped;
            if (swept != whole) std::cerr << "seed " << seed << " scale " << scale << '\n';
            require(swept == whole, "skipping what is hidden whole changes no byte");
        }
    }
    require(total_skipped > 0U, "the plate hides something in some frame");
}

} // namespace

int main() {
    test_folded_and_unfolded_draw_the_same_bytes();
    test_the_sweep_keeps_the_bytes();
    std::cout << "gui_forms_skia_folded_bytes_tests: all tests passed\n";
    return EXIT_SUCCESS;
}
