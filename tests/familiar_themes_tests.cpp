// The familiar themes (stage T4, phase 7): each floor sheet (and dark
// floor sheet) compiles with no diagnostics within the work bound and
// round-trips to identical bytes; each theme carries its id, is built
// once, passes every gated contrast pair in light, dark (macos-style) and
// high contrast, and resolves its own recipes, unlike the others'; the
// ids name the themes and nothing else.
// Disabled text and disabled boundaries are exempt, not gated.
// With GUI_FORMS_CONTRAST_REPORT_DIRECTORY=<path> it writes each theme's
// report as <path>/<id>.tsv, for the stage record.

#include "src/core/theme/contrast/theme_contrast.hpp"
#include "src/core/theme_language/diagnostics/theme_diagnostics.hpp"
#include "src/core/theme_language/source_text/theme_source_text.hpp"
#include "src/core/theme_language/syntax_tree/theme_syntax_tree.hpp"
#include "src/core/theme_language/tokenizer/theme_tokenizer.hpp"
#include "gui_forms/theme.hpp"
#include "gui_forms/engine/primitive_registry/primitive_registry.hpp"

#include <stxlib/optional.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <memory>
#include <span>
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
void require(bool condition, const std::string& message) {
    require(condition, message.c_str());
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

// Accent changes affect the room in Professional and the selection in
// Material. Neither a press nor a theme swap may turn high contrast into
// a textured surface.
void fusion_accent_placement() {
    const Color blue = Color::rgba(0, 122, 255);
    const Color host_blue = Color::rgba(0, 120, 212);
    const Color red = Color::rgba(236, 62, 72);
    const PerceptualThemeBuild room = build_gui_professional_theme({.accent = blue, .follows_host = false});
    const PerceptualThemeBuild alternate = build_gui_professional_theme({.accent = host_blue});
    const PerceptualThemeBuild warm = build_gui_professional_theme({.accent = red});
    const PerceptualThemeBuild key = build_gui_material_theme({.accent = blue, .follows_host = false});
    const PerceptualThemeBuild rose = build_gui_material_theme({.accent = red});
    for (const PerceptualThemeBuild* build : {&room, &alternate, &warm, &key, &rose}) {
        require((*build).build.theme && (*build).build.diagnostics.empty(), "a charted theme compiles cleanly");
        require((*(*build).build.theme).supports(ColourScheme::dark), "both schemes are present");
    }
    const std::size_t back = static_cast<std::size_t>(DepthLayer::back);
    const std::size_t rest = static_cast<std::size_t>(DepthState::rest);
    require(room.light.plates[back][rest].ground == warm.light.plates[back][rest].ground &&
                room.light.accent == warm.light.accent, "the Professional reading keeps a neutral window and a fixed action");
    require(key.light.plates[back][rest].ground == rose.light.plates[back][rest].ground &&
                key.dark.focus != rose.dark.focus, "the Material reading changes the focus hue on the same ground");
    require(key.light.seed_accent == blue && room.report.find("#326cb4") != std::string::npos,
            "the report distinguishes the requested accent from the calibrated family");
    const Theme& cool_frame = *room.build.theme;
    const Theme& warm_frame = *warm.build.theme;
    const Theme& cool_hint = *key.build.theme;
    const Theme& warm_hint = *rose.build.theme;
    const ControlVisualContext normal{};
    ControlVisualContext selected{};
    selected.selected = true;
    require(!cool_frame.definition().accent_seeding.follows_host && !cool_hint.definition().accent_seeding.follows_host,
            "a manual seed does not follow subsequent host changes");
    require(cool_frame.resolve(ControlVisualRole::window, normal) ==
                (*alternate.build.theme).resolve(ControlVisualRole::window, normal),
            "two host blues choose the same frame");
    require(cool_frame.resolve(ControlVisualRole::window, normal) == warm_frame.resolve(ControlVisualRole::window, normal),
            "Professional leaves the window alone");
    const stxlib::Optional<ThemeRoleColours> cool_rail = cool_frame.application_role("rail-start", MediaFacts{});
    const stxlib::Optional<ThemeRoleColours> warm_rail = warm_frame.application_role("rail-start", MediaFacts{});
    require(cool_rail.present() && warm_rail.present() &&
                (*cool_rail.value()).foreground != (*warm_rail.value()).foreground,
            "the accent colours the rail");
    require(cool_frame.resolve(ControlVisualRole::selection, selected) ==
                warm_frame.resolve(ControlVisualRole::selection, selected), "Professional keeps its row recipe across command colours");
    require(cool_hint.resolve(ControlVisualRole::window, normal).material == warm_hint.resolve(ControlVisualRole::window, normal).material,
            "Material keeps its backplane");
    require(cool_hint.resolve(ControlVisualRole::selection, selected) !=
                warm_hint.resolve(ControlVisualRole::selection, selected), "Material changes selection");
    ControlVisualContext pressed{};
    pressed.surface = ControlSurfaceState::pressed;
    ControlVisualContext contrast{};
    contrast.high_contrast = true;
    for (ControlVisualRole family : {ControlVisualRole::button, ControlVisualRole::accent_button,
                                     ControlVisualRole::editor, ControlVisualRole::choice}) {
        const SurfaceMaterial& face = cool_hint.resolve(family, normal).material;
        const bool well = family == ControlVisualRole::editor || family == ControlVisualRole::choice;
        const MaterialRimReliefMode expected = well ? MaterialRimReliefMode::sunk : MaterialRimReliefMode::outer_raised;
        require(face.rim_relief && (*face.rim_relief).mode == expected,
                "fixed keys have a raised rim, input wells carry it inside");
        require(!cool_hint.resolve(family, contrast).material.rim_relief, "high contrast drops the dots");
    }
    const SurfaceMaterial& held = cool_hint.resolve(ControlVisualRole::button, pressed).material;
    require(held.rim_relief && (*held.rim_relief).mode == MaterialRimReliefMode::outer_sunk,
            "a press reverses the contact cue");
    require(!cool_hint.resolve(ControlVisualRole::panel, normal).material.rim_relief, "no rim on panel stock");
}

// Composition contracts of the actual sheets. Resolve the named part
// over its family floor just as a control would, independent of a host.
SurfaceMaterial surface_of(const Theme& theme, std::string_view control, std::string_view name, PartRole role,
                           ControlVisualRole family, ControlVisualContext context) {
    CompiledThemeRules::PartFacts facts{};
    facts.control_type = control;
    facts.part = name;
    facts.role = role;
    facts.family = control_visual_role_name(family);
    facts.media.dark_scheme = context.dark;
    if (context.defaulted) {
        facts.states.insert(AnatomyState::preselect);
    }
    if (context.selected) {
        const AnatomyState state = family == ControlVisualRole::selection ? AnatomyState::selected : AnatomyState::checked;
        facts.states.insert(state);
    }
    if (context.surface == ControlSurfaceState::hot || context.surface == ControlSurfaceState::pressed) {
        facts.states.insert(AnatomyState::hot);
    }
    if (context.surface == ControlSurfaceState::pressed) {
        facts.states.insert(AnatomyState::pressed);
    }
    const CompiledThemeRules::Resolution applied = theme.engine().rules().resolve(facts);
    require(applied.materials_authored, "a stock control has the expected part treatment");
    const SurfaceMaterial& floor = theme.resolve(family, context).material;
    SurfaceMaterial result{};
    assemble_material(floor, applied.materials, Size{17.0, 17.0}, result);
    return result;
}

void fusion_press_and_edges() {
    const Theme& room = *familiar_theme_build(FamiliarTheme::gui_professional).theme;
    const Theme& ground = *familiar_theme_build(FamiliarTheme::gui_material).theme;
    for (const bool dark : {false, true}) {
        const ControlVisualContext normal{.dark = dark};
        const ControlVisualContext held{.surface = ControlSurfaceState::pressed, .dark = dark};
        const SurfaceMaterial print = surface_of(ground, "picture_box", "face", PartRole::face,
                                                 ControlVisualRole::editor, normal);
        require(!print.rim_relief && print.shadows.empty(), "a passive picture has no Material contact band");
        for (const ControlVisualRole role : {ControlVisualRole::button, ControlVisualRole::accent_button}) {
            const SurfaceMaterial& face = room.resolve(role, normal).material;
            const SurfaceMaterial& depressed = room.resolve(role, held).material;
            require(!face.shadows.empty() && !face.shadows.front().inset && !depressed.shadows.empty() &&
                        depressed.shadows.front().inset,
                    "the button's exterior shadow becomes an interior shade when pressed");
            const std::size_t stops = !dark && role == ControlVisualRole::button ? 3U : 4U;
            require(face.fills.size() == 1U && depressed.fills.size() == 1U &&
                        face.fills.front().stops.size() == stops && depressed.fills.front().stops.size() == stops,
                    "silver keys use a gradual roll, the primary key keeps its split reflection");
        }
        for (const std::string_view id : {"h_scroll_bar", "v_scroll_bar"}) {
            const ControlVisualContext over{.surface = ControlSurfaceState::hot, .dark = dark};
            const SurfaceMaterial resting = surface_of(ground, id, "thumb", PartRole::thumb, ControlVisualRole::button, normal);
            const SurfaceMaterial pointed = surface_of(ground, id, "thumb", PartRole::thumb, ControlVisualRole::button, over);
            const SurfaceMaterial moving = surface_of(ground, id, "thumb", PartRole::thumb, ControlVisualRole::button, held);
            require(resting.fills != pointed.fills && moving.fills != pointed.fills && moving.fills != resting.fills,
                    "a held Material thumb is distinct from both hover and rest in each scheme");
            const SurfaceMaterial key = surface_of(room, id, "increment_arrow", PartRole::actuator,
                                                   ControlVisualRole::button, normal);
            const SurfaceMaterial other = surface_of(room, id, "decrement_arrow", PartRole::actuator,
                                                     ControlVisualRole::button, normal);
            const SurfaceMaterial thumb = surface_of(room, id, "thumb", PartRole::thumb,
                                                     ControlVisualRole::button, normal);
            require(key.border == thumb.border && key.keylines == thumb.keylines && key == other &&
                        std::abs(key.corner_radius - thumb.corner_radius) < 0.001 &&
                        std::abs(thumb.corner_radius - 2.0) < 0.001,
                    "both arrow backs and the silver thumb share a frame, corners and keylines");
            require(key.fills.size() == 1U && key.fills.front().stops.size() == 5U &&
                        thumb.fills.size() == 1U && thumb.fills.front().stops.size() == 3U,
                    "only the arrow uses the five-stop Messenger reflection");
            const SurfaceMaterial drag = surface_of(room, id, "thumb", PartRole::thumb, ControlVisualRole::button, held);
            const SurfaceMaterial press = surface_of(room, id, "increment_arrow", PartRole::actuator,
                                                     ControlVisualRole::button, held);
            require(drag.fills != thumb.fills && drag.fills == press.fills &&
                        !drag.fills.empty() && drag.fills.front().kind == MaterialFillKind::linear_gradient,
                    "the pressed key and dragged thumb retain the same transverse reflection");
        }
        const ControlVisualContext checked{.selected = true, .dark = dark};
        const ControlVisualContext hovered{.surface = ControlSurfaceState::hot, .selected = true, .dark = dark};
        const ControlVisualContext down{.surface = ControlSurfaceState::pressed, .selected = true, .dark = dark};
        const SurfaceMaterial raised = surface_of(ground, "ribbon", "command_face", PartRole::face,
                                                  ControlVisualRole::menu_item, hovered);
        const SurfaceMaterial pushed = surface_of(ground, "ribbon", "command_face", PartRole::face,
                                                  ControlVisualRole::menu_item, down);
        require(raised.rim_relief && pushed.rim_relief &&
                    (*raised.rim_relief).mode == MaterialRimReliefMode::outer_raised &&
                    (*pushed.rim_relief).mode == MaterialRimReliefMode::outer_sunk,
                "a checked Material command keeps its contact band through a press");
        const ControlVisualContext hot_key{.surface = ControlSurfaceState::hot, .dark = dark};
        for (const std::string_view part : {"increment_arrow", "decrement_arrow"}) {
            const SurfaceMaterial rest = surface_of(ground, "numeric_up_down", part, PartRole::actuator,
                                                    ControlVisualRole::button, normal);
            const SurfaceMaterial hot = surface_of(ground, "numeric_up_down", part, PartRole::actuator,
                                                   ControlVisualRole::button, hot_key);
            const SurfaceMaterial press = surface_of(ground, "numeric_up_down", part, PartRole::actuator,
                                                     ControlVisualRole::button, held);
            require(rest.fills != hot.fills && hot.fills != press.fills && !press.rim_relief,
                    "a spin key moves independently inside its editor's rim");
        }
        for (const Theme* theme : {&ground, &room}) {
            const SurfaceMaterial rest = surface_of(*theme, "check_box", "well", PartRole::well,
                                                     ControlVisualRole::choice, checked);
            const SurfaceMaterial hot = surface_of(*theme, "check_box", "well", PartRole::well,
                                                    ControlVisualRole::choice, hovered);
            const SurfaceMaterial pressed = surface_of(*theme, "check_box", "well", PartRole::well,
                                                        ControlVisualRole::choice, down);
            require(rest != hot && hot != pressed && rest != pressed,
                    "a checked box responds to hover and pressure before the value changes");
        }
    }
}

// A single interaction contract covers light, Night, Depth and Color.
// Compare the material assigned to each part, not a Gallery page's paint.
void merged_controls() {
    for (const GuiThemeMode mode : {GuiThemeMode::depth, GuiThemeMode::color}) {
        const PerceptualThemeBuild build = build_gui_theme({.follows_host = false, .mode = mode});
        require(build.build.theme && build.build.diagnostics.empty(), "the merged control study compiles");
        const Theme& theme = *build.build.theme;
        for (const bool dark : {false, true}) {
            const ControlVisualContext rest{.dark = dark};
            const ControlVisualContext hot{.surface = ControlSurfaceState::hot, .dark = dark};
            const ControlVisualContext held{.surface = ControlSurfaceState::pressed, .dark = dark};
            const ControlVisualContext primary{.defaulted = true, .dark = dark};
            const ControlVisualContext pressed{.surface = ControlSurfaceState::pressed, .defaulted = true, .dark = dark};
            const SurfaceMaterial& seat = theme.resolve(ControlVisualRole::editor, rest).material;
            const SurfaceMaterial& key = theme.resolve(ControlVisualRole::button, rest).material;
            require(!seat.rim_relief && !key.rim_relief && !seat.shadows.empty() &&
                        seat.shadows.back().inset && seat.shadows.back().offset.y >= 2.0,
                    "a text field is recessed and a window button has no stipple");
            const SurfaceMaterial raised = surface_of(theme, "button", "face", PartRole::face,
                                                       ControlVisualRole::button, primary);
            const SurfaceMaterial sunk = surface_of(theme, "button", "face", PartRole::face,
                                                     ControlVisualRole::button, pressed);
            require(!raised.shadows.empty() && !raised.shadows.front().inset &&
                        raised.shadows.front().offset.y >= 3.0 && !sunk.shadows.empty() && sunk.shadows.front().inset,
                    "the default casts a long shadow until it is pressed");
            const ControlVisualContext selected{.selected = true, .dark = dark};
            for (const std::string_view editor : {"text_box", "rich_text_box", "content_text_editor"}) {
                const SurfaceMaterial range = surface_of(theme, editor, "selection", PartRole::selection,
                                                         ControlVisualRole::selection, selected);
                require(range.fills.size() == 1U && range.fills.front().stops.empty() &&
                            range.fills.front().color.alpha > 0U && range.fills.front().color.alpha < 255U &&
                            range.border.absent() && range.shadows.empty() && range.keylines.empty(),
                        "text selections are continuous and let existing ink show through");
            }
            CompiledThemeRules::PartFacts band{};
            band.control_type = "text_box";
            band.family = "selection";
            band.role = PartRole::selection;
            band.part = "selection";
            band.states.insert(AnatomyState::selected);
            band.media.dark_scheme = dark;
            CompiledThemeRules::PartFacts popup{};
            popup.control_type = "menu_strip";
            popup.family = "menu_item";
            popup.role = PartRole::face;
            popup.part = "menu_item";
            popup.states.insert(AnatomyState::hot);
            popup.media.dark_scheme = dark;
            const CompiledThemeRules::Resolution hover = theme.engine().rules().resolve(popup);
            const std::string_view treatment = mode == GuiThemeMode::depth ? "dithered_plate" : "material";
            require(hover.primitive != nullptr && (*hover.primitive).descriptor().name == treatment,
                    "menu text sits over the list field, never a ribbon bulge");
            const CompiledThemeRules::Resolution letters = theme.engine().rules().resolve(band);
            require(letters.primitive == nullptr || (*letters.primitive).descriptor().name == "material",
                    "a selected text run has no dither");
            band.control_type = "list_box";
            band.part = "row";
            const CompiledThemeRules::Resolution row = theme.engine().rules().resolve(band);
            require(row.primitive != nullptr && (*row.primitive).descriptor().name == "material",
                    "a committed selection has a steady ground in both modes");
            const SurfaceMaterial choice = surface_of(theme, "list_box", "row", PartRole::selection,
                                                      ControlVisualRole::selection, selected);
            require(choice.fills.size() == 1U && choice.fills.front().stops.empty() &&
                        choice.fills.front().color.alpha > 0U, "the selected row stays visible");
            band.states = {};
            band.states.insert(AnatomyState::hot);
            const CompiledThemeRules::Resolution candidate = theme.engine().rules().resolve(band);
            require(candidate.primitive != nullptr && (*candidate.primitive).descriptor().name == treatment,
                    "only the candidate takes the pointer treatment");
            if (!dark) {
                const SurfaceMaterial help = surface_of(theme, "ribbon", "help_button", PartRole::actuator,
                                                        ControlVisualRole::button, rest);
                const SurfaceMaterial over = surface_of(theme, "ribbon", "help_button", PartRole::actuator,
                                                        ControlVisualRole::button, hot);
                const SurfaceMaterial down = surface_of(theme, "ribbon", "help_button", PartRole::actuator,
                                                        ControlVisualRole::button, held);
                require(help.fills.size() == 1U && help.fills.front().stops.size() >= 4U &&
                            help.fills != over.fills && over.fills != down.fills,
                        "the small Help key carries the reflection and responds to the pointer");
                const SurfaceMaterial tab = surface_of(theme, "ribbon", "tab", PartRole::face,
                                                       ControlVisualRole::menu_item, rest);
                // Depth lays a fading shadow over solid paper. Color
                // grades the paper directly. In both, the top is darker.
                require(!tab.fills.empty() && tab.fills.back().stops.size() >= 2U,
                        "the top layer of the closed tab is a gradient");
                const std::vector<GradientStop>& shade = tab.fills.back().stops;
                if (mode == GuiThemeMode::depth) {
                    require(tab.fills.size() == 2U && tab.fills.front().color == Color::rgba(155, 182, 218) &&
                                shade.front().color == Color::rgba(34, 70, 116, 38) && shade.back().color.alpha == 0U,
                            "the closed tab has the original blue paper and a fading upper shade");
                } else {
                    require(shade.front().color.green < shade.back().color.green,
                            "Color also darkens the top of the closed tab");
                }
            }
            const SurfaceMaterial slider = surface_of(theme, "track_bar", "thumb", PartRole::thumb,
                                                       ControlVisualRole::button, rest);
            for (const ControlVisualContext active : {hot, held}) {
                const SurfaceMaterial moving = surface_of(theme, "track_bar", "thumb", PartRole::thumb,
                                                           ControlVisualRole::button, active);
                require(slider.fills == moving.fills && slider.border == moving.border &&
                            slider.keylines == moving.keylines && moving.shadows.empty() && !moving.rim_relief,
                        "the wedge keeps its light, colour and edge while moving");
            }
            if (mode == GuiThemeMode::color) {
                const SurfaceMaterial white = surface_of(theme, "button", "face", PartRole::face,
                                                          ControlVisualRole::button, rest);
                require(white.fills.size() == 1U && white.fills.front().stops.empty() && white.keylines.empty() &&
                            !white.rim_relief && !white.shadows.empty(), "Color has one flat Material face");
                if (!dark) {
                    require(white.fills.front().color == Color::rgba(255, 254, 253),
                            "the restored face is the warm white of Material");
                }
            }
            for (const std::string_view bar : {"h_scroll_bar", "v_scroll_bar"}) {
                const SurfaceMaterial well = surface_of(theme, bar, "track", PartRole::track,
                                                         ControlVisualRole::editor, rest);
                const SurfaceMaterial thumb = surface_of(theme, bar, "thumb", PartRole::thumb,
                                                          ControlVisualRole::button, rest);
                require(well.fills.size() == 1U && well.fills.front().stops.size() >= 3U &&
                            well.fills != thumb.fills, "the tray receives its own cross light");
                if (dark && mode == GuiThemeMode::depth) {
                    require(key.fills.size() == 1U && thumb.fills.size() == 1U &&
                                key.fills.front().stops == thumb.fills.front().stops &&
                                key.fills.front().stops.size() == 4U &&
                                key.fills.front().stops.front().color == Color::rgba(88, 100, 128, 235),
                            "both Night thumbs take the four smoke stops of the PlaySuite capsule");
                }
                for (const std::string_view end : {"increment_arrow", "decrement_arrow"}) {
                    const SurfaceMaterial plain = surface_of(theme, bar, end, PartRole::actuator,
                                                             ControlVisualRole::button, rest);
                    const SurfaceMaterial over = surface_of(theme, bar, end, PartRole::actuator,
                                                            ControlVisualRole::button, hot);
                    require(plain.border.absent() && plain.keylines.empty() && plain.shadows.empty() &&
                                over.fills != plain.fills && over.border.present(),
                            "each arrow target lies flush until the pointer reaches it");
                }
            }
        }
    }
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
        const std::string_view dark_sheet = familiar_theme_dark_floor_sheet(which);
        // One counter includes both floor evaluations plus the parts.
        // Charge it against the two bounded floor inputs, as a single
        // light-only theme can spend only its light floor's budget.
        const std::uint64_t floor_bytes = static_cast<std::uint64_t>(sheet.size()) + dark_sheet.size();
        const std::uint64_t limit = floor_bytes * operations_per_byte_bound;
        std::cout << id << " compile work " << build.compile_operations << " of " << limit << '\n';
        require(build.compile_operations > 0U, "the compiler's work is counted");
        require(build.compile_operations <= limit, "the compile stays within its work bound");
        round_trip(id, sheet);
        if (!dark_sheet.empty()) round_trip(id, dark_sheet);
        const bool dark = (*build.theme).definition().dark_variant == ThemeDarkVariant::authored;
        require(dark == !dark_sheet.empty(), "exactly a theme with a dark sheet has an authored dark variant");
        require((*build.theme).supports(ColourScheme::dark) == dark,
                "exactly a theme with a dark sheet offers the dark colour scheme");
    }
    require(!familiar_theme_dark_floor_sheet(FamiliarTheme::macos_style).empty(), "macos-style has a dark sheet");
    require(familiar_theme_named("gui-forms").absent(), "the compatibility base is outside the familiar enumeration");
    // The stock Windows-familiar theme is a familiar one, light and dark
    // (owner, 2026-11-10).
    require(familiar_theme_named("windows-professional") == stxlib::Optional<gui_forms::FamiliarTheme>::of(FamiliarTheme::windows_professional),
            "windows-professional is the stock Windows-familiar theme");
    require(!familiar_theme_dark_floor_sheet(FamiliarTheme::windows_professional).empty(),
            "windows-professional has a dark sheet");
    require(familiar_theme_id(FamiliarTheme::count).empty(), "count names no theme");
}

void actuator_materials() {
    const std::shared_ptr<const Theme> depth = default_theme();
    const ControlVisualContext normal{};
    const ControlVisualContext hot{.surface = ControlSurfaceState::hot};
    const ControlVisualContext down{.surface = ControlSurfaceState::pressed};
    const SurfaceMaterial reference = surface_of(*depth, "combo_box", "drop_down", PartRole::actuator,
                                                  ControlVisualRole::choice, normal);
    require(reference.fills.size() == 1U && reference.fills.front().stops.size() == 4U &&
                reference.fills.front().stops[2].color == Color::rgba(190U, 215U, 250U) &&
                !reference.keylines.empty(), "the well's end key retains its blue waist and inner light");
    struct EndKey final {
        std::string_view control;
        std::string_view part;
        ControlVisualRole family;
    };
    constexpr std::array<EndKey, 8> keys{{
        {"combo_box", "drop_down", ControlVisualRole::choice},
        {"checked_combo_box", "actuator", ControlVisualRole::choice},
        {"lookup_combo_box", "actuator", ControlVisualRole::choice},
        {"popup_container_box", "actuator", ControlVisualRole::choice},
        {"date_time_picker", "drop_down", ControlVisualRole::choice},
        {"flags_value_editor", "drop_down", ControlVisualRole::choice},
        {"numeric_up_down", "increment_arrow", ControlVisualRole::button},
        {"domain_up_down", "down_arrow", ControlVisualRole::button}
    }};
    for (const EndKey& key : keys) {
        const SurfaceMaterial rest = surface_of(*depth, key.control, key.part, PartRole::actuator, key.family, normal);
        const SurfaceMaterial hover = surface_of(*depth, key.control, key.part, PartRole::actuator, key.family, hot);
        const SurfaceMaterial held = surface_of(*depth, key.control, key.part, PartRole::actuator, key.family, down);
        require(rest.fills == reference.fills && rest.keylines == reference.keylines &&
                    rest.fills != hover.fills && hover.fills != held.fills &&
                    !held.shadows.empty() && held.shadows.front().inset,
                "all end keys share the same material and reverse its relief on press");
    }
    const SurfaceMaterial upper = surface_of(*depth, "date_time_picker", "increment_arrow", PartRole::actuator,
                                             ControlVisualRole::choice, normal);
    const SurfaceMaterial lower = surface_of(*depth, "date_time_picker", "decrement_arrow", PartRole::actuator,
                                             ControlVisualRole::choice, normal);
    require(upper.corner_radii.present() && lower.corner_radii.present() &&
                (*upper.corner_radii.value()).bottom_right == 0.0 && (*upper.corner_radii.value()).top_right == 4.0 &&
                (*lower.corner_radii.value()).top_right == 0.0 && (*lower.corner_radii.value()).bottom_right == 4.0,
            "a split key has a square seam and only two exposed corners");
}

// Compare real stock parts: an operation, a latched value and a
// quantity use the chart. The ground and the movable marker keep their
// own values. Test both schemes with two blue hints and a green one.
void accent_boundaries() {
    const PerceptualThemeBuild first = build_gui_theme(
        {.accent = Color::rgba(0, 120, 212), .follows_host = false, .mode = GuiThemeMode::color});
    const PerceptualThemeBuild second = build_gui_theme(
        {.accent = Color::rgba(0, 122, 255), .follows_host = false, .mode = GuiThemeMode::color});
    const PerceptualThemeBuild fern = build_gui_theme(
        {.accent = Color::rgba(49, 133, 84), .follows_host = false, .mode = GuiThemeMode::color});
    require(first.build.diagnostics.empty() && second.build.diagnostics.empty() && fern.build.diagnostics.empty(),
            "all three chart samples compile cleanly");
    struct Sample final {
        std::string_view control;
        std::string_view part;
        PartRole role;
        ControlVisualRole family;
        bool checked;
    };
    constexpr std::array<Sample, 4> samples{{
        {"button", "face", PartRole::face, ControlVisualRole::accent_button, false},
        {"progress_bar", "fill", PartRole::fill, ControlVisualRole::progress, true},
        {"track_bar", "fill", PartRole::fill, ControlVisualRole::progress, true},
        {"toggle_switch", "track", PartRole::track, ControlVisualRole::choice, true},
    }};
    for (const bool dark : {false, true}) {
        const ControlVisualContext context{.dark = dark};
        const Theme& blue = *first.build.theme;
        const Theme& sky = *second.build.theme;
        const Theme& green = *fern.build.theme;
        require(blue.resolve(ControlVisualRole::window, context).material ==
                    green.resolve(ControlVisualRole::window, context).material,
                "a colour hint does not repaint the current window backdrop");
        for (const Sample& part : samples) {
            const ControlVisualContext state{.selected = part.checked, .dark = dark};
            const SurfaceMaterial a = surface_of(blue, part.control, part.part, part.role, part.family, state);
            const SurfaceMaterial b = surface_of(sky, part.control, part.part, part.role, part.family, state);
            const SurfaceMaterial c = surface_of(green, part.control, part.part, part.role, part.family, state);
            if (dark && part.family == ControlVisualRole::accent_button) {
                require(a.fills == b.fills && a.fills == c.fills && a.border != c.border,
                        "at night the primary button carries the hue in its rim");
            } else {
                require(a.fills == b.fills && a.fills != c.fills,
                        "Light actions and value fills in both schemes follow the chart");
            }
        }
        const SurfaceMaterial a = surface_of(blue, "track_bar", "thumb", PartRole::thumb, ControlVisualRole::button, context);
        const SurfaceMaterial b = surface_of(green, "track_bar", "thumb", PartRole::thumb, ControlVisualRole::button, context);
        require(a.fills == b.fills, "the marker stays neutral when the filled rail changes");
    }

    const Theme& blue = *first.build.theme;
    const Theme& green = *fern.build.theme;
    for (const ControlVisualRole family : {ControlVisualRole::button, ControlVisualRole::accent_button}) {
        for (const ControlSurfaceState surface : {ControlSurfaceState::normal, ControlSurfaceState::hot,
                                                  ControlSurfaceState::pressed}) {
            const ControlVisualContext state{.surface = surface, .dark = true};
            const SurfaceMaterial a = surface_of(blue, "button", "face", PartRole::face, family, state);
            const SurfaceMaterial b = surface_of(green, "button", "face", PartRole::face, family, state);
            require(!a.fills.empty() && a.fills == b.fills && a.border != b.border,
                    "the Night button pigment stays independent of the rim at rest, hot and down");
        }
    }
}

// Every named hue in the Gallery, two platform blues, and the extremes
// of the neutral fallback. Check the actual compiled floors, including
// the window images under transparent panels and the high-contrast pass.
void chart_contrast() {
    constexpr std::array<Color, 15> hints{{
        Color::rgba(50, 108, 180), Color::rgba(80, 96, 177), Color::rgba(133, 83, 166),
        Color::rgba(177, 69, 105), Color::rgba(183, 75, 65), Color::rgba(180, 99, 45),
        Color::rgba(171, 127, 34), Color::rgba(115, 137, 54), Color::rgba(49, 133, 84),
        Color::rgba(23, 127, 122), Color::rgba(28, 124, 157), Color::rgba(0, 122, 255),
        Color::rgba(0, 120, 212), Color::rgba(0, 0, 0), Color::rgba(255, 255, 255)}};
    std::size_t failed = 0U;
    std::size_t passed = 0U;
    std::vector<ContrastRow> rows{};
    for (const Color hint : hints) {
        const PerceptualThemeBuild room = build_gui_professional_theme({.accent = hint, .follows_host = false});
        const PerceptualThemeBuild key = build_gui_material_theme({.accent = hint, .follows_host = false});
        const PerceptualThemeBuild depth = build_gui_theme({.accent = hint, .follows_host = true});
        const PerceptualThemeBuild color = build_gui_theme(
            {.accent = hint, .follows_host = false, .mode = GuiThemeMode::color});
        require(depth.build.theme && color.build.theme, "both treatments compile");
        require((*depth.build.theme).id() == "gui-theme" && (*color.build.theme).id() == "gui-theme",
                "Depth and Color belong to one package");
        require((*depth.build.theme).structure() == (*color.build.theme).structure(),
                "interaction treatments preserve geometry and pressure");
        const Theme& fixed = *depth.build.theme;
        const stxlib::Optional<ThemeRoleColours> rail = fixed.application_role("rail-start", MediaFacts{});
        const stxlib::Optional<ThemeRoleColours> face = fixed.application_role("choice-shade", MediaFacts{});
        require(rail.present() && face.present() && (*rail.value()).foreground == Color::rgba(147, 173, 208) &&
                    (*face.value()).foreground == Color::rgba(255, 223, 140) &&
                    !fixed.definition().accent_seeding.follows_host,
                "Depth uses its own blue and gold even with a host hint");
        require(!fixed.structure().geometry.selection_follows_pointer &&
                    !(*color.build.theme).structure().geometry.selection_follows_pointer,
                "the selected face persists when a different item becomes hot");
        for (const PerceptualThemeBuild* build : {&room, &key, &depth, &color}) {
            const FamiliarThemeBuild& result = (*build).build;
            require(result.theme && result.diagnostics.empty(), "each accent compiles without warnings");
            const Theme& theme = *result.theme;
            rows.clear();
            detail::measure_theme_contrast(theme, rows);
            const detail::ContrastCounts counts = detail::count_contrast_verdicts(rows);
            require(counts.passed > 0U && counts.not_measured == 0U, "each accent is fully measured");
            if (counts.failed != 0U) {
                std::cerr << theme.id() << " input " << static_cast<unsigned>(hint.red) << ' '
                          << static_cast<unsigned>(hint.green) << ' ' << static_cast<unsigned>(hint.blue) << '\n';
                failed += print_failures(theme.id(), rows);
            }
            passed += counts.passed;
        }
    }
    std::cout << "charted accents " << passed << " pass, " << failed << " fail\n";
    require(failed == 0U, "every charted accent meets each contrast minimum");
}

// Light, dark (for a theme with a dark sheet) and high contrast: every
// gated pair meets its minimum. A light-only theme is not measured dark:
// its dark rows are its light ones.
void each_theme_contrast() {
    const char* const directory = std::getenv("GUI_FORMS_CONTRAST_REPORT_DIRECTORY");
    std::size_t failed = 0U;
    for (const BuiltInTheme& entry : built_in_themes()) {
        std::vector<ContrastRow> rows{};
        detail::measure_theme_contrast(*built_in_theme(entry.id), rows);
        require(!rows.empty(), "the theme's contrast is measured");
        failed += print_failures(entry.id, rows);
        const detail::ContrastCounts counts = detail::count_contrast_verdicts(rows);
        std::cout << entry.id << " contrast: " << counts.passed << " pass, " << counts.failed
                  << " fail, " << counts.exempt << " exempt, " << counts.not_measured
                  << " not measured\n";
        if (directory != nullptr && directory[0] != '\0') write_report(entry.id, rows, directory);
    }
    require(failed == 0U, "every gated pair of every built-in theme meets its minimum");
}

// Each theme's button rests on its own face, unlike the default theme's
// and the other familiar themes'.
void each_theme_is_its_own() {
    const ControlVisualContext resting{};
    std::vector<ControlVisualRecipe> buttons{};
    for (const BuiltInTheme& entry : built_in_themes()) {
        const std::shared_ptr<const Theme> theme = built_in_theme(entry.id);
        buttons.push_back((*theme).resolve(ControlVisualRole::button, resting));
    }
    const ControlVisualRecipe& own = (*gui_forms_theme()).resolve(ControlVisualRole::button, resting);
    for (std::size_t index = 0U; index < buttons.size(); ++index) {
        require(!(buttons[index] == own), "the prototype remains distinct from current buttons");
        for (std::size_t other = index + 1U; other < buttons.size(); ++other) {
            require(!(buttons[index] == buttons[other]), "no two built-in themes share a button");
        }
    }
    const ControlVisualRecipe& classic =
        (*familiar_theme(FamiliarTheme::classic)).resolve(ControlVisualRole::button, resting);
    require(classic.material.keylines.size() == 4U, "classic's button is bevelled by four inner lines");
    require(classic.dotted_focus, "classic's focus ring is dotted");
    const ControlVisualRecipe& flat =
        (*familiar_theme(FamiliarTheme::modern_flat)).resolve(ControlVisualRole::button, resting);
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
    for (const BuiltInTheme& entry : built_in_themes()) {
        const std::shared_ptr<const Theme> theme = built_in_theme(entry.id);
        const ControlVisualRecipe& tool_tip = (*theme).resolve(ControlVisualRole::tool_tip, resting);
        require(tool_tip.text == black, "a built-in theme's tooltip text is black");
    }
    const ControlVisualRecipe& own = (*gui_forms_theme()).resolve(ControlVisualRole::tool_tip, resting);
    require(own.text == black, "the default theme's tooltip text is black");
}

// The registry is the theme folders (owner, 2026-12-16: the registry
// accumulates the themes from a directory, no list kept by hand): every
// folder in assets/themes holding a theme.json is registered once as a
// package and every package it registers is such a folder; every file in
// src/core/theme/built_in_themes registers its C++ theme once and every C++
// row is such a file; every current FamiliarTheme stands once; the order is the
// registrations' and manifests' order, then the ids; and each row builds its
// theme under its id with no diagnostics. A folder or file added or removed
// without the registry following fails here, whatever the count.
void registry_is_the_theme_folders(const std::filesystem::path& sources) {
    const std::filesystem::path folder = sources / "assets" / "themes";
    require(std::filesystem::is_directory(folder), "the theme folder is found under " + sources.string());
    std::vector<std::string> folders{};
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(folder)) {
        if (entry.is_directory() && std::filesystem::exists(entry.path() / "theme.json")) {
            const std::string id = entry.path().filename().string();
            if (id != "gui-material" && id != "gui-professional") {
                folders.push_back(id);
            }
            require(built_in_theme_named(id) != nullptr, "direct package lookup remains available");
        }
    }
    std::sort(folders.begin(), folders.end());
    const std::filesystem::path code_folder = sources / "src" / "core" / "theme" / "built_in_themes";
    require(std::filesystem::is_directory(code_folder), "the C++ theme folder is found under " + sources.string());
    std::vector<std::string> code_files{};
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(code_folder)) {
        if (entry.is_regular_file() && entry.path().extension() == ".cpp") {
            const std::string id = entry.path().stem().string();
            const BuiltInTheme* const registered = built_in_theme_named(id);
            require(registered != nullptr && !(*registered).packaged, "an explicit code registration is retained");
            if (id != "gui-forms" && familiar_theme_named(id).absent()) {
                code_files.push_back(id);
            }
        }
    }
    std::sort(code_files.begin(), code_files.end());
    const std::span<const BuiltInTheme> themes = built_in_themes();
    std::vector<std::string> packaged{};
    std::vector<std::string> coded{};
    std::vector<std::string> ids{};
    for (const BuiltInTheme& entry : themes) {
        ids.push_back(std::string(entry.id));
        if (entry.packaged) {
            packaged.push_back(std::string(entry.id));
        } else {
            coded.push_back(std::string(entry.id));
        }
        require(!entry.title.empty(), "every built-in theme has a title: " + std::string(entry.id));
        require(built_in_theme_named(entry.id) == &entry, "the id names its row: " + std::string(entry.id));
        const FamiliarThemeBuild& build = built_in_theme_build(entry);
        print_diagnostics(entry.id, build.diagnostics);
        require(build.diagnostics.empty() && build.theme != nullptr && (*build.theme).id() == entry.id,
                "every built-in theme builds under its id with no diagnostics: " + std::string(entry.id));
        require(&built_in_theme_build(entry) == &build, "each built-in theme is built once: " + std::string(entry.id));
    }
    std::sort(packaged.begin(), packaged.end());
    require(packaged == folders, "the registry's packages are exactly the folders in assets/themes");
    std::sort(coded.begin(), coded.end());
    require(coded == code_files, "the registry's C++ themes are exactly the files in src/core/theme/built_in_themes");
    std::vector<std::string> unique = ids;
    std::sort(unique.begin(), unique.end());
    require(std::adjacent_find(unique.begin(), unique.end()) == unique.end(), "no theme is registered twice");
    for (std::size_t index = 0U; index < familiar_theme_count; ++index) {
        const std::string id(familiar_theme_id(static_cast<FamiliarTheme>(index)));
        const bool current = id == "gui-theme";
        const std::ptrdiff_t expected = current ? 1 : 0;
        if (id != "lodestone" && id != "candy") {
            require(built_in_theme(id) == familiar_theme(static_cast<FamiliarTheme>(index)),
                    "the explicit id preserves the familiar theme: " + id);
        }
        require(std::count(ids.begin(), ids.end(), id) == expected, "stock and compatibility entries: " + id);
    }
    for (std::size_t index = 1U; index < themes.size(); ++index) {
        const BuiltInTheme& before = themes[index - 1U];
        const BuiltInTheme& after = themes[index];
        require(before.order < after.order || (before.order == after.order && before.id < after.id),
                "the registry lists its themes by order, then id");
    }
    for (const std::string_view id : {"euclid", "nacre", "lodestone", "candy"}) {
        require(built_in_theme_named(id) == nullptr, "retired looks must not be offered by the registry");
    }
    require(themes.size() == 1U && themes.front().id == "gui-theme" && themes.front().title == "GUI.Theme",
            "one theme offers both interaction modes");
    require(default_theme() == built_in_theme("gui-theme") && default_compiled_theme() == default_theme(),
            "an unstyled window and the explicit package share the same build");
    require(built_in_theme("gui-forms") == gui_forms_theme() &&
                built_in_theme("gui-prototype") == gui_forms_theme(), "the retired prototype keeps both explicit spellings");
}

} // namespace

int main(int argument_count, char** arguments) {
    if (argument_count != 2) {
        std::cerr << "usage: gui_forms_familiar_themes_tests <gui_forms source directory>\n";
        return 1;
    }
    registry_is_the_theme_folders(std::filesystem::path(arguments[1]));
    each_theme_builds();
    fusion_accent_placement();
    fusion_press_and_edges();
    merged_controls();
    actuator_materials();
    accent_boundaries();
    chart_contrast();
    each_theme_contrast();
    each_theme_is_its_own();
    each_light_tooltip_is_black();
    std::cout << "familiar themes: builds, round trips, contrast and identities passed\n";
    return 0;
}
