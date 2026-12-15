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
//     panel's controls; the imported ARINC 661 widgets are in the panel and
//     so covered;
//   - every panel's ARINC 661 half is its definition file imported
//     (gui_forms.a661, flow layout): the display, each of its three layers
//     and a widget in each are on the page under the half, nothing was
//     refused, and a crew press on a push button is answered as the user
//     application answers: the event line names the event and address;
//   - the build setting is honoured both ways: with GUIForms::A661
//     (gallery_has_bridge_panels) the four pages are listed and navigable;
//     without it none of them is in the page list or the navigation, no
//     ARINC 661 display exists, and the page before and after them still
//     opens (the other pages are unchanged).

#include "page_tests.hpp"
#include "support.hpp"

#include "gui_forms/binding/value/binding_value.hpp"
#include "gui_forms/controls/button_base.hpp"
#include "gui_forms/layout/viewport_fit/viewport_fit.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace gallery_pages_tests {

namespace {

// The panels, by page id and the short name their stable IDs use; their
// ARINC 661 application, and a push button of it (layer, widget).
struct BridgePanel final {
    std::string_view page;
    std::string_view name;
    std::uint16_t application;
    std::uint16_t button_layer;
    std::uint16_t button_widget;
};

constexpr std::array<BridgePanel, 4> bridge_panels{BridgePanel{"avionics-panel", "avionics", 1U, 1U, 20U},
                                                   BridgePanel{"naval-panel", "naval", 2U, 3U, 31U},
                                                   BridgePanel{"radio-panel", "radio", 3U, 1U, 14U},
                                                   BridgePanel{"engine-room-panel", "engine-room", 4U, 2U, 24U}};

// Each panel's DF has three layers; each layer's frame is widget 1.
constexpr std::uint16_t a661_layers = 3U;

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

// The text property of `control`, or empty.
std::string text_of(const Control& control) {
    const std::optional<BindingValue> value = control.property_value("text");
    const std::string* const text = value.has_value() ? std::get_if<std::string>(&*value) : nullptr;
    return text == nullptr ? std::string() : *text;
}

// The panel's ARINC 661 half: imported, addressed, answered.
void check_imported_half(Window& window, const BridgePanel& panel, const Control& root) {
    const std::string name(panel.name);
    const std::string page(panel.page);
    const std::string prefix = "a661.ua" + std::to_string(panel.application);
    const Control::Ptr half = window.find("gallery." + name + ".a661");
    const Control::Ptr display = window.find(prefix + ".display");
    const std::string imported = "the ARINC 661 half is the imported display: " + page;
    require(half != nullptr && display != nullptr && within(display, *half) && within(half, root), imported.c_str());
    const std::string refused = "the definition file was not refused: " + page;
    require(window.find("a661.refusal") == nullptr, refused.c_str());
    if (display == nullptr) return;
    for (std::uint16_t layer = 1U; layer <= a661_layers; ++layer) {
        const std::string layer_id = prefix + ".layer" + std::to_string(layer);
        const Control::Ptr found = window.find(layer_id);
        const Control::Ptr frame = window.find(layer_id + ".w1");
        const std::string addressed = "layer and its frame are addressable: " + layer_id;
        require(found != nullptr && frame != nullptr && within(found, *display) && within(frame, *found),
                addressed.c_str());
    }
    const std::string button_id = prefix + ".layer" + std::to_string(panel.button_layer) + ".w" +
                                  std::to_string(panel.button_widget);
    const Control::Ptr button = window.find(button_id);
    ButtonBase* const pressable = button != nullptr ? dynamic_cast<ButtonBase*>(button.get()) : nullptr;
    const std::string is_button = "the push button is a button: " + button_id;
    require(pressable != nullptr, is_button.c_str());
    const Control::Ptr line = window.find("gallery." + name + ".a661.event");
    const std::string has_line = "the event line is on the page: " + page;
    require(line != nullptr, has_line.c_str());
    if (pressable == nullptr || line == nullptr) return;
    static_cast<void>((*pressable).perform_click());
    const std::string shown = text_of(*line);
    const std::string answered = "a press is answered on the event line: " + page + " shows \"" + shown + "\"";
    require(shown == "A661_EVT_SELECTION " + button_id, answered.c_str());
}

std::string scale_text(const double scale) {
    return std::to_string(static_cast<int>(scale * 100.0 + 0.5)) + " %";
}

} // namespace

// The four pages' presence in the page list and the navigation, against
// the build setting.
void check_bridge_panel_setting(Window& window) {
    const std::shared_ptr<ListView> list = navigation_list(window);
    for (const std::string_view page : gallery::gallery_bridge_panel_pages) {
        const bool listed = gallery::find_gallery_page(page) != nullptr;
        const std::string row_id = std::string(gallery::navigation_id_prefix) + std::string(page);
        const bool navigable = (*list).index_of(row_id).present();
        const std::string agrees = "the page follows the build's ARINC 661 setting (" +
                                   std::string(gallery::gallery_has_bridge_panels ? "on" : "off") +
                                   "): " + std::string(page);
        require(listed == gallery::gallery_has_bridge_panels && navigable == gallery::gallery_has_bridge_panels,
                agrees.c_str());
    }
}

void test_bridge_panels() {
    std::unique_ptr<Window> owned = gallery::make_gallery();
    Window& window = *owned;
    window.resize({1280.0, 800.0});
    window.perform_layout();
    check_bridge_panel_setting(window);
    if (!gallery::gallery_has_bridge_panels) {
        // Without the panels their neighbours in the list still open.
        select_page(window, "composite-controls");
        select_page(window, "controls-inspection");
        window.perform_layout();
        require(window.find("a661.ua1.display") == nullptr && window.find("gallery.avionics.panel") == nullptr,
                "no bridge panel or ARINC 661 display without GUIForms::A661");
        return;
    }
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
        check_imported_half(window, panel, *root);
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
