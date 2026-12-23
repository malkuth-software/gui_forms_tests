#pragma once

// The Gallery's two programs with their page tables, for the tests that hold
// for every page whichever program shows it. The accessibility walks and the
// Gallery-wide statistics take the Controls program alone (gallery.hpp,
// GalleryProgram): what they state is true of the control set.

#include "gallery.hpp"
#include "gallery_catalog.hpp"
#include "gallery_page_specs.hpp"
#include "gui_forms/window/window.hpp"

#include <array>
#include <span>
#include <string>
#include <string_view>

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

// Whether a walk over the Controls program answers for `entry`: every
// registry record does but one the registry places on a Graphics page.
[[nodiscard]] constexpr bool controls_program_covers(const gallery::CatalogEntry& entry) noexcept {
    const bool covers = !is_graphics_page(entry.gallery_page);
    return covers;
}

} // namespace gui_forms::test_support
