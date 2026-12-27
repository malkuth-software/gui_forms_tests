#include "page_tests.hpp"
#include "support.hpp"

#include <array>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string_view>
#include <vector>

namespace gallery_pages_tests {
namespace {

// Each wrapper builds the window (and host) of the program that shows its
// pages, then runs their tests in order.
void test_ranges_and_containers() {
    std::unique_ptr<Window> owned = gallery::make_gallery(gallery::GalleryProgram::controls);
    Window& window = *owned;
    test_ranges_and_progress(window);
    test_containers_and_focus(window);
}

void test_text_collections_and_overlay_lifecycle() {
    std::unique_ptr<Window> owned = gallery::make_gallery(gallery::GalleryProgram::controls);
    Window& window = *owned;
    host::HeadlessHost host(window);
    test_text_and_input(window, host);
    test_collections_and_overlays(window);
    test_values_and_spinners(window);
    test_images_and_drawing(window);
    test_tabs_and_pages(window);
    test_checked_collections(window);
}

void test_timing_and_tooltip_runtime() {
    std::unique_ptr<Window> owned = gallery::make_gallery(gallery::GalleryProgram::controls);
    Window& window = *owned;
    test_timing_and_tooltips(window);
}

void test_binding_source_gallery_runtime() {
    std::unique_ptr<Window> owned = gallery::make_gallery(gallery::GalleryProgram::controls);
    Window& window = *owned;
    test_values_and_spinners_binding(window);
}

void test_date_time_picker_gallery() {
    std::unique_ptr<Window> owned = gallery::make_gallery(gallery::GalleryProgram::controls);
    Window& window = *owned;
    test_dates_and_calendar(window);
}

void test_dialogs_and_host_services_gallery() {
    std::unique_ptr<Window> owned = gallery::make_gallery(gallery::GalleryProgram::controls);
    Window& window = *owned;
    host::HeadlessHost host(window);
    host::HeadlessHostServices& services =
        static_cast<host::HeadlessHostServices&>(host.services());
    bool cancel_save = false;
    services.set_dialog_handler(GalleryDialogHandler(cancel_save));
    test_dialogs_and_host_services(window, services, cancel_save);
}

void test_dispatcher_gallery() {
    std::unique_ptr<Window> owned = gallery::make_gallery(gallery::GalleryProgram::controls);
    Window& window = *owned;
    host::HeadlessHost host(window);
    test_states_and_diagnostics(window, host);
}

void test_dock_anchor_gallery_interaction() {
    std::unique_ptr<Window> owned = gallery::make_gallery(gallery::GalleryProgram::controls);
    Window& window = *owned;
    test_dock_and_anchor(window);
    test_docking_workspace(window);
    test_docking_panels(window);
}

void test_registry_pages_gallery() {
    std::unique_ptr<Window> owned = gallery::make_gallery(gallery::GalleryProgram::controls);
    Window& window = *owned;
    test_commands_and_menus(window);
    test_tree_and_object_views(window);
    test_choices_and_sections(window);
    test_value_editors(window);
    test_responsive_layouts(window);
    test_anchored_overlays(window);
    test_typography_and_inspection(window);
    test_semantic_feedback(window);
    test_notices_and_badges(window);
    test_spinners_and_rings(window);
    test_guided_tasks(window);
    test_help_book(window);
    test_composite_controls(window);
    test_retained_layout_panels(window);
    test_css_layout_panels(window);
    test_control_spectrum(window);
}

// The page header's Source button, in a window of its own.
void test_page_source_gallery() {
    std::unique_ptr<Window> owned = gallery::make_gallery(gallery::GalleryProgram::controls);
    Window& window = *owned;
    test_page_source_button(window);
}

// The Graphics program's pages that animate on their own timers, apart from
// the live surfaces, whose test reads the window's deadlines.
void test_graphics_animation_gallery() {
    std::unique_ptr<Window> owned = gallery::make_gallery(gallery::GalleryProgram::graphics);
    Window& window = *owned;
    test_instrument(window);
    test_animation_laboratory(window);
}

void test_graphics_pages_gallery() {
    std::unique_ptr<Window> owned = gallery::make_gallery(gallery::GalleryProgram::graphics);
    Window& window = *owned;
    test_live_surfaces(window);
    test_instruments(window);
    test_industrial_surfaces(window);
    test_node_graphs(window);
    test_lcd_panes(window);
}

// The graphics-engine exhibits run their pacers on the window's posted
// work, so they take a window of their own.
void test_graphics_exhibit_gallery() {
    std::unique_ptr<Window> owned = gallery::make_gallery(gallery::GalleryProgram::graphics);
    Window& window = *owned;
    test_graphics_exhibits(window);
}

// The input-and-rules and theme-settings pages change the window (its
// rules, its theme and presentation overrides), so they run in a window
// of their own.
void test_input_and_theme_gallery() {
    std::unique_ptr<Window> owned = gallery::make_gallery(gallery::GalleryProgram::controls);
    Window& window = *owned;
    test_input_and_rules(window);
    test_theme_settings(window);
    test_concentrations(window);
}

} // namespace
} // namespace gallery_pages_tests

using namespace gallery_pages_tests;

namespace {

using PageTest = void (*)();

// The parts ctest runs, one process each (cmake/sections/main.cmake:
// gui_forms_gallery_pages_tests_part_K), so each stays inside the one-minute
// test budget on the slowest runner; the whole suite ran 45 to over 60 s on
// macOS. Each part keeps the suite's order.
const std::array<std::vector<PageTest>, 5>& page_test_parts() {
    static const std::array<std::vector<PageTest>, 5> parts{{
        {test_page_contract_and_rendering, test_every_page_scrolls_to_its_end,
         test_catalog_pages_resolve_and_headers_describe_pages, test_gallery_semantic_surface,
         test_shell_keyboard_order, test_basics_card_dark_contrast, test_navigator_wheel_scrolls_rows,
         test_command_strip_fits_without_scrolling, test_basics_backplane_follows_the_scheme},
        {test_ranges_and_containers, test_text_collections_and_overlay_lifecycle,
         test_timing_and_tooltip_runtime, test_binding_source_gallery_runtime, test_date_time_picker_gallery,
         test_dialogs_and_host_services_gallery, test_dispatcher_gallery, test_dock_anchor_gallery_interaction,
         test_docking_panels_floating_window},
        {test_registry_pages_gallery, test_page_source_gallery, test_graphics_animation_gallery,
         test_graphics_pages_gallery},
        {test_input_and_theme_gallery, test_flow_pages_reflow, test_graphics_exhibit_gallery, test_raster_reuse,
         test_schema_export},
        // Alone: it walks every page of both programs and judges their
        // anatomy coverage at once (12 s of the suite's 17 on the M4).
        {test_anatomy_coverage},
    }};
    return parts;
}

} // namespace

// No argument runs every part in order; "--part K" (1 to 5) runs part K
// alone; "--display-trace" runs the display trace alone.
int main(int argc, char** argv) {
    try {
        // The display trace runs alone, in a process of its own (its own
        // ctest entry, gui_forms_gallery_display_trace_tests): the
        // typography page shows a RuntimeId, which counts every control the
        // process made before it, so no other test may run first.
        if (argc == 2 && std::string_view(argv[1]) == "--display-trace") {
            test_display_commands_unchanged();
            test_theme_switch_round_trip();
            std::cout << "gui_forms_gallery_pages_tests --display-trace: passed\n";
            return EXIT_SUCCESS;
        }
        const std::array<std::vector<PageTest>, 5>& parts = page_test_parts();
        std::size_t first = 0U;
        std::size_t last = parts.size();
        if (argc == 3 && std::string_view(argv[1]) == "--part") {
            const std::string_view number(argv[2]);
            const bool valid = number.size() == 1U && number[0] >= '1' &&
                               static_cast<std::size_t>(number[0] - '0') <= parts.size();
            if (!valid) {
                std::cerr << "gui_forms_gallery_pages_tests: --part takes 1 to " << parts.size() << '\n';
                return EXIT_FAILURE;
            }
            first = static_cast<std::size_t>(number[0] - '1');
            last = first + 1U;
        } else if (argc != 1) {
            std::cerr << "gui_forms_gallery_pages_tests: [--part K | --display-trace]\n";
            return EXIT_FAILURE;
        }
        for (std::size_t part = first; part < last; ++part) {
            for (const PageTest test : parts[part]) test();
        }
        std::cout << "gui_forms_gallery_pages_tests: all tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "gui_forms_gallery_pages_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
