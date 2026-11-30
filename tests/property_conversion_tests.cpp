// The one property-value conversion path (STXC H1; ledger B10): type() and
// as_type on a cell, and the free as_type on any BindingValue, give the
// same results; a tag conversion of a binding value is an explicit result
// (no form, or outside a narrower type, is empty); and the sites moved onto
// as_type keep their behaviour (Control's registered setters, ComboBox's
// selected index by name).
#include "gui_forms/binding/property_type/property_type.hpp"
#include "gui_forms/binding/type_tag/type_tag.hpp"
#include "gui_forms/binding/value/binding_value.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/combo_box.hpp"
#include "gui_forms/controls/panel.hpp"

#include <cmath>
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
    std::cerr << "property conversion failure: " << message << '\n';
    std::exit(EXIT_FAILURE);
}

BindingValue text(const char* written) {
    const BindingValue value{std::string(written)};
    return value;
}

// The owner's three forms (STXC H1's Done-when): a property converted to
// its own type, a tag conversion, and a runtime conversion with its
// optional result.
void test_cell_forms() {
    const std::shared_ptr<Panel> panel = make_control<Panel>(StableId("conversion.panel"));
    (*panel).visible = false;
    const std::optional<BindingValue> same = (*panel).visible.as_type((*panel).visible.type());
    expect(same.has_value() && *same == BindingValue{false}, "a property converts to its own type");
    const std::string shown = (*panel).visible.as_type(types::string);
    expect(shown == binding_value_to_string(BindingValue{false}), "the tag conversion gives the value as text");
    const PropertyType text_type{BindingValueKind::text, false, nullptr};
    const std::optional<BindingValue> as_text = (*panel).visible.as_type(text_type);
    expect(as_text.has_value() && std::holds_alternative<std::string>(*as_text),
           "the runtime conversion to text has a result");
    const PropertyType point_type{BindingValueKind::point, false, nullptr};
    expect(!(*panel).visible.as_type(point_type).has_value(), "a Boolean has no point form: the result is empty");
}

// The free form agrees with the cell's, value for value.
void test_free_form_agrees_with_the_cell() {
    const std::shared_ptr<Panel> panel = make_control<Panel>(StableId("conversion.agree"));
    (*panel).visible = true;
    const PropertyType kinds[] = {
        PropertyType{BindingValueKind::boolean, false, nullptr},
        PropertyType{BindingValueKind::signed_integer, false, nullptr},
        PropertyType{BindingValueKind::number, false, nullptr},
        PropertyType{BindingValueKind::text, false, nullptr},
        PropertyType{BindingValueKind::point, false, nullptr},
    };
    for (const PropertyType& kind : kinds) {
        const std::optional<BindingValue> from_cell = (*panel).visible.as_type(kind);
        const std::optional<BindingValue> from_value = as_type(BindingValue{true}, kind);
        expect(from_cell == from_value, "the free as_type and the cell's give the same result");
        const std::optional<BindingValue> converted = convert_to_property_type(BindingValue{true}, kind);
        expect(from_value == converted, "the free as_type is convert_to_property_type");
    }
}

// A tag conversion of a binding value: every one can fail, and says so.
void test_free_tag_conversions() {
    const std::optional<bool> flag = as_type(text("true"), types::boolean);
    expect(flag.has_value() && *flag, "text true reads as a Boolean");
    expect(!as_type(text("maybe"), types::boolean).has_value(), "text that is no Boolean is empty");
    const std::optional<std::int32_t> count = as_type(text("12"), types::int32);
    expect(count.has_value() && *count == 12, "text 12 reads as an int32");
    const std::int64_t past_int32 = std::int64_t{std::numeric_limits<std::int32_t>::max()} + 1;
    expect(!as_type(BindingValue{past_int32}, types::int32).has_value(), "a value outside int32 is empty, not thrown");
    expect(as_type(BindingValue{past_int32}, types::int64) == std::optional<std::int64_t>{past_int32},
           "the same value fits int64");
    expect(!as_type(BindingValue{std::uint64_t{300}}, TypeTag<std::uint8_t>{}).has_value(),
           "300 is no uint8 channel");
    expect(as_type(BindingValue{std::uint64_t{200}}, TypeTag<std::uint8_t>{}) == std::optional<std::uint8_t>{200},
           "200 is a uint8 channel");
    expect(!as_type(BindingValue{std::int64_t{-1}}, types::uint32).has_value(), "a negative value is no uint32");
    expect(!as_type(BindingValue{std::numeric_limits<double>::quiet_NaN()}, types::float64).has_value(),
           "NaN is no number");
    expect(!as_type(BindingValue{}, types::float64).has_value(), "null is no number");
    const std::optional<double> number = as_type(text("2.5"), types::float64);
    expect(number.has_value() && *number == 2.5, "text 2.5 reads as a number");
    const std::optional<std::string> written = as_type(BindingValue{std::int64_t{7}}, types::string);
    expect(written == std::optional<std::string>{binding_value_to_string(BindingValue{std::int64_t{7}})},
           "a number reads as its text");
}

// Sites moved onto as_type keep their behaviour.
void test_moved_sites() {
    const std::shared_ptr<Panel> panel = make_control<Panel>(StableId("conversion.sites"));
    (*panel).set_property_value("visible", text("false"));
    expect(!(*panel).visible.read(), "visible written as text reads as a Boolean");
    bool refused = false;
    try {
        (*panel).set_property_value("enabled", text("sometimes"));
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    expect(refused, "a value with no Boolean form is refused");

    const std::shared_ptr<ComboBox> combo = make_control<ComboBox>(StableId("conversion.combo"));
    (*combo).items = {"one", "two", "three"};
    (*combo).set_property_value("selected_index", text("2"));
    expect((*combo).property_value("selected_index") == std::optional<BindingValue>{BindingValue{std::int64_t{2}}},
           "the selected index written as text");
    (*combo).set_property_value("selected_index", BindingValue{std::int64_t{-1}});
    expect((*combo).property_value("selected_index") == std::optional<BindingValue>{BindingValue{std::int64_t{-1}}},
           "-1 clears the selection");
    refused = false;
    try {
        (*combo).set_property_value("selected_index", text("second"));
    } catch (const std::exception&) {
        refused = true;
    }
    expect(refused, "text that is no index is refused");
}

} // namespace

int main() {
    test_cell_forms();
    test_free_form_agrees_with_the_cell();
    test_free_tag_conversions();
    test_moved_sites();
    std::cout << "property conversion tests passed\n";
    return EXIT_SUCCESS;
}
