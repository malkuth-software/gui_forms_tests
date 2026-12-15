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
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/layout/types/layout_types.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/stock_control_fixture.hpp"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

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

} // namespace

int main() {
    try {
        test_every_stock_control_has_a_natural_size();
        std::cout << "gui_forms_natural_size_tests: all tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "gui_forms_natural_size_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
