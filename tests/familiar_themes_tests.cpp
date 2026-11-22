// The familiar themes (stage T4, phase 7): each floor sheet (and dark
// floor sheet) compiles with no diagnostics within the work bound and
// round-trips to identical bytes; each theme carries its id, is built
// once, passes every gated contrast pair in light, dark (macos-style,
// windows-professional and industrial) and high contrast, and resolves its
// own recipes, unlike the others'; the ids name the themes and nothing
// else. The stock industrial theme is light and dark, draws radio choices
// as lamps, paints from the GOST cards and styles a part of every control
// it covers.
// Disabled text and disabled boundaries are exempt, not gated.
// With GUI_FORMS_CONTRAST_REPORT_DIRECTORY=<path> it writes each theme's
// report as <path>/<id>.tsv, for the stage record.

#include "src/core/theme/contrast/theme_contrast.hpp"
#include "src/core/theme_language/diagnostics/theme_diagnostics.hpp"
#include "src/core/theme_language/source_text/theme_source_text.hpp"
#include "src/core/theme_language/syntax_tree/theme_syntax_tree.hpp"
#include "src/core/theme_language/tokenizer/theme_tokenizer.hpp"
#include "gui_forms/theme.hpp"

#include <stxlib/optional.hpp>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;
using gui_forms::detail::ContrastRow;
using gui_forms::detail::ContrastVerdict;

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}

// The work bound of the default theme's sheets (gui_forms_theme_tests).
constexpr std::uint64_t operations_per_byte_bound = 64U;

void print_diagnostics(std::string_view id, const std::vector<ThemeCompileDiagnostic>& diagnostics) {
    for (const ThemeCompileDiagnostic& diagnostic : diagnostics) {
        std::cerr << id << ": " << diagnostic.code << ' ' << diagnostic.name << ' ' << diagnostic.line << ':'
                  << diagnostic.column << ' ' << diagnostic.rule << ' ' << diagnostic.property << ' '
                  << diagnostic.detail << '\n';
    }
}

void round_trip(std::string_view id, std::string_view text) {
    const std::string file = std::string(id) + "/floor.css";
    const theme_language::ThemeSource source{.file = file, .text = text};
    theme_language::ThemeTokenBuffer buffer{};
    theme_language::LineStartTable lines{};
    theme_language::ThemeDiagnosticList diagnostics{};
    static_cast<void>(theme_language::tokenize_theme_sheet(source, buffer, lines, diagnostics));
    theme_language::ThemeSyntaxTree tree{};
    const theme_language::ParseOutcome parsed =
        theme_language::parse_theme_sheet(source, buffer, lines, tree, diagnostics);
    require(parsed == theme_language::ParseOutcome::tree_complete, "the floor sheet parses completely");
    std::string written{};
    const theme_language::WriteOutcome write = theme_language::write_theme_sheet(tree, buffer, text, written);
    require(write == theme_language::WriteOutcome::written, "the floor sheet's tree nests");
    require(written == text, "the floor sheet round-trips to identical bytes");
}

void write_report(std::string_view id, const std::vector<ContrastRow>& rows, const char* directory) {
    const std::string path = std::string(directory) + "/" + std::string(id) + ".tsv";
    std::ofstream out(path, std::ios::binary);
    require(static_cast<bool>(out), "the report file opens");
    out << "presentation\tfamily\tstate\tselected\tpair\tforeground\tbackground\tratio\tminimum\tverdict\n";
    for (const ContrastRow& row : rows) {
        char colours[40]{};
        std::snprintf(colours, sizeof(colours), "#%02X%02X%02X\t#%02X%02X%02X\t%.2f", row.foreground.red,
                      row.foreground.green, row.foreground.blue, row.background.red, row.background.green,
                      row.background.blue, row.ratio);
        const char* const presentation = row.high_contrast ? "high_contrast" : row.dark ? "dark" : "ordinary";
        out << presentation << '\t' << control_visual_role_name(row.family) << '\t'
            << detail::control_surface_state_name(row.state) << '\t' << (row.selected ? "yes" : "no") << '\t'
            << detail::contrast_pair_name(row.pair) << '\t' << colours << '\t' << row.minimum << '\t'
            << detail::contrast_verdict_name(row.verdict) << '\n';
    }
}

// Prints each failing row and returns how many there are. Disabled text
// and disabled boundaries are exempt in the report itself (WCAG's
// inactive components, owner 2026-11-08), so no theme keeps exceptions.
std::size_t print_failures(std::string_view id, const std::vector<ContrastRow>& rows) {
    std::size_t failed = 0U;
    for (const ContrastRow& row : rows) {
        if (row.verdict != ContrastVerdict::fail) continue;
        ++failed;
        char line[200]{};
        std::snprintf(line, sizeof(line), "%s fails: %s %s %s %s %s #%02X%02X%02X on #%02X%02X%02X %.2f < %.1f\n",
                      std::string(id).c_str(), row.high_contrast ? "high-contrast" : row.dark ? "dark" : "light",
                      std::string(control_visual_role_name(row.family)).c_str(),
                      std::string(detail::control_surface_state_name(row.state)).c_str(),
                      row.selected ? "selected" : "-", std::string(detail::contrast_pair_name(row.pair)).c_str(),
                      row.foreground.red, row.foreground.green, row.foreground.blue, row.background.red,
                      row.background.green, row.background.blue, row.ratio, row.minimum);
        std::cerr << line;
    }
    return failed;
}

void each_theme_builds() {
    for (std::size_t index = 0U; index < familiar_theme_count; ++index) {
        const FamiliarTheme which = static_cast<FamiliarTheme>(index);
        const std::string_view id = familiar_theme_id(which);
        require(!id.empty(), "each theme has an id");
        require(familiar_theme_named(id) == stxlib::Optional<gui_forms::FamiliarTheme>::of(which), "the id names its theme");
        const FamiliarThemeBuild& build = familiar_theme_build(which);
        print_diagnostics(id, build.diagnostics);
        require(build.diagnostics.empty(), "each floor sheet compiles with no diagnostics");
        require(build.theme != nullptr, "each build makes a theme");
        require((*build.theme).id() == id, "the theme carries its id");
        require(&familiar_theme_build(which) == &build, "each theme is built once");
        require(familiar_theme(which) == build.theme, "familiar_theme() is the build's theme");
        const std::string_view sheet = familiar_theme_floor_sheet(which);
        require(build.compile_operations > 0U, "the compiler's work is counted");
        require(build.compile_operations <= sheet.size() * operations_per_byte_bound,
                "the compile stays within its work bound");
        round_trip(id, sheet);
        const std::string_view dark_sheet = familiar_theme_dark_floor_sheet(which);
        if (!dark_sheet.empty()) round_trip(id, dark_sheet);
        const bool dark = (*build.theme).definition().dark_variant == ThemeDarkVariant::authored;
        require(dark == !dark_sheet.empty(), "exactly a theme with a dark sheet has an authored dark variant");
        require((*build.theme).supports(ColourScheme::dark) == dark,
                "exactly a theme with a dark sheet offers the dark colour scheme");
    }
    require(!familiar_theme_dark_floor_sheet(FamiliarTheme::macos_style).empty(), "macos-style has a dark sheet");
    require(familiar_theme_named("gui-forms").absent(), "the default theme is not a familiar one");
    // The stock Windows-familiar theme is a familiar one, light and dark
    // (owner, 2026-11-10).
    require(familiar_theme_named("windows-professional") == stxlib::Optional<gui_forms::FamiliarTheme>::of(FamiliarTheme::windows_professional),
            "windows-professional is the stock Windows-familiar theme");
    require(!familiar_theme_dark_floor_sheet(FamiliarTheme::windows_professional).empty(),
            "windows-professional has a dark sheet");
    require(familiar_theme_id(FamiliarTheme::count).empty(), "count names no theme");
}

// Light, dark (for a theme with a dark sheet) and high contrast: every
// gated pair meets its minimum. A light-only theme is not measured dark:
// its dark rows are its light ones.
void each_theme_contrast() {
    const char* const directory = std::getenv("GUI_FORMS_CONTRAST_REPORT_DIRECTORY");
    std::size_t failed = 0U;
    for (std::size_t index = 0U; index < familiar_theme_count; ++index) {
        const FamiliarTheme which = static_cast<FamiliarTheme>(index);
        std::vector<ContrastRow> rows{};
        detail::measure_theme_contrast(*familiar_theme(which), rows);
        require(!rows.empty(), "the theme's contrast is measured");
        failed += print_failures(familiar_theme_id(which), rows);
        const detail::ContrastCounts counts = detail::count_contrast_verdicts(rows);
        std::cout << familiar_theme_id(which) << " contrast: " << counts.passed << " pass, " << counts.failed
                  << " fail, " << counts.exempt << " exempt, " << counts.not_measured
                  << " not measured\n";
        if (directory != nullptr && directory[0] != '\0') write_report(familiar_theme_id(which), rows, directory);
    }
    require(failed == 0U, "every gated pair of every familiar theme meets its minimum");
}

// Each theme's button rests on its own face, unlike the default theme's
// and the other familiar themes'.
void each_theme_is_its_own() {
    const ControlVisualContext resting{};
    std::array<ControlVisualRecipe, familiar_theme_count> buttons{};
    for (std::size_t index = 0U; index < familiar_theme_count; ++index) {
        const std::shared_ptr<const Theme> theme = familiar_theme(static_cast<FamiliarTheme>(index));
        buttons[index] = (*theme).resolve(ControlVisualRole::button, resting);
    }
    const ControlVisualRecipe& own = (*gui_forms_theme()).resolve(ControlVisualRole::button, resting);
    for (std::size_t index = 0U; index < familiar_theme_count; ++index) {
        require(!(buttons[index] == own), "a familiar theme's button is not the default theme's");
        for (std::size_t other = index + 1U; other < familiar_theme_count; ++other) {
            require(!(buttons[index] == buttons[other]), "no two familiar themes share a button");
        }
    }
    const ControlVisualRecipe& classic = buttons[static_cast<std::size_t>(FamiliarTheme::classic)];
    require(classic.material.keylines.size() == 4U, "classic's button is bevelled by four inner lines");
    require(classic.dotted_focus, "classic's focus ring is dotted");
    const ControlVisualRecipe& flat = buttons[static_cast<std::size_t>(FamiliarTheme::modern_flat)];
    require(flat.material.keylines.empty() && !flat.dotted_focus, "modern-flat's button is flat, its ring solid");
    // macos-style's dark records are its dark sheet's; a light-only
    // theme's dark records are its light ones.
    ControlVisualContext dark{};
    dark.dark = true;
    const std::shared_ptr<const Theme> macos = familiar_theme(FamiliarTheme::macos_style);
    const ControlVisualRecipe& macos_light = (*macos).resolve(ControlVisualRole::button, resting);
    const ControlVisualRecipe& macos_dark = (*macos).resolve(ControlVisualRole::button, dark);
    require(!(macos_dark == macos_light), "macos-style's dark button is not its light one");
    const std::shared_ptr<const Theme> classic_theme = familiar_theme(FamiliarTheme::classic);
    require((*classic_theme).resolve(ControlVisualRole::button, dark) == classic,
            "a light-only theme's dark button is its light one");
    // windows-professional: a bevelled button (Windows 2000, softened), a
    // solid focus rectangle (Windows 10), and its own dark records.
    const std::shared_ptr<const Theme> professional = familiar_theme(FamiliarTheme::windows_professional);
    const ControlVisualRecipe& professional_light = (*professional).resolve(ControlVisualRole::button, resting);
    require(professional_light.material.keylines.size() == 4U, "windows-professional's button keeps a soft bevel");
    require(!professional_light.dotted_focus, "windows-professional's focus rectangle is solid");
    require(!((*professional).resolve(ControlVisualRole::button, dark) == professional_light),
            "windows-professional's dark button is its dark sheet's");
}

// Tooltip text is black on the light tooltip plate (owner mandate
// 2026-11-11), in every familiar theme's light records, resting and
// selected, and in the default theme. The dark records (macos-style's and
// windows-professional's dark sheets draw a dark plate) are the owner's to
// decide and are not held here.
void each_light_tooltip_is_black() {
    const Color black = Color::rgba(0, 0, 0);
    const ControlVisualContext resting{};
    for (std::size_t index = 0U; index < familiar_theme_count; ++index) {
        const std::shared_ptr<const Theme> theme = familiar_theme(static_cast<FamiliarTheme>(index));
        const ControlVisualRecipe& tool_tip = (*theme).resolve(ControlVisualRole::tool_tip, resting);
        require(tool_tip.text == black, "a familiar theme's tooltip text is black");
    }
    const ControlVisualRecipe& own = (*gui_forms_theme()).resolve(ControlVisualRole::tool_tip, resting);
    require(own.text == black, "the default theme's tooltip text is black");
}


// The stock industrial theme (gap E8, 2026-11-22). It resolves by its id
// and is light and dark, its dark records its dark sheet's (the night
// panel's); it is the one familiar theme that draws radio choices as lamps
// (ThemeGeometryTokens::lamp_choices); its floor paints from the GOST cards
// (ГОСТ 397 by day, ГОСТ 356 by night); and its parts sheet styles a part
// of every stock control it covers, in its light and its dark rules: the
// finishes, the keys' seat and the lit keys' glow among them. The build's
// lack of diagnostics (each_theme_builds) is what proves each selector
// names a stock control and part.
struct ExpectedPart final {
    std::string_view control_type{};
    std::string_view part{};
    MaterialField field{MaterialField::fills};
};

constexpr std::array<ExpectedPart, 33> industrial_parts{{
    {"panel", "face", MaterialField::fills},
    {"group_box", "face", MaterialField::fills},
    {"group_box", "face", MaterialField::seat},
    {"scaled_group_box", "face", MaterialField::fills},
    {"tab_control", "display", MaterialField::fills},
    {"tab_control", "tab", MaterialField::fills},
    {"task_dialog", "face", MaterialField::fills},
    {"task_dialog", "caption_band", MaterialField::fills},
    {"menu_strip", "face", MaterialField::fills},
    {"tool_strip", "face", MaterialField::fills},
    {"status_strip", "face", MaterialField::fills},
    {"button", "face", MaterialField::fills},
    {"button", "face", MaterialField::seat},
    {"button", "face", MaterialField::glows},
    {"h_scroll_bar", "thumb", MaterialField::fills},
    {"h_scroll_bar", "track", MaterialField::fills},
    {"h_scroll_bar", "increment_arrow", MaterialField::fills},
    {"v_scroll_bar", "thumb", MaterialField::fills},
    {"v_scroll_bar", "track", MaterialField::fills},
    {"v_scroll_bar", "decrement_arrow", MaterialField::fills},
    {"numeric_up_down", "increment_arrow", MaterialField::fills},
    {"track_bar", "thumb", MaterialField::fills},
    {"track_bar", "track", MaterialField::fills},
    {"toggle_switch", "thumb", MaterialField::fills},
    {"toggle_switch", "track", MaterialField::fills},
    {"progress_bar", "track", MaterialField::fills},
    {"progress_bar", "fill", MaterialField::fills},
    {"check_box", "well", MaterialField::fills},
    {"check_box", "well", MaterialField::seat},
    {"radio_button", "well", MaterialField::fills},
    {"radio_button", "indicator", MaterialField::fills},
    {"indicator_lamp", "bezel", MaterialField::fills},
    {"indicator_lamp", "lens", MaterialField::fills},
}};

// Whether a name as the test writes it (snake case) is the compiled one,
// which the compiler may keep in either spelling.
bool same_name(std::string_view written, std::string_view compiled) {
    if (written.size() != compiled.size()) return false;
    for (std::size_t index = 0U; index < written.size(); ++index) {
        const char wanted = written[index];
        const char found = compiled[index] == '-' ? '_' : compiled[index];
        if (wanted != found) return false;
    }
    return true;
}

// How many of `theme`'s rules select `expected`'s part of its control type
// and declare its field: in light (no media condition) and in all.
struct PartRuleCount final {
    std::size_t light{};
    std::size_t all{};
};

PartRuleCount count_part_rules(const Theme& theme, const ExpectedPart& expected) {
    PartRuleCount result{};
    for (const ThemeRule& rule : theme.definition().rules.rules) {
        if (!same_name(expected.control_type, rule.selector.control_type)) continue;
        if (!same_name(expected.part, rule.selector.part)) continue;
        bool declares = false;
        for (const MaterialDeclaration& declaration : rule.materials) {
            declares = declares || declaration.field == expected.field;
        }
        if (!declares) continue;
        ++result.all;
        if (media_condition_unconditional(rule.media)) ++result.light;
    }
    return result;
}

void the_industrial_theme() {
    require(familiar_theme_named("industrial") == stxlib::Optional<gui_forms::FamiliarTheme>::of(FamiliarTheme::industrial),
            "industrial names the stock industrial theme");
    require(familiar_theme_id(FamiliarTheme::industrial) == "industrial", "and is its id");
    const std::shared_ptr<const Theme> theme = familiar_theme(FamiliarTheme::industrial);
    require((*theme).id() == "industrial", "the built theme carries its id");

    // Light and dark, the dark records authored.
    require(!familiar_theme_dark_floor_sheet(FamiliarTheme::industrial).empty(), "industrial has a dark sheet");
    require((*theme).definition().dark_variant == ThemeDarkVariant::authored &&
                (*theme).supports(ColourScheme::light) && (*theme).supports(ColourScheme::dark),
            "industrial is light and dark, its dark records authored");
    const ControlVisualContext resting{};
    ControlVisualContext dark{};
    dark.dark = true;
    const ControlVisualRecipe& panel = (*theme).resolve(ControlVisualRole::panel, resting);
    const ControlVisualRecipe& night_panel = (*theme).resolve(ControlVisualRole::panel, dark);
    require(panel.text == Color::rgba(0xef, 0xeb, 0xda) && night_panel.text == Color::rgba(0xcc, 0xc7, 0xac),
            "the panel's ink is the ivory, lightened by day and the study's own by night");
    const ControlVisualRecipe& key = (*theme).resolve(ControlVisualRole::button, resting);
    const ControlVisualRecipe& night_key = (*theme).resolve(ControlVisualRole::button, dark);
    require(!(night_key == key) && key.text == Color::rgba(0x1a, 0x1f, 0x1b) &&
                night_key.text == Color::rgba(0x14, 0x18, 0x14),
            "a key's dark record is the dimmed mint's, not its light one");
    require(!key.dotted_focus && key.focus_width == 2.0, "the focus ring is solid, two units");

    // The GOST cards: ГОСТ 397 by day, ГОСТ 356 by night, the mint ГОСТ 319
    // keys.
    const std::string_view floor = familiar_theme_floor_sheet(FamiliarTheme::industrial);
    const std::string_view night = familiar_theme_dark_floor_sheet(FamiliarTheme::industrial);
    require(floor.find("background: #4d676d;") != std::string_view::npos &&
                floor.find("background: #b4c4b2;") != std::string_view::npos &&
                night.find("background: #294948;") != std::string_view::npos,
            "the floor paints from the GOST cards");

    // Lamp choices: the industrial theme's alone.
    require((*theme).structure().geometry.lamp_choices, "industrial draws radio choices as lamps");
    for (std::size_t index = 0U; index < familiar_theme_count; ++index) {
        const FamiliarTheme which = static_cast<FamiliarTheme>(index);
        if (which == FamiliarTheme::industrial) continue;
        require(!(*familiar_theme(which)).structure().geometry.lamp_choices,
                "no other familiar theme draws radio choices as lamps");
    }
    require(!(*gui_forms_theme()).structure().geometry.lamp_choices, "nor does the default theme");

    // A part of every stock control the theme covers.
    for (const ExpectedPart& expected : industrial_parts) {
        const PartRuleCount counted = count_part_rules(*theme, expected);
        if (counted.light == 0U) {
            std::cerr << "industrial: no light rule for " << expected.control_type << "::part(" << expected.part
                      << ")\n";
        }
        require(counted.light > 0U, "the industrial parts sheet styles a part of every control it covers");
    }
    // The dark rules repaint the finishes: a panel face and a key face
    // each have a dark rule beside their light one.
    require(count_part_rules(*theme, industrial_parts[0]).all > count_part_rules(*theme, industrial_parts[0]).light &&
                count_part_rules(*theme, industrial_parts[11]).all >
                    count_part_rules(*theme, industrial_parts[11]).light,
            "the dark rules repaint the panels and the keys");
}

} // namespace

int main() {
    each_theme_builds();
    each_theme_contrast();
    each_theme_is_its_own();
    each_light_tooltip_is_black();
    the_industrial_theme();
    std::cout << "familiar themes: builds, round trips, contrast and identities passed\n";
    return 0;
}
