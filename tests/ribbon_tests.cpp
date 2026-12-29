// Ribbon (stage RB, phase 1): tab row and command plane geometry, groups
// with captions and dialog launchers, one command path for pointer,
// keyboard, mnemonic and accessibility, command state repainting only its
// command, minimizing by a tab click, hosted controls, menus, semantics, the
// F6 region and refusals.

#include "gui_forms/anatomy/types/anatomy_types.hpp"
#include "gui_forms/binding/property_type/property_type.hpp"
#include "gui_forms/commands/command/command.hpp"
#include "gui_forms/commands/types/command_types.hpp"
#include "gui_forms/components/context_menu/context_menu.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/check_box.hpp"
#include "gui_forms/controls/combo_box.hpp"
#include "gui_forms/controls/numeric_up_down.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/quick_access_toolbar.hpp"
#include "gui_forms/controls/ribbon.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/event/subscription_token/subscription_token.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/resources/application_resources/application_resources.hpp"
#include "gui_forms/resources/types/image_resource_types.hpp"
#include "gui_forms/rules/rule/rule.hpp"
#include "gui_forms/semantics/types/semantic_types.hpp"
#include "gui_forms/text/markdown/markdown.hpp"
#include "gui_forms/engine/part_painting/part_painting.hpp"
#include "gui_forms/theme/theme/theme.hpp"
#include "gui_forms/theme/types/theme_types.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"
#include "support/theme_definition_heap.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}

class RecordingPainter final : public Painter {
public:
    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    void fill_rect(Rect, Color) override {}
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point, Point, Color, double) override { ++lines; }
    void draw_text_utf8(Point, std::string_view text, FontSpec, Color) override { texts.emplace_back(text); }
    void draw_image(ImageId, Rect, double) override { ++images; }

    std::vector<std::string> texts;
    int lines{};
    int images{};
};

bool painted(const RecordingPainter& painter, std::string_view text) {
    for (const std::string& seen : painter.texts) {
        if (seen == text) return true;
    }
    return false;
}

struct CountInvocation final {
    int* count{};
    void operator()(const CommandInvocation&) const { ++*count; }
};

struct RecordClick final {
    std::vector<std::string>* seen{};
    void operator()(const RibbonCommandClick& click) const { (*seen).push_back(click.command_id); }
};

struct RecordHelp final {
    std::vector<std::string>* seen{};
    void operator()(const RibbonHelpRequest& request) const { (*seen).push_back(request.tab_id); }
};

struct RecordLaunch final {
    std::vector<std::string>* seen{};
    void operator()(const RibbonDialogLaunch& launch) const { (*seen).push_back(launch.group_id); }
};

// One premultiplied BGRA pixel per byte quad, opaque grey: a command icon.
constexpr std::uint32_t icon_side = 2U;
constexpr std::uint64_t icon_row_bytes = icon_side * 4U;

ImageId load_icon(ApplicationResources& resources) {
    std::array<std::byte, icon_row_bytes * icon_side> pixels{};
    pixels.fill(std::byte{128});
    const ImageLoadResult loaded = resources.load_bgra32_premultiplied(icon_side, icon_side, icon_row_bytes, pixels);
    require(static_cast<bool>(loaded), "the fixture icon loads");
    return loaded.image;
}

// The commands and the resources every fixture window shares: the icons the
// sample tabs name are registered there, so a window built with them draws
// them (a made-up ImageId is refused as stale).
struct Commands final {
    Commands() : paste_image(load_icon(*resources)), bold_image(load_icon(*resources)) {}

    std::shared_ptr<ApplicationResources> resources = std::make_shared<ApplicationResources>();
    ImageId paste_image{};
    ImageId bold_image{};
    std::shared_ptr<Command> paste = std::make_shared<Command>("paste", "Paste");
    std::shared_ptr<Command> cut = std::make_shared<Command>("cut", "Cut");
    std::shared_ptr<Command> copy = std::make_shared<Command>("copy", "&Copy");
    std::shared_ptr<Command> bold = std::make_shared<Command>("bold", "Bold");
    std::shared_ptr<Command> choice = std::make_shared<Command>("choice", "Choice");
};

std::vector<RibbonTabSpec> sample_tabs(const Commands& commands) {
    std::vector<RibbonTabSpec> tabs;
    RibbonTabSpec home{.stable_id = "home", .text = "&Home"};
    RibbonGroupSpec clipboard{.stable_id = "clipboard", .caption = "Clipboard", .dialog_launcher = true};
    clipboard.commands.push_back({.stable_id = "paste", .kind = RibbonCommandKind::split,
                                  .command = commands.paste, .image = commands.paste_image,
                                  .drop_down = {MenuItemSpec("paste.special", MenuItemKind::command, commands.choice,
                                                             "Paste special")}});
    clipboard.commands.push_back({.stable_id = "cut", .size = RibbonCommandSize::compact, .command = commands.cut});
    clipboard.commands.push_back({.stable_id = "copy", .size = RibbonCommandSize::compact, .command = commands.copy});
    clipboard.commands.push_back({.stable_id = "bold", .kind = RibbonCommandKind::toggle,
                                  .size = RibbonCommandSize::compact, .command = commands.bold,
                                  .image = commands.bold_image, .show_label = false});
    RibbonGroupSpec font{.stable_id = "font", .caption = "Font"};
    font.commands.push_back({.stable_id = "font-name", .kind = RibbonCommandKind::combo_box, .text = "Font",
                             .choices = {"Portsmouth", "Carlito"}});
    font.commands.push_back({.stable_id = "font-size", .kind = RibbonCommandKind::numeric_up_down, .text = "Size"});
    font.commands.push_back({.stable_id = "strike", .kind = RibbonCommandKind::check_box, .text = "Strike"});
    home.groups.push_back(std::move(clipboard));
    home.groups.push_back(std::move(font));
    RibbonTabSpec insert{.stable_id = "insert", .text = "&Insert"};
    RibbonGroupSpec tables{.stable_id = "tables", .caption = "Tables"};
    tables.commands.push_back({.stable_id = "table", .kind = RibbonCommandKind::drop_down, .text = "Table",
                               .drop_down = {MenuItemSpec("table.insert", MenuItemKind::command, commands.choice,
                                                          "Insert table")}});
    tables.commands.push_back({.stable_id = "find", .kind = RibbonCommandKind::text_box, .text = "Find"});
    insert.groups.push_back(std::move(tables));
    tabs.push_back(std::move(home));
    tabs.push_back(std::move(insert));
    return tabs;
}

std::shared_ptr<Ribbon> sample_ribbon(const Commands& commands) {
    std::shared_ptr<Ribbon> ribbon = make_control<Ribbon>(StableId("ribbon"));
    (*ribbon).set_tabs(sample_tabs(commands));
    (*ribbon).set_application_menu({MenuItemSpec("file.open", MenuItemKind::command, commands.choice, "Open")});
    return ribbon;
}

// A borrow into `items`, which must outlive it: temporaries are refused
// (house style §1).
const Ribbon::CommandItem* find_command(const std::vector<Ribbon::CommandItem>& items, std::string_view id) {
    for (const Ribbon::CommandItem& item : items) {
        if (item.stable_id == id) return &item;
    }
    return nullptr;
}
const Ribbon::CommandItem* find_command(std::vector<Ribbon::CommandItem>&& items, std::string_view id) = delete;

// The item `id` names, which must be there: a missing one ends the test
// rather than dereferencing null. A borrow into `items`, as find_command is.
const Ribbon::CommandItem& command_named(const std::vector<Ribbon::CommandItem>& items, std::string_view id) {
    const Ribbon::CommandItem* const found = find_command(items, id);
    require(found != nullptr, "the item the test names is realized");
    return *found;
}
const Ribbon::CommandItem& command_named(std::vector<Ribbon::CommandItem>&& items, std::string_view id) = delete;

Point centre(Rect bounds) {
    const Point point{bounds.x + bounds.width * 0.5, bounds.y + bounds.height * 0.5};
    return point;
}

void click(Window& window, Point point) {
    static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, point}));
    static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, point}));
}

bool key(Window& window, std::uint32_t physical, Modifier modifiers = Modifier::none) {
    KeyEvent event{KeyAction::down, physical};
    event.modifiers = modifiers;
    const bool handled = window.dispatch_key(event);
    return handled;
}

void geometry() {
    const Commands commands;
    std::shared_ptr<Ribbon> ribbon = sample_ribbon(commands);
    Window window(ribbon, {900.0, 121.0}, commands.resources);
    window.perform_layout();
    const ControlAnatomy& anatomy = (*ribbon).anatomy();
    require(validate_control_anatomy(anatomy).defect == AnatomyDefect::none && anatomy.control_id == "ribbon" &&
                anatomy.item_systems.size() == 3U,
            "Ribbon publishes a valid anatomy with tab, group and command systems");
    require((*ribbon).measure({900.0, 400.0}).height == 27.0 + 94.0,
            "the ribbon fits its 27-unit rail and three 24-unit commands with their caption and padding");
    const Ribbon::Parts parts = (*ribbon).parts();
    require(parts.tab_rail.present && parts.application_button.present && parts.command_plane.present &&
                parts.command_plane.bounds.y == parts.tab_rail.bounds.height,
            "the tab row is above the command plane");
    require(find_part(anatomy, "help_button").present() && !parts.help_button.present,
            "the help button's part is reserved and not yet placed (owner, N4)");
    const std::vector<Ribbon::Tab> tabs = (*ribbon).realized_tabs();
    require(tabs.size() == 2U && tabs[0].states.selected && !tabs[1].states.selected &&
                tabs[0].parts.tab.bounds.x >= parts.application_button.bounds.x + parts.application_button.bounds.width,
            "the tabs follow the File tab and the first is selected");
    const std::vector<Ribbon::Group> groups = (*ribbon).realized_groups();
    require(groups.size() == 2U && groups[0].parts.group_launcher.present && !groups[1].parts.group_launcher.present &&
                groups[0].parts.group_caption.present && groups[0].parts.group_divider.present &&
                groups[1].parts.group_region.bounds.x >= groups[0].parts.group_region.bounds.x +
                                                             groups[0].parts.group_region.bounds.width - 0.001,
            "groups sit side by side with captions, dividers and authored launchers");
    const std::vector<Ribbon::CommandItem> items = (*ribbon).realized_commands();
    const Ribbon::CommandItem* paste = find_command(items, "paste");
    const Ribbon::CommandItem* cut = find_command(items, "cut");
    const Ribbon::CommandItem* copy = find_command(items, "copy");
    const Ribbon::CommandItem* bold = find_command(items, "bold");
    require(paste != nullptr && (*paste).parts.command_icon.present && (*paste).parts.command_label.present &&
                (*paste).parts.command_arrow.present &&
                (*paste).parts.command_face.bounds.y + (*paste).parts.command_face.bounds.height <=
                    (*paste).parts.command_arrow.bounds.y + 0.001,
            "a large split shows its icon on its face over its label and arrow");
    require(cut != nullptr && copy != nullptr &&
                (*cut).parts.command_face.bounds.x == (*copy).parts.command_face.bounds.x &&
                (*copy).parts.command_face.bounds.y > (*cut).parts.command_face.bounds.y &&
                (*cut).parts.command_face.bounds.x > (*paste).parts.command_face.bounds.x,
            "small commands stack in a column beside the large one");
    require(bold != nullptr && !(*bold).parts.command_label.present && (*bold).parts.command_icon.present,
            "an authored icon-only small command shows its icon without a label");
    require((*copy).parts.command_label.present, "labels are shown at every size");

    RecordingPainter painter;
    static_cast<void>(window.paint(painter, {0.0, 0.0, 900.0, 121.0}));
    require(painted(painter, "File") && painted(painter, "Home") && painted(painter, "Clipboard") &&
                painted(painter, "Paste") && painted(painter, "Copy") && !painted(painter, "&Copy") &&
                !painted(painter, "Bold") && painter.images >= 2 && painter.lines >= 5,
            "the ribbon paints its tabs, captions, labels without mnemonic markers, icons and launcher mark");
}

void one_command_path() {
    const Commands commands;
    std::shared_ptr<Ribbon> ribbon = sample_ribbon(commands);
    Window window(ribbon, {900.0, 121.0}, commands.resources);
    window.perform_layout();
    int pastes = 0;
    int cuts = 0;
    int copies = 0;
    SubscriptionToken pasted = (*commands.paste).invoked().subscribe(CountInvocation{&pastes});
    SubscriptionToken cutted = (*commands.cut).invoked().subscribe(CountInvocation{&cuts});
    SubscriptionToken copied = (*commands.copy).invoked().subscribe(CountInvocation{&copies});
    std::vector<std::string> clicks;
    SubscriptionToken clicked = (*ribbon).command_clicked().subscribe(RecordClick{&clicks});
    std::vector<Ribbon::CommandItem> items = (*ribbon).realized_commands();
    click(window, centre(command_named(items, "paste").parts.command_face.bounds));
    require(pastes == 1 && clicks.size() == 1U && clicks[0] == "paste",
            "a pointer click runs the command and reports it");

    require(window.request_focus(ribbon), "the ribbon takes focus");
    require(key(window, PhysicalKey::up) && (*ribbon).realized_tabs()[0].states.focus_visible,
            "Up from the clicked first command returns to its tab");
    require(key(window, PhysicalKey::down) && key(window, PhysicalKey::enter) && pastes == 2,
            "Down enters the command plane and Enter runs the first command");
    require(key(window, PhysicalKey::right) && key(window, PhysicalKey::space) && cuts == 1,
            "Right moves to the next command and Space runs it");
    const std::vector<Ribbon::CommandItem> focused = (*ribbon).realized_commands();
    require(command_named(focused, "cut").states.focus_visible, "the keyboard's command shows the focus cue");
    require((*ribbon).on_semantic_child_action("ribbon.command.cut", SemanticAction::press, {}) && cuts == 2,
            "the semantic press runs the command");
    require(key(window, PhysicalKey::c, Modifier::alt) && copies == 1, "a command's mnemonic runs it");
    require(clicks.size() == 5U, "every path reports the same click");

    require((*ribbon).on_semantic_child_action("ribbon.command.bold", SemanticAction::press, {}) &&
                (*commands.bold).state().checked,
            "a toggle's semantic press flips its command's checked state");
    const std::vector<Ribbon::CommandItem> toggled = (*ribbon).realized_commands();
    require(command_named(toggled, "bold").states.checked, "and the toggle shows checked");
    (*commands.cut).set_enabled(false);
    static_cast<void>((*ribbon).on_semantic_child_action("ribbon.command.cut", SemanticAction::press, {}));
    const std::vector<Ribbon::CommandItem> disabled = (*ribbon).realized_commands();
    require(cuts == 2 && command_named(disabled, "cut").states.disabled,
            "a disabled command does not run and shows disabled");
}

void tab_navigation() {
    const Commands commands;
    std::shared_ptr<Ribbon> ribbon = sample_ribbon(commands);
    Window window(ribbon, {900.0, 121.0}, commands.resources);
    window.perform_layout();
    std::vector<std::string> launches;
    SubscriptionToken launched = (*ribbon).dialog_launcher_clicked().subscribe(RecordLaunch{&launches});
    require(window.request_focus(ribbon), "the ribbon takes focus on its selected tab");
    require(key(window, PhysicalKey::tab) && (*ribbon).realized_tabs()[1].states.focus_visible &&
                (*ribbon).selected_tab.read() == stxlib::Optional<std::size_t>::of(0U),
            "Tab moves along the tab row without selecting");
    require(key(window, PhysicalKey::tab) && key(window, PhysicalKey::tab, Modifier::shift) &&
                (*ribbon).realized_tabs()[1].states.focus_visible,
            "Tab enters the plane and Shift+Tab comes back");
    require(key(window, PhysicalKey::left) && (*ribbon).realized_tabs()[0].states.focus_visible,
            "Left moves along the tab row");
    for (int step = 0; step < 6; ++step) static_cast<void>(key(window, PhysicalKey::tab));
    require((*ribbon).realized_groups()[0].parts.group_launcher.states.contains(AnatomyState::focus_visible) &&
                key(window, PhysicalKey::enter) && launches.size() == 1U,
            "Tab reaches the group's launcher after its commands, and Enter launches it");
    static_cast<void>(key(window, PhysicalKey::tab));
    require(window.focused_control() == (*ribbon).combo_box("font-name"),
            "Tab after the last stop leaves the ribbon for the next Tab stop, its first hosted control");
    static_cast<void>(key(window, PhysicalKey::tab, Modifier::shift));
    const Ribbon::Group group = (*ribbon).realized_groups()[0];
    require(window.focused_control() == ribbon &&
                group.parts.group_launcher.states.contains(AnatomyState::focus_visible) &&
                (*ribbon).parts().focus.bounds == group.parts.group_launcher_focus.bounds,
            "reverse entry from the first hosted field returns to the launcher, with one local cue");
}

void pointer_then_keyboard() {
    const Commands commands;
    std::shared_ptr<Ribbon> ribbon = sample_ribbon(commands);
    Window window(ribbon, {900.0, 121.0}, commands.resources);
    window.perform_layout();
    const std::vector<Ribbon::CommandItem> initial = (*ribbon).realized_commands();
    click(window, centre(command_named(initial, "cut").parts.command_face.bounds));
    (*commands.copy).set_enabled(false);
    require(key(window, PhysicalKey::tab), "Tab continues where the mouse left the command row");
    const std::vector<Ribbon::CommandItem> forward = (*ribbon).realized_commands();
    const Ribbon::CommandItem& bold = command_named(forward, "bold");
    require(bold.states.focus_visible && (*ribbon).parts().focus.bounds == bold.parts.command_focus.bounds &&
                !(*commands.bold).state().checked,
            "Tab skips disabled Copy, places the ring on Bold and leaves the latch alone");
    require(key(window, PhysicalKey::tab, Modifier::shift), "Shift+Tab returns along the same path");
    const std::vector<Ribbon::CommandItem> backward = (*ribbon).realized_commands();
    const Ribbon::CommandItem& cut = command_named(backward, "cut");
    require(cut.states.focus_visible && (*ribbon).parts().focus.bounds == cut.parts.command_focus.bounds &&
                !command_named(backward, "bold").states.focus_visible,
            "the return stop is Cut and no stale command keeps the cue");
}

void state_repaints_only_its_command() {
    const Commands commands;
    std::shared_ptr<Ribbon> ribbon = sample_ribbon(commands);
    Window window(ribbon, {900.0, 121.0}, commands.resources);
    window.perform_layout();
    static_cast<void>(window.take_damage());
    const std::vector<Ribbon::CommandItem> items = (*ribbon).realized_commands();
    const Rect cut = command_named(items, "cut").parts.command_face.bounds;
    (*commands.cut).set_enabled(false);
    const DamageRegion damage = window.take_damage();
    const Rect bounds = damage.bounds();
    require(!damage.empty() && bounds.x >= cut.x - 2.0 && bounds.y >= cut.y - 2.0 &&
                bounds.x + bounds.width <= cut.x + cut.width + 2.0 &&
                bounds.y + bounds.height <= cut.y + cut.height + 2.0,
            "an enabled change repaints only its command");
}

// Each damaged rectangle lies within `part` (with a small outset) or below
// it, where the menu shows (a drop-down opens below its command); nothing
// else of the ribbon, its tab row and its other commands, repaints.
// `shadow` is how far the menu's shadow reaches above the menu (the theme's
// overlay shadow outsets).
bool damage_only_part_or_below(const DamageRegion& damage, Rect part, double shadow) {
    constexpr double slack = 3.0;
    for (const Rect& rectangle : damage.rectangles()) {
        const bool in_part = rectangle.x >= part.x - slack && rectangle.y >= part.y - slack &&
                             rectangle.x + rectangle.width <= part.x + part.width + slack &&
                             rectangle.y + rectangle.height <= part.y + part.height + slack;
        const bool below = rectangle.y >= part.y + part.height - shadow;
        if (!in_part && !below) {
            std::cerr << "damage outside the part: {" << rectangle.x << ", " << rectangle.y << ", " << rectangle.width
                      << ", " << rectangle.height << "} part {" << part.x << ", " << part.y << ", " << part.width
                      << ", " << part.height << "}\n";
            return false;
        }
    }
    return true;
}

// Owner, 2026-11-09: opening the menu under Paste repainted the whole ribbon.
// Opening and closing a drop-down, and the hover and press changes that come
// with them, repaint only the invoking command; the menu is its own surface.
void menus_repaint_only_their_command() {
    const Commands commands;
    std::shared_ptr<Ribbon> ribbon = sample_ribbon(commands);
    // Tall enough that the menus open below their commands.
    Window window(ribbon, {900.0, 400.0}, commands.resources);
    window.perform_layout();
    const std::vector<Ribbon::CommandItem> items = (*ribbon).realized_commands();
    const Ribbon::CommandItem paste = *find_command(items, "paste");
    const Rect arrow = paste.parts.command_arrow.bounds;
    const Rect part = Rect::united(paste.parts.command_face.bounds, arrow);
    const double shadow = overlay_shadow_outsets(*ribbon).top + 1.0;
    static_cast<void>(window.dispatch_pointer({PointerAction::move, PointerButton::none, centre(arrow)}));
    window.perform_layout();
    static_cast<void>(window.take_damage());
    static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, centre(arrow)}));
    window.perform_layout();
    require((*ribbon).menu_open(), "the split's arrow opens its menu");
    const DamageRegion opened = window.take_damage();
    require(!opened.empty() && damage_only_part_or_below(opened, part, shadow),
            "opening a drop-down repaints its command and the menu, not the ribbon");
    static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, centre(arrow)}));
    window.perform_layout();
    static_cast<void>(window.take_damage());
    (*ribbon).close_menus();
    window.perform_layout();
    const DamageRegion closed = window.take_damage();
    require(!closed.empty() && damage_only_part_or_below(closed, part, shadow),
            "closing it repaints its command and where the menu was, not the ribbon");
    // The table drop-down is on the Insert tab: select it first.
    (*ribbon).selected_tab = stxlib::Optional<std::size_t>::of(1U);
    window.perform_layout();
    const std::vector<Ribbon::CommandItem> closed_items = (*ribbon).realized_commands();
    const Rect table = command_named(closed_items, "table").parts.command_face.bounds;
    static_cast<void>(window.take_damage());
    require((*ribbon).show_drop_down("table"), "a drop-down opens from the program");
    window.perform_layout();
    const DamageRegion table_opened = window.take_damage();
    (*ribbon).close_menus();
    window.perform_layout();
    const DamageRegion table_closed = window.take_damage();
    require(damage_only_part_or_below(table_opened, table, shadow) && damage_only_part_or_below(table_closed, table, shadow),
            "the same for a plain drop-down opened by the program");
}

void minimize_by_tab_click() {
    const Commands commands;
    std::shared_ptr<Ribbon> ribbon = sample_ribbon(commands);
    Window window(ribbon, {900.0, 121.0}, commands.resources);
    window.perform_layout();
    const std::shared_ptr<ComboBox> font = (*ribbon).combo_box("font-name");
    const std::vector<Ribbon::Tab> tabs = (*ribbon).realized_tabs();
    click(window, centre(tabs[0].parts.tab.bounds));
    window.perform_layout();
    require((*ribbon).minimized.read() && !(*ribbon).parts().command_plane.present &&
                (*ribbon).measure({900.0, 400.0}).height == 27.0 && (*ribbon).realized_tabs().size() == 2U &&
                !(*font).effectively_visible(),
            "clicking the selected tab minimizes the plane, keeping the tabs");
    click(window, centre(tabs[0].parts.tab.bounds));
    window.perform_layout();
    require(!(*ribbon).minimized.read() && (*ribbon).parts().command_plane.present && (*font).effectively_visible(),
            "clicking it again shows the plane");
    click(window, centre(tabs[0].parts.tab.bounds));
    window.perform_layout();
    click(window, centre(tabs[1].parts.tab.bounds));
    window.perform_layout();
    require((*ribbon).minimized.read() && (*ribbon).plane_popup_open() &&
                (*ribbon).selected_tab.read() == stxlib::Optional<std::size_t>::of(1U) && !(*font).effectively_visible() &&
                (*(*ribbon).text_box("find")).effectively_visible(),
            "clicking another tab while minimized selects it and opens its plane in the popup");
    (*ribbon).close_plane_popup();
    click(window, centre(tabs[1].parts.tab.bounds));
    window.perform_layout();
    require(!(*ribbon).minimized.read() && !(*ribbon).plane_popup_open() && (*ribbon).parts().command_plane.present &&
                (*(*ribbon).text_box("find")).effectively_visible(),
            "clicking the selected tab of a minimized ribbon shows the plane again");
}

struct CountClicks final {
    int* count{};
    void operator()() const { ++*count; }
};

// The minimized ribbon's temporary popup (interview G1, D3, T7; ledger R17):
// it opens below the tab row as wide as the ribbon and as tall as the plane,
// over the document without pushing it; it casts the overlay shadow; the
// tab's hosted controls move into it and back; a click outside is consumed
// and only closes it; Escape and a command run from it close it.
void minimized_popup() {
    const Commands commands;
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("root"));
    std::shared_ptr<Ribbon> ribbon = sample_ribbon(commands);
    (*ribbon).minimized = true;
    (*ribbon).set_requested_bounds({0.0, 0.0, 900.0, 27.0});
    std::shared_ptr<Panel> document = make_control<Panel>(StableId("document"));
    (*document).set_requested_bounds({0.0, 200.0, 900.0, 100.0});
    (*root).add_child(ribbon);
    (*root).add_child(document);
    Window window(root, {900.0, 320.0}, commands.resources);
    window.perform_layout();
    int document_clicks = 0;
    SubscriptionToken clicked = (*document).click().subscribe(CountClicks{&document_clicks});
    require(!(*ribbon).plane_popup_open() && (*ribbon).plane_popup() == nullptr, "no popup at first");
    const std::vector<Ribbon::Tab> tabs = (*ribbon).realized_tabs();
    click(window, centre(tabs[1].parts.tab.bounds));
    window.perform_layout();
    const Control::Ptr popup = (*ribbon).plane_popup();
    require((*ribbon).plane_popup_open() && popup != nullptr && (*ribbon).minimized.read() &&
                (*ribbon).selected_tab.read() == stxlib::Optional<std::size_t>::of(1U),
            "while minimized, another tab opens the popup and the ribbon stays minimized");
    const Rect placed = (*popup).absolute_bounds();
    require(placed.x == 0.0 && placed.y == 27.0 && placed.width == 900.0 && placed.height > 0.0 &&
                (*ribbon).measure({900.0, 400.0}).height == 27.0 && (*document).absolute_bounds().y == 200.0,
            "the popup sits below the tab row, the ribbon's width, over the document");
    require((*popup).visual_outsets().bottom > 0.0 || (*popup).visual_outsets().right > 0.0 ||
                (*popup).visual_outsets().left > 0.0,
            "the popup casts the overlay shadow");
    const std::shared_ptr<TextBox> find = (*ribbon).text_box("find");
    require((*find).parent() == popup && (*find).effectively_visible(), "the tab's hosted controls move into it");
    require(key(window, PhysicalKey::tab) && window.focused_control() == popup &&
                (*popup).parts().focus.bounds.width < placed.width,
            "Tab from a pointer opening reaches Table before the hosted field");
    require(key(window, PhysicalKey::enter) && (*ribbon).menu_open(),
            "a folded drop-down opens from the command on its overlay");
    window.perform_layout();
    static_cast<void>(key(window, PhysicalKey::escape));
    require(!(*ribbon).menu_open() && (*ribbon).plane_popup_open() && window.focused_control() == popup,
            "one Escape dismisses only the command menu");
    click(window, Point{450.0, 250.0});
    window.perform_layout();
    require(!(*ribbon).plane_popup_open() && document_clicks == 0 && (*find).parent() == ribbon &&
                !(*find).effectively_visible() && (*ribbon).minimized.read(),
            "a click outside is consumed and only closes it; the hosted controls return");
    require((*ribbon).show_plane_popup() && (*ribbon).plane_popup_open(), "show_plane_popup opens it");
    static_cast<void>(key(window, PhysicalKey::escape));
    require(!(*ribbon).plane_popup_open(), "Escape closes it");
    require((*ribbon).show_plane_popup(), "the popup opens again");
    click(window, centre(tabs[1].parts.tab.bounds));
    window.perform_layout();
    require(!(*ribbon).minimized.read() && !(*ribbon).plane_popup_open() && (*find).parent() == ribbon,
            "clicking the selected tab while the popup shows pins the plane open");
    (*ribbon).minimized = true;
    window.perform_layout();
    // A command run from the popup closes it.
    (*ribbon).selected_tab = stxlib::Optional<std::size_t>::of(0U);
    window.perform_layout();
    require((*ribbon).show_plane_popup(), "the Home tab's popup opens");
    window.perform_layout();
    int cuts = 0;
    SubscriptionToken cut_token = (*commands.cut).invoked().subscribe(CountInvocation{&cuts});
    require((*ribbon).on_semantic_child_action("ribbon.command.cut", SemanticAction::press, {}) && cuts == 1 &&
                !(*ribbon).plane_popup_open(),
            "a command run while the popup shows closes it");
    require(!(*ribbon).on_semantic_child_action("ribbon.command.cut", SemanticAction::press, {}) && cuts == 1,
            "with the popup closed, a minimized ribbon's commands do not act");
    require(window.request_focus(ribbon) && key(window, PhysicalKey::left) &&
                key(window, PhysicalKey::left) && key(window, PhysicalKey::right),
            "the minimized tab row takes keyboard focus");
    require(key(window, PhysicalKey::down) && (*ribbon).plane_popup_open(), "Down opens the temporary plane");
    window.perform_layout();
    const Control::Ptr plane = (*ribbon).plane_popup();
    require(plane && window.focused_control() == plane, "the temporary plane owns keyboard input");
    const Rect first = (*plane).parts().focus.bounds;
    require(first.width > 0.0 && first.width < placed.width && first.height <= placed.height,
            "the cue addresses the first command rather than the whole popup");
    require(key(window, PhysicalKey::tab) && (*plane).parts().focus.bounds != first,
            "the first Tab reaches the next virtual command before a hosted field");
    require(key(window, PhysicalKey::tab, Modifier::shift) && (*plane).parts().focus.bounds == first,
            "reverse Tab in a folded ribbon returns to the first command");
    require(key(window, PhysicalKey::tab) && key(window, PhysicalKey::enter) && cuts == 2 &&
                !(*ribbon).plane_popup_open() && (*ribbon).minimized.read(),
            "Enter on Cut dismisses the popup, leaving the tab row folded");
    (*ribbon).minimized = false;
    require(!(*ribbon).show_plane_popup(), "an unminimized ribbon has no popup");
}

// A ribbon destroyed without dispose() leaves its kept plane popup inert
// instead of pointing at the freed ribbon (A-gf-controls-11-F6).
void destroyed_ribbon_detaches_its_plane_popup() {
    const Commands commands;
    Control::Ptr kept;
    {
        std::shared_ptr<Ribbon> ribbon = sample_ribbon(commands);
        (*ribbon).minimized = true;
        Window window(ribbon, {900.0, 320.0}, commands.resources);
        window.perform_layout();
        require((*ribbon).show_plane_popup(), "the minimized ribbon's popup opens");
        kept = (*ribbon).plane_popup();
        (*ribbon).close_plane_popup();
    }
    require(kept != nullptr, "the popup's content is kept");
    (*kept).arrange({0.0, 0.0, 900.0, 80.0});
    const Size measured = (*kept).measure({900.0, 80.0});
    require(measured.width == 900.0, "the kept popup still measures after its ribbon is gone");
}

void hosted_controls() {
    const Commands commands;
    std::shared_ptr<Ribbon> ribbon = sample_ribbon(commands);
    Window window(ribbon, {900.0, 121.0}, commands.resources);
    window.perform_layout();
    const std::shared_ptr<ComboBox> font = (*ribbon).combo_box("font-name");
    const std::shared_ptr<NumericUpDown> size = (*ribbon).numeric_up_down("font-size");
    const std::shared_ptr<CheckBox> strike = (*ribbon).check_box("strike");
    const std::vector<Ribbon::CommandItem> items = (*ribbon).realized_commands();
    require((*font).items.read().size() == 2U && (*strike).text.read() == "Strike" &&
                command_named(items, "font-name").parts.command_combo_box.bounds ==
                    (*font).committed_arranged_bounds() &&
                command_named(items, "font-size").parts.command_numeric_up_down.present &&
                command_named(items, "strike").parts.command_check_box.present,
            "hosted controls sit where the ribbon's layout puts their commands");
    require(window.request_focus(font) && window.focused_control() == font, "a hosted control is focusable");
    require((*size).effectively_visible() && !(*(*ribbon).text_box("find")).effectively_visible(),
            "only the selected tab's hosted controls show");
    bool threw = false;
    try {
        static_cast<void>((*ribbon).text_box("font-name"));
    } catch (const std::out_of_range&) {
        threw = true;
    }
    require(threw, "asking for the wrong kind of hosted control is refused");
}

void menus_and_launchers() {
    const Commands commands;
    std::shared_ptr<Ribbon> ribbon = sample_ribbon(commands);
    Window window(ribbon, {900.0, 121.0}, commands.resources);
    window.perform_layout();
    std::vector<std::string> launches;
    SubscriptionToken launched = (*ribbon).dialog_launcher_clicked().subscribe(RecordLaunch{&launches});
    const std::vector<Ribbon::CommandItem> items = (*ribbon).realized_commands();
    const Ribbon::CommandItem paste = *find_command(items, "paste");
    static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary,
                                               centre(paste.parts.command_arrow.bounds)}));
    const std::vector<Ribbon::CommandItem> opened = (*ribbon).realized_commands();
    require((*ribbon).menu_open() && command_named(opened, "paste").states.open,
            "a split's arrow opens its menu over the ribbon");
    (*ribbon).close_menus();
    click(window, centre((*ribbon).parts().application_button.bounds));
    require((*ribbon).menu_open() && (*ribbon).parts().application_button.states.contains(AnatomyState::open),
            "the File tab opens the application menu");
    (*ribbon).close_menus();
    click(window, centre((*ribbon).realized_groups()[0].parts.group_launcher.bounds));
    require(launches.size() == 1U && launches[0] == "clipboard", "a launcher click raises dialog_launcher_clicked");
    require((*ribbon).on_semantic_child_action("ribbon.launcher.clipboard", SemanticAction::press, {}) &&
                launches.size() == 2U,
            "the launcher's semantic press raises the same event");
}

void semantics_and_region() {
    const Commands commands;
    std::shared_ptr<Ribbon> ribbon = sample_ribbon(commands);
    Window window(ribbon, {900.0, 121.0}, commands.resources);
    window.perform_layout();
    const std::vector<Control::Ptr> regions = window.focus_regions();
    require(regions.size() == 1U && regions[0] == ribbon, "an attached ribbon registers itself as an F6 region");
    const std::vector<SemanticNode> nodes = (*ribbon).semantic_virtual_children();
    require(nodes.size() == 3U && nodes[0].role == SemanticRole::menu_button && nodes[0].has_popup &&
                nodes[0].name == "File",
            "the File tab is a menu button with an overlay");
    require(nodes[1].role == SemanticRole::tab_group && nodes[1].children.size() == 2U &&
                nodes[1].children[0].role == SemanticRole::tab && nodes[1].children[0].name == "Home" &&
                nodes[1].children[1].position_in_set == stxlib::Optional<std::size_t>::of(2U) &&
                nodes[1].children[1].set_size == stxlib::Optional<std::size_t>::of(2U),
            "the tab row is a tab list with positioned tabs");
    const SemanticNode& plane = nodes[2];
    require(plane.role == SemanticRole::tab_panel && plane.name == "Home" && plane.children.size() == 2U &&
                plane.children[0].name == "Clipboard",
            "the command plane holds the selected tab's groups, named by caption");
    const SemanticNode& clipboard = plane.children[0];
    require(clipboard.children.size() == 5U && clipboard.children[0].role == SemanticRole::split_button &&
                clipboard.children[0].has_popup &&
                clipboard.children[0].position_in_set == stxlib::Optional<std::size_t>::of(1U) &&
                clipboard.children[0].set_size == stxlib::Optional<std::size_t>::of(4U) &&
                clipboard.children[4].name == "Clipboard dialog launcher",
            "commands carry split roles, overlays and positions; the launcher is a button");
    require(nodes[1].children[0].access_key == "H" && nodes[1].children[1].access_key == "I" &&
                clipboard.children[2].name == "Copy" && clipboard.children[2].access_key == "C" &&
                clipboard.children[1].access_key.empty(),
            "a tab's or a command's mnemonic is its access key; a command without one has none");
    require((*ribbon).on_semantic_child_action("ribbon.tab.insert", SemanticAction::select, {}) &&
                (*ribbon).selected_tab.read() == stxlib::Optional<std::size_t>::of(1U),
            "selecting a tab node selects the tab");
    const std::string json = window.semantic_snapshot().to_json();
    require(json.find("\"role\":\"menu_button\"") != std::string::npos, "the snapshot carries the ribbon's nodes");
}

// A ribbon whose maximum size is narrower than the bounds its parent offers
// is arranged at its maximum width: its hosted controls sit where its own
// published parts (and its painting) put their commands.
void arranged_within_maximum_size() {
    const Commands commands;
    std::shared_ptr<Ribbon> ribbon = sample_ribbon(commands);
    (*ribbon).maximum_size = {150.0, 0.0};
    Window window(ribbon, {900.0, 121.0}, commands.resources);
    window.perform_layout();
    require((*ribbon).committed_arranged_bounds().width == 150.0, "the ribbon is arranged at its maximum width");
    const std::vector<Ribbon::CommandItem> items = (*ribbon).realized_commands();
    const std::shared_ptr<ComboBox> font = (*ribbon).combo_box("font-name");
    const Ribbon::CommandItem* item = find_command(items, "font-name");
    const bool shown = item != nullptr && (*item).parts.command_combo_box.present;
    require(shown == (*font).effectively_visible(), "a hosted control shows exactly where its command is published");
    require(!shown || (*item).parts.command_combo_box.bounds == (*font).committed_arranged_bounds(),
            "a hosted control sits on its published command part");
}

// Nothing the ribbon opens falls back to the window's theme: a drop-down
// menu (a ContextMenu, its layer and panels overlay roots) and the
// application menu take the ribbon's theme override, an ancestor's included.
void menus_take_the_ribbon_theme() {
    const Commands commands;
    std::shared_ptr<Panel> host = make_control<Panel>(StableId("host"));
    std::shared_ptr<Ribbon> ribbon = sample_ribbon(commands);
    (*ribbon).set_requested_bounds({0.0, 0.0, 900.0, 112.0});
    (*host).add_child(ribbon);
    Window window(host, {900.0, 300.0}, commands.resources);
    window.perform_layout();
    const std::unique_ptr<ThemeDefinition> held = test_support::professional_definition();
    (*held).id = "ribbon-override";
    const std::shared_ptr<const Theme> override_theme = Theme::create(*held);
    (*host).set_theme_override(override_theme);
    window.perform_layout();
    require((*ribbon).show_drop_down("paste"), "the split's menu opens");
    window.perform_layout();
    const Control::Ptr panel = window.find("ribbon.menu.overlay.panel.0");
    const Control::Ptr row = window.find("ribbon.menu.overlay.row.paste.special");
    require(panel && row && (*panel).effective_theme().id() == "ribbon-override" &&
                (*row).effective_theme().id() == "ribbon-override",
            "a drop-down menu takes the theme override of the ribbon's ancestor");
    (*ribbon).close_menus();
    // Without recent items the application menu is the ribbon's one-pane
    // menu; with them it is the two-pane overlay.
    require((*ribbon).show_application_menu(), "the application menu opens");
    window.perform_layout();
    const Control::Ptr one_pane = window.find("ribbon.menu.overlay.panel.0");
    require(one_pane && (*one_pane).effective_theme().id() == "ribbon-override",
            "the one-pane application menu takes the ribbon's theme override");
    (*ribbon).close_menus();
    (*ribbon).set_recent_items({{"recent.report", "Report.txt", "C:\\Documents"}});
    require((*ribbon).show_application_menu(), "the two-pane application menu opens");
    window.perform_layout();
    const Control::Ptr application = window.find("ribbon.application-menu");
    require(application && (*application).effective_theme().id() == "ribbon-override",
            "the application menu takes the ribbon's theme override");
    (*ribbon).close_menus();
    (*host).clear_theme_override();
    require((*ribbon).show_drop_down("paste"), "the menu opens again");
    window.perform_layout();
    const Control::Ptr plain = window.find("ribbon.menu.overlay.panel.0");
    require(plain && (*plain).effective_theme().id() == window.theme().id(),
            "without an override the menu takes the window's theme");
    (*ribbon).close_menus();
}

// Plan Paint's port, items 10 to 12: a label is plain text in a row (no
// hit, focus or action; static text); commands beside_previous continue a
// row (Save over Undo and Redo); and a two-row stack stands from the top,
// level with the large command beside it.
void labels_and_rows() {
    const Commands commands;
    std::shared_ptr<Command> save = std::make_shared<Command>("save", "Save");
    std::shared_ptr<Command> undo = std::make_shared<Command>("undo", "Undo");
    std::shared_ptr<Command> redo = std::make_shared<Command>("redo", "Redo");
    int pastes = 0;
    SubscriptionToken counted = (*commands.paste).invoked().subscribe(CountInvocation{&pastes});
    RibbonTabSpec home{.stable_id = "home", .text = "Home"};
    RibbonGroupSpec history{.stable_id = "history", .caption = "History"};
    history.commands.push_back({.stable_id = "paste", .command = commands.paste});
    history.commands.push_back({.stable_id = "save", .size = RibbonCommandSize::compact, .command = save});
    history.commands.push_back({.stable_id = "undo", .size = RibbonCommandSize::compact, .command = undo});
    history.commands.push_back(
        {.stable_id = "redo", .size = RibbonCommandSize::compact, .command = redo, .beside_previous = true});
    history.commands.push_back({.stable_id = "hint", .kind = RibbonCommandKind::label, .text = "Click to place"});
    RibbonGroupSpec pair{.stable_id = "pair", .caption = "Pair"};
    pair.commands.push_back({.stable_id = "cut", .command = commands.cut});
    pair.commands.push_back({.stable_id = "copy", .size = RibbonCommandSize::compact, .command = commands.copy});
    pair.commands.push_back({.stable_id = "bold", .size = RibbonCommandSize::compact, .command = commands.bold});
    pair.layouts.push_back(RibbonGroupLayout{RibbonGroupSize::large, {}, 2U});
    home.groups.push_back(std::move(history));
    home.groups.push_back(std::move(pair));
    std::vector<RibbonTabSpec> tabs;
    tabs.push_back(std::move(home));
    std::shared_ptr<Ribbon> ribbon = make_control<Ribbon>(StableId("ribbon"));
    (*ribbon).set_tabs(std::move(tabs));
    Window window(ribbon, {900.0, 121.0}, commands.resources);
    window.perform_layout();
    const std::vector<Ribbon::CommandItem> items = (*ribbon).realized_commands();
    const Rect paste_box = command_named(items, "paste").parts.command_focus.bounds;
    const Rect save_box = command_named(items, "save").parts.command_focus.bounds;
    const Rect undo_box = command_named(items, "undo").parts.command_focus.bounds;
    const Rect redo_box = command_named(items, "redo").parts.command_focus.bounds;
    require(save_box.y == paste_box.y && undo_box.x == save_box.x && undo_box.y == save_box.y + save_box.height,
            "Save stands in the column's first row, Undo in the second");
    require(redo_box.y == undo_box.y && redo_box.x >= undo_box.x + undo_box.width,
            "Redo continues Undo's row to its right");
    const Ribbon::CommandItem& hint = command_named(items, "hint");
    require(hint.parts.command_label.present && !hint.parts.command_focus.present &&
                !hint.parts.command_face.present && hint.parts.command_label.bounds.y == undo_box.y + undo_box.height,
            "the label is text alone, in the column's third row");
    const Rect cut_box = command_named(items, "cut").parts.command_focus.bounds;
    const Rect copy_box = command_named(items, "copy").parts.command_focus.bounds;
    const Rect bold_box = command_named(items, "bold").parts.command_focus.bounds;
    require(copy_box.y == cut_box.y && bold_box.y == copy_box.y + copy_box.height,
            "a two-row stack stands from the top, level with the large command");
    RecordingPainter painter;
    static_cast<void>(window.paint(painter, {0.0, 0.0, 900.0, 121.0}));
    require(painted(painter, "Click to place"), "the label paints its text");
    click(window, centre(hint.parts.command_label.bounds));
    require(pastes == 0 && (*ribbon).realized_commands().size() == items.size(), "a click on a label runs nothing");
    require(window.request_focus(ribbon), "the ribbon takes focus");
    bool label_focused = false;
    for (int step = 0; step < 12; ++step) {
        static_cast<void>(key(window, PhysicalKey::tab));
        const std::vector<Ribbon::CommandItem> now = (*ribbon).realized_commands();
        if (command_named(now, "hint").states.focus_visible) label_focused = true;
    }
    require(!label_focused, "Tab never stops on a label");
    const std::vector<SemanticNode> nodes = (*ribbon).semantic_virtual_children();
    bool static_text = false;
    for (const SemanticNode& node : nodes) {
        for (const SemanticNode& group : node.children) {
            for (const SemanticNode& child : group.children) {
                if (child.name != "Click to place") continue;
                static_text = child.role == SemanticRole::static_text && child.actions.empty() &&
                              !has_semantic_state(child.states, SemanticState::focusable);
            }
        }
    }
    require(static_text, "the label is published as static text, neither focusable nor actionable");
    std::vector<RibbonTabSpec> refused;
    refused.push_back(RibbonTabSpec{.stable_id = "home", .text = "Home"});
    RibbonGroupSpec bad{.stable_id = "bad", .caption = "Bad"};
    bad.commands.push_back({.stable_id = "hint", .kind = RibbonCommandKind::label, .command = save, .text = "Hint"});
    refused[0].groups.push_back(std::move(bad));
    bool threw = false;
    try {
        (*ribbon).set_tabs(std::move(refused));
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    require(threw, "a label with a Command is refused");
    std::vector<RibbonTabSpec> first;
    first.push_back(RibbonTabSpec{.stable_id = "home", .text = "Home"});
    RibbonGroupSpec leading{.stable_id = "leading", .caption = "Leading"};
    leading.commands.push_back(
        {.stable_id = "save", .size = RibbonCommandSize::compact, .command = save, .beside_previous = true});
    first[0].groups.push_back(std::move(leading));
    threw = false;
    try {
        (*ribbon).set_tabs(std::move(first));
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    require(threw, "a group's first command may not stand beside another");
}

void refusals() {
    const Commands commands;
    std::shared_ptr<Ribbon> ribbon = make_control<Ribbon>(StableId("ribbon"));
    std::vector<RibbonTabSpec> missing = sample_tabs(commands);
    missing[0].groups[0].commands[1].command = nullptr;
    bool threw = false;
    try {
        (*ribbon).set_tabs(std::move(missing));
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    require(threw, "a button without a Command is refused");
    std::vector<RibbonTabSpec> repeated = sample_tabs(commands);
    repeated[1].groups[0].stable_id = "clipboard";
    threw = false;
    try {
        (*ribbon).set_tabs(std::move(repeated));
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    require(threw, "IDs are one namespace across tabs, groups and commands");
    std::vector<RibbonTabSpec> icon_only = sample_tabs(commands);
    icon_only[0].groups[0].commands[0].show_label = false;
    threw = false;
    try {
        (*ribbon).set_tabs(std::move(icon_only));
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    require(threw && (*ribbon).tabs().empty(), "a large command may not drop its label, and nothing changes");
}

// The hosted Quick Access Toolbar (interview D1, ledger R24): on the tab row
// after File with the tabs after it; on its own row under the plane when
// placed below (under the tab row while minimized); removed, the tabs go back.
void quick_access_on_tab_row() {
    const Commands commands;
    std::shared_ptr<Ribbon> ribbon = sample_ribbon(commands);
    Window window(ribbon, {900.0, 160.0}, commands.resources);
    window.perform_layout();
    const double first_tab_alone = (*ribbon).realized_tabs()[0].parts.tab.bounds.x;
    std::shared_ptr<QuickAccessToolbar> toolbar = make_control<QuickAccessToolbar>(StableId("qat"));
    std::vector<QuickAccessToolbarCommand> declared;
    declared.push_back({.command = commands.cut});
    declared.push_back({.command = commands.paste});
    (*toolbar).set_commands(std::move(declared));
    (*ribbon).set_quick_access_toolbar(toolbar);
    window.perform_layout();
    const Rect file = (*ribbon).parts().application_button.bounds;
    const Rect rail = (*ribbon).parts().tab_rail.bounds;
    Rect placed = (*toolbar).committed_arranged_bounds();
    const Rect first_tab = (*ribbon).realized_tabs()[0].parts.tab.bounds;
    require((*toolbar).parent() == ribbon && (*toolbar).effectively_visible() && placed.x >= file.x + file.width &&
                placed.y >= rail.y && placed.y + placed.height <= rail.y + rail.height && placed.width > 0.0 &&
                placed.width <= (*toolbar).content_length(),
            "above the ribbon, the toolbar sits on the tab row after File");
    require(first_tab.x >= placed.x + placed.width && first_tab.x > first_tab_alone,
            "the tabs follow the toolbar on the row");
    const double row = rail.height;
    const double plane = (*ribbon).parts().command_plane.bounds.height;
    (*toolbar).placement = QuickAccessToolbarPlacement::below_ribbon;
    window.perform_layout();
    placed = (*toolbar).committed_arranged_bounds();
    require(placed.y == row + plane && placed.height == row && placed.width == 900.0 &&
                (*ribbon).measure({900.0, 400.0}).height == row + plane + row &&
                (*ribbon).realized_tabs()[0].parts.tab.bounds.x == first_tab_alone,
            "below the ribbon, the toolbar takes its own row under the plane and the tabs go back");
    (*ribbon).minimized = true;
    window.perform_layout();
    placed = (*toolbar).committed_arranged_bounds();
    require(placed.y == row && (*ribbon).measure({900.0, 400.0}).height == row + row,
            "while minimized, the row sits under the tab row");
    (*ribbon).minimized = false;
    (*ribbon).set_quick_access_toolbar(nullptr);
    window.perform_layout();
    require((*toolbar).parent() == nullptr && (*ribbon).quick_access_toolbar() == nullptr &&
                (*ribbon).realized_tabs()[0].parts.tab.bounds.x == first_tab_alone &&
                (*ribbon).measure({900.0, 400.0}).height == row + plane,
            "removed, the toolbar is detached and the row is the ribbon's again");
    std::shared_ptr<Panel> holder = make_control<Panel>(StableId("holder"));
    (*holder).add_child(toolbar);
    bool threw = false;
    try {
        (*ribbon).set_quick_access_toolbar(toolbar);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    require(threw && (*ribbon).quick_access_toolbar() == nullptr, "a toolbar another parent holds is refused");
}

// The visible Help button ends the pinned row. It has one focus cue
// and does not change tabs or scroll the command plane.
void keyboard_help() {
    const Commands commands;
    std::shared_ptr<Ribbon> ribbon = sample_ribbon(commands);
    (*ribbon).help_button_visible = true;
    Window window(ribbon, {900.0, 121.0}, commands.resources);
    window.perform_layout();
    std::vector<std::string> requests;
    SubscriptionToken requested = (*ribbon).help_button_clicked().subscribe(RecordHelp{&requests});
    require(window.request_focus(ribbon), "focus starts on Home");
    require(key(window, PhysicalKey::tab) && key(window, PhysicalKey::tab), "Tab crosses the two tabs to Help");
    const Ribbon::Parts focused = (*ribbon).parts();
    require(focused.help_button.states.contains(AnatomyState::focus_visible) &&
                focused.focus.bounds == focused.help_button.bounds, "Help owns the focus ring");
    const std::vector<SemanticNode> nodes = (*ribbon).semantic_virtual_children();
    bool focused_help = false;
    for (const SemanticNode& node : nodes) {
        if (node.stable_id == "ribbon.help") {
            focused_help = has_semantic_state(node.states, SemanticState::focused) &&
                           has_semantic_state(node.states, SemanticState::focusable);
        }
    }
    require(focused_help, "assistive technology receives the same focused Help button");
    require(key(window, PhysicalKey::enter) && requests.size() == 1U && requests.front() == "home",
            "Enter requests the selected tab's help");
    require(key(window, PhysicalKey::tab) && (*ribbon).parts().focus.bounds != focused.focus.bounds &&
                key(window, PhysicalKey::tab, Modifier::shift) && (*ribbon).parts().focus.bounds == focused.focus.bounds,
            "Tab enters the commands and Shift+Tab returns to Help");
    (*ribbon).minimized = true;
    window.perform_layout();
    require(key(window, PhysicalKey::space) && requests.size() == 2U && requests.back() == "home",
            "Help works while the plane is folded");
    (*ribbon).help_button_visible = false;
    window.perform_layout();
    const std::vector<Ribbon::Tab> tabs = (*ribbon).realized_tabs();
    require(!tabs.empty() && tabs.front().states.focus_visible && !(*ribbon).parts().help_button.present,
            "hiding the key returns its stop to Home");
}

// The help button (owner ruling N4): hidden by default; shown, a square at the
// tab row's right end, painted as a plate and a question mark; a click, and
// accessibility's press, raise help_button_clicked with the selected tab.
void help_button() {
    const Commands commands;
    std::shared_ptr<Ribbon> ribbon = sample_ribbon(commands);
    Window window(ribbon, {900.0, 121.0}, commands.resources);
    window.perform_layout();
    require(!(*ribbon).help_button_visible.read() && !(*ribbon).parts().help_button.present,
            "the help button is hidden by default");
    std::vector<std::string> requests;
    SubscriptionToken requested = (*ribbon).help_button_clicked().subscribe(RecordHelp{&requests});
    (*ribbon).help_button_visible = true;
    window.perform_layout();
    const Ribbon::Parts parts = (*ribbon).parts();
    const Rect help = parts.help_button.bounds;
    const Rect rail = parts.tab_rail.bounds;
    require(parts.help_button.present && parts.help_label.present && help.width == help.height &&
                help.x + help.width == rail.x + rail.width && help.y >= rail.y &&
                help.y + help.height <= rail.y + rail.height,
            "the help button is a square at the tab row's right end");
    RecordingPainter painter;
    static_cast<void>(window.paint(painter, {0.0, 0.0, 900.0, 121.0}));
    require(painted(painter, "?"), "the help button paints its question mark");
    click(window, centre(help));
    require(requests.size() == 1U && requests[0] == "home", "a click raises help_button_clicked with the selected tab");
    static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, centre(help)}));
    require((*ribbon).parts().help_button.states.contains(AnatomyState::pressed), "the press shows pressed");
    static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, Point{rail.x + 1.0, 60.0}}));
    require(requests.size() == 1U && !(*ribbon).parts().help_button.states.contains(AnatomyState::pressed),
            "a release away from the button raises nothing");
    const std::vector<SemanticNode> nodes = (*ribbon).semantic_virtual_children();
    bool published = false;
    for (const SemanticNode& node : nodes) {
        if (node.stable_id == "ribbon.help" && node.role == SemanticRole::button) published = true;
    }
    require(published, "the help button is published as a button");
    require((*ribbon).on_semantic_child_action("ribbon.help", SemanticAction::press, {}) && requests.size() == 2U,
            "accessibility's press raises help_button_clicked");
    (*ribbon).help_button_visible = false;
    window.perform_layout();
    require(!(*ribbon).parts().help_button.present &&
                !(*ribbon).on_semantic_child_action("ribbon.help", SemanticAction::press, {}),
            "hidden again, the button is gone and its press refused");
    (*ribbon).request_help();
    require(requests.size() == 3U, "request_help raises help_button_clicked without the button (an F1 binding)");
}

} // namespace

// N2 (state hunt, 2026-11-23): disposing the control with its menu open
// closes the menu while the control is no longer alive; the menu's close
// report must not reach a repaint (the refusal left a noexcept function and
// ended the process). The window comes to rest, as the breaker's last step.
void disposed_with_a_menu_open() {
    const Commands commands;
    std::shared_ptr<Ribbon> ribbon = sample_ribbon(commands);
    Window window(ribbon, {900.0, 400.0}, commands.resources);
    window.perform_layout();
    require((*ribbon).show_drop_down("paste") && (*ribbon).menu_open(), "the split's menu opens");
    require((*ribbon).agrees_with_itself(), "the ribbon agrees with itself with a menu open");
    (*ribbon).dispose();
    require(!(*ribbon).is_alive() && window.focus_scope_depth() == 0U && !window.captured_control(),
            "disposing the ribbon with a menu open closes the menu and its focus scope");
}

// C40 (state hunt, 2026-11-23): set_tabs drafts the new records before it
// changes the ribbon, so a definition whose new control the window refuses
// (its identity is taken) leaves the old ribbon whole: its tabs, selection,
// hosted controls and Command watches.
void refused_set_tabs_keeps_the_old_ribbon() {
    const Commands commands;
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("root"));
    std::shared_ptr<Ribbon> ribbon = sample_ribbon(commands);
    (*ribbon).set_requested_bounds({0.0, 0.0, 900.0, 160.0});
    // Holds the identity the ribbon would give a "clash" combo box.
    std::shared_ptr<Panel> taken = make_control<Panel>(StableId("ribbon.clash"));
    (*taken).set_requested_bounds({0.0, 200.0, 40.0, 40.0});
    (*root).add_child(ribbon);
    (*root).add_child(taken);
    Window window(root, {900.0, 400.0}, commands.resources);
    window.perform_layout();
    (*ribbon).selected_tab = stxlib::Optional<std::size_t>::of(1U);
    window.perform_layout();
    const std::size_t tab_count = (*ribbon).tabs().size();
    const std::shared_ptr<ComboBox> font = (*ribbon).combo_box("font-name");
    std::vector<RibbonTabSpec> clashing = sample_tabs(commands);
    clashing[0].groups[1].commands.push_back(
        {.stable_id = "clash", .kind = RibbonCommandKind::combo_box, .text = "Clash", .choices = {"One"}});
    clashing.erase(clashing.begin() + 1);
    bool threw = false;
    try {
        (*ribbon).set_tabs(std::move(clashing));
    } catch (const std::exception&) {
        threw = true;
    }
    window.perform_layout();
    require(threw && (*ribbon).tabs().size() == tab_count &&
                (*ribbon).selected_tab.read() == stxlib::Optional<std::size_t>::of(1U) &&
                (*ribbon).combo_box("font-name") == font && (*font).parent() == ribbon &&
                (*taken).parent() == root && (*ribbon).agrees_with_itself(),
            "a refused set_tabs keeps the old tabs, selection and hosted controls");
    bool clash_found = true;
    try {
        static_cast<void>((*ribbon).combo_box("clash"));
    } catch (const std::out_of_range&) {
        clash_found = false;
    }
    require(!clash_found, "the refused definition's commands are not there");
    (*commands.cut).set_text("Snip");
    window.perform_layout();
    require((*ribbon).agrees_with_itself(), "the old records' Command watches still serve");
    (*ribbon).set_tabs(sample_tabs(commands));
    window.perform_layout();
    require((*ribbon).combo_box("font-name") == font && (*ribbon).agrees_with_itself(),
            "a good set_tabs afterwards keeps the reused control");
}

// C40/C41 (state hunt, 2026-11-23): a smaller tab list brings the selection
// and every remembered index into range, and a toolbar the window refuses
// (its identity is taken) leaves the ribbon without one; the ribbon agrees
// with itself throughout.
void agrees_after_set_tabs_and_refused_toolbar() {
    const Commands commands;
    std::shared_ptr<Ribbon> ribbon = sample_ribbon(commands);
    Window window(ribbon, {900.0, 400.0}, commands.resources);
    window.perform_layout();
    const std::size_t last = (*ribbon).realized_tabs().size() - 1U;
    (*ribbon).selected_tab = stxlib::Optional<std::size_t>::of(last);
    window.perform_layout();
    require((*ribbon).agrees_with_itself(), "the ribbon agrees with itself on its last tab");
    std::vector<RibbonTabSpec> single;
    single.push_back(RibbonTabSpec{.stable_id = "only", .text = "Only"});
    RibbonGroupSpec group{.stable_id = "group", .caption = "Group"};
    group.commands.push_back({.stable_id = "cut", .command = commands.cut});
    single[0].groups.push_back(std::move(group));
    (*ribbon).set_tabs(std::move(single));
    window.perform_layout();
    const stxlib::Optional<std::size_t> selected = (*ribbon).selected_tab.read();
    const bool in_range =
        selected == stxlib::Optional<std::size_t>{} || selected == stxlib::Optional<std::size_t>::of(0U);
    require((*ribbon).agrees_with_itself() && in_range,
            "one tab leaves the selection in range");
    // The window's root already holds the identity "ribbon".
    std::shared_ptr<QuickAccessToolbar> toolbar = make_control<QuickAccessToolbar>(StableId("ribbon"));
    bool threw = false;
    try {
        (*ribbon).set_quick_access_toolbar(toolbar);
    } catch (const std::exception&) {
        threw = true;
    }
    window.perform_layout();
    require(threw && (*ribbon).quick_access_toolbar() == nullptr && (*toolbar).parent() == nullptr &&
                (*ribbon).agrees_with_itself(),
            "a refused toolbar leaves the ribbon without one");
}

// How many of the ribbon's parts show pressed: File, help, the scroll
// buttons, the realized tabs and commands, and the group launchers.
std::size_t pressed_parts(const Ribbon& ribbon) {
    std::size_t count = 0U;
    const Ribbon::Parts parts = ribbon.parts();
    for (const PartGeometry* part : {&parts.application_button, &parts.help_button, &parts.scroll_left,
                                     &parts.scroll_right}) {
        if ((*part).states.contains(AnatomyState::pressed)) {
            ++count;
        }
    }
    for (std::size_t item = 0U; item < ribbon.realized_item_count(); ++item) {
        if (ribbon.realized_item_anatomy_states(item).contains(AnatomyState::pressed)) {
            ++count;
        }
    }
    for (const Ribbon::Group& group : ribbon.realized_groups()) {
        if (group.parts.group_launcher.states.contains(AnatomyState::pressed)) {
            ++count;
        }
    }
    return count;
}

// The press is one choice (state-machine audit): whatever part takes the
// primary press, File included, shows pressed alone until the release,
// which leaves no part pressed. Hunts a part kind whose press is never
// recorded, or never cleared.
void one_part_pressed_at_a_time() {
    const Commands commands;
    std::shared_ptr<Ribbon> ribbon = sample_ribbon(commands);
    Window window(ribbon, {900.0, 121.0}, commands.resources);
    (*ribbon).help_button_visible = true;
    window.perform_layout();
    const Ribbon::Parts parts = (*ribbon).parts();
    const Point away{parts.tab_rail.bounds.x + parts.tab_rail.bounds.width * 0.5,
                     parts.tab_rail.bounds.y + parts.tab_rail.bounds.height * 0.5};
    const std::vector<Ribbon::CommandItem> items = (*ribbon).realized_commands();
    const Ribbon::CommandItem cut = *find_command(items, "cut");
    const Rect launcher = (*ribbon).realized_groups()[0].parts.group_launcher.bounds;
    const Rect targets[] = {parts.application_button.bounds, parts.help_button.bounds, cut.parts.command_face.bounds,
                            launcher};
    const char* const names[] = {"File", "help", "a command", "a launcher"};
    for (std::size_t target = 0U; target < 4U; ++target) {
        require(pressed_parts(*ribbon) == 0U, "no part shows pressed before a press");
        static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, centre(targets[target])}));
        const std::string shown = std::string("a press on ") + names[target] + " shows one part pressed";
        require(pressed_parts(*ribbon) == 1U, shown.c_str());
        static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, away}));
        const std::string cleared = std::string("the release after ") + names[target] + " clears the press";
        require(pressed_parts(*ribbon) == 0U, cleared.c_str());
        (*ribbon).close_menus();
        window.perform_layout();
    }
    static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary,
                                               centre(parts.application_button.bounds)}));
    require((*ribbon).parts().application_button.states.contains(AnatomyState::pressed),
            "File shows pressed while held");
    static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, away}));
    (*ribbon).close_menus();
}

int main() {
    disposed_with_a_menu_open();
    agrees_after_set_tabs_and_refused_toolbar();
    refused_set_tabs_keeps_the_old_ribbon();
    geometry();
    one_command_path();
    tab_navigation();
    pointer_then_keyboard();
    state_repaints_only_its_command();
    menus_repaint_only_their_command();
    minimize_by_tab_click();
    hosted_controls();
    menus_and_launchers();
    semantics_and_region();
    arranged_within_maximum_size();
    menus_take_the_ribbon_theme();
    refusals();
    labels_and_rows();
    help_button();
    one_part_pressed_at_a_time();
    keyboard_help();
    quick_access_on_tab_row();
    minimized_popup();
    destroyed_ribbon_detaches_its_plane_popup();
    std::cout << "Ribbon: geometry, one command path, item repaint, minimizing, hosted controls, menus, launchers, "
                 "semantics, F6 region and refusals passed\n";
    return 0;
}
