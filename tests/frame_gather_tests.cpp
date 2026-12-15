// Gather and Generate on a window (drawing plan, sub-plans 2, 5 and 12).
// A window of 10 by 10 opaque tiles, the first row under an opaque cover
// that reports its cover:
// - every frame handed over as a batch gathers from the plan
//   (FrameDrawCounts::through_plan), and the plan holds an item per tile
//   (its fill, mapped by the recorder: sub-plan 7);
// - a hover (one tile repainted) gathers only the plan's entries under its
//   region: the items Gather reads are a few, not the window's;
// - the tiles under the cover are hidden: counted with their area, and not
//   generated (their colour never reaches the painter);
// - a frame that takes the transaction (the blend study) keeps the walk and
//   counts nothing of the plan;
// - a tile recorded again is placed again alone (plan_items_placed), and a
//   tile hidden that moves out from under the cover is drawn again.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "src/core/display/frame_plan/frame_plan.hpp"
#include "support/command_log_painter.hpp"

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
    std::cerr << "gui_forms_frame_gather_tests: " << message << '\n';
    std::exit(1);
}

// An opaque tile in its own colour; `cover` reports its fill as an opaque
// cover.
class Tile final : public Control {
public:
    Tile(StableId stable_id, Color colour, bool cover) : Control(std::move(stable_id)), colour_(colour), cover_(cover) {}
    void on_paint(Painter& painter, Rect) override {
        const Rect bounds{0.0, 0.0, committed_arranged_bounds().width, committed_arranged_bounds().height};
        painter.fill_rect(bounds, colour_);
        if (cover_) report_opaque_cover(painter, bounds);
    }
    void repaint(Color colour) {
        colour_ = colour;
        invalidate(Dirty::paint);
    }

private:
    Color colour_{};
    bool cover_{};
};

// The colour of tile (row, column): unique, opaque.
Color tile_colour(int row, int column) {
    return Color{static_cast<std::uint8_t>(10 + row), static_cast<std::uint8_t>(10 + column), 77, 255};
}

std::string colour_token(Color colour) {
    return "#" + std::to_string(colour.red) + "," + std::to_string(colour.green) + "," + std::to_string(colour.blue) +
           "," + std::to_string(colour.alpha);
}

struct Scene final {
    std::shared_ptr<Panel> root;
    std::vector<std::shared_ptr<Tile>> tiles;
    std::shared_ptr<Tile> cover;
    std::unique_ptr<Window> window;
};

std::unique_ptr<Scene> make_scene() {
    std::unique_ptr<Scene> scene = std::make_unique<Scene>();
    (*scene).root = make_control<Panel>(StableId("gather.root"));
    // The tiles fill the 400 x 400 root exactly; with auto_scroll (on by
    // default) their margins push its scroll extent past it, a bar shows
    // and each hidden tile's box is 40 by 38.4 (b20: area 15360).
    (*(*scene).root).auto_scroll = false;
    for (int row = 0; row < 10; ++row) {
        for (int column = 0; column < 10; ++column) {
            std::shared_ptr<Tile> tile = make_control<Tile>(
                StableId("gather.tile." + std::to_string(row) + "." + std::to_string(column)), tile_colour(row, column),
                false);
            (*tile).set_requested_bounds(Rect{column * 40.0, row * 40.0, 40.0, 40.0});
            (*(*scene).root).add_child(tile);
            (*scene).tiles.push_back(tile);
        }
    }
    (*scene).cover = make_control<Tile>(StableId("gather.cover"), Color{200, 0, 0, 255}, true);
    (*(*scene).cover).set_requested_bounds(Rect{0.0, 0.0, 400.0, 40.0});
    (*(*scene).root).add_child((*scene).cover);
    (*scene).window = std::make_unique<Window>((*scene).root, Size{400.0, 400.0});
    (*(*scene).window).perform_layout();
    return scene;
}

std::string paint_all(Window& window) {
    static_cast<void>(window.take_damage());
    gui_forms::test_support::CommandLogPainter painter{};
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, 400.0, 400.0}));
    return painter.log;
}

std::string paint_damage(Window& window) {
    const DamageRegion damage = window.take_damage();
    gui_forms::test_support::CommandLogPainter painter{};
    if (!damage.empty()) static_cast<void>(window.paint(painter, damage.bounds()));
    return painter.log;
}

void full_frame_and_hidden() {
    std::unique_ptr<Scene> scene = make_scene();
    Window& window = *(*scene).window;
    const std::string log = paint_all(window);
    const FrameDrawCounts drawn = window.frame_draw_counts();
    require(drawn.through_plan && !drawn.through_transaction, "an ordinary frame gathers from the plan");
    require(window.frame_plan() != nullptr, "the plan is made at the first gathering frame");
    require(drawn.plan_items >= 101U, "the plan holds an item per tile and the cover");
    require(drawn.hidden_items == 10U, "the ten tiles under the cover are hidden");
    if (drawn.hidden_area < 10.0 * 1600.0) {
        std::cerr << "frame gather: " << drawn.hidden_items << " hidden items, area " << drawn.hidden_area
                  << ", expected at least " << 10.0 * 1600.0 << " at scale " << window.scale() << '\n';
    }
    require(drawn.hidden_area >= 10.0 * 1600.0, "with their area");
    for (int column = 0; column < 10; ++column) {
        require(log.find(colour_token(tile_colour(0, column))) == std::string::npos,
                "a hidden tile is not generated");
    }
    require(log.find(colour_token(tile_colour(1, 0))) != std::string::npos, "a tile beside the cover is drawn");
    // The recorder maps a tile's fill_rect onto a fill item (drawing plan,
    // sub-plan 7): each drawn tile is one fill item.
    require(drawn.gathered_items >= 91U && drawn.items_by_kind[0] >= 91U,
            "each drawn tile's fill is one fill item");
    require(drawn.runs >= 1U && drawn.runs <= drawn.gathered_items, "runs are counted, at most one per item");
    // R1 stage 3: the legacy kind is removed (its index, 11, is not reused)
    // and FrameDrawCounts' legacy counters stay, reading zero.
    require(drawn.legacy_items == 0U && drawn.legacy_commands == 0U && drawn.items_by_kind[11] == 0U,
            "no legacy item: the counters read zero");
    require(drawn.whole_items == 0U && drawn.whole_commands == 0U, "no whole picture: the counters read zero");
    require(drawn.levels >= 1U, "levels are counted");
    require(drawn.runs_to_workers == 0U && drawn.dropped_items == 0U, "the default painter uses no worker");
    const detail::FramePlan& plan = *window.frame_plan();
    require(plan.lists[paint_plane_index(PaintPlane::control)].hidden_count() == 10U, "the plan marks them");
}

void hover() {
    std::unique_ptr<Scene> scene = make_scene();
    Window& window = *(*scene).window;
    static_cast<void>(paint_all(window));
    const std::uint64_t plan_items = window.frame_draw_counts().plan_items;
    (*(*scene).tiles[55]).repaint(Color{1, 2, 3, 255});
    const std::string log = paint_damage(window);
    const FrameDrawCounts drawn = window.frame_draw_counts();
    require(drawn.through_plan, "the hover gathers from the plan");
    require(log.find("#1,2,3,255") != std::string::npos, "the hovered tile is drawn anew");
    require(drawn.gather_touched > 0U && drawn.gather_touched <= 25U,
            "Gather reads only the plan's entries under the region");
    require(drawn.gather_touched * 4U < plan_items, "a few of the window's");
    require(drawn.gathered_items >= 1U && drawn.gathered_items <= 10U, "and hands on only those it meets");
    require(drawn.plan_items_placed >= 1U && drawn.plan_items_placed <= 2U, "the repainted tile alone is placed again");
}

void transaction_keeps_the_walk() {
    std::unique_ptr<Scene> scene = make_scene();
    Window& window = *(*scene).window;
    window.set_blend_study(stxlib::Optional<BlendStudyMode>::of(BlendStudyMode::counters));
    static_cast<void>(paint_all(window));
    const FrameDrawCounts drawn = window.frame_draw_counts();
    require(drawn.through_transaction && !drawn.through_plan, "a transaction frame keeps the walk");
    require(drawn.gathered_items == 0U && drawn.hidden_items == 0U, "and counts nothing of the plan");
    window.set_blend_study(stxlib::Optional<BlendStudyMode>::of(BlendStudyMode::off));
}

void uncovered_tile_is_drawn() {
    std::unique_ptr<Scene> scene = make_scene();
    Window& window = *(*scene).window;
    static_cast<void>(paint_all(window));
    // The cover shrinks to the first half of the row: the tiles of the
    // second half are no longer hidden.
    (*(*scene).cover).set_requested_bounds(Rect{0.0, 0.0, 200.0, 40.0});
    window.perform_layout();
    const std::string log = paint_all(window);
    require(window.frame_draw_counts().hidden_items == 5U, "five tiles stay hidden");
    require(log.find(colour_token(tile_colour(0, 9))) != std::string::npos, "an uncovered tile is drawn again");
    require(log.find(colour_token(tile_colour(0, 0))) == std::string::npos, "a covered one is not");
}

} // namespace

int main() {
    full_frame_and_hidden();
    hover();
    transaction_keeps_the_walk();
    uncovered_tile_is_drawn();
    return 0;
}
