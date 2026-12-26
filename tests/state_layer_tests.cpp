// Interaction states from one rule (gui-study item 27): hover, focus,
// pressed and dragged are a layer of a part's content colour over its
// ground at the table's strength, and disabled lowers the content and the
// ground by the table's shares. A slot a state-naming rule sets is used as
// set. The class hunted is a state colour that drifts from the rule: a
// family whose state record skips the derivation, a state the derivation
// misses, a set slot overwritten by it, a surface tinted by a hover, or a
// layer that takes a text role below its contrast floor (the layer is
// capped at the floor). Every family and every surface state of two sheets
// that write each family's colours at rest only, one whose layers hold the
// floor and one near it, is checked against arithmetic done here,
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

// A sheet's colours at rest, written for every family.
struct Sheet final {
    Color ground;
    Color ink;
};

// The rule's sheet: the layers hold the floor at the table's strengths.
constexpr Sheet rest_colours{Color::rgba(40, 90, 200), Color::rgba(250, 250, 240)};
// The one set slot, a button's hover face: far from the rule's layered
// hover (57, 103, 203), near the rest face (quiet-hover) and 7.1:1 under the
// sheet's ink, so the inherited relations (text-on-layers) hold for it.
constexpr Color set_hover = Color::rgba(20, 80, 180);
// A sheet near the floor: white text 5.0:1 on the grey at rest, which every
// table strength would take below 4.5:1, and a muted text lower still
// (4.8:1), so the cap answers to a text role other than the colour laid.
constexpr Sheet near_floor_colours{Color::rgba(111, 111, 111), Color::rgba(255, 255, 255)};
constexpr Color near_floor_muted = Color::rgba(250, 250, 250);

constexpr double text_floor = 4.5;
// The grid the cap is searched on here: finer than an 8-bit channel step.
constexpr double cap_grid = 4096.0;

std::uint8_t channel(double value) {
    const double bounded = std::fmin(255.0, std::fmax(0.0, value));
    return static_cast<std::uint8_t>(std::lround(bounded));
}

// WCAG 2's relative luminance and contrast ratio, computed here.
double linear(std::uint8_t value) {
    const double encoded = static_cast<double>(value) / 255.0;
    const double decoded = encoded <= 0.04045 ? encoded / 12.92 : std::pow((encoded + 0.055) / 1.055, 2.4);
    return decoded;
}

double luminance(Color colour) {
    const double value = 0.2126 * linear(colour.red) + 0.7152 * linear(colour.green) + 0.0722 * linear(colour.blue);
    return value;
}

double ratio(Color first, Color second) {
    const double lighter = std::fmax(luminance(first), luminance(second));
    const double darker = std::fmin(luminance(first), luminance(second));
    const double value = (lighter + 0.05) / (darker + 0.05);
    return value;
}

// The rule, computed here: content over ground at `strength`, then the
// lowered alpha.
Color expected_ground(const Sheet& sheet, double strength, bool disabled, double ground_share) {
    const double keep = 1.0 - strength;
    const Color ground = sheet.ground;
    const Color ink = sheet.ink;
    Color colour{channel(ground.red * keep + ink.red * strength), channel(ground.green * keep + ink.green * strength),
                 channel(ground.blue * keep + ink.blue * strength), ground.alpha};
    if (disabled) {
        colour.alpha = channel(static_cast<double>(ground.alpha) * ground_share);
    }
    return colour;
}

// The cap, computed here by a scan down a grid: the highest strength up to
// `strength` at which the text and the muted text each keep the floor over
// the layered ground, or their own ratio at rest where that is lower.
double capped_strength(const Sheet& sheet, double strength, Color muted) {
    if (strength <= 0.0) return 0.0;
    const double text_target = std::fmin(text_floor, ratio(sheet.ink, sheet.ground));
    const double muted_target = std::fmin(text_floor, ratio(muted, sheet.ground));
    for (long step = std::lround(strength * cap_grid); step >= 0; --step) {
        const double candidate = std::fmin(strength, static_cast<double>(step) / cap_grid);
        const Color face = expected_ground(sheet, candidate, false, 1.0);
        if (ratio(sheet.ink, face) >= text_target && ratio(muted, face) >= muted_target) return candidate;
    }
    return 0.0;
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

std::string describe(const Sheet& sheet) {
    return describe(sheet.ground) + " under " + describe(sheet.ink);
}

std::string hex(Color colour) {
    constexpr std::string_view digits = "0123456789abcdef";
    std::string text = "#";
    const std::array<std::uint8_t, 3> channels{colour.red, colour.green, colour.blue};
    for (const std::uint8_t value : channels) {
        text += digits[value / 16U];
        text += digits[value % 16U];
    }
    return text;
}

// Every family's colours at rest; `muted` writes a muted text as well, and
// `set_slot` the one set slot (a button's hover face used as written). The
// face is the `background` shorthand, which also clears the base floor's
// image layers (its selected gold, its hover and pressed plates): with
// `background-color` alone those stay painted over the colour, so the ink
// would be measured, and drawn, on the base's faces (E420 text-on-layers).
std::string sheet_text(const Sheet& colours, const Color* muted, bool set_slot) {
    std::string sheet{};
    for (const Family& family : families) {
        sheet += ":family(";
        sheet += family.selector;
        sheet += ") { background: " + hex(colours.ground) + "; color: " + hex(colours.ink) + ";";
        if (muted != nullptr) sheet += " muted-color: " + hex(*muted) + ";";
        sheet += " }\n";
    }
    if (set_slot) sheet += ":family(button):hover { background-color: " + hex(set_hover) + "; }\n";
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

std::shared_ptr<const Theme> compiled(ImageRegistry& images, const std::string& sheet, const std::string& label) {
    const ThemeLibrary library{};
    ThemeCompileOptions options{};
    options.controls = stock_control_anatomies();
    const ThemePackage package = theme_sheet_package(sheet, "state-layers");
    const ThemeCompileResult result = compile_theme_package(package, library, images, options);
    print_diagnostics(result);
    require(result.succeeded(), label);
    return result.theme();
}

Color face_of(const ControlVisualRecipe& recipe) {
    require(!recipe.material.fills.empty(), "a family the sheet colours has a face");
    return recipe.material.fills.front().color;
}

void check_family(const Theme& theme, const Sheet& sheet, bool set_slot, const Family& family,
                  ControlSurfaceState state, bool focused) {
    const StateLayerTable& table = theme.structure().state_layers;
    ControlVisualContext context{};
    context.surface = state;
    context.focused = focused;
    const ControlVisualRecipe recipe = detail::resolve_family_recipe(theme, family.role, context);
    const std::string label = std::string(family.selector) + " in state " +
                              std::to_string(static_cast<int>(state)) + (focused ? " focused" : "") + " on " +
                              describe(sheet);
    double strength = 0.0;
    if (family.layered && state == ControlSurfaceState::pressed) {
        strength = table.pressed;
    } else if (family.layered && focused) {
        strength = table.focus;
    } else if (family.layered && state == ControlSurfaceState::hot) {
        strength = table.hover;
    }
    const bool disabled = state == ControlSurfaceState::disabled && !family.surface;
    // A disabled part's text is exempt from the floor, so only an enabled
    // layer is capped.
    if (!disabled) strength = capped_strength(sheet, strength, recipe.muted_text);
    Color expected = expected_ground(sheet, strength, disabled, table.disabled_ground);
    const bool set = set_slot && family.role == ControlVisualRole::button && state == ControlSurfaceState::hot &&
                     !focused;
    if (set) {
        expected = set_hover;
    }
    const Color face = face_of(recipe);
    require(near(face, expected), label + ": face " + describe(face) + ", the rule gives " + describe(expected));
    Color text = sheet.ink;
    if (disabled) {
        text.alpha = channel(static_cast<double>(sheet.ink.alpha) * table.disabled_content);
    }
    require(near(recipe.text, text), label + ": text " + describe(recipe.text) + ", the rule gives " + describe(text));
    if (disabled || set) return;
    // The class: a state layer that takes a text role below its floor (or
    // below its own ratio at rest, where that is lower), measured on the
    // face as drawn, not through the model above.
    const double text_target = std::fmin(text_floor, ratio(recipe.text, sheet.ground));
    const double muted_target = std::fmin(text_floor, ratio(recipe.muted_text, sheet.ground));
    require(ratio(recipe.text, face) >= text_target - 1e-9,
            label + ": the layer takes the text to " + std::to_string(ratio(recipe.text, face)));
    require(ratio(recipe.muted_text, face) >= muted_target - 1e-9,
            label + ": the layer takes the muted text to " + std::to_string(ratio(recipe.muted_text, face)));
}

void check_every_family(const Theme& theme, const Sheet& sheet, bool set_slot) {
    constexpr std::array<ControlSurfaceState, 4> states{ControlSurfaceState::normal, ControlSurfaceState::hot,
                                                        ControlSurfaceState::pressed, ControlSurfaceState::disabled};
    for (const Family& family : families) {
        for (const ControlSurfaceState state : states) {
            check_family(theme, sheet, set_slot, family, state, false);
        }
        check_family(theme, sheet, set_slot, family, ControlSurfaceState::normal, true);
    }
}

void test_every_family_follows_the_rule() {
    ImageRegistry images{};
    const std::shared_ptr<const Theme> theme =
        compiled(images, sheet_text(rest_colours, nullptr, true), "a sheet writing every family at rest compiles");
    require(theme != nullptr, "the compiled theme exists");
    if (theme == nullptr) return;
    check_every_family(*theme, rest_colours, true);
}

// Near the floor every layer is capped: the face is the highest strength
// at which the text and the muted text keep 4.5:1, and the text colours
// stand as written.
void test_layers_keep_the_floor() {
    ImageRegistry images{};
    const std::shared_ptr<const Theme> theme = compiled(
        images, sheet_text(near_floor_colours, &near_floor_muted, false), "a sheet near the floor compiles");
    require(theme != nullptr, "the theme near the floor exists");
    if (theme == nullptr) return;
    check_every_family(*theme, near_floor_colours, false);
    const StateLayerTable& table = (*theme).structure().state_layers;
    require(capped_strength(near_floor_colours, table.hover, near_floor_muted) < table.hover,
            "the sheet near the floor is one the cap changes");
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
    test_layers_keep_the_floor();
    test_table_bounds();
    return 0;
}
