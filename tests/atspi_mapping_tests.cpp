// What GUI.Forms' own AT-SPI bridge publishes for a SemanticNode
// (src/host/linux/accessibility/atspi_mapping.hpp), by class: every role
// has an AT-SPI role and name, every semantic state reaches an AT-SPI
// state, every relation field reaches its relation, every action is
// published with the default first, scroll and custom actions expand, and
// the node facts (gui-study items 3 to 13) each reach their one place. Pure,
// so it runs on every platform. Where at-spi2-core's atspi-constants.h is
// installed, the numbers are compared with it (atspi_constants_tests).
#include "src/host/linux/accessibility/atspi_mapping.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <limits>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace gui_forms;
namespace atspi = gui_forms::host::linux_detail::atspi;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

std::string attribute(const SemanticNode& node, const std::string& name) {
    std::vector<std::pair<std::string, std::string>> attributes;
    atspi::atspi_attributes(node, attributes);
    for (const std::pair<std::string, std::string>& entry : attributes) {
        if (entry.first == name) return entry.second;
    }
    return "<none>";
}

void test_every_role_is_published() {
    for (std::size_t index = 0U; index < semantic_role_count; ++index) {
        SemanticNode node{};
        node.role = static_cast<SemanticRole>(index);
        const std::uint32_t role = atspi::atspi_role(node);
        require(std::string(atspi::atspi_role_name(role)) != "unknown",
                std::string("role ") + semantic_role_name(node.role) + " has no AT-SPI name");
    }
    SemanticNode password{};
    password.role = SemanticRole::text_box;
    password.states = SemanticState::protected_content;
    require(atspi::atspi_role(password) == atspi::role::password_text, "protected text is password text");
    SemanticNode toast{};
    toast.role = SemanticRole::live_region;
    toast.assertive = true;
    require(atspi::atspi_role(toast) == atspi::role::notification, "an assertive region is a notification");
}

void test_every_state_is_published() {
    const atspi::StateSet none = atspi::atspi_states(SemanticNode{});
    for (const SemanticState state : semantic_states) {
        SemanticNode node{};
        node.role = SemanticRole::group;
        node.states = state;
        // Protected content has no AT-SPI state: it is the password_text
        // role (test_every_role_is_published), as AT-SPI publishes a
        // password field.
        if (state == SemanticState::protected_content) {
            require(atspi::atspi_role(node) == atspi::role::password_text,
                    "protected content is published by its role");
            continue;
        }
        require(!(atspi::atspi_states(node) == none),
                "semantic state bit " + std::to_string(static_cast<std::uint32_t>(state)) + " reaches no AT-SPI state");
    }
    SemanticNode required{};
    required.states = SemanticState::required;
    require(atspi::atspi_states(required).has(atspi::State::required), "required is AT-SPI's REQUIRED");
    SemanticNode clipped{};
    clipped.states = SemanticState::visible;
    clipped.clipped = true;
    const atspi::StateSet clipped_states = atspi::atspi_states(clipped);
    require(clipped_states.has(atspi::State::visible) && !clipped_states.has(atspi::State::showing),
            "a clipped node is visible and not showing");
    for (std::uint32_t state = 0U; state < atspi::state_count; ++state) {
        const char* const name = atspi::state_name(state);
        if (name != nullptr) require(std::string(name).find(' ') == std::string::npos, "state names are words");
    }
}

void test_every_relation_is_published() {
    SemanticNode node{};
    node.controlled_panel = "panel";
    node.controlled_nodes = {"list.a", "list.b"};
    node.controlled_by = {"owner"};
    node.labelled_by = "label";
    node.label_for = "field";
    node.described_by = {"hint.a", "hint.b"};
    node.error_by = "error";
    std::vector<atspi::Relation> relations;
    atspi::atspi_relations(node, relations);
    std::set<std::uint32_t> types;
    std::size_t targets = 0U;
    for (const atspi::Relation& relation : relations) {
        types.insert(relation.type);
        ++targets;
    }
    const std::set<std::uint32_t> wanted{atspi::relation::controller_for, atspi::relation::controlled_by,
                                         atspi::relation::labelled_by,    atspi::relation::label_for,
                                         atspi::relation::described_by,   atspi::relation::error_message};
    require(types == wanted && targets == 9U, "every relation field reaches its relation, each target once");
}

void test_actions_and_bindings() {
    SemanticNode node{};
    node.role = SemanticRole::list;
    node.actions = {SemanticAction::focus, SemanticAction::scroll, SemanticAction::press, SemanticAction::custom};
    node.custom_actions = {{"archive", "Archive"}, {"mark-read", "Mark as read"}};
    SemanticScroll scroll{};
    scroll.vertical.scrolls = true;
    node.scroll = stxlib::Optional<SemanticScroll>::of(scroll);
    node.access_key = "F";
    node.shortcuts = {"Ctrl+Shift+S", "F5"};
    std::vector<atspi::Action> actions;
    atspi::atspi_actions(node, actions);
    require(actions.size() == 6U, "focus, two vertical scrolls, press and two custom actions");
    require(actions[0].action == SemanticAction::press, "the first activating action is the default");
    require(actions[0].keybinding == "<Alt>f;;<Control><Shift>s",
            "the default action carries the access key and the first shortcut");
    std::size_t custom = 0U;
    std::size_t scrolls = 0U;
    for (const atspi::Action& action : actions) {
        if (action.action == SemanticAction::custom) {
            ++custom;
            require(!action.value.empty() && action.value == action.name, "a custom action is named by its ID");
        }
        if (action.action == SemanticAction::scroll) {
            ++scrolls;
            SemanticScrollRequest request{};
            require(parse_semantic_scroll_request(action.value, request), "a scroll entry's value is a request");
        }
    }
    require(custom == 2U && scrolls == 2U, "custom actions and the scrolling axis expand");
    // A pane whose only action is its scroll: action 0, the default a client
    // performs, moves forward on each axis that scrolls, which a pane at its
    // start can always do (backward first did nothing there).
    SemanticNode pane{};
    pane.role = SemanticRole::pane;
    pane.actions = {SemanticAction::scroll};
    for (const bool vertical : {true, false}) {
        SemanticScroll axes{};
        axes.vertical.scrolls = vertical;
        axes.horizontal.scrolls = !vertical;
        pane.scroll = stxlib::Optional<SemanticScroll>::of(axes);
        atspi::atspi_actions(pane, actions);
        SemanticScrollRequest first{};
        require(!actions.empty() && parse_semantic_scroll_request(actions[0].value, first),
                "a scroll pane's default action is a scroll request");
        const SemanticScrollAmount forward = vertical ? first.vertical : first.horizontal;
        require(forward == SemanticScrollAmount::large_increment || forward == SemanticScrollAmount::small_increment,
                "a scroll pane's default action scrolls forward");
    }
    require(attribute(node, "keyshortcuts") == "Ctrl+Shift+S F5", "every shortcut is an attribute");
    require(atspi::atspi_keybinding(SemanticNode{}).empty(), "no access key and no shortcut: no binding");
}

void test_node_facts() {
    SemanticNode node{};
    node.role = SemanticRole::text_box;
    node.description = "Your name";
    node.item_status = "unsaved";
    node.item_type = "Name";
    node.current_length = stxlib::Optional<std::size_t>::of(3U);
    node.maximum_length = stxlib::Optional<std::size_t>::of(20U);
    node.language = "en-GB";
    require(atspi::atspi_description(node) == semantic_extended_description(node),
            "item status, type and length reach the description");
    require(attribute(node, "maxlength") == "20", "the maximum length is an attribute");
    require(atspi::atspi_locale(node) == "en_GB", "the language is a POSIX locale");
    node.states = SemanticState::invalid;
    node.validation_message = "Required";
    require(atspi::atspi_description(node) == "Required", "an invalid node's message is its description");
    for (const SemanticLandmark landmark : {SemanticLandmark::main, SemanticLandmark::navigation,
                                            SemanticLandmark::search, SemanticLandmark::region}) {
        SemanticNode region{};
        region.role = SemanticRole::pane;
        region.landmark = landmark;
        require(atspi::atspi_role(region) == atspi::role::landmark &&
                    attribute(region, "xml-roles") == semantic_landmark_name(landmark),
                "a landmark is LANDMARK with its kind in xml-roles");
    }
    SemanticNode form{};
    form.landmark = SemanticLandmark::form;
    require(atspi::atspi_role(form) == atspi::role::form, "a form landmark is FORM");
    SemanticNode scrolled{};
    SemanticScroll scroll{};
    scroll.horizontal.scrolls = true;
    scroll.horizontal.position = 40.4;
    scrolled.scroll = stxlib::Optional<SemanticScroll>::of(scroll);
    require(attribute(scrolled, "scroll-x") == "40" && attribute(scrolled, "scroll-y") == "<none>",
            "a scrolling axis publishes its position");
    require(atspi::atspi_coordinate(1.0e9) == 32767 && atspi::atspi_coordinate(-1.0e9) == -32768 &&
                atspi::atspi_coordinate(std::numeric_limits<double>::quiet_NaN()) == 0,
            "coordinates are clamped to the X range, NaN as 0");
}

} // namespace

int main() {
    try {
        test_every_role_is_published();
        test_every_state_is_published();
        test_every_relation_is_published();
        test_actions_and_bindings();
        test_node_facts();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
