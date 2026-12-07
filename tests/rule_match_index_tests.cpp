// The match index against its reference (style resolver, step 1).
//
// A cascade finds the rules matching a part by the index
// (rule_match_index.cpp) or, as the permanent reference, by testing every
// rule. These tests hold the two to the same answer:
// - random sheets and random parts, drawn from one small vocabulary so that
//   names collide, classes repeat and bounds are passed: the index picks
//   exactly the rules the reference matches (index_agrees), in a program's
//   rules and in a user theme, a look and an inline style beside them;
// - a window's band over those sheets, which the last matching rule sets:
//   the same under both;
// - the stock theme over every stock anatomy's parts and states: the part's
//   cascade and the control's recipe fields are the same under both.
// Everything is seeded: a failure prints the seed and the case.

#include "support/random_rules.hpp"
#include "gui_forms/engine.hpp"
#include "gui_forms/engine/theme_rules/theme_rules.hpp"
#include "gui_forms/theme.hpp"
#include "gui_forms/theme/gui_forms_theme/gui_forms_theme.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;
using namespace gui_forms::test_support;

void require(bool condition, const char* message, std::uint64_t seed, std::size_t item) {
    if (condition) return;
    std::cerr << "gui_forms_rule_match_index_tests: " << message << " (seed " << seed << ", case " << item << ")\n";
    std::exit(1);
}

[[nodiscard]] bool same_band(const BandDeclaration& left, const BandDeclaration& right) noexcept {
    return left == right;
}

// Random sheets and random parts: the index against the reference.
void test_random_sheets() {
    const PrimitiveRegistry registry{};
    std::size_t compiled_rules = 0U;
    std::size_t bands_set = 0U;
    std::size_t selected = 0U;
    for (std::uint64_t seed = 1U; seed <= 60U; ++seed) {
        Draw draw(seed);
        // One sheet in ten holds only empty selectors, which match every
        // part: more matches than a set's picks hold.
        const bool crowd = draw.once_in(10U);
        const std::size_t count = crowd ? 120U : 20U + draw.below(220U);
        std::span<const CascadeLevel> levels = program_levels;
        if (draw.once_in(2U)) levels = sheet_levels;
        const CompiledThemeRules program =
            CompiledThemeRules::compile(random_sheet(draw, count, levels, crowd), registry);
        const CompiledThemeRules user =
            CompiledThemeRules::compile_user(random_sheet(draw, 10U + draw.below(40U), user_levels, false), registry);
        const CompiledThemeRules look =
            CompiledThemeRules::compile_look(random_sheet(draw, 10U + draw.below(40U), sheet_levels, false), registry);
        const CompiledThemeRules style =
            CompiledThemeRules::compile_inline(random_sheet(draw, 4U + draw.below(12U), inline_levels, false), registry);
        // A copy keeps the index with the rules.
        const CompiledThemeRules copied(program);
        compiled_rules = compiled_rules + program.rule_count();
        Part part{};
        for (std::size_t item = 0U; item < 400U; ++item) {
            const bool surface = draw.once_in(5U);
            fill_part(draw, part, surface);
            if (draw.once_in(2U)) part.facts.user_rules = &user;
            if (draw.once_in(2U)) part.facts.look_rules = &look;
            if (draw.once_in(2U) && !surface) part.facts.inline_rules = &style;
            require(program.index_agrees(part.facts), "the index and the reference pick different rules", seed, item);
            require(copied.index_agrees(part.facts), "a copy's index and the reference pick different rules", seed,
                    item);
            if (!surface) {
                CompiledThemeRules::use_reference_matching(true);
                const CompiledThemeRules::Resolution part_by_reference = program.resolve(part.facts);
                CompiledThemeRules::use_reference_matching(false);
                const CompiledThemeRules::Resolution part_by_index = program.resolve(part.facts);
                require(same_resolution(part_by_reference, part_by_index),
                        "a part's cascade differs between the index and the reference", seed, item);
                if (part_by_index.outcome != CompiledThemeRules::Outcome::no_rule) selected = selected + 1U;
                continue;
            }
            CompiledThemeRules::use_reference_matching(true);
            const BandDeclaration by_reference = program.resolve_band(part.facts);
            CompiledThemeRules::use_reference_matching(false);
            const BandDeclaration by_index = program.resolve_band(part.facts);
            require(same_band(by_reference, by_index), "a window's band differs between the index and the reference",
                    seed, item);
            if (by_index.width.present()) bands_set = bands_set + 1U;
        }
    }
    // The cases must exercise something: sheets that compiled, and bands
    // some rule set.
    require(compiled_rules > 2000U, "too few random rules compiled to test the index", 0U, compiled_rules);
    require(bands_set > 200U, "too few windows took a band to test the cascade", 0U, bands_set);
    require(selected > 2000U, "too few parts matched a rule to test the cascade", 0U, selected);
}

// The stock theme over every stock anatomy: each part at rest, in each of
// its control's states, and in pairs of them; light and dark.
void test_stock_theme() {
    const std::shared_ptr<const Theme> theme = gui_forms_theme();
    const CompiledThemeRules& rules = (*theme).engine().rules();
    require(rules.rule_count() > 50U, "the stock theme has too few rules to test the index", 0U, rules.rule_count());
    Draw draw(7U);
    std::size_t item = 0U;
    std::size_t authored = 0U;
    for (const ControlAnatomy& anatomy : stock_control_anatomies()) {
        // The unkeyed part (no name), then each declared part.
        for (std::size_t part = 0U; part <= anatomy.parts.size(); ++part) {
            for (std::size_t first = 0U; first <= anatomy.states.size(); ++first) {
                CompiledThemeRules::PartFacts facts{};
                facts.control_type = anatomy.control_id;
                if (part != 0U) {
                    facts.part = anatomy.parts[part - 1U].name;
                    facts.role = anatomy.parts[part - 1U].role;
                }
                if (first != 0U) facts.states.insert(anatomy.states[first - 1U]);
                if (first != 0U && draw.once_in(2U)) facts.states.insert(anatomy.states[draw.below(anatomy.states.size())]);
                facts.media.dark_scheme = draw.once_in(2U);
                facts.forced_high_contrast = draw.once_in(11U);
                item = item + 1U;
                require(rules.index_agrees(facts), "the stock theme: the index and the reference pick different rules",
                        7U, item);
                CompiledThemeRules::use_reference_matching(true);
                const CompiledThemeRules::Resolution by_reference = rules.resolve(facts);
                const CompiledThemeRules::RecipeResolution recipe_by_reference = rules.resolve_recipe_fields(facts);
                CompiledThemeRules::use_reference_matching(false);
                const CompiledThemeRules::Resolution by_index = rules.resolve(facts);
                const CompiledThemeRules::RecipeResolution recipe_by_index = rules.resolve_recipe_fields(facts);
                require(same_resolution(by_reference, by_index), "the stock theme: a part's cascade differs", 7U, item);
                require(same_recipe(recipe_by_reference, recipe_by_index), "the stock theme: recipe fields differ", 7U,
                        item);
                if (by_index.materials_authored || by_index.outcome == CompiledThemeRules::Outcome::primitive) {
                    authored = authored + 1U;
                }
            }
        }
    }
    require(item > 1000U, "too few stock parts to test the index", 0U, item);
    require(authored > 100U, "too few stock parts took an authored cascade", 0U, authored);
}

} // namespace

int main() {
    test_random_sheets();
    test_stock_theme();
    CompiledThemeRules::use_reference_matching(false);
    return 0;
}
