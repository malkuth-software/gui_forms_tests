// Perceptual depth in the theme language (owner, 2026-11-29): `layer:` and
// a role's `layer()` are recorded; `reserved:` resolves a role in each
// scheme; `@relations` are measured against the compiled theme, a broken
// contrast refusing it (E420) and any other warning (W406); a malformed
// relation is E402; `@seed` derives the theme, and its own rules stand over
// it; GUI.Forms' own theme holds its relations; `recede` checks
// atmospheric order (the back greyest), and a seeded theme holds it.

#include "gui_forms/theme.hpp"
#include "src/core/engine/theme_recipes/theme_recipes.hpp"
#include "gui_forms/theme/perception/theme_depth.hpp"

#include <array>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

namespace {
using namespace gui_forms;

void require(bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}

// A sheet compiled as a program's theme onto GUI.Forms' base. The registry
// outlives the theme, which owns images loaded into it.
struct Compiled final {
    ImageRegistry images{};
    std::shared_ptr<const Theme> theme{};
    std::vector<ThemeCompileDiagnostic> diagnostics{};
    bool succeeded{};
};

void compile(std::string_view sheet, Compiled& out) {
    const ThemeLibrary library{};
    ThemeCompileOptions options{};
    options.controls = stock_control_anatomies();
    options.base = ThemeBase::gui_forms;
    const ThemePackage package = theme_sheet_package(sheet, "depth-sheet");
    const ThemeCompileResult result = compile_theme_package(package, library, out.images, options);
    out.succeeded = result.succeeded();
    out.theme = result.theme();
    out.diagnostics.assign(result.diagnostics().begin(), result.diagnostics().end());
}

bool reports(const Compiled& compiled, std::string_view code) {
    for (const ThemeCompileDiagnostic& diagnostic : compiled.diagnostics) {
        if (diagnostic.code == code) return true;
    }
    return false;
}

void the_base_holds_its_relations() {
    Compiled base{};
    compile("", base);
    require(base.succeeded, "GUI.Forms' base compiles");
    require(!reports(base, "E420") && !reports(base, "W406"), "GUI.Forms' base holds every relation it states");
    ThemeDepthReading reading{};
    read_theme_depth(*base.theme, reading);
    require(!reading.relations.empty(), "the base states relations");
    require(reading.reserved.size() == 1U && reading.reserved[0].name == "active-gold", "the base reserves the gold");
    for (const ThemeRelationRow& row : reading.relations) require(row.passed, "a base relation holds: " + row.subject);
}

void tags_and_reserved_colours_are_recorded() {
    Compiled tagged{};
    compile(":root { ink-on-chrome: #153765 on #d2e4fb layer(back); reserved: brand #c0306a; }\n"
            ":family(notice) { layer: overlay; }\n",
            tagged);
    require(tagged.succeeded, "a sheet with tags compiles");
    require(family_depth_layer(*tagged.theme, ControlVisualRole::notice) == SheetDepthLayer::overlay,
            "a family's layer: places it");
    require(family_depth_layer(*tagged.theme, ControlVisualRole::card) == SheetDepthLayer::raised,
            "an untagged family keeps its default layer");
    ThemeDepthReading reading{};
    read_theme_depth(*tagged.theme, reading);
    bool role = false;
    for (const SheetLayerTag& tag : reading.role_layers) role = role || (tag.name == "ink-on-chrome" && tag.layer == SheetDepthLayer::back);
    require(role, "a role's layer() is recorded");
    bool brand = false;
    for (const SheetReservedColour& colour : reading.reserved) {
        brand = brand || (colour.name == "brand" && colour.light == Color::rgba(0xc0, 0x30, 0x6a));
    }
    require(brand, "a literal reserved colour is recorded");
    Compiled outside{};
    compile("button { layer: raised; }\n", outside);
    require(outside.succeeded && reports(outside, "W107"), "layer: outside a :family() rule warns and is dropped");
}

void relations_are_measured() {
    Compiled refused{};
    compile(":family(button) { background: #777777; color: #707070; }\n", refused);
    require(!refused.succeeded && reports(refused, "E420"), "a broken contrast relation refuses the theme");
    Compiled warned{};
    compile("@relations { tight-step: step(surface, raised, 0.2, 0.3); }\n", warned);
    require(warned.succeeded && reports(warned, "W406"), "a broken step relation warns and keeps the theme");
    Compiled hover{};
    compile(":family(button) { background: #ffffff; color: #111111; }\n"
            ":family(button):hover { background: #b3b3b3; color: #111111; }\n"
            "@relations { small-change: near(rest, hover, 0, 0.01); }\n", hover);
    require(hover.succeeded && hover.theme && reports(hover, "W406") && !reports(hover, "E420"),
            "a visible state change can be advisory while the ink is legible");
    const ControlVisualContext hot{.surface = ControlSurfaceState::hot};
    const ControlVisualRecipe recipe = detail::resolve_family_recipe(*hover.theme, ControlVisualRole::button, hot);
    const SurfaceMaterial& face = recipe.material;
    require(!face.fills.empty() && face.fills.front().color == Color::rgba(179, 179, 179),
            "a near warning leaves the authored face intact");
    Compiled malformed{};
    compile("@relations { bad: order(back); }\n", malformed);
    require(!malformed.succeeded && reports(malformed, "E402"), "a malformed relation is E402");
    Compiled unknown{};
    compile("@relations { bad: order(back, nowhere); }\n", unknown);
    require(!unknown.succeeded && reports(unknown, "E406"), "an unknown relation term is E406");
}

void a_seed_derives_the_theme() {
    Compiled seeded{};
    compile("@seed { accent: #2e7d4f; elevation-step: 0.04; }\n"
            ":family(card) { layer: overlay; }\n",
            seeded);
    if (!seeded.succeeded) {
        for (const ThemeCompileDiagnostic& diagnostic : seeded.diagnostics) {
            std::cerr << "  " << diagnostic.code << ' ' << diagnostic.name << ' ' << diagnostic.detail << '\n';
        }
    }
    require(seeded.succeeded, "a seeded sheet compiles");
    require(!reports(seeded, "E420"), "a seeded theme's contrast holds");
    ThemeDepthReading reading{};
    read_theme_depth(*seeded.theme, reading);
    require(reading.has_dark, "a seeded theme has a dark variant");
    double surface = 0.0;
    double back = 0.0;
    for (const ThemeDepthLayerRow& row : reading.layers) {
        if (row.dark) continue;
        if (row.layer == SheetDepthLayer::back) back = row.lightness;
        if (row.layer == SheetDepthLayer::surface) surface = row.lightness;
    }
    require(surface - back > 0.03 && surface - back < 0.05, "the seed's elevation step separates the layers");
    require(family_depth_layer(*seeded.theme, ControlVisualRole::card) == SheetDepthLayer::overlay,
            "the sheet's own layer: stands over the seed");
    Compiled missing{};
    compile("@seed { gold: #ffcf66; }\n", missing);
    require(!missing.succeeded && reports(missing, "E402"), "a seed without an accent is E402");
}

double layer_chroma(const ThemeDepthReading& reading, SheetDepthLayer layer, bool dark) {
    for (const ThemeDepthLayerRow& row : reading.layers) {
        if (row.layer == layer && row.dark == dark) return row.chroma;
    }
    return -1.0;
}

void recede_checks_atmospheric_order() {
    // A grey card on a tinted window: the back is the more colourful, so
    // the window does not recede. The sheets set dark text on their pale
    // grounds, so in the dark scheme too only the relation under test is
    // broken (the base's text-on-layers would otherwise refuse the sheet).
    Compiled inverted{};
    compile(":family(window) { background: #d9e4f7; color: #1a1a1a; }\n"
            ":family(card) { background: #fafafa; color: #1a1a1a; }\n"
            "@relations { atmosphere: recede(back, raised, 0.003); }\n",
            inverted);
    require(inverted.succeeded && reports(inverted, "W406"), "a back more colourful than its front warns");
    Compiled held{};
    compile(":family(window) { background: #eeeeef; color: #1a1a1a; }\n"
            ":family(card) { background: #f6f8ff; color: #1a1a1a; }\n"
            "@relations { atmosphere: recede(back, raised, 0.003); }\n",
            held);
    require(held.succeeded && !reports(held, "W406"), "a greyer back holds the relation");
    Compiled malformed{};
    compile("@relations { atmosphere: recede(back, raised); }\n", malformed);
    require(!malformed.succeeded && reports(malformed, "E402"), "a recede without its step is E402");
    // A seeded theme is greyest at the back in both schemes.
    Compiled seeded{};
    compile("@seed { accent: #2f69be; }\n", seeded);
    require(seeded.succeeded && !reports(seeded, "W406"), "a seeded theme holds its relations");
    ThemeDepthReading reading{};
    read_theme_depth(*seeded.theme, reading);
    const std::array<bool, 2> schemes{false, true};
    for (const bool dark : schemes) {
        const double back = layer_chroma(reading, SheetDepthLayer::back, dark);
        const double surface = layer_chroma(reading, SheetDepthLayer::surface, dark);
        const double raised = layer_chroma(reading, SheetDepthLayer::raised, dark);
        require(back >= 0.0 && back < surface && surface < raised, "a seeded theme's back is its greyest layer");
    }
    bool stated = false;
    for (const ThemeRelationRow& row : reading.relations) stated = stated || row.form == RelationForm::recede;
    require(stated, "a seeded theme states its atmospheric order");
}

} // namespace

int main() {
    the_base_holds_its_relations();
    tags_and_reserved_colours_are_recorded();
    relations_are_measured();
    a_seed_derives_the_theme();
    recede_checks_atmospheric_order();
    std::cout << "theme depth: base, tags, relations, seed and recede passed\n";
    return 0;
}
