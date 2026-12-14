// The four bridge panels (avionics-panel, naval-panel, radio-panel and
// engine-room-panel; demo/pages/<id>.form). Each test hunts a class of
// defect across all four panels, not one case:
//   - a panel's theme (the Lodestar sheet the page sets) compiles and
//     applies: a sheet the theme compiler refuses leaves the panel in the
//     Gallery's theme, unnoticed by eye in one scheme;
//   - every panel lays out at 100 % to 200 % text scale without an overflow
//     inside it: the panel reflows, and past its height only its layout
//     scrolls (an answered scroll on the panel's flex root). An overflow
//     anywhere else in the panel, a composite whose content no longer fits
//     its slot included, is a fixed size or a missing natural size in the
//     panel's controls.

#include "page_tests.hpp"
#include "support.hpp"

#include "gui_forms/layout/viewport_fit/viewport_fit.hpp"

#include <array>
#include <memory>
#include <string>
#include <string_view>

namespace gallery_pages_tests {

namespace {

// The panels, by page id and the short name their stable IDs use.
struct BridgePanel final {
    std::string_view page;
    std::string_view name;
};

constexpr std::array<BridgePanel, 4> bridge_panels{BridgePanel{"avionics-panel", "avionics"},
                                                   BridgePanel{"naval-panel", "naval"},
                                                   BridgePanel{"radio-panel", "radio"},
                                                   BridgePanel{"engine-room-panel", "engine-room"}};

constexpr std::array<double, 5> text_scales{1.0, 1.25, 1.5, 1.75, 2.0};

// Whether `control` is `ancestor` or lies below it.
bool within(const Control::Ptr& control, const Control& ancestor) {
    Control::Ptr walk = control;
    while (walk != nullptr) {
        if (walk.get() == &ancestor) return true;
        walk = (*walk).parent();
    }
    return false;
}

std::string scale_text(const double scale) {
    return std::to_string(static_cast<int>(scale * 100.0 + 0.5)) + " %";
}

} // namespace

void test_bridge_panels() {
    std::unique_ptr<Window> owned = gallery::make_gallery();
    Window& window = *owned;
    window.resize({1280.0, 800.0});
    window.perform_layout();
    for (const BridgePanel& panel : bridge_panels) {
        const std::string page(panel.page);
        const std::string name(panel.name);
        select_page(window, panel.page);
        window.perform_layout();
        const Control::Ptr root = window.find("gallery." + name + ".panel");
        const Control::Ptr layout = window.find("gallery." + name + ".layout");
        const std::string missing = "the panel and its layout are on the page: " + page;
        require(root != nullptr && layout != nullptr, missing.c_str());
        const std::string themed = "the Lodestar sheet compiles and applies to the panel: " + page;
        require(!(*root).theme_sheet_pending() && (*root).theme_override() != nullptr, themed.c_str());
        for (const double scale : text_scales) {
            window.set_text_scale(scale);
            window.perform_layout();
            const stxlib::View<OverflowRecord> records = window.overflow_records();
            for (std::size_t index = 0; index < records.count(); ++index) {
                const OverflowRecord& record = records[index];
                const Control::Ptr owner = window.overflow_owner(record);
                if (owner == nullptr || !within(owner, *root)) continue;
                const bool scroller = owner == layout && record.answer == OverflowAnswer::scroll && record.answered;
                const std::string where = "only the panel's layout overflows, and it scrolls: " + page + " at " +
                                          scale_text(scale) + ", " + std::string((*owner).stable_id().value()) +
                                          " (content " + std::to_string(record.content_extent.width) + " x " +
                                          std::to_string(record.content_extent.height) + ", viewport " +
                                          std::to_string(record.viewport_extent.width) + " x " +
                                          std::to_string(record.viewport_extent.height) + ")";
                require(scroller, where.c_str());
            }
        }
        window.set_text_scale(1.0);
        window.perform_layout();
    }
}

} // namespace gallery_pages_tests
