// The theme language's hostile input suite (stage T3, phase P11; PLAN.md
// section 6, item 3): each owner limit (E2) and each derived limit (R2-14,
// the round 002 addendum, P12) at its value compiles, and one past it is
// refused with its code; and generated sheets that multiply the lowering
// by the sheet's own structure stay within the per-byte work bound (the
// class of audit H8). The limits a package alone reaches (the import
// count, E506) and the lowered size (E513, theme_compiler_tests) are
// tested where their inputs are built.

#include "src/core/theme_language/compiler/theme_compiler.hpp"
#include "src/core/theme_language/custom_properties/theme_custom_properties.hpp"
#include "src/core/theme_language/diagnostics/theme_diagnostics.hpp"
#include "src/core/theme_language/motion/theme_motion_lowering.hpp"
#include "src/core/theme_language/selector/theme_selector.hpp"
#include "src/core/theme_language/source_text/theme_source_text.hpp"
#include "src/core/theme_language/syntax_tree/theme_syntax_tree.hpp"
#include "gui_forms/anatomy/types/anatomy_types.hpp"
#include "gui_forms/theme/engine_expression/engine_expression.hpp"
#include "gui_forms/engine/primitive_registry/primitive_registry.hpp"
#include "gui_forms/engine/theme_rules/theme_rules.hpp"
#include "gui_forms/types/engine_types/engine_types.hpp"
#include "gui_forms/plots/series_column/series_column.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

namespace {

using namespace gui_forms;
namespace theme_language = gui_forms::theme_language;
using theme_language::DiagnosticCode;

int failures = 0;

// The work bound (PLAN section 6 item 3): every compilation here, at a
// limit or past it, does at most this many counted operations
// (ThemeCompileWork::operations) per input byte, plus a constant for the
// smallest inputs. A rule reading varying custom properties is lowered
// once per combination, at most maximum_variable_combinations times, so
// the bound is a few operations per byte for each copy; measured at
// 2026-11-01, the worst input (the combinations at their limit) does 276.
// The worst ratio seen is printed.
constexpr std::uint64_t maximum_operations_per_byte = 4U * theme_language::maximum_variable_combinations;
constexpr std::uint64_t operations_allowance = 4096U;
double worst_ratio = 0.0;
std::string worst_input{};

void require(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

constexpr std::array<PartDeclaration, 1> button_parts{{
    {.name = "face", .role = PartRole::face, .composed_from = {}, .states = {}},
}};
constexpr std::array<AnatomyState, 2> button_states{{AnatomyState::hot, AnatomyState::pressed}};
const std::array<ControlAnatomy, 1> controls{{
    {.control_id = "button", .parts = button_parts, .states = button_states, .custom_states = {}, .item_systems = {}},
}};

struct Outcome final {
    bool compiled{};
    // The first error's code, if any.
    std::optional<DiagnosticCode> error{};
    std::size_t records{};
    std::size_t warnings{};
    std::size_t dropped{};
};

Outcome compile(std::string_view text) {
    const theme_language::ThemeSource source{.file = "hostile.theme.css", .text = text};
    const theme_language::ThemeCompileInput input{.source = source,
                                                  .registry = builtin_primitive_registry(),
                                                  .vocabulary = theme_language::SelectorVocabulary{controls},
                                                  .published_values = {},
                                                  .resources = {},
                                                  .images = {},
                                                  .requires_engine = current_engine_version};
    ThemeRuleSheet sheet{};
    theme_language::ThemeCompiler compiler{};
    theme_language::ThemeDiagnosticList diagnostics{};
    Outcome outcome{};
    outcome.compiled = compiler.compile(input, sheet, diagnostics) == theme_language::CompileOutcome::compiled;
    const std::uint64_t operations = compiler.work().operations();
    const std::uint64_t bytes = text.size();
    const double ratio = static_cast<double>(operations) / static_cast<double>(bytes == 0U ? 1U : bytes);
    if (ratio > worst_ratio) {
        worst_ratio = ratio;
        worst_input = std::string(text.substr(0U, 48U));
    }
    if (operations > maximum_operations_per_byte * bytes + operations_allowance) {
        std::cerr << "  " << operations << " operations for " << bytes << " bytes: " << text.substr(0U, 48U) << '\n';
        require(false, "the work is bounded per input byte");
    }
    for (const theme_language::ThemeDiagnostic& diagnostic : diagnostics.records()) {
        const bool error =
            theme_language::diagnostic_severity(diagnostic.code) == theme_language::DiagnosticSeverity::error;
        if (error && !outcome.error) outcome.error = diagnostic.code;
    }
    outcome.records = diagnostics.records().size();
    outcome.warnings = diagnostics.warning_count();
    outcome.dropped = diagnostics.dropped_count();
    return outcome;
}

// `within` compiles; `past` is refused with `code`.
void require_limit(std::string_view within, std::string_view past, DiagnosticCode code, std::string_view limit) {
    const Outcome accepted = compile(within);
    if (!accepted.compiled && accepted.error) {
        std::cerr << "  at the limit: " << theme_language::diagnostic_code_label(*accepted.error) << '\n';
    }
    require(accepted.compiled, std::string(limit) + ": at its value, compiled");
    const Outcome refused = compile(past);
    const bool named = refused.error && *refused.error == code;
    if (!named && refused.error) {
        std::cerr << "  past the limit: " << theme_language::diagnostic_code_label(*refused.error) << '\n';
    }
    require(!refused.compiled && named,
            std::string(limit) + ": one past it, refused with " + theme_language::diagnostic_code_label(code));
}

std::string repeated(std::string_view text, std::size_t count) {
    std::string result{};
    result.reserve(text.size() * count);
    for (std::size_t index = 0U; index < count; ++index) result += text;
    return result;
}

// -- owner limits (E2) -----------------------------------------------------------

// A sheet of `bytes` bytes: one rule, then a comment filling the rest.
std::string sheet_of_size(std::size_t bytes) {
    std::string sheet = "button { opacity: 1 } /*";
    const std::size_t closing = 2U;
    sheet.append(bytes - sheet.size() - closing, 'x');
    sheet += "*/";
    return sheet;
}

void test_sheet_size() {
    const std::size_t limit = theme_language::maximum_sheet_bytes;
    require_limit(sheet_of_size(limit), sheet_of_size(limit + 1U), DiagnosticCode::sheet_too_large, "1 MiB per sheet");
}

// A NUL inside a comment leaves every token valid and the parse complete;
// the tokenizer's error still refuses the theme (found by
// theme_compile_fuzz, which saw such a sheet compile).
void test_lexical_error_in_comment() {
    constexpr char sheet[] = "button { opacity: 1 } /* \0 */";
    const Outcome outcome = compile(std::string_view(sheet, sizeof(sheet) - 1U));
    require(!outcome.compiled && outcome.error && *outcome.error == DiagnosticCode::nul_byte,
            "a NUL in a comment refuses the theme with E102");
}

void test_rule_count() {
    const std::size_t limit = theme_language::maximum_rules;
    require_limit(repeated("button { opacity: 1 }\n", limit), repeated("button { opacity: 1 }\n", limit + 1U),
                  DiagnosticCode::too_many_rules, "10,000 rules");
    // Rules made by expanding selector lists count against the limit.
    const std::string list = "button, button { opacity: 1 }\n";
    require_limit(repeated(list, limit / 2U), repeated(list, limit / 2U) + "button { opacity: 1 }\n",
                  DiagnosticCode::too_many_rules, "10,000 rules, counting expansions");
}

void test_declaration_count() {
    const std::size_t limit = theme_language::maximum_declarations_per_rule;
    const std::string within = "button { " + repeated("opacity: 1; ", limit) + "}";
    const std::string past = "button { " + repeated("opacity: 1; ", limit + 1U) + "}";
    require_limit(within, past, DiagnosticCode::too_many_declarations, "64 declarations per rule");
}

// A rule whose value nests `depth` groups: the block, `calc(` and
// `depth - 2` parentheses inside it (bare parentheses are no value form).
std::string nested_value(std::size_t depth) {
    const std::size_t parentheses = depth - 2U;
    return "button { primitive: bulge; amplitude: calc(" + repeated("(", parentheses) + "0.5" +
           repeated(")", parentheses) + ") }";
}

void test_nesting_depth() {
    const std::size_t limit = theme_language::maximum_nesting_depth;
    require_limit(nested_value(limit), nested_value(limit + 1U), DiagnosticCode::nesting_too_deep, "nesting 32 deep");
}

std::string string_of(std::size_t bytes) {
    return "@import \"" + std::string(bytes, 'a') + "\";";
}

void test_string_length() {
    // Strings appear in `@import` and `url()`; the tokenizer measures
    // each before anything reads it, so the import's name is never looked
    // up past the limit. At the limit, the string is read and the import,
    // not installed, is the refusal.
    const std::size_t limit = theme_language::maximum_string_bytes;
    const Outcome within = compile(string_of(limit));
    require(within.error && *within.error == DiagnosticCode::import_not_installed,
            "4 KiB strings: at its value, read (an import not installed)");
    const Outcome past = compile(string_of(limit + 1U));
    require(past.error && *past.error == DiagnosticCode::string_too_long, "4 KiB strings: one past, E505");
}

// A sum of `inputs` reads of the pointer: 2 * inputs - 1 instructions.
std::string expression_of(std::size_t inputs) {
    std::string sum = "var(--pointer-x)";
    for (std::size_t index = 1U; index < inputs; ++index) sum += " + var(--pointer-x)";
    return "button { primitive: bulge; amplitude: calc(" + sum + ") }";
}

// The deepest stack: `a - (b - (c - ...))` keeps every left operand.
std::string stack_of(std::size_t depth) {
    std::string value = "var(--pointer-x)";
    for (std::size_t index = 1U; index < depth; ++index) value = "var(--pointer-x) - (" + value + ")";
    return "button { primitive: bulge; amplitude: calc(" + value + ") }";
}

void test_expression_budget() {
    const std::size_t operations = maximum_expression_operations;
    require_limit(expression_of((operations + 1U) / 2U), expression_of((operations + 1U) / 2U + 1U),
                  DiagnosticCode::expression_over_budget, "64 instructions per expression");
    require_limit(stack_of(maximum_expression_stack), stack_of(maximum_expression_stack + 1U),
                  DiagnosticCode::expression_over_budget, "a stack of 16");
}

// -- derived limits ------------------------------------------------------------------

std::string is_of(std::size_t arguments) {
    std::string list = ":is(";
    for (std::size_t index = 0U; index < arguments; ++index) {
        if (index != 0U) list += ", ";
        list += ".c" + std::to_string(index);
    }
    return "button" + list + ") { opacity: 1 }";
}

std::string compound_of(std::size_t simples) {
    // The control type and `simples - 1` classes.
    std::string selector = "button";
    for (std::size_t index = 1U; index < simples; ++index) selector += ".c" + std::to_string(index);
    return selector + " { opacity: 1 }";
}

// `count` custom properties, 64 to a rule, and one rule reading the last.
std::string custom_properties_of(std::size_t count) {
    std::string sheet{};
    for (std::size_t first = 0U; first < count; first += 64U) {
        sheet += ".d" + std::to_string(first) + " {";
        for (std::size_t index = first; index < count && index < first + 64U; ++index) {
            sheet += " --p" + std::to_string(index) + ": 0.5;";
        }
        sheet += " }\n";
    }
    return sheet + "button { primitive: bulge; amplitude: var(--p0, 0.5) }";
}

// A value substituting `--t`, a definition of `tokens` tokens (at least
// 3): `calc(1)` with comments inside it, each a token the substitution
// passes over and the value reader skips. A declaration's value leaves out
// its leading and trailing trivia, so the comments go inside the calc().
std::string substitution_of(std::size_t tokens) {
    std::string list = "calc(";
    for (std::size_t index = 3U; index < tokens; ++index) list += "/**/";
    list += "1)";
    return ":root { --t: " + list + " } button { primitive: bulge; amplitude: var(--t) }";
}

// `names` names, each defined at the root and again under its own class,
// read together by one rule: 2^names combinations.
std::string combinations_of(std::size_t names) {
    std::string sheet = ":root {";
    std::string reads = "button { primitive: bulge; amplitude: calc(0";
    for (std::size_t index = 0U; index < names; ++index) {
        const std::string name = "--n" + std::to_string(index);
        sheet += " " + name + ": 0.01;";
        reads += " + var(" + name + ")";
    }
    sheet += " }";
    for (std::size_t index = 0U; index < names; ++index) {
        sheet += " .c" + std::to_string(index) + " { --n" + std::to_string(index) + ": 0.02 }";
    }
    return sheet + " " + reads + ") }";
}

// `roles` colour roles, each with a light and a dark palette variant, all
// read by one rule through nested mixes: 2^roles palette combinations.
std::string palette_roles_of(std::size_t roles) {
    constexpr std::array<std::string_view, 14> names{
        "ink-on-paper", "muted-ink-on-paper", "ink-on-soft-paper", "ink-on-chrome", "ink-on-chrome-low",
        "ink-on-near-white-stock", "selection-ink-on-selection", "ink-on-gold", "on-accent-on-accent",
        "signal-on-paper", "success-on-paper", "pending-ink-on-tint", "invalid-ink-on-tint",
        "disabled-ink-on-chrome"};
    std::string light = ":root {";
    std::string dark = "@media (prefers-color-scheme: dark) { :root {";
    std::string read = "role(" + std::string(names[0]) + ")";
    for (std::size_t index = 0U; index < roles && index < names.size(); ++index) {
        const std::string name(names[index]);
        light += " " + name + ": #102030 on #f0f0e0;";
        dark += " " + name + ": #f0f0e0 on #102030;";
        if (index > 0U) read = "color-mix(in srgb, " + read + ", role(" + name + "))";
    }
    return light + " } " + dark + " } } #a { color: " + read + " }";
}

// `names` scoped names, each read by its own rule.
std::string scoped_of(std::size_t names) {
    std::string sheet{};
    for (std::size_t index = 0U; index < names; ++index) {
        const std::string name = "--s" + std::to_string(index);
        sheet += ":root { " + name + ": 0.1 } .loud { " + name + ": 0.2 } #a" + std::to_string(index) +
                 " { primitive: bulge; amplitude: var(" + name + ") }\n";
    }
    return sheet;
}

std::string keyframes_of(std::size_t count) {
    std::string sheet{};
    for (std::size_t index = 0U; index < count; ++index) {
        sheet += "@keyframes k" + std::to_string(index) + " { from { opacity: 0 } to { opacity: 1 } }\n";
    }
    return sheet + "button:hover { animation: k0 100ms }";
}

void test_derived_limits() {
    require_limit(is_of(theme_language::maximum_is_arguments), is_of(theme_language::maximum_is_arguments + 1U),
                  DiagnosticCode::too_many_is_arguments, "32 arguments in one :is()");
    require_limit(compound_of(theme_language::maximum_simple_selectors),
                  compound_of(theme_language::maximum_simple_selectors + 1U), DiagnosticCode::selector_too_long,
                  "32 simple selectors per expanded selector");
    require_limit(custom_properties_of(theme_language::maximum_custom_properties),
                  custom_properties_of(theme_language::maximum_custom_properties + 1U),
                  DiagnosticCode::too_many_custom_properties, "1,024 custom properties per sheet");
    // The substitution counts every token it passes over. The longest
    // list that substitutes, found by stepping down from the bound, is
    // within the var()'s own few tokens of it, and one more is refused.
    const std::size_t tokens = theme_language::maximum_substituted_tokens;
    std::size_t numbers = tokens;
    while (numbers > 3U && !compile(substitution_of(numbers)).compiled) numbers = numbers - 1U;
    std::cout << "substitution: " << numbers << " tokens substitute\n";
    require(numbers + 8U >= tokens, "4,096 substituted tokens: the longest list is at the bound");
    require_limit(substitution_of(numbers), substitution_of(numbers + 1U), DiagnosticCode::substitution_too_long,
                  "4,096 substituted tokens");
    // 2^7 = 128 copies of the reading rule; 2^8 is past the limit.
    require_limit(combinations_of(7U), combinations_of(8U), DiagnosticCode::too_many_variable_combinations,
                  "128 combinations per rule reading var()");
    // N113: the palette's combinations are visited one by one, skipped or
    // not. 2^12 - 1 visits after the base copy is within 4,096; 2^13 - 1 is
    // past it. Before the bound a rule reading many varying roles hung the
    // load (2^30 visits for 30 roles).
    require_limit(palette_roles_of(12U), palette_roles_of(13U), DiagnosticCode::too_many_variable_combinations,
                  "4,096 palette combinations per rule reading role()");
    require_limit(scoped_of(maximum_scoped_custom_properties), scoped_of(maximum_scoped_custom_properties + 1U),
                  DiagnosticCode::too_many_scoped_variables, "64 scoped custom properties");
    require_limit(keyframes_of(theme_language::maximum_keyframes_rules),
                  keyframes_of(theme_language::maximum_keyframes_rules + 1U), DiagnosticCode::too_many_keyframes,
                  "64 @keyframes per sheet");
}

// -- the class: work multiplied by the sheet's own structure (audit H8) --------------

// Work that emits nothing was once free: an `@media` list lowered every rule
// of its block once per query, and a rule naming an unknown control type
// was dropped before any budget charged it, so one sheet under 1 MiB ran
// for hours. The class is any construct that multiplies the lowering by
// another construct's count. The checks below drive generated sheets that
// combine every multiplier the language has (media queries, dropped and
// kept rules, variables defined under several conditions, palette variants,
// relations); compile() holds each to the per-byte work bound, whether it
// compiles or is refused, and an outcome must be a compilation or a named
// error.

// A deterministic generator (xorshift64), so a failing sheet is
// reproducible from its seed.
struct SheetDice final {
    std::uint64_t state{};
    std::uint64_t next() noexcept {
        state ^= state << 13U;
        state ^= state >> 7U;
        state ^= state << 17U;
        return state;
    }
    std::size_t below(std::size_t bound) noexcept {
        const std::size_t value = static_cast<std::size_t>(next() % static_cast<std::uint64_t>(bound));
        return value;
    }
};

// `queries` queries in one `@media` list over `rules` rules, `dropped` of
// them naming no known control type.
std::string media_fan_out(std::size_t queries, std::size_t rules, std::size_t dropped) {
    std::string sheet = "@media all";
    for (std::size_t index = 1U; index < queries; ++index) sheet += ",all";
    sheet += " {\n";
    for (std::size_t index = 0U; index < rules; ++index) {
        sheet += index < dropped ? "nosuchtype { opacity: 1 }\n" : "button { opacity: 1 }\n";
    }
    sheet += "}\n";
    return sheet;
}

// One generated sheet: each multiplier at a size the dice choose, nested
// where the language admits it.
std::string generated_sheet(SheetDice& dice) {
    std::string sheet{};
    const std::size_t conditions = dice.below(6U);
    constexpr std::array<std::string_view, 3> features{"(prefers-color-scheme: dark)", "(prefers-contrast: more)",
                                                       "(prefers-reduced-motion: reduce)"};
    // Variables defined under several conditions: each rule reading them
    // is lowered once per world.
    for (std::size_t index = 0U; index < conditions; ++index) {
        const std::string name = "--v" + std::to_string(index);
        sheet += ":root { " + name + ": 0.5 }\n";
        sheet += "@media " + std::string(features[index % features.size()]) + " { :root { " + name + ": 0.25 } }\n";
    }
    std::string read = "1";
    for (std::size_t index = 0U; index < conditions; ++index) {
        read = "calc(" + read + " * var(--v" + std::to_string(index) + "))";
    }
    const std::size_t queries = 1U + dice.below(256U);
    const std::size_t rules = 1U + dice.below(256U);
    const std::size_t dropped = dice.below(rules + 1U);
    sheet += "@media all";
    for (std::size_t index = 1U; index < queries; ++index) sheet += dice.below(2U) == 0U ? ",all" : ",(prefers-color-scheme: dark)";
    sheet += " {\n";
    for (std::size_t index = 0U; index < rules; ++index) {
        if (index < dropped) {
            sheet += "nosuchtype" + std::to_string(index) + " { opacity: " + read + " }\n";
        } else {
            sheet += "button:hover { opacity: " + read + " }\n";
        }
    }
    sheet += "}\n";
    const std::size_t relations = dice.below(3U) * 64U;
    for (std::size_t block = 0U; block * 64U < relations; ++block) {
        sheet += "@relations {";
        for (std::size_t index = 0U; index < 64U && block * 64U + index < relations; ++index) {
            sheet += " r" + std::to_string(block * 64U + index) + ": step(surface, raised, 0.2, 0.3);";
        }
        sheet += " }\n";
    }
    return sheet;
}

void test_multiplied_work() {
    // The audit's shape at a modest size: 2,000 queries over 2,000 rules
    // naming no type is millions of lowerings, refused by the budget.
    const Outcome fan_out = compile(media_fan_out(2000U, 2000U, 2000U));
    require(!fan_out.compiled && fan_out.error && *fan_out.error == DiagnosticCode::compile_work_exceeded,
            "media queries over dropped rules: refused with E516");
    // Over kept rules each query's copies count against the expanded-rule
    // limit (maximum_rules), which refuses long before the lowered size
    // (E513) or the budget: 10,000 rules is the fifth query.
    const Outcome kept = compile(media_fan_out(2000U, 2000U, 0U));
    const bool kept_named = kept.error && *kept.error == DiagnosticCode::too_many_rules;
    require(!kept.compiled && kept_named, "media queries over kept rules: refused with E502");
    // A list of a few queries over a few rules compiles.
    require(compile(media_fan_out(4U, 64U, 32U)).compiled, "a short media list over 64 rules compiles");
    // Relations: 256 compile, one more is refused.
    std::string within{};
    std::string past{};
    for (std::size_t index = 0U; index < theme_language::maximum_depth_relations + 1U; ++index) {
        const std::string relation = " r" + std::to_string(index) + ": step(surface, raised, 0.2, 0.3);";
        const bool in_within = index < theme_language::maximum_depth_relations;
        if (index % 64U == 0U) {
            // Each sheet closes only the block it opened.
            if (index != 0U) past += " }\n";
            if (index != 0U && in_within) within += " }\n";
            if (in_within) within += "@relations {";
            past += "@relations {";
        }
        if (in_within) within += relation;
        past += relation;
    }
    within += " }\n";
    past += " }\n";
    require_limit(within, past, DiagnosticCode::too_many_relations, "256 relations per sheet");
    // Generated sheets: each holds the per-byte bound in compile(), and
    // ends compiled or refused by a named error.
    SheetDice dice{0x9E3779B97F4A7C15ULL};
    for (std::size_t sheet = 0U; sheet < 48U; ++sheet) {
        const std::uint64_t seed = dice.state;
        const Outcome outcome = compile(generated_sheet(dice));
        if (!outcome.compiled && !outcome.error) {
            std::cerr << "  generated sheet from seed " << seed << '\n';
            require(false, "a generated sheet compiles or is refused by a named error");
        }
    }
}

// At most 1,000 diagnostic records are kept; the rest are counted.
void test_diagnostic_records() {
    const std::size_t limit = theme_language::maximum_diagnostic_records;
    const Outcome within = compile(repeated("button { frobnicate: 1 }\n", limit));
    require(within.compiled && within.records == limit && within.dropped == 0U, "1,000 records: all kept");
    const Outcome past = compile(repeated("button { frobnicate: 1 }\n", limit + 1U));
    require(past.compiled && past.records == limit && past.dropped == 1U && past.warnings == limit + 1U,
            "1,001 records: 1,000 kept, one counted");
}

} // namespace

int main() {
    test_sheet_size();
    test_lexical_error_in_comment();
    test_rule_count();
    test_declaration_count();
    test_nesting_depth();
    test_string_length();
    test_expression_budget();
    test_derived_limits();
    test_diagnostic_records();
    test_multiplied_work();
    std::cout << "work: at most " << worst_ratio << " operations per byte, for " << worst_input << '\n';
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "theme hostile input tests passed\n";
    return 0;
}
