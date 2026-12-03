// What finding a cascade's rules costs: the match index against its
// reference, over the stock theme and every stock anatomy's parts and
// states. Prints nanoseconds a cascade for each. Built only when asked
// for; run in Release, with nothing else running.
//
// Each case is one part in one state set. A cascade here is what a part's
// first resolution asks of the rules: its primitive, parameters, materials
// and transitions (resolve), and its control's recipe fields
// (resolve_recipe_fields).

#include "style_rows.hpp"
#include "gui_forms/engine/theme_rules/theme_rules.hpp"
#include "gui_forms/theme.hpp"
#include "gui_forms/theme/gui_forms_theme/gui_forms_theme.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <vector>

namespace {
using namespace gui_forms;

[[nodiscard]] std::vector<CompiledThemeRules::PartFacts> stock_cases() {
    std::vector<CompiledThemeRules::PartFacts> cases{};
    for (const ControlAnatomy& anatomy : stock_control_anatomies()) {
        for (std::size_t part = 0U; part <= anatomy.parts.size(); ++part) {
            for (std::size_t state = 0U; state <= anatomy.states.size(); ++state) {
                CompiledThemeRules::PartFacts facts{};
                facts.control_type = anatomy.control_id;
                if (part != 0U) {
                    facts.part = anatomy.parts[part - 1U].name;
                    facts.role = anatomy.parts[part - 1U].role;
                }
                if (state != 0U) facts.states.insert(anatomy.states[state - 1U]);
                cases.push_back(facts);
            }
        }
    }
    return cases;
}

// Nanoseconds a cascade over `rounds` passes of the cases; `sink` keeps the
// results observed.
[[nodiscard]] double measure(const CompiledThemeRules& rules, const std::vector<CompiledThemeRules::PartFacts>& cases,
                             std::size_t rounds, bool recipe, std::uint64_t& sink) {
    const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
    for (std::size_t round = 0U; round < rounds; ++round) {
        for (const CompiledThemeRules::PartFacts& facts : cases) {
            if (recipe) {
                const CompiledThemeRules::RecipeResolution fields = rules.resolve_recipe_fields(facts);
                sink = sink + (fields.authored ? 1U : 0U);
            } else {
                const CompiledThemeRules::Resolution resolution = rules.resolve(facts);
                sink = sink + static_cast<std::uint64_t>(resolution.outcome) + resolution.transition_count;
            }
        }
    }
    const std::chrono::duration<double, std::nano> elapsed = std::chrono::steady_clock::now() - started;
    return elapsed.count() / static_cast<double>(rounds * cases.size());
}

// The same asks through the kept rows: each case's subject is found once,
// as a control's is when its facts change, and not timed.
[[nodiscard]] double measure_kept(const CompiledThemeRules& rules, detail::StyleRows& rows,
                                  const std::vector<CompiledThemeRules::PartFacts>& cases,
                                  std::vector<detail::StyleRows::Subject>& subjects, std::size_t rounds, bool recipe,
                                  std::uint64_t& sink) {
    const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
    for (std::size_t round = 0U; round < rounds; ++round) {
        for (std::size_t index = 0U; index < cases.size(); ++index) {
            if (recipe) {
                const CompiledThemeRules::RecipeResolution& fields = rows.recipe(rules, subjects[index], cases[index]);
                sink = sink + (fields.authored ? 1U : 0U);
            } else {
                const CompiledThemeRules::Resolution& resolution = rows.part(rules, subjects[index], cases[index]);
                sink = sink + static_cast<std::uint64_t>(resolution.outcome) + resolution.transition_count;
            }
        }
    }
    const std::chrono::duration<double, std::nano> elapsed = std::chrono::steady_clock::now() - started;
    return elapsed.count() / static_cast<double>(rounds * cases.size());
}

} // namespace

int main() {
    const std::shared_ptr<const Theme> theme = gui_forms_theme();
    const CompiledThemeRules& rules = (*theme).engine().rules();
    const std::vector<CompiledThemeRules::PartFacts> cases = stock_cases();
    constexpr std::size_t rounds = 40U;
    std::uint64_t sink = 0U;
    std::cout << "rules " << rules.rule_count() << ", cases " << cases.size() << ", rounds " << rounds << '\n';
    // Warm both paths once, then measure each twice, alternating.
    for (std::size_t pass = 0U; pass < 3U; ++pass) {
        CompiledThemeRules::use_reference_matching(true);
        const double reference_part = measure(rules, cases, rounds, false, sink);
        const double reference_recipe = measure(rules, cases, rounds, true, sink);
        CompiledThemeRules::use_reference_matching(false);
        const double index_part = measure(rules, cases, rounds, false, sink);
        const double index_recipe = measure(rules, cases, rounds, true, sink);
        if (pass == 0U) continue;
        std::cout << "part cascade    reference " << reference_part << " ns   index " << index_part << " ns   x"
                  << reference_part / index_part << '\n';
        std::cout << "recipe fields   reference " << reference_recipe << " ns   index " << index_recipe << " ns   x"
                  << reference_recipe / index_recipe << '\n';
    }
    detail::StyleRows rows{};
    std::vector<detail::StyleRows::Subject> subjects{};
    subjects.reserve(cases.size());
    for (const CompiledThemeRules::PartFacts& facts : cases) subjects.push_back(rows.subject_of(rules, facts, gui_forms::detail::StyleRows::Context{}));
    for (std::size_t pass = 0U; pass < 3U; ++pass) {
        const double kept_part = measure_kept(rules, rows, cases, subjects, rounds, false, sink);
        const double kept_recipe = measure_kept(rules, rows, cases, subjects, rounds, true, sink);
        if (pass == 0U) continue;
        std::cout << "part cascade    kept " << kept_part << " ns\n";
        std::cout << "recipe fields   kept " << kept_recipe << " ns\n";
    }
    const detail::StyleRows::Counters counters = rows.counters();
    std::cout << "rows " << rows.row_count() << ", kept " << counters.kept << ", produced " << counters.produced
              << ", unkept " << counters.unkept << '\n';
    std::cout << "observed " << sink << '\n';
    return 0;
}
