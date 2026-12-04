#pragma once

// The kernel lab's split corpus (README.md, "The split"): one pass over a
// corpus writes, per route kind, a corpus of its own holding only that
// kind's items a proof takes (routed to the kernel, which takes them as
// placed, or of a painter kind a proof redraws: painter_kind_proved), each
// after the frame record it belongs to. A proof then reads
// its kinds' files and nothing else: at base 5ffc0d8c5 the whole corpus is
// 19 GB, most of it items of kinds no proof reads (pixels_other,
// coverage_kept).
//
// The records are copied byte for byte, so each kind's file is a corpus of
// the same version (gui_forms src/render/frame/frame_corpus.hpp), read by
// the same FrameCorpusReader; only the kind byte, the route byte and the
// kernel-takes byte of an item are looked at (the first three bytes of its
// body, frame_corpus.cpp encode_item).
//
// This header is the split itself, over a source and a sink, held by
// frame_corpus_tests on a hand-made corpus; corpus_split_files.hpp puts it
// in a folder beside the corpus file.

#include "src/render/frame/frame_corpus.hpp"
#include "src/render/frame/frame_routes.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace gui_forms_tests::kernel_lab {

using gui_forms::render::frame::frame_route_kind_count;
using gui_forms::render::frame::FrameCorpusSource;
using gui_forms::render::frame::FrameRoute;
using gui_forms::render::frame::FrameRouteKind;

inline constexpr std::string_view split_index_first_line = "kernel_lab corpus split v2";
inline constexpr std::size_t corpus_header_bytes = 16U;
inline constexpr std::uint8_t corpus_frame_tag = 1U;
inline constexpr std::uint8_t corpus_item_tag = 2U;

inline std::string_view kind_name(const FrameRouteKind kind) noexcept {
    constexpr std::array<std::string_view, frame_route_kind_count> names{
        "fill_store", "fill_blend",  "pixels_in_place",     "pixels_other", "coverage_mask", "coverage_kept",
        "rect_fill",  "rounded_rect_fill", "rect_stroke", "rounded_rect_stroke", "line", "path_fill",
        "path_stroke", "gradient", "shadow", "glyphs"};
    const std::size_t index = static_cast<std::size_t>(kind);
    return index < names.size() ? names[index] : std::string_view("unknown");
}

// The kinds the old painter still draws whose items a proof redraws whatever
// their route: gradients and shadows, recorded whole (gradient_proof and
// shadow_proof draw them with the kernels the route will call). Glyphs are
// not among them: the corpus records their colour and box but not their text.
inline bool painter_kind_proved(const FrameRouteKind kind) noexcept {
    return kind == FrameRouteKind::gradient || kind == FrameRouteKind::shadow;
}

// Where a kind's bytes go: `write` is called with the corpus header (once,
// before the kind's first record) and with whole records, in order. It
// returns false when it could not keep them, and the split then fails.
using SplitWrite = bool (*)(void* context, FrameRouteKind kind, std::span<const std::uint8_t> bytes) noexcept;
struct SplitSink final {
    SplitWrite write{};
    void* context{};
};

enum class SplitResult : std::uint8_t {
    split,
    // Not a corpus, another version, or a record cut short.
    malformed,
    // The sink refused bytes.
    unwritten,
};

struct SplitCounts final {
    std::array<std::uint64_t, frame_route_kind_count> items{};
    std::array<std::uint64_t, frame_route_kind_count> bytes{};
    std::uint64_t frames{};
    std::uint64_t items_dropped{};
};

// Reads `source` to its end and hands each kind's records to `sink`.
inline SplitResult split_corpus(const FrameCorpusSource source, const SplitSink sink, SplitCounts& counts) {
    std::vector<std::uint8_t> header(corpus_header_bytes);
    if (source.read == nullptr ||
        source.read(source.context, std::span<std::uint8_t>(header.data(), header.size())) != header.size()) {
        return SplitResult::malformed;
    }
    constexpr std::string_view magic = "GFCORPUS";
    for (std::size_t index = 0U; index < magic.size(); ++index) {
        if (header[index] != static_cast<std::uint8_t>(magic[index])) return SplitResult::malformed;
    }
    const std::uint32_t version = static_cast<std::uint32_t>(header[8]) | static_cast<std::uint32_t>(header[9]) << 8U |
                                  static_cast<std::uint32_t>(header[10]) << 16U |
                                  static_cast<std::uint32_t>(header[11]) << 24U;
    // Any version the reader takes (1 to the current; gui_forms reads
    // version 1 records as well as its own since version 2).
    if (version == 0U || version > gui_forms::render::frame::frame_corpus_version) return SplitResult::malformed;

    // The last frame record whole, and per kind whether it already went
    // out (frame numbers count from 1; 0 is none).
    std::vector<std::uint8_t> frame_record;
    std::vector<std::uint8_t> record;
    std::array<std::uint64_t, frame_route_kind_count> frame_written{};
    std::array<bool, frame_route_kind_count> header_written{};
    std::uint64_t frame_number = 0U;
    for (;;) {
        std::array<std::uint8_t, 5> head{};
        const std::size_t given = source.read(source.context, std::span<std::uint8_t>(head.data(), head.size()));
        if (given == 0U) return SplitResult::split;
        if (given != head.size()) return SplitResult::malformed;
        const std::size_t length = static_cast<std::size_t>(head[1]) | static_cast<std::size_t>(head[2]) << 8U |
                                   static_cast<std::size_t>(head[3]) << 16U | static_cast<std::size_t>(head[4]) << 24U;
        record.resize(head.size() + length);
        for (std::size_t index = 0U; index < head.size(); ++index) record[index] = head[index];
        if (length > 0U &&
            source.read(source.context, std::span<std::uint8_t>(record.data() + head.size(), length)) != length) {
            return SplitResult::malformed;
        }
        if (head[0] == corpus_frame_tag) {
            frame_record = record;
            ++frame_number;
            ++counts.frames;
            continue;
        }
        if (head[0] != corpus_item_tag) continue;
        if (length < 3U || frame_number == 0U) return SplitResult::malformed;
        const std::uint8_t kind_byte = record[head.size()];
        const std::uint8_t route_byte = record[head.size() + 1U];
        const std::uint8_t takes_byte = record[head.size() + 2U];
        if (kind_byte >= frame_route_kind_count) return SplitResult::malformed;
        const bool taken = route_byte == static_cast<std::uint8_t>(FrameRoute::kernel) && takes_byte != 0U;
        if (!taken && !painter_kind_proved(static_cast<FrameRouteKind>(kind_byte))) {
            ++counts.items_dropped;
            continue;
        }
        const FrameRouteKind kind = static_cast<FrameRouteKind>(kind_byte);
        if (!header_written[kind_byte]) {
            if (!sink.write(sink.context, kind, std::span<const std::uint8_t>(header.data(), header.size()))) {
                return SplitResult::unwritten;
            }
            header_written[kind_byte] = true;
            counts.bytes[kind_byte] += header.size();
        }
        if (frame_written[kind_byte] != frame_number) {
            if (!sink.write(sink.context, kind, std::span<const std::uint8_t>(frame_record.data(), frame_record.size()))) {
                return SplitResult::unwritten;
            }
            frame_written[kind_byte] = frame_number;
            counts.bytes[kind_byte] += frame_record.size();
        }
        if (!sink.write(sink.context, kind, std::span<const std::uint8_t>(record.data(), record.size()))) {
            return SplitResult::unwritten;
        }
        ++counts.items[kind_byte];
        counts.bytes[kind_byte] += record.size();
    }
}

} // namespace gui_forms_tests::kernel_lab
