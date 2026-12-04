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
// The parts rows use a fourth window: 200 stock controls whose paint
// routines are plain lists of parts (class a1 of the structure audit's
// report on how controls paint), 20 columns of 10 rows in a fixed mix of
// Button, CheckBox, RadioButton, ToggleSwitch, TrackBar and ProgressBar.
// Each round makes one change and ends in the window's flush and a paint,
// as paint_one does; per round:
//
//   parts_idle      a flush and a paint with nothing changed
//   parts_hover     the pointer leaves one button and enters another
//   parts_press     a press and a release on a button
//   parts_value     a track bar's value changes, which moves its thumb
//   parts_check     a check box toggles
//   parts_focus     focus moves between two buttons
//   parts_frame     one frame of a theme transition in flight: the two
//                   buttons carry a rule that cross-fades their face over
//                   100 ms; each hover change (untimed) starts the fades,
//                   and the next four frames are timed, each advancing a
//                   manual time source by 16 ms, polling the window's frame
//                   schedule, flushing and painting; per frame
//
// Two rows count the routine as well as the time (structure refactor stage
// B), each on a window of two buttons of their own that count their paint
// routine's runs and follow the framework's states:
//
//   frame_counted   one frame of the fading cross-fade in flight on one
//                   button, as parts_frame times it; also prints how many
//                   times the routine ran per frame (0 with retained
//                   presenting: a frame records again from the button's
//                   specification)
//   hover_seen      the pointer moves between the two buttons after each
//                   has been seen hovered and not; also prints the routine
//                   runs per round (0 with retained presenting: a variant
//                   seen before is presented again)
//
// Five rows measure what the structure refactor's stage C settles and
// keeps:
//
//   property_write  one property write (back_color) on an attached cell of
//                   the first window, the write alone; each round's flush
//                   and paint are untimed
//   press_seen      a press and a release on a counted button that has been
//                   seen pressed and released, each followed by a flush and
//                   a paint; also prints the routine runs per round (0 with
//                   retained presenting: both variants are remembered)
//   enable_panel    a panel of 20 check boxes that count their routine's
//                   runs and follow the framework's states, disabled and
//                   enabled in turn after each was seen in both, with a
//                   flush and a paint; also prints the routine runs per
//                   round (0 with retained presenting)
//   rows_scrolled   a view of a million rows, 30 shown, scrolled by one row
//                   (mark_items_moved), a flush and a paint; also prints
//                   the rows its routine specified per round (1 with item
//                   pieces: the row scrolled in; the others are kept)
//   parts_read      one Button::parts() read on the parts window's first
//                   button
//
// Two rows measure the three engines (structure refactor E-5) on the first
// window:
//
//   frame_one       one cell's paint mark, take_damage (which prepares the
//                   frame) and a paint of what it returned; also prints the
//                   controls the describe engine visited and described per
//                   frame (1 and 1: the ahead walk it replaced visited
//                   every control under the rectangle)
//   frame_idle      take_damage with nothing owed (prepare_frame's cost
//                   when every bitset is empty)
//
// Two rows measure the draw alone (the draw engine's measurement, D-0) on
// the first window, nothing owed, through the counting painter so that
// they measure the window's draw and not a raster:
//
//   draw_frame      a paint of the whole surface (every control inside the
//                   region); also prints the commands, frame batch items and state calls
//                   issued to the painter, and the controls scanned, per
//                   frame
//   draw_one        a paint of one cell's bounds; the same counts
//
// One row measures the kept draw order's rewrite (D-2b) on a window of its
// own: the first window's tree with a scrolling panel of scroll_rows rows
// added:
//
//   scroll_one      one scroll step of the panel, take_damage and a paint
//                   of what it returned; also prints the draw order's
//                   entries rewritten and the entries scanned per frame
//                   (the panel's subtree, not the window's lists)
//
// The parts rows guard the structure refactor's retained parts and
// part-level repaint: a state change on a control made of parts should get
// cheaper, and parts_idle should not get slower. The window's motion clock
// reads the manual time source from the start, so that no parts row reads
// the wall clock. A last line prints sizeof(Control), sizeof(Button),
// sizeof(TrackBar) and sizeof(CheckBox), so that the object's size can be
// followed from stage to stage.
//
//   gui_forms_tree_cost_benchmark [rounds]
//
// Renderer-neutral (gui_forms_core and gui_forms_controls); run in Release,
// sequential with builds and other measurements.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/check_box.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/progress_bar.hpp"
#include "gui_forms/controls/radio_button.hpp"
#include "gui_forms/controls/toggle_switch.hpp"
#include "gui_forms/controls/track_bar.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/engine/motion_clock/motion_clock.hpp"
#include "gui_forms/engine/motion_value/motion_value.hpp"
#include "gui_forms/engine/theme_rules/theme_rules.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/plots/series_column/series_column.hpp"
#include "gui_forms/rules/rule/rule.hpp"
#include "gui_forms/scheduler/types/scheduler_types.hpp"
#include "gui_forms/theme/part_painting/part_painting.hpp"
#include "gui_forms/theme/theme/theme.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"
#include "../tests/support/clip_tracking_painter.hpp"
#include "../tests/support/theme_definition_heap.hpp"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <stxlib/optional.hpp>
#include <string>
#include <string_view>
#include <typeinfo>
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
// The parts rows' window: 20 columns of 10 rows of 96 by 36 cells, each
// holding one stock control inset by 4 units.
constexpr std::size_t parts_columns = 20U;
constexpr std::size_t parts_rows = 10U;
constexpr double parts_cell_width = 96.0;
constexpr double parts_cell_height = 36.0;
// The stock control kinds the parts window mixes; a cell's index modulo
// this count picks its kind.
constexpr std::size_t parts_kinds = 6U;
// The enable_panel row's check boxes, in rows of five.
constexpr std::size_t enable_boxes = 20U;
constexpr std::size_t enable_columns = 5U;
// The scroll_one panel's rows, of scroll_row_extent units each, in a
// panel shorter than they are.
constexpr std::size_t scroll_rows = 200U;
constexpr double scroll_row_extent = 20.0;
// The rows_scrolled view: a million rows of 20 units, 30 shown.
constexpr std::size_t million_rows = 1000000U;
constexpr std::size_t million_shown = 30U;
constexpr double million_row_extent = 20.0;
// The frames parts_frame times after each hover change: 64 ms of the
// 100 ms cross-fade, so that every timed frame finds it in flight.
constexpr std::size_t frames_per_fade = 4U;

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

// The parts rows' window: every cell, and the controls the rows change.
struct PartsTree final {
    Control::Ptr root;
    std::vector<Control::Ptr> cells;
    std::shared_ptr<Button> first_button;
    std::shared_ptr<Button> second_button;
    std::shared_ptr<CheckBox> check;
    std::shared_ptr<TrackBar> track;
    // The two buttons as Control pointers, so that the focus row converts
    // no pointer while it is timed.
    Control::Ptr first_focus;
    Control::Ptr second_focus;
};

// The stock control for cell `index`, of the kind the index modulo
// parts_kinds names: the grid's rows hold the same mix, shifted. The first
// two buttons, the first check box and the first track bar are kept in
// `tree` for the rows that change them.
Control::Ptr make_part_cell(PartsTree& tree, std::size_t index, const std::string& id) {
    switch (index % parts_kinds) {
    case 0U: {
        const std::shared_ptr<Button> button = make_control<Button>(StableId(id), "Apply");
        if (tree.first_button == nullptr) {
            tree.first_button = button;
        } else if (tree.second_button == nullptr) {
            tree.second_button = button;
        }
        return button;
    }
    case 1U: {
        const std::shared_ptr<CheckBox> check = make_control<CheckBox>(StableId(id), "Option");
        if (tree.check == nullptr) tree.check = check;
        return check;
    }
    case 2U: {
        const std::shared_ptr<RadioButton> radio = make_control<RadioButton>(StableId(id), "Choice");
        return radio;
    }
    case 3U: {
        const std::shared_ptr<ToggleSwitch> toggle = make_control<ToggleSwitch>(StableId(id), "Switch");
        return toggle;
    }
    case 4U: {
        const std::shared_ptr<TrackBar> track = make_control<TrackBar>(StableId(id));
        (*track).value = 50.0;
        if (tree.track == nullptr) tree.track = track;
        return track;
    }
    default: {
        // The last kind, and the fallback for any other remainder.
        const std::shared_ptr<ProgressBar> progress = make_control<ProgressBar>(StableId(id));
        (*progress).value = 40.0;
        return progress;
    }
    }
}

PartsTree make_parts_tree() {
    PartsTree tree;
    const double width = parts_cell_width * static_cast<double>(parts_columns);
    const double height = parts_cell_height * static_cast<double>(parts_rows);
    tree.root = make_box("parts.root", {0.0, 0.0, width, height});
    tree.cells.reserve(parts_columns * parts_rows);
    for (std::size_t row = 0U; row < parts_rows; ++row) {
        for (std::size_t column = 0U; column < parts_columns; ++column) {
            const std::string id = "parts.r" + std::to_string(row) + ".c" + std::to_string(column);
            const Control::Ptr cell = make_part_cell(tree, row * parts_columns + column, id);
            const Rect bounds{static_cast<double>(column) * parts_cell_width + 4.0,
                              static_cast<double>(row) * parts_cell_height + 4.0, parts_cell_width - 8.0,
                              parts_cell_height - 8.0};
            (*cell).set_requested_bounds(bounds);
            (*tree.root).add_child(cell);
            tree.cells.push_back(cell);
        }
    }
    tree.first_focus = tree.first_button;
    tree.second_focus = tree.second_button;
    return tree;
}

// The end of every parts round: the window's flush and a paint of what it
// damaged, as paint_one ends its rounds.
void flush_and_paint(Window& window, test_support::ClipTrackingPainter& painter) {
    window.flush();
    static_cast<void>(window.paint(painter));
    painter.texts.clear();
}

Point centre_of(const Control& control) {
    const Rect bounds = control.absolute_bounds();
    const Point centre{bounds.x + bounds.width * 0.5, bounds.y + bounds.height * 0.5};
    return centre;
}

void move_pointer(Window& window, Point position) {
    PointerEvent move{};
    move.action = PointerAction::move;
    move.position = position;
    static_cast<void>(window.dispatch_pointer(move));
}

double parts_idle(Window& window, std::uint64_t rounds) {
    test_support::ClipTrackingPainter painter;
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        flush_and_paint(window, painter);
    }
    return nanoseconds_since(start, rounds);
}

// The pointer starts over the first button (untimed), so that each round
// leaves one button and enters the other.
double parts_hover(Window& window, const PartsTree& tree, std::uint64_t rounds) {
    test_support::ClipTrackingPainter painter;
    const Point first = centre_of(*tree.first_button);
    const Point second = centre_of(*tree.second_button);
    move_pointer(window, first);
    flush_and_paint(window, painter);
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        move_pointer(window, round % 2U == 0U ? second : first);
        flush_and_paint(window, painter);
    }
    return nanoseconds_since(start, rounds);
}

double parts_press(Window& window, const PartsTree& tree, std::uint64_t rounds) {
    test_support::ClipTrackingPainter painter;
    const Point target = centre_of(*tree.first_button);
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        PointerEvent press{};
        press.action = PointerAction::down;
        press.button = PointerButton::primary;
        press.position = target;
        static_cast<void>(window.dispatch_pointer(press));
        PointerEvent release = press;
        release.action = PointerAction::up;
        static_cast<void>(window.dispatch_pointer(release));
        flush_and_paint(window, painter);
    }
    return nanoseconds_since(start, rounds);
}

// The value alternates between a quarter and three quarters of the range,
// so that every round moves the thumb.
double parts_value(Window& window, const PartsTree& tree, std::uint64_t rounds) {
    test_support::ClipTrackingPainter painter;
    TrackBar& track = *tree.track;
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        track.value = round % 2U == 0U ? 25.0 : 75.0;
        flush_and_paint(window, painter);
    }
    return nanoseconds_since(start, rounds);
}

double parts_check(Window& window, const PartsTree& tree, std::uint64_t rounds) {
    test_support::ClipTrackingPainter painter;
    CheckBox& check = *tree.check;
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        const bool checked = check.checked.read();
        check.checked = !checked;
        flush_and_paint(window, painter);
    }
    return nanoseconds_since(start, rounds);
}

double parts_focus(Window& window, const PartsTree& tree, std::uint64_t rounds) {
    test_support::ClipTrackingPainter painter;
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        const Control::Ptr& target = round % 2U == 0U ? tree.second_focus : tree.first_focus;
        static_cast<void>(window.request_focus(target));
        flush_and_paint(window, painter);
    }
    return nanoseconds_since(start, rounds);
}

// The parts window's motion clock reads this instead of the wall clock;
// parts_frame advances it by one frame interval per frame.
class ManualTime final : public MotionTimeSource {
public:
    [[nodiscard]] FrameTime now() const noexcept override { return time; }
    FrameTime time{std::chrono::seconds(1000)};
};

// A part of role face on a control with class `fading` is the material
// plate, its face cross-faded over 100 ms when its state changes.
ThemeRule fading_rule() {
    ThemeRule rule{};
    rule.label = "fading";
    rule.level = CascadeLevel::class_rule;
    rule.selector.classes.push_back("fading");
    rule.selector.role.set(PartRole::face);
    rule.declarations.push_back(RuleDeclaration::primitive("pill_plate"));
    PropertyTransition fade{};
    fade.property = std::string(face_property);
    fade.curve = MotionCurve::timed(std::chrono::milliseconds(100), MotionEasing::linear);
    rule.transitions.push_back(fade);
    return rule;
}

// The professional theme with the fading rule.
std::shared_ptr<const Theme> make_fading_theme() {
    std::unique_ptr<ThemeDefinition> held = test_support::professional_definition();
    ThemeDefinition& definition = *held;
    definition.id = "tree-cost-fading";
    definition.rules.rules.push_back(fading_rule());
    std::shared_ptr<const Theme> theme = Theme::create(definition);
    if (!(*theme).engine().rules().diagnostics().empty()) {
        std::fprintf(stderr, "tree cost: the fading theme's rules have diagnostics; parts_frame measures less\n");
    }
    return theme;
}

// Gives the window the fading theme and the two buttons the class, then
// per switch: the pointer moves to the other button (untimed), which starts
// both faces' cross-fades, and frames_per_fade frames are timed. Per frame.
double parts_frame(Window& window, const PartsTree& tree, ManualTime& time, std::uint64_t switches) {
    test_support::ClipTrackingPainter painter;
    window.set_theme(make_fading_theme());
    static_cast<void>((*tree.first_button).add_class("fading"));
    static_cast<void>((*tree.second_button).add_class("fading"));
    window.perform_layout();
    flush_and_paint(window, painter);
    const Point first = centre_of(*tree.first_button);
    const Point second = centre_of(*tree.second_button);
    std::chrono::duration<double, std::nano> total{0.0};
    std::uint64_t ticks = 0U;
    for (std::uint64_t round = 0U; round < switches; ++round) {
        move_pointer(window, round % 2U == 0U ? second : first);
        flush_and_paint(window, painter);
        for (std::size_t frame = 0U; frame < frames_per_fade; ++frame) {
            time.time += std::chrono::milliseconds(16);
            const Clock::time_point start = Clock::now();
            const FramePollResult polled = window.poll_frame_schedule(time.time);
            flush_and_paint(window, painter);
            total += Clock::now() - start;
            ticks += polled.motion_clock_ticks;
        }
    }
    if (ticks == 0U) {
        std::fprintf(stderr, "tree cost: the motion clock ran no frame; parts_frame measures no transition\n");
    }
    const double frames = static_cast<double>(switches * frames_per_fade);
    return total.count() / frames;
}

// A button that counts its paint routine's runs and follows the
// framework's states (its own type declares it, as Button does).
class CountedButton final : public Button {
public:
    explicit CountedButton(StableId stable_id) : Button(std::move(stable_id), "Counted") {
        follow_framework_states(typeid(CountedButton));
        // Like Button, its enablement is a paint mark (declined per type).
        decline_enablement_following();
    }
    void on_paint(Painter& painter, Rect local_damage) override {
        ++runs;
        Button::on_paint(painter, local_damage);
    }
    std::uint64_t runs{};
};

// The counted rows' window: two counted buttons side by side.
struct CountedTree final {
    Control::Ptr root;
    std::shared_ptr<CountedButton> first;
    std::shared_ptr<CountedButton> second;
};

CountedTree make_counted_tree() {
    CountedTree tree;
    tree.root = make_box("counted.root", {0.0, 0.0, 200.0, 40.0});
    tree.first = make_control<CountedButton>(StableId("counted.first"));
    tree.second = make_control<CountedButton>(StableId("counted.second"));
    (*tree.first).set_requested_bounds(Rect{4.0, 4.0, 88.0, 28.0});
    (*tree.second).set_requested_bounds(Rect{104.0, 4.0, 88.0, 28.0});
    (*tree.root).add_child(tree.first);
    (*tree.root).add_child(tree.second);
    return tree;
}

// What a counted row measured: the time per frame or round and the
// routine's runs per frame or round.
struct CountedResult final {
    double nanoseconds{};
    double runs{};
};

// The fading theme and class on the first button; per switch the pointer
// enters or leaves it (untimed), starting the cross-fade, and
// frames_per_fade frames are timed. The routine's runs during the timed
// frames are counted.
CountedResult frame_counted(Window& window, const CountedTree& tree, ManualTime& time, std::uint64_t switches) {
    test_support::ClipTrackingPainter painter;
    window.set_theme(make_fading_theme());
    static_cast<void>((*tree.first).add_class("fading"));
    window.perform_layout();
    flush_and_paint(window, painter);
    const Point over = centre_of(*tree.first);
    const Point away{198.0, 38.0};
    std::chrono::duration<double, std::nano> total{0.0};
    std::uint64_t runs = 0U;
    for (std::uint64_t round = 0U; round < switches; ++round) {
        move_pointer(window, round % 2U == 0U ? over : away);
        flush_and_paint(window, painter);
        for (std::size_t frame = 0U; frame < frames_per_fade; ++frame) {
            time.time += std::chrono::milliseconds(16);
            const std::uint64_t before = (*tree.first).runs;
            const Clock::time_point start = Clock::now();
            static_cast<void>(window.poll_frame_schedule(time.time));
            flush_and_paint(window, painter);
            total += Clock::now() - start;
            runs += (*tree.first).runs - before;
        }
    }
    const double frames = static_cast<double>(switches * frames_per_fade);
    CountedResult result{};
    result.nanoseconds = total.count() / frames;
    result.items = static_cast<double>(items) / frames;
    return result;
}

// Each button is seen hovered and not (untimed), then each round moves the
// pointer to the other button; the runs of both routines are counted.
CountedResult hover_seen(Window& window, const CountedTree& tree, std::uint64_t rounds) {
    test_support::ClipTrackingPainter painter;
    const Point first = centre_of(*tree.first);
    const Point second = centre_of(*tree.second);
    move_pointer(window, first);
    flush_and_paint(window, painter);
    move_pointer(window, second);
    flush_and_paint(window, painter);
    const std::uint64_t before = (*tree.first).runs + (*tree.second).runs;
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        move_pointer(window, round % 2U == 0U ? first : second);
        flush_and_paint(window, painter);
    }
    CountedResult result{};
    result.nanoseconds = nanoseconds_since(start, rounds);
    const std::uint64_t after = (*tree.first).runs + (*tree.second).runs;
    result.runs = static_cast<double>(after - before) / static_cast<double>(rounds);
    return result;
}

// One property write per round on an attached cell: the write alone is
// timed; the flush and the paint that settle it are not.
double property_write(Window& window, const Tree& tree, std::uint64_t rounds) {
    test_support::ClipTrackingPainter painter;
    Control& cell = *tree.cells[tree.cells.size() / 3U];
    const Color first{40, 80, 120, 255};
    const Color second{120, 80, 40, 255};
    std::chrono::duration<double, std::nano> total{0.0};
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        const Color shade = round % 2U == 0U ? first : second;
        const Clock::time_point start = Clock::now();
        cell.back_color = stxlib::Optional<Color>::of(shade);
        total += Clock::now() - start;
        window.flush();
        static_cast<void>(window.paint(painter));
        painter.texts.clear();
    }
    return total.count() / static_cast<double>(rounds);
}

// A press and a release on the first counted button, each followed by a
// flush and a paint.
void press_and_release(Window& window, Point position, test_support::ClipTrackingPainter& painter) {
    PointerEvent press{};
    press.action = PointerAction::down;
    press.button = PointerButton::primary;
    press.position = position;
    static_cast<void>(window.dispatch_pointer(press));
    flush_and_paint(window, painter);
    PointerEvent release = press;
    release.action = PointerAction::up;
    static_cast<void>(window.dispatch_pointer(release));
    flush_and_paint(window, painter);
}

// The pointer rests over the first button, which is pressed and released
// once untimed (each state then seen); each round presses and releases it
// again, and the runs of both routines are counted.
CountedResult press_seen(Window& window, const CountedTree& tree, std::uint64_t rounds) {
    test_support::ClipTrackingPainter painter;
    const Point over = centre_of(*tree.first);
    move_pointer(window, over);
    flush_and_paint(window, painter);
    press_and_release(window, over, painter);
    const std::uint64_t before = (*tree.first).runs + (*tree.second).runs;
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        press_and_release(window, over, painter);
    }
    CountedResult result{};
    result.nanoseconds = nanoseconds_since(start, rounds);
    const std::uint64_t after = (*tree.first).runs + (*tree.second).runs;
    result.runs = static_cast<double>(after - before) / static_cast<double>(rounds);
    return result;
}

// A check box that counts its paint routine's runs and follows the
// framework's states (its own type declares it, as CheckBox does).
class CountedCheckBox final : public CheckBox {
public:
    explicit CountedCheckBox(StableId stable_id) : CheckBox(std::move(stable_id), "Counted") {
        follow_framework_states(typeid(CountedCheckBox));
    }
    void on_paint(Painter& painter, Rect local_damage) override {
        ++runs;
        CheckBox::on_paint(painter, local_damage);
    }
    std::uint64_t runs{};
};

// The enable_panel row's window: one panel of counted check boxes.
struct EnableTree final {
    Control::Ptr root;
    std::shared_ptr<Panel> panel;
    std::vector<std::shared_ptr<CountedCheckBox>> boxes;
};

EnableTree make_enable_tree() {
    EnableTree tree;
    tree.root = make_box("enable.root", {0.0, 0.0, 400.0, 100.0});
    tree.panel = make_control<Panel>(StableId("enable.panel"));
    (*tree.panel).set_requested_bounds(Rect{0.0, 0.0, 400.0, 100.0});
    for (std::size_t index = 0U; index < enable_boxes; ++index) {
        const std::shared_ptr<CountedCheckBox> box =
            make_control<CountedCheckBox>(StableId("enable.box." + std::to_string(index)));
        const double column = static_cast<double>(index % enable_columns);
        const double row = static_cast<double>(index / enable_columns);
        (*box).set_requested_bounds(Rect{column * 80.0, row * 24.0, 76.0, 20.0});
        (*tree.panel).add_child(box);
        tree.boxes.push_back(box);
    }
    (*tree.root).add_child(tree.panel);
    return tree;
}

std::uint64_t enable_runs(const EnableTree& tree) {
    std::uint64_t runs = 0U;
    for (const std::shared_ptr<CountedCheckBox>& box : tree.boxes) runs += (*box).runs;
    return runs;
}

// The panel is disabled and enabled once untimed (each box then seen in
// both); each round toggles it, and the boxes' routine runs are counted.
CountedResult enable_panel(Window& window, const EnableTree& tree, std::uint64_t rounds) {
    test_support::ClipTrackingPainter painter;
    (*tree.panel).enabled = false;
    flush_and_paint(window, painter);
    (*tree.panel).enabled = true;
    flush_and_paint(window, painter);
    const std::uint64_t before = enable_runs(tree);
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        (*tree.panel).enabled = round % 2U != 0U;
        flush_and_paint(window, painter);
    }
    CountedResult result{};
    result.nanoseconds = nanoseconds_since(start, rounds);
    result.runs = static_cast<double>(enable_runs(tree) - before) / static_cast<double>(rounds);
    return result;
}

// A view of a million rows of which million_shown are shown, each row one
// item piece; it counts the rows its routine specifies (draws), not the
// rows it keeps.
class MillionRows final : public Control {
public:
    explicit MillionRows(StableId stable_id) : Control(std::move(stable_id)) {}
    // Scrolls by one row: a scroll that moves the rows and changes none. It
    // wraps before the end, once in a million rounds.
    void scroll_one() {
        top = (top + 1U) % (million_rows - million_shown);
        mark_items_moved();
    }
    void on_paint(Painter& painter, Rect /*local_damage*/) override {
        const Rect area = client_rectangle();
        for (std::size_t index = 0U; index < million_shown; ++index) {
            const std::size_t row = top + index;
            const Rect bounds{area.x, area.y + static_cast<double>(index) * million_row_extent, area.width,
                              million_row_extent};
            PartItemScope scope(painter, *this, PartItemIdentity{row, 0U}, bounds);
            if (scope.keep()) continue;
            ++specified;
            const std::uint8_t shade = static_cast<std::uint8_t>(row % 200U);
            painter.fill_rect(bounds, Color{shade, shade, shade, 255});
        }
    }
    std::size_t top{};
    std::uint64_t specified{};
};

// Each round scrolls the view by one row, flushes and paints; the rows its
// routine specified are counted.
CountedResult rows_scrolled(Window& window, MillionRows& view, std::uint64_t rounds) {
    test_support::ClipTrackingPainter painter;
    flush_and_paint(window, painter);
    const std::uint64_t before = view.specified;
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        view.scroll_one();
        flush_and_paint(window, painter);
    }
    CountedResult result{};
    result.nanoseconds = nanoseconds_since(start, rounds);
    result.runs = static_cast<double>(view.specified - before) / static_cast<double>(rounds);
    return result;
}

// What frame_one measured: the time per frame and, per frame, the
// controls the describe engine visited and described.
struct EngineFrameResult final {
    double nanoseconds{};
    double visited{};
    double described{};
};

// One cell's paint mark, the frame prepared by take_damage (its counts read
// then) and a paint of the region it returned.
EngineFrameResult frame_one(Window& window, const Tree& tree, std::uint64_t rounds) {
    test_support::ClipTrackingPainter painter;
    std::uint64_t visited = 0U;
    std::uint64_t described = 0U;
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        (*tree.cells[(round * 53U) % tree.cells.size()]).invalidate(Dirty::paint);
        const DamageRegion region = window.take_damage();
        const FrameEngineCounts counts = window.frame_engine_counts();
        visited += counts.visited;
        described += counts.described;
        static_cast<void>(window.paint(painter, region.bounds()));
        painter.texts.clear();
    }
    EngineFrameResult result{};
    result.nanoseconds = nanoseconds_since(start, rounds);
    result.visited = static_cast<double>(visited) / static_cast<double>(rounds);
    result.described = static_cast<double>(described) / static_cast<double>(rounds);
    return result;
}

// What a draw row measured: the time per frame and the draw's counts per
// frame (Window::frame_draw_counts).
struct DrawResult final {
    double nanoseconds{};
    double scanned{};
    double commands{};
    double items{};
    double state_calls{};
};

// What scroll_one measured: the time per frame and, per frame, the draw
// order's entries rewritten and the entries scanned.
struct ScrollResult final {
    double nanoseconds{};
    double rewritten{};
    double scanned{};
};

// Each round scrolls `panel` by one step (between two positions, so every
// round moves it), prepares the frame and paints the region returned.
ScrollResult scroll_one(Window& window, Panel& panel, std::uint64_t rounds) {
    test_support::ClipTrackingPainter painter;
    flush_and_paint(window, painter);
    std::uint64_t rewritten = 0U;
    std::uint64_t scanned = 0U;
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        panel.auto_scroll_position = Point{0.0, static_cast<double>(round % 2U) * scroll_row_extent};
        const DamageRegion region = window.take_damage();
        static_cast<void>(window.paint(painter, region.bounds()));
        painter.texts.clear();
        const FrameDrawCounts counts = window.frame_draw_counts();
        rewritten += counts.entries_rewritten;
        scanned += counts.controls_scanned;
    }
    ScrollResult result{};
    result.nanoseconds = nanoseconds_since(start, rounds);
    const double frames = static_cast<double>(rounds);
    result.rewritten = static_cast<double>(rewritten) / frames;
    result.scanned = static_cast<double>(scanned) / frames;
    return result;
}

// `rounds` paints of `region` with nothing owed (take_damage first, so the
// frame's preparation is empty work).
DrawResult draw_rows(Window& window, Rect region, std::uint64_t rounds) {
    test_support::ClipTrackingPainter painter;
    std::uint64_t scanned = 0U;
    std::uint64_t commands = 0U;
    std::uint64_t items = 0U;
    std::uint64_t state_calls = 0U;
    static_cast<void>(window.take_damage());
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        static_cast<void>(window.paint(painter, region));
        painter.texts.clear();
        const FrameDrawCounts counts = window.frame_draw_counts();
        scanned += counts.controls_scanned;
        commands += counts.commands;
        items += counts.items;
        state_calls += counts.state_calls;
    }
    DrawResult result{};
    result.nanoseconds = nanoseconds_since(start, rounds);
    const double frames = static_cast<double>(rounds);
    result.scanned = static_cast<double>(scanned) / frames;
    result.commands = static_cast<double>(commands) / frames;
    result.items = static_cast<double>(items) / frames;
    result.state_calls = static_cast<double>(state_calls) / frames;
    return result;
}

// take_damage with nothing owed.
double frame_idle(Window& window, std::uint64_t rounds) {
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        const DamageRegion region = window.take_damage();
        sink = sink + static_cast<std::uint64_t>(region.empty() ? 0U : 1U);
    }
    return nanoseconds_since(start, rounds);
}

// One parts() read per round on an attached button.
double parts_read(const PartsTree& tree, std::uint64_t rounds) {
    const Button& button = *tree.first_button;
    std::uint64_t counted = 0U;
    const Clock::time_point start = Clock::now();
    for (std::uint64_t round = 0U; round < rounds; ++round) {
        const Button::Parts parts = button.parts();
        if (parts.face.bounds.width > 0.0) ++counted;
    }
    sink = counted;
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
    const double write = property_write(window, tree, rounds);
    const EngineFrameResult engine_frame = frame_one(window, tree, rounds);
    const double idle_frame = frame_idle(window, rounds);
    const DrawResult draw_frame = draw_rows(window, Rect{0.0, 0.0, surface_width, surface_height}, rounds);
    const DrawResult draw_one = draw_rows(window, (*tree.cells[tree.cells.size() / 2U]).absolute_bounds(), rounds);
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
    PartsTree parts_tree = make_parts_tree();
    const double parts_width = parts_cell_width * static_cast<double>(parts_columns);
    const double parts_height = parts_cell_height * static_cast<double>(parts_rows);
    // Declared before the window that borrows it, so it outlives the window.
    ManualTime parts_time{};
    Window parts_window(parts_tree.root, {parts_width, parts_height});
    parts_window.motion_clock().set_time_source(&parts_time);
    parts_window.perform_layout();
    static_cast<void>(parts_window.paint(painter, Rect{0.0, 0.0, parts_width, parts_height}));
    painter.texts.clear();
    const double parts_idle_time = parts_idle(parts_window, rounds);
    const double parts_hover_time = parts_hover(parts_window, parts_tree, rounds);
    const double parts_press_time = parts_press(parts_window, parts_tree, rounds);
    const double parts_value_time = parts_value(parts_window, parts_tree, rounds);
    const double parts_check_time = parts_check(parts_window, parts_tree, rounds);
    const double parts_focus_time = parts_focus(parts_window, parts_tree, rounds);
    const double parts_read_time = parts_read(parts_tree, rounds);
    // The frame row runs last: it changes the window's theme.
    const double parts_frame_time = parts_frame(parts_window, parts_tree, parts_time, style_rounds);
    // The counted rows: a window of two counted buttons, its own clock.
    CountedTree counted_tree = make_counted_tree();
    ManualTime counted_time{};
    Window counted_window(counted_tree.root, {200.0, 40.0});
    counted_window.motion_clock().set_time_source(&counted_time);
    counted_window.perform_layout();
    static_cast<void>(counted_window.paint(painter, Rect{0.0, 0.0, 200.0, 40.0}));
    painter.texts.clear();
    const CountedResult hover_seen_result = hover_seen(counted_window, counted_tree, rounds);
    const CountedResult press_seen_result = press_seen(counted_window, counted_tree, rounds);
    // Runs last on this window: it changes the window's theme.
    const CountedResult frame_counted_result = frame_counted(counted_window, counted_tree, counted_time, style_rounds);
    // The enable row: a panel of counted check boxes in a window of its own.
    EnableTree enable_tree = make_enable_tree();
    Window enable_window(enable_tree.root, {400.0, 100.0});
    enable_window.perform_layout();
    static_cast<void>(enable_window.paint(painter, Rect{0.0, 0.0, 400.0, 100.0}));
    painter.texts.clear();
    const CountedResult enable_result = enable_panel(enable_window, enable_tree, rounds);
    // The scroll row: a view of a million rows in a window of its own.
    const double million_height = million_row_extent * static_cast<double>(million_shown);
    const std::shared_ptr<MillionRows> million = make_control<MillionRows>(StableId("million.view"));
    (*million).set_requested_bounds(Rect{0.0, 0.0, 300.0, million_height});
    const Control::Ptr million_root = make_box("million.root", {0.0, 0.0, 300.0, million_height});
    (*million_root).add_child(million);
    Window million_window(million_root, {300.0, million_height});
    million_window.perform_layout();
    static_cast<void>(million_window.paint(painter, Rect{0.0, 0.0, 300.0, million_height}));
    painter.texts.clear();
    const CountedResult rows_result = rows_scrolled(million_window, *million, rounds);
    // The scroll_one window: the first window's tree and a scrolling panel.
    Tree scroll_tree = make_tree();
    const std::shared_ptr<Panel> scroller = make_control<Panel>(StableId("scroll.panel"));
    (*scroller).set_requested_bounds(Rect{surface_width - 320.0, 0.0, 300.0, 400.0});
    (*scroller).auto_scroll = true;
    for (std::size_t row = 0U; row < scroll_rows; ++row) {
        (*scroller).add_child(make_box("scroll.row." + std::to_string(row),
                                       {0.0, static_cast<double>(row) * scroll_row_extent, 280.0, scroll_row_extent}));
    }
    (*scroll_tree.root).add_child(scroller);
    Window scroll_window(scroll_tree.root, {surface_width, surface_height});
    scroll_window.perform_layout();
    const ScrollResult scroll_result = scroll_one(scroll_window, *scroller, rounds);
    std::printf("tree cost: %zu controls, %llu rounds\n",
                1U + section_count * (1U + groups_per_section * (1U + cells_per_group)) + 1U,
                static_cast<unsigned long long>(rounds));
    std::printf("  attach_detach   %12.0f ns\n", attach);
    std::printf("  pointer_move    %12.0f ns\n", move);
    std::printf("  press_release   %12.0f ns\n", press);
    std::printf("  focus           %12.0f ns\n", focus);
    std::printf("  layout_one      %12.0f ns\n", layout);
    std::printf("  paint_one       %12.0f ns\n", paint);
    std::printf("  property_write  %12.1f ns\n", write);
    std::printf("  frame_one       %12.0f ns, %.2f controls visited, %.2f described per frame\n",
                engine_frame.nanoseconds, engine_frame.visited, engine_frame.described);
    std::printf("  frame_idle      %12.0f ns\n", idle_frame);
    std::printf("  draw_frame      %12.0f ns, %.0f scanned, %.0f commands, %.0f items, %.0f state calls per frame\n",
                draw_frame.nanoseconds, draw_frame.scanned, draw_frame.commands, draw_frame.items,
                draw_frame.state_calls);
    std::printf("  draw_one        %12.0f ns, %.0f scanned, %.0f commands, %.0f items, %.0f state calls per frame\n",
                draw_one.nanoseconds, draw_one.scanned, draw_one.commands, draw_one.items, draw_one.state_calls);
    std::printf("  scroll_one      %12.0f ns, %.0f entries rewritten, %.0f scanned per frame (%zu rows)\n",
                scroll_result.nanoseconds, scroll_result.rewritten, scroll_result.scanned, scroll_rows);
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
    std::printf("  parts_idle      %12.0f ns (%zu stock controls)\n", parts_idle_time, parts_tree.cells.size());
    std::printf("  parts_hover     %12.0f ns\n", parts_hover_time);
    std::printf("  parts_press     %12.0f ns\n", parts_press_time);
    std::printf("  parts_value     %12.0f ns\n", parts_value_time);
    std::printf("  parts_check     %12.0f ns\n", parts_check_time);
    std::printf("  parts_focus     %12.0f ns\n", parts_focus_time);
    std::printf("  parts_frame     %12.0f ns per frame (%llu frames)\n", parts_frame_time,
                static_cast<unsigned long long>(style_rounds * frames_per_fade));
    std::printf("  frame_counted   %12.0f ns per frame, %.2f routine runs per frame\n",
                frame_counted_result.nanoseconds, frame_counted_result.runs);
    std::printf("  hover_seen      %12.0f ns, %.2f routine runs per round\n", hover_seen_result.nanoseconds,
                hover_seen_result.runs);
    std::printf("  press_seen      %12.0f ns, %.2f routine runs per round\n", press_seen_result.nanoseconds,
                press_seen_result.runs);
    std::printf("  enable_panel    %12.0f ns, %.2f routine runs per round (%zu check boxes)\n",
                enable_result.nanoseconds, enable_result.runs, enable_boxes);
    std::printf("  rows_scrolled   %12.0f ns, %.2f rows specified per round (%zu rows, %zu shown)\n",
                rows_result.nanoseconds, rows_result.runs, million_rows, million_shown);
    std::printf("  parts_read      %12.1f ns\n", parts_read_time);
    std::printf("  sizes           Control %zu, Button %zu, TrackBar %zu, CheckBox %zu bytes\n", sizeof(Control),
                sizeof(Button), sizeof(TrackBar), sizeof(CheckBox));
    return 0;
}
