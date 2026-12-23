#pragma once

// The Gallery's two programs with their page tables, for the tests that hold
// for every page whichever program shows it, and the pages the accessibility
// walks cover: what the walks state is true of the control set, so they cover
// the pages that show it (walked_gallery_page).

#include "demo/gallery.hpp"
#include "demo/gallery_page_specs.hpp"
#include "gui_forms/window/window.hpp"

#include <array>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace gui_forms::test_support {

struct GalleryProgramTable final {
    gallery::GalleryProgram program;
    std::span<const gallery::GalleryPageSpec> pages;
};

// The Controls program, then the Graphics program.
[[nodiscard]] inline std::array<GalleryProgramTable, 2> gallery_programs() {
    const std::array<GalleryProgramTable, 2> programs{
        GalleryProgramTable{gallery::GalleryProgram::controls, gallery::gallery_controls_pages},
        GalleryProgramTable{gallery::GalleryProgram::graphics, gallery::gallery_graphics_pages}};
    return programs;
}

[[nodiscard]] constexpr bool is_graphics_page(std::string_view page) noexcept {
    for (const gallery::GalleryPageSpec& spec : gallery::gallery_graphics_pages) {
        if (spec.id == page) return true;
    }
    return false;
}

// The program whose table lists `page`.
[[nodiscard]] inline gallery::GalleryProgram gallery_program_of(std::string_view page) {
    if (is_graphics_page(page)) return gallery::GalleryProgram::graphics;
    return gallery::GalleryProgram::controls;
}

// The page table of the program `window` shows, told by its page surfaces.
[[nodiscard]] inline std::span<const gallery::GalleryPageSpec> shown_gallery_pages(const Window& window) {
    const std::string surface =
        std::string(gallery::surface_id_prefix) + std::string(gallery::gallery_controls_pages[0].id);
    if (window.find(surface) != nullptr) return gallery::gallery_controls_pages;
    return gallery::gallery_graphics_pages;
}

// Whether the accessibility walks cover `page`: every Controls page, and each
// Graphics page the registry (manifests/controls.json, gallery_page) places a
// control on. gallery_walk_shards.py holds the same rule.
[[nodiscard]] constexpr bool walked_gallery_page(std::string_view page) noexcept {
    const bool walked = !is_graphics_page(page) || gallery::catalog_entries_on_page(page) != 0U;
    return walked;
}

// The ids of the pages of `table` the walks cover, in the table's order.
[[nodiscard]] inline std::vector<std::string_view> walked_gallery_pages(
    std::span<const gallery::GalleryPageSpec> table) {
    std::vector<std::string_view> pages;
    pages.reserve(table.size());
    for (const gallery::GalleryPageSpec& spec : table) {
        if (walked_gallery_page(spec.id)) pages.push_back(spec.id);
    }
    return pages;
}

} // namespace gui_forms::test_support
