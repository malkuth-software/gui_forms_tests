// The Windows Forms members of the command family (ButtonBase, Button,
// CheckBox, RadioButton, LinkLabel, ToggleSwitch), each held to its
// documented behavior: every type's property table and its mouse events by
// click style (tests/support/member_contracts.hpp), then the members whose
// behavior is their own. From the member manifest's untested rows
// (manifests/members.json). The protected On<Property>Changed hooks of the
// final classes and Button::notify_default are reached only through the
// writes and the window that call them, which the type tests cover.

#include "gui_forms/commands/command/command.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/button_base.hpp"
#include "gui_forms/controls/check_box.hpp"
#include "gui_forms/controls/link_label.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/radio_button.hpp"
#include "gui_forms/controls/toggle_switch.hpp"
#include "gui_forms/value/value.hpp"
#include "gui_forms/window/window.hpp"
#include "support/member_contracts.hpp"

#include <cmath>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>

namespace {

using namespace gui_forms;
using test_support::check_mouse_events_by_click_style;
using test_support::check_property_table;
using test_support::require_contract;

bool near(double left, double right) {
    return std::fabs(left - right) < 1e-9;
}

// Each table through its own type's static accessor (called on an
// instance, so the call names the type it belongs to), over its base's.
void property_tables() {
    std::shared_ptr<Button> button = make_control<Button>(StableId("members.button"), "OK");
    check_property_table(*button, (*button).button_base_property_entries(), Control::control_property_entries(),
                         "ButtonBase");
    check_property_table(*button, (*button).button_property_entries(), ButtonBase::button_base_property_entries(),
                         "Button");
    std::shared_ptr<CheckBox> check = make_control<CheckBox>(StableId("members.check"), "Check");
    check_property_table(*check, (*check).check_box_property_entries(), ButtonBase::button_base_property_entries(),
                         "CheckBox");
    std::shared_ptr<RadioButton> radio = make_control<RadioButton>(StableId("members.radio"), "Radio");
    check_property_table(*radio, (*radio).radio_button_property_entries(), ButtonBase::button_base_property_entries(),
                         "RadioButton");
    std::shared_ptr<ToggleSwitch> toggle = make_control<ToggleSwitch>(StableId("members.toggle"), "Toggle");
    check_property_table(*toggle, (*toggle).toggle_switch_property_entries(),
                         ButtonBase::button_base_property_entries(), "ToggleSwitch");
}

void mouse_events() {
    check_mouse_events_by_click_style(make_control<Button>(StableId("members.mouse.button"), "OK"), "Button");
    check_mouse_events_by_click_style(make_control<CheckBox>(StableId("members.mouse.check"), "Check"), "CheckBox");
    check_mouse_events_by_click_style(make_control<RadioButton>(StableId("members.mouse.radio"), "Radio"), "RadioButton");
    check_mouse_events_by_click_style(make_control<LinkLabel>(StableId("members.mouse.link"), "Link"), "LinkLabel");
    check_mouse_events_by_click_style(make_control<ToggleSwitch>(StableId("members.mouse.toggle"), "Toggle"),
                                      "ToggleSwitch");
}

// ButtonBase's overrides each clear back to the theme's: the style, the
// visual recipes and the image.
void button_base_clears() {
    std::shared_ptr<Button> button = make_control<Button>(StableId("members.clears"), "OK");
    require_contract(!(*button).has_style_override(), "a new button has no style override");
    (*button).set_style(BasicControlStyle{});
    require_contract((*button).has_style_override(), "set_style records an override");
    (*button).clear_style();
    require_contract(!(*button).has_style_override(), "clear_style returns to the theme's style");
    (*button).clear_style();
    require_contract(!(*button).has_style_override(), "clearing no override changes nothing");

    require_contract(!(*button).visual_recipes_override().has_value(), "a new button has no recipe override");
    (*button).set_visual_recipes(ControlStateRecipes{});
    require_contract((*button).visual_recipes_override().has_value(), "set_visual_recipes records an override");
    (*button).clear_visual_recipes();
    require_contract(!(*button).visual_recipes_override().has_value(), "clear_visual_recipes returns to the theme's");

    (*button).clear_image();
    require_contract((*button).image.read() == ImageId{}, "clear_image leaves no image");
}

// focused_visual is whether the button holds the window's focus.
void button_base_focused_visual() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("members.focus.root"));
    std::shared_ptr<Button> button = make_control<Button>(StableId("members.focus.ok"), "OK");
    (*button).set_requested_bounds({10.0, 10.0, 100.0, 30.0});
    (*root).add_child(button);
    Window window(root, {200.0, 60.0});
    window.perform_layout();
    require_contract(!(*button).focused_visual(), "an unfocused button draws no focus");
    require_contract(window.request_focus(button), "the window focuses the button");
    require_contract((*button).focused_visual(), "the focused button draws its focus");
}

// The danger glow's pulse: a raised cosine from the full face at the start
// of each period to danger_glow_floor half way.
void button_danger_glow_level() {
    std::shared_ptr<Button> button = make_control<Button>(StableId("members.glow"), "Delete");
    require_contract(near((*button).danger_glow_level(FrameInterval{}), 1.0), "the pulse starts at the full face");
    require_contract(near((*button).danger_glow_level(Button::danger_glow_period / 2), Button::danger_glow_floor),
                     "half a period in, the face is at the floor");
    require_contract(near((*button).danger_glow_level(Button::danger_glow_period), 1.0),
                     "a whole period in, the face is full again");
    const double quarter = (*button).danger_glow_level(Button::danger_glow_period / 4);
    require_contract(quarter > Button::danger_glow_floor && quarter < 1.0, "between, the face lies between the two");
}

// CheckBox::unbind ends the model's hold: the box keeps its state when the
// model changes afterwards.
void check_box_unbind() {
    std::shared_ptr<CheckBox> check = make_control<CheckBox>(StableId("members.unbind"), "Check");
    Value<bool> model(false);
    (*check).bind(model);
    model.set(true);
    require_contract((*check).checked.read(), "a bound box follows its model");
    (*check).unbind();
    model.set(false);
    require_contract((*check).checked.read(), "an unbound box keeps its state");
}

// ButtonBase::unbind_command ends the command's hold: the button keeps its
// own enabled state when the command's changes.
void button_base_unbind_command() {
    std::shared_ptr<Button> button = make_control<Button>(StableId("members.command"), "Save");
    Command command("members.save", "Save");
    (*button).bind(command);
    require_contract((*button).command_connected(), "bind connects the command");
    command.set_enabled(false);
    require_contract(!(*button).enabled.read(), "a bound button follows its command's enabled state");
    (*button).unbind_command();
    require_contract(!(*button).command_connected(), "unbind_command disconnects it");
    command.set_enabled(true);
    require_contract(!(*button).enabled.read(), "an unbound button keeps its own enabled state");
}

} // namespace

int main() {
    try {
        property_tables();
        mouse_events();
        button_base_clears();
        button_base_focused_visual();
        button_danger_glow_level();
        check_box_unbind();
        button_base_unbind_command();
    } catch (const std::exception& failure) {
        std::cerr << "members_commands_tests: " << failure.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "members_commands_tests: property tables, mouse events by click style, clears, focus, glow, unbind\n";
    return EXIT_SUCCESS;
}
