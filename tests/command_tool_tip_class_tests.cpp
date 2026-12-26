// The class of defect "a command bar drops its tooltips" (owner,
// 2026-12-06: losing tooltips when Plan Paint moved to the ribbon was found
// by a user, not a test). For every command that a Ribbon, a RibbonGallery,
// a ToolStrip or a Quick Access Toolbar presents, resting the pointer on it
// shows a tooltip: its own text where it has one, else its label (its
// accessible name). The commands are not listed here: each presenter's
// published semantic tree is walked, so a command added to any of them, a
// new kind of command, or a migration to another presenter that stops
// publishing tooltip parts (publishes_item_tool_tips, tool_tip_items) fails
// here without the test changing.

#include "gui_forms/commands/command/command.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/quick_access_toolbar.hpp"
#include "gui_forms/controls/ribbon.hpp"
#include "gui_forms/controls/ribbon_gallery.hpp"
#include "gui_forms/controls/tool_strip.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/resources/application_resources/application_resources.hpp"
#include "gui_forms/scheduler/types/scheduler_types.hpp"
#include "gui_forms/semantics/types/semantic_types.hpp"
#include "gui_forms/surface_root/tool_tips/tool_tips.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}

// The roles a command takes in a command bar's published tree: a button
// (its split and drop-down forms) or a gallery's item.
bool presents_command(SemanticRole role) {
    const bool command = role == SemanticRole::button || role == SemanticRole::split_button ||
                         role == SemanticRole::menu_button || role == SemanticRole::list_item;
    return command;
}

// Every command node of `nodes` that is on screen (laid out with an area),
// depth first.
void collect_commands(const std::vector<SemanticNode>& nodes, std::vector<SemanticNode>& commands) {
    for (const SemanticNode& node : nodes) {
        if (presents_command(node.role) && node.bounds.width > 0.0 && node.bounds.height > 0.0) commands.push_back(node);
        collect_commands(node.children, commands);
    }
}

Point centre(Rect bounds) {
    const Point point{bounds.x + bounds.width * 0.5, bounds.y + bounds.height * 0.5};
    return point;
}

// Short delays, so each hover's wake is the tooltip's; disabled commands
// show theirs too (a gallery's scroll-up is disabled at its top), so every
// command on screen is held to the rule.
void quick_tool_tips(Window& window) {
    ToolTipSettings settings = window.tool_tip_settings();
    settings.show_when_disabled = true;
    settings.initial_delay = std::chrono::milliseconds{1};
    settings.reshow_delay = std::chrono::milliseconds{1};
    settings.auto_pop_delay = std::chrono::milliseconds{0};
    window.set_tool_tip_settings(settings);
}

// Rests the pointer on every command `presenter` publishes, in `window`
// (whose root is the presenter, at the origin), and requires each to show
// its tooltip text or, without one, its label. `minimum` is how many
// commands the fixture puts on screen, so a presenter that publishes none
// fails too.
void every_command_shows_a_tool_tip(Window& window, const Control& presenter, std::size_t minimum,
                                    const std::string& what) {
    quick_tool_tips(window);
    window.perform_layout();
    std::vector<SemanticNode> commands;
    collect_commands(presenter.semantic_virtual_children(), commands);
    require(commands.size() >= minimum, what + ": the presenter publishes the commands on screen");
    for (const SemanticNode& command : commands) {
        const std::string expected = command.tool_tip.empty() ? command.name : command.tool_tip;
        require(!expected.empty(), what + ": the command " + command.stable_id + " has a label or a tooltip");
        // Off every command first, so the next rest starts a new tooltip.
        static_cast<void>(window.dispatch_pointer({PointerAction::leave, PointerButton::none, Point{-10.0, -10.0}}));
        static_cast<void>(window.dispatch_pointer({PointerAction::move, PointerButton::none, centre(command.bounds)}));
        for (std::size_t wakes = 0U; wakes < 4U && !window.tool_tip_visible(); ++wakes) {
            const stxlib::Optional<FrameTime> wake = window.next_wake();
            if (wake.absent()) break;
            static_cast<void>(window.poll_frame_schedule(*wake.value()));
        }
        require(window.tool_tip_visible(), what + ": resting on " + command.stable_id + " shows a tooltip");
        require(window.tool_tip_text() == expected,
                what + ": " + command.stable_id + " shows \"" + window.tool_tip_text() + "\", not \"" + expected + "\"");
    }
}

// One premultiplied BGRA pixel per byte quad, opaque grey: a command icon.
ImageId load_icon(ApplicationResources& resources) {
    constexpr std::uint32_t side = 2U;
    constexpr std::uint64_t row_bytes = side * 4U;
    std::array<std::byte, row_bytes * side> pixels{};
    pixels.fill(std::byte{128});
    const ImageLoadResult loaded = resources.load_bgra32_premultiplied(side, side, row_bytes, pixels);
    require(static_cast<bool>(loaded), "the fixture icon loads");
    return loaded.image;
}

struct Commands final {
    std::shared_ptr<ApplicationResources> resources = std::make_shared<ApplicationResources>();
    ImageId icon = load_icon(*resources);
    std::shared_ptr<Command> paste = std::make_shared<Command>("paste", "Paste");
    std::shared_ptr<Command> cut = std::make_shared<Command>("cut", "Cut");
    std::shared_ptr<Command> copy = std::make_shared<Command>("copy", "&Copy");
    std::shared_ptr<Command> bold = std::make_shared<Command>("bold", "Bold");
    std::shared_ptr<Command> choice = std::make_shared<Command>("choice", "Choice");
    std::shared_ptr<Command> save = std::make_shared<Command>("save", "Save");
    std::shared_ptr<Command> undo = std::make_shared<Command>("undo", "Undo");
};

// Every kind of ribbon command that is a button: large with an image, split,
// compact with a label, an icon alone (show_label false: the tooltip is the
// only name the user sees), a drop-down, and a group's dialog launcher.
void ribbon_commands() {
    const Commands commands;
    RibbonTabSpec home{.stable_id = "home", .text = "&Home"};
    RibbonGroupSpec clipboard{.stable_id = "clipboard", .caption = "Clipboard", .dialog_launcher = true};
    clipboard.commands.push_back({.stable_id = "paste", .kind = RibbonCommandKind::split, .command = commands.paste,
                                  .image = commands.icon,
                                  .drop_down = {MenuItemSpec("paste.special", MenuItemKind::command, commands.choice,
                                                             "Paste special")}});
    clipboard.commands.push_back({.stable_id = "cut", .size = RibbonCommandSize::compact, .command = commands.cut});
    clipboard.commands.push_back({.stable_id = "copy", .size = RibbonCommandSize::compact, .command = commands.copy});
    clipboard.commands.push_back({.stable_id = "bold", .kind = RibbonCommandKind::toggle,
                                  .size = RibbonCommandSize::compact, .command = commands.bold,
                                  .image = commands.icon, .show_label = false});
    RibbonGroupSpec tables{.stable_id = "tables", .caption = "Tables"};
    tables.commands.push_back({.stable_id = "table", .kind = RibbonCommandKind::drop_down, .text = "Table",
                               .image = commands.icon,
                               .drop_down = {MenuItemSpec("table.insert", MenuItemKind::command, commands.choice,
                                                          "Insert table")}});
    home.groups.push_back(std::move(clipboard));
    home.groups.push_back(std::move(tables));
    std::vector<RibbonTabSpec> tabs;
    tabs.push_back(std::move(home));
    std::shared_ptr<Ribbon> ribbon = make_control<Ribbon>(StableId("ribbon"));
    (*ribbon).set_tabs(std::move(tabs));
    // The stock ribbon: a 27-unit rail over a 94-unit command plane.
    Window window(ribbon, {900.0, 130.0}, commands.resources);
    every_command_shows_a_tool_tip(window, *ribbon, 5U, "Ribbon");
}

// A gallery's items, in the ribbon's in-place form.
void ribbon_gallery_items() {
    std::shared_ptr<RibbonGallery> gallery = make_control<RibbonGallery>(StableId("gallery"));
    (*gallery).item_size = Size{40.0, 40.0};
    (*gallery).visible_rows = 2U;
    (*gallery).set_column_range(3U, 6U);
    (*gallery).columns = 6U;
    std::vector<RibbonGalleryItem> items;
    for (std::size_t index = 0U; index < 8U; ++index) {
        RibbonGalleryItem item;
        item.stable_id = "item." + std::to_string(index);
        item.label = "Style " + std::to_string(index);
        items.push_back(std::move(item));
    }
    (*gallery).set_items({}, std::move(items));
    Window window(gallery, {300.0, 100.0});
    every_command_shows_a_tool_tip(window, *gallery, 4U, "RibbonGallery");
}

// A strip's buttons: one from a command, one with text alone, one with an
// image alone and a tooltip of its own.
void tool_strip_items() {
    const Commands commands;
    std::shared_ptr<ToolStrip> strip = make_control<ToolStrip>(StableId("strip"));
    (*strip).set_items({
        {.stable_id = "save", .command = commands.save},
        {.stable_id = "plain", .text = "Plain"},
        {.stable_id = "pictured", .tool_tip_text = "Pictured", .image = commands.icon},
    });
    Window window(strip, {480.0, 25.0}, commands.resources);
    every_command_shows_a_tool_tip(window, *strip, 3U, "ToolStrip");
}

// The Quick Access Toolbar's commands, and its customize button.
void quick_access_toolbar_commands() {
    const Commands commands;
    std::shared_ptr<QuickAccessToolbar> toolbar = make_control<QuickAccessToolbar>(StableId("qat"));
    (*toolbar).set_commands({{.command = commands.save}, {.command = commands.undo}});
    Window window(toolbar, {320.0, 25.0}, commands.resources);
    every_command_shows_a_tool_tip(window, *toolbar, 2U, "QuickAccessToolbar");
}

} // namespace

int main() {
    ribbon_commands();
    ribbon_gallery_items();
    tool_strip_items();
    quick_access_toolbar_commands();
    return 0;
}
