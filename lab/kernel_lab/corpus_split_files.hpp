#pragma once

// The kernel lab's split in a folder (README.md, "The split"): the folder
// beside the corpus, `<corpus>.kinds/`, holds `<kind>.corpus` for each kind
// with items and `index.txt`, which names the corpus's size and the base
// the split was made on; a split whose index does not match is made again.
// With the C library and std::filesystem: the lab is a tool, run by hand.

#include "corpus_split.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

namespace gui_forms_tests::kernel_lab {

// ---- the folder ------------------------------------------------------------

inline std::size_t read_split_file(void* const context, const std::span<std::uint8_t> into) noexcept {
    return std::fread(into.data(), 1U, into.size(), static_cast<std::FILE*>(context));
}

// Each kind's file, opened at its first record.
struct SplitFiles final {
    std::filesystem::path folder;
    std::array<std::FILE*, frame_route_kind_count> files{};

    SplitFiles() = default;
    SplitFiles(const SplitFiles&) = delete;
    SplitFiles& operator=(const SplitFiles&) = delete;
    SplitFiles(SplitFiles&&) = delete;
    SplitFiles& operator=(SplitFiles&&) = delete;
    ~SplitFiles() { close_all(); }

    bool close_all() noexcept {
        bool closed = true;
        for (std::FILE*& file : files) {
            if (file != nullptr && std::fclose(file) != 0) closed = false;
            file = nullptr;
        }
        return closed;
    }
};

inline bool write_split_file(void* const context, const FrameRouteKind kind,
                             const std::span<const std::uint8_t> bytes) noexcept {
    SplitFiles& files = *static_cast<SplitFiles*>(context);
    std::FILE*& file = files.files[static_cast<std::size_t>(kind)];
    if (file == nullptr) {
        const std::filesystem::path path = files.folder / (std::string(kind_name(kind)) + ".corpus");
        file = std::fopen(path.string().c_str(), "wb");
        if (file == nullptr) return false;
    }
    return std::fwrite(bytes.data(), 1U, bytes.size(), file) == bytes.size();
}

inline std::filesystem::path split_folder_of(const std::filesystem::path& corpus) {
    std::filesystem::path folder = corpus;
    folder += ".kinds";
    return folder;
}

// The index's lines: the first line, the corpus's size, the base.
inline std::string split_index_text(const std::uintmax_t corpus_bytes, const std::string_view base,
                                    const SplitCounts& counts) {
    std::string text = std::string(split_index_first_line) + '\n';
    text += "corpus_bytes=" + std::to_string(corpus_bytes) + '\n';
    text += "base=" + std::string(base) + '\n';
    text += "frames=" + std::to_string(counts.frames) + " items_dropped=" + std::to_string(counts.items_dropped) + '\n';
    for (std::size_t index = 0U; index < frame_route_kind_count; ++index) {
        if (counts.items[index] == 0U) continue;
        text += "kind=" + std::string(kind_name(static_cast<FrameRouteKind>(index))) +
                " items=" + std::to_string(counts.items[index]) + " bytes=" + std::to_string(counts.bytes[index]) + '\n';
    }
    return text;
}

// Whether `folder` holds a split of a corpus of `corpus_bytes` made on `base`.
inline bool split_matches(const std::filesystem::path& folder, const std::uintmax_t corpus_bytes,
                          const std::string_view base) {
    std::ifstream index(folder / "index.txt");
    std::string first;
    std::string size_line;
    std::string base_line;
    if (!std::getline(index, first) || !std::getline(index, size_line) || !std::getline(index, base_line)) return false;
    return first == split_index_first_line && size_line == "corpus_bytes=" + std::to_string(corpus_bytes) &&
           base_line == "base=" + std::string(base);
}

// The split folder of `corpus`, made (or made again) when its index does
// not match. Empty, with `problem` said, when it could not be made. Two
// proofs that split at once each write a folder of their own and the
// second to finish keeps the first's.
inline std::filesystem::path ensure_split(const std::filesystem::path& corpus, const std::string_view base,
                                          std::string& problem) {
    std::error_code error;
    const std::uintmax_t corpus_bytes = std::filesystem::file_size(corpus, error);
    if (error) {
        problem = "cannot size " + corpus.string() + ": " + error.message();
        return {};
    }
    const std::filesystem::path folder = split_folder_of(corpus);
    if (split_matches(folder, corpus_bytes, base)) return folder;

    std::filesystem::path partial = folder;
    partial += ".partial-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    std::filesystem::remove_all(partial, error);
    if (!std::filesystem::create_directory(partial, error) || error) {
        problem = "cannot make " + partial.string();
        return {};
    }
    std::FILE* const input = std::fopen(corpus.string().c_str(), "rb");
    if (input == nullptr) {
        problem = "cannot open " + corpus.string();
        std::filesystem::remove_all(partial, error);
        return {};
    }
    SplitCounts counts{};
    SplitResult result = SplitResult::split;
    bool closed = true;
    {
        SplitFiles files{};
        files.folder = partial;
        result = split_corpus(FrameCorpusSource{&read_split_file, input}, SplitSink{&write_split_file, &files}, counts);
        closed = files.close_all();
    }
    static_cast<void>(std::fclose(input));
    if (result != SplitResult::split || !closed) {
        problem = result == SplitResult::malformed ? "the corpus is malformed or of another version"
                                                   : "cannot write the split in " + partial.string();
        std::filesystem::remove_all(partial, error);
        return {};
    }
    {
        std::ofstream index(partial / "index.txt");
        index << split_index_text(corpus_bytes, base, counts);
        if (!index.good()) {
            problem = "cannot write the split's index";
            std::filesystem::remove_all(partial, error);
            return {};
        }
    }
    // A stale split goes; then the new one takes its name. Another proof's
    // split that took it first stays, and this one goes.
    if (!split_matches(folder, corpus_bytes, base)) std::filesystem::remove_all(folder, error);
    std::filesystem::rename(partial, folder, error);
    if (error) std::filesystem::remove_all(partial, error);
    if (!split_matches(folder, corpus_bytes, base)) {
        problem = "the split folder " + folder.string() + " could not be put in place";
        return {};
    }
    return folder;
}

} // namespace gui_forms_tests::kernel_lab
