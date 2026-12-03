// Controls' kept plans against fresh ones, through style changes (style
// resolver, step 4).
//
// A control keeps the plans its parts were given, and its place in its
// root's style rows (style_place.hpp). Both must give what a cascade run
// afresh from the control's ancestors gives, whatever happened since they
// were made. This test builds a tree of controls in a window under a theme
// whose rules read ancestors by class and stable ID, and then, thousands
// of times: changes a control's classes, moves a control to another
// parent, or asks for a part's plan in some states. Every plan is asked
// twice, once kept and once with keeping off (detail::
// set_resolution_keeping), and the two must have the same cascade.
// Everything is seeded: a failure prints the seed and the step.

#include "support/random_rules.hpp"
#include "support/theme_definition_heap.hpp"
#include "gui_forms/control.hpp"
#include "gui_forms/engine.hpp"
#include "gui_forms/theme.hpp"
#include "gui_forms/window.hpp"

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
    std::cerr << "gui_forms_style_place_tests: " << message << " (seed " << seed << ", step " << item << ")\n";
    std::exit(1);
}

// A theme whose rules look up the tree. Every control here is a plain
// Control, so the ancestor compounds name classes and stable IDs.
[[nodiscard]] std::unique_ptr<ThemeDefinition> looking_theme(Draw& draw) {
    std::unique_ptr<ThemeDefinition> held = professional_definition();
    ThemeDefinition& definition = *held;
    definition.id = "style-place-test";
    const std::size_t count = 30U + draw.below(40U);
    for (std::size_t index = 0U; index < count; ++index) {
        ThemeRule rule{};
        rule.label = "p";
        rule.label += std::to_string(index);
        rule.level = CascadeLevel::theme_sheet;
        if (draw.once_in(2U)) rule.selector.part = std::string(pick(draw, part_names));
        if (draw.once_in(3U)) rule.selector.classes.push_back(class_name(draw.below(4U)));
        if (draw.once_in(3U)) rule.selector.states.push_back(state_at(draw.below(6U)));
        const std::size_t compounds = draw.below(4U);
        for (std::size_t compound = 0U; compound < compounds; ++compound) {
            RuleAncestor ancestor{};
            if (draw.once_in(4U)) {
                ancestor.stable_id = std::string(pick(draw, id_names));
            } else {
                ancestor.classes.push_back(class_name(draw.below(4U)));
            }
            if (draw.once_in(2U)) ancestor.combinator = AncestorCombinator::child;
            rule.selector.ancestors.push_back(ancestor);
        }
        rule.declarations.push_back(RuleDeclaration::primitive(built_in_primitive_name));
        definition.rules.rules.push_back(rule);
    }
    return held;
}

[[nodiscard]] std::vector<std::string> random_classes(Draw& draw) {
    std::vector<std::string> classes{};
    for (std::size_t index = 0U; index < 4U; ++index) {
        if (draw.once_in(3U)) classes.push_back(class_name(index));
    }
    if (draw.once_in(5U)) classes.push_back("unwritten");
    return classes;
}

void run(std::uint64_t seed) {
    Draw draw(seed + 20000U);
    const std::size_t count = 36U;
    std::vector<std::shared_ptr<Control>> nodes{};
    // A control's parent has a lower index, so a move to a lower index
    // never makes a loop.
    std::vector<std::size_t> parents(count, 0U);
    for (std::size_t index = 0U; index < count; ++index) {
        std::string id = "n";
        id += std::to_string(index);
        // A few carry the IDs the rules name.
        if (index >= 1U && index <= id_names.size()) id = std::string(id_names[index - 1U]);
        nodes.push_back(make_control<Control>(StableId(id)));
        (*nodes[index]).classes = random_classes(draw);
        if (index == 0U) continue;
        parents[index] = draw.once_in(2U) ? index - 1U : draw.below(index);
        (*nodes[parents[index]]).add_child(nodes[index]);
    }
    Window window(nodes[0], Size{640.0, 480.0});
    const std::shared_ptr<const Theme> theme = Theme::create(*looking_theme(draw));
    require((*theme).engine().rules().uses_ancestors(), "the theme's rules do not look up", seed, 0U);
    window.set_theme(theme);

    std::size_t asked = 0U;
    for (std::size_t step = 0U; step < 3000U; ++step) {
        const std::size_t action = draw.below(10U);
        const std::size_t chosen = draw.below(count);
        if (action == 0U) {
            (*nodes[chosen]).classes = random_classes(draw);
            continue;
        }
        if (action == 1U && chosen > 1U) {
            const std::size_t to = draw.below(chosen);
            const std::shared_ptr<Control> moved = (*nodes[parents[chosen]]).remove_child((*nodes[chosen]).runtime_id());
            require(moved == nodes[chosen], "the move did not take the control out", seed, step);
            (*nodes[to]).add_child(moved);
            parents[chosen] = to;
            continue;
        }
        PartPaint part{};
        part.role = static_cast<PartRole>(draw.below(4U));
        part.family = ControlVisualRole::button;
        part.bounds = {4.0, 4.0, 40.0, 24.0};
        const std::string_view name = pick(draw, part_names);
        if (draw.once_in(2U)) part.key.set(PartKey{name, {}, {}});
        const std::size_t states = draw.below(3U);
        for (std::size_t index = 0U; index < states; ++index) part.states.insert(state_at(draw.below(6U)));
        const Control& control = *nodes[chosen];
        const ThemeEngine::PartPlan kept = (*theme).engine().plan(control, part);
        const ThemeEngine::PartPlan again = (*theme).engine().plan(control, part);
        detail::set_resolution_keeping(false);
        const ThemeEngine::PartPlan fresh = (*theme).engine().plan(control, part);
        detail::set_resolution_keeping(true);
        require(kept.drawing == fresh.drawing && same_resolution(kept.resolution, fresh.resolution),
                "a kept plan's cascade differs from a fresh one", seed, step);
        require(again.drawing == fresh.drawing && same_resolution(again.resolution, fresh.resolution),
                "a plan asked again differs from a fresh one", seed, step);
        asked = asked + 1U;
    }
    require(asked > 2000U, "too few plans were asked for", seed, asked);
}

} // namespace

int main() {
    for (std::uint64_t seed = 1U; seed <= 12U; ++seed) run(seed);
    detail::set_resolution_keeping(true);
    return 0;
}
