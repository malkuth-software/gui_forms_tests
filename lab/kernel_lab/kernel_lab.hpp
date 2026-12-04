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
#include <cstddef>
#include <cstdint>
#include <cstdio>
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
// from the old route's pixels that still counts as equivalent.
struct KindBound final {
    FrameRouteKind kind;
    std::uint32_t bound;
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

inline const KindBound* bound_of(const ProofSpec& spec, const FrameRouteKind kind) noexcept {
    for (const KindBound& entry : spec.kinds) {
        if (entry.kind == kind) return &entry;
    }
    return nullptr;
}

inline char holds_mark(const Holds holds) noexcept {
    return holds == Holds::met ? 'm' : holds == Holds::unmet ? 'u' : '?';
}

inline void print_line(const ProofSpec& spec, const KindBound& kind, const KindTally& tally) {
    std::array<Holds, principle_count> holds = spec.declaration.declared;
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
              << " kind=" << kind_name(kind.kind) << " items=" << tally.items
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
        if (kind == nullptr || record.route != FrameRoute::kernel || !record.kernel_takes || record.area.empty()) {
            ++skipped;
            continue;
        }
        KindTally& tally = tallies[static_cast<std::size_t>(kind - spec.kinds.data())];
        FrameTarget target{};
        target.pixels = frame.data();
        target.row_bytes = static_cast<std::size_t>(width) * 4U;
        target.width = width;
        target.height = height;
        std::uint64_t least = UINT64_MAX;
        bool drew = true;
        for (std::size_t repeat = 0U; repeat < timing_repeats; ++repeat) {
            place_before(record, frame, width);
            const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
            drew = gui_forms::render::frame::draw_frame_kernel_input(record.input, target, 0.0,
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
