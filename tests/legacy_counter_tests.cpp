// LEGACY_INVENTORY R1 stage 1's gate on a window: a Gallery-like page
// (library controls under the default theme beside custom pieces that each
// make one of the calls that used to fall into legacy: a fade group, a
// checker, a grid, a band, segments and markers, a long translucent rect
// batch, elliptical and focal radials, a hatch, a turned transform and an
// invalid clip path) draws its planned frames with
// - no legacy item: FrameDrawCounts::legacy_items and legacy_commands
//   read zero, and so does items_by_kind's index 11 (R1 stage 3: the
//   legacy kind is removed on purpose and its index not reused; the
//   counters stay public);
// - no whole picture (whole_items and whole_commands, kept public, read
//   zero: every chunk placed from its list);
// - no window-chunk command replayed (window_chunk_commands zero: the
//   window's pieces drawn from their lists),
// on the first full frame, on a partial frame after one piece repaints,
// and on a frame after a resize.

#include "gui_forms/basic_controls.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/range_controls.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_marks/paint_marks.hpp"
#include "gui_forms/types/paint_path/paint_path.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"
#include "support/command_log_painter.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_legacy_counter_tests: " << message << '\n';
    std::exit(1);
}

// The removed PaintItemKind legacy's index in items_by_kind (R1 stage 3:
// not reused, so it reads zero).
constexpr std::size_t legacy_kind_index = 11U;

// The call a piece makes.
enum class PieceCall : std::uint8_t {
    fade_group,
    checker,
    grid,
    plot,
    rect_batch,
    glow,
    hatch,
    turned,
    invalid_clip,
};

// A custom piece making one call that used to fall into legacy, inside its
// 80 by 60 bounds.
class Piece final : public Control {
public:
    Piece(StableId stable_id, PieceCall call) : Control(std::move(stable_id)), call_(call) {}
    void on_paint(Painter& painter, Rect) override {
        const Rect bounds{0.0, 0.0, committed_arranged_bounds().width, committed_arranged_bounds().height};
        switch (call_) {
        case PieceCall::fade_group: paint_fade_group(painter, bounds); break;
        case PieceCall::checker: paint_checker(painter, bounds); break;
        case PieceCall::grid: paint_grid(painter, bounds); break;
        case PieceCall::plot: paint_plot(painter); break;
        case PieceCall::rect_batch: paint_rect_batch(painter); break;
        case PieceCall::glow: paint_glow(painter, bounds); break;
        case PieceCall::hatch: paint_hatch(painter, bounds); break;
        case PieceCall::turned: paint_turned(painter); break;
        case PieceCall::invalid_clip: paint_invalid_clip(painter, bounds); break;
        default: break;
        }
    }
    void repaint(Color colour) {
        accent_ = colour;
        invalidate(Dirty::paint);
    }

private:
    void paint_fade_group(Painter& painter, Rect bounds) const {
        PaintGroup group{};
        group.bounds = bounds;
        group.opacity = 0.6;
        painter.begin_group(group);
        painter.fill_rect(Rect{4.0, 4.0, 40.0, 20.0}, accent_);
        painter.fill_rounded_rect(Rect{10.0, 26.0, 50.0, 20.0}, 6.0, Color{20, 20, 20, 255});
        painter.end_group();
    }
    void paint_checker(Painter& painter, Rect bounds) const {
        CheckerPattern pattern{};
        pattern.cell = 8.0;
        pattern.first = Color{200, 200, 200, 255};
        pattern.second = accent_;
        painter.fill_checker(bounds, pattern);
    }
    void paint_grid(Painter& painter, Rect bounds) const {
        GridPattern grid{};
        grid.origin = Point{3.0, 3.0};
        grid.spacing = 10.0;
        grid.major_every = 4U;
        grid.minor = Color{180, 180, 200, 255};
        grid.major = accent_;
        grid.line_width = 1.0;
        painter.fill_grid_pattern(bounds, grid);
    }
    void paint_plot(Painter& painter) const {
        const std::array<Point, 4> upper{{{0.0, 30.0}, {20.0, 18.0}, {40.0, 24.0}, {60.0, 10.0}}};
        const std::array<Point, 4> lower{{{0.0, 50.0}, {20.0, 50.0}, {40.0, 50.0}, {60.0, 50.0}}};
        painter.fill_band(upper, lower, Color{60, 120, 200, 120});
        const std::array<PaintSegment, 2> stems{{{{10.0, 50.0}, {10.0, 20.0}}, {{30.0, 50.0}, {30.0, 22.0}}}};
        StrokeStyle stroke{};
        stroke.color = accent_;
        stroke.width = 1.5;
        painter.stroke_segments(stems, stroke);
        MarkerStyle marker{};
        marker.shape = MarkerShape::circle;
        marker.size = 5.0;
        marker.fill = accent_;
        marker.edge = Color{0, 0, 0, 255};
        painter.draw_markers(upper, marker);
        marker.shape = MarkerShape::cross;
        painter.draw_markers(lower, marker);
    }
    void paint_rect_batch(Painter& painter) const {
        std::vector<Rect> bins;
        bins.reserve(300U);
        for (std::size_t index = 0U; index < 300U; ++index) {
            const double column = static_cast<double>(index % 30U);
            const double row = static_cast<double>(index / 30U);
            bins.push_back(Rect{column * 2.5, row * 5.0, 3.0, 6.0});
        }
        painter.fill_rects(bins, Color{accent_.red, accent_.green, accent_.blue, 100});
    }
    void paint_glow(Painter& painter, Rect bounds) const {
        const std::array<GradientStop, 2> stops{{{0.0, accent_}, {1.0, Color{255, 255, 255, 0}}}};
        painter.fill_radial_gradient(bounds, Point{40.0, 30.0}, Size{36.0, 14.0}, stops);
        painter.fill_focal_radial_gradient(bounds, Point{40.0, 30.0}, Size{30.0, 20.0}, Point{46.0, 28.0}, stops,
                                           GradientSpreadMode::pad);
    }
    void paint_hatch(Painter& painter, Rect bounds) const {
        HatchPattern hatch{};
        hatch.style = HatchStyle::forward_diagonal;
        hatch.cell = 8.0;
        hatch.fore = accent_;
        hatch.back = Color{250, 250, 240, 255};
        painter.fill_hatch(bounds, hatch);
    }
    void paint_turned(Painter& painter) const {
        PaintTransformGroup group{};
        group.bounds = Rect{10.0, 15.0, 60.0, 30.0};
        group.transform = paint_rotation_about(Point{40.0, 30.0}, 20.0);
        painter.begin_transform(group);
        painter.fill_rounded_rect(Rect{14.0, 20.0, 52.0, 20.0}, 4.0, accent_);
        CheckerPattern pattern{};
        pattern.cell = 6.0;
        pattern.first = Color{255, 255, 255, 255};
        pattern.second = Color{0, 0, 0, 255};
        painter.fill_checker(Rect{20.0, 24.0, 24.0, 12.0}, pattern);
        painter.end_transform();
    }
    void paint_invalid_clip(Painter& painter, Rect bounds) const {
        const std::array<PaintPathVerb, 1> verbs{{PaintPathVerb::move_to}};
        const PaintPathView invalid{std::span<const PaintPathVerb>(verbs.data(), verbs.size()),
                                    std::span<const Point>()};
        painter.save();
        painter.clip_path(invalid, PolygonFillRule::nonzero);
        painter.fill_rect(bounds, accent_);
        painter.restore();
        painter.fill_rect(Rect{0.0, 0.0, 10.0, 10.0}, accent_);
    }

    PieceCall call_{};
    Color accent_{200, 60, 40, 255};
};

struct Page final {
    std::shared_ptr<Panel> root;
    std::vector<std::shared_ptr<Piece>> pieces;
    std::unique_ptr<Window> window;
};

std::unique_ptr<Page> make_page() {
    std::unique_ptr<Page> page = std::make_unique<Page>();
    (*page).root = make_control<Panel>(StableId("counters.root"));
    const std::array<PieceCall, 9> calls{{PieceCall::fade_group, PieceCall::checker, PieceCall::grid, PieceCall::plot,
                                          PieceCall::rect_batch, PieceCall::glow, PieceCall::hatch, PieceCall::turned,
                                          PieceCall::invalid_clip}};
    for (std::size_t index = 0U; index < calls.size(); ++index) {
        std::shared_ptr<Piece> piece =
            make_control<Piece>(StableId("counters.piece." + std::to_string(index)), calls[index]);
        const double column = static_cast<double>(index % 3U);
        const double row = static_cast<double>(index / 3U);
        (*piece).set_requested_bounds(Rect{10.0 + column * 90.0, 10.0 + row * 70.0, 80.0, 60.0});
        (*(*page).root).add_child(piece);
        (*page).pieces.push_back(piece);
    }
    std::shared_ptr<Button> button = make_control<Button>(StableId("counters.button"), "Apply");
    (*button).set_requested_bounds(Rect{290.0, 10.0, 100.0, 28.0});
    std::shared_ptr<CheckBox> check = make_control<CheckBox>(StableId("counters.check"), "Enabled");
    (*check).set_requested_bounds(Rect{290.0, 50.0, 100.0, 24.0});
    std::shared_ptr<Label> label = make_control<Label>(StableId("counters.label"), "Ready");
    (*label).set_requested_bounds(Rect{290.0, 86.0, 100.0, 20.0});
    std::shared_ptr<ProgressBar> progress = make_control<ProgressBar>(StableId("counters.progress"));
    (*progress).set_requested_bounds(Rect{290.0, 118.0, 100.0, 18.0});
    std::shared_ptr<TrackBar> track = make_control<TrackBar>(StableId("counters.track"));
    (*track).set_requested_bounds(Rect{290.0, 150.0, 100.0, 30.0});
    (*(*page).root).add_child(button);
    (*(*page).root).add_child(check);
    (*(*page).root).add_child(label);
    (*(*page).root).add_child(progress);
    (*(*page).root).add_child(track);
    (*page).window = std::make_unique<Window>((*page).root, Size{400.0, 240.0});
    (*(*page).window).perform_layout();
    return page;
}

// The gate on the frame just drawn.
void require_no_legacy(const Window& window, std::string_view frame) {
    const FrameDrawCounts drawn = window.frame_draw_counts();
    const std::string at(frame);
    require(drawn.through_plan && !drawn.through_transaction, at + ": the frame is planned");
    require(drawn.gathered_items > 0U, at + ": items are gathered");
    require(drawn.legacy_items == 0U && drawn.legacy_commands == 0U, at + ": the legacy counters read zero");
    require(drawn.items_by_kind[legacy_kind_index] == 0U, at + ": nothing at the removed kind's index");
    require(drawn.whole_items == 0U && drawn.whole_commands == 0U, at + ": the whole counters read zero");
    require(drawn.window_chunk_commands == 0U, at + ": no window-chunk command replayed");
}

void paint_all(Window& window) {
    static_cast<void>(window.take_damage());
    gui_forms::test_support::CommandLogPainter painter{};
    const Size size = window.client_size();
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, size.width, size.height}));
}

void paint_damage(Window& window) {
    const DamageRegion damage = window.take_damage();
    require(!damage.empty(), "the repaint damages the window");
    gui_forms::test_support::CommandLogPainter painter{};
    static_cast<void>(window.paint(painter, damage.bounds()));
}

void planned_frames_have_no_legacy() {
    std::unique_ptr<Page> page = make_page();
    Window& window = *(*page).window;
    paint_all(window);
    require_no_legacy(window, "the first frame");
    for (std::size_t index = 0U; index < (*page).pieces.size(); ++index) {
        (*(*page).pieces[index]).repaint(Color{10, 140, 90, 255});
        paint_damage(window);
        require_no_legacy(window, "piece " + std::to_string(index) + " repainted");
    }
    window.resize(Size{420.0, 260.0});
    window.perform_layout();
    paint_all(window);
    require_no_legacy(window, "the frame after a resize");
}

} // namespace

int main() {
    planned_frames_have_no_legacy();
    return 0;
}
