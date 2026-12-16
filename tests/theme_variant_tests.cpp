// Theme variants (stage T4, the D1/D2 design note, owner-approved
// 2026-11-04): a theme declares its colour schemes with `color-scheme`; a
// window in a scheme its theme lacks shows GUI.Forms' own theme in that
// scheme, warns once (W403) and suspends the application's colours; the
// application may follow the host's scheme; colours set on controls warn
// (W404); env() reads the host's colour hints with a required fallback.

#include "src/core/theme_language/compiler/theme_compiler.hpp"
#include "src/core/theme_language/package/theme_manifest.hpp"
#include "support/command_log_painter.hpp"
#include "support/professional_theme.hpp"
#include "support/theme_definition_heap.hpp"
#include "gui_forms/anatomy/types/anatomy_types.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/breadcrumb_trail.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/date_time_picker.hpp"
#include "gui_forms/controls/domain_up_down.hpp"
#include "gui_forms/controls/numeric_up_down.hpp"
#include "gui_forms/controls/object_view.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/picture_box.hpp"
#include "gui_forms/controls/property_grid.hpp"
#include "gui_forms/controls/property_list.hpp"
#include "gui_forms/controls/tab_page.hpp"
#include "gui_forms/controls/tree_view.hpp"
#include "gui_forms/engine/primitive_registry/primitive_registry.hpp"
#include "gui_forms/engine/theme_rules/theme_rules.hpp"
#include "gui_forms/types/engine_types/engine_types.hpp"
#include "gui_forms/event/subscription_token/subscription_token.hpp"
#include "gui_forms/host/compositor/window_backdrop.hpp"
#include "gui_forms/instrument/instrument_types.hpp"
#include "gui_forms/resources/application_resources/application_resources.hpp"
#include "gui_forms/resources/image_registry/image_registry.hpp"
#include "gui_forms/text/markdown/markdown.hpp"
#include "gui_forms/theme/familiar_themes/familiar_themes.hpp"
#include "gui_forms/theme/gui_forms_theme/gui_forms_theme.hpp"
#include "gui_forms/theme/theme/theme.hpp"
#include "gui_forms/theme/theme_compiler/theme_compiler.hpp"
#include "gui_forms/theme/types/theme_types.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/presentation/backdrop/backdrop_chain.hpp"
#include "gui_forms/presentation/colour_scheme.hpp"
#include "gui_forms/presentation/presentation_types.hpp"
#include "gui_forms/window/window.hpp"
#include "gui_forms_demo/easing_preview.hpp"
#include "gui_forms_lab/correspondence_view.hpp"
#include "gui_forms_lab/instrument_rack.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <optional>
#include <stxlib/optional.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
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

struct Compilation final {
    CompileOutcome outcome{CompileOutcome::refused};
    ThemeRuleSheet sheet{};
    std::vector<ThemeDiagnostic> diagnostics{};
};

Compilation compile(std::string_view text, SystemColourHints hints) {
    const PrimitiveRegistry& registry = builtin_primitive_registry();
    ThemeSource source{};
    source.file = "variants.theme.css";
    source.text = text;
    ThemeCompileInput input{.source = source,
                            .registry = registry,
                            .vocabulary = SelectorVocabulary{},
                            .published_values = {},
                            .resources = {},
                            .images = {},
                            .requires_engine = current_engine_version};
    input.system_colours = hints;
    ThemeCompiler compiler{};
    ThemeDiagnosticList diagnostics{};
    Compilation result{};
    result.outcome = compiler.compile(input, result.sheet, diagnostics);
    for (const ThemeDiagnostic& diagnostic : diagnostics.records()) result.diagnostics.push_back(diagnostic);
    return result;
}

Compilation compile(std::string_view text) {
    const Compilation result = compile(text, SystemColourHints{});
    return result;
}

bool has_code(const Compilation& compilation, DiagnosticCode code) {
    for (const ThemeDiagnostic& diagnostic : compilation.diagnostics) {
        if (diagnostic.code == code) return true;
    }
    return false;
}

std::shared_ptr<const Theme> theme_from(const ThemeRuleSheet& sheet, std::string_view id) {
    const std::unique_ptr<ThemeDefinition> definition = test_support::professional_definition();
    (*definition).id = std::string(id);
    (*definition).rules = sheet;
    std::shared_ptr<const Theme> theme = Theme::create(*definition);
    return theme;
}

class Pad final : public Control {
public:
    explicit Pad(StableId stable_id) : Control(std::move(stable_id)) {}
};

void set_scheme(Window& window, ColourScheme scheme) {
    PresentationSettings settings = window.presentation_settings();
    settings.colour_scheme = scheme;
    window.set_presentation_settings(settings);
    // The scheme's theme and its fallback follow at the window's next
    // settle, here a layout.
    window.perform_layout();
}

// The sum of a colour's channels: a dark ground's is the smaller.
unsigned brightness(Color colour) noexcept {
    const unsigned sum = static_cast<unsigned>(colour.red) + static_cast<unsigned>(colour.green) +
                         static_cast<unsigned>(colour.blue);
    return sum;
}

// One stock control whose ground is checked, with its name for messages.
struct GroundCase final {
    std::string name{};
    std::shared_ptr<Panel> control{};
};

// T4 defect: controls that wrote the light theme's paper (or another light
// colour) as their background at construction stayed light in a dark
// window. Each ground is now the theme's role, so it resolves per scheme:
// no background override, a different ground in dark, and a darker one.
// A tab page has a transparent ground over its TabControl's display.
void test_control_grounds_follow_scheme() {
    std::vector<GroundCase> cases{};
    cases.push_back({"NumericUpDown", make_control<NumericUpDown>(StableId("ground.numeric"))});
    cases.push_back({"DomainUpDown", make_control<DomainUpDown>(StableId("ground.domain"))});
    cases.push_back({"TreeView", make_control<TreeView>(StableId("ground.tree"))});
    cases.push_back({"BreadcrumbTrail", make_control<BreadcrumbTrail>(StableId("ground.breadcrumb"))});
    cases.push_back({"ObjectView", make_control<ObjectView>(StableId("ground.objects"))});
    cases.push_back({"CorrespondenceView", make_control<CorrespondenceView>(StableId("ground.correspondence"))});
    cases.push_back({"DateTimePicker", make_control<DateTimePicker>(StableId("ground.date"))});
    cases.push_back({"PictureBox", make_control<PictureBox>(StableId("ground.picture"))});
    cases.push_back({"PropertyGrid", make_control<PropertyGrid>(StableId("ground.property-grid"))});
    cases.push_back({"PropertyList", make_control<PropertyList>(StableId("ground.property-list"))});
    cases.push_back({"InstrumentRack", make_control<InstrumentRack>(StableId("ground.rack"))});
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("ground.root"));
    for (const GroundCase& entry : cases) (*root).add_child(entry.control);
    const std::shared_ptr<TabPage> page = make_control<TabPage>(StableId("ground.page"), "Page");
    (*root).add_child(page);
    Window window(root, Size{400.0, 300.0});
    window.set_theme(gui_forms_theme());
    set_scheme(window, ColourScheme::light);
    std::vector<Color> light{};
    light.reserve(cases.size());
    for (const GroundCase& entry : cases) {
        require(!(*entry.control).has_background_override(), entry.name + ": no colour written at construction");
        light.push_back((*entry.control).background());
    }
    set_scheme(window, ColourScheme::dark);
    require(window.theme_fallback().absent() && window.theme().id() == "gui-forms", "the dark variant is shown");
    for (std::size_t index = 0U; index < cases.size(); ++index) {
        const Color dark = (*cases[index].control).background();
        require(dark != light[index], cases[index].name + ": the ground changes with the scheme");
        require(brightness(dark) < brightness(light[index]), cases[index].name + ": the dark ground is darker");
    }
    require((*page).background().alpha == 0U, "a tab page's ground is transparent over the display");
}

// The rack's module panel with `stable_id`, or null.
std::shared_ptr<Panel> module_panel(const InstrumentRack& rack, std::string_view stable_id) {
    for (const Control::Ptr& child : rack.children()) {
        if ((*child).stable_id().value() == stable_id) return std::dynamic_pointer_cast<Panel>(child);
    }
    return {};
}

// The rest of the set: an InstrumentRack's modules take theme roles per
// state (card, notice for staged, the card's pending and invalid surface
// states), with no colour written, so each follows the scheme; an
// EasingPreview without set_style paints from the theme's editor role in
// its context, which differs by scheme.
void test_module_and_preview_grounds_follow_scheme() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("modules.root"));
    const std::shared_ptr<InstrumentRack> rack = make_control<InstrumentRack>(StableId("modules.rack"));
    std::vector<InstrumentModuleSpec> modules{};
    const std::array<InstrumentModuleState, 4> states{{InstrumentModuleState::live, InstrumentModuleState::staged,
                                                       InstrumentModuleState::pending,
                                                       InstrumentModuleState::invalid}};
    const std::array<std::string, 4> ids{{"modules.live", "modules.staged", "modules.pending", "modules.invalid"}};
    for (std::size_t index = 0U; index < states.size(); ++index) {
        InstrumentModuleSpec spec{};
        spec.stable_id = ids[index];
        spec.name = ids[index];
        spec.status_text = "state";
        spec.state = states[index];
        // A module holds one through eight fields.
        InstrumentFieldSpec field{};
        field.stable_id = "value";
        field.name = "Value";
        field.value = "1";
        field.editor = InstrumentFieldEditor::text;
        spec.fields.push_back(field);
        modules.push_back(spec);
    }
    (*rack).set_modules(std::move(modules));
    (*root).add_child(rack);
    const std::shared_ptr<EasingPreview> preview = make_control<EasingPreview>(StableId("modules.preview"));
    (*root).add_child(preview);
    Window window(root, Size{600.0, 400.0});
    window.set_theme(gui_forms_theme());
    set_scheme(window, ColourScheme::light);
    std::vector<Color> light{};
    for (const std::string& id : ids) {
        const std::shared_ptr<Panel> panel = module_panel(*rack, id);
        require(panel != nullptr, id + ": the module panel is the rack's child");
        if (panel == nullptr) return;
        require(!(*panel).has_background_override() && !(*panel).has_style_override(),
                id + ": no colour or style written for the module");
        light.push_back((*panel).background());
    }
    // The status tints are severity states, as a notice's: the module's
    // anatomy declares information, warning, success and error, and each
    // tinted state holds exactly its severity's.
    const ControlAnatomy& module_anatomy = (*module_panel(*rack, "modules.live")).anatomy();
    require(module_anatomy.custom_states.size() == 4U && module_anatomy.custom_states[1].name == "warning" &&
                module_anatomy.custom_states[3].name == "error",
            "a module declares the notice severities as custom states");
    const std::array<std::optional<std::uint8_t>, 4> severities{
        {std::nullopt, std::uint8_t{1}, std::uint8_t{0}, std::uint8_t{3}}};
    for (std::size_t index = 0U; index < ids.size(); ++index) {
        const AnatomyStateSet held = (*module_panel(*rack, ids[index])).anatomy_states();
        for (std::uint8_t state = 0U; state < 4U; ++state) {
            const bool expected = severities[index] && *severities[index] == state;
            require(held.contains(CustomStateIndex{state}) == expected,
                    ids[index] + ": holds exactly its severity state");
        }
    }
    require((*module_panel(*rack, "modules.pending")).visual_context().surface == ControlSurfaceState::pending &&
                (*module_panel(*rack, "modules.invalid")).visual_context().surface == ControlSurfaceState::invalid,
            "pending and invalid modules resolve in those surface states");
    require(!(*preview).has_style_override(), "the preview has no style of its own by default");
    const Color preview_light =
        window.theme().resolve(ControlVisualRole::editor, (*preview).visual_context()).text;
    set_scheme(window, ColourScheme::dark);
    for (std::size_t index = 0U; index < ids.size(); ++index) {
        const Color dark = (*module_panel(*rack, ids[index])).background();
        require(dark != light[index], ids[index] + ": the module's ground changes with the scheme");
        require(brightness(dark) < brightness(light[index]), ids[index] + ": the dark ground is darker");
    }
    require((*preview).visual_context().dark, "the preview's context is dark");
    const Color preview_dark =
        window.theme().resolve(ControlVisualRole::editor, (*preview).visual_context()).text;
    require(brightness(preview_dark) > brightness(preview_light),
            "the preview's text, from the editor role, lightens in dark");
}

void test_declaring_schemes() {
    const Compilation both = compile(":root { color-scheme: light dark }");
    require(both.outcome == CompileOutcome::compiled && both.diagnostics.empty(), "light dark compiles cleanly");
    require(both.sheet.colour_schemes.present() && ((*both.sheet.colour_schemes.value())).light && ((*both.sheet.colour_schemes.value())).dark,
            "light dark declares both variants");
    const Compilation dark = compile(":root { COLOR-SCHEME: Dark }");
    require(dark.sheet.colour_schemes.present() && !((*dark.sheet.colour_schemes.value())).light && ((*dark.sheet.colour_schemes.value())).dark,
            "dark alone, in any case");
    const Compilation none = compile("#pad { opacity: 0.5 }");
    require(none.sheet.colour_schemes.absent(), "a sheet that says nothing declares nothing");

    const char* const refused[] = {
        ":root { color-scheme: only light }",
        ":root { color-scheme: normal }",
        ":root { color-scheme: light light }",
        ":root { color-scheme: dim }",
        "@media (prefers-color-scheme: dark) { :root { color-scheme: dark } }",
    };
    for (const char* const text : refused) {
        const Compilation compiled = compile(text);
        require(compiled.outcome == CompileOutcome::refused && compiled.sheet.colour_schemes.absent(),
                std::string("refused: ") + text);
    }
    const Compilation outside = compile("#pad { color-scheme: dark }");
    require(outside.outcome == CompileOutcome::compiled && has_code(outside, DiagnosticCode::property_not_admitted),
            "color-scheme outside :root is dropped with a warning");

}

std::string hex_of(std::string_view bytes) {
    return theme_language::package_sha256_hex(theme_language::package_sha256(bytes));
}

ThemePackage package(std::string_view name, std::string_view sheet) {
    ThemePackage made{};
    made.manifest = "{\"format\": \"gui-forms-theme/1\", \"name\": \"" + std::string(name) +
                    "\", \"version\": \"1.0.0\", \"engine\": \">=0.3\", \"sheet\": {\"path\": "
                    "\"theme.theme.css\", \"sha256\": \"" + hex_of(sheet) + "\"}}";
    made.files.push_back(ThemePackageFile{"theme.theme.css", std::string(sheet)});
    return made;
}

// A package named `name` importing `imported` (pinned by its manifest's
// SHA-256), its sheet `sheet`.
ThemePackage importer(std::string_view name, const ThemePackage& imported, std::string_view sheet) {
    ThemePackage made{};
    made.manifest = "{\"format\": \"gui-forms-theme/1\", \"name\": \"" + std::string(name) +
                    "\", \"version\": \"1.0.0\", \"engine\": \">=0.3\", \"sheet\": {\"path\": "
                    "\"theme.theme.css\", \"sha256\": \"" + hex_of(sheet) + "\"}, \"imports\": {\"dark-library\": \"" +
                    hex_of(imported.manifest) + "\"}}";
    made.files.push_back(ThemePackageFile{"theme.theme.css", std::string(sheet)});
    return made;
}

bool warns(const ThemeCompileResult& result, std::string_view code) {
    for (const ThemeCompileDiagnostic& diagnostic : result.diagnostics()) {
        if (diagnostic.code == code) return true;
    }
    return false;
}

void test_dark_rules_without_variant() {
    ImageRegistry images{};
    const ThemeLibrary library{};
    // Onto windows-professional, whose parts sheet declares a light and a
    // dark variant: a package that narrows the theme to light (its own
    // `color-scheme`, the cascade's last) and still writes dark rules warns.
    // gui-forms, the default base, derives a dark variant for every package.
    ThemeCompileOptions professional{};
    professional.base = ThemeBase::windows_professional;
    const ThemeCompileResult unvaried = compile_theme_package(
        package("unvaried", ":root { color-scheme: light } @media (prefers-color-scheme: dark) { #pad { opacity: 0.5 } }"),
        library, images, professional);
    require(unvaried.succeeded() && warns(unvaried, "W402"), "dark rules without a dark variant warn");
    // A light-only package of no dark rules of its own: the base's dark
    // rules are not the package's, so it does not warn (conformance gap 3).
    const ThemeCompileResult light_only = compile_theme_package(
        package("light-only", ":root { color-scheme: light } #pad { opacity: 0.5 }"), library, images, professional);
    require(light_only.succeeded() && !warns(light_only, "W402"),
            "a light-only package over a base with dark rules does not warn");
    // PlaySuite's shape (its themes/playsuite package): light only, its own
    // custom properties at :root, part rules reading them, compiled the way
    // Application::create compiles a configured theme (compile_theme_packages)
    // over windows-professional, whose parts sheet has dark rules.
    const std::vector<ThemePackage> configured{package(
        "light-parts", ":root {\n  color-scheme: light;\n  --gloss-edge: #64728b;\n  --gloss-ink: #172b53;\n}\n"
                       "button::part(face) {\n  background: linear-gradient(to bottom, var(--gloss-edge), "
                       "var(--gloss-ink));\n  border-color: var(--gloss-edge);\n}\n"
                       "#pad { opacity: 0.5 }\n")};
    const ThemeCompileResult light_parts = compile_theme_packages(configured, library, images, professional);
    require(light_parts.succeeded() && !warns(light_parts, "W402"),
            "a light-only package of part rules, configured over a base with dark rules, does not warn");
    // An imported library pack's dark rules are the library's, not the
    // importing package's: a light-only importer does not warn, and an
    // importer that writes its own dark rules still does.
    ThemeLibrary imports{};
    const std::string_view dark_library_sheet =
        ":root { color-scheme: light dark } @media (prefers-color-scheme: dark) { #pad { opacity: 0.25 } }";
    const ThemePackage dark_library = package("dark-library", dark_library_sheet);
    require(imports.install(dark_library).empty() && imports.contains("dark-library"),
            "the library pack with dark rules installs");
    const ThemeCompileResult light_importer = compile_theme_package(
        importer("light-importer", dark_library,
                 "@import \"dark-library\";\n:root { color-scheme: light }\n#pad { opacity: 0.5 }\n"),
        imports, images, professional);
    require(light_importer.succeeded() && !warns(light_importer, "W402"),
            "a light-only package importing a library pack with dark rules does not warn");
    const ThemeCompileResult dark_importer = compile_theme_package(
        importer("dark-importer", dark_library,
                 "@import \"dark-library\";\n:root { color-scheme: light }\n"
                 "@media (prefers-color-scheme: dark) { #pad { opacity: 0.75 } }\n"),
        imports, images, professional);
    require(dark_importer.succeeded() && warns(dark_importer, "W402"),
            "an importer that writes its own dark rules without a dark variant still warns");
    const ThemeCompileResult varied = compile_theme_package(
        package("varied", ":root { color-scheme: light dark } @media (prefers-color-scheme: dark) { #pad { opacity: 0.5 } }"),
        library, images, professional);
    require(varied.succeeded() && varied.diagnostics().empty() && (*varied.theme()).supports(ColourScheme::dark),
            "dark rules with a dark variant compile cleanly, and the theme has the variant");
}

void test_theme_supports() {
    const std::shared_ptr<const Theme> professional = test_support::professional_theme();
    require((*professional).supports(ColourScheme::light) && !(*professional).supports(ColourScheme::dark),
            "the professional theme is light only");
    require(default_theme() == gui_forms_theme(), "the default theme is GUI.Forms' own");
    require((*gui_forms_theme()).supports(ColourScheme::light) && (*gui_forms_theme()).supports(ColourScheme::dark),
            "GUI.Forms' own theme has both variants");
    const std::shared_ptr<const Theme> dark = theme_from(compile(":root { color-scheme: dark }").sheet, "dark-only");
    require(!(*dark).supports(ColourScheme::light) && (*dark).supports(ColourScheme::dark),
            "a sheet's color-scheme is the theme's");
    const std::unique_ptr<ThemeDefinition> neither = test_support::professional_definition();
    (*neither).colour_schemes = ColourSchemeSet{.light = false, .dark = false};
    bool thrown = false;
    try {
        static_cast<void>(Theme::create(*neither));
    } catch (const std::invalid_argument&) {
        thrown = true;
    }
    require(thrown, "a theme with no variant is refused");
}

struct ThemeChanges final {
    std::size_t count{};
    std::string last{};
};

struct RecordThemeChange final {
    ThemeChanges* changes{};
    void operator()(const Theme& theme) const {
        (*changes).count = (*changes).count + 1U;
        (*changes).last = std::string(theme.id());
    }
};

void test_fallback() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("root"));
    const std::shared_ptr<Pad> pad = make_control<Pad>(StableId("pad"));
    (*root).add_child(pad);
    Window window(root, Size{200.0, 100.0});
    // A light-only application theme: the windows-professional fixture (the
    // default, gui-forms, has both variants and needs no fallback).
    (*window.resources()).set_theme(test_support::professional_theme());
    ThemeChanges changes{};
    SubscriptionToken subscription = window.theme_changed().subscribe(RecordThemeChange{&changes});
    require(window.theme_fallback().absent() && window.theme().id() == "windows-professional",
            "a light window shows its light theme");
    (*pad).back_color = stxlib::Optional<Color>::of(Color::rgba(200, 30, 30));
    require((*pad).back_color_warned() && !(*pad).fore_color_warned(), "a colour set on a control is warned");
    require(!(*pad).application_colours_suspended(), "and applies under the application's theme");

    set_scheme(window, ColourScheme::dark);
    require(window.theme().id() == "gui-forms" && window.application_theme().id() == "windows-professional",
            "dark, the window shows GUI.Forms' own theme and keeps the application's");
    require(window.theme_fallback().present() && ((*window.theme_fallback().value())).theme_id == "windows-professional" &&
                ((*window.theme_fallback().value())).missing == ColourScheme::dark &&
                ((*window.theme_fallback().value())).fallback_id == "gui-forms",
            "the fallback is queryable");
    require((*window.resources()).theme_variant_missing_reported("windows-professional", ColourScheme::dark),
            "the fallback is warned");
    require(&(*pad).effective_theme() == &window.theme(), "controls take the fallback");
    require((*pad).application_colours_suspended(), "the application's colours are suspended on the fallback");
    require(changes.count == 1U && changes.last == "gui-forms", "theme_changed is raised for the fallback");

    set_scheme(window, ColourScheme::light);
    require(window.theme_fallback().absent() && window.theme().id() == "windows-professional",
            "back to light, the application's theme returns");
    require(!(*pad).application_colours_suspended(), "and with it the application's colours");
    require(changes.count == 2U && changes.last == "windows-professional", "theme_changed again");

    // A theme with both variants needs no fallback.
    window.set_theme(gui_forms_theme());
    set_scheme(window, ColourScheme::dark);
    require(window.theme_fallback().absent() && window.theme().id() == "gui-forms", "a dark variant is shown");
    // A dark-only theme in a light window falls back to light.
    window.set_theme(theme_from(compile(":root { color-scheme: dark }").sheet, "dark-only"));
    require(window.theme_fallback().absent(), "a dark-only theme in a dark window is shown");
    set_scheme(window, ColourScheme::light);
    require(window.theme_fallback().present() && ((*window.theme_fallback().value())).missing == ColourScheme::light &&
                window.theme().id() == "gui-forms",
            "a dark-only theme in a light window falls back to light");
}

void test_automatic_scheme() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("root"));
    Window window(root, Size{200.0, 100.0});
    CompositorState state{};
    state.generation = CompositorGeneration{1U};
    state.dark_scheme = true;
    window.set_compositor_state(state, true);
    require(window.presentation_settings().colour_scheme == ColourScheme::light,
            "off by default: the host's dark preference is not taken");
    ApplicationResources& resources = *window.resources();
    require(!resources.automatic_colour_scheme(), "automatic is off by default");
    resources.set_automatic_colour_scheme(true);
    require(window.presentation_settings().colour_scheme == ColourScheme::dark && window.theme_fallback().absent(),
            "on, the window takes the host's last report, and the default theme shows its dark variant");
    state.generation = CompositorGeneration{2U};
    state.dark_scheme = false;
    window.set_compositor_state(state, true);
    require(window.presentation_settings().colour_scheme == ColourScheme::light && window.theme_fallback().absent(),
            "and follows each later report");
    resources.set_automatic_colour_scheme(false);
    state.generation = CompositorGeneration{3U};
    state.dark_scheme = true;
    window.set_compositor_state(state, true);
    require(window.presentation_settings().colour_scheme == ColourScheme::light, "off again, it is not followed");
}

void test_system_colour_hints() {
    const std::string sheet = "#pad { color: env(system-accent, #102030) } "
                              "#other { color: env(system-highlight, red) }";
    const Compilation plain = compile(sheet);
    // A text colour from env() is not a role, so forced high contrast
    // cannot remap it (W201), as with a literal; nothing else is reported.
    bool only_unremappable = true;
    for (const ThemeDiagnostic& diagnostic : plain.diagnostics) {
        only_unremappable = only_unremappable && diagnostic.code == DiagnosticCode::literal_colour_unremappable;
    }
    require(plain.outcome == CompileOutcome::compiled && only_unremappable, "env() compiles, warning as a literal");
    SystemColourHints hints{};
    hints.accent.set(Color::rgba(1, 2, 3));
    const Compilation hinted = compile(sheet, hints);
    require(hinted.outcome == CompileOutcome::compiled && !(hinted.sheet == plain.sheet),
            "a hint changes what env() reads");

    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("root"));
    const std::shared_ptr<Pad> pad = make_control<Pad>(StableId("pad"));
    (*root).add_child(pad);
    Window window(root, Size{200.0, 100.0});
    window.set_theme(theme_from(plain.sheet, "env-plain"));
    const ResolvedControlRecipe plain_recipe =
        window.theme().resolve(*pad, ControlVisualRole::button, ControlVisualContext{});
    require(plain_recipe.recipe().text == Color::rgba(16, 32, 48), "without a hint, env() reads its fallback");
    window.set_theme(theme_from(hinted.sheet, "env-hinted"));
    const ResolvedControlRecipe hinted_recipe =
        window.theme().resolve(*pad, ControlVisualRole::button, ControlVisualContext{});
    require(hinted_recipe.recipe().text == Color::rgba(1, 2, 3), "with one, the host's accent");

    const char* const refused[] = {
        "#pad { color: env(system-accent) }",
        "#pad { color: env(safe-area-inset-top, #000) }",
        "#pad { color: env(system-accent, 4px) }",
        "#pad { color: env(system-accent #000) }",
    };
    for (const char* const text : refused) {
        require(compile(text).outcome == CompileOutcome::refused, std::string("refused: ") + text);
    }
}

HighContrastPalette contrast_palette(std::uint8_t shade) {
    HighContrastPalette palette = gui_forms_high_contrast_palette();
    palette.window = Color::rgba(shade, 0, 0);
    palette.window_text = Color::rgba(0, shade, 0);
    palette.button_face = Color::rgba(0, 0, shade);
    palette.button_text = Color::rgba(shade, shade, 0);
    palette.highlight = Color::rgba(0, shade, shade);
    palette.highlight_text = Color::rgba(shade, 0, shade);
    palette.gray_text = Color::rgba(shade, shade, shade);
    palette.hot_light = Color::rgba(shade, 128, 0);
    return palette;
}

// A button's normal record as the paint resolves it in `context` (which
// may be one the button gave earlier, as a kept resolution holds it): the
// plate, the edge and the ink of `palette` (the chrome plate in the
// ordinary line, the ink on chrome).
bool drawn_with(const Button& button, const ControlVisualContext& context, const HighContrastPalette& palette) {
    const ControlVisualRecipe& recipe = button.effective_theme().resolve(ControlVisualRole::button, context);
    const bool plate = recipe.material.fills.size() == 1U &&
                       recipe.material.fills[0] == MaterialFillLayer::solid(palette.button_face);
    const bool edge = recipe.material.border.present() &&
                      (*recipe.material.border.value()).color == palette.window_text;
    const bool ink = recipe.text == palette.button_text && high_contrast_palette_of(context) == palette;
    return plate && edge && ink;
}

// The same for the button's context now.
bool drawn_in(const Button& button, const HighContrastPalette& palette) {
    const ControlVisualContext context = button.visual_context();
    const bool drawn = drawn_with(button, context, palette);
    return drawn;
}

// F4, the class: forced high contrast drawing a colour that is not the
// host's. The host's palette reaches every part through its context, a
// palette change mid-run repaints in the new colours without another
// theme (a context kept from before it included), and leaving it (or a
// host with none) draws GUI.Forms' own.
void test_host_high_contrast_palette() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("root"));
    const std::shared_ptr<Button> button = make_control<Button>(StableId("button"));
    (*button).set_requested_bounds({10.0, 10.0, 80.0, 24.0});
    (*root).add_child(button);
    Window window(root, Size{200.0, 100.0});
    window.perform_layout();
    const std::shared_ptr<const Theme> shown = window.theme_ptr();
    const HighContrastPalette first = contrast_palette(200U);
    const HighContrastPalette second = contrast_palette(120U);
    CompositorState state{};
    state.generation = CompositorGeneration{1U};
    state.high_contrast = true;
    state.system_colours.high_contrast.set(first);
    window.set_compositor_state(state, true);
    require(window.presentation_settings().high_contrast && (*button).visual_context().host_high_contrast != nullptr,
            "the host's high contrast and its palette reach the control's context");
    require(drawn_in(*button, first), "every contrast colour of the button is the host palette's");
    require(window.theme_ptr() == shown, "the window keeps its theme");

    test_support::CommandLogPainter painter{};
    DamageRegion settled = window.take_damage();
    if (!settled.empty()) {
        static_cast<void>(window.paint(painter, settled.bounds()));
    }
    require(window.take_damage().empty(), "the window is painted");
    // A context taken in the first palette, as a kept resolution holds it
    // across the change (the class ASan found 2026-12-15: a record freed by
    // the hints change and read through such a context).
    const ControlVisualContext kept = (*button).visual_context();
    state.generation = CompositorGeneration{2U};
    state.system_colours.high_contrast.set(second);
    window.set_compositor_state(state, true);
    const DamageRegion changed = window.take_damage();
    require(drawn_with(*button, kept, second) && !drawn_with(*button, kept, first),
            "a context kept from before the change resolves in the new palette, never the old");
    const Rect bounds = changed.bounds();
    require(!changed.empty() && bounds.x <= 10.0 && bounds.y <= 10.0 && bounds.x + bounds.width >= 90.0 &&
                bounds.y + bounds.height >= 34.0,
            "a palette change mid-run repaints the button");
    require(drawn_in(*button, second) && !drawn_in(*button, first), "in the new palette's colours");
    require(window.theme_ptr() == shown, "and keeps the theme");

    // Made after the palette arrived: a window sharing the resources, a
    // control attached later, and a control under a theme override of its
    // own (a theme no window showed before) take the palette at once.
    const std::shared_ptr<Panel> later_root = make_control<Panel>(StableId("later.root"));
    const std::shared_ptr<Button> later_button = make_control<Button>(StableId("later.button"));
    (*later_button).set_requested_bounds({10.0, 10.0, 80.0, 24.0});
    (*later_root).add_child(later_button);
    Window later(later_root, Size{200.0, 100.0}, window.resources());
    later.set_compositor_state(state, true);
    later.perform_layout();
    require(later.presentation_settings().high_contrast && drawn_in(*later_button, second),
            "a window created under the palette draws in it");
    const std::shared_ptr<Button> attached = make_control<Button>(StableId("attached"));
    (*attached).set_requested_bounds({100.0, 10.0, 80.0, 24.0});
    (*root).add_child(attached);
    window.perform_layout();
    require(drawn_in(*attached, second), "a control attached under the palette draws in it");
    const std::shared_ptr<Button> overridden = make_control<Button>(StableId("overridden"));
    (*overridden).set_requested_bounds({10.0, 50.0, 80.0, 24.0});
    (*overridden).set_theme_override(familiar_theme(FamiliarTheme::classic));
    (*later_root).add_child(overridden);
    later.perform_layout();
    require(&(*overridden).effective_theme() != &(*later_button).effective_theme() &&
                (*overridden).visual_context().host_high_contrast != nullptr && drawn_in(*overridden, second),
            "a control under its own theme override, attached under the palette, draws in it");

    state.generation = CompositorGeneration{3U};
    state.high_contrast = false;
    state.system_colours.high_contrast.reset();
    window.set_compositor_state(state, true);
    require(!window.presentation_settings().high_contrast &&
                (*button).visual_context().host_high_contrast == nullptr,
            "leaving high contrast drops the host's palette");
    PresentationSettings forced = window.presentation_settings();
    forced.high_contrast = true;
    window.set_presentation_settings(forced);
    require((*button).visual_context().host_high_contrast == nullptr &&
                drawn_in(*button, gui_forms_high_contrast_palette()),
            "a host with no palette draws GUI.Forms' own");
}

BackdropChain chain_of(std::initializer_list<BackdropOperation> operations) {
    BackdropChain chain{};
    for (const BackdropOperation& operation : operations) static_cast<void>(chain.append(operation));
    return chain;
}

// `window { backdrop: ... }` lowers onto the window's chain (owner decisions
// 2026-11-05): the winning rule for the window's media and its root's
// classes, a role tint in the scheme in force, lowered again when the scheme
// changes; `popup` rules wait for native popup windows; an application's
// own chain holds against the theme.
void test_window_backdrop() {
    const Compilation compiled =
        compile(":root { color-scheme: light dark; ink-on-paper: #1b2733 on #f4f6fa }\n"
                "window { backdrop: blur(12px) saturate(140%) tint(role(ink-on-paper) / 0.6) }\n"
                "window.plain { backdrop: none }\n"
                "popup { backdrop: tint(black) }\n"
                "@media (prefers-color-scheme: dark) { window { backdrop: tint(#202020 / 50%) } }\n");
    require(compiled.outcome == CompileOutcome::compiled && compiled.diagnostics.empty(),
            "the backdrop sheet compiles cleanly");
    const std::shared_ptr<const Theme> theme = theme_from(compiled.sheet, "backdrops");
    const BackdropChain light = chain_of({BackdropOperation::blur(12.0), BackdropOperation::saturate(1.4),
                                          BackdropOperation::tint(Color::rgba(0xf4, 0xf6, 0xfa, 0x99))});
    const BackdropChain dark = chain_of({BackdropOperation::tint(Color::rgba(0x20, 0x20, 0x20, 0x80))});

    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("root"));
    Window window(root, Size{200.0, 100.0});
    require(window.backdrop_chain().absent(), "a theme without window rules gives no chain");
    window.set_theme(theme);
    require(window.backdrop_chain() == stxlib::Optional<BackdropChain>::of(light),
            "the window rule's chain, its role tint in the light scheme");
    set_scheme(window, ColourScheme::dark);
    require(window.backdrop_chain() == stxlib::Optional<BackdropChain>::of(dark), "the dark scheme's rule wins in dark");
    set_scheme(window, ColourScheme::light);
    require(window.backdrop_chain() == stxlib::Optional<BackdropChain>::of(light), "and light again");
    window.set_theme(gui_forms_theme());
    require(window.backdrop_chain().absent(), "another theme without window rules removes it");

    // A root with the class: `backdrop: none` wins, and no chain is set.
    const std::shared_ptr<Panel> plain_root = make_control<Panel>(StableId("plain-root"));
    std::vector<std::string> classes{};
    classes.push_back("plain");
    (*plain_root).classes = std::move(classes);
    Window plain(plain_root, Size{200.0, 100.0});
    plain.set_theme(theme);
    require(plain.backdrop_chain().absent(), "backdrop: none on the root's class removes the chain");

    // The application's chain holds against the scheme and the theme.
    const BackdropChain own = chain_of({BackdropOperation::tint(Color::rgba(10, 20, 30, 40))});
    window.set_theme(theme);
    window.set_backdrop_chain(stxlib::Optional<BackdropChain>::of(own));
    set_scheme(window, ColourScheme::dark);
    window.set_theme(gui_forms_theme());
    require(window.backdrop_chain() == stxlib::Optional<BackdropChain>::of(own), "the application's chain holds");
    window.set_backdrop_chain(stxlib::Optional<BackdropChain>::none());
    window.set_theme(theme);
    require(window.backdrop_chain().absent(), "an application's removal holds too");
}

} // namespace

int main() {
    test_control_grounds_follow_scheme();
    test_module_and_preview_grounds_follow_scheme();
    test_declaring_schemes();
    test_dark_rules_without_variant();
    test_theme_supports();
    test_fallback();
    test_automatic_scheme();
    test_system_colour_hints();
    test_host_high_contrast_palette();
    test_window_backdrop();
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "theme variant tests passed\n";
    return 0;
}
