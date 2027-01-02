// The table template and declared ranges (STXC H2; ledger B9 P1): a
// constexpr PropertySpec builds the descriptor the hand-written builders
// did, its range included; PropertyDefault gives each default form;
// PropertyEnumerationSpec gives a choice set; an enumeration's traits bodies
// round-trip; value_within_bounds reads every bound shape; and the stock
// tables carry the ranges the specs declare (Badge, ValueBar, Wizard,
// TableLayoutPanelCompat's child spans and Control's active border).
#include "gui_forms/binding/property_range/property_range.hpp"
#include "gui_forms/binding/property_spec/property_spec.hpp"
#include "gui_forms/binding/property_table/property_table.hpp"
#include "gui_forms/binding/value/binding_value.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/badge.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/table_layout_panel_compat.hpp"
#include "gui_forms/controls/value_bar.hpp"
#include "gui_forms/controls/wizard.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>

namespace {

using namespace gui_forms;

void expect(const bool condition, const std::string_view message) {
    if (condition) return;
    std::cerr << "property spec failure: " << message << '\n';
    std::exit(EXIT_FAILURE);
}

// The factories are constant expressions, and each gives its shape.
static_assert(!PropertyRange{}.declared(), "a default range is undeclared");
static_assert(!PropertyRange::undeclared().declared(), "undeclared is undeclared");
static_assert(PropertyRange::whole_type().declared() && PropertyRange::whole_type().whole(),
              "the type is the range");
static_assert(PropertyRange::whole_type().bounds() == nullptr, "a whole-type range has no bounds");
static_assert((*PropertyRange::between(1.0, 64.0).bounds()).minimum == 1.0 &&
                  (*PropertyRange::between(1.0, 64.0).bounds()).maximum == 64.0,
              "between keeps both bounds");
static_assert((*PropertyRange::positive().bounds()).minimum_exclusive, "positive excludes zero");
static_assert((*PropertyRange::from_below(0.0, 360.0).bounds()).maximum_exclusive, "from_below excludes its maximum");
static_assert((*PropertyRange::above(0.0, 8.0).bounds()).minimum_exclusive, "above excludes its minimum");
static_assert((*PropertyRange::index_below("items", -1.0).bounds()).maximum_property == "items",
              "an index names its count");
static_assert((*PropertyRange::within("minimum", "maximum").bounds()).minimum_property == "minimum",
              "within names both bounding properties");

constexpr std::array<PropertyEnumChoiceSpec, 3U> probe_choices{{{"low", 0}, {"middle", 1}, {"high", 2}}};
constexpr PropertyEnumerationSpec probe_enumeration_spec{"probe_level", probe_choices, false};
constexpr PropertyEnumerationSource probe_enumeration = &property_enumeration<probe_enumeration_spec>;

enum class ProbeLevel : std::uint8_t {
    low,
    middle,
    high,
};

BindingValue probe_made_default() {
    BindingValue value = BindingValue{FontSpec{}};
    return value;
}

constexpr PropertySpec probe_count_spec{
    .name = "count",
    .kind = BindingValueKind::unsigned_integer,
    .category = "Appearance",
    .description = "A probe count.",
    .default_value = PropertyDefault::unsigned_integer(3U),
    .effects = Dirty::measure | Dirty::paint,
    .range = PropertyRange::between(1.0, 64.0),
    .bindable = false,
    .assignable_member = true,
};

constexpr PropertySpec probe_level_spec{
    .name = "level",
    .kind = BindingValueKind::enumeration,
    .category = "Behavior",
    .description = "A probe level.",
    .default_value = PropertyDefault::enumerator("probe_level", "middle", 1),
    .effects = Dirty::paint,
    .operations = {true, true, true, true},
    .enumeration = probe_enumeration,
    .binding_direction = PropertyBindingDirection::two_way,
};

constexpr PropertySpec probe_font_spec{
    .name = "font",
    .kind = BindingValueKind::font,
    .category = "Appearance",
    .description = "A probe font.",
    .default_value = PropertyDefault::made(&probe_made_default),
    .effects = Dirty::measure,
    .content_value = true,
};

void test_spec_builds_the_descriptor() {
    const PropertyDescriptor& count = describe_property<probe_count_spec>();
    expect(count.name == "count" && count.kind == BindingValueKind::unsigned_integer, "name and kind");
    expect(count.category == "Appearance" && count.description == "A probe count.", "category and description");
    expect(count.default_value && std::get<std::uint64_t>(*count.default_value) == 3U, "the unsigned default");
    expect(count.invalidation_effects == (Dirty::measure | Dirty::paint), "the effects");
    expect(!count.bindable && count.browsable && count.assignable_member, "the flags");
    // A writable property with a default resets to it whatever its operations say
    // (property_table_descriptor); the default operations give no change event.
    expect(count.resettable && !count.change_notifications, "the default operations");
    const PropertyRangeBounds* bounds = count.range.bounds();
    expect(bounds != nullptr && (*bounds).minimum == 1.0 && (*bounds).maximum == 64.0, "the range is copied");
    expect(&describe_property<probe_count_spec>() == &count, "the descriptor is built once and kept");

    const PropertyDescriptor& level = describe_property<probe_level_spec>();
    expect(level.enumeration && (*level.enumeration).type_name == "probe_level" &&
               (*level.enumeration).choices.size() == 3U,
           "the enumeration comes from its spec");
    expect(level.resettable && level.change_notifications, "operations give resettable and change notifications");
    expect(level.binding_direction == PropertyBindingDirection::two_way, "the binding direction");
    expect(!level.range.declared(), "an enumeration declares no range");
    const PropertyEnumValue& middle = std::get<PropertyEnumValue>(*level.default_value);
    expect(middle.type_name == "probe_level" && middle.name == "middle" && middle.value == 1, "the enumerator default");

    const PropertyDescriptor& font = describe_property<probe_font_spec>();
    expect(font.default_value && std::holds_alternative<FontSpec>(*font.default_value), "a made default");
    expect(font.content_value, "the content flag");
}

void test_default_forms() {
    expect(!property_default_value(PropertyDefault::none()), "none is no default");
    const std::optional<BindingValue> null = property_default_value(PropertyDefault::null());
    expect(null && std::holds_alternative<std::monostate>(*null), "null is the null value");
    expect(std::get<bool>(*property_default_value(PropertyDefault::boolean(true))), "a boolean");
    expect(std::get<std::int64_t>(*property_default_value(PropertyDefault::signed_integer(-1))) == -1, "signed");
    expect(std::get<double>(*property_default_value(PropertyDefault::number(0.5))) == 0.5, "a number");
    expect(std::get<std::string>(*property_default_value(PropertyDefault::text("Next >"))) == "Next >", "text");
    expect(std::get<std::string>(*property_default_value(PropertyDefault::text(""))).empty(), "empty text");
    expect(std::get<Size>(*property_default_value(PropertyDefault::size(Size{2.0, 3.0}))) == (Size{2.0, 3.0}),
           "a size");
    expect(std::get<Insets>(*property_default_value(PropertyDefault::insets(Insets{1.0, 2.0, 3.0, 4.0}))) ==
               (Insets{1.0, 2.0, 3.0, 4.0}),
           "insets");
    expect(std::get<Color>(*property_default_value(PropertyDefault::color(Color::rgba(1, 2, 3)))) ==
               Color::rgba(1, 2, 3),
           "a colour");
    expect(std::get<ImageId>(*property_default_value(PropertyDefault::image(ImageId{4U}))) == ImageId{4U}, "an image");
}

void test_enumeration_traits_round_trip() {
    const std::shared_ptr<const PropertyEnumDescriptor> choices = probe_enumeration();
    expect(choices == probe_enumeration(), "the choice set is made once");
    const BindingValue high = enumeration_value_to_binding(ProbeLevel::high, choices);
    expect(std::get<PropertyEnumValue>(high).name == "high", "a value becomes its named choice");
    const ProbeLevel back = enumeration_value_from_binding<ProbeLevel>(high);
    expect(back == ProbeLevel::high, "the named choice becomes the value");
}

void test_bounds() {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double infinity = std::numeric_limits<double>::infinity();
    const std::optional<double> unknown{};
    const PropertyRangeBounds between = *PropertyRange::between(1.0, 64.0).bounds();
    expect(!between.none.has_value(), "a range other than an index has no none");
    expect(value_within_bounds(between, 1.0, unknown, unknown) &&
               value_within_bounds(between, 64.0, unknown, unknown),
           "between includes its bounds");
    expect(!value_within_bounds(between, 0.0, unknown, unknown) &&
               !value_within_bounds(between, 65.0, unknown, unknown),
           "between excludes min - 1 and max + 1");
    expect(!value_within_bounds(between, nan, unknown, unknown) &&
               !value_within_bounds(between, infinity, unknown, unknown),
           "NaN and infinity are never in bounds");
    const PropertyRangeBounds positive = *PropertyRange::positive().bounds();
    expect(!value_within_bounds(positive, 0.0, unknown, unknown) &&
               value_within_bounds(positive, 1e-300, unknown, unknown),
           "positive excludes zero only");
    const PropertyRangeBounds angle = *PropertyRange::from_below(0.0, 360.0).bounds();
    expect(!value_within_bounds(angle, 360.0, unknown, unknown) &&
               value_within_bounds(angle, 359.5, unknown, unknown),
           "from_below excludes its maximum");
    const PropertyRangeBounds index = *PropertyRange::index_below("items", -1.0).bounds();
    expect(index.none == std::optional<double>(-1.0), "index_below states its none");
    expect(value_within_bounds(index, -1.0, unknown, 0.0), "none is in range with no items");
    expect(value_within_bounds(index, 2.0, unknown, 3.0) && !value_within_bounds(index, 3.0, unknown, 3.0),
           "an index stays below its count");
    expect(!value_within_bounds(index, -2.0, unknown, 3.0), "a negative index other than none is out of range");
    expect(value_within_bounds(index, 7.0, unknown, unknown), "an unknown count leaves the bound unchecked");
    const PropertyRangeBounds within = *PropertyRange::within("minimum", "maximum").bounds();
    expect(value_within_bounds(within, 5.0, 0.0, 10.0) && value_within_bounds(within, 10.0, 0.0, 10.0),
           "within includes both bounding values");
    expect(!value_within_bounds(within, -1.0, 0.0, 10.0) && !value_within_bounds(within, 11.0, 0.0, 10.0),
           "within excludes values past either");
}

const PropertyDescriptor& entry_descriptor(const Component& owner, std::string_view name) {
    const PropertyEntry* entry = find_property_entry(owner, name);
    expect(entry != nullptr, "the table has the property");
    const PropertyDescriptor& descriptor = (*entry).describe();
    return descriptor;
}

const PropertyDescriptor& child_entry_descriptor(const Control& container, std::string_view name) {
    for (const ChildPropertyEntry& entry : container.child_property_table()) {
        if (entry.name == name) {
            const PropertyDescriptor& descriptor = entry.describe();
            return descriptor;
        }
    }
    std::cerr << "property spec failure: no child property " << name << '\n';
    std::exit(EXIT_FAILURE);
}

void test_stock_tables_declare_ranges() {
    const std::shared_ptr<Badge> badge = make_control<Badge>(StableId("spec.badge"));
    const PropertyDescriptor& maximum = entry_descriptor(*badge, "maximum");
    expect(maximum.range.bounds() != nullptr && (*maximum.range.bounds()).minimum == 1.0,
           "Badge.maximum is at least 1");
    const PropertyDescriptor& count = entry_descriptor(*badge, "count");
    expect(count.range.bounds() != nullptr && (*count.range.bounds()).minimum == 0.0 &&
               (*count.range.bounds()).maximum == 4294967295.0,
           "Badge.count's range is its std::uint32_t");
    expect(std::get<std::uint64_t>(*maximum.default_value) == 99U, "the generated spec keeps its default");

    const std::shared_ptr<ValueBar> bar = make_control<ValueBar>(StableId("spec.value-bar"));
    const PropertyDescriptor& precision = entry_descriptor(*bar, "precision");
    expect(precision.range.bounds() != nullptr && (*precision.range.bounds()).maximum == 12.0,
           "ValueBar.precision is 0 to 12");

    const std::shared_ptr<Wizard> wizard = make_control<Wizard>(StableId("spec.wizard"));
    const PropertyDescriptor& page = entry_descriptor(*wizard, "current_page");
    expect(page.range.bounds() != nullptr && (*page.range.bounds()).maximum_property == "pages",
           "Wizard.current_page is an index below its pages");

    const std::shared_ptr<TableLayoutPanelCompat> table =
        make_control<TableLayoutPanelCompat>(StableId("spec.table"));
    const PropertyDescriptor& span = child_entry_descriptor(*table, "column_span");
    expect(span.range.bounds() != nullptr && (*span.range.bounds()).maximum == 64.0, "a child span is 1 to 64");

    const std::shared_ptr<Panel> panel = make_control<Panel>(StableId("spec.panel"));
    const PropertyDescriptor& width = entry_descriptor(*panel, "active_border_width");
    expect(width.range.bounds() != nullptr && (*width.range.bounds()).minimum_exclusive &&
               (*width.range.bounds()).maximum == 8.0,
           "Control.active_border_width is above 0 and at most 8");
}

} // namespace

int main() {
    test_spec_builds_the_descriptor();
    test_default_forms();
    test_enumeration_traits_round_trip();
    test_bounds();
    test_stock_tables_declare_ranges();
    std::cout << "property spec tests passed\n";
    return EXIT_SUCCESS;
}
