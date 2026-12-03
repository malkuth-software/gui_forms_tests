// Audit addendum batch d (tree cost): the per-operation cost of a window of
// several thousand controls. The tree is 20 sections of 25 groups of 10
// focusable cells (5,522 controls with the root and an empty panel); the
// panel takes 2,000 children only in the bulk-clear case. Each case runs its
// operation many times and prints the mean in nanoseconds:
//
//   attach_detach   add a 10-control subtree to a group, then remove it
//   pointer_move    one pointer move across the cells
//   press_release   a press and a release on a cell
//   focus           request_focus on alternating cells far apart
//   layout_one      one cell's layout invalidated, then a flush
//   paint_one       one cell's paint invalidated, a flush and a paint
//   inherited_reads effectively_visible, effective_cursor and
//                   effective_layout_direction on every cell
//   clear_children  clear the flat panel's 2,000 children (each round
//                   re-adds them untimed)
//   style_hits      paint_part of three parts (a button face, a progress
//                   track and a focus cue) on each of 1,000 attached cells
//                   of a second window, with no style change between
//                   rounds: every recipe and part plan is a kept one (cp28
//                   N90 and N1); per part
//   style_misses    the same after one cell's paint is invalidated each
//                   round (untimed), which moves the style epoch, so every
//                   kept entry is stale and each part runs the cascade; per
//                   part
//
// The deep rows use a third window: a spine of 63 controls, each with 15
// leaf children (1,008 controls, 64 levels with the leaves: the deepest a
// tree may nest, maximum_control_tree_depth), under a theme with two font rules,
// `.flip { font: heading }` (a class in the subject) and
// `.zone * { font: caption }` (a class in an ancestor compound). Each round
// changes one fact and lays the window out (perform_layout); per round:
//
//   style_flip_leaf toggle `flip` on the deepest leaf (one control's style)
//   style_flip_root toggle `flip` on the root (one control's style, at the
//                   top of the deepest path)
//   style_zone_root toggle `zone` on the root (every control below it)
//   style_idle      perform_layout with nothing changed (the settle's cost
//                   when no fact was yielded)
//
// The style rows guard the restructure's R3 (the style resolver takes the
// kept tables over from Theme and ThemeEngine): they use public calls only,
// so the same source measures the tree before and after it.
//
//   gui_forms_tree_cost_benchmark [rounds]
//
// Renderer-neutral (gui_forms_core only); run in Release, sequential with
// builds and other measurements.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/engine/theme_rules/theme_rules.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/plots/series_column/series_column.hpp"
#include "gui_forms/rules/rule/rule.hpp"
#include "gui_forms/theme/part_painting/part_painting.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "../tests/support/clip_tracking_painter.hpp"
#include "../tests/support/theme_definition_heap.hpp"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace gui_forms;
using Clock = std::chrono::steady_clock;

constexpr std::size_t section_count = 20U;
constexpr std::size_t groups_per_section = 25U;
constexpr std::size_t cells_per_group = 10U;
constexpr std::size_t flat_children = 2000U;
constexpr double cell_extent = 8.0;
constexpr double surface_width = 2000.0;
constexpr double surface_height = 1200.0;
// The style rows' window: 40 columns of 25 rows of 24-unit cells.
constexpr std::size_t style_columns = 40U;
constexpr std::size_t style_rows = 25U;
constexpr double style_cell_extent = 24.0;
// The deep rows' tree: a spine of deep_levels controls, each with
// deep_leaves leaf children. The last level's leaves are one level further
// down, at maximum_control_tree_depth.
constexpr std::size_t deep_levels = maximum_control_tree_depth - 1U;
constexpr std::size_t deep_leaves = 15U;
constexpr double deep_extent = 400.0;

// Keeps the optimizer from removing the measured reads.
volatile std::uint64_t sink = 0U;

double nanoseconds_since(Clock::time_point start, std::uint64_t count) {
    const std::chrono::duration<double, std::nano> elapsed = Clock::now() - start;
    return elapsed.count() / static_cast<double>(count);
}

struct Tree final {
    Control::Ptr root;
    std::vector<Control::Ptr> groups;
    std::vector<Control::Ptr> cells;
    Control::Ptr flat_panel;
    std::vector<Control::Ptr> flat;
};

Control::Ptr make_box(const std::string& id, Rect bounds) {
    const Control::Ptr control = make_control<Control>(StableId(id));
    (*control).set_requested_bounds(bounds);
    return control;
}

// Sections stack in rows of the surface; each group is a row of ten cells.
Tree make_tree() {
    Tree tree;
    tree.root = make_box("tree.root", {0.0, 0.0, surface_width, surface_height});
    tree.groups.reserve(section_count * groups_per_section);
    tree.cells.reserve(section_count * groups_per_section * cells_per_group);
    const double group_width = cell_extent * static_cast<double>(cells_per_group);
    for (std::size_t section = 0U; section < section_count; ++section) {
        const std::string section_id = "tree.s" + std::to_string(section);
        const Control::Ptr section_box =
            make_box(section_id, {0.0, static_cast<double>(section) * 48.0, surface_width, 48.0});
        for (std::size_t group = 0U; group < groups_per_section; ++group) {
            const std::string group_id = section_id + ".g" + std::to_string(group);
            const Control::Ptr group_box =
                make_box(group_id, {static_cast<double>(group) * group_width, 0.0, group_width, cell_extent});
            for (std::size_t cell = 0U; cell < cells_per_group; ++cell) {
                const std::string cell_id = group_id + ".c" + std::to_string(cell);
                const Control::Ptr cell_box = make_box(
                    cell_id, {static_cast<double>(cell) * cell_extent, 0.0, cell_extent - 1.0, cell_extent - 1.0});
                (*cell_box).focusable = true;
                (*group_box).add_child(cell_box);
                tree.cells.push_back(cell_box);
            }
            (*section_box).add_child(group_box);
            tree.groups.push_back(group_box);
        }
        (*tree.root).add_child(section_box);
    }
    tree.flat_panel = make_box("tree.flat", {0.0, 1000.0, surface_width, 200.0});
    tree.flat.reserve(flat_children);
    for (std::size_t index = 0U; index < flat_children; ++index) {
        tree.flat.push_back(make_box("tree.flat." + std::to_string(index), {0.0, 0.0, 4.0, 4.0}));
    }
    (*tree.root).add_child(tree.flat_panel);
    return tree;
}

double attach_detach(Tree& tree, std::uint64_t rounds) {
    std::vector<Control::Ptr> subtrees;
    subtrees.reserve(rounds);
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        const std::string id = "tree.extra" + std::to_string(round);
        const Control::Ptr extra = make_box(id, {0.0, 0.0, 8.0, 8.0});
        for (std::size_t child = 0U; child < 9U; ++child) {
            (*extra).add_child(make_box(id + "." + std::to_string(child), {0.0, 0.0, 1.0, 1.0}));
        }
        subtrees.push_back(extra);
    }
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        const Control::Ptr& group = tree.groups[round % tree.groups.size()];
        (*group).add_child(subtrees[round]);
        static_cast<void>((*group).remove_child((*subtrees[round]).runtime_id()));
    }
    return nanoseconds_since(start, rounds);
}

double pointer_moves(Window& window, std::uint64_t rounds) {
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        PointerEvent move{};
        move.action = PointerAction::move;
        move.position = Point{static_cast<double>(round % 1990U) + 3.0,
                              static_cast<double>((round / 7U) % 20U) * 48.0 + 3.0};
        static_cast<void>(window.dispatch_pointer(move));
    }
    return nanoseconds_since(start, rounds);
}

double press_releases(Window& window, std::uint64_t rounds) {
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        PointerEvent press{};
        press.action = PointerAction::down;
        press.button = PointerButton::primary;
        press.position = Point{static_cast<double>(round % 1990U) + 3.0, 51.0};
        static_cast<void>(window.dispatch_pointer(press));
        PointerEvent release = press;
        release.action = PointerAction::up;
        static_cast<void>(window.dispatch_pointer(release));
    }
    return nanoseconds_since(start, rounds);
}

double focus_changes(Window& window, const Tree& tree, std::uint64_t rounds) {
    const std::size_t half = tree.cells.size() / 2U;
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        const std::size_t index = (round % 2U == 0U) ? (round % half) : (half + round % half);
        static_cast<void>(window.request_focus(tree.cells[index]));
    }
    return nanoseconds_since(start, rounds);
}

double layout_one(Window& window, const Tree& tree, std::uint64_t rounds) {
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        (*tree.cells[(round * 37U) % tree.cells.size()]).invalidate(Dirty::layout);
        window.flush();
    }
    return nanoseconds_since(start, rounds);
}

double paint_one(Window& window, const Tree& tree, std::uint64_t rounds) {
    test_support::ClipTrackingPainter painter;
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        (*tree.cells[(round * 53U) % tree.cells.size()]).invalidate(Dirty::paint);
        window.flush();
        static_cast<void>(window.paint(painter));
        painter.texts.clear();
    }
    return nanoseconds_since(start, rounds);
}

double inherited_reads(const Tree& tree, std::uint64_t rounds) {
    std::uint64_t counted = 0U;
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        for (const Control::Ptr& cell : tree.cells) {
            if ((*cell).effectively_visible()) ++counted;
            counted += static_cast<std::uint64_t>((*cell).effective_cursor());
            counted += static_cast<std::uint64_t>((*cell).effective_layout_direction());
        }
    }
    sink = sink + counted;
    return nanoseconds_since(start, rounds * tree.cells.size());
}

double clear_children(Tree& tree, std::uint64_t rounds) {
    std::chrono::duration<double, std::nano> total{0.0};
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        for (const Control::Ptr& child : tree.flat) {
            (*tree.flat_panel).add_child(child);
        }
        const Clock::time_point start = Clock::now();
        (*tree.flat_panel).clear_children();
        total += Clock::now() - start;
    }
    return total.count() / static_cast<double>(rounds);
}

// The style rows' window and the parts each cell paints.
struct StyleTree final {
    Control::Ptr root;
    std::vector<Control::Ptr> cells;
    std::vector<PartPaint> parts;
};

StyleTree make_style_tree() {
    StyleTree tree;
    const double width = style_cell_extent * static_cast<double>(style_columns);
    const double height = style_cell_extent * static_cast<double>(style_rows);
    tree.root = make_box("style.root", {0.0, 0.0, width, height});
    tree.cells.reserve(style_columns * style_rows);
    for (std::size_t row = 0U; row < style_rows; ++row) {
        for (std::size_t column = 0U; column < style_columns; ++column) {
            const std::string id = "style.r" + std::to_string(row) + ".c" + std::to_string(column);
            const Rect bounds{static_cast<double>(column) * style_cell_extent,
                              static_cast<double>(row) * style_cell_extent, style_cell_extent - 2.0,
                              style_cell_extent - 2.0};
            const Control::Ptr cell = make_box(id, bounds);
            (*tree.root).add_child(cell);
            tree.cells.push_back(cell);
        }
    }
    AnatomyStateSet resting{};
    resting.insert(AnatomyState::normal);
    resting.insert(AnatomyState::enabled);
    AnatomyStateSet focused = resting;
    focused.insert(AnatomyState::focused);
    focused.insert(AnatomyState::focus_visible);
    const Rect local{0.0, 0.0, style_cell_extent - 2.0, style_cell_extent - 2.0};
    PartPaint face{};
    face.role = PartRole::face;
    face.family = ControlVisualRole::button;
    face.bounds = local;
    face.states = resting;
    PartPaint track{};
    track.role = PartRole::track;
    track.family = ControlVisualRole::progress;
    track.bounds = Rect{2.0, 8.0, local.width - 4.0, 6.0};
    track.states = resting;
    PartPaint focus{};
    focus.role = PartRole::focus;
    focus.family = ControlVisualRole::button;
    focus.bounds = local;
    focus.states = focused;
    tree.parts.push_back(face);
    tree.parts.push_back(track);
    tree.parts.push_back(focus);
    return tree;
}

// Paints every cell's parts once.
void paint_style_parts(const StyleTree& tree, test_support::ClipTrackingPainter& painter) {
    for (const Control::Ptr& cell : tree.cells) {
        for (const PartPaint& part : tree.parts) {
            paint_part(painter, *cell, part);
        }
    }
    painter.texts.clear();
}

double style_hits(const StyleTree& tree, std::uint64_t rounds) {
    test_support::ClipTrackingPainter painter;
    // The first pass fills the kept tables; it is not timed.
    paint_style_parts(tree, painter);
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        paint_style_parts(tree, painter);
    }
    return nanoseconds_since(start, rounds * tree.cells.size() * tree.parts.size());
}

double style_misses(Window& window, const StyleTree& tree, std::uint64_t rounds) {
    test_support::ClipTrackingPainter painter;
    std::chrono::duration<double, std::nano> total{0.0};
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        // A paint mark moves the process's style epoch: every kept table is
        // stale at its next read.
        (*tree.cells[(round * 53U) % tree.cells.size()]).invalidate(Dirty::paint);
        window.flush();
        const Clock::time_point start = Clock::now();
        paint_style_parts(tree, painter);
        total += Clock::now() - start;
    }
    const double parts = static_cast<double>(rounds * tree.cells.size() * tree.parts.size());
    return total.count() / parts;
}

// The deep rows' window: the root and the leaf the last level holds.
struct DeepTree final {
    Control::Ptr root;
    Control::Ptr deepest_leaf;
};

DeepTree make_deep_tree() {
    DeepTree tree;
    tree.root = make_box("deep.0", {0.0, 0.0, deep_extent, deep_extent});
    Control::Ptr spine = tree.root;
    for (std::size_t level = 0U; level < deep_levels; ++level) {
        const std::string level_id = "deep." + std::to_string(level);
        for (std::size_t leaf = 0U; leaf < deep_leaves; ++leaf) {
            const Control::Ptr child = make_box(level_id + ".l" + std::to_string(leaf), {0.0, 0.0, 4.0, 4.0});
            (*spine).add_child(child);
            tree.deepest_leaf = child;
        }
        if (level + 1U < deep_levels) {
            const Control::Ptr next =
                make_box("deep." + std::to_string(level + 1U), {0.0, 0.0, deep_extent, deep_extent});
            (*spine).add_child(next);
            spine = next;
        }
    }
    return tree;
}

// One rule setting the font's text role.
ThemeRule font_rule(std::string label, CascadeLevel level, RuleSelector selector, std::string_view role) {
    RuleDeclaration font{};
    font.property = std::string(font_property);
    font.kind = RuleValueKind::name;
    font.name = std::string(role);
    ThemeRule rule{};
    rule.label = std::move(label);
    rule.level = level;
    rule.selector = std::move(selector);
    rule.declarations.push_back(font);
    return rule;
}

// The professional theme with `.flip { font: heading }` and
// `.zone * { font: caption }`.
std::shared_ptr<const Theme> make_deep_theme() {
    std::unique_ptr<ThemeDefinition> held = test_support::professional_definition();
    ThemeDefinition& definition = *held;
    definition.id = "tree-cost-deep";
    RuleSelector flip{};
    flip.classes.push_back("flip");
    definition.rules.rules.push_back(font_rule("flip", CascadeLevel::class_rule, flip, "heading"));
    RuleAncestor zone{};
    zone.classes.push_back("zone");
    RuleSelector in_zone{};
    in_zone.ancestors.push_back(zone);
    definition.rules.rules.push_back(font_rule("in zone", CascadeLevel::theme_sheet, in_zone, "caption"));
    std::shared_ptr<const Theme> theme = Theme::create(definition);
    if (!(*theme).engine().rules().diagnostics().empty()) {
        std::fprintf(stderr, "tree cost: the deep theme's rules have diagnostics; the deep rows measure less\n");
    }
    return theme;
}

// Toggles class `name` on `control` and lays the window out, each round.
double style_flip(Window& window, Control& control, std::string_view name, std::uint64_t rounds) {
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        if (!control.add_class(name)) {
            static_cast<void>(control.remove_class(name));
        }
        window.perform_layout();
    }
    return nanoseconds_since(start, rounds);
}

// Lays the window out with nothing changed, each round.
double style_idle(Window& window, std::uint64_t rounds) {
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        window.perform_layout();
    }
    return nanoseconds_since(start, rounds);
}

std::uint64_t argument(int argc, char** argv, int index, std::uint64_t fallback) {
    if (argc <= index) {
        return fallback;
    }
    const std::uint64_t value = std::strtoull(argv[index], nullptr, 10);
    return value == 0U ? fallback : value;
}

} // namespace

int main(int argc, char** argv) {
    const std::uint64_t rounds = argument(argc, argv, 1, 2000U);
    Tree tree = make_tree();
    Window window(tree.root, {surface_width, surface_height});
    window.perform_layout();
    test_support::ClipTrackingPainter painter;
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, surface_width, surface_height}));

    const double attach = attach_detach(tree, rounds);
    const double move = pointer_moves(window, rounds);
    const double press = press_releases(window, rounds);
    const double focus = focus_changes(window, tree, rounds);
    const double layout = layout_one(window, tree, rounds);
    const double paint = paint_one(window, tree, rounds);
    const double reads = inherited_reads(tree, 20U);
    const double clear = clear_children(tree, 20U);
    // The style rows paint 3,000 parts a round, so they run a tenth of the
    // rounds (at least one).
    const std::uint64_t style_rounds = rounds / 10U == 0U ? 1U : rounds / 10U;
    StyleTree style_tree = make_style_tree();
    Window style_window(style_tree.root, {style_cell_extent * static_cast<double>(style_columns),
                                          style_cell_extent * static_cast<double>(style_rows)});
    style_window.perform_layout();
    const double hits = style_hits(style_tree, style_rounds);
    const double misses = style_misses(style_window, style_tree, style_rounds);
    DeepTree deep_tree = make_deep_tree();
    Window deep_window(deep_tree.root, {deep_extent, deep_extent});
    deep_window.set_theme(make_deep_theme());
    deep_window.perform_layout();
    const double flip_leaf = style_flip(deep_window, *deep_tree.deepest_leaf, "flip", rounds);
    const double flip_root = style_flip(deep_window, *deep_tree.root, "flip", rounds);
    const double zone_root = style_flip(deep_window, *deep_tree.root, "zone", style_rounds);
    const double idle = style_idle(deep_window, rounds);
    std::printf("tree cost: %zu controls, %llu rounds\n",
                1U + section_count * (1U + groups_per_section * (1U + cells_per_group)) + 1U,
                static_cast<unsigned long long>(rounds));
    std::printf("  attach_detach   %12.0f ns\n", attach);
    std::printf("  pointer_move    %12.0f ns\n", move);
    std::printf("  press_release   %12.0f ns\n", press);
    std::printf("  focus           %12.0f ns\n", focus);
    std::printf("  layout_one      %12.0f ns\n", layout);
    std::printf("  paint_one       %12.0f ns\n", paint);
    std::printf("  inherited_reads %12.1f ns per cell\n", reads);
    std::printf("  clear_children  %12.0f ns per 2000\n", clear);
    std::printf("  style_hits      %12.1f ns per part (%llu rounds)\n", hits,
                static_cast<unsigned long long>(style_rounds));
    std::printf("  style_misses    %12.1f ns per part (%llu rounds)\n", misses,
                static_cast<unsigned long long>(style_rounds));
    std::printf("  style_flip_leaf %12.0f ns (%zu controls deep)\n", flip_leaf, deep_levels * (1U + deep_leaves));
    std::printf("  style_flip_root %12.0f ns\n", flip_root);
    std::printf("  style_zone_root %12.0f ns (%llu rounds)\n", zone_root,
                static_cast<unsigned long long>(style_rounds));
    std::printf("  style_idle      %12.0f ns\n", idle);
    return 0;
}
