// LEGACY_INVENTORY R1 stage 1's gate on the Gallery itself: every page,
// selected and drawn whole, draws a planned frame with no legacy item
// (legacy_items, legacy_commands and items_by_kind's index 11 zero), no
// whole picture (whole_items and whole_commands zero) and no window-chunk
// command replayed (window_chunk_commands zero). R1 stage 3: the legacy
// kind and whole pictures are removed on purpose and the kind's index not
// reused; their counters stay public, reading zero. A failure names the page, so the call that
// still falls into legacy can be found there (LEGACY_INVENTORY section 2.1
// lists the callers).

#include "demo/gallery.hpp"
#include "demo/gallery_page_specs.hpp"
#include "support/gallery_programs.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>

namespace {
using namespace gui_forms;

// The removed PaintItemKind legacy's index in items_by_kind (R1 stage 3:
// not reused, so it reads zero).
constexpr std::size_t legacy_kind_index = 11U;

// A painter that draws nothing: the counters are the window's, and Painter's
// default draw_frame still walks every item.
class QuietPainter final : public Painter {
public:
    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    void fill_rect(Rect, Color) override {}
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    void draw_image(ImageId, Rect, double) override {}
};

// Whether the frame just drawn passes the gate; prints what failed.
bool frame_has_no_legacy(const Window& window, std::string_view page) {
    const FrameDrawCounts drawn = window.frame_draw_counts();
    const bool planned = drawn.through_plan && !drawn.through_transaction;
    const bool clean = drawn.gathered_items > 0U && drawn.legacy_items == 0U && drawn.legacy_commands == 0U &&
                       drawn.items_by_kind[legacy_kind_index] == 0U && drawn.whole_items == 0U &&
                       drawn.whole_commands == 0U && drawn.window_chunk_commands == 0U;
    if (planned && clean) return true;
    std::cerr << "gui_forms_legacy_gallery_counter_tests: page " << page << ": planned " << planned << ", gathered "
              << drawn.gathered_items << ", legacy " << drawn.legacy_items << " (" << drawn.legacy_commands
              << " commands), removed kind " << drawn.items_by_kind[legacy_kind_index] << ", whole "
              << drawn.whole_items << " (" << drawn.whole_commands << " commands), window commands "
              << drawn.window_chunk_commands << '\n';
    return false;
}

// Every page of `shown`'s table, painted whole once.
bool program_has_no_legacy(const test_support::GalleryProgramTable& shown) {
    std::unique_ptr<Window> window = gallery::make_gallery(shown.program);
    if (!window) {
        std::cerr << "gui_forms_legacy_gallery_counter_tests: the Gallery is made\n";
        return false;
    }
    bool every_page = true;
    for (const gallery::GalleryPageSpec& spec : shown.pages) {
        if (!gallery::select_gallery_page(*window, spec.id)) {
            std::cerr << "gui_forms_legacy_gallery_counter_tests: page " << spec.id << " is selected\n";
            every_page = false;
            continue;
        }
        (*window).perform_layout();
        static_cast<void>((*window).take_damage());
        QuietPainter painter{};
        const Size size = (*window).client_size();
        static_cast<void>((*window).paint(painter, Rect{0.0, 0.0, size.width, size.height}));
        if (!frame_has_no_legacy(*window, spec.id)) every_page = false;
    }
    return every_page;
}

} // namespace

int main() {
    bool every_program = true;
    for (const test_support::GalleryProgramTable& shown : test_support::gallery_programs()) {
        if (!program_has_no_legacy(shown)) every_program = false;
    }
    return every_program ? EXIT_SUCCESS : EXIT_FAILURE;
}
