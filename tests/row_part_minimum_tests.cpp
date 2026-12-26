// A list control's rows take the theme's least height (fold brief U, ruled
// (b)): `min-height` on the row part (a ListView's `cell`, a TreeListView's
// `row`), read through the cascade like any part metric, by type and by
// class. It is a floor in layout units: a row is the larger of it and its
// own, text-driven height, and the text scale grows the row only past the
// floor, never the floor itself. Without a rule, or with a smaller one, a
// row keeps its own height (one text line and its padding), so density
// changes nowhere a theme does not ask. The cases are a table: a list control that
// lays its rows out from the text line joins it with its row part's name.
// ListBox and TreeView size rows by their item_height property instead.

#include "src/core/theme_language/package/theme_manifest.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/list_view.hpp"
#include "gui_forms/controls/tree_list_view.hpp"
#include "gui_forms/resources/image_registry/image_registry.hpp"
#include "gui_forms/semantics/types/semantic_types.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"
#include "gui_forms/theme/theme/theme.hpp"
#include "gui_forms/theme/theme_compiler/theme_compiler.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;

int failures = 0;

void require(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

ThemePackage sheet_package(std::string_view sheet) {
    const std::string hash = theme_language::package_sha256_hex(theme_language::package_sha256(sheet));
    ThemePackage made{};
    made.manifest = "{\"format\": \"gui-forms-theme/1\", \"name\": \"rows\", \"version\": \"1.0.0\", "
                    "\"engine\": \">=0.3\", \"sheet\": {\"path\": \"rows.theme.css\", \"sha256\": \"" +
                    hash + "\"}}";
    made.files.push_back(ThemePackageFile{"rows.theme.css", std::string(sheet)});
    return made;
}

std::shared_ptr<const Theme> theme_from_sheet(const std::string& text) {
    ImageRegistry images{};
    const ThemeLibrary library{};
    ThemeCompileOptions options{};
    options.controls = stock_control_anatomies();
    const ThemeCompileResult result = compile_theme_package(sheet_package(text), library, images, options);
    bool clean = result.succeeded();
    for (const ThemeCompileDiagnostic& diagnostic : result.diagnostics()) {
        clean = false;
        std::cerr << "  " << diagnostic.code << " " << diagnostic.name << '\n';
    }
    require(clean, "the sheet compiles cleanly: " + text);
    return result.theme();
}

std::shared_ptr<Control> make_list_view() {
    std::shared_ptr<ListView> view = make_control<ListView>(StableId("rows"));
    (*view).set_columns({ListViewColumn{.stable_id = "name", .text = "Name", .width = 200.0}});
    std::vector<ListViewItem> items;
    for (std::size_t index = 0U; index < 3U; ++index) {
        ListViewItem item{};
        item.stable_id = "rows.item." + std::to_string(index);
        item.text = "Item " + std::to_string(index);
        items.push_back(std::move(item));
    }
    (*view).set_items(std::move(items));
    return view;
}

std::shared_ptr<Control> make_tree_list_view() {
    std::shared_ptr<TreeListView> view = make_control<TreeListView>(StableId("rows"));
    std::vector<TreeListColumn> columns;
    columns.push_back({.stable_id = "name", .text = "Name", .width = 200.0});
    (*view).set_columns(std::move(columns));
    std::vector<TreeListNode> nodes;
    for (std::size_t index = 0U; index < 3U; ++index) {
        TreeListNode node{};
        node.stable_id = "rows.node." + std::to_string(index);
        node.text = "Node " + std::to_string(index);
        nodes.push_back(std::move(node));
    }
    (*view).set_nodes(std::move(nodes));
    return view;
}

struct RowCase final {
    std::string_view name;
    std::string_view type;  // the control's selector
    std::string_view part;  // its row part
    std::shared_ptr<Control> (*make)();
};

const std::array<RowCase, 2> row_cases{{
    {.name = "ListView", .type = "list-view", .part = "cell", .make = &make_list_view},
    {.name = "TreeListView", .type = "tree-list-view", .part = "row", .make = &make_tree_list_view},
}};

// recursion-bound: the snapshot's depth (a list and its rows); 64 bytes of stack per level.
void collect_row_heights(const SemanticNode& node, std::vector<double>& heights) {
    const bool row = node.role == SemanticRole::list_item || node.role == SemanticRole::tree_item ||
                     node.role == SemanticRole::row;
    if (row && node.bounds.height > 0.0) heights.push_back(node.bounds.height);
    for (const SemanticNode& child : node.children) collect_row_heights(child, heights);
}

// The window is large enough that every row shows whole at the largest
// scale tried: a published row is clipped to the control's viewport, so a
// row past it would report a part of its height. At text scale 3 a row is
// about 60 units and the header one more row, and the 200-unit column
// widens to 600, so 320 by 240 clipped the third row (and scrolled
// sideways); 720 by 480 holds the header, three rows and the column.
const Size row_window_size{720.0, 480.0};

// The published rows' heights of a fresh `row_case` control under `sheet`,
// at `scale`, with `css_class` on the control when it is not empty.
std::vector<double> row_heights(const RowCase& row_case, const std::string& sheet, double scale,
                                std::string_view css_class) {
    std::shared_ptr<Control> control = row_case.make();
    if (!css_class.empty()) static_cast<void>((*control).add_class(std::string(css_class)));
    (*control).set_theme_override(theme_from_sheet(sheet));
    Window window(control, row_window_size);
    window.set_text_scale(scale);
    window.perform_layout();
    std::vector<double> heights;
    for (const SemanticNode& root : window.semantic_snapshot().roots) collect_row_heights(root, heights);
    return heights;
}

bool all_near(const std::vector<double>& heights, double wanted) {
    if (heights.empty()) return false;
    for (const double height : heights) {
        if (std::fabs(height - wanted) > 0.01) return false;
    }
    return true;
}

void test_rows_take_the_theme_minimum() {
    for (const RowCase& row_case : row_cases) {
        const std::string name(row_case.name);
        const std::string rule = std::string(row_case.type) + "::part(" + std::string(row_case.part) + ")";
        // A minimum below the row's own height leaves it: density stays.
        const std::vector<double> own = row_heights(row_case, rule + " { min-height: 4px; }", 1.0, {});
        require(!own.empty(), name + " publishes its rows");
        const double own_height = own.empty() ? 0.0 : own.front();
        require(own_height > 4.0 && own_height < 40.0, name + "'s own row is one text line and its padding");
        require(all_near(own, own_height), name + "'s rows are of one height");
        // A taller minimum by type, then by class, sets every row's height.
        require(all_near(row_heights(row_case, rule + " { min-height: 40px; }", 1.0, {}), 40.0),
                name + " rows take min-height on the " + std::string(row_case.part) + " part");
        require(all_near(row_heights(row_case, ".tall::part(" + std::string(row_case.part) +
                                                   ") { min-height: 40px; }",
                                     1.0, "tall"),
                         40.0),
                name + " rows take a class's min-height");
        // The minimum is a floor in layout units: at every text scale a row
        // is max(the floor, its own text-driven height at that scale). Its
        // own height must grow with the text (the scale reaches the layout),
        // and the table must reach a scale where the text passes the floor.
        double previous_own = 0.0;
        bool text_passes_floor = false;
        for (const double scale : {1.0, 1.5, 2.0, 3.0}) {
            const std::vector<double> scaled_own = row_heights(row_case, rule + " { min-height: 4px; }", scale, {});
            const double own_at_scale = scaled_own.empty() ? 0.0 : scaled_own.front();
            const std::string at = " at text scale " + std::to_string(scale);
            require(own_at_scale > previous_own, name + "'s own row grows with the text" + at);
            require(all_near(scaled_own, own_at_scale), name + "'s rows show whole and of one height" + at);
            previous_own = own_at_scale;
            text_passes_floor = text_passes_floor || own_at_scale > 40.0;
            require(all_near(row_heights(row_case, rule + " { min-height: 40px; }", scale, {}),
                             std::max(40.0, own_at_scale)),
                    name + " rows are the larger of the theme floor and their own height" + at);
        }
        require(text_passes_floor, name + "'s text passes the 40-unit floor within the scales tried");
    }
}

} // namespace

int main() {
    test_rows_take_the_theme_minimum();
    if (failures != 0) {
        std::cerr << failures << " row minimum check(s) failed\n";
        return 1;
    }
    std::cout << "row part minimum: ListView and TreeListView rows take min-height by type and class, scaled\n";
    return 0;
}
