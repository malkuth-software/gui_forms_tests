// The layout audit and hairline ownership (gui-study items 23 and 24).
// Each test hunts a class:
// - over random tilings of line-bordered panels inside a line-bordered
//   panel (touching, overlapping by the keyline, flush with the parent or
//   apart), every shared edge is drawn by exactly one of its two regions,
//   every unshared edge by its own, and the audit finds no doubled line;
// - every finding kind has a fixture that fails as expected, naming the
//   two controls and the owner that sets the value, and the clean form of
//   each fixture has no finding.

#include "gui_forms/basic_controls.hpp"
#include "gui_forms/container_controls.hpp"
#include "gui_forms/controls/flex_panel.hpp"
#include "gui_forms/controls/grid_panel.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/layout_audit.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/window.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace gui_forms;

namespace {

int failures = 0;

void require(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

class Draw final {
public:
    explicit Draw(std::uint32_t seed) : state_(seed) {}
    std::uint32_t below(std::uint32_t bound) {
        state_ = state_ * 1664525U + 1013904223U;
        return (state_ >> 8U) % bound;
    }

private:
    std::uint32_t state_{};
};

constexpr std::array<BoundarySide, 4U> sides{
    {BoundarySide::top, BoundarySide::bottom, BoundarySide::left, BoundarySide::right}};

BoundarySide facing(BoundarySide side) {
    switch (side) {
    case BoundarySide::top: return BoundarySide::bottom;
    case BoundarySide::bottom: return BoundarySide::top;
    case BoundarySide::left: return BoundarySide::right;
    case BoundarySide::right: return BoundarySide::left;
    }
    return side;
}

// Whether `other` touches `mine`'s `side` (the audit's rule, restated).
bool touching(const Rect& mine, const Rect& other, BoundarySide side) {
    double gap = 0.0;
    double along = 0.0;
    switch (side) {
    case BoundarySide::top: gap = mine.y - (other.y + other.height); break;
    case BoundarySide::bottom: gap = other.y - (mine.y + mine.height); break;
    case BoundarySide::left: gap = mine.x - (other.x + other.width); break;
    case BoundarySide::right: gap = other.x - (mine.x + mine.width); break;
    }
    if (side == BoundarySide::left || side == BoundarySide::right) {
        along = std::min(mine.y + mine.height, other.y + other.height) - std::max(mine.y, other.y);
    } else {
        along = std::min(mine.x + mine.width, other.x + other.width) - std::max(mine.x, other.x);
    }
    return gap <= 0.01 && gap >= -1.01 && along > 1.01;
}

bool on_edge(const Rect& mine, Size parent, BoundarySide side) {
    switch (side) {
    case BoundarySide::top: return mine.y <= 1.01;
    case BoundarySide::bottom: return mine.y + mine.height >= parent.height - 1.01;
    case BoundarySide::left: return mine.x <= 1.01;
    case BoundarySide::right: return mine.x + mine.width >= parent.width - 1.01;
    }
    return false;
}

std::shared_ptr<Panel> bordered(const std::string& id) {
    std::shared_ptr<Panel> panel = make_control<Panel>(StableId(id));
    (*panel).border_style = BorderStyle::line;
    (*panel).auto_scroll = false;
    (*panel).padding = {0.0, 0.0, 0.0, 0.0};
    (*panel).margin = {0.0, 0.0, 0.0, 0.0};
    return panel;
}

void test_hairlines_over_random_tilings() {
    Draw draw(24U);
    for (std::uint32_t round = 0U; round < 60U; ++round) {
        const std::string base = "tile" + std::to_string(round);
        std::shared_ptr<Panel> root = bordered(base);
        const std::uint32_t columns = 1U + draw.below(4U);
        const std::uint32_t rows = 1U + draw.below(3U);
        const double cell_width = 40.0 + static_cast<double>(draw.below(30U));
        const double cell_height = 20.0 + static_cast<double>(draw.below(20U));
        // The offset of the tiling from the parent's edge, and the step
        // between cells beyond the cell: touching (0), overlapping by the
        // keyline (-1) or apart (2 or more).
        const std::array<double, 4U> offsets{{0.0, 1.0, 4.0, 12.0}};
        const std::array<double, 4U> steps{{0.0, -1.0, 0.0, 6.0}};
        const double offset = offsets[draw.below(4U)];
        const double step = steps[draw.below(4U)];
        std::vector<std::shared_ptr<Panel>> tiles{};
        for (std::uint32_t row = 0U; row < rows; ++row) {
            for (std::uint32_t column = 0U; column < columns; ++column) {
                std::shared_ptr<Panel> tile =
                    bordered(base + ".t" + std::to_string(row) + "." + std::to_string(column));
                (*tile).set_requested_bounds({offset + static_cast<double>(column) * (cell_width + step),
                                              offset + static_cast<double>(row) * (cell_height + step), cell_width,
                                              cell_height});
                (*root).add_child(tile);
                tiles.push_back(tile);
            }
        }
        const double width = offset * 2.0 + static_cast<double>(columns) * (cell_width + step) - step;
        const double height = offset * 2.0 + static_cast<double>(rows) * (cell_height + step) - step;
        Window window(root, Size{width, height});
        window.perform_layout();
        const Size parent{width, height};
        for (std::size_t index = 0U; index < tiles.size(); ++index) {
            const Panel& tile = *tiles[index];
            const Rect mine = tile.committed_arranged_bounds();
            for (const BoundarySide side : sides) {
                const std::string where = base + " tile " + std::to_string(index) + " side " +
                                          std::to_string(static_cast<int>(side));
                if (on_edge(mine, parent, side)) {
                    require(!tile.draws_boundary_line(side) && (*root).draws_boundary_line(side),
                            where + ": on the parent's line, the parent draws it once");
                    continue;
                }
                std::size_t partners = 0U;
                for (std::size_t other = 0U; other < tiles.size(); ++other) {
                    if (other == index ||
                        !touching(mine, (*tiles[other]).committed_arranged_bounds(), side)) {
                        continue;
                    }
                    ++partners;
                    const int drawn = (tile.draws_boundary_line(side) ? 1 : 0) +
                                      ((*tiles[other]).draws_boundary_line(facing(side)) ? 1 : 0);
                    require(drawn == 1, where + ": a shared edge is drawn once, not " + std::to_string(drawn));
                    require(!tile.draws_boundary_line(side) == (other < index),
                            where + ": the earlier sibling draws the shared line");
                }
                if (partners == 0U) {
                    require(tile.draws_boundary_line(side), where + ": an unshared edge is drawn by its own region");
                }
            }
        }
        LayoutAuditOptions options{};
        options.scale = window.scale();
        for (const LayoutFinding& finding : audit_layout(*root, options)) {
            require(finding.kind != LayoutFindingKind::line_doubled,
                    base + ": no doubled line: " + describe_layout_finding(finding));
        }
    }
}

// A control that draws its boundary lines without asking who owns them.
class RogueFrame final : public Control {
public:
    explicit RogueFrame(StableId stable_id) : Control(std::move(stable_id)) {}
    [[nodiscard]] bool claims_boundary_line(BoundarySide) const noexcept override { return true; }
    [[nodiscard]] bool draws_boundary_line(BoundarySide) const noexcept override { return true; }
};

bool has(const std::vector<LayoutFinding>& findings, LayoutFindingKind kind, const std::string& first,
         const std::string& second, const std::string& owner) {
    for (const LayoutFinding& finding : findings) {
        if (finding.kind == kind && finding.first == first && finding.second == second && finding.owner == owner) {
            return true;
        }
    }
    return false;
}

std::size_t count_of(const std::vector<LayoutFinding>& findings, LayoutFindingKind kind) {
    std::size_t count = 0U;
    for (const LayoutFinding& finding : findings) {
        if (finding.kind == kind) {
            ++count;
        }
    }
    return count;
}

std::string listed(const std::vector<LayoutFinding>& findings) {
    std::string text{};
    for (const LayoutFinding& finding : findings) {
        text += "\n  " + describe_layout_finding(finding);
    }
    return text;
}

void test_doubled_line() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("lines"));
    (*root).auto_scroll = false;
    std::shared_ptr<Panel> panel = bordered("lines.panel");
    (*panel).set_requested_bounds({10.0, 10.0, 60.0, 30.0});
    std::shared_ptr<RogueFrame> rogue = make_control<RogueFrame>(StableId("lines.rogue"));
    (*rogue).set_requested_bounds({70.0, 10.0, 60.0, 30.0});
    (*root).add_child(panel);
    (*root).add_child(rogue);
    Window window(root, Size{200.0, 80.0});
    window.perform_layout();
    const std::vector<LayoutFinding> findings = audit_layout(*root);
    require(has(findings, LayoutFindingKind::line_doubled, "lines.panel", "lines.rogue", "lines.panel"),
            "a region that draws a shared line its earlier neighbour owns is a doubled line, owned by the "
            "neighbour:" + listed(findings));
    static_cast<void>((*root).remove_child((*rogue).runtime_id()));
    std::shared_ptr<Panel> neighbour = bordered("lines.neighbour");
    (*neighbour).set_requested_bounds({70.0, 10.0, 60.0, 30.0});
    (*root).add_child(neighbour);
    window.perform_layout();
    require(count_of(audit_layout(*root), LayoutFindingKind::line_doubled) == 0U,
            "two bordered panels side by side draw their shared line once");
}

void test_misaligned_edges() {
    std::shared_ptr<FlexPanel> column = make_control<FlexPanel>(StableId("edges"));
    (*column).set_property_value("style", BindingValue{std::string("flex-direction: column; row-gap: 4px")});
    (*column).padding = {0.0, 0.0, 0.0, 0.0};
    std::vector<std::shared_ptr<Label>> items{};
    for (int index = 0; index < 3; ++index) {
        std::shared_ptr<Label> item = make_control<Label>(StableId("edges.l" + std::to_string(index)), "Item");
        (*item).margin = {0.0, 0.0, 0.0, 0.0};
        (*column).add_child(item);
        items.push_back(item);
    }
    Window window(column, Size{300.0, 200.0});
    window.perform_layout();
    require(count_of(audit_layout(*column), LayoutFindingKind::edge_misaligned) == 0U,
            "a column of unmarginned items shares its start edge");
    (*items[2]).margin = {3.0, 0.0, 0.0, 0.0};
    window.perform_layout();
    const std::vector<LayoutFinding> findings = audit_layout(*column);
    require(has(findings, LayoutFindingKind::edge_misaligned, "edges.l0", "edges.l2", "edges.l2"),
            "an item whose margin moves its start edge is reported, owned by the item:" + listed(findings));

    std::shared_ptr<GridPanel> fields = make_control<GridPanel>(StableId("pairs"));
    (*fields).set_property_value("style", BindingValue{std::string("grid-template-columns: auto 1fr")});
    (*fields).padding = {0.0, 0.0, 0.0, 0.0};
    std::vector<std::shared_ptr<Label>> leads{};
    for (int index = 0; index < 3; ++index) {
        const std::string id = "pairs.f" + std::to_string(index);
        std::shared_ptr<Label> lead = make_control<Label>(StableId(id + ".caption"), "Caption");
        std::shared_ptr<TextBox> subject = make_control<TextBox>(StableId(id));
        (*lead).margin = {0.0, 0.0, 0.0, 0.0};
        (*subject).margin = {0.0, 0.0, 0.0, 0.0};
        (*fields).add_child(lead);
        (*fields).add_child(subject);
        (*fields).pair_children(lead, subject);
        leads.push_back(lead);
    }
    Window grid_window(fields, Size{400.0, 200.0});
    grid_window.perform_layout();
    require(count_of(audit_layout(*fields), LayoutFindingKind::edge_misaligned) == 0U,
            "pairs in one grid share their lead and subject edges");
    (*leads[1]).margin = {4.0, 0.0, 0.0, 0.0};
    grid_window.perform_layout();
    const std::vector<LayoutFinding> paired = audit_layout(*fields);
    require(has(paired, LayoutFindingKind::edge_misaligned, "pairs.f0.caption", "pairs.f1.caption",
                "pairs.f1.caption"),
            "a lead pushed off the lead column's edge by its margin is reported:" + listed(paired));
}

void test_mismatched_gap() {
    std::shared_ptr<FlexPanel> row = make_control<FlexPanel>(StableId("gaps"));
    (*row).set_property_value("style", BindingValue{std::string("flex-direction: row; column-gap: related")});
    (*row).padding = {0.0, 0.0, 0.0, 0.0};
    std::vector<std::shared_ptr<Button>> buttons{};
    for (int index = 0; index < 3; ++index) {
        std::shared_ptr<Button> button = make_control<Button>(StableId("gaps.b" + std::to_string(index)), "OK");
        (*button).margin = {0.0, 0.0, 0.0, 0.0};
        (*row).add_child(button);
        buttons.push_back(button);
    }
    Window window(row, Size{400.0, 60.0});
    window.perform_layout();
    require(count_of(audit_layout(*row), LayoutFindingKind::gap_mismatched) == 0U,
            "one gap declaration between unmarginned items resolves to one spacing");
    (*buttons[1]).margin = {0.0, 0.0, 6.0, 0.0};
    window.perform_layout();
    const std::vector<LayoutFinding> findings = audit_layout(*row);
    require(has(findings, LayoutFindingKind::gap_mismatched, "gaps.b1", "gaps.b2", "gaps.b1"),
            "a margin that widens one gap is reported, owned by the item:" + listed(findings));
}

void test_doubled_inset() {
    std::shared_ptr<Panel> outer = make_control<Panel>(StableId("insets"));
    (*outer).auto_scroll = false;
    (*outer).padding = {8.0, 8.0, 8.0, 8.0};
    std::shared_ptr<Panel> inner = make_control<Panel>(StableId("insets.inner"));
    (*inner).auto_scroll = false;
    (*inner).padding = {8.0, 8.0, 8.0, 8.0};
    (*inner).margin = {0.0, 0.0, 0.0, 0.0};
    (*inner).set_requested_bounds({8.0, 8.0, 100.0, 60.0});
    std::shared_ptr<Label> content = make_control<Label>(StableId("insets.inner.text"), "Text");
    (*inner).add_child(content);
    (*outer).add_child(inner);
    Window window(outer, Size{300.0, 200.0});
    window.perform_layout();
    const std::vector<LayoutFinding> findings = audit_layout(*outer);
    require(has(findings, LayoutFindingKind::inset_doubled, "insets", "insets.inner", "insets.inner"),
            "a padded container on a padded container's content edge is a doubled inset:" + listed(findings));
    (*inner).padding = {0.0, 0.0, 0.0, 0.0};
    window.perform_layout();
    require(count_of(audit_layout(*outer), LayoutFindingKind::inset_doubled) == 0U,
            "inside before outside: an unpadded inner container adds no inset");
}

} // namespace

int main() {
    try {
        test_hairlines_over_random_tilings();
        test_doubled_line();
        test_misaligned_edges();
        test_mismatched_gap();
        test_doubled_inset();
    } catch (const std::exception& failure) {
        std::cerr << "FAIL: " << failure.what() << '\n';
        return 1;
    }
    if (failures != 0) {
        std::cerr << failures << " layout audit checks failed\n";
        return 1;
    }
    std::cout << "layout audit tests passed\n";
    return 0;
}
