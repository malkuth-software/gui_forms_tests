// The remembered cascades against fresh ones (style resolver, step 2).
//
// StyleRows keeps each cascade it is asked for and gives the kept row to
// every later ask with the same facts. These tests hold every answer, kept
// or not, to what the rules give afresh:
// - random sheets (a program's, with a user theme, a look and an inline
//   style beside them) and a pool of random controls, each asked again and
//   again in changing states: a part's cascade and a control's recipe
//   fields equal rules.resolve and rules.resolve_recipe_fields every time;
// - many looks and inline styles, so that the controls fold under more
//   tuples of rule sets than are kept numbered at once;
// - clears in the middle, and subjects kept from before them;
// - more distinct rows than the store holds, so that it clears itself;
// - the stock theme over every stock anatomy: equal, and every second ask
//   answered from a kept row.
// Everything is seeded: a failure prints the seed and the case.

#include "style_rows.hpp"
#include "support/random_rules.hpp"
#include "gui_forms/theme/gui_forms_theme/gui_forms_theme.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <span>
#include <vector>

namespace {
using namespace gui_forms;
using namespace gui_forms::test_support;
using gui_forms::detail::StyleRows;

void require(bool condition, const char* message, std::uint64_t seed, std::size_t item) {
    if (condition) return;
    std::cerr << "gui_forms_style_rows_tests: " << message << " (seed " << seed << ", case " << item << ")\n";
    std::exit(1);
}

// New states for a part whose other facts stay: what a control's parts do
// between asks.
void change_states(Draw& draw, CompiledThemeRules::PartFacts& facts) {
    facts.states = AnatomyStateSet{};
    const std::size_t states = draw.below(4U);
    for (std::size_t index = 0U; index < states; ++index) facts.states.insert(state_at(draw.below(6U)));
    if (draw.once_in(4U)) facts.states.insert(CustomStateIndex{static_cast<std::uint8_t>(draw.below(3U))});
    facts.forced_high_contrast = draw.once_in(9U);
}

void test_random_sheets() {
    const PrimitiveRegistry registry{};
    std::uint64_t kept = 0U;
    std::uint64_t asked = 0U;
    for (std::uint64_t seed = 1U; seed <= 40U; ++seed) {
        Draw draw(seed + 1000U);
        std::span<const CascadeLevel> levels = program_levels;
        if (draw.once_in(2U)) levels = sheet_levels;
        const CompiledThemeRules program =
            CompiledThemeRules::compile(random_sheet(draw, 40U + draw.below(200U), levels, false), registry);
        const CompiledThemeRules user =
            CompiledThemeRules::compile_user(random_sheet(draw, 10U + draw.below(40U), user_levels, false), registry);
        const CompiledThemeRules look =
            CompiledThemeRules::compile_look(random_sheet(draw, 10U + draw.below(40U), sheet_levels, false), registry);
        const CompiledThemeRules style =
            CompiledThemeRules::compile_inline(random_sheet(draw, 4U + draw.below(12U), inline_levels, false), registry);
        // The controls: their facts apart from states stay for the seed.
        std::vector<Part> pool(48U);
        for (Part& part : pool) {
            const bool surface = draw.once_in(6U);
            fill_part(draw, part, surface);
            if (draw.once_in(2U)) part.facts.user_rules = &user;
            if (draw.once_in(2U)) part.facts.look_rules = &look;
            if (draw.once_in(3U) && !surface) part.facts.inline_rules = &style;
        }
        StyleRows rows{};
        std::vector<StyleRows::Subject> subjects(pool.size());
        for (std::size_t index = 0U; index < pool.size(); ++index) {
            subjects[index] = rows.subject_of(program, pool[index].facts, StyleRows::Context{});
        }
        for (std::size_t item = 0U; item < 3000U; ++item) {
            const std::size_t chosen = draw.below(pool.size());
            CompiledThemeRules::PartFacts& facts = pool[chosen].facts;
            change_states(draw, facts);
            // Now and then everything is forgotten, and the subjects kept
            // here are from before.
            if (draw.once_in(700U)) rows.clear();
            const CompiledThemeRules::Resolution fresh = program.resolve(facts);
            const CompiledThemeRules::Resolution& row = rows.part(program, subjects[chosen], facts);
            require(same_resolution(fresh, row), "a part's kept cascade differs from a fresh one", seed, item);
            const CompiledThemeRules::RecipeResolution fresh_recipe = program.resolve_recipe_fields(facts);
            const CompiledThemeRules::RecipeResolution& recipe = rows.recipe(program, subjects[chosen], facts);
            require(same_recipe(fresh_recipe, recipe), "kept recipe fields differ from fresh ones", seed, item);
            require(rows.row_count() <= StyleRows::maximum_rows, "more rows are kept than the bound", seed, item);
        }
        kept = kept + rows.counters().kept;
        asked = asked + rows.counters().kept + rows.counters().produced + rows.counters().unkept;
    }
    // Most asks repeat facts already asked: they must come from kept rows.
    require(kept * 2U > asked, "fewer than half the repeated asks were answered from kept rows", kept, asked);
}

// Many looks and inline styles, so that the controls fold under more
// tuples of rule sets than StyleRows keeps numbered at once: every answer
// equals the fresh one, however the tuples alternate.
void test_many_rule_sets() {
    const PrimitiveRegistry registry{};
    for (std::uint64_t seed = 1U; seed <= 6U; ++seed) {
        Draw draw(seed + 5000U);
        const CompiledThemeRules program =
            CompiledThemeRules::compile(random_sheet(draw, 60U + draw.below(120U), sheet_levels, false), registry);
        const CompiledThemeRules user =
            CompiledThemeRules::compile_user(random_sheet(draw, 10U + draw.below(30U), user_levels, false), registry);
        std::vector<std::unique_ptr<CompiledThemeRules>> looks{};
        std::vector<std::unique_ptr<CompiledThemeRules>> styles{};
        for (std::size_t index = 0U; index < 12U; ++index) {
            looks.push_back(std::make_unique<CompiledThemeRules>(CompiledThemeRules::compile_look(
                random_sheet(draw, 4U + draw.below(20U), sheet_levels, false), registry)));
        }
        for (std::size_t index = 0U; index < 3U; ++index) {
            styles.push_back(std::make_unique<CompiledThemeRules>(CompiledThemeRules::compile_inline(
                random_sheet(draw, 2U + draw.below(8U), inline_levels, false), registry)));
        }
        std::vector<Part> pool(64U);
        for (Part& part : pool) {
            fill_part(draw, part, false);
            if (draw.once_in(2U)) part.facts.user_rules = &user;
            if (!draw.once_in(4U)) part.facts.look_rules = looks[draw.below(looks.size())].get();
            if (draw.once_in(2U)) part.facts.inline_rules = styles[draw.below(styles.size())].get();
        }
        StyleRows rows{};
        std::vector<StyleRows::Subject> subjects(pool.size());
        for (std::size_t index = 0U; index < pool.size(); ++index) {
            subjects[index] = rows.subject_of(program, pool[index].facts, StyleRows::Context{});
        }
        for (std::size_t item = 0U; item < 2000U; ++item) {
            const std::size_t chosen = draw.below(pool.size());
            CompiledThemeRules::PartFacts& facts = pool[chosen].facts;
            change_states(draw, facts);
            if (draw.once_in(500U)) rows.clear();
            const CompiledThemeRules::Resolution fresh = program.resolve(facts);
            const CompiledThemeRules::Resolution& row = rows.part(program, subjects[chosen], facts);
            require(same_resolution(fresh, row), "a cascade under many rule sets differs from a fresh one", seed, item);
            const CompiledThemeRules::RecipeResolution fresh_recipe = program.resolve_recipe_fields(facts);
            const CompiledThemeRules::RecipeResolution& recipe = rows.recipe(program, subjects[chosen], facts);
            require(same_recipe(fresh_recipe, recipe), "recipe fields under many rule sets differ from fresh ones",
                    seed, item);
        }
    }
}

// More distinct parts than the store holds rows: it clears itself and
// goes on answering.
void test_row_bound() {
    const PrimitiveRegistry registry{};
    Draw draw(77U);
    const CompiledThemeRules program =
        CompiledThemeRules::compile(random_sheet(draw, 200U, sheet_levels, false), registry);
    StyleRows rows{};
    Part part{};
    for (std::size_t item = 0U; item < StyleRows::maximum_rows * 3U; ++item) {
        fill_part(draw, part, false);
        // A stable ID of its own makes each control a subject of its own.
        part.stable_id = "bound-";
        part.stable_id += std::to_string(item);
        part.facts.stable_id = part.stable_id;
        StyleRows::Subject subject = rows.subject_of(program, part.facts, StyleRows::Context{});
        const CompiledThemeRules::Resolution fresh = program.resolve(part.facts);
        const CompiledThemeRules::Resolution& row = rows.part(program, subject, part.facts);
        require(same_resolution(fresh, row), "a cascade past the row bound differs from a fresh one", 77U, item);
        require(rows.row_count() <= StyleRows::maximum_rows, "more rows are kept than the bound", 77U, item);
    }
}

void test_stock_theme() {
    const std::shared_ptr<const Theme> theme = gui_forms_theme();
    const CompiledThemeRules& rules = (*theme).engine().rules();
    StyleRows rows{};
    std::size_t item = 0U;
    for (std::size_t pass = 0U; pass < 2U; ++pass) {
        const StyleRows::Counters before = rows.counters();
        std::size_t asks = 0U;
        for (const ControlAnatomy& anatomy : stock_control_anatomies()) {
            CompiledThemeRules::PartFacts control{};
            control.control_type = anatomy.control_id;
            StyleRows::Subject subject = rows.subject_of(rules, control, StyleRows::Context{});
            for (std::size_t part = 0U; part <= anatomy.parts.size(); ++part) {
                for (std::size_t state = 0U; state <= anatomy.states.size(); ++state) {
                    CompiledThemeRules::PartFacts facts = control;
                    if (part != 0U) {
                        facts.part = anatomy.parts[part - 1U].name;
                        facts.role = anatomy.parts[part - 1U].role;
                    }
                    if (state != 0U) facts.states.insert(anatomy.states[state - 1U]);
                    item = item + 1U;
                    asks = asks + 1U;
                    const CompiledThemeRules::Resolution fresh = rules.resolve(facts);
                    const CompiledThemeRules::Resolution& row = rows.part(rules, subject, facts);
                    require(same_resolution(fresh, row), "the stock theme: a kept cascade differs", pass, item);
                }
            }
        }
        const StyleRows::Counters after = rows.counters();
        require(after.unkept == before.unkept, "the stock theme: an ask could not be kept", pass, item);
        // The second pass asks nothing new.
        if (pass == 1U) {
            require(after.kept - before.kept == asks, "the stock theme: a repeated ask was not kept", pass, item);
        }
    }
    // States the rules never test share a row: far fewer rows than asks.
    require(rows.row_count() * 2U < item, "the stock theme: states the rules do not test did not share rows", 0U,
            rows.row_count());
}

} // namespace

int main() {
    test_random_sheets();
    test_many_rule_sets();
    test_row_bound();
    test_stock_theme();
    return 0;
}
