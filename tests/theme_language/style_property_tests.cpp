// Style properties and application primitives (the theme extension). Gate:
// - validate_control_anatomy refuses every malformed style property, each
//   with its defect and index, and admits every kind (a table);
// - a definition of a registered name in a rule naming the type and part is
//   checked by kind, each defect with its code (a table), and the same name
//   in a rule naming no type stays untyped;
// - the typed winner is the untyped custom property's winner, read by a
//   primitive parameter, across the cascade's dimensions (a table: rule
//   order, class specificity, !important, state, media, inline style);
// - an arrangement property in a state rule is dropped (W107);
// - a style write's layout is decided at the settle from the final state,
//   for an arrangement property and the font (a table: a read between the
//   write and the settle, a write undone before it, a covering mark);
// - product::part_value stays current across a class change, a theme
//   change and an inline style change;
// - a theme naming a program's primitive compiles with its registry and
//   drops the primitive without it; a program primitive may not take a
//   built-in's name; a registry holds the built-ins only when it starts
//   from them;
// - control declarations round trip (anatomy and descriptors to text and
//   back, equal; text to declarations to text, equal), and malformed text
//   is refused at its line (a table);
// - a composite's <style-property> registers on its model and lock, its
//   defects each with its code (a table), and the lock refuses a changed
//   kind.
//
// - the typed cascade across a program theme and a layered user theme,
//   ordinary and !important;
// - a transition of an animatable property answers between its ends while
//   it moves, lands exactly on its end, leaves nothing on the motion clock
//   afterwards (no tick, so no mark), and lands at once under reduced
//   motion;
// - under forced high contrast a registered colour is the palette's for
//   its origin, for every colour form (a class: literal hex, named colour,
//   a role's side, the initial value), and unforced it is as written;
// - declarations carry effects and published values through a round trip;
// - an inspection's read (product::observe_value) changes nothing it
//   observes: inspected twice with a transition pending, the motion clock
//   stays unarmed and the kept answers, arrangement answers and motion
//   records are as they were.

#include "src/core/control_language/control_lock/control_lock.hpp"
#include "src/core/control_language/control_model/control_model.hpp"
#include "src/core/resolver/kept_resolutions.hpp"
#include "src/core/form_language/form_model/form_model.hpp"
#include "src/core/theme/theme/theme_access.hpp"
#include "src/core/theme/theme_compiler/theme_source_record.hpp"
#include "src/core/theme_language/compiler/theme_compiler.hpp"
#include "../support/professional_theme.hpp"
#include "../support/theme_definition_heap.hpp"
#include "gui_forms/anatomy/types/anatomy_types.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/product/resolved_product.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/user_control.hpp"
#include "gui_forms/engine/control_declarations/control_declarations.hpp"
#include "gui_forms/engine/effect_registry/effect_registry.hpp"
#include "gui_forms/engine/motion_clock/motion_clock.hpp"
#include "gui_forms/resources/application_resources/application_resources.hpp"
#include "gui_forms/engine/primitive_registry/primitive_registry.hpp"
#include "gui_forms/engine/theme_engine/theme_engine.hpp"
#include "gui_forms/engine/theme_rules/theme_rules.hpp"
#include "gui_forms/types/engine_types/engine_types.hpp"
#include "gui_forms/presentation/presentation_types.hpp"
#include "gui_forms/engine/part_painting/part_painting.hpp"
#include "gui_forms/theme/theme/theme.hpp"
#include "gui_forms/theme/types/theme_types.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"

#include <stxlib/optional.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace gui_forms;

int failures = 0;

void require(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

bool near(double left, double right) {
    return std::abs(left - right) <= 1.0e-6;
}

// -- the tank: one keyed face, a custom state and one property of each kind.

constexpr std::array<PartDeclaration, 1> tank_parts{{
    {.name = "face", .role = PartRole::face, .composed_from = {}, .states = {}},
}};
constexpr std::array<CustomStateDeclaration, 1> tank_custom_states{{{.name = "alarm"}}};
constexpr std::array<std::string_view, 3> head_shapes{"flat", "dished", "hemispherical"};
constexpr std::array<StylePropertyDeclaration, 7> tank_properties{{
    {.name = "--lift", .part = "face", .kind = StylePropertyKind::number, .minimum = 0.0, .maximum = 1.0,
     .initial_number = 0.2, .animatable = true},
    {.name = "--wall", .part = "", .kind = StylePropertyKind::length, .minimum = 1.0, .maximum = 12.0,
     .initial_number = 2.0, .use = StylePropertyUse::arrangement},
    {.name = "--marks", .part = "face", .kind = StylePropertyKind::integer, .minimum = 0.0, .maximum = 20.0,
     .initial_number = 4.0},
    {.name = "--tint", .part = "face", .kind = StylePropertyKind::colour, .initial_colour = Color::rgba(1, 2, 3, 255),
     .animatable = true},
    {.name = "--head", .part = "face", .kind = StylePropertyKind::choice, .choices = head_shapes,
     .initial_choice = 1U},
    {.name = "--lit", .part = "face", .kind = StylePropertyKind::boolean},
    {.name = "--sweep", .part = "face", .kind = StylePropertyKind::angle, .minimum = 0.0, .maximum = 360.0,
     .initial_number = 90.0, .animatable = true},
}};
const ControlAnatomy tank_anatomy{.control_id = "tank",
                                  .parts = tank_parts,
                                  .states = {},
                                  .custom_states = tank_custom_states,
                                  .item_systems = {},
                                  .style_properties = tank_properties};

AnatomyStateSet alarm_states() {
    AnatomyStateSet states{};
    states.insert(CustomStateIndex{0U});
    return states;
}

class Tank final : public Control {
public:
    explicit Tank(StableId stable_id) : Control(std::move(stable_id)) {}
    [[nodiscard]] const ControlAnatomy& anatomy() const noexcept override { return tank_anatomy; }
    [[nodiscard]] PartPaint face(AnatomyStateSet states) const {
        PartPaint part{};
        part.role = PartRole::face;
        part.family = ControlVisualRole::button;
        part.bounds = Rect{20.0, 20.0, 40.0, 24.0};
        part.states = states;
        part.key.set(PartKey{"face", {}, {}});
        return part;
    }
};

struct TankWindow final {
    std::shared_ptr<Panel> root;
    std::shared_ptr<Tank> tank;
    std::unique_ptr<Window> window;
};

std::unique_ptr<TankWindow> make_tank_window(const std::shared_ptr<const Theme>& theme,
                                             std::shared_ptr<ApplicationResources> resources = nullptr) {
    std::unique_ptr<TankWindow> made = std::make_unique<TankWindow>();
    TankWindow& held = *made;
    held.root = make_control<Panel>(StableId("root"));
    held.tank = make_control<Tank>(StableId("tank"));
    (*held.tank).set_requested_bounds(Rect{100.0, 100.0, 100.0, 80.0});
    (*held.root).add_child(held.tank);
    held.window = resources == nullptr
        ? std::make_unique<Window>(held.root, Size{400.0, 300.0})
        : std::make_unique<Window>(held.root, Size{400.0, 300.0}, std::move(resources));
    (*held.window).set_theme(theme);
    return made;
}

// The compile of `sheet` against the tank and `registry`.
struct Compiled final {
    theme_language::CompileOutcome outcome{theme_language::CompileOutcome::refused};
    ThemeRuleSheet rules{};
    std::vector<theme_language::ThemeDiagnostic> diagnostics{};
    std::vector<std::string> defined{};
};

Compiled compile_sheet(std::string_view sheet, const PrimitiveRegistry& registry, bool user_theme = false) {
    theme_language::ThemeSource source{};
    source.file = "style.theme.css";
    source.text = sheet;
    const std::array<ControlAnatomy, 1> controls{{tank_anatomy}};
    const theme_language::ThemeCompileInput input{.source = source,
                                                  .registry = registry,
                                                  .vocabulary = theme_language::SelectorVocabulary{controls},
                                                  .published_values = {},
                                                  .resources = {},
                                                  .images = {},
                                                  .requires_engine = current_engine_version,
                                                  .user_theme = user_theme};
    Compiled result{};
    theme_language::ThemeCompiler compiler{};
    theme_language::ThemeDiagnosticList diagnostics{};
    result.outcome = compiler.compile(input, result.rules, diagnostics);
    result.diagnostics.assign(diagnostics.records().begin(), diagnostics.records().end());
    compiler.append_defined_names(result.defined);
    std::sort(result.defined.begin(), result.defined.end());
    return result;
}

bool has_code(const Compiled& compiled, theme_language::DiagnosticCode code) {
    for (const theme_language::ThemeDiagnostic& diagnostic : compiled.diagnostics) {
        if (diagnostic.code == code) return true;
    }
    return false;
}

// A theme of `sheet` against `registry` (held by the theme), keeping its
// source as a compiled package does.
std::shared_ptr<const Theme> theme_from(std::string_view sheet, const PrimitiveRegistry& registry) {
    const Compiled compiled = compile_sheet(sheet, registry);
    require(compiled.outcome == theme_language::CompileOutcome::compiled, std::string("compiles: ") + std::string(sheet));
    const std::unique_ptr<ThemeDefinition> definition = test_support::professional_definition();
    (*definition).id = "style-property-test";
    (*definition).rules = compiled.rules;
    (*definition).primitives = &registry == &builtin_primitive_registry() ? nullptr : &registry;
    std::shared_ptr<detail::ThemeSourceRecord> record = std::make_shared<detail::ThemeSourceRecord>();
    (*record).text = std::string(sheet);
    (*record).file = "style.theme.css";
    (*record).controls.push_back(tank_anatomy);
    (*record).defined_names = compiled.defined;
    (*record).requires_engine = current_engine_version;
    std::shared_ptr<const detail::ThemeSourceRecord> kept(std::move(record));
    std::shared_ptr<const Theme> theme = detail::ThemeAccess::create_holding(*definition, {}, std::move(kept));
    return theme;
}

std::shared_ptr<const Theme> theme_from(std::string_view sheet) {
    return theme_from(sheet, builtin_primitive_registry());
}

// -- 1. anatomy validation ----------------------------------------------------

struct ValidationCase final {
    std::string_view label;
    StylePropertyDeclaration property;
    AnatomyDefect expected;
};

constexpr std::array<std::string_view, 0> no_choices{};
constexpr std::array<std::string_view, 2> repeated_choices{"on", "on"};
constexpr std::array<std::string_view, 2> unkebab_choices{"On", "off"};
constexpr std::array<std::string_view, 2> two_choices{"on", "off"};

void test_anatomy_validation() {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const std::array<ValidationCase, 26> cases{{
        {"a number", {.name = "--a", .minimum = 0.0, .maximum = 1.0}, AnatomyDefect::none},
        {"a part's colour", {.name = "--a", .part = "face", .kind = StylePropertyKind::colour}, AnatomyDefect::none},
        {"an animatable angle", {.name = "--a", .kind = StylePropertyKind::angle, .maximum = 1.0, .animatable = true},
         AnatomyDefect::none},
        {"a choice", {.name = "--a", .kind = StylePropertyKind::choice, .choices = two_choices}, AnatomyDefect::none},
        {"a boolean", {.name = "--a", .kind = StylePropertyKind::boolean}, AnatomyDefect::none},
        {"no dashes", {.name = "wall", .maximum = 1.0}, AnatomyDefect::style_property_name_invalid},
        {"upper case", {.name = "--Wall", .maximum = 1.0}, AnatomyDefect::style_property_name_invalid},
        {"dashes alone", {.name = "--", .maximum = 1.0}, AnatomyDefect::style_property_name_invalid},
        {"a double hyphen", {.name = "--a--b", .maximum = 1.0}, AnatomyDefect::style_property_name_invalid},
        {"a trailing hyphen", {.name = "--a-", .maximum = 1.0}, AnatomyDefect::style_property_name_invalid},
        {"an engine input", {.name = "--pointer-x", .maximum = 1.0}, AnatomyDefect::style_property_name_reserved},
        {"an undeclared part", {.name = "--a", .part = "lid", .maximum = 1.0},
         AnatomyDefect::style_property_part_undeclared},
        {"a kind out of range", {.name = "--a", .kind = static_cast<StylePropertyKind>(9), .maximum = 1.0},
         AnatomyDefect::style_property_kind_out_of_range},
        {"a use out of range", {.name = "--a", .maximum = 1.0, .use = static_cast<StylePropertyUse>(9)},
         AnatomyDefect::style_property_use_out_of_range},
        {"an empty range", {.name = "--a", .minimum = 5.0, .maximum = 5.0}, AnatomyDefect::style_property_range_invalid},
        {"an inverted range", {.name = "--a", .minimum = 5.0, .maximum = 1.0},
         AnatomyDefect::style_property_range_invalid},
        {"a range not finite", {.name = "--a", .minimum = 0.0, .maximum = nan},
         AnatomyDefect::style_property_range_invalid},
        {"an integer's fractional end", {.name = "--a", .kind = StylePropertyKind::integer, .minimum = 0.5, .maximum = 3.0},
         AnatomyDefect::style_property_range_invalid},
        {"an initial past the range", {.name = "--a", .maximum = 1.0, .initial_number = 2.0},
         AnatomyDefect::style_property_initial_out_of_range},
        {"an integer's fractional initial",
         {.name = "--a", .kind = StylePropertyKind::integer, .maximum = 3.0, .initial_number = 1.5},
         AnatomyDefect::style_property_initial_out_of_range},
        {"a choice past the keywords",
         {.name = "--a", .kind = StylePropertyKind::choice, .choices = two_choices, .initial_choice = 2U},
         AnatomyDefect::style_property_initial_out_of_range},
        {"no keywords", {.name = "--a", .kind = StylePropertyKind::choice, .choices = no_choices},
         AnatomyDefect::style_property_choices_invalid},
        {"a repeated keyword", {.name = "--a", .kind = StylePropertyKind::choice, .choices = repeated_choices},
         AnatomyDefect::style_property_choices_invalid},
        {"a keyword not kebab case", {.name = "--a", .kind = StylePropertyKind::choice, .choices = unkebab_choices},
         AnatomyDefect::style_property_choices_invalid},
        {"an animatable integer", {.name = "--a", .kind = StylePropertyKind::integer, .maximum = 1.0, .animatable = true},
         AnatomyDefect::style_property_not_animatable},
        {"an animatable boolean", {.name = "--a", .kind = StylePropertyKind::boolean, .animatable = true},
         AnatomyDefect::style_property_not_animatable},
    }};
    for (const ValidationCase& item : cases) {
        // The case second, after a valid one, so its index is 1.
        const std::array<StylePropertyDeclaration, 2> properties{
            {{.name = "--first", .minimum = 0.0, .maximum = 1.0}, item.property}};
        ControlAnatomy anatomy = tank_anatomy;
        anatomy.style_properties = properties;
        const AnatomyValidation validation = validate_control_anatomy(anatomy);
        const bool expected = validation.defect == item.expected &&
                              (item.expected == AnatomyDefect::none || validation.index == 1U);
        if (!expected) std::cerr << "  got " << anatomy_defect_name(validation.defect) << '\n';
        require(expected, std::string("validation: ") + std::string(item.label));
    }
    // A duplicate for the same part, and the same name for another part.
    const std::array<StylePropertyDeclaration, 3> repeated{{{.name = "--a", .maximum = 1.0},
                                                            {.name = "--a", .part = "face", .maximum = 1.0},
                                                            {.name = "--a", .maximum = 1.0}}};
    ControlAnatomy duplicate = tank_anatomy;
    duplicate.style_properties = repeated;
    const AnatomyValidation twice = validate_control_anatomy(duplicate);
    require(twice.defect == AnatomyDefect::duplicate_style_property && twice.index == 2U,
            "a name twice for the same part is a duplicate; once more for another part is not");
    std::array<StylePropertyDeclaration, maximum_style_properties + 1U> many{};
    std::array<std::string, maximum_style_properties + 1U> names{};
    for (std::size_t index = 0U; index < many.size(); ++index) {
        names[index] = "--p" + std::to_string(index);
        many[index] = StylePropertyDeclaration{.name = names[index], .maximum = 1.0};
    }
    ControlAnatomy crowded = tank_anatomy;
    crowded.style_properties = many;
    require(validate_control_anatomy(crowded).defect == AnatomyDefect::too_many_style_properties,
            "more than maximum_style_properties");
    require(validate_control_anatomy(tank_anatomy).defect == AnatomyDefect::none, "the tank's anatomy is valid");
}

// -- 2. kind checking ---------------------------------------------------------

struct KindCase final {
    std::string_view sheet;
    // None: compiles; else the code that refuses it or, for a warning,
    // that it reports.
    stxlib::Optional<theme_language::DiagnosticCode> code;
};

void test_kind_checking() {
    using theme_language::DiagnosticCode;
    const stxlib::Optional<DiagnosticCode> ok = stxlib::Optional<DiagnosticCode>::none();
    const std::array<KindCase, 30> cases{{
        {"tank::part(face) { --lift: 0.5 }", ok},
        {"tank::part(face) { --lift: 1.5 }", stxlib::Optional<DiagnosticCode>::of(DiagnosticCode::value_out_of_range)},
        {"tank::part(face) { --lift: #ff0000 }", stxlib::Optional<DiagnosticCode>::of(DiagnosticCode::value_wrong_kind)},
        {"tank::part(face) { --lift: 5px }", stxlib::Optional<DiagnosticCode>::of(DiagnosticCode::unit_not_admitted)},
        {":root { --x: 0.3 } tank::part(face) { --lift: var(--x) }", ok},
        {":root { --x: 3 } tank::part(face) { --lift: var(--x) }",
         stxlib::Optional<DiagnosticCode>::of(DiagnosticCode::value_out_of_range)},
        {"tank::part(face) { --lift: 0.1 0.2 }", stxlib::Optional<DiagnosticCode>::of(DiagnosticCode::value_syntax)},
        {"tank::part(face) { --lift: inherit }",
         stxlib::Optional<DiagnosticCode>::of(DiagnosticCode::value_form_not_admitted)},
        {"tank::part(face) { --lift: initial }", ok},
        {"tank::part(face) { --lift: calc(var(--pointer-x) / 100) }",
         stxlib::Optional<DiagnosticCode>::of(DiagnosticCode::value_form_not_admitted)},
        {"tank::part(face) { --marks: 3 }", ok},
        {"tank::part(face) { --marks: 2.5 }", stxlib::Optional<DiagnosticCode>::of(DiagnosticCode::value_wrong_kind)},
        {"tank::part(face) { --marks: 21 }", stxlib::Optional<DiagnosticCode>::of(DiagnosticCode::value_out_of_range)},
        {"tank::part(face) { --sweep: 45deg }", ok},
        {"tank::part(face) { --sweep: 0.25turn }", ok},
        {"tank::part(face) { --sweep: 0 }", ok},
        {"tank::part(face) { --sweep: 10px }", stxlib::Optional<DiagnosticCode>::of(DiagnosticCode::unit_not_admitted)},
        {"tank::part(face) { --sweep: 400deg }", stxlib::Optional<DiagnosticCode>::of(DiagnosticCode::value_out_of_range)},
        {"tank { --wall: 3px }", ok},
        {"tank { --wall: 1em }", ok},
        {"tank { --wall: 2 }", stxlib::Optional<DiagnosticCode>::of(DiagnosticCode::unit_not_admitted)},
        {"tank { --wall: 50px }", stxlib::Optional<DiagnosticCode>::of(DiagnosticCode::value_out_of_range)},
        {"tank::part(face) { --tint: #ff0000 }", ok},
        {"tank::part(face) { --tint: red }", ok},
        {"tank::part(face) { --tint: 3 }", stxlib::Optional<DiagnosticCode>::of(DiagnosticCode::value_wrong_kind)},
        {"tank::part(face) { --head: dished }", ok},
        {"tank::part(face) { --head: round }", stxlib::Optional<DiagnosticCode>::of(DiagnosticCode::keyword_unknown)},
        {"tank::part(face) { --lit: yes }", stxlib::Optional<DiagnosticCode>::of(DiagnosticCode::keyword_unknown)},
        // The same names where no rule names the type and part: untyped.
        {".loud { --lift: #ff0000 } tank { --lift: red; --marks: 2.5 }", ok},
        // An arrangement property in a state rule: dropped with W107.
        {"tank:state(alarm) { --wall: 5px }",
         stxlib::Optional<DiagnosticCode>::of(DiagnosticCode::property_not_admitted)},
    }};
    for (const KindCase& item : cases) {
        const Compiled compiled = compile_sheet(item.sheet, builtin_primitive_registry());
        bool expected = false;
        if (item.code.absent()) {
            expected = compiled.outcome == theme_language::CompileOutcome::compiled;
        } else {
            const DiagnosticCode code = *item.code.value();
            const bool warning = theme_language::diagnostic_severity(code) == theme_language::DiagnosticSeverity::warning;
            const bool outcome = warning ? compiled.outcome == theme_language::CompileOutcome::compiled
                                         : compiled.outcome == theme_language::CompileOutcome::refused;
            expected = outcome && has_code(compiled, code);
        }
        if (!expected) {
            for (const theme_language::ThemeDiagnostic& diagnostic : compiled.diagnostics) {
                std::cerr << "  " << static_cast<int>(diagnostic.code) << " " << diagnostic.detail << '\n';
            }
        }
        require(expected, std::string("kind: ") + std::string(item.sheet));
    }
}

// -- 3. the typed winner is the untyped winner --------------------------------

PrimitiveParameterIndex amplitude_index() {
    const EnginePrimitive* const bulge = builtin_primitive_registry().find("bulge");
    const stxlib::Optional<PrimitiveParameterIndex> found = bulge == nullptr
                                                                ? stxlib::Optional<PrimitiveParameterIndex>::none()
                                                                : find_parameter((*bulge).descriptor(), "amplitude");
    return found.present() ? (*found.value()) : PrimitiveParameterIndex{};
}

// The untyped reading: the bulge's amplitude, `var(--lift, 0.2)`.
double untyped_lift(const TankWindow& held, AnatomyStateSet states) {
    const Tank& tank = *held.tank;
    const ThemeEngine::PartPlan plan = (*held.window).theme().engine().plan(tank, tank.face(states));
    if (plan.resolution.outcome != CompiledThemeRules::Outcome::primitive) return -1.0;
    return plan.resolution.parameters[amplitude_index()].number;
}

struct CascadeCase final {
    std::string_view label;
    std::string_view definitions;
    std::string_view classes;
    std::string_view inline_style;
    bool alarm{};
    bool reduced_motion{};
    double expected{};
};

void test_typed_winner_is_untyped_winner() {
    const std::array<CascadeCase, 9> cases{{
        {"no definition", "", "", "", false, false, 0.2},
        {"one definition", "tank::part(face) { --lift: 0.4 }", "", "", false, false, 0.4},
        {"the later of two", "tank::part(face) { --lift: 0.4 } tank::part(face) { --lift: 0.5 }", "", "", false,
         false, 0.5},
        {"a class rule over a type rule",
         "tank.loud::part(face) { --lift: 0.7 } tank::part(face) { --lift: 0.4 }", "loud", "", false, false, 0.7},
        {"the class rule not matching", "tank.loud::part(face) { --lift: 0.7 } tank::part(face) { --lift: 0.4 }", "",
         "", false, false, 0.4},
        {"!important over specificity",
         "tank::part(face) { --lift: 0.9 !important } tank.loud::part(face) { --lift: 0.7 }", "loud", "", false, false,
         0.9},
        {"a state", "tank::part(face) { --lift: 0.4 } tank::part(face):state(alarm) { --lift: 0.8 }", "", "", true,
         false, 0.8},
        {"a media condition",
         "tank::part(face) { --lift: 0.4 } @media (prefers-reduced-motion: reduce) { tank::part(face) { --lift: 0.3 } }",
         "", "", false, true, 0.3},
        {"an inline style", "tank::part(face) { --lift: 0.4 }", "", "::part(face) { --lift: 0.6 }", false, false, 0.6},
    }};
    for (const CascadeCase& item : cases) {
        std::string sheet(item.definitions);
        sheet += " tank::part(face) { primitive: bulge; amplitude: var(--lift, 0.2) }";
        const std::shared_ptr<const Theme> theme = theme_from(sheet);
        const std::unique_ptr<TankWindow> held = make_tank_window(theme);
        Tank& tank = *(*held).tank;
        if (!item.classes.empty()) static_cast<void>(tank.add_class(std::string(item.classes)));
        if (!item.inline_style.empty()) {
            const InlineStyleResult result = tank.set_inline_style(item.inline_style);
            require(result.succeeded(), std::string("inline style applies: ") + std::string(item.label));
        }
        if (item.reduced_motion) {
            PresentationSettings settings = (*(*held).window).presentation_settings();
            settings.reduced_motion = true;
            (*(*held).window).set_presentation_settings(settings);
        }
        const AnatomyStateSet states = item.alarm ? alarm_states() : AnatomyStateSet{};
        const double untyped = untyped_lift(*held, states);
        const StyleValue typed = product::part_value(tank, "face", "--lift", states);
        const bool same = near(untyped, typed.number) && near(typed.number, item.expected);
        if (!same) std::cerr << "  untyped " << untyped << ", typed " << typed.number << '\n';
        require(same, std::string("same winner: ") + std::string(item.label));
        require(typed.authored == !item.definitions.empty(), std::string("authored: ") + std::string(item.label));
        require(typed.kind == StylePropertyKind::number, "the value carries its kind");
    }
}

// -- 4. an arrangement property is the control's at rest ----------------------

void test_arrangement_not_in_states() {
    const std::shared_ptr<const Theme> theme = theme_from("tank { --wall: 3px } tank:state(alarm) { --wall: 5px }");
    const std::unique_ptr<TankWindow> held = make_tank_window(theme);
    const Tank& tank = *(*held).tank;
    const StyleValue at_rest = product::part_value(tank, "", "--wall");
    const StyleValue alarmed = product::part_value(tank, "", "--wall", alarm_states());
    require(near(at_rest.number, 3.0) && at_rest.authored, "the rule naming no state defines it");
    require(near(alarmed.number, 3.0), "the state rule's definition was dropped");
}

// -- 4b. a style write's layout is decided at the settle ----------------------
//
// The class this hunts: a decision made at the write instead of the
// settle (write, record, settle, present). The write records a mark; the
// settle decides from the final state whether a layout is owed, against
// the answers that stood before the first write. Each case reads
// `measure_generation()`, which every measure mark advances.

enum class StyleWriteRead : std::uint8_t { wall, font };

struct SettleCase final {
    std::string_view label;
    StyleWriteRead read;
    // Writes between two settles, after the first answer was given.
    void (*write)(Tank& tank, Panel& root);
    // Read the property again between the writes and the settle.
    bool read_before_settle;
    bool layout_owed;
};

void read_answer(const Tank& tank, const StyleWriteRead read) {
    if (read == StyleWriteRead::wall) {
        static_cast<void>(product::part_value(tank, "", "--wall"));
    } else {
        static_cast<void>(tank.text_font(FontSpec{}));
    }
}

// The writes of the cases.
void add_thick(Tank& tank, Panel&) { static_cast<void>(tank.add_class("thick")); }

void add_and_remove_thick(Tank& tank, Panel&) {
    static_cast<void>(tank.add_class("thick"));
    static_cast<void>(tank.remove_class("thick"));
}

void add_quiet(Tank& tank, Panel&) { static_cast<void>(tank.add_class("quiet")); }

void add_thick_under_covering_mark(Tank& tank, Panel& root) {
    static_cast<void>(tank.add_class("thick"));
    root.ceremonial = true;
}

void add_big(Tank& tank, Panel&) { static_cast<void>(tank.add_class("big")); }

void add_and_remove_big(Tank& tank, Panel&) {
    static_cast<void>(tank.add_class("big"));
    static_cast<void>(tank.remove_class("big"));
}

const std::array<SettleCase, 7> settle_cases{{
    {"an arrangement property's change owes a layout", StyleWriteRead::wall, add_thick, false, true},
    {"a read between the write and the settle hides nothing", StyleWriteRead::wall, add_thick, true, true},
    {"a write and its undoing before the settle owe none", StyleWriteRead::wall, add_and_remove_thick, true, false},
    {"a class naming no arrangement value owes none", StyleWriteRead::wall, add_quiet, false, false},
    {"a covering paint-and-style mark of the parent keeps the decision", StyleWriteRead::wall,
     add_thick_under_covering_mark, true, true},
    {"a font's change owes a layout", StyleWriteRead::font, add_big, true, true},
    {"a font's write and undoing owe none", StyleWriteRead::font, add_and_remove_big, true, false},
}};

void test_layout_decided_at_settle() {
    const std::shared_ptr<const Theme> theme =
        theme_from("tank { --wall: 3px } tank.thick { --wall: 6px } tank.quiet::part(face) { --marks: 2 } "
                   "tank.big { font-size: 20px }");
    for (const SettleCase& entry : settle_cases) {
        const std::unique_ptr<TankWindow> held = make_tank_window(theme);
        Tank& tank = *(*held).tank;
        Window& window = *(*held).window;
        read_answer(tank, entry.read);
        window.perform_layout();
        const std::uint64_t before = tank.measure_generation();
        // No read of the generation here: measure_generation is itself a
        // settle (ReadSettle::marks), so it would decide. A decision made
        // at the write shows in the cases a later write undoes, which owe
        // nothing only when the settle decides from the final state.
        entry.write(tank, *(*held).root);
        if (entry.read_before_settle) read_answer(tank, entry.read);
        window.perform_layout();
        const bool laid_out = tank.measure_generation() != before;
        require(laid_out == entry.layout_owed, std::string(entry.label) + ": decided at the settle");
    }
}

// -- 5. part_value stays current ----------------------------------------------

void test_value_stays_current() {
    const std::shared_ptr<const Theme> first =
        theme_from("tank::part(face) { --marks: 5; --head: flat; --lit: true; --tint: #102030 } "
                   "tank.loud::part(face) { --marks: 9 }");
    const std::shared_ptr<const Theme> second = theme_from("tank::part(face) { --marks: 7 }");
    const std::unique_ptr<TankWindow> held = make_tank_window(first);
    Tank& tank = *(*held).tank;
    require(near(product::part_value(tank, "face", "--marks").number, 5.0), "the theme's value");
    const StyleValue head = product::part_value(tank, "face", "--head");
    require(head.kind == StylePropertyKind::choice && head.choice == 0U, "a choice by position");
    require(product::part_value(tank, "face", "--lit").boolean, "a boolean");
    require(product::part_value(tank, "face", "--tint").colour == Color::rgba(0x10, 0x20, 0x30, 0xff), "a colour");
    static_cast<void>(tank.add_class("loud"));
    require(near(product::part_value(tank, "face", "--marks").number, 9.0), "a class change is a style mark");
    static_cast<void>(tank.remove_class("loud"));
    require(near(product::part_value(tank, "face", "--marks").number, 5.0), "and its removal");
    const InlineStyleResult styled = tank.set_inline_style("::part(face) { --marks: 11 }");
    require(styled.succeeded(), "an inline style applies");
    require(near(product::part_value(tank, "face", "--marks").number, 11.0), "an inline style change");
    static_cast<void>(tank.set_inline_style(""));
    require(near(product::part_value(tank, "face", "--marks").number, 5.0), "the inline style cleared");
    (*(*held).window).set_theme(second);
    require(near(product::part_value(tank, "face", "--marks").number, 7.0), "a theme change");
    const StyleValue undefined = product::part_value(tank, "face", "--head");
    require(!undefined.authored && undefined.choice == 1U, "a name the new theme does not define: its initial value");
}

// -- 6. application primitives ------------------------------------------------

constexpr std::array<PartRole, 1> arc_roles{PartRole::face};
constexpr std::array<PrimitiveParameterDeclaration, 1> arc_parameters{
    {{.name = "reach", .kind = PrimitiveParameterKind::number, .minimum = 0.0, .maximum = 1.0, .default_number = 0.5}}};

// A program primitive drawing nothing, of `name`.
class StubPrimitive final : public EnginePrimitive {
public:
    explicit StubPrimitive(std::string_view name) {
        descriptor_.name = name;
        descriptor_.introduced = EngineVersion{0, 1};
        descriptor_.roles = arc_roles;
        descriptor_.parameters = arc_parameters;
        descriptor_.cost = PrimitiveCost{1U, 0U, 0U};
    }
    [[nodiscard]] const PrimitiveDescriptor& descriptor() const noexcept override { return descriptor_; }

private:
    void derive(const PrimitiveParameterBlock&, const PrimitiveTarget&, std::span<double>) const noexcept override {}
    FillOutcome fill(const PrimitiveParameterBlock&, const PrimitiveTarget&, std::span<const double>,
              const PartRasterView& destination) const noexcept override {
        std::fill(destination.pixels.begin(), destination.pixels.end(), std::uint8_t{0});
        return FillOutcome::drawn;
    }
    PrimitiveDescriptor descriptor_{};
};

const StubPrimitive scale_arc{"scale_arc"};
const StubPrimitive false_bulge{"bulge"};

void test_application_primitives() {
    PrimitiveRegistry primitives = builtin_primitive_registry();
    require(holds_builtin_primitives(primitives), "a copy of the built-ins holds them");
    require(primitives.register_primitive(scale_arc) == RegistrationOutcome::registered, "a program primitive");
    require(primitives.register_primitive(false_bulge) == RegistrationOutcome::duplicate_name,
            "a program primitive may not take a built-in's name");
    require(holds_builtin_primitives(primitives), "registering after them keeps them");
    PrimitiveRegistry alone{};
    static_cast<void>(alone.register_primitive(scale_arc));
    require(!holds_builtin_primitives(alone), "a registry of the program's alone does not hold them");

    constexpr std::string_view sheet = "tank::part(face) { primitive: scale-arc; reach: 0.7 }";
    const Compiled with = compile_sheet(sheet, primitives);
    require(with.outcome == theme_language::CompileOutcome::compiled &&
                !has_code(with, theme_language::DiagnosticCode::unknown_primitive),
            "the theme compiles with the program's registry");
    const Compiled without = compile_sheet(sheet, builtin_primitive_registry());
    require(has_code(without, theme_language::DiagnosticCode::unknown_primitive),
            "without it the primitive is unknown and dropped");
    const std::shared_ptr<const Theme> theme = theme_from(sheet, primitives);
    require(&(*theme).engine().registry() == &primitives, "the theme holds the program's registry");
    const std::unique_ptr<TankWindow> held = make_tank_window(theme);
    const Tank& tank = *(*held).tank;
    const ThemeEngine::PartPlan plan = (*theme).engine().plan(tank, tank.face(AnatomyStateSet{}));
    require(plan.resolution.primitive == &scale_arc, "the engine selects the program's primitive");
}

// -- 7. control declarations --------------------------------------------------

bool same_parts(std::span<const PartDeclaration> left, std::span<const PartDeclaration> right) {
    if (left.size() != right.size()) return false;
    for (std::size_t index = 0U; index < left.size(); ++index) {
        const bool same = left[index].name == right[index].name && left[index].role == right[index].role &&
                          left[index].composed_from == right[index].composed_from &&
                          std::equal(left[index].states.begin(), left[index].states.end(),
                                     right[index].states.begin(), right[index].states.end());
        if (!same) return false;
    }
    return true;
}

bool same_style(const StylePropertyDeclaration& left, const StylePropertyDeclaration& right) {
    const bool same = left.name == right.name && left.part == right.part && left.kind == right.kind &&
                      left.minimum == right.minimum && left.maximum == right.maximum &&
                      left.initial_number == right.initial_number && left.initial_colour == right.initial_colour &&
                      std::equal(left.choices.begin(), left.choices.end(), right.choices.begin(), right.choices.end()) &&
                      left.initial_choice == right.initial_choice && left.initial_boolean == right.initial_boolean &&
                      left.use == right.use && left.animatable == right.animatable;
    return same;
}

bool same_anatomy(const ControlAnatomy& left, const ControlAnatomy& right) {
    if (left.control_id != right.control_id || !same_parts(left.parts, right.parts)) return false;
    if (!std::equal(left.states.begin(), left.states.end(), right.states.begin(), right.states.end())) return false;
    if (left.custom_states.size() != right.custom_states.size()) return false;
    for (std::size_t index = 0U; index < left.custom_states.size(); ++index) {
        if (left.custom_states[index].name != right.custom_states[index].name) return false;
    }
    if (left.item_systems.size() != right.item_systems.size()) return false;
    for (std::size_t index = 0U; index < left.item_systems.size(); ++index) {
        const ItemSystemDeclaration& one = left.item_systems[index];
        const ItemSystemDeclaration& other = right.item_systems[index];
        if (one.name != other.name || !same_parts(one.parts, other.parts)) return false;
        if (!std::equal(one.states.begin(), one.states.end(), other.states.begin(), other.states.end())) return false;
        if (one.custom_states.size() != other.custom_states.size()) return false;
    }
    if (left.style_properties.size() != right.style_properties.size()) return false;
    for (std::size_t index = 0U; index < left.style_properties.size(); ++index) {
        if (!same_style(left.style_properties[index], right.style_properties[index])) return false;
    }
    return true;
}

constexpr std::array<AnatomyState, 2> row_states{AnatomyState::selected, AnatomyState::hot};
constexpr std::array<PartDeclaration, 2> row_parts{{
    {.name = "row_label", .role = PartRole::label, .composed_from = {}, .states = row_states},
    {.name = "row_mark", .role = PartRole::indicator, .composed_from = "check_box", .states = {}},
}};
constexpr std::array<ItemSystemDeclaration, 1> gauge_systems{
    {{.name = "row", .parts = row_parts, .states = row_states, .custom_states = tank_custom_states}}};
constexpr std::array<AnatomyState, 2> gauge_states{AnatomyState::normal, AnatomyState::disabled};
constexpr std::array<StylePropertyDeclaration, 2> gauge_properties{{
    {.name = "--needle-length", .kind = StylePropertyKind::length, .minimum = 0.125, .maximum = 0.95,
     .initial_number = 1.0 / 3.0, .use = StylePropertyUse::arrangement, .animatable = true},
    {.name = "--tick-shape", .part = "face", .kind = StylePropertyKind::choice, .choices = head_shapes,
     .initial_choice = 2U},
}};
const ControlAnatomy gauge_anatomy{.control_id = "dial_gauge",
                                   .parts = tank_parts,
                                   .states = gauge_states,
                                   .custom_states = tank_custom_states,
                                   .item_systems = gauge_systems,
                                   .style_properties = gauge_properties};

void test_declarations_round_trip() {
    PrimitiveRegistry primitives = builtin_primitive_registry();
    static_cast<void>(primitives.register_primitive(scale_arc));
    const std::array<ControlAnatomy, 2> controls{{tank_anatomy, gauge_anatomy}};
    const std::string text = write_control_declarations(controls, &primitives);
    const ControlDeclarationsRead read = read_control_declarations(text);
    if (read.declarations == nullptr) std::cerr << "  line " << read.line << ": " << read.error << '\n';
    require(read.declarations != nullptr, "the written text reads");
    if (read.declarations == nullptr) return;
    const ControlDeclarations& declarations = *read.declarations;
    require(declarations.controls().size() == 2U && same_anatomy(declarations.controls()[0], tank_anatomy) &&
                same_anatomy(declarations.controls()[1], gauge_anatomy),
            "anatomy to text to anatomy, equal");
    const EnginePrimitive* const stand_in = declarations.primitives().find("scale_arc");
    require(stand_in != nullptr && holds_builtin_primitives(declarations.primitives()),
            "the declared primitive after the built-ins");
    if (stand_in != nullptr) {
        const PrimitiveDescriptor& read_descriptor = (*stand_in).descriptor();
        const PrimitiveDescriptor& own = scale_arc.descriptor();
        require(read_descriptor.parameters.size() == 1U && read_descriptor.parameters[0].name == "reach" &&
                    read_descriptor.parameters[0].maximum == own.parameters[0].maximum &&
                    read_descriptor.cost.per_device_pixel == own.cost.per_device_pixel &&
                    read_descriptor.introduced == own.introduced && read_descriptor.roles.size() == 1U,
                "descriptor to text to descriptor, equal");
    }
    require(write_control_declarations(declarations.controls(), &declarations.primitives()) == text,
            "text to declarations to text, equal");

    struct Refusal final {
        std::string_view text;
        std::size_t line;
    };
    const std::array<Refusal, 7> refusals{{
        {"control tank\n", 1U},
        {"# gui-forms control declarations 1\npart face face\n", 2U},
        {"# gui-forms control declarations 1\ncontrol tank\npart face nonsense\n", 3U},
        {"# gui-forms control declarations 1\ncontrol tank\npart face face\nstyle --a - number use=paint\n", 4U},
        {"# gui-forms control declarations 1\ncontrol tank\npart face face\n"
         "style --a - number use=paint minimum=2 maximum=1 initial=1\n",
         2U},
        {"# gui-forms control declarations 1\nprimitive arc introduced=0.1 roles=face cost=1,0,0\n"
         "parameter reach number minimum=0 maximum=1 default=2\n",
         2U},
        {"# gui-forms control declarations 1\nprimitive bulge introduced=0.1 roles=face cost=1,0,0\n", 2U},
    }};
    for (const Refusal& refusal : refusals) {
        const ControlDeclarationsRead refused = read_control_declarations(refusal.text);
        require(refused.declarations == nullptr && refused.line == refusal.line && !refused.error.empty(),
                std::string("refused at its line: ") + std::string(refusal.text));
    }
}

// -- 8. a composite's style properties ----------------------------------------

form_language::FormSchema composite_schema() {
    form_language::FormSchema schema{};
    schema.types.push_back(form_language::form_control_type<UserControl>("user_control"));
    return schema;
}

constexpr std::string_view pill_head =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<control xmlns=\"urn:gui-forms:control:1\" name=\"travel-pill\" version=\"1.0\" base=\"user-control\">\n"
    "  <part name=\"thumb\" role=\"thumb\"/>\n";

bool pill_model(std::string_view style, control_language::ControlModel& model,
                theme_language::ThemeDiagnosticList& diagnostics) {
    std::string text(pill_head);
    text += style;
    text += "</control>\n";
    const form_language::FormSchema schema = composite_schema();
    control_language::ControlSyntax syntax{};
    theme_language::ThemeSource source{};
    source.file = "travel-pill.control";
    source.text = text;
    const control_language::ControlModelOutcome outcome =
        control_language::read_control_model(source, syntax, schema, model, diagnostics);
    return outcome == control_language::ControlModelOutcome::model_built;
}

void test_composite_style_properties() {
    using theme_language::DiagnosticCode;
    constexpr std::string_view travel =
        "  <style-property name=\"--thumb-travel\" part=\"thumb\" kind=\"length\" minimum=\"0\" maximum=\"64\""
        " initial=\"16\" use=\"paint\" animatable=\"yes\"/>\n";
    control_language::ControlModel model{};
    theme_language::ThemeDiagnosticList diagnostics{};
    require(pill_model(travel, model, diagnostics), "a composite registers a style property");
    require(model.style_properties.size() == 1U && model.style_properties[0].kind == StylePropertyKind::length &&
                model.style_properties[0].animatable && near(model.style_properties[0].initial_number, 16.0),
            "as written");
    const std::string lock = control_language::write_control_lock(model);
    require(lock.find("style thumb.--thumb-travel length\n") != std::string::npos, "the lock's style line");
    control_language::ControlModel added = model;
    added.version_minor = 1U;
    added.style_properties.push_back(added.style_properties[0]);
    added.style_properties.back().part.clear();
    diagnostics.clear();
    require(control_language::check_control_lock(added, lock, "travel-pill.control.lock", diagnostics) ==
                control_language::ControlLockOutcome::kept,
            "an added style property keeps the lock");
    control_language::ControlModel changed = model;
    changed.style_properties[0].kind = StylePropertyKind::number;
    diagnostics.clear();
    require(control_language::check_control_lock(changed, lock, "travel-pill.control.lock", diagnostics) ==
                control_language::ControlLockOutcome::violated,
            "the lock refuses a changed kind");

    struct ModelCase final {
        std::string_view style;
        DiagnosticCode code;
    };
    const std::array<ModelCase, 6> cases{{
        {"  <style-property name=\"--a\" kind=\"weight\" minimum=\"0\" maximum=\"1\" initial=\"0\"/>\n",
         DiagnosticCode::control_vocabulary_unknown},
        {"  <style-property name=\"--a\" part=\"lid\" kind=\"number\" minimum=\"0\" maximum=\"1\" initial=\"0\"/>\n",
         DiagnosticCode::control_reference_unknown},
        {"  <style-property name=\"--a\" kind=\"number\" minimum=\"2\" maximum=\"1\" initial=\"1\"/>\n",
         DiagnosticCode::control_value_invalid},
        {"  <style-property name=\"--a\" kind=\"number\" maximum=\"1\" initial=\"1\"/>\n",
         DiagnosticCode::control_attribute_missing},
        {"  <style-property name=\"a\" kind=\"boolean\" initial=\"true\"/>\n", DiagnosticCode::control_value_invalid},
        {"  <style-property name=\"--a\" kind=\"boolean\" initial=\"true\"/>\n"
         "  <style-property name=\"--a\" kind=\"boolean\" initial=\"false\"/>\n",
         DiagnosticCode::control_name_repeated},
    }};
    for (const ModelCase& item : cases) {
        control_language::ControlModel refused{};
        theme_language::ThemeDiagnosticList found{};
        const bool built = pill_model(item.style, refused, found);
        bool coded = false;
        for (const theme_language::ThemeDiagnostic& diagnostic : found.records()) {
            if (diagnostic.code == item.code) coded = true;
        }
        require(!built && coded, std::string("composite refusal: ") + std::string(item.style));
    }
}

// -- 9. program theme against a layered user theme ---------------------------

// A user theme of `sheet`, as compile_user_theme makes one for the layered
// policy: its rules at the user levels (ThemeRuleSet::user).
std::shared_ptr<const Theme> user_theme_from(std::string_view sheet) {
    const Compiled compiled = compile_sheet(sheet, builtin_primitive_registry(), true);
    require(compiled.outcome == theme_language::CompileOutcome::compiled,
            std::string("the user theme compiles: ") + std::string(sheet));
    const std::unique_ptr<ThemeDefinition> definition = test_support::professional_definition();
    (*definition).id = "style-property-user-test";
    (*definition).rules = compiled.rules;
    (*definition).rule_set = ThemeRuleSet::user;
    std::shared_ptr<detail::ThemeSourceRecord> record = std::make_shared<detail::ThemeSourceRecord>();
    (*record).text = std::string(sheet);
    (*record).file = "user.theme.css";
    (*record).controls.push_back(tank_anatomy);
    (*record).requires_engine = current_engine_version;
    std::shared_ptr<const detail::ThemeSourceRecord> kept(std::move(record));
    std::shared_ptr<const Theme> theme = detail::ThemeAccess::create_holding(*definition, {}, std::move(kept));
    return theme;
}

struct LayeredCase final {
    std::string_view label;
    std::string_view program;
    std::string_view user;
    double expected{};
};

void test_program_against_user_theme() {
    // The layered policy's levels (CascadeLevel): user < program ordinary,
    // user !important over program ordinary, program !important over user
    // !important. The untyped custom property is resolved per rule set (a
    // user theme's names among its own definitions), so these are compared
    // with the levels, not with an untyped reader in the program's theme.
    const std::array<LayeredCase, 5> cases{{
        {"the user theme alone", "", "tank::part(face) { --lift: 0.6 }", 0.6},
        {"program ordinary over user ordinary", "tank::part(face) { --lift: 0.4 }", "tank::part(face) { --lift: 0.6 }",
         0.4},
        {"user !important over program ordinary", "tank::part(face) { --lift: 0.4 }",
         "tank::part(face) { --lift: 0.6 !important }", 0.6},
        {"program !important over user !important", "tank::part(face) { --lift: 0.9 !important }",
         "tank::part(face) { --lift: 0.6 !important }", 0.9},
        {"neither", "", "", 0.2},
    }};
    for (const LayeredCase& item : cases) {
        const std::shared_ptr<const Theme> program = theme_from(item.program);
        // A user theme is chosen before the first window
        // (ApplicationResources::set_user_theme).
        std::shared_ptr<ApplicationResources> resources = std::make_shared<ApplicationResources>();
        if (!item.user.empty()) (*resources).set_user_theme(user_theme_from(item.user));
        const std::unique_ptr<TankWindow> held = make_tank_window(program, std::move(resources));
        const StyleValue value = product::part_value(*(*held).tank, "face", "--lift", AnatomyStateSet{});
        if (!near(value.number, item.expected)) std::cerr << "  got " << value.number << '\n';
        require(near(value.number, item.expected), std::string("layered: ") + std::string(item.label));
    }
}

// -- 10. transitions ----------------------------------------------------------

class ManualTime final : public MotionTimeSource {
public:
    [[nodiscard]] FrameTime now() const noexcept override { return time; }
    FrameTime time{std::chrono::seconds(1000)};
};

// One 16 ms frame of `time`: the window's frame poll, whose motion clock
// steps what moves and marks its owners. Returns the clock's ticks.
std::uint64_t run_frame(Window& window, ManualTime& time) {
    time.time += std::chrono::milliseconds(16);
    const FramePollResult result = window.poll_frame_schedule(time.time);
    window.perform_layout();
    return result.motion_clock_ticks;
}

void test_transitions() {
    const std::shared_ptr<const Theme> theme = theme_from(
        "tank::part(face) { --lift: 0.2; --tint: #000000; transition: --lift 160ms linear, --tint 160ms linear } "
        "tank.loud::part(face) { --lift: 0.8; --tint: #ffffff }");
    const std::unique_ptr<TankWindow> held = make_tank_window(theme);
    Window& window = *(*held).window;
    Tank& tank = *(*held).tank;
    ManualTime time{};
    window.motion_clock().set_time_source(&time);
    require(near(product::part_value(tank, "face", "--lift").number, 0.2), "the first answer stands");
    require(product::part_value(tank, "face", "--tint").colour == Color::rgba(0, 0, 0, 255), "and the colour's");
    require(!window.motion_clock().armed(), "a first answer starts nothing");
    static_cast<void>(tank.add_class("loud"));
    const StyleValue started = product::part_value(tank, "face", "--lift");
    require(near(started.number, 0.2) && window.motion_clock().armed(), "a changed answer starts from the last one");
    static_cast<void>(product::part_value(tank, "face", "--tint"));
    require(window.motion_clock().moving_count() == 2U, "both properties move");
    for (std::size_t frame = 0U; frame < 5U; ++frame) static_cast<void>(run_frame(window, time));
    const StyleValue moving = product::part_value(tank, "face", "--lift");
    require(moving.number > 0.2 + 1.0e-6 && moving.number < 0.8 - 1.0e-6, "a value in motion lies between its ends");
    const StyleValue fading = product::part_value(tank, "face", "--tint");
    require(fading.colour.red > 0U && fading.colour.red < 255U && fading.colour.alpha == 255U,
            "a colour in motion cross-fades between its ends");
    for (std::size_t frame = 0U; frame < 20U; ++frame) static_cast<void>(run_frame(window, time));
    const StyleValue landed = product::part_value(tank, "face", "--lift");
    require(landed.number == 0.8, "it lands exactly on its end");
    require(product::part_value(tank, "face", "--tint").colour == Color::rgba(255, 255, 255, 255),
            "a colour lands exactly on its end");
    std::uint64_t ticks = 0U;
    for (std::size_t frame = 0U; frame < 30U; ++frame) ticks += run_frame(window, time);
    require(ticks == 0U && !window.motion_clock().armed() && window.motion_clock().moving_count() == 0U,
            "after the last tick nothing is on the clock, so nothing is marked");
    // Reduced motion: the next change lands at once.
    PresentationSettings settings = window.presentation_settings();
    settings.reduced_motion = true;
    window.set_presentation_settings(settings);
    static_cast<void>(tank.remove_class("loud"));
    require(near(product::part_value(tank, "face", "--lift").number, 0.2) && !window.motion_clock().armed(),
            "under reduced motion it jumps at once");
    // A transition of a property not registered animatable is refused.
    const Compiled refused = compile_sheet("tank::part(face) { transition: --marks 100ms linear }",
                                           builtin_primitive_registry());
    require(refused.outcome == theme_language::CompileOutcome::refused &&
                has_code(refused, theme_language::DiagnosticCode::value_form_not_admitted),
            "a transition of a property not animatable is E405");
    const Compiled unregistered = compile_sheet(".loud { transition: --lift 100ms linear }", builtin_primitive_registry());
    require(unregistered.outcome == theme_language::CompileOutcome::refused,
            "a transition of a custom property the rule's type does not register is refused");
}

// -- 11. forced high contrast -------------------------------------------------

struct ColourCase final {
    std::string_view label;
    std::string_view definition;
    Color unforced;
    bool role{};
};

void test_forced_high_contrast_colours() {
    const std::array<ColourCase, 4> cases{{
        {"a literal hex colour", "tank::part(face) { --tint: #102030 }", Color::rgba(0x10, 0x20, 0x30, 0xff), false},
        {"a named colour", "tank::part(face) { --tint: red }", Color::rgba(0xff, 0x00, 0x00, 0xff), false},
        {"a role's side", ":root { ink-on-paper: #112233 on #f0f0f0; } tank::part(face) { --tint: role(ink-on-paper foreground) }",
         Color::rgba(0x11, 0x22, 0x33, 0xff), true},
        {"the initial value", "", Color::rgba(1, 2, 3, 255), false},
    }};
    for (const ColourCase& item : cases) {
        for (std::size_t forced = 0U; forced < 2U; ++forced) {
            const std::shared_ptr<const Theme> theme = theme_from(item.definition);
            const std::unique_ptr<TankWindow> held = make_tank_window(theme);
            Window& window = *(*held).window;
            if (forced == 1U) {
                PresentationSettings settings = window.presentation_settings();
                settings.high_contrast = true;
                window.set_presentation_settings(settings);
            }
            const StyleValue value = product::part_value(*(*held).tank, "face", "--tint", AnatomyStateSet{});
            require((value.origin.source != ColourSource::none) == item.role,
                    std::string("the origin is the role's or none: ") + std::string(item.label));
            const Color expected = forced == 1U ? high_contrast_colour(value.origin, ColourPosition::fill,
                                                                       ControlSurfaceState::normal, false)
                                                : item.unforced;
            require(value.colour == expected, std::string(forced == 1U ? "forced: " : "unforced: ") +
                                                  std::string(item.label));
        }
    }
}

// -- 12. declarations carry effects and published values ----------------------

void* stub_construct(void* const storage) noexcept {
    return storage;
}

void stub_run(void* const, const void* const, const EffectFrame&, EffectCanvas&) noexcept {}

constexpr EffectDeclaration beacon_declaration{.name = "trip_beacon", .engine_version = 1U,
                                               .outsets = Insets{1.0, 2.0, 3.0, 4.0}, .frames_per_second = 20.0};

void test_declarations_effects_and_values() {
    EffectEntry beacon{};
    beacon.declaration = &beacon_declaration;
    beacon.parent = "control";
    beacon.size = 1U;
    beacon.alignment = 1U;
    beacon.construct = &stub_construct;
    beacon.run = &stub_run;
    EffectRegistry effects{};
    require(effects.add(beacon) == EffectRegistrationOutcome::registered, "a program effect registers");
    const std::array<std::string, 2> published{{"mix-temperature", "flow"}};
    ControlDeclarationsSource source{};
    source.controls = std::span<const ControlAnatomy>(&tank_anatomy, 1U);
    source.effects = &effects;
    source.published_values = published;
    const std::string text = write_control_declarations(source);
    require(text.find("effect trip-beacon parent=control version=1 rate=20 outsets=1,2,3,4\n") != std::string::npos,
            "the effect line as written");
    require(text.find("published-value mix-temperature\n") != std::string::npos, "the published value line");
    const ControlDeclarationsRead read = read_control_declarations(text);
    require(read.declarations != nullptr, "it reads");
    if (read.declarations == nullptr) return;
    const ControlDeclarations& declarations = *read.declarations;
    const EffectEntry* const stand_in = declarations.effects().find("trip_beacon");
    require(stand_in != nullptr && (*stand_in).parent == "control" &&
                (*(*stand_in).declaration).frames_per_second == 20.0 &&
                (*(*stand_in).declaration).outsets == beacon_declaration.outsets && !(*stand_in).verified,
            "the effect reads back as an unverified stand-in");
    require(declarations.published_values().size() == 2U && declarations.published_values()[0] == "mix-temperature" &&
                declarations.published_values()[1] == "flow",
            "the published values read back in order");
    ControlDeclarationsSource again{};
    again.controls = declarations.controls();
    again.effects = &declarations.effects();
    again.published_values = declarations.published_values();
    require(write_control_declarations(again) == text, "text to declarations to text, equal");
    EffectRegistry built_in_like{};
    static_cast<void>(built_in_like.add(beacon));
    ControlDeclarationsSource without{};
    without.effects = &effects;
    without.built_in_effects = &built_in_like;
    require(write_control_declarations(without).find("effect ") == std::string::npos,
            "entries the built-in registry holds are left out");
    const ControlDeclarationsRead twice =
        read_control_declarations("# gui-forms control declarations 1\npublished-value a\npublished-value a\n");
    require(twice.declarations == nullptr && twice.line == 3U, "a published value named twice is refused at its line");
    const ControlDeclarationsRead bad_rate =
        read_control_declarations("# gui-forms control declarations 1\neffect x parent=control version=1 rate=90\n");
    require(bad_rate.declarations == nullptr && bad_rate.line == 2U, "an effect add refuses is refused at its line");
}

// -- 13. inspection observes without effect -----------------------------------

void test_inspection_has_no_effect() {
    const std::shared_ptr<const Theme> theme = theme_from(
        "tank { --wall: 3px } tank::part(face) { --lift: 0.2; transition: --lift 160ms linear } "
        "tank.loud::part(face) { --lift: 0.8 }");
    const std::unique_ptr<TankWindow> held = make_tank_window(theme);
    Window& window = *(*held).window;
    Tank& tank = *(*held).tank;
    ManualTime time{};
    window.motion_clock().set_time_source(&time);
    // A control never read: an inspection makes no table for it.
    const ObservedStyleValue unread = product::observe_value(tank, "face", "--lift");
    require(detail::existing_kept_storage(tank) == nullptr, "inspecting an unread control makes no kept table");
    require(near(unread.value.number, 0.2) && !unread.moving && !unread.pending, "it answers the resolved value");
    static_cast<void>(product::part_value(tank, "face", "--lift"));
    static_cast<void>(product::part_value(tank, "", "--wall"));
    const detail::KeptResolutions* const kept = detail::existing_kept_storage(tank);
    require(kept != nullptr, "the control's reads made its table");
    if (kept == nullptr) return;
    const std::size_t values = (*kept).style_values.size();
    const std::size_t answers = (*kept).arrangement_answers.size();
    const std::size_t motions = (*kept).style_motions.size();
    static_cast<void>(tank.add_class("loud"));
    for (std::size_t pass = 0U; pass < 2U; ++pass) {
        const ObservedStyleValue lift = product::observe_value(tank, "face", "--lift");
        const ObservedStyleValue wall = product::observe_value(tank, "", "--wall");
        require(lift.pending && !lift.moving && near(lift.value.number, 0.2) && near(lift.destination.number, 0.8),
                "a pending transition: the value last answered, and its destination");
        require(near(wall.value.number, 3.0) && wall.destination.authored, "a static value and its rule");
        require(!window.motion_clock().armed() && window.motion_clock().moving_count() == 0U,
                "inspecting starts no motion");
        require((*kept).style_values.size() == values && (*kept).arrangement_answers.size() == answers &&
                    (*kept).style_motions.size() == motions,
                "inspecting leaves the kept answers, arrangement answers and motions as they were");
    }
    bool untouched = false;
    for (const std::unique_ptr<detail::StyleMotion>& motion : (*kept).style_motions) {
        if ((*motion).name == "--lift") untouched = !(*motion).progress && near((*motion).to.number, 0.2);
    }
    require(untouched, "the motion record still stands at the value last answered");
    static_cast<void>(product::part_value(tank, "face", "--lift"));
    require(window.motion_clock().armed(), "the control's own read starts the transition");
}

} // namespace

int main() {
    test_anatomy_validation();
    test_kind_checking();
    test_typed_winner_is_untyped_winner();
    test_arrangement_not_in_states();
    test_layout_decided_at_settle();
    test_value_stays_current();
    test_application_primitives();
    test_declarations_round_trip();
    test_composite_style_properties();
    test_program_against_user_theme();
    test_transitions();
    test_forced_high_contrast_colours();
    test_declarations_effects_and_values();
    test_inspection_has_no_effect();
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "style property tests passed\n";
    return 0;
}
