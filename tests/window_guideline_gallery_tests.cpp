// Rendered text contrast over the Gallery in the stock theme (gui-study
// item 16): every page the accessibility walks cover
// (support/gallery_walk_program.hpp; one build for each of the Gallery's two
// programs), light and dark (the window's own scheme, so its
// paint lists' text colours match the capture), drawn through the
// offscreen raster and checked with check_text_contrast. Target size and named actions,
// which need no pixels, are the headless lints'
// (accessibility_gallery_lint_tests). Runs in page shards
// (cmake/GalleryWalkShards.cmake): "--shard K/N" checks the pages of shard
// K; "--shard off-tree" has no second window and skips (77). Failures are
// printed by page, scheme and node.
//
// Execution context: one thread, the window's UI thread; the window is
// headless and drawn through the raster main owns.

#include "gallery.hpp"
#include "gallery_page_specs.hpp"
#include "gui_forms/capture/offscreen_raster/offscreen_raster.hpp"
#include "gui_forms/presentation/presentation_types.hpp"
#include "gui_forms/semantics/guidelines/window_guidelines.hpp"
#include "gui_forms/semantics/types/semantic_types.hpp"
#include "gui_forms/window/window.hpp"
#include "support/gallery_walk_program.hpp"
#include "support/test_paths.hpp"

#include <array>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;

constexpr int skipped = 77;

struct SchemeCase final {
    ColourScheme scheme{ColourScheme::light};
    std::string_view name;
};

constexpr std::array<SchemeCase, 2> schemes{{{ColourScheme::light, "light"}, {ColourScheme::dark, "dark"}}};

// Checks one page in each scheme; returns the failures it printed.
std::size_t check_page(OffscreenAttachment& attached, std::string_view page) {
    Window& window = attached.window();
    if (!gallery::select_gallery_page(window, page)) {
        throw std::runtime_error("a Gallery page cannot be selected: " + std::string(page));
    }
    window.perform_layout();
    std::size_t failures = 0U;
    std::vector<WindowGuidelineFinding> findings{};
    // The window itself takes each scheme, so that its paint lists, whose
    // text colours the check reads, are drawn in the scheme the capture
    // shows; its own overrides are put back after.
    PresentationOverrides kept{};
    const PresentationOverrides* const current = window.presentation_overrides();
    if (current != nullptr) {
        kept = *current;
    }
    for (const SchemeCase& scheme : schemes) {
        PresentationOverrides schemed = kept;
        schemed.colour_scheme.set(scheme.scheme);
        window.set_presentation_overrides(schemed);
        OffscreenCaptureOptions options{};
        options.scale = 1.0;
        const std::optional<WindowCapture> capture = attached.capture_window(options);
        if (!capture) {
            window.set_presentation_overrides(kept);
            throw std::runtime_error("the Gallery page gives no capture: " + std::string(page));
        }
        // The bounds do not move with the scheme; the snapshot after the
        // capture reads the window as it stands.
        const SemanticSnapshot snapshot = window.semantic_snapshot();
        findings.clear();
        check_text_contrast(window, snapshot, *capture, findings);
        for (const WindowGuidelineFinding& finding : findings) {
            std::cerr << "gui_forms_window_guideline_gallery_tests: " << page << " (" << scheme.name
                      << "): " << window_guideline_finding_text(finding) << '\n';
            ++failures;
        }
    }
    window.set_presentation_overrides(kept);
    return failures;
}

} // namespace

int main(int argc, char** argv) {
    try {
        const test_support::GalleryWalkShard shard = test_support::parse_walk_shard(argc, argv);
        if (!shard.gallery) {
            std::cout << "gui_forms_window_guideline_gallery_tests: no second window to check\n";
            return skipped;
        }
        OffscreenRasterOptions raster_options{};
        raster_options.font_directory = GUI_FORMS_TEST_FONT_DIR;
        OffscreenRasterCreateResult made_raster = OffscreenRaster::create(raster_options);
        if (!made_raster.succeeded()) {
            std::cerr << "gui_forms_window_guideline_gallery_tests: the bundled faces make no raster\n";
            return EXIT_FAILURE;
        }
        const std::unique_ptr<OffscreenRaster> raster = made_raster.take_raster();
        const std::unique_ptr<Window> window = gallery::make_gallery(test_support::walk_program().program);
        std::size_t failures = 0U;
        std::size_t pages = 0U;
        {
            OffscreenAttachment attached(*raster, *window);
            const std::vector<std::string_view> walked = test_support::walk_pages();
            for (std::size_t position = 0U; position < walked.size(); ++position) {
                if (!test_support::gallery_shard_holds(shard, position, walked.size())) {
                    continue;
                }
                failures += check_page(attached, walked[position]);
                ++pages;
            }
        }
        std::cout << "window guideline Gallery contrast: " << pages << " pages, light and dark\n";
        if (failures != 0U) {
            std::cerr << failures << " failures\n";
            return EXIT_FAILURE;
        }
        std::cout << "gui_forms_window_guideline_gallery_tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "gui_forms_window_guideline_gallery_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
