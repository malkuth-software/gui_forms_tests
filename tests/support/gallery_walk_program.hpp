#pragma once

// The Gallery program a walk's executable hosts. A walk that hosts a window
// (the AT-SPI fixture, the MSAA and UI Automation clients, the rendered
// contrast check, the macOS accessibility app) is one source built twice: as
// it is, it hosts the Controls program; built with
// GUI_FORMS_GALLERY_WALK_GRAPHICS it hosts the Graphics program
// (cmake/GalleryWalkShards.cmake, gui_forms_add_graphics_walk_program). Each
// links the pages of its own program only.

#include "gallery_programs.hpp"
#include "gallery_walk_shards.hpp"

#include <stdexcept>
#include <string_view>
#include <vector>

namespace gui_forms::test_support {

// The hosted program and its page table.
[[nodiscard]] inline GalleryProgramTable walk_program() {
#if defined(GUI_FORMS_GALLERY_WALK_GRAPHICS)
    const GalleryProgramTable program{gallery::GalleryProgram::graphics, gallery::gallery_graphics_pages};
#else
    const GalleryProgramTable program{gallery::GalleryProgram::controls, gallery::gallery_controls_pages};
#endif
    return program;
}

// The hosted program's pages the walk covers, in the table's order; a shard
// takes its positions from this list.
[[nodiscard]] inline std::vector<std::string_view> walk_pages() {
    std::vector<std::string_view> pages = walked_gallery_pages(walk_program().pages);
    return pages;
}

// parse_gallery_walk_shard for the hosted program. The second window belongs
// to the Controls program's walk: the Graphics program's whole walk leaves it
// out and refuses to run it alone.
[[nodiscard]] inline GalleryWalkShard parse_walk_shard(int argc, const char* const* argv) {
    GalleryWalkShard shard = parse_gallery_walk_shard(argc, argv);
#if defined(GUI_FORMS_GALLERY_WALK_GRAPHICS)
    if (!shard.gallery) throw std::invalid_argument("the Graphics program's walk has no second window");
    shard.off_tree = false;
#endif
    return shard;
}

} // namespace gui_forms::test_support
