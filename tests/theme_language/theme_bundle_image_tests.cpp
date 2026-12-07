// Bundled theme images: `url("bundle:<name>")` names an image that ships
// with GUI.Forms itself (assets/theme_bundles, compiled into Core). A
// built-in theme, compiled with no resources and no image registry, may use
// one as a fill, and so may a packaged theme; an @2x image is drawn at two
// pixels per logical pixel; every registry finds it by its id; and a name
// that ships nothing is E413 (resource_unknown).

#include "src/core/resources/bundled_images/bundled_images.hpp"
#include "src/core/engine/theme_compiler/built_in_theme.hpp"
#include "src/core/theme_language/compiler/theme_compiler.hpp"
#include "gui_forms/anatomy/types/anatomy_types.hpp"
#include "gui_forms/engine/primitive_registry/primitive_registry.hpp"
#include "gui_forms/engine/theme_rules/theme_rules.hpp"
#include "gui_forms/resources/image_registry/image_registry.hpp"
#include "gui_forms/resources/stock_icons/stock_icons.hpp"
#include "gui_forms/resources/types/image_resource_types.hpp"
#include "gui_forms/surface_material/material_fill_layer/material_fill_layer.hpp"
#include "gui_forms/theme.hpp"
#include "gui_forms/theme/gui_forms_theme/gui_forms_theme.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"
#include "gui_forms/types/geometry/geometry.hpp"

#include <array>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;
using theme_language::CompileOutcome;
using theme_language::DiagnosticCode;
using theme_language::SelectorVocabulary;
using theme_language::ThemeCompileInput;
using theme_language::ThemeCompiler;
using theme_language::ThemeDiagnostic;
using theme_language::ThemeDiagnosticList;
using theme_language::ThemeSource;

int failures = 0;

void require(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

// The agreed syntax (the familiar candy theme's window light).
constexpr std::string_view light_sheet =
    "button::part(face) { background: url(\"bundle:window-light\") right bottom / cover no-repeat; }\n";

bool reports(std::span<const ThemeCompileDiagnostic> diagnostics, std::string_view code) {
    for (const ThemeCompileDiagnostic& diagnostic : diagnostics) {
        if (diagnostic.code == code) return true;
    }
    return false;
}

void the_window_light_ships() {
    const detail::BundledImage* const light = detail::find_bundled_image("window-light");
    require(light != nullptr, "window-light ships with GUI.Forms");
    if (light == nullptr) return;
    require((*light).pixel_size == Size{1040.0, 654.0}, "window-light is 1040 by 654 pixels");
    // It ships as six variants (owner 2026-11-29: each well its own light);
    // the stem names variant 0, and the variants share its size.
    const detail::BundledImage* const first = detail::find_bundled_image("window-light-0");
    require(first != nullptr && (*first).image == (*light).image, "window-light names its variant 0");
    const std::vector<ImageId> variants = detail::bundled_image_variants((*light).image);
    require(variants.size() == 6U, "window-light has six variants: " + std::to_string(variants.size()));
    for (std::size_t number = 0U; number < variants.size(); ++number) {
        const detail::BundledImage* const variant =
            detail::find_bundled_image("window-light-" + std::to_string(number));
        require(variant != nullptr && (*variant).image == variants[number] &&
                    (*variant).pixel_size == (*light).pixel_size,
                "the variants are in their numbers' order and share one size");
    }
    require((*light).pixels_per_logical_pixel == 2.0, "window-light@2x is drawn at two pixels per logical pixel");
    require(detail::is_bundled_image((*light).image), "its id carries the bundle tag");
    require(!is_stock_icon_image((*light).image), "its id is no stock icon's");
    // Any registry, one of a window's included, finds it by its id.
    const ImageRegistry registry{};
    const stxlib::Optional<ImageResourceView> view = registry.find((*light).image);
    require(view.present(), "an unrelated registry finds the bundled image");
    if (view.present()) {
        require((*view.value()).image == (*light).image, "the view names the bundled id");
        require((*view.value()).metadata.width == 1040U && (*view.value()).metadata.height == 654U,
                "the view has the image's pixel size");
    }
    require(detail::find_bundled_image("window-light@2x") == nullptr, "a bundle is named without its density");
    require(detail::find_bundled_image("no-such-light") == nullptr, "an unknown name ships nothing");
}

// The value pass and the material lowering, with no resources listed, as a
// built-in theme is compiled.
void the_fill_lowers_at_its_density() {
    const PrimitiveRegistry& registry = builtin_primitive_registry();
    const ThemeSource source{.file = "bundle.css", .text = light_sheet};
    const std::span<const ControlAnatomy> controls = stock_control_anatomies();
    const ThemeCompileInput input{.source = source,
                                  .registry = registry,
                                  .vocabulary = SelectorVocabulary{controls},
                                  .colour_authority = true};
    ThemeCompiler compiler{};
    ThemeDiagnosticList diagnostics{};
    ThemeRuleSheet sheet{};
    const CompileOutcome outcome = compiler.compile(input, sheet, diagnostics);
    require(outcome == CompileOutcome::compiled, "a bundle fill compiles with no resources listed");
    const detail::BundledImage* const light = detail::find_bundled_image("window-light");
    bool found = false;
    for (const ThemeRule& rule : sheet.rules) {
        for (const MaterialDeclaration& declaration : rule.materials) {
            if (declaration.field != MaterialField::fills) continue;
            for (const MaterialFillLayer& layer : declaration.fills) {
                if (layer.kind != MaterialFillKind::image || light == nullptr) continue;
                found = found || layer == MaterialFillLayer::tiled_image((*light).image, Size{1040.0, 654.0}, 2.0);
            }
        }
    }
    require(found, "the fill is the bundled image, tiled at two pixels per logical pixel (520 by 327)");
}

void a_built_in_theme_uses_the_bundle() {
    const detail::BuiltInThemeCompilation compiled =
        detail::compile_built_in_theme(gui_forms_theme_definition(), "bundle.css", light_sheet, stock_control_anatomies());
    require(compiled.theme != nullptr, "a built-in theme with a bundle fill compiles");
    require(!reports(compiled.diagnostics, "E413"), "a shipped bundle reports no E413");

    const std::string unknown =
        "button::part(face) { background: url(\"bundle:no-such-light\") right bottom / cover no-repeat; }\n";
    const detail::BuiltInThemeCompilation refused =
        detail::compile_built_in_theme(gui_forms_theme_definition(), "bundle.css", unknown, stock_control_anatomies());
    require(refused.theme == nullptr, "a built-in theme naming an unknown bundle is refused");
    require(reports(refused.diagnostics, "E413"), "an unknown bundle reports E413");
    bool named = false;
    for (const ThemeCompileDiagnostic& diagnostic : refused.diagnostics) {
        if (diagnostic.code == "E413" && diagnostic.name == "resource_unknown" &&
            diagnostic.detail == "bundle:no-such-light") {
            named = true;
        }
    }
    require(named, "E413 resource_unknown names the bundle it could not find");
}

void a_packaged_theme_uses_the_bundle() {
    ImageRegistry images{};
    const ThemeLibrary library{};
    ThemeCompileOptions options{};
    options.controls = stock_control_anatomies();
    options.base = ThemeBase::gui_forms;
    const ThemePackage package = theme_sheet_package(light_sheet, "bundle-sheet");
    const ThemeCompileResult result = compile_theme_package(package, library, images, options);
    require(result.succeeded(), "a packaged theme with a bundle fill compiles");
    require(images.snapshot().resource_count == 0U, "a bundle loads nothing into the theme's registry");

    const ThemePackage unknown = theme_sheet_package(
        "button::part(face) { background-image: url(\"bundle:no-such-light\"); }\n", "bundle-unknown");
    const ThemeCompileResult refused = compile_theme_package(unknown, library, images, options);
    require(!refused.succeeded(), "a packaged theme naming an unknown bundle is refused");
    require(reports(refused.diagnostics(), "E413"), "a packaged theme's unknown bundle reports E413");
}

} // namespace

int main() {
    the_window_light_ships();
    the_fill_lowers_at_its_density();
    a_built_in_theme_uses_the_bundle();
    a_packaged_theme_uses_the_bundle();
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "theme bundle image tests passed\n";
    return 0;
}
