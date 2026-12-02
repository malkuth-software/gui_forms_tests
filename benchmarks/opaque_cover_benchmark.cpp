// Automatic opaque covers (owner, 2026-12-01: do not paint what is
// covered), measured on the market board's pattern: a 1200 x 800 window
// whose root panel paints its themed face over the window's backplane, and
// over most of it a board that fills its bounds opaquely and draws its
// elements over that (a grid of cells and rows of figures), which change
// every frame, damaging the whole board. SurfaceRoot::paint into the CPU
// Skia offscreen raster's framebuffer, with automatic covers on (the
// backplane and the panel's face are skipped beneath the board) and off
// (they are painted, then hidden). Two forms:
//  - whole board: one control paints its ground and its elements and is
//    repainted every frame (the owner's case). A frame records its dirty
//    chunks before it decides its covers, so the board covers in the frame
//    it repaints.
//  - elements child: the board's ground is its own control, recorded once,
//    and the elements, a child over all of it, are repainted every frame.
//
//   gui_forms_opaque_cover_benchmark [frames]  (default 120)

#include "gui_forms/capture/offscreen_raster/offscreen_raster.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/paint_framebuffer.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"
#include "src/core/surface_root/access/surface_tree_access.hpp"
#include "support/test_paths.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <string>
#include <stxlib/optional.hpp>
#include <vector>

namespace {

using namespace gui_forms;
using Clock = std::chrono::steady_clock;

constexpr Size window_size{1200.0, 800.0};
constexpr Rect board_bounds{16.0, 16.0, 1168.0, 768.0};
constexpr std::size_t cell_columns = 48U;
constexpr std::size_t cell_rows = 24U;
constexpr std::size_t figure_rows = 30U;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

enum class BoardForm : std::uint8_t {
    whole_board,
    elements_child,
};

constexpr Color ground_colour = Color::rgba(18, 22, 28);

// The board's elements over `client`: the cells in a shade that moves with
// `frame`, and the figures. `cells` is scratch kept between frames.
void paint_elements(Painter& painter, const Rect client, std::vector<Rect>& cells, const std::uint64_t frame) {
    const double cell_width = client.width / static_cast<double>(cell_columns);
    const double cell_height = (client.height * 0.6) / static_cast<double>(cell_rows);
    cells.clear();
    for (std::size_t row = 0U; row < cell_rows; ++row) {
        for (std::size_t column = 0U; column < cell_columns; ++column) {
            cells.push_back(Rect{static_cast<double>(column) * cell_width + 1.0,
                                 static_cast<double>(row) * cell_height + 1.0, cell_width - 2.0, cell_height - 2.0});
        }
    }
    const std::size_t shade = static_cast<std::size_t>(frame % 64U);
    painter.fill_rects(cells, Color::rgba(static_cast<std::uint8_t>(40U + shade), 90, 120));
    const double figures_top = client.height * 0.6;
    for (std::size_t row = 0U; row < figure_rows; ++row) {
        const double y = figures_top + 4.0 + static_cast<double>(row) * 10.0;
        painter.fill_rect(Rect{4.0, y, client.width * 0.5, 8.0}, Color::rgba(30, 36, 44));
        painter.draw_text_utf8(Point{8.0, y + 8.0}, "ABC 123.45 +0.67%", {}, Color::rgba(220, 230, 240));
    }
}

// The board: its ground over its whole bounds and, unless its elements are
// a child of their own, the elements over it.
class Board final : public Control {
public:
    using Control::Control;
    void on_paint(Painter& painter, Rect) override {
        painter.fill_rect(client_rectangle(), ground_colour);
        if (draws_elements) paint_elements(painter, client_rectangle(), cells_, frame_++);
    }
    bool draws_elements{};

private:
    std::vector<Rect> cells_{};
    std::uint64_t frame_{};
};

// The board's elements as a child over the whole board.
class Elements final : public Control {
public:
    using Control::Control;
    void on_paint(Painter& painter, Rect) override { paint_elements(painter, client_rectangle(), cells_, frame_++); }

private:
    std::vector<Rect> cells_{};
    std::uint64_t frame_{};
};

std::unique_ptr<OffscreenRaster> made_raster() {
    OffscreenRasterOptions options{};
    options.font_directory = GUI_FORMS_TEST_FONT_DIR;
    OffscreenRasterCreateResult made = OffscreenRaster::create(options);
    require(made.succeeded(), "the bundled faces make a raster");
    std::unique_ptr<OffscreenRaster> raster = made.take_raster();
    require(raster != nullptr, "the raster is taken");
    return raster;
}

void paint_into(Window& window, PaintFramebuffer& framebuffer, Rect damage) {
    require(framebuffer.begin(window.image_resources(), damage), "the framebuffer begins");
    const stxlib::Optional<PaintReceipt> receipt = window.paint(framebuffer.painter(), damage);
    framebuffer.end();
    const PaintReceipt* const painted = receipt.value();
    if (painted != nullptr) static_cast<void>(window.notify_presented(*painted));
}

// Microseconds a frame over `frames` frames that repaint the whole board in `form`.
double measure(OffscreenRaster& raster, const BoardForm form, bool automatic, std::size_t frames) {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("market"));
    const std::shared_ptr<Board> board = make_control<Board>(StableId("market.board"));
    (*board).set_requested_bounds(board_bounds);
    (*root).add_child(board);
    std::shared_ptr<Control> repainted = board;
    if (form == BoardForm::whole_board) {
        (*board).draws_elements = true;
    } else {
        const std::shared_ptr<Elements> elements = make_control<Elements>(StableId("market.board.elements"));
        (*elements).set_requested_bounds(Rect{0.0, 0.0, board_bounds.width, board_bounds.height});
        (*board).add_child(elements);
        repainted = elements;
    }
    Window window(root, window_size);
    detail::SurfaceTreeAccess::set_automatic_covers(window, automatic);
    window.set_active(true);
    OffscreenAttachment attached(raster, window);
    window.perform_layout();
    const std::unique_ptr<PaintFramebuffer> framebuffer = window.create_framebuffer(window_size, 1.0);
    require(framebuffer != nullptr, "the attached window makes a framebuffer");
    const Rect whole{0.0, 0.0, window_size.width, window_size.height};
    paint_into(window, *framebuffer, whole);
    paint_into(window, *framebuffer, whole);
    const Clock::time_point start = Clock::now();
    for (std::size_t index = 0U; index < frames; ++index) {
        (*repainted).invalidate(invalidation::paint_only);
        paint_into(window, *framebuffer, board_bounds);
    }
    const std::chrono::duration<double, std::micro> elapsed = Clock::now() - start;
    return elapsed.count() / static_cast<double>(frames);
}

} // namespace

int main(int argc, char** argv) {
    std::size_t frames = 120U;
    if (argc > 1) frames = static_cast<std::size_t>(std::strtoull(argv[1], nullptr, 10));
    if (frames == 0U) frames = 1U;
    try {
        const std::unique_ptr<OffscreenRaster> raster = made_raster();
        const double whole_with = measure(*raster, BoardForm::whole_board, true, frames);
        const double whole_without = measure(*raster, BoardForm::whole_board, false, frames);
        const double child_with = measure(*raster, BoardForm::elements_child, true, frames);
        const double child_without = measure(*raster, BoardForm::elements_child, false, frames);
        std::printf("opaque covers: %zu frames, window %.0f x %.0f, board %.0f x %.0f fully damaged\n", frames,
                    window_size.width, window_size.height, board_bounds.width, board_bounds.height);
        std::printf("  whole board repainted, covers on    %10.1f us a frame\n", whole_with);
        std::printf("  whole board repainted, covers off   %10.1f us a frame\n", whole_without);
        std::printf("  elements child repainted, covers on %10.1f us a frame\n", child_with);
        std::printf("  elements child repainted, covers off%10.1f us a frame\n", child_without);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "opaque cover benchmark failed: %s\n", error.what());
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
