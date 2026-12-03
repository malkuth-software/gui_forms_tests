#pragma once

// Seeded random rule sheets and parts for the style resolver's tests: one
// small vocabulary, so that names collide, classes repeat and the match
// index's bounds are passed; and the comparisons of two cascades.

#include "gui_forms/engine.hpp"
#include "gui_forms/engine/theme_rules/theme_rules.hpp"
#include "gui_forms/theme.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace gui_forms::test_support {

// A fixed generator, so that every run draws the same cases.
class Draw final {
public:
    explicit Draw(std::uint64_t seed) noexcept : state_(seed * 2U + 1U) {}

    [[nodiscard]] inline std::uint64_t next() noexcept {
        state_ = state_ * 6364136223846793005ULL + 1442695040888963407ULL;
        const std::uint64_t mixed = (state_ ^ (state_ >> 29U)) * 0xBF58476D1CE4E5B9ULL;
        return mixed ^ (mixed >> 32U);
    }
    // 0 .. below - 1.
    [[nodiscard]] inline std::size_t below(std::size_t limit) noexcept { return static_cast<std::size_t>(next() % limit); }
    // True once in `rarity`.
    [[nodiscard]] inline bool once_in(std::size_t rarity) noexcept { return below(rarity) == 0U; }

private:
    std::uint64_t state_;
};

// The vocabulary. "button" is a control type and a part name; the classes
// outnumber what the index keeps for one part.
inline constexpr std::array<std::string_view, 5> type_names{"button", "check-box", "text-box", "list-view", "node-canvas"};
inline constexpr std::array<std::string_view, 4> id_names{"ok", "cancel", "main", "side"};
inline constexpr std::array<std::string_view, 6> part_names{"face", "label", "glyph", "track", "thumb", "button"};
inline constexpr std::array<std::string_view, 3> family_names{"accent_button", "progress", "field"};
inline constexpr std::size_t class_name_count = 24U;

[[nodiscard]] inline std::string class_name(std::size_t index) {
    std::string name = "c";
    name += std::to_string(index);
    return name;
}

[[nodiscard]] inline std::string_view pick(Draw& draw, std::span<const std::string_view> names) {
    return names[draw.below(names.size())];
}

[[nodiscard]] inline AnatomyState state_at(std::size_t index) noexcept {
    return static_cast<AnatomyState>(index % 6U);
}

inline void add_classes(Draw& draw, std::vector<std::string>& classes, std::size_t most) {
    const std::size_t count = draw.below(most + 1U);
    for (std::size_t index = 0U; index < count; ++index) classes.push_back(class_name(draw.below(class_name_count)));
}

[[nodiscard]] inline RuleSelector random_selector(Draw& draw, bool surface) {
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
[[nodiscard]] inline ThemeRuleSheet random_sheet(Draw& draw, std::size_t count, std::span<const CascadeLevel> levels,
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

// A sheet of `count` control rules that each look above their subject:
// one to five ancestor compounds over a small vocabulary, so that chains
// of controls match them often, with both combinators.
[[nodiscard]] inline ThemeRuleSheet random_ancestor_sheet(Draw& draw, std::size_t count,
                                                   std::span<const CascadeLevel> levels) {
    ThemeRuleSheet sheet{};
    for (std::size_t index = 0U; index < count; ++index) {
        ThemeRule rule{};
        rule.label = "a";
        rule.label += std::to_string(index);
        rule.level = levels[draw.below(levels.size())];
        if (draw.once_in(2U)) rule.selector.control_type = std::string(pick(draw, type_names));
        if (draw.once_in(4U)) rule.selector.part = std::string(pick(draw, part_names));
        const std::size_t compounds = 1U + draw.below(5U);
        for (std::size_t compound = 0U; compound < compounds; ++compound) {
            RuleAncestor ancestor{};
            if (!draw.once_in(3U)) ancestor.control_type = std::string(pick(draw, type_names));
            if (draw.once_in(6U)) ancestor.stable_id = std::string(pick(draw, id_names));
            if (draw.once_in(3U)) ancestor.classes.push_back(class_name(draw.below(3U)));
            if (ancestor.control_type.empty() && ancestor.stable_id.empty() && ancestor.classes.empty()) {
                ancestor.classes.push_back(class_name(draw.below(3U)));
            }
            if (draw.once_in(2U)) ancestor.combinator = AncestorCombinator::child;
            rule.selector.ancestors.push_back(ancestor);
        }
        rule.declarations.push_back(RuleDeclaration::primitive(built_in_primitive_name));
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

[[nodiscard]] inline std::string known_or_unknown(Draw& draw, std::span<const std::string_view> names) {
    if (draw.once_in(5U)) return std::string{};
    if (draw.once_in(7U)) return std::string("unknown");
    return std::string(pick(draw, names));
}

inline void fill_part(Draw& draw, Part& part, bool surface) {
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

inline constexpr std::array<CascadeLevel, 3> program_levels{CascadeLevel::theme_sheet, CascadeLevel::class_rule,
                                                     CascadeLevel::stable_id_rule};
inline constexpr std::array<CascadeLevel, 2> sheet_levels{CascadeLevel::theme_sheet, CascadeLevel::important_theme_sheet};
inline constexpr std::array<CascadeLevel, 2> user_levels{CascadeLevel::user_theme, CascadeLevel::important_user_theme};
inline constexpr std::array<CascadeLevel, 2> inline_levels{CascadeLevel::inline_style, CascadeLevel::important_inline_style};

[[nodiscard]] inline bool same_resolution(const CompiledThemeRules::Resolution& left,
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

[[nodiscard]] inline bool same_recipe(const CompiledThemeRules::RecipeResolution& left,
                               const CompiledThemeRules::RecipeResolution& right) noexcept {
    return left.fields == right.fields && left.levels == right.levels &&
           left.named_part_fields == right.named_part_fields && left.authored == right.authored;
}

} // namespace gui_forms::test_support
