// Interaction states from one rule (gui-study item 27): hover, focus,
// pressed and dragged are a layer of a part's content colour over its
// ground at the table's strength, and disabled lowers the content and the
// ground by the table's shares. A slot a state-naming rule sets is used as
// set. The class hunted is a state colour that drifts from the rule: a
// family whose state record skips the derivation, a state the derivation
// misses, a set slot overwritten by it, or a surface tinted by a hover.
// Every family and every surface state of a sheet that writes each
// family's colours at rest only is checked against arithmetic done here,
// independently of the engine's.

#include "gui_forms/resources/image_registry/image_registry.hpp"
#include "gui_forms/theme.hpp"
#include "gui_forms/theme/state_layers/state_layers.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"
#include "gui_forms/theme/theme_compiler/theme_compiler.hpp"
#include "src/core/engine/theme_recipes/theme_recipes.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>

namespace {
using namespace gui_forms;

void require(bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}

struct Family final {
    ControlVisualRole role;
    std::string_view selector;
    bool layered;
    bool surface;
};

constexpr std::array<Family, 17> families{{
    {ControlVisualRole::window, "window", false, true},
    {ControlVisualRole::panel, "panel", false, true},
    {ControlVisualRole::card, "card", false, true},
    {ControlVisualRole::button, "button", true, false},
    {ControlVisualRole::accent_button, "accent-button", true, false},
    {ControlVisualRole::command_button, "command-button", true, false},
    {ControlVisualRole::choice, "choice", true, false},
    {ControlVisualRole::editor, "editor", true, false},
    {ControlVisualRole::menu_item, "menu-item", true, false},
    {ControlVisualRole::selection, "selection", true, false},
    {ControlVisualRole::progress, "progress", false, false},
    {ControlVisualRole::tool_tip, "tool-tip", false, true},
    {ControlVisualRole::link, "link", false, false},
    {ControlVisualRole::visited_link, "visited-link", false, false},
    {ControlVisualRole::notice, "notice", false, true},
    {ControlVisualRole::badge, "badge", false, false},
    {ControlVisualRole::popup, "popup", false, true},
}};

constexpr Color ground = Color::rgba(40, 90, 200);
constexpr Color ink = Color::rgba(250, 250, 240);
constexpr Color set_hover = Color::rgba(12, 200, 40);

std::uint8_t channel(double value) {
    const double bounded = std::fmin(255.0, std::fmax(0.0, value));
    return static_cast<std::uint8_t>(std::lround(bounded));
}

// The rule, computed here: content over ground at `strength`, then the
// lowered alpha.
Color expected_ground(double strength, bool disabled, double ground_share) {
    const double keep = 1.0 - strength;
    Color colour{channel(ground.red * keep + ink.red * strength), channel(ground.green * keep + ink.green * strength),
                 channel(ground.blue * keep + ink.blue * strength), ground.alpha};
    if (disabled) {
        colour.alpha = channel(static_cast<double>(ground.alpha) * ground_share);
    }
    return colour;
}

bool near(Color left, Color right) {
    const bool close = std::abs(static_cast<int>(left.red) - static_cast<int>(right.red)) <= 1 &&
                       std::abs(static_cast<int>(left.green) - static_cast<int>(right.green)) <= 1 &&
                       std::abs(static_cast<int>(left.blue) - static_cast<int>(right.blue)) <= 1 &&
                       std::abs(static_cast<int>(left.alpha) - static_cast<int>(right.alpha)) <= 1;
    return close;
}

std::string describe(Color colour) {
    std::string text = "rgba(" + std::to_string(colour.red) + ", " + std::to_string(colour.green) + ", " +
                       std::to_string(colour.blue) + ", " + std::to_string(colour.alpha) + ")";
    return text;
}

std::string rest_sheet() {
    std::string sheet{};
    for (const Family& family : families) {
        sheet += ":family(";
        sheet += family.selector;
        sheet += ") { background-color: #285ac8; color: #fafaf0; }\n";
    }
    // One set slot: a button's hover face is used as written.
    sheet += ":family(button):hover { background-color: #0cc828; }\n";
    return sheet;
}

// Prints a failed compile's findings, so a refusal names its cause.
void print_diagnostics(const ThemeCompileResult& result) {
    if (result.succeeded()) return;
    for (const ThemeCompileDiagnostic& diagnostic : result.diagnostics()) {
        std::cerr << "  " << diagnostic.code << ' ' << diagnostic.name << ' ' << diagnostic.file << ':'
                  << diagnostic.line << ' ' << diagnostic.rule << ' ' << diagnostic.property << ' '
                  << diagnostic.detail << '\n';
    }
}

std::shared_ptr<const Theme> compiled(ImageRegistry& images) {
    const ThemeLibrary library{};
    ThemeCompileOptions options{};
    options.controls = stock_control_anatomies();
    const ThemePackage package = theme_sheet_package(rest_sheet(), "state-layers");
    const ThemeCompileResult result = compile_theme_package(package, library, images, options);
    print_diagnostics(result);
    require(result.succeeded(), "a sheet writing every family at rest compiles");
    return result.theme();
}

Color face_of(const ControlVisualRecipe& recipe) {
    require(!recipe.material.fills.empty(), "a family the sheet colours has a face");
    return recipe.material.fills.front().color;
}

void check_family(const Theme& theme, const Family& family, ControlSurfaceState state, bool focused) {
    const StateLayerTable& table = theme.structure().state_layers;
    ControlVisualContext context{};
    context.surface = state;
    context.focused = focused;
    const ControlVisualRecipe recipe = detail::resolve_family_recipe(theme, family.role, context);
    const std::string label = std::string(family.selector) + " in state " +
                              std::to_string(static_cast<int>(state)) + (focused ? " focused" : "");
    double strength = 0.0;
    if (family.layered && state == ControlSurfaceState::pressed) {
        strength = table.pressed;
    } else if (family.layered && focused) {
        strength = table.focus;
    } else if (family.layered && state == ControlSurfaceState::hot) {
        strength = table.hover;
    }
    const bool disabled = state == ControlSurfaceState::disabled && !family.surface;
    Color expected = expected_ground(strength, disabled, table.disabled_ground);
    const bool set = family.role == ControlVisualRole::button && state == ControlSurfaceState::hot && !focused;
    if (set) {
        expected = set_hover;
    }
    const Color face = face_of(recipe);
    require(near(face, expected), label + ": face " + describe(face) + ", the rule gives " + describe(expected));
    Color text = ink;
    if (disabled) {
        text.alpha = channel(static_cast<double>(ink.alpha) * table.disabled_content);
    }
    require(near(recipe.text, text), label + ": text " + describe(recipe.text) + ", the rule gives " + describe(text));
}

void test_every_family_follows_the_rule() {
    ImageRegistry images{};
    const std::shared_ptr<const Theme> theme = compiled(images);
    require(theme != nullptr, "the compiled theme exists");
    if (theme == nullptr) return;
    constexpr std::array<ControlSurfaceState, 4> states{ControlSurfaceState::normal, ControlSurfaceState::hot,
                                                        ControlSurfaceState::pressed, ControlSurfaceState::disabled};
    for (const Family& family : families) {
        for (const ControlSurfaceState state : states) {
            check_family(*theme, family, state, false);
        }
        check_family(*theme, family, ControlSurfaceState::normal, true);
    }
}

// The table's own arithmetic and its bounds, which a theme adjusts as a
// whole: a share out of range is refused.
void test_table_bounds() {
    const StateLayerTable stock{};
    require(valid_state_layer_table(stock), "the stock table is valid");
    StateLayerTable over = stock;
    over.pressed = 1.5;
    require(!valid_state_layer_table(over), "a strength above 1 is refused");
    StateLayerTable under = stock;
    under.disabled_ground = -0.1;
    require(!valid_state_layer_table(under), "a share below 0 is refused");
    StateLayerTable unbounded = stock;
    unbounded.hover = std::nan("");
    require(!valid_state_layer_table(unbounded), "a share that is not a number is refused");
    AnatomyStateSet dragged{};
    dragged.insert(AnatomyState::hot);
    dragged.insert(AnatomyState::pressed);
    dragged.insert(AnatomyState::captured);
    require(state_layer_of(dragged) == StateLayer::dragged, "dragging outranks pressing and hovering");
    AnatomyStateSet hovered_focus{};
    hovered_focus.insert(AnatomyState::hot);
    hovered_focus.insert(AnatomyState::focus_visible);
    require(state_layer_of(hovered_focus) == StateLayer::focus, "a visible focus outranks a hover");
}

} // namespace

int main() {
    test_every_family_follows_the_rule();
    test_table_bounds();
    return 0;
}
