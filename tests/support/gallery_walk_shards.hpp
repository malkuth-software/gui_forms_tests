#pragma once

// The shard of a Gallery-wide accessibility walk this program runs (the
// MSAA and UI Automation Gallery clients). Every test ends within a minute
// (owner, 2026-11-29), so each walk runs as GUI_FORMS_GALLERY_WALK_SHARDS
// page shards plus one shard for its second window, the off-tree fixture
// (cmake/GalleryWalkShards.cmake registers them).
//
// The rule is tests/gallery_walk_shards.py's, which also checks that the
// shards cover the Gallery: shard K of N (K from 1) takes the pages at
// positions [P*(K-1)/N, P*K/N) of the hosted program's walked pages
// (gallery_walk_program.hpp, walk_pages; P pages), rounded down.
//
// Command line: no argument runs the whole walk (by hand); "--shard K/N" a
// page shard; "--shard off-tree" the off-tree fixture alone.

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>

namespace gui_forms::test_support {

struct GalleryWalkShard final {
    // 1-based; 0 for the whole walk and for the second window.
    std::size_t index{};
    // The number of page shards; 0 for the whole walk and the second window.
    std::size_t count{};
    // Runs the Gallery's pages (the whole walk or a page shard).
    bool gallery{true};
    // Runs the off-tree fixture (the whole walk or the second window).
    bool off_tree{true};
};

// The first position of shard `index` of `count` over `pages` pages; the
// shard ends where shard index + 1 begins. pages * count stays far below
// std::size_t's range (tens of pages, a few shards).
[[nodiscard]] constexpr std::size_t gallery_shard_first_page(std::size_t index, std::size_t count,
                                                             std::size_t pages) noexcept {
    const std::size_t first = pages * (index - 1U) / count;
    return first;
}

// Whether the page at `position` of `pages` belongs to `shard`.
[[nodiscard]] constexpr bool gallery_shard_holds(const GalleryWalkShard& shard, std::size_t position,
                                                 std::size_t pages) noexcept {
    if (!shard.gallery) return false;
    if (shard.count == 0U) return true;
    const std::size_t first = gallery_shard_first_page(shard.index, shard.count, pages);
    const std::size_t end = gallery_shard_first_page(shard.index + 1U, shard.count, pages);
    const bool held = position >= first && position < end;
    return held;
}

// Reads the command line. Throws std::invalid_argument on anything but the
// three forms above.
[[nodiscard]] inline GalleryWalkShard parse_gallery_walk_shard(int argc, const char* const* argv) {
    GalleryWalkShard shard;
    if (argc <= 1) return shard;
    const std::string_view option = argc == 3 ? std::string_view(argv[1]) : std::string_view();
    if (option != "--shard") throw std::invalid_argument("usage: [--shard K/N | --shard off-tree]");
    const std::string_view value(argv[2]);
    if (value == "off-tree") {
        shard.gallery = false;
        return shard;
    }
    const std::size_t slash = value.find('/');
    if (slash == std::string_view::npos || slash == 0U || slash + 1U == value.size()) {
        throw std::invalid_argument("a shard is K/N or off-tree, not " + std::string(value));
    }
    std::size_t index = 0;
    std::size_t count = 0;
    for (std::size_t position = 0; position < value.size(); ++position) {
        if (position == slash) continue;
        const char digit = value[position];
        if (digit < '0' || digit > '9') throw std::invalid_argument("a shard is K/N, not " + std::string(value));
        const std::size_t number = static_cast<std::size_t>(digit - '0');
        if (position < slash) {
            index = index * 10U + number;
        } else {
            count = count * 10U + number;
        }
        if (index > 1000U || count > 1000U) throw std::invalid_argument("a shard number is too large");
    }
    if (count == 0U || index == 0U || index > count) {
        throw std::invalid_argument("shard " + std::string(value) + " is outside 1..N");
    }
    shard.index = index;
    shard.count = count;
    shard.off_tree = false;
    return shard;
}

// Every page of `pages` lies in exactly one of shards 1..count: the
// walk's own check of the rule (the coverage of the registered shards is
// gallery_walk_shards.py's).
[[nodiscard]] constexpr bool gallery_shards_partition(std::size_t count, std::size_t pages) noexcept {
    for (std::size_t position = 0; position < pages; ++position) {
        std::size_t holders = 0;
        for (std::size_t index = 1; index <= count; ++index) {
            const GalleryWalkShard shard{index, count, true, false};
            if (gallery_shard_holds(shard, position, pages)) ++holders;
        }
        if (holders != 1U) return false;
    }
    return true;
}

} // namespace gui_forms::test_support
