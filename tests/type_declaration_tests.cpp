// Type declarations (structure refactor S2, CONTROL_SIZE.md option a): a
// control type's declarations (follows the framework's states, paints its
// declared parts, outsets follow the window, declines enablement
// following) live in one table keyed by the type, not in each control.
//
// - Declared: Button follows the framework's states, paints its declared
//   parts and declines enablement following.
// - Own type: a class derived from Button answers for its own type; one
//   that declares nothing follows nothing, one that follows without
//   declining follows enablement, one that declines does not.
// - Shared: every control of a type gives the same answers, and a derived
//   type's declarations leave its base's answers alone.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/tracker/record/record.hpp"
#include "src/core/control/control/control_tree_access.hpp"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <string_view>
#include <typeinfo>
#include <utility>

namespace {
using namespace gui_forms;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_type_declaration_tests: " << message << '\n';
    std::exit(1);
}

// A button type that declares nothing of its own.
class PlainButton final : public Button {
public:
    explicit PlainButton(StableId stable_id) : Button(std::move(stable_id), "Plain") {}
};

// A button type that follows the framework's states and keeps enablement
// as a remembered variant.
class FollowingButton final : public Button {
public:
    explicit FollowingButton(StableId stable_id) : Button(std::move(stable_id), "Follow") {
        follow_framework_states(typeid(FollowingButton));
    }
};

// A button type that follows and declines enablement following, as Button.
class DecliningButton final : public Button {
public:
    explicit DecliningButton(StableId stable_id) : Button(std::move(stable_id), "Decline") {
        follow_framework_states(typeid(DecliningButton));
        decline_enablement_following();
    }
};

const detail::tracker::TypeConstants& constants_of(const Control& control) {
    return detail::ControlTreeAccess::type_constants(control);
}

void test_button_declarations() {
    const std::shared_ptr<Button> button = make_control<Button>(StableId("declared.button"), "Button");
    const detail::tracker::TypeConstants& constants = constants_of(*button);
    require(constants.follows_framework_states, "Button follows the framework's states");
    require(constants.paints_declared_parts, "Button paints its declared parts");
    require(!constants.follows_enablement, "Button declines enablement following");
}

void test_derived_types_answer_for_themselves() {
    const std::shared_ptr<PlainButton> plain = make_control<PlainButton>(StableId("own.plain"));
    require(!constants_of(*plain).follows_framework_states, "a type that declares nothing follows nothing");
    require(!constants_of(*plain).paints_declared_parts, "a type that declares nothing paints no declared parts");
    require(!constants_of(*plain).follows_enablement, "a type that declares nothing follows no enablement");

    const std::shared_ptr<FollowingButton> following = make_control<FollowingButton>(StableId("own.following"));
    require(constants_of(*following).follows_framework_states, "a following type follows");
    require(constants_of(*following).follows_enablement, "a following type that never declined follows enablement");

    const std::shared_ptr<DecliningButton> declining = make_control<DecliningButton>(StableId("own.declining"));
    require(constants_of(*declining).follows_framework_states, "a declining type follows");
    require(!constants_of(*declining).follows_enablement, "a declining type follows no enablement");
}

void test_answers_are_per_type() {
    const std::shared_ptr<FollowingButton> first = make_control<FollowingButton>(StableId("shared.first"));
    const std::shared_ptr<FollowingButton> second = make_control<FollowingButton>(StableId("shared.second"));
    require(constants_of(*first).follows_enablement == constants_of(*second).follows_enablement,
            "two controls of one type give the same answer");
    const std::shared_ptr<Button> button = make_control<Button>(StableId("shared.button"), "Button");
    require(!constants_of(*button).follows_enablement, "a derived type's declarations leave Button's answers alone");
}

} // namespace

int main() {
    test_button_declarations();
    test_derived_types_answer_for_themselves();
    test_answers_are_per_type();
    return 0;
}
