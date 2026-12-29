// Program theme bakes (owner ruling 2026-12-26: a program's own packages bake
// as GUI.Theme does): a package a FIXED_THEME program declares with
// gui_forms_add_theme BASE is compiled at build time by theme_check --bake
// (detail::bake_program_theme) and read at run time with
// read_program_theme_bake, which makes the theme from the bake. A bake that
// differs from what compiling the package at run time gives shows a
// different theme with no error. These tests hunt that class over every
// built-in package compiled as a program's package onto each base, and over
// a package that names a program's own control type:
//   - the bake reads back as the definition the run-time compile gives
//     (ThemeDefinition's operator==, the accent not following the host's, as
//     a bake keeps it), and the theme made from the bake has that definition;
//   - a package the compile refuses is refused by the bake too, never baked;
//   - a name the program carries no bake of reads as no theme.

#include "src/core/theme/theme_bake/program_theme_bake.hpp"
#include "src/core/theme/theme_bake/theme_bake.hpp"
#include "src/core/theme/familiar_themes/theme_packages.hpp"
#include "gui_forms/anatomy/types/anatomy_types.hpp"
#include "gui_forms/resources/image_registry/image_registry.hpp"
#include "gui_forms/theme/program_theme_bake/program_theme_bake.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"
#include "gui_forms/theme/theme/theme.hpp"
#include "gui_forms/theme/theme_compiler/theme_compiler.hpp"
#include <array>
#include <cstddef>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using gui_forms::ThemeBase;
using gui_forms::ThemeCompileOptions;
using gui_forms::ThemeDefinition;
using gui_forms::ThemePackage;

int failures = 0;

void require(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

constexpr std::array<ThemeBase, 3> bases{{ThemeBase::gui_theme, ThemeBase::gui_forms, ThemeBase::windows_professional}};

std::string base_name(const ThemeBase base) {
    if (base == ThemeBase::gui_forms) {
        return "gui-forms";
    }
    if (base == ThemeBase::windows_professional) {
        return "windows-professional";
    }
    return "gui-theme";
}

// What the program would get compiling `packages` at run time
// (compile_theme_packages, as ApplicationResources does), with the accent
// kept as a bake keeps it; null where the compile refuses.
std::unique_ptr<ThemeDefinition> compiled_at_run_time(std::span<const ThemePackage> packages,
                                                      const ThemeCompileOptions& options) {
    gui_forms::ImageRegistry images{};
    const gui_forms::ThemeLibrary library{};
    const gui_forms::ThemeCompileResult compiled =
        gui_forms::compile_theme_packages(packages, library, images, options);
    if (!compiled.succeeded()) {
        return nullptr;
    }
    std::unique_ptr<ThemeDefinition> definition = std::make_unique<ThemeDefinition>((*compiled.theme()).definition());
    (*definition).accent_seeding.follows_host = false;
    return definition;
}

// The bake of `packages` against the run-time compile, under `name`.
void require_bake_matches(const std::string& name, std::span<const ThemePackage> packages,
                          const ThemeCompileOptions& options) {
    const std::unique_ptr<ThemeDefinition> expected = compiled_at_run_time(packages, options);
    const gui_forms::ThemeLibrary library{};
    const gui_forms::detail::ProgramThemeBake made = gui_forms::detail::bake_program_theme(packages, library, options);
    if (expected == nullptr) {
        require(!made.baked, name + ": a package the compile refuses is not baked");
        return;
    }
    require(made.baked, name + ": bakes (" + made.written.refusal + ")");
    if (!made.baked) {
        return;
    }
    ThemeDefinition read{};
    require(gui_forms::detail::read_theme_bake(made.written.bytes, read), name + ": the bake reads");
    require(read == *expected, name + ": the bake reads back as the run-time compile's definition");
    const std::shared_ptr<const gui_forms::Theme> theme = gui_forms::Theme::create(read);
    require(theme != nullptr && (*theme).definition() == *expected,
            name + ": the theme made from the bake is the run-time compile's");
}

ThemeCompileOptions options_on(const ThemeBase base, std::span<const gui_forms::ControlAnatomy> controls) {
    ThemeCompileOptions options{};
    options.base = base;
    options.controls = controls;
    return options;
}

void test_every_built_in_package_on_every_base() {
    const std::span<const gui_forms::ControlAnatomy> stock = gui_forms::stock_control_anatomies();
    std::size_t subjects = 0U;
    for (const gui_forms::detail::EmbeddedThemePackage& entry : gui_forms::detail::built_in_theme_packages()) {
        const std::vector<ThemePackage> packages{gui_forms::detail::built_in_theme_package(entry.id)};
        if (packages.front().manifest.empty()) {
            continue;
        }
        for (const ThemeBase base : bases) {
            require_bake_matches(std::string(entry.id) + " on " + base_name(base), packages, options_on(base, stock));
            ++subjects;
        }
    }
    require(subjects >= 3U, "some built-in packages are baked");
}

// A program's own control type, with a part and a custom state, which its
// package styles: the bake compiles it with the program's anatomies.
constexpr std::array<gui_forms::PartDeclaration, 1> tank_parts{
    {gui_forms::PartDeclaration{"liquid", gui_forms::PartRole::fill, {}, {}}}};
constexpr std::array<gui_forms::CustomStateDeclaration, 1> tank_states{{gui_forms::CustomStateDeclaration{"high-level"}}};

ThemePackage tank_package(const std::string_view sheet) {
    ThemePackage package{};
    const std::string text(sheet);
    package.manifest = std::string("{\"format\":\"gui-forms-theme/1\",\"name\":\"tank-program\",\"version\":\"1.0.0\","
                                   "\"engine\":\">=0.3\",\"sheet\":{\"path\":\"tank.theme.css\"}}");
    package.files.push_back(gui_forms::ThemePackageFile{.path = "tank.theme.css", .bytes = text});
    return package;
}

void test_a_package_naming_the_programs_own_type() {
    const std::span<const gui_forms::ControlAnatomy> stock = gui_forms::stock_control_anatomies();
    std::vector<gui_forms::ControlAnatomy> controls(stock.begin(), stock.end());
    gui_forms::ControlAnatomy tank{};
    tank.control_id = "process_tank";
    tank.parts = std::span<const gui_forms::PartDeclaration>(tank_parts);
    tank.custom_states = std::span<const gui_forms::CustomStateDeclaration>(tank_states);
    controls.push_back(tank);
    const std::vector<ThemePackage> styled{tank_package(
        "process-tank::part(liquid) { background: #3080c0; }\n"
        "process-tank::part(liquid):state(high-level) { background: #c08030; }\n")};
    for (const ThemeBase base : bases) {
        require_bake_matches("a program type's package on " + base_name(base), styled, options_on(base, controls));
    }
    // Refused by the compile (its manifest names a sheet it does not hold):
    // refused by the bake.
    ThemePackage missing = tank_package("");
    missing.files.clear();
    const std::vector<ThemePackage> refused{missing};
    require_bake_matches("a refused package", refused, options_on(ThemeBase::gui_theme, controls));
}

void test_no_bake_reads_as_no_theme() {
    require(gui_forms::read_program_theme_bake("no-such-package") == nullptr,
            "a package the program carries no bake of reads as no theme");
    require(gui_forms::detail::program_theme_bake_key("plan-paint") == "package:plan-paint",
            "a program package's bake is keyed by its name");
}

} // namespace

int main() {
    test_every_built_in_package_on_every_base();
    test_a_package_naming_the_programs_own_type();
    test_no_bake_reads_as_no_theme();
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "program theme bake tests passed\n";
    return 0;
}
