#include "page_tests.hpp"
#include "gui_forms/controls/check_box.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/list_box.hpp"

#include <span>
#include <string>
#include <algorithm>
#include <cmath>
#include <string_view>

namespace gallery_pages_tests {

namespace {

constexpr std::size_t no_line = static_cast<std::size_t>(-1);

// The index of the first log line at or after `from` that contains `text`.
std::size_t find_line(const ListBox& log, std::string_view text, std::size_t from = 0U) {
    const std::span<const std::string> items = gui_forms::unchecked_view(log.items.read());
    for (std::size_t index = from; index < items.size(); ++index) {
        if (items[index].find(text) != std::string::npos) return index;
    }
    return no_line;
}

// The index of the first log line that is exactly `text`.
std::size_t find_exact(const ListBox& log, std::string_view text) {
    const std::span<const std::string> items = gui_forms::unchecked_view(log.items.read());
    for (std::size_t index = 0U; index < items.size(); ++index) {
        if (items[index] == text) return index;
    }
    return no_line;
}

// How many log lines contain `text`.
std::size_t count_lines(const ListBox& log, std::string_view text) {
    const std::span<const std::string> items = gui_forms::unchecked_view(log.items.read());
    std::size_t found = 0U;
    for (const std::string& line : items) {
        if (line.find(text) != std::string::npos) ++found;
    }
    return found;
}

void press(Window& window, Point point, Modifier modifiers, std::uint32_t clicks) {
    PointerEvent down{};
    down.action = PointerAction::down;
    down.button = PointerButton::primary;
    down.position = point;
    down.modifiers = modifiers;
    down.pointer_id = 1U;
    down.click_count = clicks;
    PointerEvent up = down;
    up.action = PointerAction::up;
    static_cast<void>(window.dispatch_pointer(down));
    static_cast<void>(window.dispatch_pointer(up));
}

// `control`'s centre once the page viewport shows it: the page flows
// taller than the viewport (layout stage D), so a press is aimed only after
// the target is scrolled in, as click() does.
Point shown_center(Window& window, const Control::Ptr& control) {
    reveal_in_page_viewport(window, control);
    const Point point = center(control);
    return point;
}

} // namespace

// The input-and-rules page: the target's WinForms mouse events reach the
// log, newest first, in the raisers' order; a pointer context request is logged and handled;
// the page's three rules run before the subscribers once armed, and stop
// when revoked.
void test_input_and_rules(gui_forms::Window& window) {
    select_page(window, "input-and-rules");
    const Control::Ptr target = window.find("gallery.input.target");
    const std::shared_ptr<ListBox> log = std::dynamic_pointer_cast<ListBox>(window.find("gallery.input.log"));
    const std::shared_ptr<Label> statistics =
        std::dynamic_pointer_cast<Label>(window.find("gallery.input.rules.statistics"));
    const Control::Ptr armed = window.find("gallery.input.rules.armed");
    const std::shared_ptr<CheckBox> marked = std::dynamic_pointer_cast<CheckBox>(window.find("gallery.input.marked"));
    const Control::Ptr button = window.find("gallery.input.press");
    const Control::Ptr clear = window.find("gallery.input.clear");
    const Control::Ptr copy = window.find("gallery.input.copy");
    const std::shared_ptr<Label> counters = std::dynamic_pointer_cast<Label>(window.find("gallery.input.counters"));
    const Control::Ptr checklist = window.find("gallery.input.checklist");
    require(target && log && statistics && armed && marked && button && clear && copy && counters && checklist,
            "the input-and-rules page publishes its target, log and rule controls by stable id");

    window.perform_layout();
    const Rect empty_target = (*target).absolute_bounds();
    const Rect empty_log = (*log).absolute_bounds();
    require(empty_log.x >= empty_target.right(), "the empty event log starts beside its target");
    // A click: MouseDown, then MouseUp (raised at the target phase of the
    // release's route), then Click and MouseClick. A panel
    // whose mouse events only have subscribers does not handle the pointer,
    // so the press is dispatched without requiring it handled.
    press(window, shown_center(window, target), Modifier::none, 1U);
    const std::size_t down = find_line(*log, "MouseDown · primary ×1");
    const std::size_t clicked = find_exact(*log, "Click");
    const std::size_t mouse_click = find_line(*log, "MouseClick · primary ×1");
    const std::size_t up = find_line(*log, "MouseUp · primary ×1");
    require(down != no_line && clicked != no_line && mouse_click != no_line && up != no_line,
            "a click on the target logs MouseDown, Click, MouseClick and MouseUp");
    require(mouse_click < clicked && clicked < up && up < down,
            "newest first, the log keeps the raisers' order: MouseDown, MouseUp, Click, MouseClick");
    require((*log).items.read()[static_cast<std::size_t>(down)].find("· mouse 1") != std::string::npos,
            "a mouse line names its source and pointer");
    const std::string counted = (*counters).text.read();
    require(counted.find("mouse ") == 0U && counted.find("down 1") != std::string::npos,
            "the counters count the press by source and kind");

    // A pointer context request is logged at the target and handled there.
    require(window.dispatch_context_request(ContextRequestOrigin::pointer, shown_center(window, target)),
            "the target handles a pointer context request");
    require(find_line(*log, "ContextMenuRequested · pointer") != no_line,
            "the context request reaches the log");
    static_cast<void>(window.dispatch_key({KeyAction::down, PhysicalKey::escape}));

    // The log keeps its history: a dozen more clicks go on top, the first
    // lines stay below them, and the view stays at the top (the newest).
    for (std::size_t round = 0U; round < 12U; ++round) press(window, shown_center(window, target), Modifier::none, 1U);
    window.perform_layout();
    const Rect filled_target = (*target).absolute_bounds();
    const Rect filled_log = (*log).absolute_bounds();
    require(filled_target.width == empty_target.width && filled_log.width == empty_log.width &&
                filled_log.x == empty_log.x && filled_log.y - filled_target.y == empty_log.y - empty_target.y,
            "a filled mouse log keeps its column and the target keeps its width");
    const std::size_t line_count = (*log).items.read().size();
    require(line_count > 40U && count_lines(*log, "MouseDown · primary ×1") == 13U,
            "earlier events stay in the history");
    require((*log).top_index.read() == 0U, "the view shows the newest lines");

    // A touch contact's press is its own pointer, and the counters show it
    // pressed until it is released.
    PointerEvent touch_down{};
    touch_down.action = PointerAction::down;
    touch_down.button = PointerButton::primary;
    touch_down.position = shown_center(window, target);
    touch_down.pointer_id = contact_pointer_id(7U, false);
    static_cast<void>(window.dispatch_pointer(touch_down));
    require(find_line(*log, "MouseDown · primary ×1") == find_line(*log, "· touch 7"),
            "a touch press is logged with its source and contact");
    require((*counters).text.read().find("contacts pressed now 1") != std::string::npos,
            "the counters show the contact pressed");
    PointerEvent touch_up = touch_down;
    touch_up.action = PointerAction::up;
    static_cast<void>(window.dispatch_pointer(touch_up));
    require((*counters).text.read().find("contacts pressed now 0") != std::string::npos,
            "and released");

    // A pinch's began reaches the log (the page subscribes to gestures).
    GestureEvent pinch{};
    pinch.kind = GestureKind::magnify;
    pinch.gesture_phase = GesturePhase::began;
    pinch.position = shown_center(window, target);
    pinch.scale = 1.5;
    static_cast<void>(window.dispatch_gesture(pinch));
    require(find_line(*log, "Pinch (magnify) · began") == 0U, "a gesture's began is logged");

    // Arm the rules through the bound check box.
    click(window, clear);
    require((*log).items.read().empty(), "Clear empties the log");
    require((*statistics).text.read() == "Rules not armed", "the rules start unarmed");
    click(window, armed);
    require(find_line(*log, "Rules armed") != no_line && (*statistics).text.read().find("Occurrences") == 0U,
            "checking the bound box arms the rules and shows the window's rule statistics");

    // Rule 1: a Shift+click on the button is consumed before its command.
    press(window, shown_center(window, button), Modifier::shift, 1U);
    require(find_line(*log, "Rule 1 consumed") != no_line, "the Shift+click rule fires");
    require(find_line(*log, "command ran") == no_line, "a consumed Click withholds the button's command");
    click(window, button);
    require(find_line(*log, "The button's command ran (1)") != no_line, "a plain click still runs the command");

    // Rule 2: H while hovering the target toggles the bound Marked box.
    require(!(*marked).checked.read(), "Marked starts cleared");
    static_cast<void>(
        window.dispatch_pointer({PointerAction::move, PointerButton::none, shown_center(window, target)}));
    static_cast<void>(window.dispatch_key({KeyAction::down, PhysicalKey::h}));
    static_cast<void>(window.dispatch_key({KeyAction::up, PhysicalKey::h}));
    require((*marked).checked.read() && find_line(*log, "Rule 2") != no_line,
            "H over the target toggles the Value the Marked box binds");

    // Rule 3 notes the double-click before the target's subscribers.
    press(window, shown_center(window, target), Modifier::none, 1U);
    press(window, shown_center(window, target), Modifier::none, 2U);
    const std::size_t noted = find_line(*log, "Rule 3 saw MouseDoubleClick");
    const std::size_t subscribed = find_line(*log, "MouseDoubleClick · primary ×2");
    require(noted != no_line && subscribed != no_line && subscribed < noted,
            "the double-click rule runs before the target's MouseDoubleClick subscribers (newest first)");
    // DoubleClick itself is logged before them, and the view is at the top.
    const std::size_t double_click = find_exact(*log, "DoubleClick");
    require(double_click != no_line && noted < double_click,
            "the second press's release raises DoubleClick before MouseDoubleClick");
    require((*log).top_index.read() == 0U, "the log view keeps the newest lines in sight");

    // Revoked, the rules stop.
    click(window, armed);
    require(find_line(*log, "Rules revoked") != no_line && (*statistics).text.read() == "Rules not armed",
            "clearing the bound box revokes the rules");
    click(window, clear);
    press(window, shown_center(window, button), Modifier::shift, 1U);
    require(find_line(*log, "Rule 1") == no_line && find_line(*log, "command ran") != no_line,
            "with the rules revoked a Shift+click runs the command");
}

} // namespace gallery_pages_tests
