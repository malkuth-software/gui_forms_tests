// The base a theme package compiles onto, chosen by a registered theme's id
// or bare (ThemeCompileOptions::base_theme and bare_base). Every id the
// registry resolves compiles as a base and keeps that theme's recipes under
// the package's rules; a bare base holds the package's rules alone, over a
// default ThemeDefinition's recipes; an id the registry does not hold, or a
// base chosen both ways, refuses the package with E608; naming `gui-theme`
// gives the default base itself, so nothing that chose no base changes; and
// a package whose manifest names its base (`"base"`, `"base-variant"`)
// compiles on that base whatever the options choose, an unknown one or a
// variant its base lacks refusing with E608.

#include "gui_forms/theme.hpp"
#include "gui_forms/integrity/sha256/sha256.hpp"

#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;

int failures = 0;

void require(bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << "FAIL: " << message << '\n';
    ++failures;
}

constexpr std::string_view package_name = "base-choice";
constexpr std::string_view package_sheet = "button { opacity: 0.5; }\n";

// A sheet compiled as a program's theme with `options`. The registry
// outlives the theme, which owns images loaded into it.
struct Compiled final {
    ImageRegistry images{};
    std::shared_ptr<const Theme> theme{};
    std::vector<ThemeCompileDiagnostic> diagnostics{};
    bool succeeded{};
};

// The package of package_sheet whose manifest names `base` and, when not
// empty, `variant`; with an empty `base`, theme_sheet_package's.
ThemePackage based_package(std::string_view base, std::string_view variant) {
    if (base.empty()) return theme_sheet_package(package_sheet, package_name);
    ThemePackage package{};
    package.manifest = "{\"format\": \"gui-forms-theme/2\", \"name\": \"" + std::string(package_name) +
                       "\", \"version\": \"1.0.0\", \"engine\": \">=0.3\", \"base\": \"" + std::string(base) + "\", ";
    if (!variant.empty()) package.manifest += "\"base-variant\": \"" + std::string(variant) + "\", ";
    package.manifest += "\"sheet\": {\"path\": \"base-choice.theme.css\", \"sha256\": \"" +
                        sha256_hex(sha256_of_text(package_sheet)) + "\"}}";
    ThemePackageFile sheet{};
    sheet.path = "base-choice.theme.css";
    sheet.bytes = std::string(package_sheet);
    package.files.push_back(std::move(sheet));
    return package;
}

void compile_package_of(const ThemePackage& package, ThemeCompileOptions options, Compiled& out) {
    const ThemeLibrary library{};
    options.controls = stock_control_anatomies();
    const ThemeCompileResult result = compile_theme_package(package, library, out.images, options);
    out.succeeded = result.succeeded();
    out.theme = result.theme();
    out.diagnostics.assign(result.diagnostics().begin(), result.diagnostics().end());
}

void compile(ThemeCompileOptions options, Compiled& out) {
    compile_package_of(based_package({}, {}), options, out);
}

bool reports(const Compiled& compiled, std::string_view code, std::string_view name) {
    for (const ThemeCompileDiagnostic& diagnostic : compiled.diagnostics) {
        if (diagnostic.code == code && diagnostic.name == name) return true;
    }
    return false;
}

bool has_error(const Compiled& compiled) {
    for (const ThemeCompileDiagnostic& diagnostic : compiled.diagnostics) {
        if (diagnostic.severity == ThemeDiagnosticSeverity::error) return true;
    }
    return false;
}

// How many of the theme's rules come from `pack`, and how many do not.
struct RuleOrigins final {
    std::size_t from_pack{};
    std::size_t elsewhere{};
};

RuleOrigins origins(const Theme& theme, std::string_view pack) {
    RuleOrigins counted{};
    for (const ThemeRule& rule : theme.definition().rules.rules) {
        if (rule.provenance.pack == pack) {
            counted.from_pack += 1U;
        } else {
            counted.elsewhere += 1U;
        }
    }
    return counted;
}

// Every id the registry resolves: the themes it lists, then each C++
// theme's id it still resolves (the deprecated ones kept for compatibility).
std::vector<std::string> registered_ids() {
    std::vector<std::string> ids{};
    for (const BuiltInTheme& entry : built_in_themes()) {
        ids.emplace_back(entry.id);
    }
    for (std::size_t index = 0U; index < familiar_theme_count; ++index) {
        const std::string id(familiar_theme_id(static_cast<FamiliarTheme>(index)));
        const BuiltInTheme* const entry = built_in_theme_named(id);
        if (entry == nullptr) continue;
        bool listed = false;
        for (const std::string& known : ids) {
            listed = listed || known == (*entry).id;
        }
        if (!listed) ids.emplace_back((*entry).id);
    }
    return ids;
}

void every_registered_id_compiles_as_a_base() {
    const std::vector<std::string> ids = registered_ids();
    require(!ids.empty(), "the registry resolves at least one theme");
    for (const std::string& id : ids) {
        ThemeCompileOptions options{};
        options.base_theme = id;
        Compiled compiled{};
        compile(options, compiled);
        require(compiled.succeeded && compiled.theme != nullptr && !has_error(compiled),
                id + ": a package compiles onto it as a base");
        if (compiled.theme == nullptr) continue;
        const std::shared_ptr<const Theme> registered = built_in_theme(id);
        require(registered != nullptr && (*compiled.theme).definition().roles == (*registered).definition().roles,
                id + ": the base's recipes stand under the package");
        require(origins(*compiled.theme, package_name).from_pack > 0U, id + ": the package's own rule is in the theme");
    }
}

void a_bare_base_holds_only_the_package() {
    ThemeCompileOptions options{};
    options.bare_base = true;
    Compiled bare{};
    compile(options, bare);
    require(bare.succeeded && bare.theme != nullptr && !has_error(bare), "a package compiles onto a bare base");
    if (bare.theme == nullptr) return;
    const RuleOrigins counted = origins(*bare.theme, package_name);
    require(counted.from_pack > 0U && counted.elsewhere == 0U,
            "every rule of a bare-base theme is the package's own, by its provenance");
    // A theme made from a default ThemeDefinition: Theme::create derives the
    // high-contrast and dark records from its roles, as the compiled theme's
    // creation does, so the two are compared as themes, never against the
    // raw definition (some 100 KB, held off the stack).
    const std::unique_ptr<const ThemeDefinition> engine_defaults(new ThemeDefinition());
    const std::shared_ptr<const Theme> defaults = Theme::create(*engine_defaults);
    require(defaults != nullptr && (*bare.theme).definition().roles == (*defaults).definition().roles,
            "a bare base's recipes are a default ThemeDefinition's");
    // The same sheet on the default base carries the house theme's rules,
    // so the provenance check above tells the two apart.
    Compiled house{};
    compile(ThemeCompileOptions{}, house);
    require(house.theme != nullptr && origins(*house.theme, package_name).elsewhere > 0U,
            "the default base carries rules that are not the package's");
}

void an_unknown_or_doubled_base_refuses() {
    ThemeCompileOptions unknown{};
    unknown.base_theme = "no-such-theme";
    Compiled refused{};
    compile(unknown, refused);
    require(!refused.succeeded && refused.theme == nullptr && reports(refused, "E608", "base_not_registered"),
            "an id the registry does not hold refuses the package with E608");
    ThemeCompileOptions doubled{};
    doubled.base_theme = "gui-theme";
    doubled.bare_base = true;
    Compiled both{};
    compile(doubled, both);
    require(!both.succeeded && reports(both, "E608", "base_not_registered"),
            "a base chosen by id and as bare refuses the package with E608");
}

void naming_gui_theme_is_the_default_base() {
    Compiled chosen{};
    ThemeCompileOptions options{};
    options.base_theme = "gui-theme";
    compile(options, chosen);
    Compiled standing{};
    compile(ThemeCompileOptions{}, standing);
    require(chosen.theme != nullptr && standing.theme != nullptr, "both compile");
    if (chosen.theme == nullptr || standing.theme == nullptr) return;
    require((*chosen.theme).definition().roles == (*standing.theme).definition().roles &&
                (*chosen.theme).definition().rules.rules.size() == (*standing.theme).definition().rules.rules.size(),
            "gui-theme by id is ThemeBase::gui_theme, the default");
}

// A manifest's base wins over the options: each base kind loads on that
// base, so what the options name (here a bare base, then GUI.Theme) never
// shows through.
void a_manifest_names_its_base() {
    ThemeCompileOptions bare{};
    bare.bare_base = true;
    const std::shared_ptr<const Theme> house = built_in_theme("gui-theme");
    for (const std::string& id : registered_ids()) {
        Compiled loaded{};
        compile_package_of(based_package(id, {}), bare, loaded);
        require(loaded.succeeded && loaded.theme != nullptr && !has_error(loaded),
                id + ": a package naming it as its base loads");
        if (loaded.theme == nullptr) continue;
        const std::shared_ptr<const Theme> registered = built_in_theme(id);
        require(registered != nullptr && (*loaded.theme).definition().roles == (*registered).definition().roles,
                id + ": the package is on the base its manifest names");
    }
    Compiled color{};
    compile_package_of(based_package("gui-theme", "color"), bare, color);
    require(color.theme != nullptr && (*color.theme).definition().accent_seeding.mode == GuiThemeMode::color &&
                house != nullptr && (*color.theme).definition().roles == (*house).definition().roles,
            "base-variant color loads the package on GUI.Theme Color");
    ThemeCompileOptions onto_house{};
    onto_house.base_theme = "gui-theme";
    Compiled alone{};
    compile_package_of(based_package("none", {}), onto_house, alone);
    require(alone.theme != nullptr && origins(*alone.theme, package_name).elsewhere == 0U &&
                origins(*alone.theme, package_name).from_pack > 0U,
            "base none loads the package alone, whatever the options name");
    Compiled unknown{};
    compile_package_of(based_package("no-such-theme", {}), ThemeCompileOptions{}, unknown);
    require(!unknown.succeeded && reports(unknown, "E608", "base_not_registered"),
            "a manifest naming a base the registry does not hold refuses with E608");
    Compiled stray{};
    compile_package_of(based_package("gui-theme", "night"), ThemeCompileOptions{}, stray);
    require(!stray.succeeded && reports(stray, "E608", "base_not_registered"),
            "a variant the base does not have refuses with E608");
}

} // namespace

int main() {
    every_registered_id_compiles_as_a_base();
    a_bare_base_holds_only_the_package();
    an_unknown_or_doubled_base_refuses();
    naming_gui_theme_is_the_default_base();
    a_manifest_names_its_base();
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
