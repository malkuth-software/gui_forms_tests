#pragma once

// The kernel lab's second driver (README.md, "Painter kinds"): for the kinds
// the old painter still draws (gradient, shadow, glyphs), which the corpus
// holds few or none of, a proof makes its own items and draws each twice:
// once by the old painter itself (SkiaRaster, the base's gui_forms_skia, the
// calls Generate's painter route makes for the item), once by the kernel
// through the proof's route adapter (the code gui_forms' frame route runs
// for the kind), both over the same background. It compares the two frames
// and times both, and prints the same line as the corpus driver with the
// set the items came from. The corpus's own items of the kind, when it holds
// any it can redraw, are proved too (prove_corpus_items): their `before` and
// `after` are the painter's, captured from real frames.
//
// Header-only and run by hand, as kernel_lab.hpp.

#include "kernel_lab.hpp"

#include "gui_forms/types/damage_region/damage_region.hpp"
#include "skia_raster.hpp"
#include "stx_skia/blit_kernels.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace gui_forms_tests::kernel_lab {

// A frame the old painter draws on: `width` x `height` device pixels at
// `scale` device pixels per logical unit (width and height divisible by
// the scale's denominator, so the logical size maps back exactly).
class PainterFrame final {
public:
    PainterFrame(const std::uint32_t width, const std::uint32_t height, const double scale)
        : width_(width), height_(height), scale_(scale) {
        static_cast<void>(raster_.resize(gui_forms::Size{width / scale, height / scale}, scale));
    }

    [[nodiscard]] bool ready() const noexcept {
        return raster_.pixels() != nullptr && raster_.pixel_width() == width_ && raster_.pixel_height() == height_;
    }
    [[nodiscard]] std::uint32_t width() const noexcept { return width_; }
    [[nodiscard]] std::uint32_t height() const noexcept { return height_; }
    [[nodiscard]] double scale() const noexcept { return scale_; }
    [[nodiscard]] gui_forms::render::SkiaRaster& painter() noexcept { return raster_; }

    // A new frame over the whole raster, under the frame's scale, with the
    // background: an opaque ground over the left three quarters, the right
    // quarter transparent, and translucent stripes across both, so a kernel
    // blends onto opaque, translucent and transparent pixels.
    void begin_with_background() {
        gui_forms::DamageRegion whole;
        whole.add(gui_forms::Rect{0.0, 0.0, width_ / scale_, height_ / scale_});
        raster_.begin_frame(whole);
        raster_.clear_transparent();
        const double logical_width = width_ / scale_;
        const double logical_height = height_ / scale_;
        raster_.fill_rect(gui_forms::Rect{0.0, 0.0, logical_width * 0.75, logical_height},
                          gui_forms::Color{236, 232, 224, 255});
        for (std::uint32_t column = 0U; column < width_; column += 9U) {
            raster_.fill_rect(gui_forms::Rect{column / scale_, 0.0, 4.0 / scale_, logical_height},
                              gui_forms::Color{40, 90, 200, 120});
        }
    }
    void end() { raster_.end_frame(); }

    // The raster's pixels, rows packed (width * 4 bytes each).
    void copy_into(std::vector<std::uint8_t>& into) const {
        const std::size_t packed = static_cast<std::size_t>(width_) * 4U;
        into.resize(packed * height_);
        const std::uint8_t* const pixels = static_cast<const std::uint8_t*>(raster_.pixels());
        for (std::uint32_t row = 0U; row < height_; ++row) {
            std::memcpy(into.data() + row * packed, pixels + row * raster_.row_bytes(), packed);
        }
    }

private:
    gui_forms::render::SkiaRaster raster_;
    std::uint32_t width_;
    std::uint32_t height_;
    double scale_;
};

// The kernel's view of a packed frame.
inline FrameTarget packed_target(std::vector<std::uint8_t>& pixels, const std::uint32_t width,
                                 const std::uint32_t height) noexcept {
    FrameTarget target{};
    target.pixels = pixels.data();
    target.row_bytes = static_cast<std::size_t>(width) * 4U;
    target.width = width;
    target.height = height;
    return target;
}

inline stx_skia::blit::BlitTarget blit_target_of(const FrameTarget& target) noexcept {
    stx_skia::blit::BlitTarget result{};
    result.pixels = target.pixels;
    result.row_bytes = target.row_bytes;
    result.width = target.width;
    result.height = target.height;
    result.opaque = target.opaque;
    return result;
}

// The largest channel difference between two packed frames, and the pixels
// that differ at all.
struct FrameDifference final {
    std::uint32_t largest{};
    std::size_t differing{};
    std::size_t worst_x{};
    std::size_t worst_y{};
};

inline FrameDifference frame_difference(const std::vector<std::uint8_t>& drawn, const std::vector<std::uint8_t>& expected,
                                        const std::uint32_t width) {
    FrameDifference result{};
    for (std::size_t at = 0U; at + 3U < drawn.size() && at + 3U < expected.size(); at += 4U) {
        std::uint32_t largest = 0U;
        for (std::size_t channel = 0U; channel < 4U; ++channel) {
            const std::uint32_t a = drawn[at + channel];
            const std::uint32_t b = expected[at + channel];
            largest = std::max(largest, a > b ? a - b : b - a);
        }
        if (largest != 0U) ++result.differing;
        if (largest > result.largest) {
            result.largest = largest;
            result.worst_x = (at / 4U) % width;
            result.worst_y = (at / 4U) / width;
        }
    }
    return result;
}

inline std::uint64_t nanoseconds_since(const std::chrono::steady_clock::time_point started) noexcept {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - started).count());
}

// One made item: drawn by `item.paint(SkiaRaster&)` on the old painter
// (timed alone, the background drawn before the clock starts) and by
// `item.kernel(const FrameTarget&)` over the same background (the packed
// frame; false when the route refused the item, which then counts as
// beyond its bound). `label` names the item in the diff report
// (KERNEL_LAB_DIFF, KERNEL_LAB_ALL as kernel_lab.hpp).
template <typename MadeCase>
void prove_made_item(PainterFrame& frame, const std::string& label, const std::uint32_t bound, MadeCase& item,
                     KindTally& tally, const std::size_t row_bytes) {
    std::vector<std::uint8_t> before;
    std::vector<std::uint8_t> after;
    std::uint64_t old_least = UINT64_MAX;
    for (std::size_t repeat = 0U; repeat < timing_repeats; ++repeat) {
        frame.begin_with_background();
        if (repeat == 0U) frame.copy_into(before);
        const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
        item.paint(frame.painter());
        old_least = std::min(old_least, nanoseconds_since(started));
        frame.end();
    }
    frame.copy_into(after);
    std::vector<std::uint8_t> drawn;
    std::uint64_t kernel_least = UINT64_MAX;
    bool drew = true;
    for (std::size_t repeat = 0U; repeat < timing_repeats && drew; ++repeat) {
        drawn = before;
        const FrameTarget target = packed_target(drawn, frame.width(), frame.height());
        const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
        drew = item.kernel(target);
        kernel_least = std::min(kernel_least, nanoseconds_since(started));
    }
    const FrameDifference difference = drew ? frame_difference(drawn, after, frame.width()) : FrameDifference{255U};
    ++tally.items;
    if (drew && difference.largest <= bound) ++tally.within;
    const bool beyond = !drew || difference.largest > bound;
    if ((beyond && tally.items - tally.within <= diff_report_items()) || report_all_items()) {
        std::printf("diff item=%s drew=%d max=%u differing=%zu old_ns=%llu kernel_ns=%llu", label.c_str(), drew ? 1 : 0,
                    difference.largest, difference.differing, static_cast<unsigned long long>(old_least),
                    static_cast<unsigned long long>(drew ? kernel_least : 0U));
        if (drew && difference.largest != 0U) {
            const std::size_t at = (difference.worst_y * frame.width() + difference.worst_x) * 4U;
            std::printf(" worst=(%zu,%zu) before=", difference.worst_x, difference.worst_y);
            print_word(before.data() + at);
            std::printf(" old=");
            print_word(after.data() + at);
            std::printf(" kernel=");
            print_word(drawn.data() + at);
            // The worst pixel's column, three rows either side: before, old
            // and kernel words.
            std::printf("\n  column %zu:", difference.worst_x);
            for (std::size_t y = difference.worst_y >= 3U ? difference.worst_y - 3U : 0U;
                 y < std::min<std::size_t>(frame.height(), difference.worst_y + 4U); ++y) {
                const std::size_t place = (y * frame.width() + difference.worst_x) * 4U;
                std::printf(" y%zu ", y);
                print_word(before.data() + place);
                std::printf(">");
                print_word(after.data() + place);
                std::printf("|");
                print_word(drawn.data() + place);
            }
        }
        std::printf("\n");
        std::fflush(stdout);
    }
    tally.largest_difference = std::max(tally.largest_difference, difference.largest);
    tally.old_nanoseconds += old_least;
    tally.kernel_nanoseconds += drew ? kernel_least : 0U;
    tally.largest_row_bytes = std::max(tally.largest_row_bytes, row_bytes);
}

// The corpus's items of `kind` the old painter drew (route painter): each
// drawn by `route.draw(const FrameKernelInput&, const FrameTarget&)` over
// its `before` and compared with its `after` over
// its area, as prove_file compares a kernel item. `corpus` is a corpus file
// (read through its split) or a split folder; an absent kind file is no
// items. False when the corpus cannot be read.
template <typename CorpusRoute>
bool prove_corpus_items(const std::string& corpus, const FrameRouteKind kind, const std::uint32_t bound,
                        CorpusRoute& route, KindTally& tally) {
    std::error_code error;
    std::filesystem::path folder(corpus);
    if (!std::filesystem::is_directory(folder, error)) {
        std::string problem;
        folder = ensure_split(folder, GUI_FORMS_KERNEL_LAB_BASE_COMMIT, problem);
        if (folder.empty()) {
            std::cerr << "kernel_lab: " << problem << '\n';
            return false;
        }
    }
    const std::filesystem::path path = folder / (std::string(kind_name(kind)) + ".corpus");
    if (!std::filesystem::exists(path, error)) return true;
    std::FILE* const file = std::fopen(path.string().c_str(), "rb");
    if (file == nullptr) return false;
    FrameCorpusReader reader(FrameCorpusSource{&read_file, file});
    std::vector<std::uint8_t> frame;
    std::uint32_t width = 0U;
    std::uint32_t height = 0U;
    bool read_whole = true;
    for (;;) {
        const FrameCorpusRead read = reader.next();
        if (read == FrameCorpusRead::end) break;
        if (read == FrameCorpusRead::malformed) {
            read_whole = false;
            break;
        }
        if (read == FrameCorpusRead::frame) {
            width = reader.frame().width;
            height = reader.frame().height;
            frame.assign(static_cast<std::size_t>(width) * height * 4U, 0U);
            continue;
        }
        const FrameCorpusRecord& record = reader.record();
        if (record.input.kind != kind || record.area.empty()) continue;
        const FrameTarget target = packed_target(frame, width, height);
        std::uint64_t least = UINT64_MAX;
        bool drew = true;
        for (std::size_t repeat = 0U; repeat < timing_repeats && drew; ++repeat) {
            place_before(record, frame, width);
            const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
            drew = route.draw(record.input, target);
            least = std::min(least, nanoseconds_since(started));
        }
        const std::uint32_t difference = drew ? area_difference(record, frame, width) : 255U;
        ++tally.items;
        if (drew && difference <= bound) ++tally.within;
        if (drew && ((difference > bound && tally.items - tally.within <= diff_report_items()) ||
                     report_all_items())) {
            report_item(record, frame, width, difference, least);
        }
        const std::size_t area_width = static_cast<std::size_t>(record.area.right - record.area.left);
        tally.largest_difference = std::max(tally.largest_difference, difference);
        tally.old_nanoseconds += record.old_route_nanoseconds;
        tally.kernel_nanoseconds += drew ? least : 0U;
        tally.largest_row_bytes = std::max(tally.largest_row_bytes, area_width * 5U);
    }
    static_cast<void>(std::fclose(file));
    return read_whole;
}

// A small deterministic generator for made items (xorshift64*).
class CaseRandom final {
public:
    explicit CaseRandom(const std::uint64_t seed) noexcept : state_(seed == 0U ? 0x9E3779B97F4A7C15ULL : seed) {}
    std::uint64_t next() noexcept {
        state_ ^= state_ >> 12U;
        state_ ^= state_ << 25U;
        state_ ^= state_ >> 27U;
        return state_ * 0x2545F4914F6CDD1DULL;
    }
    // [0, bound)
    std::uint32_t below(const std::uint32_t bound) noexcept {
        return bound == 0U ? 0U : static_cast<std::uint32_t>(next() % bound);
    }
    // [low, high)
    double between(const double low, const double high) noexcept {
        const double unit = static_cast<double>(next() >> 11U) * (1.0 / 9007199254740992.0);
        return low + (high - low) * unit;
    }
    gui_forms::Color colour(const bool translucent) noexcept {
        const std::uint8_t alpha = translucent ? static_cast<std::uint8_t>(40U + below(200U)) : std::uint8_t{255};
        return gui_forms::Color{static_cast<std::uint8_t>(below(256U)), static_cast<std::uint8_t>(below(256U)),
                                static_cast<std::uint8_t>(below(256U)), alpha};
    }

private:
    std::uint64_t state_;
};

} // namespace gui_forms_tests::kernel_lab
