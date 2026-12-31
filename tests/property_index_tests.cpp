// Index properties as sane-by-construction value types (STXC wave 2, after
// H2): RequestedIndex resolves only against a count, so no read indexes
// past the end; SelectionIndex cannot hold a value below -1; both keep the
// binding forms of the plain integers they replace; PropertyRange's
// requested_index admits a position past the count (the type makes it
// sane); and the converted properties (PlotSeriesItem.x_axis and y_axis,
// LookupComboBox.display_column, ComboBox.selected_index by name) behave
// as before.
#include "gui_forms/binding/property_index/property_index.hpp"
#include "gui_forms/binding/property_range/property_range.hpp"
#include "gui_forms/binding/property_table/property_table.hpp"
#include "gui_forms/binding/property_type/property_type.hpp"
#include "gui_forms/binding/value/binding_value.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/combo_box.hpp"
#include "gui_forms/controls/lookup_combo_box.hpp"
#include "gui_forms/controls/plot_series_item.hpp"

#include <stxlib/optional.hpp>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>

namespace {

using namespace gui_forms;

void expect(const bool condition, const std::string_view message) {
    if (condition) return;
    std::cerr << "property index failure: " << message << '\n';
    std::exit(EXIT_FAILURE);
}

// The shapes, at compile time.
static_assert(RequestedIndex{2U}.within_or_first(3U) == 2U, "a position inside the count is itself");
static_assert(RequestedIndex{3U}.within_or_first(3U) == 0U, "a position past the count reads as the first");
static_assert(!RequestedIndex{3U}.within(3U).present(), "a position past the count has no index");
static_assert(RequestedIndex{1U}.within(3U).value_or(0U) == 1U, "within gives the position as an index");
static_assert(RequestedIndex{} == RequestedIndex{0U}, "the default request is the first position");
static_assert(detail::total_property_conversion<RequestedIndex, std::uint32_t> &&
                  detail::total_property_conversion<RequestedIndex, std::uint64_t> &&
                  detail::total_property_conversion<RequestedIndex, std::int64_t>,
              "a requested index reads as its number through as_type's tag form");
static_assert(!detail::total_property_conversion<RequestedIndex, std::int32_t>,
              "a narrowing read of a requested index is not total, as for any uint32");
static_assert(detail::total_property_conversion<SelectionIndex, std::int64_t> &&
                  !detail::total_property_conversion<SelectionIndex, std::uint64_t>,
              "a selection index reads as its int64 through as_type's tag form");
static_assert(!SelectionIndex::from_number(-2).present(), "nothing below -1 is a selection index");
static_assert(!SelectionIndex::from_number(-1).value_or(SelectionIndex::of(0U)).selected(), "-1 is no selection");
static_assert(SelectionIndex::from_number(5).value_or(SelectionIndex::none()).index().value_or(0U) == 5U, "a non-negative number is that index");
static_assert(SelectionIndex::of(0U) != SelectionIndex::none(), "index 0 is not none");

void test_binding_forms() {
    const PropertyType requested = PropertyValueTraits<RequestedIndex>::type();
    expect(requested.kind == BindingValueKind::unsigned_integer && !requested.nullable,
           "a requested index's binding form is the unsigned integer it replaces");
    const BindingValue seven = PropertyValueTraits<RequestedIndex>::to_binding(RequestedIndex{7U});
    expect(seven == BindingValue{std::uint64_t{7U}}, "a requested index binds as its position");
    expect(PropertyValueTraits<RequestedIndex>::from_binding(seven) == RequestedIndex{7U},
           "a requested index round-trips");
    const BindingValue wide{std::uint64_t{std::numeric_limits<std::uint32_t>::max()} + 1U};
    expect(!as_type(wide, types::requested_index).has_value(), "a position past uint32 has no requested form");

    const PropertyType selection = PropertyValueTraits<SelectionIndex>::type();
    expect(selection.kind == BindingValueKind::signed_integer && !selection.nullable,
           "a selection index's binding form is a signed integer, -1 for none");
    expect(PropertyValueTraits<SelectionIndex>::to_binding(SelectionIndex::none()) == BindingValue{std::int64_t{-1}},
           "none binds as -1");
    expect(detail::convert_property_total<std::int64_t>(SelectionIndex::none()) == -1,
           "none's raw read is -1 (the tag conversion a cell's as_type uses)");
    expect(detail::convert_property_total<std::int64_t>(SelectionIndex::of(5U)) == 5,
           "an index's raw read is that index");
    expect(detail::convert_property_total<std::uint32_t>(RequestedIndex{4U}) == 4U,
           "a request's raw read is the position as written");
    const std::optional<SelectionIndex> two = as_type(BindingValue{std::int64_t{2}}, types::selection_index);
    expect(two.has_value() && *two == SelectionIndex::of(2U), "2 reads as index 2");
    expect(!as_type(BindingValue{std::int64_t{-2}}, types::selection_index).has_value(),
           "-2 has no selection form: the result is empty");
    bool refused = false;
    try {
        static_cast<void>(PropertyValueTraits<SelectionIndex>::from_binding(BindingValue{std::int64_t{-5}}));
    } catch (const std::out_of_range&) {
        refused = true;
    }
    expect(refused, "from_binding refuses a number below -1");
}

void test_requested_range() {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const std::optional<double> unknown{};
    const PropertyRange range = PropertyRange::requested_index("x_axes");
    expect(range.declared() && range.bounds() != nullptr, "a requested index declares its range");
    const PropertyRangeBounds bounds = *range.bounds();
    expect(bounds.read_against_count && bounds.maximum_property == "x_axes", "the range names its count");
    expect(value_within_bounds(bounds, 1.0, unknown, 2.0), "a position inside the count is in range");
    expect(value_within_bounds(bounds, 9.0, unknown, 2.0), "a position past the count is sane: it reads the first");
    expect(!value_within_bounds(bounds, -1.0, unknown, 2.0), "a negative position is out of range");
    expect(!value_within_bounds(bounds, nan, unknown, 2.0), "NaN is out of range");
    const PropertyRangeBounds index = *PropertyRange::index_below("items", -1.0).bounds();
    expect(!index.read_against_count && !value_within_bounds(index, 9.0, unknown, 2.0),
           "an index_below range still excludes a value past its count");
}

const PropertyDescriptor& entry_descriptor(const Component& owner, std::string_view name) {
    const PropertyEntry* entry = find_property_entry(owner, name);
    expect(entry != nullptr, "the table has the property");
    const PropertyDescriptor& descriptor = (*entry).describe();
    return descriptor;
}

void test_converted_properties() {
    const std::shared_ptr<PlotSeriesItem> series = make_control<PlotSeriesItem>(StableId("index.series"));
    (*series).x_axis = std::uint32_t{3U};
    expect((*series).x_axis.read() == RequestedIndex{3U}, "a plain number written to x_axis is a request");
    expect((*series).x_axis.read().within_or_first(2U) == 0U, "x_axis past the axes reads the first");
    expect((*series).x_axis.as_type(types::uint32) == 3U, "x_axis's raw read goes through as_type");
    expect((*series).x_axis.as_type(types::string) == "3", "x_axis reads as text like any uint32");
    const std::optional<BindingValue> as_double = (*series).x_axis.as_type(PropertyValueTraits<double>::type());
    expect(as_double == std::optional<BindingValue>{BindingValue{3.0}}, "the PropertyType form works too");
    (*series).set_property_value("y_axis", BindingValue{std::uint64_t{5U}});
    expect((*series).property_value("y_axis") == std::optional<BindingValue>{BindingValue{std::uint64_t{5U}}},
           "y_axis by name keeps its unsigned form");
    const PropertyDescriptor& x_axis = entry_descriptor(*series, "x_axis");
    expect(x_axis.range.bounds() != nullptr && (*x_axis.range.bounds()).read_against_count,
           "PlotSeriesItem.x_axis declares a requested index");

    const std::shared_ptr<LookupComboBox> lookup = make_control<LookupComboBox>(StableId("index.lookup"));
    (*lookup).display_column = std::uint32_t{4U};
    expect(!(*lookup).display_column.read().within(2U).present(), "a column the rows lack has no index");
    const PropertyDescriptor& column = entry_descriptor(*lookup, "display_column");
    expect(column.range.bounds() != nullptr && (*column.range.bounds()).maximum_property == "columns" &&
               (*column.range.bounds()).read_against_count,
           "LookupComboBox.display_column declares a requested index into its columns");

    const std::shared_ptr<ComboBox> combo = make_control<ComboBox>(StableId("index.combo"));
    (*combo).items = {"one", "two"};
    (*combo).set_property_value("selected_index", BindingValue{std::int64_t{1}});
    expect((*combo).selected_index.read() == stxlib::Optional<std::size_t>::of(1U), "1 selects the second item");
    bool refused = false;
    try {
        (*combo).set_property_value("selected_index", BindingValue{std::int64_t{-2}});
    } catch (const std::out_of_range&) {
        refused = true;
    }
    expect(refused, "-2 is refused at the door");
    expect((*combo).property_value("selected_index") == std::optional<BindingValue>{BindingValue{std::int64_t{1}}},
           "a refused write leaves the selection");
    (*combo).set_property_value("selected_index", BindingValue{std::int64_t{-1}});
    expect(!(*combo).selected_index.read().present(), "-1 clears the selection");
}

} // namespace

int main() {
    test_binding_forms();
    test_requested_range();
    test_converted_properties();
    std::cout << "property index tests passed\n";
    return EXIT_SUCCESS;
}
