// The forced high-contrast pass (T2 plan, phase E4): the derived
// high-contrast records equal, for every existing family and surface state,
// selected or not, the records the professional theme authored by hand
// before E4 (reproduced below as the reference); the pass keeps a family's
// geometry and cues and drops gradients, images, keylines, per-edge borders
// and shadows; Theme::create replaces authored high-contrast records; and in
// a host's palette every colour any record or remapped colour draws is one
// of that palette's.

#include "gui_forms/theme.hpp"
#include "gui_forms/theme/familiar_themes/familiar_themes.hpp"
#include "gui_forms/theme/gui_forms_theme/gui_forms_theme.hpp"
#include "support/theme_definition_heap.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << "gui_forms_theme_high_contrast_tests: " << message << '\n';
    std::exit(1);
}

// -- the hand-authored records, as theme.cpp wrote them before E4 ---------------
// Since T4 phase 5d a derived record's muted text is its text and its focus
// ring is the palette's focus cue (cyan; the selection ink on an inverse
// plate): the hand-authored muted text and ring failed the 7:1 and 3:1
// gates. reference_high_contrast applies that over the old records.

SurfaceMaterial reference_surface(Color top, Color bottom, Color border, double radius) {
    SurfaceMaterial result;
    if (top == bottom) {
        result.fills = {MaterialFillLayer::solid(top)};
    } else {
        result.fills = {MaterialFillLayer::linear({0.0, 0.0}, {0.0, 1.0}, {{0.0, top}, {1.0, bottom}})};
    }
    result.border.set(MaterialBorder{border, 1.0});
    result.corner_radius = radius;
    return result;
}

ControlVisualRecipe reference_recipe(Color top, Color bottom, Color border, Color text, double radius) {
    ControlVisualRecipe result;
    result.material = reference_surface(top, bottom, border, radius);
    result.text = text;
    result.muted_text = Color::rgba(118, 128, 138);
    result.glyph = text;
    result.focus_ring = Color::rgba(31, 104, 185);
    result.default_ring = Color::rgba(20, 75, 145);
    return result;
}

using StateRecipes = std::array<ControlVisualRecipe, control_surface_state_count>;

std::size_t at(ControlSurfaceState state) {
    const std::size_t index = static_cast<std::size_t>(state);
    return index;
}

StateRecipes reference_high_contrast(double radius) {
    const Color black = Color::rgba(0, 0, 0);
    const Color white = Color::rgba(255, 255, 255);
    const ControlVisualRecipe normal = reference_recipe(black, black, white, white, radius);
    const ControlVisualRecipe hot = reference_recipe(black, black, Color::rgba(0, 255, 255), white, radius);
    const ControlVisualRecipe pressed = reference_recipe(white, white, Color::rgba(255, 255, 0), black, radius);
    StateRecipes result{};
    result.fill(normal);
    result[at(ControlSurfaceState::hot)] = hot;
    result[at(ControlSurfaceState::pressed)] = pressed;
    result[at(ControlSurfaceState::pending)] = hot;
    result[at(ControlSurfaceState::invalid)] =
        reference_recipe(black, black, Color::rgba(255, 96, 96), white, radius);
    result[at(ControlSurfaceState::disabled)] =
        reference_recipe(black, black, Color::rgba(128, 128, 128), Color::rgba(160, 160, 160), radius);
    for (std::size_t state = 0; state < control_surface_state_count; ++state) {
        ControlVisualRecipe& record = result[state];
        record.muted_text = record.text;
        const bool inverse = state == at(ControlSurfaceState::pressed);
        record.focus_ring = inverse ? black : Color::rgba(0, 255, 255);
    }
    return result;
}

StateRecipes reference_high_contrast_selected(double radius) {
    StateRecipes result = reference_high_contrast(radius);
    for (ControlVisualRecipe& selected : result) {
        const Color state_border =
            selected.material.border.present() ? (*selected.material.border.value()).color : Color::rgba(255, 255, 0);
        selected.material =
            reference_surface(Color::rgba(255, 255, 255), Color::rgba(255, 255, 255), state_border, radius);
        selected.text = Color::rgba(0, 0, 0);
        selected.glyph = Color::rgba(0, 0, 0);
        selected.muted_text = Color::rgba(0, 0, 0);
        selected.focus_ring = Color::rgba(0, 0, 0);
    }
    return result;
}

// The dial and scrim fields of a derived record (row 2.5), which the records
// above predate: the scrim is the record's plate, opaque; an arc or needle is
// at least two units thick, as thick as the ordinary record's; and a needle
// is a plain line.
void apply_dial_and_scrim(ControlVisualRecipe& record, const ControlVisualRecipe& ordinary) {
    const Color plate = record.material.fills.front().color;
    record.scrim = Color::rgba(plate.red, plate.green, plate.blue, 255);
    record.stroke_width = std::max(ordinary.stroke_width, 2.0);
    record.needle_shape = NeedleShape::line;
    record.default_ring = (*record.material.border.value()).color;
}

// -- tests ---------------------------------------------------------------------

void derived_records_match_the_authored_ones() {
    const std::shared_ptr<const Theme> theme = Theme::create(*test_support::professional_definition());
    const ThemeDefinition& definition = (*theme).definition();
    std::size_t compared = 0U;
    for (std::size_t family = 0; family < control_visual_role_count; ++family) {
        const ControlRoleRecipes& role = definition.roles[family];
        const double radius = role.ordinary[at(ControlSurfaceState::normal)].material.corner_radius;
        StateRecipes expected = reference_high_contrast(radius);
        StateRecipes expected_selected = reference_high_contrast_selected(radius);
        const ControlVisualRole visual = static_cast<ControlVisualRole>(family);
        if (visual == ControlVisualRole::window || visual == ControlVisualRole::panel ||
            visual == ControlVisualRole::card || visual == ControlVisualRole::popup ||
            visual == ControlVisualRole::choice ||
            visual == ControlVisualRole::editor) {
            // A container, a choice or an editor never inverts (phase 5e): pressed is the plain
            // record inside the pressed edge, selected the state's record
            // inside the selection line.
            ControlVisualRecipe& pressed = expected[at(ControlSurfaceState::pressed)];
            pressed = reference_recipe(Color::rgba(0, 0, 0), Color::rgba(0, 0, 0), Color::rgba(255, 255, 0),
                                       Color::rgba(255, 255, 255), radius);
            pressed.muted_text = pressed.text;
            pressed.focus_ring = Color::rgba(0, 255, 255);
            for (std::size_t state = 0; state < control_surface_state_count; ++state) {
                expected_selected[state] = expected[state];
                (*expected_selected[state].material.border.value()).color = Color::rgba(0, 255, 255);
            }
        }
        for (std::size_t state = 0; state < control_surface_state_count; ++state) {
            apply_dial_and_scrim(expected[state], role.ordinary[state]);
            apply_dial_and_scrim(expected_selected[state], role.selected[state]);
        }
        for (std::size_t state = 0; state < control_surface_state_count; ++state) {
            require(role.high_contrast[state] == expected[state],
                    "every family's derived high-contrast record equals the hand-authored one");
            require(role.high_contrast_selected[state] == expected_selected[state],
                    "and so does every selected one");
            compared += 2U;
        }
    }
    require(compared == control_visual_role_count * control_surface_state_count * 2U,
            "all twelve families, seven states, ordinary and selected, are compared");
    ControlVisualContext context{};
    context.high_contrast = true;
    context.surface = ControlSurfaceState::pressed;
    const ControlVisualRecipe& resolved = (*theme).resolve(ControlVisualRole::button, context);
    ControlVisualRecipe expected_resolved = reference_high_contrast(3.0)[at(ControlSurfaceState::pressed)];
    apply_dial_and_scrim(expected_resolved,
                         definition.roles[static_cast<std::size_t>(ControlVisualRole::button)]
                             .ordinary[at(ControlSurfaceState::pressed)]);
    require(resolved == expected_resolved,
            "Theme::resolve serves the derived record");
}

void the_pass_keeps_geometry_and_drops_effects() {
    const std::unique_ptr<ThemeDefinition> held_definition = test_support::professional_definition();
    ThemeDefinition& definition = *held_definition;
    definition.id = "effects";
    ControlRoleRecipes& card = definition.roles[static_cast<std::size_t>(ControlVisualRole::card)];
    ControlVisualRecipe& ordinary = card.ordinary[at(ControlSurfaceState::hot)];
    ordinary.material.border.set(MaterialBorder{Color::rgba(1, 2, 3), 2.0});
    ordinary.material.corner_radius = 9.0;
    ordinary.material.shadows.push_back(MaterialShadow{});
    ordinary.material.keylines.push_back(MaterialKeyline{});
    ordinary.focus_width = 2.0;
    ordinary.visual_offset = Point{0.0, -1.0};
    // Authored high-contrast records are replaced by the pass.
    card.high_contrast[at(ControlSurfaceState::hot)].text = Color::rgba(9, 9, 9);
    const std::shared_ptr<const Theme> theme = Theme::create(definition);
    const ControlVisualRecipe& derived =
        (*theme).definition().roles[static_cast<std::size_t>(ControlVisualRole::card)]
            .high_contrast[at(ControlSurfaceState::hot)];
    require(derived.material.corner_radius == 9.0 && derived.material.border.present() &&
                (*derived.material.border.value()).width == 2.0 && derived.focus_width == 2.0 &&
                derived.visual_offset == Point{0.0, -1.0},
            "the pass keeps the shape, the edge width and the cues");
    require(derived.material.shadows.empty() && derived.material.keylines.empty() &&
                derived.material.fills.size() == 1U &&
                derived.material.fills[0] == MaterialFillLayer::solid(Color::rgba(0, 0, 0)) &&
                (*derived.material.border.value()).color == Color::rgba(0, 255, 255),
            "and draws one solid plate in one solid edge, without shadows or keylines");
    require(derived.text == Color::rgba(255, 255, 255), "an authored high-contrast record is replaced");
    const ControlRoleRecipes direct = derive_high_contrast_recipes(card, ControlVisualRole::card);
    require(direct.high_contrast[at(ControlSurfaceState::hot)] == derived,
            "derive_high_contrast_recipes is the pass Theme::create applies");
}

// A host palette whose eleven colours differ from each other and from
// GUI.Forms' own, so a colour drawn from anywhere else shows.
HighContrastPalette host_palette() {
    HighContrastPalette palette{};
    palette.window = Color::rgba(10, 20, 30);
    palette.window_text = Color::rgba(240, 230, 140);
    palette.button_face = Color::rgba(40, 0, 60);
    palette.button_text = Color::rgba(200, 255, 200);
    palette.highlight = Color::rgba(0, 120, 215);
    palette.highlight_text = Color::rgba(250, 250, 250);
    palette.gray_text = Color::rgba(110, 120, 130);
    palette.hot_light = Color::rgba(255, 128, 0);
    palette.pressed_edge = Color::rgba(250, 240, 10);
    palette.disabled_edge = Color::rgba(90, 90, 90);
    palette.invalid = Color::rgba(230, 70, 70);
    return palette;
}

bool in_palette(Color colour, const HighContrastPalette& palette) {
    const std::array<Color, 11> colours{palette.window,       palette.window_text,    palette.button_face,
                                        palette.button_text,  palette.highlight,      palette.highlight_text,
                                        palette.gray_text,    palette.hot_light,      palette.pressed_edge,
                                        palette.disabled_edge, palette.invalid};
    const bool found = std::find(colours.begin(), colours.end(), colour) != colours.end();
    return found;
}

// Every colour a high-contrast record draws: its plate (one solid fill),
// its edge, text, glyph, muted text, focus and default rings and opaque
// scrim, and no text shadow or text-over-fill colour of its own.
bool record_in_palette(const ControlVisualRecipe& record, const HighContrastPalette& palette) {
    bool fills = record.material.fills.size() == 1U;
    for (const MaterialFillLayer& fill : record.material.fills) {
        fills = fills && fill == MaterialFillLayer::solid(fill.color) && in_palette(fill.color, palette);
    }
    const bool edge = record.material.border.present() && in_palette((*record.material.border.value()).color, palette);
    const Color scrim = Color::rgba(record.scrim.red, record.scrim.green, record.scrim.blue);
    const bool inks = in_palette(record.text, palette) && in_palette(record.glyph, palette) &&
                      in_palette(record.muted_text, palette) && in_palette(record.focus_ring, palette) &&
                      in_palette(record.default_ring, palette) && in_palette(scrim, palette);
    const bool own_colours = record.text_shadow.absent() && record.fill_text.absent();
    return fills && edge && inks && own_colours;
}

std::vector<std::shared_ptr<const Theme>> shipped_themes() {
    std::vector<std::shared_ptr<const Theme>> themes{};
    themes.push_back(gui_forms_theme());
    themes.push_back(default_theme());
    for (std::size_t index = 0; index < familiar_theme_count; ++index) {
        themes.push_back(familiar_theme(static_cast<FamiliarTheme>(index)));
    }
    return themes;
}

// The class F4 closes: a colour forced high contrast draws that is not the
// host's. Every shipped theme, family, state, selected or not, derived in a
// host palette, and every colour role, side, position and state remapped
// in it, draws only the palette's colours.
void every_contrast_colour_is_the_hosts() {
    const HighContrastPalette palette = host_palette();
    std::size_t records = 0U;
    for (const std::shared_ptr<const Theme>& theme : shipped_themes()) {
        const ThemeDefinition& definition = (*theme).definition();
        for (std::size_t family = 0; family < control_visual_role_count; ++family) {
            const ControlRoleRecipes derived = derive_high_contrast_recipes(
                definition.roles[family], static_cast<ControlVisualRole>(family), palette);
            for (std::size_t state = 0; state < control_surface_state_count; ++state) {
                if (!record_in_palette(derived.high_contrast[state], palette) ||
                    !record_in_palette(derived.high_contrast_selected[state], palette)) {
                    std::cerr << (*theme).id() << " family " << family << " state " << state << '\n';
                    require(false, "every derived high-contrast record draws the host palette's colours only");
                }
                records += 2U;
            }
        }
    }
    require(records > 0U, "the shipped themes have records");
    const std::array<ColourPosition, 4> positions{ColourPosition::fill, ColourPosition::edge, ColourPosition::text,
                                                  ColourPosition::none};
    for (std::size_t role = 0; role < colour_role_count; ++role) {
        for (const bool foreground : {false, true}) {
            ColourOrigin origin{};
            origin.role = static_cast<ColourRole>(role);
            origin.source = ColourSource::role;
            origin.side = foreground ? ColourRoleSide::foreground : ColourRoleSide::background;
            for (const ColourPosition position : positions) {
                for (std::size_t state = 0; state < control_surface_state_count; ++state) {
                    for (const bool selected : {false, true}) {
                        const Color colour = high_contrast_colour(origin, position,
                                                                  static_cast<ControlSurfaceState>(state), selected,
                                                                  palette);
                        require(in_palette(colour, palette), "every remapped role colour is the host palette's");
                    }
                }
            }
        }
    }
    for (const ColourSource source : {ColourSource::none, ColourSource::literal}) {
        ColourOrigin origin{};
        origin.source = source;
        for (const ColourPosition position : positions) {
            for (std::size_t state = 0; state < control_surface_state_count; ++state) {
                for (const bool selected : {false, true}) {
                    const Color literal = high_contrast_colour(
                        origin, position, static_cast<ControlSurfaceState>(state), selected, palette);
                    require(in_palette(literal, palette), "and so is every remapped literal");
                }
            }
        }
    }
    // Resolved through a context carrying host records, a theme draws its
    // records in force (Theme::host_high_contrast, which makes and owns
    // them); GUI.Forms' own palette stays where none is carried.
    const std::shared_ptr<const Theme> theme = gui_forms_theme();
    const HostHighContrast* const host = (*theme).host_high_contrast(palette, true);
    require(host != nullptr && (*host).theme == theme.get() && (*host).palette == palette &&
                (*theme).host_high_contrast(palette, false) == host,
            "the theme makes its records in the host palette once and keeps them in force");
    ControlVisualContext context{};
    context.high_contrast = true;
    context.host_high_contrast = host;
    require(record_in_palette((*theme).resolve(ControlVisualRole::button, context), palette) &&
                high_contrast_palette_of(context) == palette,
            "Theme::resolve serves the host records the context carries");
    context.host_high_contrast = nullptr;
    require(!record_in_palette((*theme).resolve(ControlVisualRole::button, context), palette) &&
                high_contrast_palette_of(context) == gui_forms_high_contrast_palette(),
            "and its own records without them");
    const std::shared_ptr<const Theme> other = default_theme();
    context.host_high_contrast = host;
    require(other == theme || !record_in_palette((*other).resolve(ControlVisualRole::button, context), palette),
            "another theme's resolve ignores records made for this one");
    // Out of force (the host left its palette), a context still carrying
    // the records resolves in GUI.Forms' own.
    (*theme).leave_host_high_contrast();
    require(!record_in_palette((*theme).resolve(ControlVisualRole::button, context), palette),
            "records out of force are not drawn");
}

} // namespace

int main() {
    derived_records_match_the_authored_ones();
    the_pass_keeps_geometry_and_drops_effects();
    every_contrast_colour_is_the_hosts();
    std::cout << "theme high contrast: the derived pass equals the hand-authored records for every family, keeps "
                 "geometry and drops effects, and draws only the host palette's colours passed\n";
    return EXIT_SUCCESS;
}
