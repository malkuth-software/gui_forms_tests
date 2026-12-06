// A theme's linked SVG files (DESIGN_OUTPUT_FIRST.md, Q6), read by use, not
// by folder: a user theme's top-level .svg file is a resource, drawn as an
// image in its own colours where an image property names it (read with
// stx_svg and rasterised into the registry, so the theme compiles holding
// it); `@stock-icons { outline-24-minus: url("resource:bar.svg"); }`
// replaces that stock icon variant with the file's geometry
// (ThemeDefinition::stock_icons), and the same file may serve both uses at
// once; a variant the stock set does not hold is a warning (W501) and is
// ignored; a replacement that draws nothing warns W503; an SVG that does
// not read refuses its image with the registry's reason.
#include "gui_forms/engine/effect_registry/effect_registry.hpp"
#include "gui_forms/resources/application_resources/application_resources.hpp"
#include "gui_forms/resources/stock_icons/stock_icons.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"
#include "gui_forms/theme/theme/theme.hpp"
#include "gui_forms/theme/theme_compiler/theme_compiler.hpp"

#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

constexpr std::string_view bar_svg =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"currentColor\" "
    "stroke-width=\"2\"><path d=\"M4 12h16\"/></svg>";

constexpr std::string_view wood_svg =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"16\" height=\"8\">"
    "<rect width=\"16\" height=\"8\" fill=\"#8a5a2b\"/></svg>";

ThemeCompileResult compile_files(std::vector<ThemePackageFile> files,
                                 std::string_view sheet = "button::part(face) { background-color: #2b3a4a }") {
    const std::shared_ptr<ApplicationResources> resources = std::make_shared<ApplicationResources>();
    UserThemeFiles theme{};
    theme.name = "svg-theme";
    theme.main_sheet = std::string(sheet);
    theme.header_implied = true;
    theme.files = std::move(files);
    ThemeCompileOptions options{};
    options.controls = stock_control_anatomies();
    options.effects = &built_in_effect_registry();
    const ThemeLibrary library{};
    ThemeCompileResult compiled = (*resources).compile_user_theme(theme, library, options);
    for (const ThemeCompileDiagnostic& diagnostic : compiled.diagnostics()) {
        std::cerr << "  " << format_theme_diagnostic(diagnostic) << '\n';
    }
    return compiled;
}

bool has_code(const ThemeCompileResult& compiled, std::string_view code) {
    for (const ThemeCompileDiagnostic& diagnostic : compiled.diagnostics()) {
        if (diagnostic.code == code) return true;
    }
    return false;
}

void an_svg_resource_is_an_image() {
    const ThemeCompileResult compiled = compile_files({ThemePackageFile{"wood.svg", std::string(wood_svg)}});
    require(compiled.succeeded() && compiled.diagnostics().empty(), "a theme holding an SVG image compiles cleanly");

    const ThemeCompileResult broken = compile_files({ThemePackageFile{"broken.svg", "<svg><rect"}});
    require(!broken.succeeded(), "an SVG image that does not read refuses the theme, as a broken PNG does");
}

const StockIconReplacement* replacement_of(const ThemeCompileResult& compiled, const StockIcon& icon) {
    const std::vector<StockIconReplacement>& replacements = (*compiled.theme()).definition().stock_icons;
    const StockIconReplacement* found = nullptr;
    for (const StockIconReplacement& replacement : replacements) {
        if (replacement.icon == icon) found = &replacement;
    }
    return found;
}

void an_svg_replaces_a_stock_icon() {
    const ThemeCompileResult compiled =
        compile_files({ThemePackageFile{"bar.svg", std::string(bar_svg)}},
                      "@stock-icons { outline-24-minus: url(\"resource:bar.svg\"); }");
    require(compiled.succeeded() && compiled.theme() != nullptr, "the theme compiles");
    const StockIcon minus{"minus", StockIconStyle::outline, StockIconSize::grid_24};
    const StockIconReplacement* const found = replacement_of(compiled, minus);
    require(found != nullptr && (*found).vectors != nullptr, "the replacement lands in the definition");
    const StockIconVectors& vectors = *(*found).vectors;
    require(vectors.grid() == 24.0 && vectors.layer_count() == 1U, "one layer on the 24-unit grid");
    require(vectors.layer(0U).paint == StockIconPaint::stroke && vectors.layer(0U).stroke_width == 2.0,
            "the file's 2-unit stroke is kept; its colour is the icon's");
    const PaintPathView path = vectors.layer_path(0U);
    require(path.points.size() == 2U && path.points[0] == Point{4.0, 12.0} && path.points[1] == Point{20.0, 12.0},
            "the geometry is the file's, on the grid");

    const ThemeCompileResult unknown =
        compile_files({ThemePackageFile{"bar.svg", std::string(bar_svg)}},
                      "@stock-icons { outline-24-no-such-icon: url(\"resource:bar.svg\"); }");
    require(unknown.succeeded() && has_code(unknown, "W501"), "a name no stock variant answers warns W501");
    const ThemeCompileResult empty =
        compile_files({ThemePackageFile{"empty.svg", "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\"/>"}},
                      "@stock-icons { outline-24-minus: url(\"resource:empty.svg\"); }");
    require(empty.succeeded() && has_code(empty, "W503"), "a replacement that draws nothing warns W503");
}

// The use decides the reading: a file named by an image property and by
// `@stock-icons` is both an image in its own colours and a recolourable
// replacement; a file in a folder of any name is read by neither until a
// use names it.
void the_use_decides_the_reading() {
    const ThemeCompileResult both = compile_files(
        {ThemePackageFile{"bar.svg", std::string(bar_svg)}},
        "@stock-icons { outline-24-minus: url(\"resource:bar.svg\"); }\n"
        "button::part(face) { background-image: url(\"resource:bar.svg\") }");
    require(both.succeeded() && both.theme() != nullptr, "one file serves both uses");
    const StockIcon minus{"minus", StockIconStyle::outline, StockIconSize::grid_24};
    require(replacement_of(both, minus) != nullptr, "the stock icon use reads vectors");

    const ThemeCompileResult image_only = compile_files(
        {ThemePackageFile{"bar.svg", std::string(bar_svg)}},
        "button::part(face) { background-image: url(\"resource:bar.svg\") }");
    require(image_only.succeeded() && replacement_of(image_only, minus) == nullptr,
            "an image use alone replaces no stock icon");

    const ThemeCompileResult folder =
        compile_files({ThemePackageFile{"stock-icons/24-outline-minus.svg", std::string(bar_svg)}});
    require(!folder.succeeded(), "the old stock-icons/ folder is no file kind of a user theme");
}

} // namespace

int main() {
    try {
        an_svg_resource_is_an_image();
        an_svg_replaces_a_stock_icon();
        the_use_decides_the_reading();
    } catch (const std::exception& error) {
        std::cerr << "theme_svg_resources_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "theme_svg_resources_tests: passed\n";
    return EXIT_SUCCESS;
}
