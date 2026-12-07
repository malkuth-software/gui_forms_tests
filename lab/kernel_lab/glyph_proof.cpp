// The kernel lab's glyph proof (README.md, "Painter kinds"): prepared text
// coverage blended in one colour, linked with stx_skia's glyph_kernels.cpp
// (and the blit kernels it calls) compiled from
// GUI_FORMS_KERNEL_LAB_STX_SKIA_SOURCE.
//
// A corpus's glyph items the glyph kernel takes (kept text, whose run
// coverage the painter kept) carry that coverage, and are drawn again
// through Generate's own call (draw_frame_kernel_input) over their
// `before` (set=corpus). Any other run records no text, so none can be
// drawn again. The proof also makes runs of pieces:
// GlyphRunRasterizer hands the old painter one piece per font run, so a run
// is one piece (the usual run) or several side by side, overlapping where
// the runs' glyphs meet. Each piece is glyph-like coverage (strokes of full
// coverage with antialiased edges, gaps of none). The old painter lays the
// pieces into one plane (glyph_run_raster.cpp's composite_pieces, copied
// below: c + p * (255 - c) / 255 in piece order) and blends it with
// composite_text_coverage, the base's own function; the kernel blends the
// pieces with blend_run. Clips: none, a fractional rectangle, a rounded one.
//
// The declaration below states principles 1-7 for glyph_kernels.cpp's
// blend_run, read against PERFORMANCE_FOCUS_STUDIES.md section 2
// (2026-12-04). Where in the kernel:
//   1 met: the run's rows are split once into bands met by one piece and
//     bands shared by several; a band's rows are blended without a per-row
//     decision.
//   2 unmet: nothing slides; no window applies.
//   3 unmet: no table.
//   4 met: a lone piece is blended where it lies, in the layout the blend
//     reads; shared rows are combined into the row buffer the blend reads.
//   5 met: the band's kind is fixed before its rows.
//   6 met: each piece byte is read once (combined into the row or blended
//     straight); the target pixel is read once.
//   7 unmet: the combine is one chain per pixel in piece order (the rule is
//     not associative under its rounding), so pieces cannot overlap.
// 8 and 9 are measured by the driver.

#include "painter_cases.hpp"
#include "src/core/text/composite/text_composite.hpp"
#include "stx_skia/glyph_kernels.hpp"

#include <array>
#include <chrono>
#include <string>
#include <vector>

namespace {
using gui_forms::render::frame::FrameRouteKind;
using gui_forms_tests::kernel_lab::CaseRandom;
using gui_forms_tests::kernel_lab::Holds;
using gui_forms_tests::kernel_lab::KindBound;
using gui_forms_tests::kernel_lab::KindTally;
namespace blit = stx_skia::blit;

// The kernel computes the old route's bytes: bound 0. The corpus's items
// under a transform group that scales were blended by Skia's A8 mask blit
// (the painter's composites give way there), which scales coverage c as
// (c + 1) / 256 where the kernel takes c / 255: one level apart, so the
// corpus set holds bound 1.
constexpr std::array<KindBound, 1> kinds{{{FrameRouteKind::glyphs, 0U, true}}};
constexpr KindBound corpus_kind{FrameRouteKind::glyphs, 1U, true};

constexpr gui_forms_tests::kernel_lab::ProofSpec spec{
    "glyph_proof",
    {"glyph_kernels.cpp",
     {Holds::met, Holds::unmet, Holds::unmet, Holds::met, Holds::met, Holds::met, Holds::unmet, Holds::unassessed,
      Holds::unassessed}},
    kinds,
};

enum class Set : std::uint8_t { one_piece, pieces_apart, pieces_meeting };
constexpr std::array<const char*, 3> set_names{"one_piece", "pieces_apart", "pieces_meeting"};
constexpr std::size_t items_per_set = 200U;
constexpr std::uint32_t frame_width = 256U;
constexpr std::uint32_t frame_height = 96U;

struct Piece final {
    std::vector<std::uint8_t> pixels;
    blit::CoverageSource source{};
};

// Glyph-like coverage: vertical and horizontal strokes, full inside, an
// antialiased level at each edge.
void fill_piece(CaseRandom& random, Piece& piece, const std::uint32_t width, const std::uint32_t height,
                const std::int64_t left, const std::int64_t top) {
    piece.pixels.assign(static_cast<std::size_t>(width) * height, 0U);
    const std::uint32_t strokes = 1U + random.below(1U + width / 4U);
    for (std::uint32_t stroke = 0U; stroke < strokes; ++stroke) {
        const bool upright = random.below(2U) == 0U;
        const std::uint32_t across = upright ? width : height;
        const std::uint32_t along = upright ? height : width;
        const std::uint32_t at = random.below(across);
        const std::uint32_t thick = 1U + random.below(3U);
        const std::uint32_t from = random.below(along);
        const std::uint32_t to = std::min(along, from + 1U + random.below(along));
        const std::uint8_t edge = static_cast<std::uint8_t>(random.below(256U));
        for (std::uint32_t k = from; k < to; ++k) {
            for (std::uint32_t t = 0U; t < thick + 2U; ++t) {
                const std::int64_t place = static_cast<std::int64_t>(at) + t - 1;
                if (place < 0 || place >= static_cast<std::int64_t>(across)) continue;
                const std::uint8_t level = (t == 0U || t == thick + 1U) ? edge : std::uint8_t{255};
                const std::size_t x = upright ? static_cast<std::size_t>(place) : k;
                const std::size_t y = upright ? k : static_cast<std::size_t>(place);
                std::uint8_t& pixel = piece.pixels[y * width + x];
                pixel = std::max(pixel, level);
            }
        }
    }
    piece.source = blit::CoverageSource{std::span<const std::uint8_t>(piece.pixels.data(), piece.pixels.size()), width,
                                        height, width, left, top};
}

// glyph_run_raster.cpp's composite_pieces: the pieces into one plane over
// their union, in order.
void composite_pieces(const std::vector<Piece>& pieces, std::vector<std::uint8_t>& plane, std::int64_t& left,
                      std::int64_t& top, std::uint32_t& width, std::uint32_t& height) {
    std::int64_t right = INT64_MIN;
    std::int64_t bottom = INT64_MIN;
    left = INT64_MAX;
    top = INT64_MAX;
    for (const Piece& piece : pieces) {
        left = std::min(left, piece.source.left);
        top = std::min(top, piece.source.top);
        right = std::max(right, piece.source.left + static_cast<std::int64_t>(piece.source.width));
        bottom = std::max(bottom, piece.source.top + static_cast<std::int64_t>(piece.source.height));
    }
    width = static_cast<std::uint32_t>(right - left);
    height = static_cast<std::uint32_t>(bottom - top);
    plane.assign(static_cast<std::size_t>(width) * height, 0U);
    for (const Piece& piece : pieces) {
        for (std::uint32_t row = 0; row < piece.source.height; ++row) {
            const std::size_t source = static_cast<std::size_t>(row) * piece.source.width;
            const std::size_t target_row = static_cast<std::size_t>(piece.source.top - top) + row;
            const std::size_t target = target_row * width + static_cast<std::size_t>(piece.source.left - left);
            for (std::uint32_t column = 0; column < piece.source.width; ++column) {
                const std::uint32_t coverage = piece.pixels[source + column];
                const std::uint32_t previous = plane[target + column];
                const std::uint32_t combined = coverage + previous * (255U - coverage) / 255U;
                plane[target + column] = static_cast<std::uint8_t>(combined);
            }
        }
    }
}

// The background PainterFrame draws, made by hand (no painter here).
void background(std::vector<std::uint8_t>& frame) {
    frame.assign(static_cast<std::size_t>(frame_width) * frame_height * 4U, 0U);
    for (std::uint32_t y = 0U; y < frame_height; ++y) {
        for (std::uint32_t x = 0U; x < frame_width; ++x) {
            std::uint8_t* const pixel = frame.data() + (static_cast<std::size_t>(y) * frame_width + x) * 4U;
            if (x < frame_width * 3U / 4U) {
                pixel[0] = 224;
                pixel[1] = 232;
                pixel[2] = 236;
                pixel[3] = 255;
            }
            if (x % 9U < 4U) {
                // 40, 90, 200 at alpha 120 over the pixel.
                const std::array<std::uint32_t, 4> stripe{(200U * 120U + 127U) / 255U, (90U * 120U + 127U) / 255U,
                                                          (40U * 120U + 127U) / 255U, 120U};
                for (std::size_t c = 0U; c < 4U; ++c) {
                    pixel[c] = static_cast<std::uint8_t>(stripe[c] + (pixel[c] * (255U - 120U) + 127U) / 255U);
                }
            }
        }
    }
}

// A corpus glyph item through Generate's call (prove_corpus_items); false
// for one the kernel does not take.
struct GlyphCorpusRoute final {
    gui_forms::render::frame::FrameKernelScratch& scratch;
    [[nodiscard]] bool draw(const gui_forms::render::frame::FrameKernelInput& in,
                            const gui_forms::render::frame::FrameTarget& target) const {
        if (!gui_forms::render::frame::frame_kernel_takes(in)) return false;
        return gui_forms::render::frame::draw_frame_kernel_input(in, target, 0.0, static_cast<double>(target.height),
                                                                 scratch);
    }
};

std::uint64_t since(const std::chrono::steady_clock::time_point started) {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - started).count());
}
} // namespace

// Usage: glyph_proof [<corpus file | split folder>]. Returns 0 when every
// set is equivalent, 1 otherwise, 2 on a corpus error.
int main(int argc, char** argv) {
    using gui_forms_tests::kernel_lab::print_line;
    CaseRandom random(0x676C797068ULL);
    std::vector<std::uint8_t> row(frame_width * 2U);
    bool equivalent = true;
    std::vector<std::uint8_t> before;
    background(before);
    for (std::size_t set_index = 0U; set_index < set_names.size(); ++set_index) {
        const Set set = static_cast<Set>(set_index);
        KindTally tally{};
        for (std::size_t index = 0U; index < items_per_set; ++index) {
            const std::uint32_t count = set == Set::one_piece ? 1U : 2U + random.below(4U);
            std::vector<Piece> pieces(count);
            std::int64_t x = static_cast<std::int64_t>(random.below(frame_width / 3U)) - 8;
            const std::int64_t baseline = static_cast<std::int64_t>(random.below(frame_height)) - 8;
            for (Piece& piece : pieces) {
                const std::uint32_t width = 3U + random.below(48U);
                const std::uint32_t height = 6U + random.below(30U);
                const std::int64_t top = baseline - static_cast<std::int64_t>(random.below(height));
                fill_piece(random, piece, width, height, x, top);
                // The next run starts where this one ends, or a few columns
                // back where its glyphs meet this run's (pieces_meeting), or
                // a gap on (pieces_apart).
                const std::int64_t step = static_cast<std::int64_t>(width);
                x += set == Set::pieces_meeting ? step - static_cast<std::int64_t>(random.below(std::min(width, 6U)))
                                                : step + static_cast<std::int64_t>(random.below(4U));
            }
            const gui_forms::Color colour = random.colour(random.below(2U) == 0U);
            gui_forms::detail::TextCompositeClip clip{};
            clip.rect = gui_forms::Rect{0.0, 0.0, static_cast<double>(frame_width), static_cast<double>(frame_height)};
            blit::ClipShape shape{};
            const std::uint32_t clip_kind = random.below(3U);
            if (clip_kind >= 1U) {
                clip.rect = gui_forms::Rect{random.between(0.0, 40.0), random.between(0.0, 30.0),
                                            random.between(60.0, 220.0), random.between(30.0, 70.0)};
            }
            shape.rect = blit::ClipArea{clip.rect.x, clip.rect.y, clip.rect.width, clip.rect.height};
            if (clip_kind == 2U) {
                clip.rounded = true;
                clip.rounded_rect = clip.rect;
                clip.radius = random.between(1.0, 14.0);
                shape.rounded = blit::RoundedClipArea{shape.rect, clip.radius};
            }
            const std::optional<blit::BlitClip> kernel_clip = blit::clip_of_shape(shape);
            // The old route: the plane, then composite_text_coverage.
            std::vector<std::uint8_t> after = before;
            std::vector<std::uint8_t> plane;
            std::uint64_t old_least = UINT64_MAX;
            for (std::size_t repeat = 0U; repeat < gui_forms_tests::kernel_lab::timing_repeats; ++repeat) {
                after = before;
                const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
                std::int64_t left = 0;
                std::int64_t top = 0;
                std::uint32_t width = 0U;
                std::uint32_t height = 0U;
                composite_pieces(pieces, plane, left, top, width, height);
                gui_forms::detail::TextCompositeTarget target{};
                target.pixels = std::span<std::uint32_t>(reinterpret_cast<std::uint32_t*>(after.data()),
                                                         static_cast<std::size_t>(frame_width) * frame_height);
                target.width = frame_width;
                target.height = frame_height;
                target.stride = frame_width;
                static_cast<void>(gui_forms::detail::composite_text_coverage(
                    gui_forms::detail::TextCoverage{std::span<const std::uint8_t>(plane.data(), plane.size()), width,
                                                    height, left, top},
                    target, clip, colour));
                old_least = std::min(old_least, since(started));
            }
            // The kernel.
            std::vector<blit::CoverageSource> sources;
            for (const Piece& piece : pieces) sources.push_back(piece.source);
            std::vector<std::uint8_t> drawn;
            std::uint64_t kernel_least = UINT64_MAX;
            bool drew = kernel_clip.has_value();
            for (std::size_t repeat = 0U; repeat < gui_forms_tests::kernel_lab::timing_repeats && drew; ++repeat) {
                drawn = before;
                const blit::BlitTarget target{drawn.data(), static_cast<std::size_t>(frame_width) * 4U, frame_width,
                                              frame_height, false};
                const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
                drew = stx_skia::glyph::blend_run(target, *kernel_clip, sources,
                                                  blit::StraightColour{colour.red, colour.green, colour.blue,
                                                                       colour.alpha},
                                                  row) == blit::BlitStatus::success;
                kernel_least = std::min(kernel_least, since(started));
            }
            const gui_forms_tests::kernel_lab::FrameDifference difference =
                drew ? gui_forms_tests::kernel_lab::frame_difference(drawn, after, frame_width)
                     : gui_forms_tests::kernel_lab::FrameDifference{255U};
            ++tally.items;
            if (drew && difference.largest <= kinds[0].bound) ++tally.within;
            if ((difference.largest > kinds[0].bound &&
                 tally.items - tally.within <= gui_forms_tests::kernel_lab::diff_report_items()) ||
                gui_forms_tests::kernel_lab::report_all_items()) {
                std::printf("diff item=%s#%zu pieces=%u drew=%d max=%u differing=%zu worst=(%zu,%zu)\n",
                            set_names[set_index], index, count, drew ? 1 : 0, difference.largest, difference.differing,
                            difference.worst_x, difference.worst_y);
            }
            tally.largest_difference = std::max(tally.largest_difference, difference.largest);
            tally.old_nanoseconds += old_least;
            tally.kernel_nanoseconds += drew ? kernel_least : 0U;
            tally.largest_row_bytes = std::max(tally.largest_row_bytes, static_cast<std::size_t>(frame_width) * 5U);
        }
        print_line(spec, kinds[0], tally, set_names[set_index]);
        if (tally.within != tally.items) equivalent = false;
    }
    if (argc >= 2) {
        KindTally tally{};
        gui_forms::render::frame::FrameKernelScratch scratch{};
        GlyphCorpusRoute route{scratch};
        const bool read = gui_forms_tests::kernel_lab::prove_corpus_items(argv[1], FrameRouteKind::glyphs,
                                                                          corpus_kind.bound, route, tally);
        if (!read) return 2;
        print_line(spec, corpus_kind, tally, "corpus");
        if (tally.within != tally.items) equivalent = false;
    }
    return equivalent ? 0 : 1;
}
