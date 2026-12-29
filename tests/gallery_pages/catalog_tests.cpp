#include "support.hpp"
#include "gui_forms/controls/label.hpp"

#include <cstddef>
#include <memory>
#include <string>

namespace gallery_pages_tests {

namespace {

// Every record placed on a page of `shown` resolves to a built surface, every
// page describes itself in its header strip, and the navigation lists each
// page once. Returns the pages that demonstrate a registry control.
std::size_t check_catalog_pages(Window& window, const test_support::GalleryProgramTable& shown) {
    std::size_t pages_with_controls = 0;
    for (const gallery::GalleryPageSpec& page : shown.pages) {
        const std::string surface_id =
            std::string(gallery::surface_id_prefix) + std::string(page.id);
        require(window.find(surface_id) != nullptr, "every page of a program's table has a built surface");
        require((*navigation_list(window)).index_of(std::string(gallery::navigation_id_prefix) +
                                                    std::string(page.id))
                    .present(),
                "every page must have a navigation row");
        require(!gallery::gallery_page_group(page).empty(),
                "every page must derive a navigation group");
        require(!page.lab || gallery::gallery_page_group(page) == gallery::labs_group,
                "lab pages must be grouped under Labs");
        const std::shared_ptr<Label> title =
            std::dynamic_pointer_cast<Label>(window.find(surface_id + ".title"));
        require(title != nullptr && (*title).text.read() == page.title,
                "every page header must carry the page title");
        const std::size_t listed = gallery::catalog_entries_on_page(page.id);
        if (listed == 0U) {
            const std::shared_ptr<Label> summary =
                std::dynamic_pointer_cast<Label>(window.find(surface_id + ".summary"));
            require(summary != nullptr && !(*summary).text.read().empty(),
                    "a page no registry record names must state what it demonstrates");
            continue;
        }
        ++pages_with_controls;
        for (std::size_t line = 0; line < listed; ++line) {
            const std::shared_ptr<Label> control_line = std::dynamic_pointer_cast<Label>(
                window.find(surface_id + ".control." + std::to_string(line)));
            require(control_line != nullptr &&
                        (*control_line).text.read().find(" · WinForms: ") != std::string::npos,
                    "every page header must list each demonstrated control as a "
                    "Type · header · WinForms line");
        }
        require(window.find(surface_id + ".control." + std::to_string(listed)) == nullptr,
                "a page header must list exactly the controls assigned to it");
    }
    return pages_with_controls;
}

} // namespace

// Every registry record that names a page names one of a program's table,
// and each program's pages answer check_catalog_pages.
void test_catalog_pages_resolve_and_headers_describe_pages() {
    for (const gallery::CatalogEntry& entry : gallery::control_catalog) {
        require(entry.gallery_page.empty() || gallery::find_gallery_page(entry.gallery_page) != nullptr,
                "every catalog gallery_page must name a declared Gallery page");
    }
    require(gallery::find_catalog_entry("button") != nullptr, "catalog lookup by registry id must work");
    std::size_t pages_with_controls = 0;
    for (const test_support::GalleryProgramTable& shown : test_support::gallery_programs()) {
        std::unique_ptr<Window> owned = gallery::make_gallery(shown.program);
        (*owned).perform_layout();
        pages_with_controls += check_catalog_pages(*owned, shown);
    }
    require(pages_with_controls >= 14U,
            "most Gallery pages must demonstrate at least one registry control");

    std::unique_ptr<Window> owned = gallery::make_gallery(gallery::GalleryProgram::controls);
    Window& window = *owned;
    window.perform_layout();
    const Control::Ptr toggle = window.find("gallery.surface.control-spectrum.show-catalog");
    const Control::Ptr catalog_line = window.find("gallery.surface.control-spectrum.control.0");
    require(toggle && catalog_line && !(*catalog_line).effectively_visible(), "the first page opens on its controls");
    click(window, toggle);
    require((*catalog_line).effectively_visible(), "the control list opens in the header");
    click(window, toggle);
    require(!(*catalog_line).effectively_visible(), "the control list closes again");
    require(gallery::select_gallery_page(window, "basics") &&
                gallery::selected_gallery_page(window) == "basics" &&
                (*window.find("gallery.surface.basics")).effectively_visible() &&
                !(*window.find("gallery.surface.control-spectrum")).effectively_visible(),
            "select_gallery_page must switch pages by stable id");
    require(!gallery::select_gallery_page(window, "no-such-page"),
            "select_gallery_page must reject unknown ids");
}

} // namespace gallery_pages_tests
