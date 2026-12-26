// The class of a control echoing an unconstrained proposal: asked for its
// preferred size with nothing proposed (get_preferred_size({0, 0}), which
// GUI.Forms turns into practical_unbounded_extent on each side), every stock
// control reports a finite natural size, never the 1e9 it was offered. A
// Ribbon and a ToolStripPanel echoed it, and a scroll container then took a
// 1e9-wide child into its extent (b20: the Gallery ribbon at -9.99999e+08).
//
// The surfaces that fill their host by design (a layer over the window, a
// page area, a property grid) take what they are given and have no natural
// size; they are listed with their reason and skipped. A control outside the
// list that reports the proposal fails here.
//
// Its other side: a strip that overflows (PageStrip, ToolStrip, and a
// PageView through its strip) has a
// natural size of all its items but a min-content size of its overflow
// chrome, so a container that sizes a track from content (a grid's 1fr
// column takes at least its item's min-content) still lets it overflow. A
// strip answering its natural size as min-content grew its column to fit
// every tab (b33: the Gallery's tab strip stopped overflowing).
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/binding/value/binding_value.hpp"
#include "gui_forms/controls/flex_panel.hpp"
#include "gui_forms/controls/grid_panel.hpp"
#include "gui_forms/controls/page_strip.hpp"
#include "gui_forms/controls/page_view.hpp"
#include "gui_forms/controls/stock_specimens.hpp"
#include "gui_forms/controls/tool_strip.hpp"
#include "gui_forms/pages/page_set/page_set.hpp"
#include "gui_forms/pages/types/page_set_types.hpp"
#include "gui_forms/layout/types/layout_types.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/stock_control_fixture.hpp"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;
using gui_forms::test_support::StockControlEntry;
using gui_forms::test_support::StockControlFixture;

struct FillsItsHost final {
    std::string_view manifest_id;
    std::string_view reason;
};

// The stock controls whose measure returns the proposal by design.
constexpr FillsItsHost fills_its_host[] = {
    {"backstage_view", "covers the window it opens in"},
    {"dock_site", "the workspace area between the docked panels"},
    {"modal_layer", "a layer over the whole window"},
    {"page_view", "the page area of its host"},
    {"anchored_overlay_layer", "a layer over the whole window"},
    {"property_grid", "a grid that takes its host's area"},
    {"property_list", "takes its host's width; its height is its rows'"},
    {"ribbon_application_menu", "covers the window it opens in"},
    {"ribbon_group_overlay", "an overlay sized by the Ribbon that opens it"},
    {"responsive_track_panel", "takes the cross extent it is offered"},
};

bool fills_host(std::string_view manifest_id) {
    for (const FillsItsHost& entry : fills_its_host) {
        if (entry.manifest_id == manifest_id) return true;
    }
    return false;
}

void test_every_stock_control_has_a_natural_size() {
    StockControlFixture fixture = gui_forms::test_support::make_stock_control_fixture();
    Window window(fixture.root, gui_forms::test_support::stock_control_fixture_size);
    window.perform_layout();
    std::size_t measured = 0U;
    std::string failures;
    for (const StockControlEntry& entry : fixture.controls) {
        if (fills_host(entry.manifest_id)) continue;
        const Size preferred = (*entry.control).get_preferred_size({0.0, 0.0});
        ++measured;
        if (!(preferred.width < practical_unbounded_extent) || !(preferred.height < practical_unbounded_extent)) {
            failures += ' ' + entry.stable_id + " (" + std::to_string(preferred.width) + " x " +
                        std::to_string(preferred.height) + ')';
        }
    }
    if (!failures.empty()) {
        throw std::runtime_error("stock controls report the unconstrained proposal as their size:" + failures);
    }
    if (measured == 0U) throw std::runtime_error("the stock fixture placed no control");
}

// A grid, 400 wide in its window, of a 1fr column and a fixed 120 one,
// the strip in the first: the column is 280 wide however long the strip's
// content is.
std::shared_ptr<GridPanel> strip_grid(const std::string& id, const Control::Ptr& strip) {
    std::shared_ptr<GridPanel> grid = make_control<GridPanel>(StableId(id));
    (*grid).set_property_value("style",
                               BindingValue{std::string("grid-template-columns: 1fr 120px; grid-template-rows: 28px")});
    (*grid).add_child(strip);
    return grid;
}

void test_overflowing_strips_overflow_in_a_content_sized_track() {
    PageSet pages{};
    for (std::size_t index = 0U; index < 14U; ++index) {
        PageRecord record{};
        record.id = PageId{"page." + std::to_string(index)};
        record.title = "Section heading " + std::to_string(index);
        static_cast<void>(pages.insert(record, PagePlacement::end_of_group()));
    }
    std::shared_ptr<PageStrip> page_strip = make_control<PageStrip>(StableId("strips.page"), pages);
    std::shared_ptr<ToolStrip> tool_strip = make_control<ToolStrip>(StableId("strips.tool"));
    std::vector<ToolStripItemSpec> items;
    for (std::size_t index = 0U; index < 20U; ++index) {
        ToolStripItemSpec item{};
        item.stable_id = "strips.tool." + std::to_string(index);
        item.text = "Command " + std::to_string(index);
        item.display = ToolStripItemDisplay::text;
        items.push_back(std::move(item));
    }
    (*tool_strip).set_items(std::move(items));
    // A view holding a strip: its min-content is its strip's.
    std::shared_ptr<PageView> view = make_control<PageView>(StableId("strips.view"));
    for (std::size_t index = 0U; index < 10U; ++index) {
        PageRecord record{};
        record.id = PageId{"document." + std::to_string(index)};
        record.title = "Quarterly report " + std::to_string(index) + ".docx";
        static_cast<void>((*view).add_page(record, Control::Ptr{}));
    }
    std::shared_ptr<FlexPanel> root = make_control<FlexPanel>(StableId("strips"));
    // The window gives its root the client's 400-unit width; the grids
    // stretch across it.
    (*root).set_property_value("style", BindingValue{std::string("flex-direction: column")});
    (*root).add_child(strip_grid("strips.page.grid", page_strip));
    (*root).add_child(strip_grid("strips.tool.grid", tool_strip));
    (*root).add_child(strip_grid("strips.view.grid", view));
    Window window(root, Size{400.0, 300.0});
    window.perform_layout();
    const double column = 280.0 + 0.5;
    const Rect page_bounds = (*page_strip).committed_arranged_bounds();
    if (!(page_bounds.width <= column) || !(*page_strip).overflowing()) {
        throw std::runtime_error("a PageStrip in a 1fr column grew it to " + std::to_string(page_bounds.width) +
                                 " instead of overflowing");
    }
    const Rect tool_bounds = (*tool_strip).committed_arranged_bounds();
    if (!(tool_bounds.width <= column)) {
        throw std::runtime_error("a ToolStrip in a 1fr column grew it to " + std::to_string(tool_bounds.width) +
                                 " instead of overflowing");
    }
    const Rect view_bounds = (*view).committed_arranged_bounds();
    if (!(view_bounds.width <= column) || !(*(*view).strip()).overflowing()) {
        throw std::runtime_error("a PageView in a 1fr column grew it to " + std::to_string(view_bounds.width) +
                                 " instead of overflowing its strip");
    }
}

// A stable ID from a control type name: the StableId rule admits '-' and
// '.', not '_' ("button_base" makes "specimen.button-base").
std::string specimen_id(std::string_view control_id) {
    std::string id = "specimen.";
    for (const char letter : control_id) {
        id += letter == '_' ? '-' : letter;
    }
    return id;
}

// The largest max-content size of the shown children `control` lays out
// itself, on each axis: what its content needs at the least. A child with
// authored bounds (a Windows Forms container's, placed where its author
// put it) is skipped: such a container is the size its author gives it.
Size shown_child_extent(Control& control) {
    const LayoutConstraint most{max_content_extent(), max_content_extent()};
    Size extent{};
    for (const Control::Ptr& child : control.children()) {
        const Rect authored = (*child).requested_bounds();
        if (!(*child).visible.read() || authored.width > 0.0 || authored.height > 0.0) {
            continue;
        }
        const Size wanted = (*child).measure_for_layout(most);
        if (!(wanted.width < practical_unbounded_extent) || !(wanted.height < practical_unbounded_extent)) {
            continue;
        }
        extent.width = std::max(extent.width, wanted.width);
        extent.height = std::max(extent.height, wanted.height);
    }
    return extent;
}

// The min-content side of the class, over every control type: each stock
// specimen (stock_specimens(), one row per control type of the control
// schema, made with its sample content), laid out in a window at its row's
// size, reports a min-content width and height that are bounded (never the
// unconstrained offer) and no larger than its max-content ones. A control
// whose measure echoes its offer answered 1e9 as its min-content, and the
// track or line holding it grew without bound (a PageStrip, a PageView, the
// controls that take the area they are given).
void test_every_control_type_has_a_bounded_min_content() {
    const LayoutConstraint min_width{min_content_extent(), max_content_extent()};
    const LayoutConstraint max_width{max_content_extent(), max_content_extent()};
    const LayoutConstraint min_height{max_content_extent(), min_content_extent()};
    std::size_t measured = 0U;
    std::string failures;
    std::string collapses;
    for (const StockSpecimen& row : stock_specimens()) {
        const StockSpecimenInstance instance = make_stock_specimen(row, StableId(specimen_id(row.control_id)));
        Window window(instance.root, row.size);
        window.perform_layout();
        present_stock_specimen(row, instance, window);
        window.perform_layout();
        Control& subject = *instance.subject;
        const Size least_across = subject.measure_for_layout(min_width);
        const Size most = subject.measure_for_layout(max_width);
        const Size least_down = subject.measure_for_layout(min_height);
        ++measured;
        const bool bounded = least_across.width < practical_unbounded_extent &&
                             least_down.height < practical_unbounded_extent;
        const bool ordered = least_across.width <= most.width && least_down.height <= most.height;
        if (!bounded || !ordered) {
            failures += ' ' + std::string(row.control_id) + " (min " + std::to_string(least_across.width) + " x " +
                        std::to_string(least_down.height) + ", max " + std::to_string(most.width) + " x " +
                        std::to_string(most.height) + ')';
        }
        // Laid out at its min-content, a control whose shown children have
        // size on an axis keeps a size there: a measure answering 0 (no
        // natural size, or a filler's 0 where its items set the minimum)
        // collapsed the Gallery's ChoiceGroup items to no height (b37). The
        // surfaces that fill their host have no content minimum by design.
        if (!fills_host(row.control_id)) {
            const Size content = shown_child_extent(subject);
            const bool collapsed_across = content.width > 0.0 && !(least_across.width > 0.0);
            const bool collapsed_down = content.height > 0.0 && !(least_down.height > 0.0);
            if (collapsed_across || collapsed_down) {
                collapses += ' ' + std::string(row.control_id) + " (min " + std::to_string(least_across.width) +
                             " x " + std::to_string(least_down.height) + ", children " +
                             std::to_string(content.width) + " x " + std::to_string(content.height) + ')';
            }
        }
    }
    if (!failures.empty()) {
        throw std::runtime_error("control types report an unbounded or inverted min-content size:" + failures);
    }
    if (!collapses.empty()) {
        throw std::runtime_error("control types with sized children report no min-content size:" + collapses);
    }
    if (measured == 0U) throw std::runtime_error("the stock specimen catalogue holds no row");
}

} // namespace

int main() {
    try {
        test_every_stock_control_has_a_natural_size();
        test_overflowing_strips_overflow_in_a_content_sized_track();
        test_every_control_type_has_a_bounded_min_content();
        std::cout << "gui_forms_natural_size_tests: all tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "gui_forms_natural_size_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
