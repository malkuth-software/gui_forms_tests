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

void require(bool condition, const char* message, std::uint64_t seed, std::size_t item) {
    if (condition) return;
    std::cerr << "gui_forms_rule_match_index_tests: " << message << " (seed " << seed << ", case " << item << ")\n";
    std::exit(1);
}

// A fixed generator, so that every run draws the same cases.
class Draw final {
public:
    explicit Draw(std::uint64_t seed) noexcept : state_(seed * 2U + 1U) {}

    [[nodiscard]] std::uint64_t next() noexcept {
        state_ = state_ * 6364136223846793005ULL + 1442695040888963407ULL;
        const std::uint64_t mixed = (state_ ^ (state_ >> 29U)) * 0xBF58476D1CE4E5B9ULL;
        return mixed ^ (mixed >> 32U);
    }
    // 0 .. below - 1.
    [[nodiscard]] std::size_t below(std::size_t limit) noexcept { return static_cast<std::size_t>(next() % limit); }
    // True once in `rarity`.
    [[nodiscard]] bool once_in(std::size_t rarity) noexcept { return below(rarity) == 0U; }

private:
    std::uint64_t state_;
};

// The vocabulary. "button" is a control type and a part name; the classes
// outnumber what the index keeps for one part.
constexpr std::array<std::string_view, 5> type_names{"button", "check-box", "text-box", "list-view", "node-canvas"};
constexpr std::array<std::string_view, 4> id_names{"ok", "cancel", "main", "side"};
constexpr std::array<std::string_view, 6> part_names{"face", "label", "glyph", "track", "thumb", "button"};
constexpr std::array<std::string_view, 3> family_names{"accent_button", "progress", "field"};
constexpr std::size_t class_name_count = 24U;

[[nodiscard]] std::string class_name(std::size_t index) {
    std::string name = "c";
    name += std::to_string(index);
    return name;
}

[[nodiscard]] std::string_view pick(Draw& draw, std::span<const std::string_view> names) {
    return names[draw.below(names.size())];
}

[[nodiscard]] AnatomyState state_at(std::size_t index) noexcept {
    return static_cast<AnatomyState>(index % 6U);
}

void add_classes(Draw& draw, std::vector<std::string>& classes, std::size_t most) {
    const std::size_t count = draw.below(most + 1U);
    for (std::size_t index = 0U; index < count; ++index) classes.push_back(class_name(draw.below(class_name_count)));
}

[[nodiscard]] RuleSelector random_selector(Draw& draw, bool surface) {
    RuleSelector selector{};
    if (surface) {
        selector.surface = SurfaceKind::window;
        if (draw.once_in(3U)) selector.stable_id = std::string(pick(draw, id_names));
        add_classes(draw, selector.classes, 1U);
        return selector;
    }
    if (!draw.once_in(3U)) selector.control_type = std::string(pick(draw, type_names));
    if (draw.once_in(4U)) selector.stable_id = std::string(pick(draw, id_names));
    if (draw.once_in(2U)) selector.part = std::string(pick(draw, part_names));
    if (draw.once_in(5U)) selector.role.set(static_cast<PartRole>(draw.below(4U)));
    if (draw.once_in(6U)) selector.family = std::string(pick(draw, family_names));
    add_classes(draw, selector.classes, 2U);
    const std::size_t states = draw.below(3U);
    for (std::size_t index = 0U; index < states; ++index) selector.states.push_back(state_at(draw.below(6U)));
    // A custom state means something for one control type only.
    if (!selector.control_type.empty() && draw.once_in(5U)) {
        selector.custom_states.push_back(CustomStateIndex{static_cast<std::uint8_t>(draw.below(3U))});
    }
    if (draw.once_in(4U)) {
        RuleExclusion exclusion{};
        if (draw.once_in(3U)) exclusion.control_type = std::string(pick(draw, type_names));
        if (draw.once_in(4U)) exclusion.stable_id = std::string(pick(draw, id_names));
        if (draw.once_in(4U)) exclusion.family = std::string(pick(draw, family_names));
        add_classes(draw, exclusion.classes, 1U);
        if (draw.once_in(2U)) exclusion.states.push_back(state_at(draw.below(6U)));
        // Past the sixteen custom states a set holds: never present.
        if (draw.once_in(6U)) exclusion.custom_states.push_back(CustomStateIndex{static_cast<std::uint8_t>(20U)});
        if (draw.once_in(6U)) exclusion.custom_states.push_back(CustomStateIndex{static_cast<std::uint8_t>(1U)});
        selector.excluded.push_back(exclusion);
    }
    if (draw.once_in(6U)) {
        const std::size_t compounds = 1U + draw.below(2U);
        for (std::size_t index = 0U; index < compounds; ++index) {
            RuleAncestor ancestor{};
            if (draw.once_in(2U)) ancestor.control_type = std::string(pick(draw, type_names));
            if (draw.once_in(4U)) ancestor.stable_id = std::string(pick(draw, id_names));
            add_classes(draw, ancestor.classes, 1U);
            if (ancestor.control_type.empty() && ancestor.stable_id.empty() && ancestor.classes.empty()) {
                ancestor.control_type = std::string(pick(draw, type_names));
            }
            if (draw.once_in(2U)) ancestor.combinator = AncestorCombinator::child;
            selector.ancestors.push_back(ancestor);
        }
    }
    if (draw.once_in(8U)) selector.item_id = std::string(pick(draw, id_names));
    if (draw.once_in(8U)) add_classes(draw, selector.item_classes, 1U);
    return selector;
}

// A sheet of `count` rules at the levels `levels` names. One rule in six
// selects a window and sets its band's width from its own position, so that
// the band tells which rule won.
[[nodiscard]] ThemeRuleSheet random_sheet(Draw& draw, std::size_t count, std::span<const CascadeLevel> levels,
                                          bool empty_selectors) {
    ThemeRuleSheet sheet{};
    for (std::size_t index = 0U; index < count; ++index) {
        ThemeRule rule{};
        rule.label = "r";
        rule.label += std::to_string(index);
        rule.level = levels[draw.below(levels.size())];
        const bool surface = draw.once_in(6U);
        if (!empty_selectors) rule.selector = random_selector(draw, surface);
        if (empty_selectors && surface) rule.selector.surface = SurfaceKind::window;
        if (draw.once_in(5U)) rule.media.dark_scheme.set(draw.once_in(2U));
        if (draw.once_in(9U)) rule.media.minimum_resolution.set(1.5);
        if (surface) {
            BandDeclaration band{};
            band.width.set(1.0 + static_cast<double>(index % 31U));
            rule.band.set(band);
        } else {
            // A rule that declares nothing is dropped (rule_empty): each
            // control rule selects the built-in recipe, so the part's
            // cascade tells whether a rule matched, and at which level.
            rule.declarations.push_back(RuleDeclaration::primitive(built_in_primitive_name));
        }
        sheet.rules.push_back(rule);
    }
    return sheet;
}

// A part's facts and the storage its views borrow.
struct Part final {
    std::string control_type{};
    std::string stable_id{};
    std::vector<std::string> classes{};
    std::string part{};
    std::string family{};
    std::string item_id{};
    std::vector<std::string> item_classes{};
    std::vector<std::string> ancestor_types{};
    std::vector<std::string> ancestor_ids{};
    std::vector<std::vector<std::string>> ancestor_classes{};
    std::vector<AncestorFacts> ancestors{};
    CompiledThemeRules::PartFacts facts{};
};

[[nodiscard]] std::string known_or_unknown(Draw& draw, std::span<const std::string_view> names) {
    if (draw.once_in(5U)) return std::string{};
    if (draw.once_in(7U)) return std::string("unknown");
    return std::string(pick(draw, names));
}

void fill_part(Draw& draw, Part& part, bool surface) {
    part = Part{};
    if (!surface) {
        part.control_type = known_or_unknown(draw, type_names);
        part.part = known_or_unknown(draw, part_names);
        part.family = draw.once_in(3U) ? known_or_unknown(draw, family_names) : std::string{};
    }
    part.stable_id = known_or_unknown(draw, id_names);
    // Mostly a few classes; sometimes more than the index keeps for a part.
    add_classes(draw, part.classes, draw.once_in(10U) ? 40U : 4U);
    if (draw.once_in(6U)) part.classes.push_back("unknown-class");
    if (draw.once_in(6U)) part.item_id = known_or_unknown(draw, id_names);
    if (draw.once_in(6U)) add_classes(draw, part.item_classes, 2U);
    const std::size_t depth = draw.once_in(2U) ? draw.below(4U) : 0U;
    part.ancestor_classes.resize(depth);
    for (std::size_t index = 0U; index < depth; ++index) {
        part.ancestor_types.push_back(known_or_unknown(draw, type_names));
        part.ancestor_ids.push_back(known_or_unknown(draw, id_names));
        add_classes(draw, part.ancestor_classes[index], 2U);
    }
    CompiledThemeRules::PartFacts& facts = part.facts;
    facts.control_type = part.control_type;
    facts.stable_id = part.stable_id;
    facts.classes = part.classes;
    facts.part = part.part;
    facts.role = surface ? PartRole::region : static_cast<PartRole>(draw.below(4U));
    facts.family = part.family;
    facts.item_id = part.item_id;
    facts.item_classes = part.item_classes;
    facts.surface = surface ? SurfaceKind::window : SurfaceKind::none;
    const std::size_t states = draw.below(4U);
    for (std::size_t index = 0U; index < states; ++index) facts.states.insert(state_at(draw.below(6U)));
    if (draw.once_in(4U)) facts.states.insert(CustomStateIndex{static_cast<std::uint8_t>(draw.below(3U))});
    facts.media.dark_scheme = draw.once_in(2U);
    facts.media.resolution = draw.once_in(2U) ? 1.0 : 2.0;
    facts.forced_high_contrast = draw.once_in(9U);
    for (std::size_t index = 0U; index < depth; ++index) {
        AncestorFacts ancestor{};
        ancestor.control_type = part.ancestor_types[index];
        ancestor.stable_id = part.ancestor_ids[index];
        ancestor.classes = part.ancestor_classes[index];
        part.ancestors.push_back(ancestor);
        facts.ancestor_bloom.add("", ancestor.control_type);
        facts.ancestor_bloom.add("#", ancestor.stable_id);
        for (const std::string& name : part.ancestor_classes[index]) facts.ancestor_bloom.add(".", name);
    }
    facts.ancestors = part.ancestors;
}

constexpr std::array<CascadeLevel, 3> program_levels{CascadeLevel::theme_sheet, CascadeLevel::class_rule,
                                                     CascadeLevel::stable_id_rule};
constexpr std::array<CascadeLevel, 2> sheet_levels{CascadeLevel::theme_sheet, CascadeLevel::important_theme_sheet};
constexpr std::array<CascadeLevel, 2> user_levels{CascadeLevel::user_theme, CascadeLevel::important_user_theme};
constexpr std::array<CascadeLevel, 2> inline_levels{CascadeLevel::inline_style, CascadeLevel::important_inline_style};

[[nodiscard]] bool same_band(const BandDeclaration& left, const BandDeclaration& right) noexcept {
    return left == right;
}

[[nodiscard]] bool same_resolution(const CompiledThemeRules::Resolution& left,
                                   const CompiledThemeRules::Resolution& right) noexcept {
    if (left.outcome != right.outcome || left.primitive != right.primitive || left.level != right.level) return false;
    if (left.expressions != right.expressions || left.parameter_em != right.parameter_em) return false;
    if (left.parameters_read_em != right.parameters_read_em || left.inputs_read != right.inputs_read) return false;
    if (left.transitions != right.transitions || left.transition_count != right.transition_count) return false;
    if (left.ambient != right.ambient || left.blend != right.blend) return false;
    if (left.effect != right.effect || left.effect_declared != right.effect_declared) return false;
    if (left.materials != right.materials || left.materials_authored != right.materials_authored) return false;
    return left.inline_serial == right.inline_serial && left.user_serial == right.user_serial &&
           left.look_serial == right.look_serial;
}

[[nodiscard]] bool same_recipe(const CompiledThemeRules::RecipeResolution& left,
                               const CompiledThemeRules::RecipeResolution& right) noexcept {
    return left.fields == right.fields && left.levels == right.levels &&
           left.named_part_fields == right.named_part_fields && left.authored == right.authored;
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
