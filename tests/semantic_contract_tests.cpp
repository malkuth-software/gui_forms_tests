// Semantic role contracts (gui-study item 15, gui_forms/semantics/contracts):
// the table holds every role, and each rule has a fixture that must pass and
// one that must fail. Fixtures are snapshots built by hand, so each breaks
// exactly the rule it names; the Gallery's own pages are audited in
// semantic_gallery_tests.
#include "gui_forms/semantics/contracts/semantic_contracts.hpp"
#include "gui_forms/semantics/types/semantic_types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

// The top bit marks a virtual child's runtime ID (is_virtual_semantic_
// runtime_id); a control's own has it clear.
constexpr std::uint64_t virtual_runtime_bit = std::uint64_t{1U} << 63U;

// A control-backed node, numbered from its stable ID with the virtual bit
// clear.
SemanticNode control_node(SemanticRole role, const char* stable_id) {
    SemanticNode node{};
    node.role = role;
    node.stable_id = stable_id;
    node.runtime_id = virtual_semantic_runtime_id(stable_id) & ~virtual_runtime_bit;
    node.bounds = Rect{0.0, 0.0, 40.0, 20.0};
    return node;
}

// A virtual child, numbered as the window numbers one.
SemanticNode virtual_node(SemanticRole role, const char* stable_id) {
    SemanticNode node{};
    node.role = role;
    node.stable_id = stable_id;
    node.runtime_id = virtual_semantic_runtime_id(stable_id);
    node.bounds = Rect{0.0, 0.0, 40.0, 20.0};
    return node;
}

SemanticNode with_child(SemanticNode parent, SemanticNode child) {
    parent.children.push_back(std::move(child));
    return parent;
}

SemanticSnapshot snapshot_of(std::vector<SemanticNode> roots) {
    SemanticSnapshot snapshot{};
    snapshot.roots = std::move(roots);
    snapshot.node_count = 0U;
    return snapshot;
}

std::vector<SemanticContractFinding> audit(const SemanticSnapshot& snapshot) {
    std::vector<SemanticContractFinding> findings{};
    audit_semantic_contracts(snapshot, findings);
    return findings;
}

std::string listed(const std::vector<SemanticContractFinding>& findings) {
    std::string text{};
    for (const SemanticContractFinding& finding : findings) {
        text += "\n  " + semantic_contract_finding_text(finding);
    }
    return text;
}

void require_passes(const char* fixture, const SemanticSnapshot& snapshot) {
    const std::vector<SemanticContractFinding> findings = audit(snapshot);
    require(findings.empty(), std::string(fixture) + " must pass:" + listed(findings));
}

// Fails with `rule` on the node `stable_id`, and with nothing else.
void require_fails(const char* fixture, const SemanticSnapshot& snapshot, std::string_view rule,
                   std::string_view stable_id) {
    const std::vector<SemanticContractFinding> findings = audit(snapshot);
    bool found = false;
    for (const SemanticContractFinding& finding : findings) {
        require(finding.rule == rule, std::string(fixture) + " breaks only " + std::string(rule) + ":" +
                                          listed(findings));
        found = found || finding.stable_id == stable_id;
    }
    require(found, std::string(fixture) + " must fail " + std::string(rule) + " on " + std::string(stable_id) + ":" +
                       listed(findings));
}

void test_table_holds_every_role() {
    const std::span<const SemanticRoleContract> contracts = semantic_role_contracts();
    require(contracts.size() == semantic_role_count, "one contract per role");
    for (std::size_t index = 0U; index < contracts.size(); ++index) {
        require(static_cast<std::size_t>(contracts[index].role) == index && contracts[index].check != nullptr &&
                    !contracts[index].rules.empty(),
                "contract " + std::to_string(index) + " is its role's, with a check and its rules");
    }
    // A table without a role's contract fails that role's nodes as "no
    // contract", and nothing passes unchecked.
    std::vector<SemanticRoleContract> partial(contracts.begin(), contracts.end());
    partial.erase(partial.begin() + static_cast<std::ptrdiff_t>(SemanticRole::button));
    const SemanticSnapshot one_button = snapshot_of({control_node(SemanticRole::button, "fixture.button")});
    std::vector<SemanticContractFinding> findings{};
    audit_semantic_contracts(one_button, partial, findings);
    require(findings.size() == 1U && findings.front().rule == "no_contract" &&
                findings.front().stable_id == "fixture.button",
            "a role without a contract fails as no contract");
    audit_semantic_contracts(one_button, contracts, findings);
    require(findings.empty(), "the full table passes the same node");
}

SemanticNode selectable_tab(const char* stable_id) {
    SemanticNode tab = virtual_node(SemanticRole::tab, stable_id);
    tab.actions.push_back(SemanticAction::select);
    return tab;
}

void test_tabs() {
    require_passes("a selectable tab in a tab list",
                   snapshot_of({with_child(control_node(SemanticRole::tab_group, "tabs"), selectable_tab("tabs.one"))}));
    require_fails("a tab without select",
                  snapshot_of({with_child(control_node(SemanticRole::tab_group, "tabs"),
                                          virtual_node(SemanticRole::tab, "tabs.bare"))}),
                  "tab.selectable", "tabs.bare");
    require_fails("a tab outside a tab list",
                  snapshot_of({with_child(control_node(SemanticRole::group, "loose"), selectable_tab("loose.tab"))}),
                  "tab.in_tab_list", "loose.tab");

    SemanticNode controlling = selectable_tab("tabs.two");
    controlling.controlled_panel = "page";
    SemanticNode panel = control_node(SemanticRole::tab_panel, "page");
    require_passes("a tab controlling a tab panel",
                   snapshot_of({with_child(control_node(SemanticRole::tab_group, "tabs"), controlling), panel}));
    SemanticNode pane = control_node(SemanticRole::pane, "page");
    require_fails("a tab controlling a pane",
                  snapshot_of({with_child(control_node(SemanticRole::tab_group, "tabs"), controlling), pane}),
                  "tab.controls_tab_panel", "tabs.two");
    require_passes("a tab whose panel is not in the snapshot",
                   snapshot_of({with_child(control_node(SemanticRole::tab_group, "tabs"), controlling)}));
}

SemanticNode table_of(std::size_t rows, std::size_t columns) {
    SemanticNode table = control_node(SemanticRole::table, "grid");
    table.row_count = stxlib::Optional<std::size_t>::of(rows);
    table.column_count = stxlib::Optional<std::size_t>::of(columns);
    return table;
}

SemanticNode cell_at(const char* stable_id, std::size_t row, std::size_t column) {
    SemanticNode cell = virtual_node(SemanticRole::cell, stable_id);
    cell.row_index = stxlib::Optional<std::size_t>::of(row);
    cell.column_index = stxlib::Optional<std::size_t>::of(column);
    return cell;
}

void test_table_parts() {
    const std::array<SemanticRole, 4> parts{SemanticRole::row, SemanticRole::cell, SemanticRole::column_header,
                                            SemanticRole::row_header};
    for (const SemanticRole role : parts) {
        require_passes("a table part in a table",
                       snapshot_of({with_child(table_of(3U, 3U), virtual_node(role, "grid.part"))}));
        require_passes("a table part in a tree grid",
                       snapshot_of({with_child(control_node(SemanticRole::tree_grid, "tree-grid"),
                                               virtual_node(role, "tree-grid.part"))}));
        require_fails("a table part in a list",
                      snapshot_of({with_child(control_node(SemanticRole::list, "list"), virtual_node(role, "list.part"))}),
                      "table_part.in_table", "list.part");
    }
    require_passes("a cell within the counts",
                   snapshot_of({with_child(table_of(3U, 3U), cell_at("grid.cell", 3U, 2U))}));
    require_fails("a cell beyond the column count",
                  snapshot_of({with_child(table_of(3U, 3U), cell_at("grid.cell", 1U, 5U))}),
                  "table_part.index_in_count", "grid.cell");
    require_fails("a cell beyond the row count",
                  snapshot_of({with_child(table_of(3U, 3U), cell_at("grid.cell", 4U, 1U))}),
                  "table_part.index_in_count", "grid.cell");
    require_fails("a cell at index zero", snapshot_of({with_child(table_of(3U, 3U), cell_at("grid.cell", 0U, 1U))}),
                  "table_part.index_in_count", "grid.cell");
}

void test_containment() {
    require_passes("a menu item in a menu",
                   snapshot_of({with_child(control_node(SemanticRole::menu, "menu"),
                                           virtual_node(SemanticRole::menu_item, "menu.open"))}));
    require_passes("a menu item in a menu bar",
                   snapshot_of({with_child(control_node(SemanticRole::menu_bar, "bar"),
                                           virtual_node(SemanticRole::menu_item, "bar.open"))}));
    require_fails("a menu item in a toolbar",
                  snapshot_of({with_child(control_node(SemanticRole::toolbar, "strip"),
                                          virtual_node(SemanticRole::menu_item, "strip.open"))}),
                  "menu_item.in_menu", "strip.open");
    require_passes("a menu bar item in a menu bar",
                   snapshot_of({with_child(control_node(SemanticRole::menu_bar, "bar"),
                                           virtual_node(SemanticRole::menu_bar_item, "bar.file"))}));
    require_fails("a menu bar item in a menu",
                  snapshot_of({with_child(control_node(SemanticRole::menu, "menu"),
                                          virtual_node(SemanticRole::menu_bar_item, "menu.file"))}),
                  "menu_bar_item.in_menu_bar", "menu.file");
    require_passes("a radio button in a radio group",
                   snapshot_of({with_child(control_node(SemanticRole::radio_group, "choices"),
                                           control_node(SemanticRole::radio_button, "choices.one"))}));
    require_fails("a radio button in a group",
                  snapshot_of({with_child(control_node(SemanticRole::group, "box"),
                                          control_node(SemanticRole::radio_button, "box.one"))}),
                  "radio_button.in_radio_group", "box.one");
}

SemanticNode ranged(SemanticRole role, const char* stable_id, double minimum, double value, double maximum) {
    SemanticNode node = control_node(role, stable_id);
    node.minimum_value = stxlib::Optional<double>::of(minimum);
    node.numeric_value = stxlib::Optional<double>::of(value);
    node.maximum_value = stxlib::Optional<double>::of(maximum);
    return node;
}

void test_ranges() {
    const std::array<SemanticRole, 3> roles{SemanticRole::slider, SemanticRole::progress_bar, SemanticRole::meter};
    for (const SemanticRole role : roles) {
        require_passes("a value within its range", snapshot_of({ranged(role, "range", 0.0, 40.0, 100.0)}));
        require_passes("a value at its maximum", snapshot_of({ranged(role, "range", 0.0, 100.0, 100.0)}));
        require_fails("a value above its maximum", snapshot_of({ranged(role, "range", 0.0, 140.0, 100.0)}),
                      "range.value_bounds", "range");
        require_fails("a minimum at its maximum", snapshot_of({ranged(role, "range", 5.0, 5.0, 5.0)}),
                      "range.value_bounds", "range");
        SemanticNode unbounded = ranged(role, "range", 0.0, 1.0, 2.0);
        unbounded.maximum_value = stxlib::Optional<double>::none();
        require_fails("a range without a maximum", snapshot_of({unbounded}), "range.value_bounds", "range");
    }
    SemanticNode marquee = control_node(SemanticRole::progress_bar, "marquee");
    marquee.states = SemanticState::busy;
    require_passes("a busy progress bar without a value", snapshot_of({marquee}));
    SemanticNode idle_slider = control_node(SemanticRole::slider, "idle");
    idle_slider.states = SemanticState::busy;
    require_fails("a busy slider still needs its range", snapshot_of({idle_slider}), "range.value_bounds", "idle");
}

SemanticNode positioned(const char* stable_id, stxlib::Optional<std::size_t> position,
                        stxlib::Optional<std::size_t> size) {
    SemanticNode node = virtual_node(SemanticRole::list_item, stable_id);
    node.position_in_set = position;
    node.set_size = size;
    return node;
}

void test_every_node_rules() {
    using Count = stxlib::Optional<std::size_t>;
    require_passes("a position within its set",
                   snapshot_of({with_child(control_node(SemanticRole::list, "list"),
                                           positioned("list.two", Count::of(2U), Count::of(3U)))}));
    require_fails("a position without a set size",
                  snapshot_of({with_child(control_node(SemanticRole::list, "list"),
                                          positioned("list.two", Count::of(2U), Count::none()))}),
                  "set.position", "list.two");
    require_fails("a position past its set",
                  snapshot_of({with_child(control_node(SemanticRole::list, "list"),
                                          positioned("list.four", Count::of(4U), Count::of(3U)))}),
                  "set.position", "list.four");
    require_fails("a position at zero",
                  snapshot_of({with_child(control_node(SemanticRole::list, "list"),
                                          positioned("list.zero", Count::of(0U), Count::of(3U)))}),
                  "set.position", "list.zero");

    require_fails("two controls with one stable ID",
                  snapshot_of({control_node(SemanticRole::button, "twice"), control_node(SemanticRole::button, "twice")}),
                  "stable_id.unique", "twice");
    SemanticNode first_list = with_child(control_node(SemanticRole::list, "first"),
                                         virtual_node(SemanticRole::list_item, "item"));
    SemanticNode second_list = with_child(control_node(SemanticRole::list, "second"),
                                          virtual_node(SemanticRole::list_item, "item"));
    require_passes("one virtual ID under two owners", snapshot_of({first_list, second_list}));
    SemanticNode doubled = with_child(control_node(SemanticRole::list, "doubled"),
                                      virtual_node(SemanticRole::list_item, "item"));
    doubled.children.push_back(virtual_node(SemanticRole::list_item, "item"));
    require_fails("one virtual ID twice under one owner", snapshot_of({doubled}), "stable_id.unique", "item");
}

} // namespace

int main() {
    try {
        test_table_holds_every_role();
        test_tabs();
        test_table_parts();
        test_containment();
        test_ranges();
        test_every_node_rules();
        std::cout << "gui_forms_semantic_contract_tests: all tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "gui_forms_semantic_contract_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
