// A theme's linked SVG files (DESIGN_OUTPUT_FIRST.md, Q6): a user theme's
// top-level .svg file is an image (read with stx_svg and rasterised into
// the registry, so the theme compiles holding it); its
// stock-icons/<grid>-<style>-<name>.svg replaces that stock icon variant
// with the file's geometry (ThemeDefinition::stock_icons); a file naming
// no stock variant is a warning (W501) and is ignored; an SVG that does not
// read refuses its image with the registry's reason.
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

ThemeCompileResult compile_files(std::vector<ThemePackageFile> files) {
    const std::shared_ptr<ApplicationResources> resources = std::make_shared<ApplicationResources>();
    UserThemeFiles theme{};
    theme.name = "svg-theme";
    theme.main_sheet = "button::part(face) { background-color: #2b3a4a }";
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

void an_svg_replaces_a_stock_icon() {
    const ThemeCompileResult compiled =
        compile_files({ThemePackageFile{"stock-icons/24-outline-minus.svg", std::string(bar_svg)}});
    require(compiled.succeeded() && compiled.theme() != nullptr, "the theme compiles");
    const StockIcon minus{"minus", StockIconStyle::outline, StockIconSize::grid_24};
    const std::vector<StockIconReplacement>& replacements = (*compiled.theme()).definition().stock_icons;
    const StockIconReplacement* found = nullptr;
    for (const StockIconReplacement& replacement : replacements) {
        if (replacement.icon == minus) found = &replacement;
    }
    require(found != nullptr && (*found).vectors != nullptr, "the replacement lands in the definition");
    const StockIconVectors& vectors = *(*found).vectors;
    require(vectors.grid() == 24.0 && vectors.layer_count() == 1U, "one layer on the 24-unit grid");
    require(vectors.layer(0U).paint == StockIconPaint::stroke && vectors.layer(0U).stroke_width == 2.0,
            "the file's 2-unit stroke is kept; its colour is the icon's");
    const PaintPathView path = vectors.layer_path(0U);
    require(path.points.size() == 2U && path.points[0] == Point{4.0, 12.0} && path.points[1] == Point{20.0, 12.0},
            "the geometry is the file's, on the grid");

    const ThemeCompileResult unknown =
        compile_files({ThemePackageFile{"stock-icons/24-outline-no-such-icon.svg", std::string(bar_svg)}});
    require(unknown.succeeded() && has_code(unknown, "W501"), "a file naming no stock variant warns W501");
    const ThemeCompileResult unread =
        compile_files({ThemePackageFile{"stock-icons/24-outline-minus.svg", "<html/>"}});
    require(unread.succeeded() && has_code(unread, "W503"), "a replacement that does not read warns W503");
}

} // namespace

int main() {
    try {
        an_svg_resource_is_an_image();
        an_svg_replaces_a_stock_icon();
    } catch (const std::exception& error) {
        std::cerr << "theme_svg_resources_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "theme_svg_resources_tests: passed\n";
    return EXIT_SUCCESS;
}
