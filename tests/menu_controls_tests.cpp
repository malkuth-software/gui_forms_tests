#include "gui_forms/menu_controls.hpp"
#include "gui_forms/container_controls.hpp"
#include "gui_forms/window.hpp"
#include "support/named_callbacks.hpp"
#include "support/typography_painter.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stxlib/optional.hpp>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;

// Whether the strip's open root item is `index`; absent never matches.
bool active_is(const MenuStrip& strip, std::size_t index) {
    const stxlib::Optional<std::size_t> held = strip.active_index();
    const std::size_t* const active = held.value();
    const bool result = active != nullptr && *active == index;
    return result;
}

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

const SemanticNode* find_semantic(const std::vector<SemanticNode>& nodes,
                                  std::string_view id) {
    for (const SemanticNode& node : nodes) {
        if (node.stable_id == id) return &node;
        if (const SemanticNode* found = find_semantic(node.children, id)) return found;
    }
    return nullptr;
}
const SemanticNode* find_semantic(std::vector<SemanticNode>&& nodes, std::string_view id) = delete;

bool has_action(const SemanticNode& node, const SemanticAction action) {
    const std::vector<SemanticAction>::const_iterator found =
        std::find(node.actions.begin(), node.actions.end(), action);
    const bool present = found != node.actions.end();
    return present;
}

// The subscription ends before the borrowed Window. Root owns the target;
// an expired destination causes no focus request.
class FocusDestination final {
public:
    FocusDestination(Window& window, const Control::Ptr& destination)
        : window_(window), destination_(destination) {}
    void operator()(const CommandInvocation&) const {
        const Control::Ptr target = destination_.lock();
        if (!target) return;
        const bool focused = window_.request_focus(target);
        static_cast<void>(focused);
    }
private:
    Window& window_;
    std::weak_ptr<Control> destination_{};
};

class RecordCommandIdAndSource final {
public:
    explicit RecordCommandIdAndSource(std::string& trace) : trace_(trace) {}

    void operator()(const CommandInvocation& invocation) const {
        trace_ = invocation.command_id + "@" + invocation.source_id;
    }

private:
    std::string& trace_;
};

class RecordCommandId final {
public:
    explicit RecordCommandId(std::string& trace) : trace_(trace) {}

    void operator()(const CommandInvocation& invocation) const {
        trace_ = invocation.command_id;
    }

private:
    std::string& trace_;
};

class RecordMenuStripInvocation final {
public:
    explicit RecordMenuStripInvocation(std::string& trace) : trace_(trace) {}

    void operator()(const MenuStripInvocation& invocation) const {
        trace_ = invocation.top_level_id + "/" + invocation.item.command_id;
    }

private:
    std::string& trace_;
};

// Writes each open_changed report of a strip: the open item's index, or
// "closed".
class RecordStripOpenChange final {
public:
    explicit RecordStripOpenChange(std::vector<std::string>& log) : log_(log) {}

    void operator()(stxlib::Optional<std::size_t> index) const {
        const std::size_t* const open = index.value();
        const std::string entry = open == nullptr ? std::string("closed") : std::to_string(*open);
        log_.push_back(entry);
    }

private:
    std::vector<std::string>& log_;
};

void test_context_menu_command_snapshot_keyboard_nesting_and_restore() {
    std::shared_ptr<gui_forms::TableLayoutPanelCompat> root = make_control<TableLayoutPanelCompat>(StableId("root"));
    (*root).column_count = 1U;
    (*root).row_count = 1U;
    (*root).set_column_style(0U, {TableSizeMode::percent, 1.0});
    (*root).set_row_style(0U, {TableSizeMode::percent, 1.0});
    std::shared_ptr<gui_forms::Button> owner = make_control<Button>(StableId("owner"), "Open context menu");
    (*owner).set_requested_bounds({20.0, 20.0, 160.0, 32.0});
    (*root).add_child(owner);
    (*root).cell[*owner] = GridCell{.row = 0U, .column = 0U};
    Window window(root, {400.0, 300.0});
    const bool operation_check_1 = window.request_focus(owner);
    require(operation_check_1, "menu invoker must accept initial focus");

    std::shared_ptr<gui_forms::Command> open = std::make_shared<Command>("file.open", "Open");
    (*open).set_default_action(true);
    std::shared_ptr<gui_forms::Command> copy = std::make_shared<Command>("edit.copy", "Copy");
    (*copy).set_declared_shortcut("Ctrl+C");
    (*copy).set_description("Copy fixture reference");
    std::shared_ptr<gui_forms::Command> remove = std::make_shared<Command>("file.delete", "Delete");
    (*remove).set_enabled(false);
    (*remove).set_declared_destructive(true);
    (*remove).set_availability_reason("Fixture is read-only");
    std::shared_ptr<gui_forms::Command> details = std::make_shared<Command>("view.details", "Details");
    (*details).set_checked(true);
    std::shared_ptr<gui_forms::Command> icons = std::make_shared<Command>("view.icons", "Icons");

    ContextMenu menu("object.context");
    menu.preferred_width = 180.0;
    require(menu.preferred_width.read() == 180.0,
            "ContextMenu must retain an explicit preferred overlay width");
    menu.set_items({
        {"open", MenuItemKind::command, open},
        {"separator.primary", MenuItemKind::separator},
        {"copy", MenuItemKind::command, copy},
        {"delete", MenuItemKind::command, remove},
        {"details", MenuItemKind::check, details},
        {"view", MenuItemKind::submenu, {}, "View", {
            {"view.icons", MenuItemKind::radio, icons},
            {"view.details", MenuItemKind::radio, details},
        }},
    });

    std::string command_trace{};
    SubscriptionToken copy_invoked = (*copy).invoked().subscribe(
        RecordCommandIdAndSource(command_trace));
    std::size_t open_changes{};
    SubscriptionToken opened = menu.open_changed().subscribe(
        test_support::IncrementCounter<std::size_t, bool>(open_changes));

    menu.show(owner, {100.0, 100.0}, MenuOpenMode::pointer);
    const Control::Ptr original_panel = window.focused_control();
    const std::size_t original_open_changes = open_changes;
    bool invalid_mode_refused = false;
    try {
        menu.show(owner, {140.0, 140.0}, static_cast<MenuOpenMode>(255));
    } catch (const std::invalid_argument&) {
        invalid_mode_refused = true;
    }
    require(invalid_mode_refused && menu.is_open() &&
            window.focused_control() == original_panel && open_changes == original_open_changes,
            "invalid context opening mode must preserve the existing overlay and focus");
    require(window.focused_control() == window.find("object.context.overlay.panel.0"),
            "pointer opening must not focus a command");
    const SemanticSnapshot pointer_snapshot = window.semantic_snapshot();
    const SemanticNode* pointer_panel = find_semantic(pointer_snapshot.roots, "object.context.overlay.panel.0");
    require(pointer_panel && has_semantic_state((*pointer_panel).states, SemanticState::focused),
            "pointer-opened menu focus must remain accessible");
    require(window.dispatch_key({KeyAction::down, PhysicalKey::down}) &&
            window.focused_control() == window.find("object.context.overlay.row.open"),
            "Down after pointer opening must select the first enabled command");
    menu.close();
    require(window.focused_control() == owner, "pointer menu close must restore invoker");
    menu.show(owner, {100.0, 100.0}, MenuOpenMode::pointer);
    require(window.dispatch_key({KeyAction::down, PhysicalKey::up}) &&
            window.focused_control() == window.find("object.context.overlay.row.view"),
            "Up after pointer opening must select the last enabled command");
    require(window.dispatch_key({KeyAction::down, PhysicalKey::right}) &&
            window.focused_control() == window.find("object.context.overlay.row.view.icons"),
            "keyboard entry from pointer opening must retain submenu navigation");
    menu.close();
    ContextMenu disabled_menu("disabled.context");
    disabled_menu.set_items({{"disabled", MenuItemKind::command, remove}});
    disabled_menu.show(owner, {100.0, 100.0}, MenuOpenMode::pointer);
    require(window.dispatch_key({KeyAction::down, PhysicalKey::down}) &&
            window.focused_control() == window.find("disabled.context.overlay.panel.0"),
            "all-disabled menu must retain container focus");
    require(window.dispatch_key({KeyAction::down, PhysicalKey::escape}) &&
            !disabled_menu.is_open() && window.focused_control() == owner,
            "all-disabled menu must close and restore focus on Escape");
    open_changes = 0U;
    menu.show(owner, {395.0, 295.0});
    require(menu.is_open() && window.focus_scope_depth() == 1U,
            "opening a context menu must create one contained focus scope");
    const Control::Ptr panel = window.find("object.context.overlay.panel.0");
    require(panel && (*panel).absolute_bounds().width == 180.0 &&
                (*panel).absolute_bounds().x >= 0.0 &&
                (*panel).absolute_bounds().y >= 0.0 &&
                (*panel).absolute_bounds().x + (*panel).absolute_bounds().width <= 400.0 &&
                (*panel).absolute_bounds().y + (*panel).absolute_bounds().height <= 300.0,
            "root menu placement must avoid every client edge");
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    const SemanticNode* menu_node = find_semantic(
        snapshot.roots, "object.context.overlay.panel.0");
    const SemanticNode* details_node = find_semantic(
        snapshot.roots, "object.context.overlay.row.details");
    const SemanticNode* delete_node = find_semantic(
        snapshot.roots, "object.context.overlay.row.delete");
    const Control::Ptr delete_row = window.find(
        "object.context.overlay.row.delete");
    require(menu_node && (*menu_node).role == SemanticRole::menu && details_node &&
                (*details_node).role == SemanticRole::menu_item &&
                has_semantic_state((*details_node).states, SemanticState::checked) &&
                delete_node && (*delete_node).description.find("read-only") !=
                    std::string::npos,
            "menu semantics must publish menu/item/check and availability facts");
    const bool operation_check_2 = static_cast<bool>(delete_row);
    require(operation_check_2, "disabled menu rows must explain unavailability without a hand cursor or actionable semantics");
    const bool operation_check_3 = !(*delete_row).focusable.read();
    require(operation_check_3, "disabled menu rows must explain unavailability without a hand cursor or actionable semantics");
    const bool operation_check_4 = (*delete_row).cursor.read().absent();
    require(operation_check_4, "disabled menu rows must explain unavailability without a hand cursor or actionable semantics");
    const bool operation_check_5 = !has_semantic_state((*delete_node).states,
                                    SemanticState::enabled);
    require(operation_check_5, "disabled menu rows must explain unavailability without a hand cursor or actionable semantics");
    const bool operation_check_6 = !has_action(*delete_node, SemanticAction::focus);
    require(operation_check_6, "disabled menu rows must explain unavailability without a hand cursor or actionable semantics");
    const bool operation_check_7 = !has_action(*delete_node, SemanticAction::press);
    require(operation_check_7, "disabled menu rows must explain unavailability without a hand cursor or actionable semantics");
    const bool operation_check_8 = !window.request_focus(delete_row);
    require(operation_check_8, "disabled menu rows must explain unavailability without a hand cursor or actionable semantics");
    const bool operation_check_9 = !window.perform_semantic_action(
                    "object.context.overlay.row.delete", SemanticAction::press);
    require(operation_check_9, "disabled menu rows must explain unavailability without a hand cursor or actionable semantics");

    const bool operation_check_10 = window.dispatch_key({KeyAction::down, PhysicalKey::down});
    require(operation_check_10, "Down must skip a separator and reach the next enabled command");
    const bool operation_check_11 = (*window.focused_control()).stable_id().value() ==
                    "object.context.overlay.row.copy";
    require(operation_check_11, "Down must skip a separator and reach the next enabled command");
    const bool operation_check_12 = window.dispatch_key({KeyAction::down, PhysicalKey::down});
    require(operation_check_12, "keyboard traversal must skip disabled command rows");
    const bool operation_check_13 = (*window.focused_control()).stable_id().value() ==
                    "object.context.overlay.row.details";
    require(operation_check_13, "keyboard traversal must skip disabled command rows");
    const bool operation_check_14 = window.dispatch_key({KeyAction::down, PhysicalKey::up});
    require(operation_check_14, "Enter must execute shared command once, close, and restore invoker focus");
    const bool operation_check_15 = window.dispatch_key({KeyAction::down, PhysicalKey::enter});
    require(operation_check_15, "Enter must execute shared command once, close, and restore invoker focus");
    const bool operation_check_16 = !menu.is_open();
    require(operation_check_16, "Enter must execute shared command once, close, and restore invoker focus");
    const bool operation_check_17 = window.focus_scope_depth() == 0U;
    require(operation_check_17, "Enter must execute shared command once, close, and restore invoker focus");
    const bool operation_check_18 = window.focused_control() == owner;
    require(operation_check_18, "Enter must execute shared command once, close, and restore invoker focus");
    const bool operation_check_19 = command_trace.starts_with("edit.copy@object.context.overlay.row.copy");
    require(operation_check_19, "Enter must execute shared command once, close, and restore invoker focus");

    std::string nested_trace{};
    SubscriptionToken icons_invoked = (*icons).invoked().subscribe(
        RecordCommandId(nested_trace));
    menu.show(owner, {120.0, 80.0});
    const bool operation_check_20 = window.dispatch_key({KeyAction::down, PhysicalKey::end});
    require(operation_check_20, "Right must open a bounded nested submenu and focus its first command");
    const bool operation_check_21 = (*window.focused_control()).stable_id().value() ==
                    "object.context.overlay.row.view";
    require(operation_check_21, "Right must open a bounded nested submenu and focus its first command");
    const bool operation_check_22 = window.dispatch_key({KeyAction::down, PhysicalKey::right});
    require(operation_check_22, "Right must open a bounded nested submenu and focus its first command");
    const bool operation_check_23 = window.find("object.context.overlay.panel.1") != nullptr;
    require(operation_check_23, "Right must open a bounded nested submenu and focus its first command");
    const bool operation_check_24 = (*window.focused_control()).stable_id().value() ==
                    "object.context.overlay.row.view.icons";
    require(operation_check_24, "Right must open a bounded nested submenu and focus its first command");
    const bool operation_check_25 = window.dispatch_key({KeyAction::down, PhysicalKey::enter});
    require(operation_check_25, "nested keyboard activation must converge on shared command authority");
    const bool operation_check_26 = nested_trace == "view.icons";
    require(operation_check_26, "nested keyboard activation must converge on shared command authority");
    const bool operation_check_27 = !menu.is_open();
    require(operation_check_27, "nested keyboard activation must converge on shared command authority");

    (*icons).set_enabled(false);
    (*details).set_enabled(false);
    menu.show(owner, {120.0, 80.0});
    const SemanticSnapshot disabled_submenu_snapshot =
        window.semantic_snapshot();
    const SemanticNode* disabled_submenu = find_semantic(
        disabled_submenu_snapshot.roots,
        "object.context.overlay.row.view");
    const Control::Ptr disabled_submenu_row = window.find(
        "object.context.overlay.row.view");
    const bool operation_check_28 = disabled_submenu;
    require(operation_check_28, "submenu with no actionable descendant must explain and enforce its disabled state");
    const bool operation_check_29 = static_cast<bool>(disabled_submenu_row);
    require(operation_check_29, "submenu with no actionable descendant must explain and enforce its disabled state");
    const bool operation_check_30 = !(*disabled_submenu_row).focusable.read();
    require(operation_check_30, "submenu with no actionable descendant must explain and enforce its disabled state");
    const bool operation_check_31 = (*disabled_submenu_row).cursor.read().absent();
    require(operation_check_31, "submenu with no actionable descendant must explain and enforce its disabled state");
    const bool operation_check_32 = (*disabled_submenu).description.find(
                    "No commands are currently available") !=
                    std::string::npos;
    require(operation_check_32, "submenu with no actionable descendant must explain and enforce its disabled state");
    const bool operation_check_33 = (*disabled_submenu).actions.empty();
    require(operation_check_33, "submenu with no actionable descendant must explain and enforce its disabled state");
    const bool operation_check_34 = !window.perform_semantic_action(
                    "object.context.overlay.row.view",
                    SemanticAction::expand);
    require(operation_check_34, "submenu with no actionable descendant must explain and enforce its disabled state");
    const bool operation_check_35 = window.find("object.context.overlay.panel.1") == nullptr;
    require(operation_check_35, "submenu with no actionable descendant must explain and enforce its disabled state");
    menu.close();
    (*icons).set_enabled(true);
    (*details).set_enabled(true);

    menu.show(owner, {120.0, 80.0});
    const bool operation_check_36 = window.dispatch_pointer({PointerAction::down,
                                     PointerButton::primary,
                                     {2.0, 2.0}});
    require(operation_check_36, "click-away must revoke the overlay and restore focus");
    const bool operation_check_37 = !menu.is_open();
    require(operation_check_37, "click-away must revoke the overlay and restore focus");
    const bool operation_check_38 = window.focused_control() == owner;
    require(operation_check_38, "click-away must revoke the overlay and restore focus");
    require(open_changes == 8U,
            "four complete open/close cycles must publish eight ordered state changes");

    std::shared_ptr<gui_forms::Button> destination = make_control<Button>(
        StableId("command.focus-destination"), "Destination");
    (*destination).set_requested_bounds({210.0, 20.0, 120.0, 32.0});
    (*root).add_child(destination);
    std::shared_ptr<gui_forms::Command> focus_command =
        std::make_shared<Command>("command.focus", "Focus destination");
    SubscriptionToken focus_invoked = (*focus_command).invoked().subscribe(
        FocusDestination(window, destination));
    menu.set_items({{"focus", MenuItemKind::command, focus_command}});
    menu.show(owner, {120.0, 80.0});
    const bool operation_check_39 = window.dispatch_key({KeyAction::down, PhysicalKey::enter});
    require(operation_check_39, "menu teardown must not overwrite the focus destination deliberately chosen by an invoked command");
    const bool operation_check_40 = !menu.is_open();
    require(operation_check_40, "menu teardown must not overwrite the focus destination deliberately chosen by an invoked command");
    const bool operation_check_41 = window.focused_control() == destination;
    require(operation_check_41, "menu teardown must not overwrite the focus destination deliberately chosen by an invoked command");
}

void test_context_menu_scroll_and_validation_bounds() {
    std::shared_ptr<gui_forms::Panel> root = make_control<Panel>(StableId("scroll.root"));
    std::shared_ptr<gui_forms::Button> owner = make_control<Button>(StableId("scroll.owner"), "Menu");
    (*owner).set_requested_bounds({4.0, 4.0, 80.0, 30.0});
    (*root).add_child(owner);
    Window window(root, {320.0, 190.0});
    const bool operation_check_42 = window.request_focus(owner);
    require(operation_check_42, "scroll menu owner must focus");

    std::vector<MenuItemSpec> specs{};
    std::vector<std::shared_ptr<Command>> commands{};
    for (std::size_t index = 0; index < 30U; ++index) {
        std::shared_ptr<gui_forms::Command> command = std::make_shared<Command>(
            "long." + std::to_string(index), "Command " + std::to_string(index));
        commands.push_back(command);
        specs.push_back({"item." + std::to_string(index),
                         MenuItemKind::command, command});
    }
    ContextMenu menu("long.menu");
    menu.set_items(std::move(specs));
    menu.show(owner, {20.0, 20.0});
    const Control::Ptr panel = window.find("long.menu.overlay.panel.0");
    require(panel && (*panel).absolute_bounds().height <= 182.0,
            "long menu must use a bounded on-screen scroll viewport");
    const bool operation_check_43 = window.dispatch_key({KeyAction::down, PhysicalKey::end});
    require(operation_check_43, "End must scroll the last logical command into the visible menu viewport");
    const bool operation_check_44 = (*window.focused_control()).stable_id().value() ==
                    "long.menu.overlay.row.item.29";
    require(operation_check_44, "End must scroll the last logical command into the visible menu viewport");
    const Rect focused_bounds = (*window.focused_control()).absolute_bounds();
    require((*panel).absolute_bounds().contains(Point{
                focused_bounds.x + focused_bounds.width * .5,
                focused_bounds.y + focused_bounds.height * .5}),
            "End must reveal the last logical command inside the menu viewport");
    const bool operation_check_45 = window.dispatch_key({KeyAction::down, PhysicalKey::escape});
    require(operation_check_45, "Escape must close a scrolled menu without selecting a command");
    const bool operation_check_46 = !menu.is_open();
    require(operation_check_46, "Escape must close a scrolled menu without selecting a command");

    bool duplicate_rejected{};
    try {
        menu.set_items({{"same", MenuItemKind::command, commands.front()},
                        {"same", MenuItemKind::command, commands.back()}});
    } catch (const std::invalid_argument&) {
        duplicate_rejected = true;
    }
    require(duplicate_rejected,
            "menu model validation must reject duplicate stable identities");
}

struct RecordMenuInvocation final {
    std::vector<MenuItemInvocation>* invocations{};
    void operator()(const MenuItemInvocation& invocation) const { (*invocations).push_back(invocation); }
};

// S3 (state hunt, 2026-11-23): a menu's rows are shared controls that a tree
// walk, a C ABI handle or an inspection may hold past the close. Such a row
// still describes its item, but neither acts nor reaches the menu: not after
// the close, not once the menu opens again (a new row is in its place), and
// not after the menu is destroyed.
void test_context_menu_rows_held_past_the_close() {
    std::shared_ptr<gui_forms::Panel> root = make_control<Panel>(StableId("held.root"));
    std::shared_ptr<gui_forms::Button> owner = make_control<Button>(StableId("held.owner"), "Menu");
    (*owner).set_requested_bounds({4.0, 4.0, 80.0, 30.0});
    (*root).add_child(owner);
    Window window(root, {320.0, 190.0});
    require(window.request_focus(owner), "the menu owner takes focus");
    MenuItemSpec plain{};
    plain.stable_id = "plain";
    plain.kind = MenuItemKind::command;
    plain.text = "Plain";
    std::vector<MenuItemInvocation> invocations{};
    Control::Ptr held_row;
    Control::Ptr held_panel;
    {
        ContextMenu menu("held.menu");
        menu.set_items({plain});
        SubscriptionToken recorded = menu.item_invoked().subscribe(RecordMenuInvocation{&invocations});
        menu.show(owner, {20.0, 20.0});
        held_row = window.find("held.menu.overlay.row.plain");
        held_panel = window.find("held.menu.overlay.panel.0");
        require(held_row && held_panel && menu.is_open(), "the menu opens with its row");
        menu.close();
        require(!menu.is_open() && (*held_row).semantic_descriptor().name == "Plain",
                "a row held past the close still describes its item");
        require(!(*held_row).on_semantic_action(SemanticAction::press, {}) &&
                    !(*held_row).on_semantic_action(SemanticAction::focus, {}) && invocations.empty() &&
                    !menu.is_open(),
                "a row held past the close neither acts nor reopens the menu");
        menu.show(owner, {20.0, 20.0});
        const Control::Ptr fresh = window.find("held.menu.overlay.row.plain");
        require(menu.is_open() && fresh && fresh != held_row, "the menu opens again with a new row");
        require(!(*held_row).on_semantic_action(SemanticAction::press, {}) && invocations.empty() && menu.is_open(),
                "the old row does not act for the new open");
        require((*fresh).on_semantic_action(SemanticAction::press, {}) && invocations.size() == 1U &&
                    invocations[0].item_id == "plain" && !menu.is_open(),
                "the new row acts");
        menu.show(owner, {20.0, 20.0});
        require(menu.is_open(), "the menu is open when it is destroyed");
        static_cast<void>(recorded);
    }
    window.perform_layout();
    require((*held_row).semantic_descriptor().name == "Plain" &&
                !(*held_row).on_semantic_action(SemanticAction::press, {}) && invocations.size() == 1U &&
                (*held_panel).semantic_descriptor().role == SemanticRole::menu,
            "rows and panels held past the menu's destruction read nothing of it");
    require(window.focus_scope_depth() == 0U && !window.find("held.menu.overlay.row.plain"),
            "the destroyed menu left no overlay or focus scope");
}

// GAPS E9: an item without a Command shows its own text and state, and
// choosing it raises item_invoked with an empty command_id.
void test_context_menu_items_without_commands() {
    std::shared_ptr<gui_forms::Panel> root = make_control<Panel>(StableId("plain.root"));
    std::shared_ptr<gui_forms::Button> owner = make_control<Button>(StableId("plain.owner"), "Menu");
    (*owner).set_requested_bounds({4.0, 4.0, 80.0, 30.0});
    (*root).add_child(owner);
    Window window(root, {320.0, 190.0});
    require(window.request_focus(owner), "the plain menu owner takes focus");
    MenuItemSpec off{};
    off.stable_id = "off";
    off.kind = MenuItemKind::command;
    off.text = "Off";
    off.enabled = false;
    MenuItemSpec plain{};
    plain.stable_id = "plain";
    plain.kind = MenuItemKind::check;
    plain.text = "Plain";
    plain.checked = true;
    ContextMenu menu("plain.menu");
    menu.set_items({off, plain});
    std::vector<MenuItemInvocation> invocations{};
    SubscriptionToken recorded = menu.item_invoked().subscribe(RecordMenuInvocation{&invocations});
    menu.show(owner, {20.0, 20.0});
    require(window.find("plain.menu.overlay.row.plain") != nullptr && window.find("plain.menu.overlay.row.off") != nullptr,
            "items without a Command are shown");
    require(window.dispatch_key({KeyAction::down, PhysicalKey::end}) &&
                (*window.focused_control()).stable_id().value() == "plain.menu.overlay.row.plain",
            "End reaches the command-less item");
    require(window.dispatch_key({KeyAction::down, PhysicalKey::enter}), "Enter chooses the command-less item");
    require(invocations.size() == 1U && invocations[0].item_id == "plain" && invocations[0].command_id.empty() &&
                !menu.is_open(),
            "choosing it raises item_invoked with an empty command_id and closes the menu");
    MenuItemSpec empty{};
    empty.stable_id = "empty";
    empty.kind = MenuItemKind::command;
    bool refused = false;
    try {
        menu.set_items({empty});
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "an item with neither a Command nor text is refused");
    static_cast<void>(recorded);
}

// A-gf-controls-06-F3: a menu whose commands are all hidden shows nothing.
// Opening it from the strip is refused before the strip changes, and a
// ContextMenu stays closed; neither throws out of input handling.
void test_menu_with_every_command_hidden_stays_closed() {
    std::shared_ptr<gui_forms::Panel> root = make_control<Panel>(StableId("hidden.root"));
    std::shared_ptr<gui_forms::MenuStrip> strip = make_control<MenuStrip>(StableId("hidden.strip"));
    (*strip).set_requested_bounds({0.0, 0.0, 320.0, 24.0});
    (*root).add_child(strip);
    std::shared_ptr<gui_forms::Command> shown = std::make_shared<Command>("file.open", "Open");
    std::shared_ptr<gui_forms::Command> hidden = std::make_shared<Command>("edit.undo", "Undo");
    (*hidden).set_visible(false);
    (*strip).set_items({
        {"hidden.file", "File", {{"file.open", MenuItemKind::command, shown}}},
        {"hidden.edit", "Edit", {{"edit.undo", MenuItemKind::command, hidden}}},
    });
    Window window(root, {320.0, 190.0});
    require((*strip).open(0U, MenuOpenMode::pointer) && active_is(*strip, 0U),
            "a menu with a visible command opens");
    bool threw = false;
    bool opened = true;
    try {
        opened = (*strip).open(1U, MenuOpenMode::pointer);
    } catch (const std::exception&) {
        threw = true;
    }
    require(!threw && !opened, "a menu whose commands are all hidden is refused without throwing");
    require(active_is(*strip, 0U) && (*strip).is_open(),
            "the refused switch leaves the open menu as it was");
    (*strip).close();

    ContextMenu menu("hidden.menu");
    menu.set_items({{"edit.undo", MenuItemKind::command, hidden}});
    threw = false;
    try {
        menu.show(strip, {20.0, 20.0});
    } catch (const std::exception&) {
        threw = true;
    }
    require(!threw && !menu.is_open(), "a context menu with nothing visible stays closed without throwing");
}

// Item IDs that become part of a StableId are checked when they are set,
// not later, when an overlay row or hosted control is made from them.
void test_item_ids_follow_the_stable_id_segment_rule() {
    bool identity_refused{};
    try {
        const ContextMenu refused_menu("menu_id");
    } catch (const std::invalid_argument&) {
        identity_refused = true;
    }
    require(identity_refused, "a ContextMenu identity follows the segment rule");

    ContextMenu menu("rule.menu");
    const std::shared_ptr<Command> copy = std::make_shared<Command>("rule.copy", "Copy");
    bool menu_item_refused{};
    try {
        menu.set_items({{"copy_path", MenuItemKind::command, copy}});
    } catch (const std::invalid_argument&) {
        menu_item_refused = true;
    }
    require(menu_item_refused, "a menu item ID follows the segment rule");
    menu.set_items({{"copy-path", MenuItemKind::command, copy}});

    const std::shared_ptr<ToolStrip> strip = make_control<ToolStrip>(StableId("rule.strip"));
    bool strip_item_refused{};
    try {
        (*strip).set_items({{.stable_id = "move_first", .kind = ToolStripItemKind::label, .text = "First"}});
    } catch (const std::invalid_argument&) {
        strip_item_refused = true;
    }
    require(strip_item_refused, "a ToolStrip item ID follows the segment rule, since overflow rows carry it");
    (*strip).set_items({{.stable_id = "move-first", .kind = ToolStripItemKind::label, .text = "First"}});
}

void test_menu_strip_retained_switching_commands_and_semantics() {
    std::shared_ptr<gui_forms::TableLayoutPanelCompat> root = make_control<TableLayoutPanelCompat>(StableId("menustrip.root"));
    (*root).column_count = 1U;
    (*root).row_count = 2U;
    (*root).set_column_style(0U, {TableSizeMode::percent, 1.0});
    (*root).set_row_style(0U, {TableSizeMode::absolute, 24.0});
    (*root).set_row_style(1U, {TableSizeMode::percent, 1.0});
    std::shared_ptr<gui_forms::MenuStrip> strip = make_control<MenuStrip>(StableId("menustrip"));
    (*strip).item_padding = 18.0;
    require((*strip).item_padding.read() == 18.0,
            "MenuStrip must retain explicit top-level item padding");
    std::shared_ptr<gui_forms::Panel> content = make_control<Panel>(StableId("menustrip.content"));
    (*root).add_child(strip);
    (*root).add_child(content);
    (*root).cell[*strip] = GridCell{.row = 0U, .column = 0U};
    (*root).cell[*content] = GridCell{.row = 1U, .column = 0U};

    std::shared_ptr<gui_forms::Command> open = std::make_shared<Command>("file.open", "Open");
    std::shared_ptr<gui_forms::Command> details = std::make_shared<Command>("view.details", "Details");
    std::shared_ptr<gui_forms::Command> icons = std::make_shared<Command>("view.icons", "Icons");
    (*strip).set_items({
        {"menustrip.file", "File", {
            {"file.open", MenuItemKind::command, open},
        }},
        {"menustrip.view", "View", {
            {"view.icons", MenuItemKind::radio, icons},
            {"view.details", MenuItemKind::radio, details},
        }},
    });
    (*strip).selected_item_id = std::string("menustrip.view");
    require((*strip).selected_item_id.read() == "menustrip.view",
            "MenuStrip must retain one selected command category independently of overlay state");
    Window window(root, {420.0, 240.0});

    require((*strip).open(0U, MenuOpenMode::pointer) &&
            window.focused_control() == window.find("menustrip.menu.overlay.panel.0"),
            "pointer menu strip opening must not select a command");
    const Control::Ptr original_strip_panel = window.focused_control();
    for (const std::size_t invalid_index : {std::size_t{0}, std::size_t{1}}) {
        bool invalid_mode_refused = false;
        try {
            static_cast<void>((*strip).open(invalid_index, static_cast<MenuOpenMode>(255)));
        } catch (const std::invalid_argument&) {
            invalid_mode_refused = true;
        }
        require(invalid_mode_refused && window.focused_control() == original_strip_panel,
                "invalid mode must not reuse or replace an existing menu-strip overlay");
    }
    require(window.dispatch_key({KeyAction::down, PhysicalKey::right}) &&
            window.focused_control() == window.find("menustrip.menu.overlay.row.view.icons"),
            "keyboard switching after pointer opening must select the new menu first row");
    (*strip).close();
    require((*strip).open(0U), "fixture must restore initial menu position");
    (*strip).close();

    const std::vector<SemanticNode> selected_closed =
        (*strip).semantic_virtual_children();
    require(!has_semantic_state(selected_closed[0].states,
                                SemanticState::selected) &&
                !has_semantic_state(selected_closed[0].states,
                                    SemanticState::expanded) &&
                has_semantic_state(selected_closed[1].states,
                                   SemanticState::selected) &&
                !has_semantic_state(selected_closed[1].states,
                                    SemanticState::expanded),
            "closed MenuStrip must publish selected category without falsely expanding it");

    const bool operation_check_47 = window.request_focus(strip);
    require(operation_check_47, "menu strip must accept keyboard focus");
    const bool operation_check_48 = window.dispatch_key({KeyAction::down, PhysicalKey::down});
    require(operation_check_48, "Down on the menu bar must open its focused retained menu");
    const bool operation_check_49 = (*strip).is_open();
    require(operation_check_49, "Down on the menu bar must open its focused retained menu");
    const bool operation_check_50 = active_is(*strip, 0U);
    require(operation_check_50, "Down on the menu bar must open its focused retained menu");
    const bool operation_check_51 = window.focus_scope_depth() == 1U;
    require(operation_check_51, "Down on the menu bar must open its focused retained menu");
    const std::vector<SemanticNode> file_open =
        (*strip).semantic_virtual_children();
    require(has_semantic_state(file_open[0].states,
                               SemanticState::expanded) &&
                !has_semantic_state(file_open[0].states,
                                    SemanticState::selected) &&
                has_semantic_state(file_open[1].states,
                                   SemanticState::selected) &&
                !has_semantic_state(file_open[1].states,
                                    SemanticState::expanded),
            "transient File expansion must not steal or falsely expand the selected View category");
    const bool operation_check_52 = window.dispatch_key({KeyAction::down, PhysicalKey::right});
    require(operation_check_52, "Right from a root command must switch top-level menus in one overlay scope");
    const bool operation_check_53 = (*strip).is_open();
    require(operation_check_53, "Right from a root command must switch top-level menus in one overlay scope");
    const bool operation_check_54 = active_is(*strip, 1U);
    require(operation_check_54, "Right from a root command must switch top-level menus in one overlay scope");
    const bool operation_check_55 = (*window.focused_control()).stable_id().value() ==
                    "menustrip.menu.overlay.row.view.icons";
    require(operation_check_55, "Right from a root command must switch top-level menus in one overlay scope");

    std::string trace{};
    SubscriptionToken invoked = (*strip).item_invoked().subscribe(
        RecordMenuStripInvocation(trace));
    const bool operation_check_56 = window.dispatch_key({KeyAction::down, PhysicalKey::down});
    require(operation_check_56, "menu-bar keyboard invocation must execute and restore bar focus");
    const bool operation_check_57 = window.dispatch_key({KeyAction::down, PhysicalKey::enter});
    require(operation_check_57, "menu-bar keyboard invocation must execute and restore bar focus");
    const bool operation_check_58 = trace == "menustrip.view/view.details";
    require(operation_check_58, "menu-bar keyboard invocation must execute and restore bar focus");
    const bool operation_check_59 = !(*strip).is_open();
    require(operation_check_59, "menu-bar keyboard invocation must execute and restore bar focus");
    const bool operation_check_60 = window.focused_control() == strip;
    require(operation_check_60, "menu-bar keyboard invocation must execute and restore bar focus");

    const SemanticSnapshot snapshot = window.semantic_snapshot();
    const SemanticNode* bar = find_semantic(snapshot.roots, "menustrip");
    const SemanticNode* file = find_semantic(snapshot.roots, "menustrip.file");
    require(bar && (*bar).role == SemanticRole::menu_bar && file &&
                (*file).role == SemanticRole::menu_bar_item,
            "menu strip must publish distinct bar and top-level item roles");
    const bool operation_check_61 = window.perform_semantic_action("menustrip.file",
                                           SemanticAction::expand);
    require(operation_check_61, "semantic expansion must open the same retained overlay path");
    const bool operation_check_62 = (*strip).is_open();
    require(operation_check_62, "semantic expansion must open the same retained overlay path");
    const bool operation_check_63 = active_is(*strip, 0U);
    require(operation_check_63, "semantic expansion must open the same retained overlay path");
    (*strip).close();

    const bool operation_check_64 = window.dispatch_pointer({PointerAction::down, PointerButton::primary,
                                     {70.0, 12.0}});
    require(operation_check_64, "pointer activation must open the top-level item under its geometry");
    const bool operation_check_65 = active_is(*strip, 1U);
    require(operation_check_65, "pointer activation must open the top-level item under its geometry");
    require(window.focused_control() == window.find("menustrip.menu.overlay.panel.0"),
            "pointer dispatch must leave menu rows unselected");
    const bool operation_check_66 = window.dispatch_pointer({PointerAction::move, PointerButton::none,
                                     {12.0, 12.0}});
    require(operation_check_66, "moving across the open menu bar must switch menus without click-through");
    const bool operation_check_67 = active_is(*strip, 0U);
    require(operation_check_67, "moving across the open menu bar must switch menus without click-through");
    require(window.focused_control() == window.find("menustrip.menu.overlay.panel.0"),
            "pointer switching must leave the new menu rows unselected");
    (*strip).close();

    (*strip).set_items({
        {"menustrip.file", "File", {
            {"file.open", MenuItemKind::command, open},
        }},
        {"menustrip.view", "View", {
            {"view.icons", MenuItemKind::radio, icons},
        }},
    });
    require((*strip).selected_item_id.read() == "menustrip.view",
            "MenuStrip model replacement must retain a still-visible selected stable identity");
    (*strip).set_items({
        {"menustrip.file", "File", {
            {"file.open", MenuItemKind::command, open},
        }},
    });
    require((*strip).selected_item_id.read().empty(),
            "MenuStrip model replacement must clear a selected identity that no longer exists");
    bool hidden_selection_rejected{};
    try {
        (*strip).set_items({
            {"menustrip.file", "File", {
                {"file.open", MenuItemKind::command, open},
            }, true, false},
        });
        (*strip).selected_item_id = std::string("menustrip.file");
    } catch (const std::out_of_range&) {
        hidden_selection_rejected = true;
    }
    require(hidden_selection_rejected,
            "MenuStrip must reject a hidden selected top-level identity");
}

// Windows field report D6: "ARRANGE & INSPECT" published the access key
// "Alt+ ". A space (or any white space) after '&' marks nothing: the
// ampersand still disappears, as Windows draws it, but no key reaches it.
void test_white_space_is_no_mnemonic() {
    const char* const texts[] = {"ARRANGE & INSPECT", "Tab&\tstop", "No&\u00a0break", "Wide&\u3000space"};
    for (const char* text : texts) {
        const MnemonicText parsed = parse_mnemonic_text(text);
        require(parsed.mnemonic.absent() && mnemonic_access_key(text).empty() && !is_mnemonic(U' ', text) &&
                    parsed.display_text.find('&') == std::string::npos,
                "white space after an ampersand must mark no mnemonic");
    }
    require(is_first_letter(U'A', "ARRANGE & INSPECT"), "a text whose ampersand marks nothing jumps by its first letter");
    require(mnemonic_access_key("Save & &Close") == "C", "a later ampersand still marks its mnemonic");
}

// The menu bar from the keyboard (Windows field report D13): Alt pressed
// and released alone, or F10, focuses the window's menu bar and gives the
// focus back the second time; Escape with no menu open leaves the bar; a
// chord with Alt (Alt+F) is a mnemonic, not a tap; a letter on the focused
// bar opens its menu; a command chosen from the keyboard gives the focus
// back to the control that had it.
void tap(Window& window, std::uint32_t physical_key, Modifier held) {
    KeyEvent down{KeyAction::down, physical_key};
    down.modifiers = held;
    static_cast<void>(window.dispatch_key(down));
    KeyEvent up{KeyAction::up, physical_key};
    static_cast<void>(window.dispatch_key(up));
}

void click(Window& window, Point position) {
    static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, position}));
    static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, position}));
}

void test_menu_bar_keyboard_entry() {
    std::shared_ptr<gui_forms::Panel> root = make_control<Panel>(StableId("bar.root"));
    std::shared_ptr<gui_forms::MenuStrip> strip = make_control<MenuStrip>(StableId("bar.strip"));
    (*strip).set_requested_bounds({0.0, 0.0, 360.0, 24.0});
    std::shared_ptr<gui_forms::Button> owner = make_control<Button>(StableId("bar.owner"), "Owner");
    (*owner).set_requested_bounds({20.0, 50.0, 90.0, 28.0});
    (*root).add_child(strip);
    (*root).add_child(owner);
    std::shared_ptr<gui_forms::Command> open = std::make_shared<Command>("open", "Open");
    std::uint64_t open_count{};
    SubscriptionToken open_invoked = (*open).invoked().subscribe(
        test_support::IncrementCounter<std::uint64_t, const CommandInvocation&>(open_count));
    std::shared_ptr<gui_forms::Command> icons = std::make_shared<Command>("icons", "Icons");
    (*strip).set_items({
        {"bar.file", "&File", {{"open", MenuItemKind::command, open}}},
        {"bar.view", "&View", {{"icons", MenuItemKind::command, icons}}},
    });
    Window window(root, {360.0, 220.0});
    window.perform_layout();
    require(window.request_focus(owner), "the fixture's button must take the focus");

    // The bar draws its mnemonics while the focus cue shows, so every key
    // that enters it must show the cue, from a click's hidden one.
    click(window, {60.0, 60.0});
    require(window.focused_control() == owner && !window.focus_cue_visible(), "a click must hide the focus cue");
    tap(window, PhysicalKey::left_alt, Modifier::alt);
    require(window.focused_control() == strip && !(*strip).is_open(),
            "an Alt tap must focus the menu bar without opening a menu");
    require(window.focus_cue_visible(), "an Alt tap must show the focus cue on the menu bar");
    tap(window, PhysicalKey::left_alt, Modifier::alt);
    require(window.focused_control() == owner, "a second Alt tap must give the focus back");

    click(window, {60.0, 60.0});
    require(!window.focus_cue_visible(), "a click must hide the focus cue");
    tap(window, PhysicalKey::f10, Modifier::none);
    require(window.focused_control() == strip, "F10 must focus the menu bar");
    require(window.focus_cue_visible(), "F10 must show the focus cue on the menu bar");
    tap(window, PhysicalKey::escape, Modifier::none);
    require(window.focused_control() == owner, "Escape on the bar with no menu open must give the focus back");

    KeyEvent alt_down{KeyAction::down, PhysicalKey::left_alt};
    alt_down.modifiers = Modifier::alt;
    static_cast<void>(window.dispatch_key(alt_down));
    tap(window, PhysicalKey::f, Modifier::alt);
    static_cast<void>(window.dispatch_key({KeyAction::up, PhysicalKey::left_alt}));
    require((*strip).is_open() && active_is(*strip, 0U),
            "Alt+F must open File, and the Alt released after it is no tap");
    tap(window, PhysicalKey::escape, Modifier::none);
    require(!(*strip).is_open() && window.focused_control() == strip,
            "Escape must close the open menu and keep the bar focused");
    tap(window, PhysicalKey::escape, Modifier::none);
    require(window.focused_control() == owner, "a second Escape must leave the bar");

    KeyEvent shift_alt{KeyAction::down, PhysicalKey::left_alt};
    shift_alt.modifiers = Modifier::alt | Modifier::shift;
    static_cast<void>(window.dispatch_key(shift_alt));
    static_cast<void>(window.dispatch_key({KeyAction::up, PhysicalKey::left_alt}));
    require(window.focused_control() == owner, "Alt pressed with Shift held is a chord, not a tap");

    tap(window, PhysicalKey::f10, Modifier::none);
    TextInputEvent letter{};
    letter.text_utf8 = "v";
    static_cast<void>(window.dispatch_text(letter));
    require((*strip).is_open() && active_is(*strip, 1U), "a letter on the focused bar must open its menu");
    tap(window, PhysicalKey::escape, Modifier::none);
    require(!(*strip).is_open() && window.focused_control() == strip, "Escape must close the menu the letter opened");

    tap(window, PhysicalKey::left, Modifier::none);
    tap(window, PhysicalKey::down, Modifier::none);
    require((*strip).is_open() && active_is(*strip, 0U), "Down on the focused bar must open its menu");
    tap(window, PhysicalKey::enter, Modifier::none);
    require(open_count == 1U && !(*strip).is_open() && window.focused_control() == owner,
            "a command chosen from the keyboard must give the focus back");
}

void test_menu_mnemonics_strip_markers_and_overlay_activation() {
    std::shared_ptr<gui_forms::Panel> root = make_control<Panel>(StableId("mnemonic.root"));
    std::shared_ptr<gui_forms::MenuStrip> strip = make_control<MenuStrip>(StableId("mnemonic.strip"));
    (*strip).set_requested_bounds({0.0, 0.0, 360.0, 24.0});
    std::shared_ptr<gui_forms::Button> owner = make_control<Button>(StableId("mnemonic.owner"), "Owner");
    (*owner).set_requested_bounds({20.0, 50.0, 90.0, 28.0});
    (*root).add_child(strip);
    (*root).add_child(owner);

    std::shared_ptr<gui_forms::Command> first = std::make_shared<Command>("first", "First");
    std::shared_ptr<gui_forms::Command> second = std::make_shared<Command>("second", "Second");
    (*strip).set_items({
        {"mnemonic.file", "&File", {
            {"first", MenuItemKind::command, first},
        }},
        {"mnemonic.format", "&Format", {
            {"second", MenuItemKind::command, second},
        }},
    });
    Window window(root, {360.0, 220.0});
    window.perform_layout();

    const std::vector<SemanticNode> top_level = (*strip).semantic_virtual_children();
    require(top_level.size() == 2U && top_level[0].name == "File" &&
                top_level[1].name == "Format",
            "MenuStrip mnemonic markers must stay out of retained semantics");

    KeyEvent alt_f{KeyAction::down, PhysicalKey::f};
    alt_f.modifiers = Modifier::alt;
    const bool operation_check_68 = window.dispatch_key(alt_f);
    require(operation_check_68, "a top-level menu mnemonic must focus and open its retained overlay");
    const bool operation_check_69 = (*strip).is_open();
    require(operation_check_69, "a top-level menu mnemonic must focus and open its retained overlay");
    const bool operation_check_70 = active_is(*strip, 0U);
    require(operation_check_70, "a top-level menu mnemonic must focus and open its retained overlay");
    (*strip).close();
    const bool operation_check_71 = window.dispatch_key(alt_f);
    require(operation_check_71, "duplicate top-level menu mnemonics must cycle deterministically");
    const bool operation_check_72 = (*strip).is_open();
    require(operation_check_72, "duplicate top-level menu mnemonics must cycle deterministically");
    const bool operation_check_73 = active_is(*strip, 1U);
    require(operation_check_73, "duplicate top-level menu mnemonics must cycle deterministically");
    (*strip).close();

    std::shared_ptr<gui_forms::Command> copy = std::make_shared<Command>("copy", "Copy");
    std::uint64_t copy_count{};
    SubscriptionToken copy_invoked = (*copy).invoked().subscribe(
        test_support::IncrementCounter<std::uint64_t,
                                       const CommandInvocation&>(copy_count));
    ContextMenu overlay("mnemonic.overlay");
    overlay.set_items({
        {"copy", MenuItemKind::command, copy, "&Copy"},
    });
    overlay.show(owner, {20.0, 84.0});
    const Control::Ptr row = window.find("mnemonic.overlay.overlay.row.copy");
    require(row && (*row).semantic_descriptor().name == "Copy",
            "overlay menu rows must expose marker-free authored text");
    KeyEvent alt_c{KeyAction::down, PhysicalKey::c};
    alt_c.modifiers = Modifier::alt;
    const bool operation_check_74 = window.dispatch_key(alt_c);
    require(operation_check_74, "an active overlay mnemonic must execute through shared command authority");
    const bool operation_check_75 = copy_count == 1U;
    require(operation_check_75, "an active overlay mnemonic must execute through shared command authority");
    const bool operation_check_76 = !overlay.is_open();
    require(operation_check_76, "an active overlay mnemonic must execute through shared command authority");

    (*strip).use_mnemonic = false;
    const bool operation_check_77 = !window.dispatch_key(alt_f);
    require(operation_check_77, "UseMnemonic false must leave the ampersand literal and revoke activation");
}

// A plain letter in an open menu is that item's mnemonic, without Alt, as
// in a native Windows menu: one match activates, several take the focus in
// turn, and no match leaves the menu open.
void test_menu_plain_letter_mnemonics() {
    std::shared_ptr<gui_forms::Panel> root = make_control<Panel>(StableId("letter.root"));
    std::shared_ptr<gui_forms::Button> owner = make_control<Button>(StableId("letter.owner"), "Owner");
    (*owner).set_requested_bounds({20.0, 20.0, 90.0, 28.0});
    (*root).add_child(owner);
    Window window(root, {360.0, 320.0});
    window.perform_layout();

    std::shared_ptr<gui_forms::Command> cut = std::make_shared<Command>("cut", "Cut");
    std::shared_ptr<gui_forms::Command> copy = std::make_shared<Command>("copy", "Copy");
    std::shared_ptr<gui_forms::Command> paste = std::make_shared<Command>("paste", "Paste");
    std::shared_ptr<gui_forms::Command> erase = std::make_shared<Command>("delete", "Delete");
    std::shared_ptr<gui_forms::Command> zoom = std::make_shared<Command>("zoom", "Zoom");
    (*erase).set_enabled(false);
    std::string trace;
    SubscriptionToken cut_invoked = (*cut).invoked().subscribe(RecordCommandId(trace));
    SubscriptionToken copy_invoked = (*copy).invoked().subscribe(RecordCommandId(trace));
    SubscriptionToken paste_invoked = (*paste).invoked().subscribe(RecordCommandId(trace));
    SubscriptionToken zoom_invoked = (*zoom).invoked().subscribe(RecordCommandId(trace));
    ContextMenu menu("letter.menu");
    menu.set_items({
        {"cut", MenuItemKind::command, cut, "Cu&t"},
        {"copy", MenuItemKind::command, copy, "&Copy"},
        {"close", MenuItemKind::command, cut, "&Close"},
        {"paste", MenuItemKind::command, paste, "&Paste"},
        {"delete", MenuItemKind::command, erase, "&Delete"},
        {"more", MenuItemKind::submenu, {}, "&More", {
            {"zoom", MenuItemKind::command, zoom, "&Zoom"},
        }},
    });

    TextInputEvent typed_p{"p"};
    menu.show(owner, {20.0, 50.0});
    require(window.dispatch_text(typed_p) && trace == "paste" && !menu.is_open(),
            "one matching plain letter must activate its item and close the menu");

    trace.clear();
    menu.show(owner, {20.0, 50.0});
    TextInputEvent typed_c{"c"};
    require(window.dispatch_text(typed_c), "a shared plain letter must be handled");
    Control::Ptr focused = window.focused_control();
    require(focused && (*focused).semantic_descriptor().name == "Copy" &&
                menu.is_open() && trace.empty(),
            "a shared plain letter must move the focus to the next match without activating");
    TextInputEvent typed_capital_c{"C"};
    require(window.dispatch_text(typed_capital_c), "a capital letter must match as well");
    focused = window.focused_control();
    require(focused && (*focused).semantic_descriptor().name == "Close" && trace.empty(),
            "a shared plain letter must move to the following match, ignoring case");
    require(window.dispatch_text(typed_c), "a shared plain letter must wrap round");
    focused = window.focused_control();
    require(focused && (*focused).semantic_descriptor().name == "Copy" && trace.empty(),
            "a shared plain letter must wrap round to the first match");

    TextInputEvent typed_x{"x"};
    TextInputEvent typed_d{"d"};
    TextInputEvent typed_two{"pc"};
    TextInputEvent composing{"p"};
    composing.composing = true;
    require(!window.dispatch_text(typed_x) && !window.dispatch_text(typed_d) &&
                !window.dispatch_text(typed_two) && !window.dispatch_text(composing) &&
                menu.is_open() && trace.empty(),
            "an unmatched, disabled, multi-character or composing input must leave the menu open");

    TextInputEvent typed_m{"m"};
    require(window.dispatch_text(typed_m), "a submenu's plain letter must be handled");
    focused = window.focused_control();
    require(focused && (*focused).semantic_descriptor().name == "Zoom" && menu.is_open(),
            "a submenu's plain letter must open it and focus its first item");
    TextInputEvent typed_z{"z"};
    require(window.dispatch_text(typed_z) && trace == "zoom" && !menu.is_open(),
            "a plain letter in a submenu must activate the submenu's item");

    trace.clear();
    menu.show(owner, {20.0, 50.0}, MenuOpenMode::pointer);
    require(window.dispatch_text(typed_p) && trace == "paste" && !menu.is_open(),
            "a plain letter must act while the menu panel itself has the focus");
}

// The first-letter jump: when no mnemonic matches, items without a mnemonic
// whose text starts with the letter are taken as mnemonics are (one
// activates, several take the focus in turn); a mnemonic always wins, and
// an item with a mnemonic never answers its first letter.
void test_menu_first_letter_jumps() {
    require(is_first_letter(U'o', "Open") && is_first_letter(U'O', "open") && !is_first_letter(U'p', "Open") &&
                !is_first_letter(U'o', "&Open") && !is_first_letter(U'x', "E&xit") &&
                !is_first_letter(U'&', "&&Co") && !is_first_letter(U'a', "") &&
                is_first_letter(U's', "Save&&Close"),
            "is_first_letter matches the first displayed letter of a text without a mnemonic");
    std::shared_ptr<gui_forms::Panel> root = make_control<Panel>(StableId("first.root"));
    std::shared_ptr<gui_forms::Button> owner = make_control<Button>(StableId("first.owner"), "Owner");
    (*owner).set_requested_bounds({20.0, 20.0, 90.0, 28.0});
    (*root).add_child(owner);
    Window window(root, {360.0, 320.0});
    window.perform_layout();

    std::shared_ptr<gui_forms::Command> open = std::make_shared<Command>("open", "Open");
    std::shared_ptr<gui_forms::Command> options = std::make_shared<Command>("options", "Options");
    std::shared_ptr<gui_forms::Command> save = std::make_shared<Command>("save", "Save");
    std::shared_ptr<gui_forms::Command> print = std::make_shared<Command>("print", "Print");
    std::shared_ptr<gui_forms::Command> edit = std::make_shared<Command>("edit", "Edit");
    std::shared_ptr<gui_forms::Command> exit = std::make_shared<Command>("exit", "Exit");
    (*print).set_enabled(false);
    std::string trace;
    SubscriptionToken open_invoked = (*open).invoked().subscribe(RecordCommandId(trace));
    SubscriptionToken options_invoked = (*options).invoked().subscribe(RecordCommandId(trace));
    SubscriptionToken save_invoked = (*save).invoked().subscribe(RecordCommandId(trace));
    SubscriptionToken edit_invoked = (*edit).invoked().subscribe(RecordCommandId(trace));
    SubscriptionToken exit_invoked = (*exit).invoked().subscribe(RecordCommandId(trace));
    ContextMenu menu("first.menu");
    menu.set_items({
        {"open", MenuItemKind::command, open, "Open"},
        {"options", MenuItemKind::command, options, "Options"},
        {"save", MenuItemKind::command, save, "Save"},
        {"print", MenuItemKind::command, print, "Print"},
        {"edit", MenuItemKind::command, edit, "Edit"},
        {"exit", MenuItemKind::command, exit, "E&xit"},
    });

    TextInputEvent typed_s{"s"};
    menu.show(owner, {20.0, 50.0});
    require(window.dispatch_text(typed_s) && trace == "save" && !menu.is_open(),
            "one first-letter match activates its item and closes the menu");

    trace.clear();
    menu.show(owner, {20.0, 50.0});
    TextInputEvent typed_o{"o"};
    // The menu opens with its first row, Open, focused; as with a shared
    // mnemonic (and a native menu), the search starts after the focused
    // row, so the first O goes on to Options and the next wraps to Open.
    require(window.dispatch_text(typed_o), "a shared first letter is handled");
    Control::Ptr focused = window.focused_control();
    require(focused && (*focused).semantic_descriptor().name == "Options" && menu.is_open() && trace.empty(),
            "a shared first letter moves the focus to the next match without activating");
    require(window.dispatch_text(typed_o), "the shared first letter again");
    focused = window.focused_control();
    require(focused && (*focused).semantic_descriptor().name == "Open" && trace.empty(),
            "the shared first letter wraps round to the first match");

    TextInputEvent typed_p{"p"};
    require(!window.dispatch_text(typed_p) && menu.is_open() && trace.empty(),
            "a disabled item's first letter matches nothing");
    TextInputEvent typed_e{"e"};
    require(window.dispatch_text(typed_e) && trace == "edit" && !menu.is_open(),
            "an item with a mnemonic does not answer its first letter: Edit is the only E");

    trace.clear();
    menu.show(owner, {20.0, 50.0});
    TextInputEvent typed_x{"x"};
    require(window.dispatch_text(typed_x) && trace == "exit" && !menu.is_open(),
            "a mnemonic still activates its item");
}

class MenuFontMetrics final : public TextMetricsProvider {
public:
    [[nodiscard]] ResolvedTextLayout resolve_text_layout_utf8(
        std::string_view text, FontSpec font) override {
        ResolvedTextLayout result = estimate_text_layout_utf8(text, font);
        result.logical_size = {
            static_cast<double>(text.size()) * (font.size + font.letter_spacing),
            font.size * 1.5};
        return result;
    }
};

void test_menu_font_controls_geometry_paint_and_hit_testing() {
    MenuFontMetrics metrics{};
    const std::shared_ptr<MenuStrip> strip = make_control<MenuStrip>(StableId("font.menu"));
    const std::shared_ptr<Command> command = std::make_shared<Command>("font.open", "Open");
    (*strip).set_items({
        {"font.first", "First", {{"first.open", MenuItemKind::command, command}}},
        {"font.second", "Second", {{"second.open", MenuItemKind::command, command}}},
    });
    require((*strip).font.read() == FontSpec{FontRole::control, 10.5, 400, false, 0.12},
            "menu font must retain its existing default");
    Window window(strip, {600.0, 80.0});
    window.set_text_metrics_provider(&metrics);
    window.perform_layout();
    const double old_width = (*strip).semantic_virtual_children().front().bounds.width;
    const FontSpec chosen{FontRole::content, 20.0, 800, true, 1.0};
    (*strip).font = chosen;
    (*strip).selected_item_id = std::string("font.first");
    window.perform_layout();
    const std::vector<SemanticNode> nodes = (*strip).semantic_virtual_children();
    require((*strip).font.read() == chosen && nodes.front().bounds.width == 127.0 &&
                nodes.front().bounds.width > old_width &&
                (*strip).measure({600.0, 100.0}).height == 40.0,
            "menu measurement and semantic bounds must use the chosen font metrics");
    test_support::TypographyPainter painter{};
    (*strip).on_paint(painter, {0.0, 0.0, 600.0, 80.0});
    const test_support::PaintedText* first = painter.find("First");
    const test_support::PaintedText* second = painter.find("Second");
    require(first && second && (*first).font == chosen && (*second).font == chosen,
            "selected and normal menu labels must preserve the chosen heavier weight and typography");
    const bool operation_check_78 = window.dispatch_pointer({PointerAction::down, PointerButton::primary,
                                     {old_width + 2.0, 12.0}});
    require(operation_check_78, "font-expanded menu area must hit the same first item painted there");
    const bool operation_check_79 = active_is(*strip, 0U);
    require(operation_check_79, "font-expanded menu area must hit the same first item painted there");
    (*strip).close();
    window.set_text_scale(1.5);
    window.perform_layout();
    require((*strip).semantic_virtual_children().front().bounds.width > nodes.front().bounds.width,
            "menu geometry must also follow the effective text scale");
    const double invalid[] = {0.0, -1.0, std::numeric_limits<double>::infinity(),
                              std::numeric_limits<double>::quiet_NaN()};
    for (const double size : invalid) {
        FontSpec malformed = chosen;
        malformed.size = size;
        bool rejected{};
        try { (*strip).font = malformed; }
        catch (const std::invalid_argument&) { rejected = true; }
        require(rejected && (*strip).font.read() == chosen,
                "invalid menu font sizes must preserve the previous typography");
    }
    FontSpec malformed = chosen;
    malformed.letter_spacing = std::numeric_limits<double>::quiet_NaN();
    bool rejected{};
    try { (*strip).font = malformed; }
    catch (const std::invalid_argument&) { rejected = true; }
    require(rejected && (*strip).font.read() == chosen,
            "invalid menu tracking must be rejected without mutation");
}

} // namespace

// The menu strip anatomy declares the drop-downs' icon gutter as a well
// part, so that a theme can style `menu-strip::part(gutter)`; the strip
// itself has no gutter and publishes the part absent (the drop-down panels
// paint it).
void test_menu_strip_declares_the_drop_down_gutter() {
    const std::shared_ptr<MenuStrip> strip = make_control<MenuStrip>(StableId("gutter.strip"));
    const ControlAnatomy& anatomy = (*strip).anatomy();
    bool declared = false;
    for (const PartDeclaration& part : anatomy.parts) {
        if (part.name == "gutter") declared = part.role == PartRole::well;
    }
    require(declared, "the menu strip anatomy must declare the gutter as a well part");
    const MenuStrip::Parts parts = (*strip).parts();
    require(!parts.gutter.present, "the menu strip itself must publish its gutter absent");
    require(parts.gutter.bounds.empty(), "an absent gutter must publish empty bounds");
}

// Audit N111: a menu row's gutters, marks and label position follow the
// text scale, as its font and height do.
double scaled_menu_label_x(double scale, double& panel_width) {
    std::shared_ptr<gui_forms::Panel> root = make_control<Panel>(StableId("scaled.root"));
    std::shared_ptr<gui_forms::Button> owner = make_control<Button>(StableId("scaled.owner"), "Menu");
    (*owner).set_requested_bounds({4.0, 4.0, 80.0, 30.0});
    (*root).add_child(owner);
    Window window(root, {600.0, 400.0});
    window.set_text_scale(scale);
    window.perform_layout();
    require(window.request_focus(owner), "the scaled menu owner takes focus");
    const std::shared_ptr<Command> command = std::make_shared<Command>("scaled.open", "Open");
    ContextMenu menu("scaled.menu");
    menu.set_items({{"open", MenuItemKind::check, command}});
    menu.show(owner, {20.0, 20.0});
    window.perform_layout();
    const Control::Ptr row = window.find("scaled.menu.overlay.row.open");
    const Control::Ptr panel = window.find("scaled.menu.overlay.panel.0");
    require(row != nullptr && panel != nullptr, "the scaled menu shows its row");
    panel_width = (*panel).absolute_bounds().width;
    test_support::TypographyPainter painter{};
    const Rect bounds = (*row).absolute_bounds();
    (*row).on_paint(painter, {0.0, 0.0, bounds.width, bounds.height});
    const test_support::PaintedText* label = painter.find("Open");
    require(label != nullptr, "the scaled menu paints its label");
    const double x = (*label).origin.x;
    menu.close();
    return x;
}

void test_menu_row_insets_follow_the_text_scale() {
    double single_width = 0.0;
    double double_width = 0.0;
    const double single = scaled_menu_label_x(1.0, single_width);
    const double doubled = scaled_menu_label_x(2.0, double_width);
    require(single > 0.0 && std::abs(doubled - single * 2.0) < 0.01,
            "at text scale 2 the label starts twice as far in");
    require(double_width > single_width * 1.8, "at text scale 2 the menu's gutters widen with its text");
}

// Destroys the menu from its item's command, as a command that removes and
// drops the control owning the menu does.
class DestroyMenu final {
public:
    explicit DestroyMenu(std::unique_ptr<ContextMenu>& menu) : menu_(menu) {}
    void operator()(const CommandInvocation&) const { menu_.reset(); }

private:
    std::unique_ptr<ContextMenu>& menu_;
};

// Closes the menu when its owner loses the focus, as an owner that closes
// its drop-down on leaving does.
class CloseOnLeave final {
public:
    explicit CloseOnLeave(ContextMenu& menu) : menu_(menu) {}
    void operator()(bool focused) const {
        if (!focused) menu_.close();
    }

private:
    ContextMenu& menu_;
};

// A-gf-controls-06-F1: a command that destroys the menu ends the
// activation without touching the menu again. A-gf-controls-06-F2: a focus
// handler that closes the menu while it opens leaves it closed, its focus
// scope ended.
void test_context_menu_survives_its_handlers() {
    std::shared_ptr<gui_forms::Panel> root = make_control<Panel>(StableId("doomed.root"));
    std::shared_ptr<gui_forms::Button> owner = make_control<Button>(StableId("doomed.owner"), "Menu");
    std::shared_ptr<gui_forms::Button> other = make_control<Button>(StableId("doomed.other"), "Other");
    (*owner).set_requested_bounds({4.0, 4.0, 80.0, 30.0});
    (*other).set_requested_bounds({100.0, 4.0, 80.0, 30.0});
    (*root).add_child(owner);
    (*root).add_child(other);
    Window window(root, {320.0, 190.0});
    require(window.request_focus(owner), "the menu owner takes focus");
    std::shared_ptr<Command> closing = std::make_shared<Command>("doomed.close", "Close");
    std::unique_ptr<ContextMenu> menu = std::make_unique<ContextMenu>("doomed.menu");
    (*menu).set_items({MenuItemSpec("close", MenuItemKind::command, closing)});
    SubscriptionToken destroyer = (*closing).invoked().subscribe(DestroyMenu(menu));
    (*menu).show(owner, {20.0, 20.0});
    require(window.dispatch_key({KeyAction::down, PhysicalKey::end}) &&
                window.dispatch_key({KeyAction::down, PhysicalKey::enter}),
            "Enter chooses the item");
    require(!menu && window.find("doomed.menu.overlay.row.close") == nullptr,
            "the command destroyed the menu and its rows are gone");
    destroyer.disconnect();

    require(window.request_focus(owner), "the owner takes focus again");
    ContextMenu leaving("leaving.menu");
    leaving.set_items({MenuItemSpec("item", MenuItemKind::command, {}, "Item")});
    SubscriptionToken closer = (*owner).focus_observed().subscribe(CloseOnLeave(leaving));
    leaving.show(owner, {20.0, 20.0});
    closer.disconnect();
    require(!leaving.is_open() && window.find("leaving.menu.overlay.row.item") == nullptr,
            "a menu its opening focus handler closed stays closed");
    require(window.request_focus(other), "no focus scope of the closed menu holds the focus");
}

// N2 (state hunt, 2026-11-23): disposing the control with its menu open
// closes the menu while the control is no longer alive; the menu's close
// report must not reach a repaint (the refusal left a noexcept function and
// ended the process). The window comes to rest, as the breaker's last step.
void test_menu_strip_disposed_with_its_menu_open() {
    std::shared_ptr<gui_forms::Panel> root = make_control<Panel>(StableId("disposed.root"));
    std::shared_ptr<gui_forms::MenuStrip> strip = make_control<MenuStrip>(StableId("disposed.strip"));
    (*strip).set_requested_bounds({0.0, 0.0, 320.0, 24.0});
    (*root).add_child(strip);
    std::shared_ptr<gui_forms::Command> open = std::make_shared<Command>("file.open", "Open");
    (*strip).set_items({{"disposed.file", "File", {{"file.open", MenuItemKind::command, open}}}});
    Window window(root, {320.0, 190.0});
    require((*strip).open(0U, MenuOpenMode::pointer) && (*strip).is_open(), "the strip's menu opens");
    (*strip).dispose();
    static_cast<void>((*root).remove_child((*strip).runtime_id()));
    window.perform_layout();
    require(window.focus_scope_depth() == 0U && !window.captured_control(),
            "disposing the strip with its menu open closes the menu and its focus scope");
}

// is_open follows the strip's drop-down: closed before any press, open
// once a press on an item shows its menu, closed again after close(), which
// also ends the menu's focus scope and reports the close once. close() on a
// closed strip changes and raises nothing.
void test_menu_strip_is_open_follows_close() {
    std::shared_ptr<gui_forms::Panel> root = make_control<Panel>(StableId("closing.root"));
    std::shared_ptr<gui_forms::MenuStrip> strip = make_control<MenuStrip>(StableId("closing.strip"));
    (*strip).set_requested_bounds({0.0, 0.0, 320.0, 24.0});
    (*root).add_child(strip);
    std::shared_ptr<gui_forms::Command> open = std::make_shared<Command>("file.open", "Open");
    (*strip).set_items({{"closing.file", "File", {{"file.open", MenuItemKind::command, open}}}});
    Window window(root, {320.0, 190.0});
    window.perform_layout();
    std::vector<std::string> changes{};
    const SubscriptionToken reported = (*strip).open_changed().subscribe(RecordStripOpenChange(changes));
    require(!(*strip).is_open() && window.focus_scope_depth() == 0U, "a strip starts closed");

    const std::vector<MenuStrip::Item> items = (*strip).realized_items();
    require(items.size() == 1U, "the strip realizes its one item");
    const Rect file = items[0].parts.menu_item.bounds;
    const Point file_centre{file.x + file.width / 2.0, file.y + file.height / 2.0};
    require(window.dispatch_pointer({PointerAction::down, PointerButton::primary, file_centre}),
            "the press on the item is handled");
    require((*strip).is_open() && active_is(*strip, 0U) && window.focus_scope_depth() == 1U,
            "a press on the item opens its menu in a focus scope");
    require(changes == std::vector<std::string>{"0"}, "the opening is reported once, with the item");

    (*strip).close();
    require(!(*strip).is_open() && (*strip).active_index().absent() && window.focus_scope_depth() == 0U,
            "close() closes the menu and ends its focus scope");
    require(changes == std::vector<std::string>{"0", "closed"}, "the close is reported once");
    (*strip).close();
    require(!(*strip).is_open() && changes.size() == 2U, "closing a closed strip changes and raises nothing");
}

// The centre of `row`, in window coordinates.
Point row_centre(const Control::Ptr& row) {
    const Rect bounds = (*row).absolute_bounds();
    return Point{bounds.x + bounds.width / 2.0, bounds.y + bounds.height / 2.0};
}

// Whether the semantic node `id` reports its submenu open.
bool row_expanded(Window& window, std::string_view id) {
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    const SemanticNode* node = find_semantic(snapshot.roots, id);
    return node != nullptr && has_semantic_state((*node).states, SemanticState::expanded);
}

// Moving from one submenu row to another opens the second row's submenu and
// closes the first's: the row left behind must lose its open state (the
// semantic expanded state and the open plate), not keep it beside the row
// now open.
void test_submenu_switch_releases_the_row_it_leaves() {
    std::shared_ptr<gui_forms::Panel> root = make_control<Panel>(StableId("root"));
    std::shared_ptr<gui_forms::Button> owner = make_control<Button>(StableId("owner"), "Open");
    (*owner).set_requested_bounds({20.0, 20.0, 120.0, 32.0});
    (*root).add_child(owner);
    Window window(root, {600.0, 400.0});
    PresentationSettings instant = window.presentation_settings();
    instant.pointer.menu_show_milliseconds = 0U;
    window.set_presentation_settings(instant);
    std::shared_ptr<gui_forms::Command> first = std::make_shared<Command>("first.go", "Go");
    std::shared_ptr<gui_forms::Command> second = std::make_shared<Command>("second.go", "Go");
    ContextMenu menu("switch.context");
    menu.set_items({
        {"first", MenuItemKind::submenu, {}, "First", {{"first.go", MenuItemKind::command, first}}},
        {"second", MenuItemKind::submenu, {}, "Second", {{"second.go", MenuItemKind::command, second}}},
    });
    menu.show(owner, {100.0, 100.0}, MenuOpenMode::pointer);
    const Control::Ptr first_row = window.find("switch.context.overlay.row.first");
    const Control::Ptr second_row = window.find("switch.context.overlay.row.second");
    require(first_row && second_row, "both submenu rows must show");
    PointerEvent move{};
    move.action = PointerAction::move;
    move.pointer_id = 1U;
    move.position = row_centre(second_row);
    static_cast<void>(window.dispatch_pointer(move));
    require(row_expanded(window, "switch.context.overlay.row.second") && !row_expanded(window, "switch.context.overlay.row.first"),
            "resting on the second row opens its submenu");
    move.position = row_centre(first_row);
    static_cast<void>(window.dispatch_pointer(move));
    require(row_expanded(window, "switch.context.overlay.row.first"), "resting on the first row opens its submenu");
    require(!row_expanded(window, "switch.context.overlay.row.second"),
            "the row whose submenu closed is no longer open (it kept its open plate and expanded state)");
    menu.close();
}

int main() {
    try {
        test_menu_strip_disposed_with_its_menu_open();
        test_context_menu_rows_held_past_the_close();
        test_context_menu_command_snapshot_keyboard_nesting_and_restore();
        test_context_menu_scroll_and_validation_bounds();
        test_context_menu_items_without_commands();
        test_context_menu_survives_its_handlers();
        test_item_ids_follow_the_stable_id_segment_rule();
        test_menu_strip_retained_switching_commands_and_semantics();
        test_menu_mnemonics_strip_markers_and_overlay_activation();
        test_white_space_is_no_mnemonic();
        test_menu_bar_keyboard_entry();
        test_menu_plain_letter_mnemonics();
        test_menu_first_letter_jumps();
        test_menu_font_controls_geometry_paint_and_hit_testing();
        test_menu_strip_declares_the_drop_down_gutter();
        test_menu_row_insets_follow_the_text_scale();
        test_menu_with_every_command_hidden_stays_closed();
        test_menu_strip_is_open_follows_close();
        test_submenu_switch_releases_the_row_it_leaves();
        std::cout << "gui_forms_menu_controls_tests: all tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "gui_forms_menu_controls_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
