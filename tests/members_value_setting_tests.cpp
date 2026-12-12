// The Windows Forms members of the value-setting family (RangeControl,
// TrackBar, ValueBar, NumericUpDown, DomainUpDown), each held to its
// documented behavior: every type's property table
// (tests/support/member_contracts.hpp), TrackBar's mouse events by click
// style, then the members whose behavior is their own. From the member
// manifest's untested rows (manifests/members.json). The protected
// On<Property>Changed hooks and the up-down boxes' edit hooks are reached
// only through the writes and edits that call them.

#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/domain_up_down.hpp"
#include "gui_forms/controls/numeric_up_down.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/range_control.hpp"
#include "gui_forms/controls/track_bar.hpp"
#include "gui_forms/controls/value_bar.hpp"
#include "gui_forms/value/value.hpp"
#include "gui_forms/window/window.hpp"
#include "support/member_contracts.hpp"
#include "support/named_callbacks.hpp"

#include <cmath>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace gui_forms;
using test_support::check_mouse_events_by_click_style;
using test_support::check_property_table;
using test_support::require_contract;

bool near(double left, double right) {
    return std::fabs(left - right) < 1e-9;
}

bool contains(Rect outer, Rect inner) {
    return inner.x >= outer.x && inner.y >= outer.y && inner.x + inner.width <= outer.x + outer.width &&
           inner.y + inner.height <= outer.y + outer.height;
}

// Each table through its own type's static accessor (called on an
// instance, so the call names the type it belongs to), over its base's.
void property_tables() {
    std::shared_ptr<RangeControl> range = make_control<RangeControl>(StableId("members.range"));
    check_property_table(*range, (*range).range_control_property_entries(), Control::control_property_entries(),
                         "RangeControl");
    std::shared_ptr<TrackBar> track = make_control<TrackBar>(StableId("members.track"));
    check_property_table(*track, (*track).track_bar_property_entries(), RangeControl::range_control_property_entries(),
                         "TrackBar");
    std::shared_ptr<ValueBar> bar = make_control<ValueBar>(StableId("members.bar"));
    check_property_table(*bar, (*bar).value_bar_property_entries(), RangeControl::range_control_property_entries(),
                         "ValueBar");
    std::shared_ptr<NumericUpDown> numeric = make_control<NumericUpDown>(StableId("members.numeric"));
    check_property_table(*numeric, (*numeric).numeric_up_down_property_entries(), Panel::panel_property_entries(),
                         "NumericUpDown");
    std::shared_ptr<DomainUpDown> domain = make_control<DomainUpDown>(StableId("members.domain"));
    check_property_table(*domain, (*domain).domain_up_down_property_entries(), Panel::panel_property_entries(),
                         "DomainUpDown");
}

void mouse_events() {
    check_mouse_events_by_click_style(make_control<TrackBar>(StableId("members.mouse.track")), "TrackBar");
}

// RangeControl::increment moves the value by delta, clamped to the range,
// raising value_changed with the new value; a non-finite delta is refused.
void range_control_increment() {
    std::shared_ptr<RangeControl> range = make_control<RangeControl>(StableId("members.increment"));
    (*range).set_range(0.0, 10.0);
    (*range).value = 4.0;
    std::vector<double> changes;
    const SubscriptionToken token =
        (*range).value_changed().subscribe(test_support::PushBack<std::vector<double>, double>(changes));
    (*range).increment(3.0);
    require_contract(near((*range).value.read(), 7.0) && changes.size() == 1U && near(changes[0], 7.0),
                     "increment adds delta and raises value_changed once");
    (*range).increment(-20.0);
    require_contract(near((*range).value.read(), 0.0), "increment clamps to the minimum");
    (*range).increment(25.0);
    require_contract(near((*range).value.read(), 10.0), "increment clamps to the maximum");
    bool refused = false;
    try {
        (*range).increment(std::numeric_limits<double>::quiet_NaN());
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require_contract(refused && near((*range).value.read(), 10.0), "a non-finite delta is refused, changing nothing");
}

// RangeControl::unbind ends the model's hold: the control keeps its value
// when the model changes afterwards.
void range_control_unbind() {
    std::shared_ptr<RangeControl> range = make_control<RangeControl>(StableId("members.unbind"));
    (*range).set_range(0.0, 10.0);
    Value<double> model(2.0);
    (*range).bind(model);
    model.set(5.0);
    require_contract(near((*range).value.read(), 5.0), "a bound control follows its model");
    (*range).unbind();
    model.set(8.0);
    require_contract(near((*range).value.read(), 5.0), "an unbound control keeps its value");
}

// TrackBar::ticks_bounds lies inside the control.
void track_bar_ticks_bounds() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("members.ticks.root"));
    std::shared_ptr<TrackBar> track = make_control<TrackBar>(StableId("members.ticks.track"));
    (*track).set_requested_bounds({10.0, 10.0, 200.0, 45.0});
    (*root).add_child(track);
    Window window(root, {240.0, 80.0});
    window.perform_layout();
    const Rect local{0.0, 0.0, 200.0, 45.0};
    require_contract(contains(local, (*track).ticks_bounds()), "the tick band lies inside the track bar");
}

// ValueBar's user edits: step_by, negate and reset_to_default each commit
// within the hard range and raise value_committed only when the value
// changed; the field style's arrows lie inside the bar, and the fill style
// has none.
void value_bar_edits() {
    std::shared_ptr<ValueBar> bar = make_control<ValueBar>(StableId("members.edits"));
    (*bar).set_range(-10.0, 10.0);
    (*bar).value = 2.0;
    (*bar).default_value = 1.0;
    std::vector<double> commits;
    const SubscriptionToken token =
        (*bar).value_committed().subscribe(test_support::PushBack<std::vector<double>, double>(commits));
    require_contract((*bar).step_by(3.0) && near((*bar).value.read(), 5.0), "step_by adds delta");
    require_contract((*bar).step_by(30.0) && near((*bar).value.read(), 10.0), "step_by clamps to the hard range");
    require_contract(!(*bar).step_by(1.0), "a step that changes nothing reports false");
    require_contract((*bar).negate() && near((*bar).value.read(), -10.0), "negate flips the sign");
    require_contract((*bar).reset_to_default() && near((*bar).value.read(), 1.0), "reset_to_default restores default_value");
    require_contract(!(*bar).reset_to_default(), "resetting at the default reports false");
    require_contract(commits.size() == 4U && near(commits.back(), 1.0), "value_committed follows each change, only changes");

    std::shared_ptr<Panel> root = make_control<Panel>(StableId("members.edits.root"));
    (*bar).set_requested_bounds({10.0, 10.0, 200.0, 28.0});
    (*root).add_child(bar);
    Window window(root, {240.0, 60.0});
    (*bar).presentation = ValueBarStyle::fill;
    window.perform_layout();
    require_contract((*bar).increment_bounds().width <= 0.0, "the fill style has no arrows");
    (*bar).presentation = ValueBarStyle::field;
    window.perform_layout();
    const Rect local{0.0, 0.0, 200.0, 28.0};
    require_contract((*bar).increment_bounds().width > 0.0 && contains(local, (*bar).increment_bounds()),
                     "the field style's arrows lie inside the bar");
    require_contract(contains(local, (*bar).content_bounds()), "the content area lies inside the bar");
}

} // namespace

int main() {
    try {
        property_tables();
        mouse_events();
        range_control_increment();
        range_control_unbind();
        track_bar_ticks_bounds();
        value_bar_edits();
    } catch (const std::exception& failure) {
        std::cerr << "members_value_setting_tests: " << failure.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "members_value_setting_tests: property tables, mouse events, increment, unbind, ticks, edits\n";
    return EXIT_SUCCESS;
}
