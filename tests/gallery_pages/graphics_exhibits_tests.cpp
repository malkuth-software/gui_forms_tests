// The graphics-engine exhibits (src/controls/gallery/pages/graphics_*.cpp)
// and the chart-marks page, as a class: every exhibit publishes frames
// while its page is shown, keeps publishing after each frame shown while it
// moves, and publishes nothing while its page is hidden, however often the
// presenter reports.

#include "support.hpp"

#include "gui_forms/controls/drawing_surface.hpp"
#include "gui_forms/controls/plot_series_item.hpp"
#include "gui_forms/controls/plot_view.hpp"
#include "gui_forms/live_surface.hpp"

#include <array>
#include <string>
#include <string_view>

namespace gallery_pages_tests {
namespace {

struct ExhibitPage final {
    std::string_view id;
    // False for a page that idles until touched (graphics-curves).
    bool moves;
};

constexpr std::array<ExhibitPage, 7> exhibit_pages{
    ExhibitPage{"graphics-polygons", true}, ExhibitPage{"graphics-curves", false},
    ExhibitPage{"graphics-paths", true},    ExhibitPage{"graphics-stress", true},
    ExhibitPage{"graphics-spheres", true},  ExhibitPage{"graphics-mesh", true},
    ExhibitPage{"graphics-surface", true}};

// Runs the window's posted work (the pacers' ready posts) a few turns.
void run_posted(gui_forms::Window& window) {
    for (int turn = 0; turn < 4; ++turn) {
        static_cast<void>(window.drain_posted_work());
    }
}

// Shows the newest frame of `surface`, as a host's present tick would.
void show_newest(const std::shared_ptr<gui_forms::LiveSurface>& surface) {
    static const int presenter = 0;
    const gui_forms::LiveSurfaceFrame frame = (*surface).acquire_for_presentation(&presenter);
    if (frame) {
        (*surface).notify_presented(frame.generation(), gui_forms::LiveDisplayTiming{});
    }
}

std::shared_ptr<gui_forms::LiveSurface> surface_of(gui_forms::Window& window, const gui_forms::Control::Ptr& view) {
    std::shared_ptr<gui_forms::LiveSurface> found;
    for (const gui_forms::LiveSurfacePresentation& presentation : window.take_live_surface_presentations()) {
        if (presentation.control == (*view).runtime_id()) found = presentation.surface;
    }
    return found;
}

void test_exhibit(gui_forms::Window& window, const ExhibitPage& page) {
    select_page(window, page.id);
    const std::string view_id = "gallery." + std::string(page.id) + ".view";
    const std::shared_ptr<gui_forms::DrawingSurface> view =
        std::dynamic_pointer_cast<gui_forms::DrawingSurface>(window.find(view_id));
    require(view != nullptr && (*view).has_paint_callback() && (*view).effectively_visible(),
            "a graphics exhibit shows through a public DrawingSurface");
    const bool interactive = page.id == "graphics-curves" || page.id == "graphics-mesh" ||
                             page.id == "graphics-spheres" || page.id == "graphics-surface";
    require((*view).hit_test_visible.read() == interactive, "only interactive exhibits take pointer input");
    CountingPainter painter;
    const Size size = window.client_size();
    const Rect whole{0.0, 0.0, size.width, size.height};
    static_cast<void>(window.paint(painter, whole));
    run_posted(window);
    const std::shared_ptr<gui_forms::LiveSurface> surface = surface_of(window, view);
    require(surface != nullptr, "a shown exhibit registers its live surface with the window");
    require((*surface).snapshot().publishes >= 1U && (*surface).snapshot().description.opaque,
            "a shown exhibit publishes an opaque frame");
    if (page.moves) {
        const std::uint64_t before = (*surface).snapshot().publishes;
        show_newest(surface);
        run_posted(window);
        show_newest(surface);
        run_posted(window);
        require((*surface).snapshot().publishes > before,
                "a moving exhibit publishes again after each frame shown");
    }
    // Hidden behind a static page, the exhibit publishes nothing more.
    select_page(window, "dock-and-anchor");
    require(!(*view).effectively_visible(), "the exhibit's page is hidden");
    show_newest(surface);
    run_posted(window);
    const std::uint64_t hidden = (*surface).snapshot().publishes;
    for (int frame = 0; frame < 3; ++frame) {
        show_newest(surface);
        run_posted(window);
    }
    require((*surface).snapshot().publishes == hidden, "a hidden exhibit publishes nothing");
    static_cast<void>(window.paint(painter, whole));
    select_page(window, page.id);
    window.perform_layout();
    static_cast<void>(window.paint(painter, whole));
    run_posted(window);
    if (!page.moves) {
        // The first handle of the first cubic is 8% across the drawing
        // and three quarters down the first of its three equal bands.
        const Rect box = (*view).absolute_bounds();
        const Point anchor{box.x + box.width * 0.08, box.y + box.height * 0.25};
        const Point end{anchor.x + 35.0, anchor.y};
        static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, anchor}));
        static_cast<void>(window.dispatch_pointer({PointerAction::move, PointerButton::none, end}));
        static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, end}));
        run_posted(window);
    }
    show_newest(surface);
    run_posted(window);
    show_newest(surface);
    run_posted(window);
    require((*surface).snapshot().publishes > hidden,
            "on return the exhibit animates again or publishes the dragged curve");
}

} // namespace

void test_graphics_exhibits(gui_forms::Window& window) {
    for (const ExhibitPage& page : exhibit_pages) {
        test_exhibit(window, page);
    }
    // The chart-marks page: three PlotViews, each with one custom series.
    select_page(window, "chart-marks");
    for (const char* stem : {"candles", "radar", "sankey"}) {
        const std::string id = std::string("gallery.chart-marks.") + stem;
        const std::shared_ptr<gui_forms::PlotView> plot =
            std::dynamic_pointer_cast<gui_forms::PlotView>(window.find(id));
        const std::shared_ptr<gui_forms::PlotSeriesItem> series =
            std::dynamic_pointer_cast<gui_forms::PlotSeriesItem>(window.find(id + ".series"));
        require(plot != nullptr && series != nullptr, "each chart mark shows in a PlotView series");
        const gui_forms::plots::PlotRange x = (*plot).x_range(0U);
        const gui_forms::plots::PlotRange y = (*plot).y_range(0U);
        if (std::string_view(stem) == "candles") {
            require(x.minimum < 0.0 && x.maximum > 39.0 && y.minimum < 100.0 && y.maximum > 110.0,
                    "the first and last candles and the price range fit on opening");
        } else if (std::string_view(stem) == "radar") {
            require(x.minimum < -1.0 && x.maximum > 1.0 && y.minimum < -1.0 && y.maximum > 1.0,
                    "the complete radar web fits on opening");
        }
    }
}

} // namespace gallery_pages_tests
