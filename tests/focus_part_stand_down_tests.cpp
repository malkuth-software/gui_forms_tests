// The window's focus ring replaces each control's own outer focus ring
// (gui-study item 26, coordinator rulings of 2026-12-15), whatever recipe
// it comes from, the theme's or one the program set
// (ButtonBase::set_visual_recipes); the inner cues that show which row,
// cell, tab or item has focus still draw. The class hunted is a second
// outer ring (a control type, family or override whose paint routine still
// draws its own ring beside the window's) and its converse, an inner cue
// lost with the outer ring.
//
// Every family's focus colour is an outer sentinel; the inner cue parts
// take an inner sentinel. Every stock specimen is focused by the semantic
// focus action (which shows the focus cue) and painted through a painter
// that records the colours it is given: the outer sentinel never arrives,
// and a list box's focused row draws the inner one.

#include "gui_forms/anatomy/types/anatomy_types.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/stock_specimens.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/presentation/presentation_types.hpp"
#include "gui_forms/resources/image_registry/image_registry.hpp"
#include "gui_forms/semantics/types/semantic_types.hpp"
#include "gui_forms/theme.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"
#include "gui_forms/theme/theme_compiler/theme_compiler.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace {
using namespace gui_forms;

int failures = 0;

void require(bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << "gui_forms_focus_part_stand_down_tests: " << message << '\n';
    ++failures;
}

constexpr Color sentinel = Color::rgba(254, 1, 253);
constexpr Color inner_sentinel = Color::rgba(1, 253, 254);

bool same_colour(Color colour, Color wanted) {
    const bool same = colour.red == wanted.red && colour.green == wanted.green && colour.blue == wanted.blue &&
                      colour.alpha != 0U;
    return same;
}

// Records whether the sentinel reached any drawing call.
class SentinelPainter final : public Painter {
public:
    bool saw_sentinel{};
    bool saw_inner{};

    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    void fill_rect(Rect, Color color) override { note(color); }
    void fill_rounded_rect(Rect, double, Color color) override { note(color); }
    void fill_rounded_rect_corners(Rect, PaintCornerRadii, Color color) override { note(color); }
    void stroke_rect(Rect, Color color, double) override { note(color); }
    void stroke_rounded_rect(Rect, double, Color color, double) override { note(color); }
    void stroke_rounded_rect_corners(Rect, PaintCornerRadii, Color color, double) override { note(color); }
    void fill_path(PaintPathView, Color color, PolygonFillRule) override { note(color); }
    void stroke_path(PaintPathView, const StrokeStyle& style) override { note(style.color); }
    void draw_line(Point, Point, Color color, double) override { note(color); }
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    void draw_image(ImageId, Rect, double) override {}

private:
    void note(Color color) {
        if (same_colour(color, sentinel)) {
            saw_sentinel = true;
        }
        if (same_colour(color, inner_sentinel)) {
            saw_inner = true;
        }
    }
};

constexpr std::array<std::string_view, 17> families{
    "window", "panel", "card", "button", "accent-button", "command-button", "choice", "editor", "menu-item",
    "selection", "progress", "tool-tip", "link", "visited-link", "notice", "badge", "popup"};

// The inner cue parts (keyed focus parts other than `focus`).
constexpr std::array<std::string_view, 13> inner_cues{
    "row-focus",     "cell-focus",         "column-focus",        "tab-focus",     "item-focus",
    "menu-focus",    "day-focus",          "segment-focus",       "token-focus",   "entry-focus",
    "command-focus", "group-button-focus", "group-launcher-focus"};

std::string sentinel_sheet() {
    std::string sheet{};
    for (const std::string_view family : families) {
        sheet += ":family(";
        sheet += family;
        sheet += ") { outline-color: #fe01fd; }\n";
        // One rule each: a part no anatomy declares leaves out only its
        // own rule.
        for (const std::string_view cue : inner_cues) {
            sheet += ":family(";
            sheet += family;
            sheet += ")::part(";
            sheet += cue;
            sheet += ") { outline-color: #01fdfe; }\n";
        }
    }
    return sheet;
}

void press(Window& window, std::uint32_t key) {
    KeyEvent down{};
    down.action = KeyAction::down;
    down.physical_key = key;
    static_cast<void>(window.dispatch_key(down));
    KeyEvent up = down;
    up.action = KeyAction::up;
    static_cast<void>(window.dispatch_key(up));
}

void settle(Window& window) {
    window.set_active(true);
    PresentationSettings settings = window.presentation_settings();
    settings.reduced_motion = true;
    settings.ambient_motion = false;
    window.set_presentation_settings(settings);
    window.perform_layout();
}

// Every stock control type, focused with its cue showing, under a theme
// whose every family's focus colour is the sentinel.
void test_no_stock_control_draws_a_focus_part() {
    ImageRegistry images{};
    const ThemeLibrary library{};
    ThemeCompileOptions options{};
    options.controls = stock_control_anatomies();
    const ThemeCompileResult compiled =
        compile_theme_package(theme_sheet_package(sentinel_sheet(), "focus-sentinel"), library, images, options);
    require(compiled.succeeded(), "the sentinel sheet compiles");
    if (!compiled.succeeded()) return;
    bool list_box_seen = false;
    for (const StockSpecimen& row : stock_specimens()) {
        const std::string name(row.control_id);
        // Anatomy ids join words with '_', which stable IDs refuse.
        std::string id_segment = name;
        std::replace(id_segment.begin(), id_segment.end(), '_', '-');
        try {
            const StockSpecimenInstance instance = make_stock_specimen(row, StableId("specimen." + id_segment));
            Window window(instance.root, row.size);
            window.set_theme(compiled.theme());
            settle(window);
            present_stock_specimen(row, instance, window);
            const bool focused =
                window.perform_semantic_action((*instance.subject).stable_id().value(), SemanticAction::focus);
            if (!focused || !window.focus_cue_visible()) {
                continue;
            }
            // A list box's first row takes the focused-item cue.
            const bool list_box = name == "list_box";
            if (list_box) {
                press(window, PhysicalKey::down);
            }
            window.perform_layout();
            SentinelPainter painter{};
            static_cast<void>(window.paint(painter));
            require(!painter.saw_sentinel, name + ": a focused control draws no outer focus ring of its own");
            if (list_box) {
                list_box_seen = true;
                require(painter.saw_inner, name + ": the focused row's inner cue still draws");
            }
        } catch (const std::exception& refused) {
            require(false, name + ": the specimen is made and focused: " + refused.what());
        }
    }
    require(list_box_seen, "the list box specimen is focused and painted");
}

// A program's own recipes (ButtonBase::set_visual_recipes) whose focus
// colour is the sentinel: the window's ring stands in their place too.
void test_no_overridden_recipe_draws_a_focus_part() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("override.root"));
    const std::shared_ptr<Button> first = make_control<Button>(StableId("override.first"), "First");
    const std::shared_ptr<Button> second = make_control<Button>(StableId("override.second"), "Second");
    (*first).set_requested_bounds({8.0, 8.0, 100.0, 30.0});
    (*second).set_requested_bounds({8.0, 48.0, 100.0, 30.0});
    (*root).add_child(first);
    (*root).add_child(second);
    ControlStateRecipes recipes{};
    for (ControlVisualRecipe& recipe : recipes.values) {
        recipe.focus_ring = sentinel;
        recipe.focus_width = 2.0;
    }
    (*second).set_visual_recipes(recipes);
    Window window(root, Size{120.0, 90.0});
    settle(window);
    require(window.perform_semantic_action("override.second", SemanticAction::focus) && window.focus_cue_visible(),
            "the overridden key takes focus with its cue showing");
    window.perform_layout();
    SentinelPainter painter{};
    static_cast<void>(window.paint(painter));
    require(!painter.saw_sentinel, "a key with the program's own recipes draws no focus part of its own");
}

} // namespace

int main() {
    test_no_stock_control_draws_a_focus_part();
    test_no_overridden_recipe_draws_a_focus_part();
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "focus part stand-down tests passed\n";
    return 0;
}
