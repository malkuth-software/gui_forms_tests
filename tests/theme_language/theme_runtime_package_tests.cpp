// Runtime-loadable themes (owner, 2026-11-29: "if a theme cannot be
// dynamically loaded, then the design is incorrect"; RUNTIME-THEMES.md).
//
// A theme package can carry a whole theme: its manifest's `floor` (and
// `floor-dark`) are evaluated into the base recipes the package's sheet
// compiles over, as a familiar theme's floor is, and the floor's
// `@structure` gives its focus ring (and the window ring's device pixels),
// pressed offset, scroll arrows and compatibility colours. So a familiar
// theme is a package of files, loaded and reloaded at run time.
//
// And the language computes colours, so a theme follows the accent itself:
// `oklch(from <colour> l c h)` keeps or replaces each channel, `oklch(l c
// h)` makes a colour, `color-mix(in oklab, ...)` mixes perceptually, and
// `contrast-hold(<colour>, <ratio>, <ground>, ...)` moves a colour until it
// holds the ratio against every ground.

#include "src/core/theme_language/compiler/theme_compiler.hpp"
#include "gui_forms/anatomy/types/anatomy_types.hpp"
#include "gui_forms/engine/primitive_registry/primitive_registry.hpp"
#include "gui_forms/engine/theme_rules/theme_rules.hpp"
#include "gui_forms/integrity/sha256/sha256.hpp"
#include "gui_forms/resources/image_registry/image_registry.hpp"
#include "gui_forms/surface_material/material_fill_layer/material_fill_layer.hpp"
#include "gui_forms/theme.hpp"
#include "gui_forms/theme/perception/perception.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;
using theme_language::CompileOutcome;
using theme_language::SelectorVocabulary;
using theme_language::ThemeCompileInput;
using theme_language::ThemeCompiler;
using theme_language::ThemeDiagnosticList;
using theme_language::ThemeSource;

int failures = 0;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_theme_runtime_package_tests: FAIL: " << message << '\n';
    failures = failures + 1;
}

// -- a package with its own floor --------------------------------------------------

std::string hash_of(std::string_view text) {
    std::array<char, sha256_hex_digits> digest{};
    format_sha256_hex(sha256_of_text(text), digest);
    return std::string(digest.data(), digest.size());
}

constexpr std::string_view floor_sheet = R"css(@structure {
  focus: dotted 2px;
  focus-ring: 4px 1px;
  pressed-offset: 1px 1px;
  scroll-arrows: none;
  face: #123456;
  paper: #fafafa;
  link: #0044cc;
}
* { color: #000000; background: #eeeeee; border: 1px solid #000000; }
:family(button) { background: #ff0000; }
)css";

constexpr std::string_view dark_floor_sheet = R"css(* { color: #ffffff; background: #222222; border: 1px solid #ffffff; }
:family(button) { background: #880000; }
)css";

constexpr std::string_view parts_sheet = "* { font-size: 12px; }\n";

ThemePackage floor_package() {
    ThemePackage package{};
    package.manifest = "{\"format\": \"gui-forms-theme/1\", \"name\": \"floored\", \"version\": \"1.0.0\", "
                       "\"engine\": \">=0.3\", \"sheet\": {\"path\": \"parts.css\", \"sha256\": \"" +
                       hash_of(parts_sheet) + "\"}, \"floor\": {\"path\": \"floor.css\", \"sha256\": \"" +
                       hash_of(floor_sheet) + "\"}, \"floor-dark\": {\"path\": \"floor-dark.css\", \"sha256\": \"" +
                       hash_of(dark_floor_sheet) + "\"}}";
    package.files.push_back(ThemePackageFile{"parts.css", std::string(parts_sheet)});
    package.files.push_back(ThemePackageFile{"floor.css", std::string(floor_sheet)});
    package.files.push_back(ThemePackageFile{"floor-dark.css", std::string(dark_floor_sheet)});
    return package;
}

void a_package_carries_its_floor() {
    const ThemeLibrary library{};
    ImageRegistry images{};
    ThemeCompileOptions options{};
    options.controls = stock_control_anatomies();
    const ThemeCompileResult compiled = compile_theme_package(floor_package(), library, images, options);
    require(compiled.succeeded(), "a package with a floor compiles");
    if (!compiled.succeeded()) {
        for (const ThemeCompileDiagnostic& diagnostic : compiled.diagnostics()) {
            std::cerr << "  " << format_theme_diagnostic(diagnostic) << '\n';
        }
        return;
    }
    const std::shared_ptr<const Theme> theme = compiled.theme();
    const ThemeDefinition& definition = (*theme).definition();
    require(definition.id == "floored", "the theme takes the package's name");
    // @structure.
    require(definition.compatibility.face == Color::rgba(0x12, 0x34, 0x56), "@structure sets the face colour");
    require(definition.compatibility.paper == Color::rgba(0xfa, 0xfa, 0xfa), "@structure sets the paper colour");
    require(definition.compatibility.link == Color::rgba(0x00, 0x44, 0xcc), "@structure sets the link colour");
    require(!definition.structure.geometry.scroll_arrows, "@structure turns the scroll arrows off");
    require(definition.structure.geometry.focus_ring_width == 4.0 &&
                definition.structure.geometry.focus_ring_offset == 1.0,
            "@structure sets the window focus ring's logical lengths");
    // The floor's recipes, with the structure's focus ring.
    const ControlVisualRecipe& button = (*theme).resolve(ControlVisualRole::button, ControlVisualContext{});
    require(!button.material.fills.empty() && button.material.fills[0].color == Color::rgba(255, 0, 0),
            "the button's recipe is the floor's");
    require(button.dotted_focus && button.focus_width == 2.0, "the recipes take @structure's focus ring");
    require(button.pressed_content_offset == (Point{1.0, 1.0}), "the recipes take @structure's pressed offset");
    // The dark floor: the theme is light and dark, its dark records authored.
    require(definition.dark_variant == ThemeDarkVariant::authored, "a dark floor authors the dark variant");
    require(definition.colour_schemes.dark, "a dark floor makes the theme dark too");
    ControlVisualContext dark{};
    dark.dark = true;
    const ControlVisualRecipe& dark_button = (*theme).resolve(ControlVisualRole::button, dark);
    require(!dark_button.material.fills.empty() && dark_button.material.fills[0].color == Color::rgba(0x88, 0, 0),
            "the dark button's recipe is the dark floor's");
}

void a_dark_floor_needs_a_light_one() {
    ThemePackage package = floor_package();
    package.manifest = "{\"format\": \"gui-forms-theme/1\", \"name\": \"floored\", \"version\": \"1.0.0\", "
                       "\"engine\": \">=0.3\", \"sheet\": {\"path\": \"parts.css\", \"sha256\": \"" +
                       hash_of(parts_sheet) + "\"}, \"floor-dark\": {\"path\": \"floor-dark.css\", \"sha256\": \"" +
                       hash_of(dark_floor_sheet) + "\"}}";
    package.files.erase(package.files.begin() + 1);
    const ThemeLibrary library{};
    ImageRegistry images{};
    ThemeCompileOptions options{};
    options.controls = stock_control_anatomies();
    const ThemeCompileResult compiled = compile_theme_package(package, library, images, options);
    require(!compiled.succeeded(), "a dark floor without a light one is refused");
}

// A floor styles every family, as the familiar floors do: one that leaves a
// family without a material is refused (E421), and compiling it never
// stops the program.
void an_incomplete_floor_is_refused() {
    const std::string sheet = ":family(button) { background: #ff0000; }\n";
    ThemePackage package{};
    package.manifest = "{\"format\": \"gui-forms-theme/1\", \"name\": \"partial\", \"version\": \"1.0.0\", "
                       "\"engine\": \">=0.3\", \"sheet\": {\"path\": \"parts.css\", \"sha256\": \"" +
                       hash_of(parts_sheet) + "\"}, \"floor\": {\"path\": \"floor.css\", \"sha256\": \"" +
                       hash_of(sheet) + "\"}}";
    package.files.push_back(ThemePackageFile{"parts.css", std::string(parts_sheet)});
    package.files.push_back(ThemePackageFile{"floor.css", sheet});
    const ThemeLibrary library{};
    ImageRegistry images{};
    ThemeCompileOptions options{};
    options.controls = stock_control_anatomies();
    const ThemeCompileResult compiled = compile_theme_package(package, library, images, options);
    bool named = false;
    for (const ThemeCompileDiagnostic& diagnostic : compiled.diagnostics()) {
        named = named || diagnostic.code == "E421";
    }
    require(!compiled.succeeded() && named, "a floor that leaves a family unstyled is refused with E421");
}

// A structure value of the wrong kind refuses the floor. Each case is the
// complete floor with one descriptor replaced, so the structure alone can
// refuse it: an unknown focus style, and the focus ring's logical lengths
// (gui-study item 26; owner ruling 2026-12-17) written as device pixels, as
// a width of 0, a negative offset, past 16 units, or one alone.
void a_bad_structure_is_refused() {
    constexpr std::array<std::string_view, 7> descriptors{
        "focus: wavy 2px;",        "focus-ring: 3dpx 2dpx;", "focus-ring: 0px 2px;", "focus-ring: 3px -1px;",
        "focus-ring: 17px 1px;", "focus-ring: 3px 17px;",  "focus-ring: 3px;"};
    constexpr std::string_view written = "focus-ring: 4px 1px;";
    for (const std::string_view descriptor : descriptors) {
        std::string sheet(floor_sheet);
        const std::size_t at = sheet.find(written);
        require(at != std::string::npos, "the floor writes the focus ring");
        if (at == std::string::npos) {
            return;
        }
        sheet.replace(at, written.size(), descriptor);
        ThemePackage package{};
        package.manifest = "{\"format\": \"gui-forms-theme/1\", \"name\": \"wavy\", \"version\": \"1.0.0\", "
                           "\"engine\": \">=0.3\", \"sheet\": {\"path\": \"parts.css\", \"sha256\": \"" +
                           hash_of(parts_sheet) + "\"}, \"floor\": {\"path\": \"floor.css\", \"sha256\": \"" +
                           hash_of(sheet) + "\"}}";
        package.files.push_back(ThemePackageFile{"parts.css", std::string(parts_sheet)});
        package.files.push_back(ThemePackageFile{"floor.css", sheet});
        const ThemeLibrary library{};
        ImageRegistry images{};
        ThemeCompileOptions options{};
        options.controls = stock_control_anatomies();
        const bool refused = !compile_theme_package(package, library, images, options).succeeded();
        if (!refused) {
            std::cerr << "  accepted: " << descriptor << '\n';
        }
        require(refused, "a structure value of the wrong kind refuses the floor");
    }
}

// -- colours the language computes -------------------------------------------------

constexpr std::array<PartDeclaration, 1> pad_parts{{
    {.name = "face", .role = PartRole::face, .composed_from = {}, .states = {}},
}};
const std::array<ControlAnatomy, 1> controls{{
    {.control_id = "pad", .parts = pad_parts, .states = {}, .custom_states = {}, .item_systems = {}},
}};

// The first fill colour `background` gives, compiled alone; nullopt where it
// does not compile.
std::optional<Color> background_of(std::string_view value) {
    const std::string text = "pad::part(face) { background: " + std::string(value) + "; }";
    ThemeSource source{};
    source.file = "colours.theme.css";
    source.text = text;
    ThemeCompileInput input{.source = source,
                            .registry = builtin_primitive_registry(),
                            .vocabulary = SelectorVocabulary{},
                            .published_values = {},
                            .resources = {},
                            .images = {},
                            .requires_engine = current_engine_version};
    input.vocabulary.controls = controls;
    ThemeCompiler compiler{};
    ThemeDiagnosticList diagnostics{};
    ThemeRuleSheet sheet{};
    if (compiler.compile(input, sheet, diagnostics) != CompileOutcome::compiled || sheet.rules.size() != 1U) {
        return std::nullopt;
    }
    for (const MaterialDeclaration& declaration : sheet.rules[0].materials) {
        if (declaration.field == MaterialField::background_colour) return declaration.colour;
        if (declaration.field == MaterialField::fills && !declaration.fills.empty()) {
            return declaration.fills[0].color;
        }
    }
    return std::nullopt;
}

double luminance(Color colour) {
    const std::array<double, 3> channels{static_cast<double>(colour.red), static_cast<double>(colour.green),
                                         static_cast<double>(colour.blue)};
    std::array<double, 3> linear{};
    for (std::size_t index = 0U; index < 3U; ++index) {
        const double encoded = channels[index] / 255.0;
        linear[index] = encoded <= 0.04045 ? encoded / 12.92 : std::pow((encoded + 0.055) / 1.055, 2.4);
    }
    return 0.2126 * linear[0] + 0.7152 * linear[1] + 0.0722 * linear[2];
}

double ratio(Color first, Color second) {
    const double a = luminance(first);
    const double b = luminance(second);
    return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
}

void the_language_computes_colours() {
    const Color purple = Color::rgba(0x66, 0x41, 0xbf);
    // Relative oklch: the source's hue kept, lightness and chroma replaced.
    const OklchColour source = oklch_of(purple);
    OklchColour wanted{};
    wanted.lightness = 0.9;
    wanted.chroma = 0.04;
    wanted.hue_degrees = source.hue_degrees;
    const std::optional<Color> relative = background_of("oklch(from #6641bf 0.9 0.04 h)");
    require(relative.has_value() && *relative == colour_from_oklch(wanted), "oklch(from) keeps the source's hue");
    // Every channel kept: the source itself (to the byte, through OKLCH).
    const std::optional<Color> same = background_of("oklch(from #6641bf l c h)");
    require(same.has_value() && *same == colour_from_oklch(source), "oklch(from c l c h) is the source");
    // calc() folds the constant arithmetic in a channel.
    const std::optional<Color> folded = background_of("oklch(from #6641bf calc(1 - 0.1) 0.04 h)");
    require(folded.has_value() && *folded == colour_from_oklch(wanted), "calc() folds inside oklch()");
    // calc() over the source's channels: the hue turned by 9 degrees.
    OklchColour turned = wanted;
    turned.hue_degrees = std::fmod(source.hue_degrees + 9.0, 360.0);
    const std::optional<Color> offset = background_of("oklch(from #6641bf 0.9 0.04 calc(h + 9))");
    require(offset.has_value() && *offset == colour_from_oklch(turned), "calc(h + 9) turns the source's hue");
    // An absolute oklch().
    OklchColour grey{};
    grey.lightness = 0.5;
    const std::optional<Color> absolute = background_of("oklch(0.5 0 0)");
    require(absolute.has_value() && *absolute == colour_from_oklch(grey), "oklch(l c h) makes a colour");
    // color-mix in OKLab is the library's perceptual mix.
    const std::optional<Color> mixed = background_of("color-mix(in oklab, #ff0000, #0000ff)");
    require(mixed.has_value() && *mixed == mix_in_oklab(Color::rgba(255, 0, 0), Color::rgba(0, 0, 255), 0.5),
            "color-mix(in oklab) mixes in OKLab");
    // contrast-hold reaches its ratio against every ground, and leaves a
    // colour that already holds it unchanged.
    const std::optional<Color> held = background_of("contrast-hold(#aaaaaa, 4.5, #ffffff, #f0f0f0)");
    require(held.has_value() && ratio(*held, Color::rgba(255, 255, 255)) >= 4.5 &&
                ratio(*held, Color::rgba(0xf0, 0xf0, 0xf0)) >= 4.5,
            "contrast-hold holds the ratio against every ground");
    const std::optional<Color> kept = background_of("contrast-hold(#202020, 4.5, #ffffff)");
    require(kept.has_value() && *kept == Color::rgba(0x20, 0x20, 0x20), "a colour that holds already is kept");
    // Lighter than its grounds, it moves lighter.
    const std::optional<Color> lifted = background_of("contrast-hold(#606060, 4.5, #101010)");
    require(lifted.has_value() && luminance(*lifted) > luminance(Color::rgba(0x60, 0x60, 0x60)) &&
                ratio(*lifted, Color::rgba(0x10, 0x10, 0x10)) >= 4.5,
            "contrast-hold moves away from dark grounds by lightening");
    // text-on is the polarity rule: dark text on a bright ground, light on
    // a dark one, each holding its ratio (4.5 by default).
    const std::optional<Color> on_bright = background_of("text-on(#c8b8f0)");
    require(on_bright.has_value() && luminance(*on_bright) < luminance(Color::rgba(0xc8, 0xb8, 0xf0)) &&
                ratio(*on_bright, Color::rgba(0xc8, 0xb8, 0xf0)) >= 4.5,
            "a bright ground takes dark text at 4.5");
    const std::optional<Color> on_dark = background_of("text-on(#2a1a5c, 7)");
    require(on_dark.has_value() && luminance(*on_dark) > luminance(Color::rgba(0x2a, 0x1a, 0x5c)) &&
                ratio(*on_dark, Color::rgba(0x2a, 0x1a, 0x5c)) >= 7.0,
            "a dark ground takes light text at the ratio written");
    require(!background_of("text-on(#ffffff, 30)").has_value(), "text-on refuses a ratio past 21");
    // Malformed forms do not compile.
    require(!background_of("oklch(from #6641bf 0.9 0.04)").has_value(), "oklch(from) needs three channels");
    require(!background_of("oklch(from #6641bf 0.9 0.04 q)").has_value(), "an unknown channel keyword is refused");
    require(!background_of("contrast-hold(#aaaaaa, 4.5)").has_value(), "contrast-hold needs a ground");
    require(!background_of("contrast-hold(#aaaaaa, 30, #ffffff)").has_value(), "a ratio past 21 is refused");
}

} // namespace

int main() {
    a_package_carries_its_floor();
    a_dark_floor_needs_a_light_one();
    an_incomplete_floor_is_refused();
    a_bad_structure_is_refused();
    the_language_computes_colours();
    if (failures > 0) {
        std::cerr << "gui_forms_theme_runtime_package_tests: " << failures << " failures\n";
        return 1;
    }
    std::cout << "theme runtime package tests passed\n";
    return 0;
}
