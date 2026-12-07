// Ancestor states and contexts against the walk up the tree (style
// resolver, step 3).
//
// A rule's ancestor compounds are answered either by walking a part's
// ancestors (the reference) or from the states its control's parent handed
// down (CompiledThemeRules::step_ancestor_states), which StyleRows keeps
// as contexts. These tests hold the two to the same answer:
// - random trees of controls under sheets whose rules look one to five
//   compounds up, with both combinators: for every control, every rule's
//   answer from the states equals its answer from the walk
//   (ancestor_states_agree), and the cascade is the same with the
//   ancestors and with the states alone, by the index and by the reference;
// - the same trees through StyleRows: every ask that carries a context and
//   no ancestors gets the cascade a fresh walk gives, through changed
//   states, changed controls, clears, and contexts left stale;
// - places the rules cannot tell apart are one context, and rules that do
//   not look up make one context for the whole tree.
// Everything is seeded: a failure prints the seed and the case.

#include "style_rows.hpp"
#include "support/random_rules.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;
using namespace gui_forms::test_support;
using gui_forms::detail::StyleRows;

void require(bool condition, const char* message, std::uint64_t seed, std::size_t item) {
    if (condition) return;
    std::cerr << "gui_forms_style_contexts_tests: " << message << " (seed " << seed << ", case " << item << ")\n";
    std::exit(1);
}

// One control of a tree. A control's parent comes before it.
struct Node final {
    std::string control_type{};
    std::string stable_id{};
    std::vector<std::string> classes{};
    bool has_parent{};
    std::size_t parent{};
    // Its ancestors, its parent first, and their keys.
    std::vector<AncestorFacts> chain{};
    AncestorBloom bloom{};
};

void name_node(Draw& draw, Node& node) {
    node.control_type = draw.once_in(8U) ? std::string("unknown") : std::string(pick(draw, type_names));
    node.stable_id = draw.once_in(4U) ? std::string(pick(draw, id_names)) : std::string{};
    node.classes.clear();
    const std::size_t count = draw.below(3U);
    for (std::size_t index = 0U; index < count; ++index) node.classes.push_back(class_name(draw.below(4U)));
    // A name no rule writes: it must not tell two places apart.
    if (draw.once_in(4U)) node.classes.push_back("unwritten");
}

[[nodiscard]] AncestorFacts as_ancestor(const Node& node) noexcept {
    AncestorFacts facts{};
    facts.control_type = node.control_type;
    facts.stable_id = node.stable_id;
    facts.classes = node.classes;
    return facts;
}

// Every node's chain, from the nodes as they are named now.
void link_nodes(std::vector<Node>& nodes) {
    for (std::size_t index = 0U; index < nodes.size(); ++index) {
        Node& node = nodes[index];
        node.chain.clear();
        node.bloom = AncestorBloom{};
        bool more = node.has_parent;
        std::size_t above = node.parent;
        while (more) {
            const Node& held = nodes[above];
            node.chain.push_back(as_ancestor(held));
            node.bloom.add("", held.control_type);
            node.bloom.add("#", held.stable_id);
            for (const std::string& name : held.classes) node.bloom.add(".", name);
            more = held.has_parent;
            above = held.parent;
        }
    }
}

[[nodiscard]] std::vector<Node> random_tree(Draw& draw, std::size_t count) {
    std::vector<Node> nodes(count);
    for (std::size_t index = 0U; index < count; ++index) {
        name_node(draw, nodes[index]);
        if (index == 0U) continue;
        nodes[index].has_parent = true;
        // Half the time the node before, so that chains run deep.
        nodes[index].parent = draw.once_in(2U) ? index - 1U : draw.below(index);
    }
    link_nodes(nodes);
    return nodes;
}

// A part of `node`, with its ancestors. The media are the caller's: they
// belong to the control's subject, and stay while a subject is kept.
[[nodiscard]] CompiledThemeRules::PartFacts part_of(Draw& draw, const Node& node, bool dark) {
    CompiledThemeRules::PartFacts facts{};
    facts.control_type = node.control_type;
    facts.stable_id = node.stable_id;
    facts.classes = node.classes;
    facts.part = draw.once_in(2U) ? pick(draw, part_names) : std::string_view{};
    facts.role = static_cast<PartRole>(draw.below(4U));
    const std::size_t states = draw.below(3U);
    for (std::size_t index = 0U; index < states; ++index) facts.states.insert(state_at(draw.below(6U)));
    facts.media.dark_scheme = dark;
    facts.ancestors = node.chain;
    facts.ancestor_bloom = node.bloom;
    return facts;
}

[[nodiscard]] CompiledThemeRules::PartFacts without_ancestors(const CompiledThemeRules::PartFacts& facts) {
    CompiledThemeRules::PartFacts bare = facts;
    bare.ancestors = std::span<const AncestorFacts>{};
    bare.ancestor_bloom = AncestorBloom{};
    return bare;
}

[[nodiscard]] ThemeRuleSheet mixed_sheet(Draw& draw, std::size_t looking, std::size_t other,
                                         std::span<const CascadeLevel> levels) {
    ThemeRuleSheet sheet = random_ancestor_sheet(draw, looking, levels);
    const ThemeRuleSheet rest = random_sheet(draw, other, levels, false);
    for (const ThemeRule& rule : rest.rules) sheet.rules.push_back(rule);
    return sheet;
}

// The states of every node in one rule set, each from its parent's.
[[nodiscard]] std::vector<std::vector<std::uint8_t>> states_down(const CompiledThemeRules& rules,
                                                                 const std::vector<Node>& nodes) {
    std::vector<std::vector<std::uint8_t>> states(nodes.size());
    for (std::size_t index = 0U; index < nodes.size(); ++index) {
        states[index].assign(rules.ancestor_rule_count(), 0U);
        std::span<const std::uint8_t> above{};
        if (nodes[index].has_parent) above = states[nodes[index].parent];
        rules.step_ancestor_states(above, as_ancestor(nodes[index]), states[index]);
    }
    return states;
}

// The states against the walk, in the rules alone.
void test_states() {
    const PrimitiveRegistry registry{};
    std::size_t mattered = 0U;
    std::size_t asked = 0U;
    for (std::uint64_t seed = 1U; seed <= 40U; ++seed) {
        Draw draw(seed + 5000U);
        const CompiledThemeRules program = CompiledThemeRules::compile(
            mixed_sheet(draw, 10U + draw.below(40U), 20U + draw.below(60U), program_levels), registry);
        const CompiledThemeRules user = CompiledThemeRules::compile_user(
            mixed_sheet(draw, draw.below(12U), 10U, user_levels), registry);
        const CompiledThemeRules look = CompiledThemeRules::compile_look(
            mixed_sheet(draw, draw.below(12U), 10U, sheet_levels), registry);
        const CompiledThemeRules style = CompiledThemeRules::compile_inline(
            mixed_sheet(draw, draw.below(6U), 4U, inline_levels), registry);
        const std::vector<Node> nodes = random_tree(draw, 70U);
        const std::array<const CompiledThemeRules*, 4> sets{&program, &user, &look, &style};
        std::array<std::vector<std::vector<std::uint8_t>>, 4> states{};
        for (std::size_t set = 0U; set < sets.size(); ++set) states[set] = states_down(*sets[set], nodes);
        for (std::size_t index = 0U; index < nodes.size(); ++index) {
            const Node& node = nodes[index];
            CompiledThemeRules::PartFacts facts = part_of(draw, node, draw.once_in(2U));
            if (draw.once_in(2U)) facts.user_rules = &user;
            if (draw.once_in(2U)) facts.look_rules = &look;
            if (draw.once_in(2U)) facts.inline_rules = &style;
            // Its parent's states in every set, or in the first two with
            // the look and the inline style left to the walk.
            CompiledThemeRules::AncestorStates given{};
            const std::size_t by_states = draw.once_in(3U) ? 2U : 4U;
            for (std::size_t set = 0U; set < by_states; ++set) {
                given.given[set] = true;
                if (node.has_parent) given.sets[set] = states[set][node.parent];
            }
            CompiledThemeRules::PartFacts both = facts;
            both.ancestor_states = &given;
            require(program.ancestor_states_agree(both), "a rule's ancestors differ between the states and the walk",
                    seed, index);
            // With every set given, the ancestors are not read at all.
            CompiledThemeRules::PartFacts stated = both;
            if (by_states == 4U) stated = without_ancestors(both);
            require(program.index_agrees(stated), "the index and the reference differ under states", seed, index);
            const CompiledThemeRules::Resolution walked = program.resolve(facts);
            const CompiledThemeRules::Resolution by_index = program.resolve(stated);
            CompiledThemeRules::use_reference_matching(true);
            const CompiledThemeRules::Resolution by_reference = program.resolve(stated);
            CompiledThemeRules::use_reference_matching(false);
            require(same_resolution(walked, by_index), "a cascade differs between the states and the walk", seed,
                    index);
            require(same_resolution(walked, by_reference),
                    "a cascade by the reference differs between the states and the walk", seed, index);
            const CompiledThemeRules::TestedStates tested_walked = program.tested_states(facts);
            const CompiledThemeRules::TestedStates tested_stated = program.tested_states(stated);
            require(tested_walked.standard == tested_stated.standard && tested_walked.custom == tested_stated.custom &&
                        tested_walked.complete == tested_stated.complete,
                    "the tested states differ between the states and the walk", seed, index);
            asked = asked + 1U;
            if (!same_resolution(walked, program.resolve(without_ancestors(facts)))) mattered = mattered + 1U;
        }
    }
    std::cout << "states: " << asked << " parts, ancestors changed the cascade of " << mattered << "\n";
    require(mattered > 5U, "too few parts whose ancestors change their cascade", asked, mattered);
}

// A tree's contexts and subjects in a StyleRows, made from the top down.
struct Placement final {
    std::vector<StyleRows::Context> below{};
    std::vector<StyleRows::Context> above{};
};

void place_nodes(StyleRows& rows, const CompiledThemeRules& program, const CompiledThemeRules* user,
                 const std::vector<Node>& nodes, Placement& placement) {
    placement.below.assign(nodes.size(), StyleRows::Context{});
    placement.above.assign(nodes.size(), StyleRows::Context{});
    const StyleRows::Context root = rows.root_context(program, user);
    for (std::size_t index = 0U; index < nodes.size(); ++index) {
        StyleRows::Context above = root;
        if (nodes[index].has_parent) above = placement.below[nodes[index].parent];
        placement.above[index] = above;
        placement.below[index] = rows.child_context(program, user, above, as_ancestor(nodes[index]));
    }
}

// The same trees through StyleRows.
void test_contexts() {
    const PrimitiveRegistry registry{};
    std::uint64_t by_context = 0U;
    std::uint64_t by_walk = 0U;
    std::size_t most_contexts = 0U;
    std::uint64_t kept = 0U;
    std::uint64_t produced = 0U;
    for (std::uint64_t seed = 1U; seed <= 30U; ++seed) {
        Draw draw(seed + 9000U);
        const CompiledThemeRules program = CompiledThemeRules::compile(
            mixed_sheet(draw, 10U + draw.below(40U), 20U + draw.below(60U), program_levels), registry);
        const CompiledThemeRules user = CompiledThemeRules::compile_user(
            mixed_sheet(draw, draw.below(12U), 10U, user_levels), registry);
        const CompiledThemeRules look = CompiledThemeRules::compile_look(
            mixed_sheet(draw, draw.below(3U), 10U, sheet_levels), registry);
        const CompiledThemeRules style = CompiledThemeRules::compile_inline(
            mixed_sheet(draw, draw.below(3U), 4U, inline_levels), registry);
        const CompiledThemeRules* const tree_user = draw.once_in(2U) ? &user : nullptr;
        const bool dark = draw.once_in(2U);
        std::vector<Node> nodes = random_tree(draw, 60U);
        // Which nodes have a look or an inline style.
        std::vector<bool> looked(nodes.size());
        std::vector<bool> styled(nodes.size());
        for (std::size_t index = 0U; index < nodes.size(); ++index) {
            looked[index] = draw.once_in(4U);
            styled[index] = draw.once_in(5U);
        }
        StyleRows rows{};
        Placement placement{};
        place_nodes(rows, program, tree_user, nodes, placement);
        std::vector<StyleRows::Subject> subjects(nodes.size());
        for (std::size_t item = 0U; item < 2500U; ++item) {
            if (draw.once_in(400U)) {
                // A control changes what it is: the chains and the places
                // below it are made again, and its subject with them.
                name_node(draw, nodes[draw.below(nodes.size())]);
                link_nodes(nodes);
                place_nodes(rows, program, tree_user, nodes, placement);
                for (StyleRows::Subject& subject : subjects) subject = StyleRows::Subject{};
            }
            if (draw.once_in(600U)) {
                // Everything is forgotten. Half the time the places are
                // made again; else they stay stale, and the asks carry
                // their ancestors.
                rows.clear();
                if (draw.once_in(2U)) place_nodes(rows, program, tree_user, nodes, placement);
            }
            const std::size_t chosen = draw.below(nodes.size());
            const Node& node = nodes[chosen];
            CompiledThemeRules::PartFacts facts = part_of(draw, node, dark);
            facts.user_rules = tree_user;
            if (looked[chosen]) facts.look_rules = &look;
            if (styled[chosen]) facts.inline_rules = &style;
            const CompiledThemeRules::Resolution fresh = program.resolve(facts);
            const CompiledThemeRules::RecipeResolution fresh_recipe = program.resolve_recipe_fields(facts);
            // The ask: under a current context the ancestors are left out,
            // unless the look or the inline style reads them.
            StyleRows::Subject& subject = subjects[chosen];
            if (subject.generation == 0U || subject.above.id != placement.above[chosen].id ||
                subject.above.generation != placement.above[chosen].generation) {
                subject = rows.subject_of(program, facts, placement.above[chosen]);
            }
            const bool reads = (looked[chosen] && look.uses_ancestors()) || (styled[chosen] && style.uses_ancestors());
            CompiledThemeRules::PartFacts ask = facts;
            if (rows.current(subject.above) && !reads) {
                ask = without_ancestors(facts);
                by_context = by_context + 1U;
            } else {
                by_walk = by_walk + 1U;
            }
            const CompiledThemeRules::Resolution& row = rows.part(program, subject, ask);
            require(same_resolution(fresh, row), "a part's cascade under a context differs from a fresh walk", seed,
                    item);
            const CompiledThemeRules::RecipeResolution& recipe = rows.recipe(program, subject, ask);
            require(same_recipe(fresh_recipe, recipe), "recipe fields under a context differ from a fresh walk", seed,
                    item);
        }
        if (rows.context_count() > most_contexts) most_contexts = rows.context_count();
        kept = kept + rows.counters().kept;
        produced = produced + rows.counters().produced + rows.counters().unkept;
    }
    std::cout << "contexts: " << by_context << " asks by context, " << by_walk << " by the walk, at most "
              << most_contexts << " contexts for 60 controls; " << kept << " kept, " << produced << " run\n";
    require(by_context > 5000U, "too few asks went by a context", by_context, by_walk);
}

[[nodiscard]] Node named(std::string_view type, std::string_view extra_class, bool has_parent, std::size_t parent) {
    Node node{};
    node.control_type = std::string(type);
    if (!extra_class.empty()) node.classes.push_back(std::string(extra_class));
    node.has_parent = has_parent;
    node.parent = parent;
    return node;
}

// Places the rules cannot tell apart are one context.
void test_sharing() {
    const PrimitiveRegistry registry{};
    // `list-view button`: one rule, looking for a list view anywhere above.
    ThemeRuleSheet sheet{};
    ThemeRule rule{};
    rule.label = "in-list";
    rule.level = CascadeLevel::theme_sheet;
    rule.selector.control_type = "button";
    RuleAncestor ancestor{};
    ancestor.control_type = "list-view";
    rule.selector.ancestors.push_back(ancestor);
    rule.declarations.push_back(RuleDeclaration::primitive(built_in_primitive_name));
    sheet.rules.push_back(rule);
    const CompiledThemeRules looking = CompiledThemeRules::compile(sheet, registry);
    require(looking.ancestor_rule_count() == 1U, "the looking rule did not compile", 0U, looking.rule_count());

    // 0 and 1 are list views that differ in a class no rule writes; 2 is a
    // text box; 3 is a check box inside 0.
    std::vector<Node> nodes{};
    nodes.push_back(named("list-view", "left", false, 0U));
    nodes.push_back(named("list-view", "right", false, 0U));
    nodes.push_back(named("text-box", "", false, 0U));
    nodes.push_back(named("check-box", "", true, 0U));
    link_nodes(nodes);
    StyleRows rows{};
    Placement placement{};
    place_nodes(rows, looking, nullptr, nodes, placement);
    require(rows.current(placement.below[0]), "no context was made", 0U, 0U);
    require(placement.below[0].id == placement.below[1].id, "two list views are two contexts", 0U, 1U);
    require(placement.below[2].id != placement.below[0].id, "a text box and a list view are one context", 0U, 2U);
    require(placement.below[3].id == placement.below[0].id, "a control inside a list view left its context", 0U, 3U);
    require(placement.above[2].id == placement.below[2].id, "a text box left the root context", 0U, 4U);
    require(rows.context_count() == 2U, "more contexts than places the rule tells apart", 0U, rows.context_count());

    // Rules that do not look up: one context, whatever the tree.
    Draw draw(77U);
    const CompiledThemeRules flat = CompiledThemeRules::compile(random_sheet(draw, 60U, program_levels, true), registry);
    require(flat.ancestor_rule_count() == 0U, "the flat sheet looks up", 0U, flat.ancestor_rule_count());
    const std::vector<Node> tree = random_tree(draw, 80U);
    StyleRows flat_rows{};
    Placement flat_placement{};
    place_nodes(flat_rows, flat, nullptr, tree, flat_placement);
    require(flat_rows.context_count() == 1U, "rules that do not look up made more than one context", 0U,
            flat_rows.context_count());
    require(flat_rows.current(flat_placement.below[79]), "the one context is not current", 0U, 79U);
}

} // namespace

int main() {
    test_states();
    test_contexts();
    test_sharing();
    CompiledThemeRules::use_reference_matching(false);
    return 0;
}
