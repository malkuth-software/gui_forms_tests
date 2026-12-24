// User colour overrides at two levels (gui-study item 28). The simple level
// is the colour roles: setting one changes every slot derived from it, the
// state slots included, which follow the one state rule (item 27). The
// extended level addresses one family, part and state slot: setting it
// changes that slot and no other. The class hunted is an override that
// leaks (an extended slot moving its neighbours, or a state slot that keeps
// the old role because it was derived before the override) or one that
// falls short (a derived slot left on the theme's colour). Every family and
// state is compared before and after each override.

#include "gui_forms/resources/image_registry/image_registry.hpp"
#include "gui_forms/theme.hpp"
#include "gui_forms/theme/state_layers/state_layers.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"
#include "gui_forms/theme/theme_compiler/theme_compiler.hpp"
#include "gui_forms/theme/theme_overrides/theme_overrides.hpp"
#include "src/core/engine/theme_recipes/theme_recipes.hpp"

#include <array>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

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
};

constexpr std::array<Family, 10> families{{
    {ControlVisualRole::panel, "panel"},
    {ControlVisualRole::card, "card"},
    {ControlVisualRole::button, "button"},
    {ControlVisualRole::accent_button, "accent-button"},
    {ControlVisualRole::command_button, "command-button"},
    {ControlVisualRole::choice, "choice"},
    {ControlVisualRole::editor, "editor"},
    {ControlVisualRole::menu_item, "menu-item"},
    {ControlVisualRole::selection, "selection"},
    {ControlVisualRole::popup, "popup"},
}};

constexpr std::array<ControlSurfaceState, 4> states{ControlSurfaceState::normal, ControlSurfaceState::hot,
                                                    ControlSurfaceState::pressed, ControlSurfaceState::disabled};

constexpr std::size_t slot_count = families.size() * states.size();

// Every family drawn from one role, at rest only: its states follow the
// rule. The face is the `background` shorthand, which also clears the base
// floor's image layers (its selected gold, its hover and pressed plates),
// so the role's ink is never laid on the base's faces (E420
// text-on-layers).
std::string role_sheet() {
    std::string sheet{};
    for (const Family& family : families) {
        sheet += ":family(";
        sheet += family.selector;
        sheet += ") { background: role(ink-on-paper background); color: role(ink-on-paper foreground); }\n";
    }
    return sheet;
}

struct Slot final {
    Color face{};
    Color text{};
};

using Slots = std::array<Slot, slot_count>;

// Prints a failed compile's findings, so a refusal names its cause.
void print_diagnostics(const ThemeCompileResult& result) {
    if (result.succeeded()) return;
    for (const ThemeCompileDiagnostic& diagnostic : result.diagnostics()) {
        std::cerr << "  " << diagnostic.code << ' ' << diagnostic.name << ' ' << diagnostic.file << ':'
                  << diagnostic.line << ' ' << diagnostic.rule << ' ' << diagnostic.property << ' '
                  << diagnostic.detail << '\n';
    }
}

Slots resolve_slots(const ThemeOverrides& overrides) {
    ImageRegistry images{};
    const ThemeLibrary library{};
    ThemeCompileOptions options{};
    options.controls = stock_control_anatomies();
    std::vector<ThemePackage> packages{};
    packages.push_back(theme_sheet_package(role_sheet(), "role-families"));
    if (!overrides.empty()) {
        packages.push_back(overrides.package("user-colours"));
    }
    const ThemeCompileResult result =
        compile_theme_packages(std::span<const ThemePackage>(packages.data(), packages.size()), library, images, options);
    print_diagnostics(result);
    require(result.succeeded(), "the role sheet and the overrides compile as one cascade");
    const std::shared_ptr<const Theme> theme = result.theme();
    Slots slots{};
    std::size_t at = 0U;
    for (const Family& family : families) {
        for (const ControlSurfaceState state : states) {
            ControlVisualContext context{};
            context.surface = state;
            const ControlVisualRecipe recipe = detail::resolve_family_recipe(*theme, family.role, context);
            require(!recipe.material.fills.empty(), "a family the sheet colours has a face");
            slots[at] = Slot{recipe.material.fills.front().color, recipe.text};
            at = at + 1U;
        }
    }
    return slots;
}

std::string slot_name(std::size_t at) {
    const Family& family = families[at / states.size()];
    const ControlSurfaceState state = states[at % states.size()];
    std::string name = std::string(family.selector) + " in state " + std::to_string(static_cast<int>(state));
    return name;
}

// The simple level: one role, and every slot drawn from it moves, the
// derived state slots by the same rule as the rest.
void test_one_role_moves_every_derived_slot() {
    const ThemeOverrides none{};
    const Slots before = resolve_slots(none);
    ThemeOverrides overrides{};
    require(overrides.set_role_colour(ColourRole::ink_on_paper, Color::rgba(250, 240, 200),
                                      stxlib::Optional<Color>::of(Color::rgba(30, 40, 90))) ==
                ThemeOverrideCheck::accepted,
            "a paired role takes two colours");
    const Slots after = resolve_slots(overrides);
    for (std::size_t at = 0U; at < slot_count; ++at) {
        require(!(after[at].face == before[at].face), slot_name(at) + ": the face follows the role");
        require(!(after[at].text == before[at].text), slot_name(at) + ": the text follows the role");
    }
}

// The extended level: one family, state slot, and nothing else moves.
void test_one_extended_slot_moves_only_itself() {
    const ThemeOverrides none{};
    const Slots before = resolve_slots(none);
    ThemeOverrides overrides{};
    ThemeOverrideTarget pressed_button{};
    pressed_button.family = "button";
    pressed_button.state.set(AnatomyState::pressed);
    // A pale rose: 10.2:1 under the role's ink, so the inherited relations
    // (text-on-layers) hold for the set slot.
    const Color chosen = Color::rgba(248, 200, 210);
    require(overrides.set_colour(pressed_button, ThemeOverrideProperty::background_colour, chosen) ==
                ThemeOverrideCheck::accepted,
            "a family and state slot takes a colour");
    const Slots after = resolve_slots(overrides);
    for (std::size_t at = 0U; at < slot_count; ++at) {
        const bool target = families[at / states.size()].role == ControlVisualRole::button &&
                            states[at % states.size()] == ControlSurfaceState::pressed;
        if (target) {
            require(after[at].face == chosen, slot_name(at) + ": the set slot is used as set");
            continue;
        }
        require(after[at].face == before[at].face && after[at].text == before[at].text,
                slot_name(at) + ": a slot the override does not name is unchanged");
    }
}

// The extended level's names: a family, part and state write
// `:family(button)::part(face):active`, a family with a control type or an
// unregistered family is refused, and the overrides become a user theme.
void test_extended_targets_are_checked_and_written() {
    ThemeOverrides overrides{};
    ThemeOverrideTarget face{};
    face.family = "button";
    face.part = "face";
    face.state.set(AnatomyState::pressed);
    require(overrides.set_colour(face, ThemeOverrideProperty::background_colour, Color::rgba(10, 20, 30)) ==
                ThemeOverrideCheck::accepted,
            "a family, part and state slot is accepted");
    ThemeOverrideTarget both = face;
    both.control = "button";
    require(overrides.set_colour(both, ThemeOverrideProperty::background_colour, Color::rgba(0, 0, 0)) ==
                ThemeOverrideCheck::unknown_family,
            "a target naming a family and a control type is refused");
    ThemeOverrideTarget misspelt = face;
    misspelt.family = "buton";
    require(overrides.set_colour(misspelt, ThemeOverrideProperty::background_colour, Color::rgba(0, 0, 0)) ==
                ThemeOverrideCheck::unknown_family,
            "an unregistered family is refused");
    ThemeOverrideTarget no_part = face;
    no_part.part = "fase";
    require(overrides.set_colour(no_part, ThemeOverrideProperty::background_colour, Color::rgba(0, 0, 0)) ==
                ThemeOverrideCheck::unknown_part,
            "a part no stock control declares is refused");
    ThemeOverrideTarget menu{};
    menu.family = "menu_item";
    require(overrides.set_colour(menu, ThemeOverrideProperty::text_colour, Color::rgba(0, 0, 0)) ==
                ThemeOverrideCheck::accepted,
            "a snake_case family is accepted");
    const std::string sheet = overrides.sheet_text();
    require(sheet.find(":family(button)::part(face):active {") != std::string::npos,
            "a family, part and state slot is written as the theme language addresses it");
    require(sheet.find(":family(menu-item) {") != std::string::npos, "a family is written in kebab case");
    const UserThemeFiles files = overrides.user_theme_files("my-colours");
    require(files.name == "my-colours" && files.main_sheet == sheet && files.header_implied,
            "the overrides become a user theme whose header is implied");
}

} // namespace

int main() {
    test_one_role_moves_every_derived_slot();
    test_one_extended_slot_moves_only_itself();
    test_extended_targets_are_checked_and_written();
    return 0;
}
