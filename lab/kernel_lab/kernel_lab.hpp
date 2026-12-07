#pragma once

// The kernel lab's driver (README.md is the brief): one proof program per
// stx_skia kernel file reads a corpus (gui_forms src/render/frame/
// frame_corpus.hpp), through its split (corpus_split_files.hpp: only the files
// of the proof's kinds are read), redraws each captured item of its kinds with the
// kernel compiled into the program over the item's `before`, compares the
// result with the old painter route's `after`, times both, and prints one
// line per kind.
//
// The line says, per kind: the items proved, whether every one landed
// within the kind's bound, the largest channel difference, the old route's
// and the kernel's summed nanoseconds and which is faster, and the nine
// principles of PERFORMANCE_FOCUS_STUDIES.md §2 as met, unmet or
// unassessed. Principles 8 (working set in the first-level cache) and 9
// (measured against an exact reference) are measured here; the other seven
// are declared by the proof from a reading of its kernel, as
// ~/Developer/work/conv/PERFORMANCE_REVIEW.md reads the CONV kernels.
//
// Header-only and run by hand: measurement programs, not tests.

#include "corpus_split_files.hpp"
#include "src/render/frame/frame_corpus.hpp"
#include "src/render/frame/frame_kernel.hpp"
#include "src/render/frame/frame_kernel_scratch.hpp"
#include "src/render/frame/frame_routes.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#ifndef GUI_FORMS_KERNEL_LAB_BASE_COMMIT
#define GUI_FORMS_KERNEL_LAB_BASE_COMMIT "unknown"
#endif

namespace gui_forms_tests::kernel_lab {

using gui_forms::render::frame::FrameCorpusRead;
using gui_forms::render::frame::FrameCorpusReader;
using gui_forms::render::frame::FrameCorpusRecord;
using gui_forms::render::frame::FrameCorpusSource;
using gui_forms::render::frame::FrameKernelScratch;
using gui_forms::render::frame::FramePixelRect;
using gui_forms::render::frame::FrameRoute;
using gui_forms::render::frame::FrameRouteKind;
using gui_forms::render::frame::FrameTarget;

inline constexpr std::size_t principle_count = 9U;
// The first-level data cache principle 8 is measured against: the smallest
// of the machines the lab runs on (Apple M-series 128 KiB, x86 32-48 KiB).
inline constexpr std::size_t first_level_cache_bytes = 32U * 1024U;
// Each item is drawn this many times; the least time is kept.
inline constexpr std::size_t timing_repeats = 5U;

enum class Holds : std::uint8_t {
    unassessed,
    met,
    unmet,
};

// What a proof declares about its kernel file, principle by principle
// (index 0 is principle 1). The entries for 8 and 9 are ignored: measured.
struct KernelDeclaration final {
    std::string_view kernel_file;
    std::array<Holds, principle_count> declared{};
};

// A kind the proof takes and its bound: the largest channel difference
// from the old route's pixels that still counts as equivalent. `declared`:
// the kind's kernel is the code the proof's declaration was read from, so its
// line carries principles 1-7 as declared; otherwise they print unassessed
// (a kernel file holds several kernels, read one at a time).
struct KindBound final {
    FrameRouteKind kind;
    std::uint32_t bound;
    bool declared{};
};

struct ProofSpec final {
    std::string_view name;
    KernelDeclaration declaration;
    std::span<const KindBound> kinds;
};

// What one kind's items came to.
struct KindTally final {
    std::uint64_t items{};
    std::uint64_t within{};
    std::uint32_t largest_difference{};
    std::uint64_t old_nanoseconds{};
    std::uint64_t kernel_nanoseconds{};
    // The largest per-row working set of an item: its destination row, a
    // coverage row and a source row.
    std::size_t largest_row_bytes{};
};

// The corpus file, read with the C library (the lab is a tool).
inline std::size_t read_file(void* const context, const std::span<std::uint8_t> into) noexcept {
    return std::fread(into.data(), 1U, into.size(), static_cast<std::FILE*>(context));
}

// The frame-size target with the record's `before` in its area, the rest
// transparent.
inline void place_before(const FrameCorpusRecord& record, std::vector<std::uint8_t>& frame, const std::uint32_t width) {
    const FramePixelRect area = record.area;
    const std::size_t row_bytes = static_cast<std::size_t>(area.right - area.left) * 4U;
    for (std::int64_t row = area.top; row < area.bottom; ++row) {
        std::memcpy(frame.data() + static_cast<std::size_t>(row) * width * 4U +
                        static_cast<std::size_t>(area.left) * 4U,
                    record.before.data() + static_cast<std::size_t>(row - area.top) * row_bytes, row_bytes);
    }
}

inline std::uint32_t area_difference(const FrameCorpusRecord& record, const std::vector<std::uint8_t>& frame,
                                     const std::uint32_t width) {
    const FramePixelRect area = record.area;
    const std::size_t row_bytes = static_cast<std::size_t>(area.right - area.left) * 4U;
    std::uint32_t largest = 0U;
    for (std::int64_t row = area.top; row < area.bottom; ++row) {
        const std::uint8_t* const drawn =
            frame.data() + static_cast<std::size_t>(row) * width * 4U + static_cast<std::size_t>(area.left) * 4U;
        const std::uint8_t* const expected = record.after.data() + static_cast<std::size_t>(row - area.top) * row_bytes;
        for (std::size_t byte = 0U; byte < row_bytes; ++byte) {
            const std::uint32_t difference =
                drawn[byte] > expected[byte] ? drawn[byte] - expected[byte] : expected[byte] - drawn[byte];
            largest = std::max(largest, difference);
        }
    }
    return largest;
}

// The diff report (KERNEL_LAB_DIFF=<n> in the environment): up to n items
// per kind beyond their bound, each with its input, the pixels that differ
// and its worst pixel (before, the old route's after, the kernel's), so a
// coder can tell which side is wrong. 0 or unset prints nothing.
inline std::uint64_t diff_report_items() noexcept {
    const char* const value = std::getenv("KERNEL_LAB_DIFF");
    if (value == nullptr) return 0U;
    return std::strtoull(value, nullptr, 10);
}

// KERNEL_LAB_ALL=1: every item reported, within its bound or not, with its
// old and kernel times (for finding where a kind's time goes).
inline bool report_all_items() noexcept {
    const char* const value = std::getenv("KERNEL_LAB_ALL");
    return value != nullptr && value[0] == '1';
}

inline void print_word(const std::uint8_t* const pixel) {
    std::printf("bgra(%u,%u,%u,%u)", pixel[0], pixel[1], pixel[2], pixel[3]);
}

inline void report_item(const FrameCorpusRecord& record, const std::vector<std::uint8_t>& frame,
                        const std::uint32_t width, const std::uint32_t difference, const std::uint64_t kernel_ns) {
    const gui_forms::render::frame::FrameKernelInput& in = record.input;
    const FramePixelRect area = record.area;
    const std::size_t row_bytes = static_cast<std::size_t>(area.right - area.left) * 4U;
    std::size_t differing = 0U;
    std::int64_t worst_x = area.left;
    std::int64_t worst_y = area.top;
    std::uint32_t worst = 0U;
    for (std::int64_t row = area.top; row < area.bottom; ++row) {
        for (std::int64_t column = area.left; column < area.right; ++column) {
            const std::uint8_t* const drawn = frame.data() + static_cast<std::size_t>(row) * width * 4U +
                                              static_cast<std::size_t>(column) * 4U;
            const std::uint8_t* const expected = record.after.data() +
                                                 static_cast<std::size_t>(row - area.top) * row_bytes +
                                                 static_cast<std::size_t>(column - area.left) * 4U;
            std::uint32_t largest = 0U;
            for (std::size_t channel = 0U; channel < 4U; ++channel) {
                const std::uint32_t d = drawn[channel] > expected[channel] ? drawn[channel] - expected[channel]
                                                                         : expected[channel] - drawn[channel];
                largest = std::max(largest, d);
            }
            if (largest != 0U) ++differing;
            if (largest > worst) {
                worst = largest;
                worst_x = column;
                worst_y = row;
            }
        }
    }
    std::printf("diff kind=%s max=%u differing=%zu of %lld area=[%lld,%lld,%lld,%lld) map=(%.9g,%.9g,%.9g,%.9g)"
                " box=(%.9g,%.9g,%.9g,%.9g) clip=(%.9g,%.9g,%.9g,%.9g) rect=(%.9g,%.9g,%.9g,%.9g)"
                " radii=(%.9g,%.9g,%.9g,%.9g) from=(%.9g,%.9g) to=(%.9g,%.9g) stroke_width=%.9g"
                " colour=rgba(%u,%u,%u,%u) stroke_colour=rgba(%u,%u,%u,%u)\n",
                std::string(kind_name(in.kind)).c_str(), difference, differing,
                static_cast<long long>((area.right - area.left) * (area.bottom - area.top)),
                static_cast<long long>(area.left), static_cast<long long>(area.top),
                static_cast<long long>(area.right), static_cast<long long>(area.bottom), in.map_a, in.map_d,
                in.map_e, in.map_f, in.box.x, in.box.y, in.box.width, in.box.height, in.clip.x, in.clip.y,
                in.clip.width, in.clip.height, in.rect.x, in.rect.y, in.rect.width, in.rect.height,
                in.radii.top_left, in.radii.top_right, in.radii.bottom_right, in.radii.bottom_left, in.from.x,
                in.from.y, in.to.x, in.to.y, in.stroke.width, in.colour.red, in.colour.green, in.colour.blue,
                in.colour.alpha, in.stroke.color.red, in.stroke.color.green, in.stroke.color.blue,
                in.stroke.color.alpha);
    std::printf("  old_ns=%llu kernel_ns=%llu join=%d\n", static_cast<unsigned long long>(record.old_route_nanoseconds),
                static_cast<unsigned long long>(kernel_ns), static_cast<int>(in.stroke.join));
    const std::size_t at = static_cast<std::size_t>(worst_y - area.top) * row_bytes +
                           static_cast<std::size_t>(worst_x - area.left) * 4U;
    std::printf("  worst at (%lld,%lld) before=", static_cast<long long>(worst_x), static_cast<long long>(worst_y));
    print_word(record.before.data() + at);
    std::printf(" old=");
    print_word(record.after.data() + at);
    std::printf(" kernel=");
    print_word(frame.data() + static_cast<std::size_t>(worst_y) * width * 4U + static_cast<std::size_t>(worst_x) * 4U);
    std::printf("\n");
    // The worst pixel's row across the area: old/kernel alpha-or-blue per column (at most 48 columns).
    std::printf("  row %lld old|kernel:", static_cast<long long>(worst_y));
    const std::int64_t first = std::max(area.left, worst_x - 24);
    const std::int64_t last = std::min(area.right, first + 48);
    for (std::int64_t column = first; column < last; ++column) {
        const std::size_t offset = static_cast<std::size_t>(worst_y - area.top) * row_bytes +
                                   static_cast<std::size_t>(column - area.left) * 4U;
        const std::uint8_t* const drawn = frame.data() + static_cast<std::size_t>(worst_y) * width * 4U +
                                          static_cast<std::size_t>(column) * 4U;
        std::printf(" %u|%u", record.after[offset], drawn[0]);
    }
    std::printf("\n");
    std::fflush(stdout);
}

// KERNEL_LAB_ROUTE_SNAP=1: an experiment on the route (gui_forms
// frame_kernel.cpp), not the kernel. It shows what a route that snaps as the
// painter does would draw: the input's clip snapped to whole pixels, each
// edge rounded halves upward as Skia's non-antialiased clipRect rounds the
// painter's clip (SkScalarRoundToInt), and a fill_store's box snapped as
// fill_rect snaps it (detail::snap_device_edge, halves upward).
inline bool route_snap_experiment() noexcept {
    const char* const value = std::getenv("KERNEL_LAB_ROUTE_SNAP");
    return value != nullptr && value[0] == '1';
}

inline gui_forms::Rect snapped_rect(const gui_forms::Rect rect) noexcept {
    const double left = std::floor(rect.x + 0.5);
    const double top = std::floor(rect.y + 0.5);
    const double right = std::floor(rect.x + rect.width + 0.5);
    const double bottom = std::floor(rect.y + rect.height + 0.5);
    return gui_forms::Rect{left, top, std::max(0.0, right - left), std::max(0.0, bottom - top)};
}

inline gui_forms::render::frame::FrameKernelInput route_snapped(gui_forms::render::frame::FrameKernelInput input) noexcept {
    input.clip = snapped_rect(input.clip);
    if (input.kind == FrameRouteKind::fill_store) input.box = snapped_rect(input.box);
    return input;
}

inline const KindBound* bound_of(const ProofSpec& spec, const FrameRouteKind kind) noexcept {
    for (const KindBound& entry : spec.kinds) {
        if (entry.kind == kind) return &entry;
    }
    return nullptr;
}

inline char holds_mark(const Holds holds) noexcept {
    return holds == Holds::met ? 'm' : holds == Holds::unmet ? 'u' : '?';
}

// `set`: for items the proof makes itself (painter_cases.hpp), the set they
// belong to; empty for corpus items.
inline void print_line(const ProofSpec& spec, const KindBound& kind, const KindTally& tally,
                       const std::string_view set = {}) {
    std::array<Holds, principle_count> holds{};
    if (kind.declared) holds = spec.declaration.declared;
    const bool equivalent = tally.items > 0U && tally.within == tally.items;
    holds[7] = tally.largest_row_bytes <= first_level_cache_bytes ? Holds::met : Holds::unmet;
    holds[8] = tally.items == 0U ? Holds::unassessed : equivalent ? Holds::met : Holds::unmet;
    std::string met;
    std::string unmet;
    std::string unassessed;
    for (std::size_t index = 0U; index < principle_count; ++index) {
        std::string& into = holds[index] == Holds::met ? met : holds[index] == Holds::unmet ? unmet : unassessed;
        if (!into.empty()) into += ',';
        into += std::to_string(index + 1U);
    }
    const bool faster = tally.kernel_nanoseconds < tally.old_nanoseconds;
    std::cout << "kernel_lab proof=" << spec.name << " kernel=" << spec.declaration.kernel_file
              << " kind=" << kind_name(kind.kind);
    if (!set.empty()) std::cout << " set=" << set;
    std::cout << " items=" << tally.items
              << " equivalent=" << (equivalent ? "yes" : "no") << " bound=" << kind.bound
              << " max_diff=" << tally.largest_difference << " old_ns=" << tally.old_nanoseconds
              << " kernel_ns=" << tally.kernel_nanoseconds << ' ' << (faster ? "faster" : "slower")
              << " principles met=" << (met.empty() ? "-" : met) << " unmet=" << (unmet.empty() ? "-" : unmet)
              << " unassessed=" << (unassessed.empty() ? "-" : unassessed)
              << " base=" << GUI_FORMS_KERNEL_LAB_BASE_COMMIT << '\n';
}

// One corpus file's items of the proof's kinds, drawn and tallied. False
// when the file is malformed.
inline bool prove_file(const ProofSpec& spec, std::FILE* const file, std::vector<KindTally>& tallies,
                       std::uint64_t& skipped) {
    FrameCorpusReader reader(FrameCorpusSource{&read_file, file});
    std::vector<std::uint8_t> frame;
    FrameKernelScratch scratch{};
    std::uint32_t width = 0U;
    std::uint32_t height = 0U;
    for (;;) {
        const FrameCorpusRead read = reader.next();
        if (read == FrameCorpusRead::end) return true;
        if (read == FrameCorpusRead::malformed) return false;
        if (read == FrameCorpusRead::frame) {
            width = reader.frame().width;
            height = reader.frame().height;
            frame.assign(static_cast<std::size_t>(width) * height * 4U, 0U);
            continue;
        }
        const FrameCorpusRecord& record = reader.record();
        const KindBound* const kind = bound_of(spec, record.input.kind);
        // Taken when captured and by the route the proof is built with (a
        // tree build may decline what the capture's route took).
        if (kind == nullptr || record.route != FrameRoute::kernel || !record.kernel_takes || record.area.empty() ||
            !gui_forms::render::frame::frame_kernel_takes(record.input)) {
            ++skipped;
            continue;
        }
        KindTally& tally = tallies[static_cast<std::size_t>(kind - spec.kinds.data())];
        FrameTarget target{};
        target.pixels = frame.data();
        target.row_bytes = static_cast<std::size_t>(width) * 4U;
        target.width = width;
        target.height = height;
        const gui_forms::render::frame::FrameKernelInput input =
            route_snap_experiment() ? route_snapped(record.input) : record.input;
        std::uint64_t least = UINT64_MAX;
        bool drew = true;
        for (std::size_t repeat = 0U; repeat < timing_repeats; ++repeat) {
            place_before(record, frame, width);
            const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
            drew = gui_forms::render::frame::draw_frame_kernel_input(input, target, 0.0,
                                                                     static_cast<double>(height), scratch);
            const std::chrono::steady_clock::duration elapsed = std::chrono::steady_clock::now() - started;
            least = std::min(least, static_cast<std::uint64_t>(
                                        std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count()));
            if (!drew) break;
        }
        const std::uint32_t difference = drew ? area_difference(record, frame, width) : 255U;
        const std::size_t area_width = static_cast<std::size_t>(record.area.right - record.area.left);
        ++tally.items;
        if (drew && difference <= (*kind).bound) ++tally.within;
        if (drew && ((difference > (*kind).bound && tally.items - tally.within <= diff_report_items()) ||
                     report_all_items())) {
            report_item(record, frame, width, difference, least);
        }
        tally.largest_difference = std::max(tally.largest_difference, difference);
        tally.old_nanoseconds += record.old_route_nanoseconds;
        tally.kernel_nanoseconds += drew ? least : 0U;
        tally.largest_row_bytes =
            std::max(tally.largest_row_bytes, area_width * 4U + area_width + record.input.source_row_bytes);
    }
}

// Usage: <proof> <corpus file | split folder> [--whole]. A corpus file is
// read through its split, `<corpus>.kinds/`, made on the first run (one
// pass over the whole corpus) and again when the corpus or the base
// changed; then each run reads only its kinds' files. A split folder is
// read as it is, if it was made on this base. `--whole` reads the whole
// corpus file, as before the split. Returns 0 when every kind it took was
// equivalent, 1 when one was not, 2 on a usage or corpus error.
inline int run_proof(const ProofSpec& spec, const int argc, char** const argv) {
    const bool whole = argc == 3 && std::string_view(argv[2]) == "--whole";
    if (argc != 2 && !whole) {
        std::cerr << "usage: " << spec.name << " <corpus file | split folder> [--whole]\n";
        return 2;
    }
    const std::filesystem::path given(argv[1]);
    std::error_code error;
    std::vector<std::filesystem::path> paths;
    std::string source = "whole";
    if (std::filesystem::is_directory(given, error)) {
        std::ifstream index(given / "index.txt");
        std::string first;
        std::string size_line;
        std::string base_line;
        if (!std::getline(index, first) || !std::getline(index, size_line) || !std::getline(index, base_line) ||
            first != split_index_first_line || base_line != std::string("base=") + GUI_FORMS_KERNEL_LAB_BASE_COMMIT) {
            std::cerr << spec.name << ": " << given.string() << " is not a split made on base "
                      << GUI_FORMS_KERNEL_LAB_BASE_COMMIT << '\n';
            return 2;
        }
        source = "split";
        for (const KindBound& kind : spec.kinds) paths.push_back(given / (std::string(kind_name(kind.kind)) + ".corpus"));
    } else if (whole) {
        paths.push_back(given);
    } else {
        std::string problem;
        const std::filesystem::path folder = ensure_split(given, GUI_FORMS_KERNEL_LAB_BASE_COMMIT, problem);
        if (folder.empty()) {
            std::cerr << spec.name << ": " << problem << '\n';
            return 2;
        }
        source = "split";
        for (const KindBound& kind : spec.kinds) paths.push_back(folder / (std::string(kind_name(kind.kind)) + ".corpus"));
    }

    std::vector<KindTally> tallies(spec.kinds.size());
    std::uint64_t skipped = 0U;
    std::uintmax_t bytes_read = 0U;
    for (const std::filesystem::path& path : paths) {
        // A kind with no items in the split has no file.
        if (source == "split" && !std::filesystem::exists(path, error)) continue;
        std::FILE* const file = std::fopen(path.string().c_str(), "rb");
        if (file == nullptr) {
            std::cerr << spec.name << ": cannot open " << path.string() << '\n';
            return 2;
        }
        const bool read = prove_file(spec, file, tallies, skipped);
        static_cast<void>(std::fclose(file));
        if (!read) {
            std::cerr << spec.name << ": " << path.string() << " is malformed or of another version\n";
            return 2;
        }
        bytes_read += std::filesystem::file_size(path, error);
    }
    bool all_equivalent = true;
    for (std::size_t index = 0U; index < spec.kinds.size(); ++index) {
        print_line(spec, spec.kinds[index], tallies[index]);
        if (tallies[index].within != tallies[index].items) all_equivalent = false;
    }
    std::cout << "kernel_lab proof=" << spec.name << " skipped=" << skipped << " read=" << source
              << " bytes_read=" << bytes_read << '\n';
    return all_equivalent ? 0 : 1;
}

} // namespace gui_forms_tests::kernel_lab
