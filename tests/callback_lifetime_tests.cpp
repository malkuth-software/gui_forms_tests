// Callback lifetimes (decision 2026-12-05, option c; gui_forms
// include/gui_forms/event/call_out/call_out.hpp): application code may
// destroy the window, or the control whose event it handles, from inside
// any callback, and GUI.Forms touches nothing of the destroyed object after
// the callback returns. Each case below destroys one of them from inside
// one kind of callback and then drives the window (or a fresh one) on; the
// sanitizer runs report any use after the destruction, and the debug poison
// (Component's destroyed code, SurfaceRoot's RootPoison) fails fast at it.
//
// Kinds covered: an event the window raises (presentation, theme, active,
// focused control, focus scope, overlay closed), a control's event raised
// from routed input (context request, Button::clicked), a control destroyed
// by a handler of a focus change it caused; timer ticks (the window, the
// timer itself or a control destroyed in a tick); layout callbacks (a
// control releasing itself or a sibling in on_layout); DockSite (a panel
// factory that edits the layout or releases the site, the window destroyed
// in a layout change, the layout edited in an activation change); the help
// popup (replaced, or its window destroyed, from its own external link);
// and the matrix: each stock control released inside each kind of event a
// scripted run of pointer, key, text, context and focus input raises on it.
// The fail-fast side (a use after destruction ends the process in a debug
// build; the window destroyed inside its own layout pass is refused) is
// callback_lifetime_fail_fast_tests.cpp.

#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/check_box.hpp"
#include "gui_forms/controls/combo_box.hpp"
#include "gui_forms/controls/dock_site.hpp"
#include "gui_forms/controls/dock_workspace.hpp"
#include "gui_forms/controls/help_book.hpp"
#include "gui_forms/controls/help_book_system.hpp"
#include "gui_forms/controls/list_box.hpp"
#include "gui_forms/controls/numeric_up_down.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/radio_button.hpp"
#include "gui_forms/controls/tab_control.hpp"
#include "gui_forms/controls/tab_page.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/docking/dock_layout/dock_layout.hpp"
#include "gui_forms/docking/types/dock_types.hpp"
#include "gui_forms/event/delegate/delegate.hpp"
#include "gui_forms/event/subscription_token/subscription_token.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/events/mouse_events/mouse_events.hpp"
#include "gui_forms/help/helpbook_section/helpbook_section.hpp"
#include "gui_forms/scheduler/types/scheduler_types.hpp"
#include "gui_forms/timer/timer/timer.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/professional_theme.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace gui_forms;
using namespace std::chrono_literals;

void require(const bool condition, const char* const message) {
    if (!condition) throw std::runtime_error(message);
}

void require_named(const bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

// Removes `*held` from its parent and drops the reference (the last strong
// one, where the caller kept no other).
void release(Control::Ptr& held) {
    if (!held) return;
    const Control::Ptr parent = (*held).parent();
    if (parent) static_cast<void>((*parent).remove_child((*held).runtime_id()));
    held.reset();
}

// Destroys the window held in `*window` when called (with any arguments).
template <typename... Arguments>
class ResetWindow final {
public:
    explicit ResetWindow(std::unique_ptr<Window>& window) noexcept : window_(&window) {}
    void operator()(Arguments...) const { (*window_).reset(); }

private:
    std::unique_ptr<Window>* window_;
};

// Removes `*control` from its parent and drops the last strong reference.
template <typename ControlType, typename... Arguments>
class DropControl final {
public:
    explicit DropControl(std::shared_ptr<ControlType>& control) noexcept : control_(&control) {}
    void operator()(Arguments...) const {
        if (!*control_) return;
        const Control::Ptr parent = (**control_).parent();
        if (parent) static_cast<void>((*parent).remove_child((**control_).runtime_id()));
        (*control_).reset();
    }

private:
    std::shared_ptr<ControlType>* control_;
};

// A window over a panel holding one button at (10, 10, 80, 30) and a second
// focusable button at (10, 60, 80, 30).
struct Scene {
    Scene() {
        (*root).set_requested_bounds({0.0, 0.0, 240.0, 160.0});
        (*button).set_requested_bounds({10.0, 10.0, 80.0, 30.0});
        (*other).set_requested_bounds({10.0, 60.0, 80.0, 30.0});
        (*root).add_child(button);
        (*root).add_child(other);
        window = std::make_unique<Window>(root, Size{240.0, 160.0});
        (*window).perform_layout();
        (*window).flush();
    }

    void click_button() {
        static_cast<void>((*window).dispatch_pointer({PointerAction::down, PointerButton::primary, {20.0, 20.0}}));
        if (window) {
            static_cast<void>((*window).dispatch_pointer({PointerAction::up, PointerButton::primary, {20.0, 20.0}}));
        }
    }

    std::shared_ptr<Panel> root = make_control<Panel>(StableId("lifetime.root"));
    std::shared_ptr<Button> button = make_control<Button>(StableId("lifetime.button"));
    std::shared_ptr<Button> other = make_control<Button>(StableId("lifetime.other"));
    std::unique_ptr<Window> window;
};

// The tree outlives the window: a fresh window over it still lays out and
// flushes (the destroyed window left nothing of itself in the controls).
void reuse_tree(Scene& scene) {
    require(!scene.window, "the handler destroyed the window");
    Window again(scene.root, Size{240.0, 160.0});
    again.perform_layout();
    again.flush();
    require(again.find("lifetime.button") == scene.button, "the tree attaches to a new window");
}

void window_destroyed_in_presentation_changed() {
    Scene scene{};
    SubscriptionToken token =
        (*scene.window).presentation_changed().subscribe(ResetWindow<const PresentationSettings&>(scene.window));
    // The write records; the settle (here a layout) composes and raises
    // presentation_changed, whose handler destroys the window mid-settle.
    (*scene.window).set_text_scale(2.0);
    (*scene.window).perform_layout();
    reuse_tree(scene);
    token.disconnect();
}

void window_destroyed_in_theme_changed() {
    Scene scene{};
    SubscriptionToken token = (*scene.window).theme_changed().subscribe(ResetWindow<const Theme&>(scene.window));
    (*scene.window).set_theme(test_support::professional_theme());
    reuse_tree(scene);
    token.disconnect();
}

void window_destroyed_in_active_changed() {
    Scene scene{};
    SubscriptionToken token = (*scene.window).active_changed().subscribe(ResetWindow<bool>(scene.window));
    // A window starts active: the change is its deactivation.
    (*scene.window).set_active(false);
    reuse_tree(scene);
    token.disconnect();
}

void window_destroyed_in_focused_control_changed() {
    Scene scene{};
    SubscriptionToken token =
        (*scene.window).focused_control_changed().subscribe(ResetWindow<const FocusedControlChange&>(scene.window));
    static_cast<void>((*scene.window).request_focus(scene.other));
    reuse_tree(scene);
    token.disconnect();
}

void window_destroyed_in_focus_scope_changed() {
    Scene scene{};
    SubscriptionToken token =
        (*scene.window).focus_scope_changed().subscribe(ResetWindow<const FocusScopeChange&>(scene.window));
    static_cast<void>((*scene.window).begin_focus_scope(scene.root, scene.other));
    reuse_tree(scene);
    token.disconnect();
}

void window_destroyed_in_overlay_closed() {
    Scene scene{};
    const std::shared_ptr<Panel> overlay = make_control<Panel>(StableId("lifetime.overlay"));
    (*overlay).set_requested_bounds({100.0, 10.0, 60.0, 40.0});
    OverlayToken opened = (*scene.window).open_overlay(scene.button, overlay);
    require(opened.connected(), "the overlay opens");
    Event<>* const closed = opened.closed_event();
    require(closed != nullptr, "an open overlay has its closed event");
    SubscriptionToken token = (*closed).subscribe(ResetWindow<>(scene.window));
    opened.disconnect();
    reuse_tree(scene);
    token.disconnect();
}

void window_destroyed_in_context_request() {
    Scene scene{};
    SubscriptionToken token =
        (*scene.button).context_menu_requested().subscribe(ResetWindow<ContextMenuRequest&>(scene.window));
    static_cast<void>((*scene.window).dispatch_context_request(ContextRequestOrigin::pointer, {20.0, 20.0}));
    reuse_tree(scene);
    token.disconnect();
}

void window_destroyed_in_click() {
    Scene scene{};
    SubscriptionToken token = (*scene.button).clicked().subscribe(ResetWindow<ButtonBase&>(scene.window));
    scene.click_button();
    reuse_tree(scene);
    token.disconnect();
}

// The control whose event runs is removed and released by its own handler;
// the window carries on (paints, lays out, routes the next press).
void control_destroyed_in_its_click() {
    Scene scene{};
    const std::weak_ptr<Button> watched = scene.button;
    SubscriptionToken token =
        (*scene.button).clicked().subscribe(DropControl<Button, ButtonBase&>(scene.button));
    scene.click_button();
    require(watched.expired(), "the clicked button was released by its handler");
    require(scene.window != nullptr, "the window survives");
    (*scene.window).perform_layout();
    (*scene.window).flush();
    static_cast<void>((*scene.window).dispatch_pointer({PointerAction::down, PointerButton::primary, {20.0, 70.0}}));
    static_cast<void>((*scene.window).dispatch_pointer({PointerAction::up, PointerButton::primary, {20.0, 70.0}}));
    token.disconnect();
}

// A focus change's handler releases the control that took the focus.
void control_destroyed_in_focus_change() {
    Scene scene{};
    const std::weak_ptr<Button> watched = scene.other;
    SubscriptionToken token = (*scene.window).focused_control_changed().subscribe(
        DropControl<Button, const FocusedControlChange&>(scene.other));
    static_cast<void>((*scene.window).request_focus(scene.other));
    require(watched.expired(), "the focused button was released by the handler");
    const Control::Ptr focused = (*scene.window).focused_control();
    require(focused == nullptr || (*focused).is_alive(), "the window's focus names a living control or none");
    (*scene.window).perform_layout();
    (*scene.window).flush();
    static_cast<void>((*scene.window).move_focus(true));
    token.disconnect();
}


// -- timer ticks -------------------------------------------------------------

// Destroys the timer held in `*timer` when its tick runs.
class ResetTimer final {
public:
    explicit ResetTimer(std::unique_ptr<Timer>& timer) noexcept : timer_(&timer) {}
    void operator()() const { (*timer_).reset(); }

private:
    std::unique_ptr<Timer>* timer_;
};

// Counts the ticks it sees.
class CountTicks final {
public:
    explicit CountTicks(int& ticks) noexcept : ticks_(&ticks) {}
    void operator()() const { ++(*ticks_); }

private:
    int* ticks_;
};

// The window is destroyed inside the first of two due timers' ticks: the
// poll that ran it returns without the second timer ticking.
void window_destroyed_in_timer_tick() {
    Scene scene{};
    Timer first(*scene.window, 10ms);
    Timer second(*scene.window, 10ms);
    int second_ticks = 0;
    SubscriptionToken destroying = first.tick().subscribe(ResetWindow<>(scene.window));
    SubscriptionToken counting = second.tick().subscribe(CountTicks(second_ticks));
    const FrameTime base{};
    first.start_at(base + 10ms);
    second.start_at(base + 10ms);
    static_cast<void>((*scene.window).poll_frame_schedule(base + 10ms));
    require(second_ticks == 0, "no timer ticks after its window was destroyed in an earlier tick");
    reuse_tree(scene);
    first.dispose();
    second.dispose();
    destroying.disconnect();
    counting.disconnect();
}

// A timer destroyed in its own tick; the window polls on.
void timer_destroyed_in_its_tick() {
    Scene scene{};
    std::unique_ptr<Timer> timer = std::make_unique<Timer>(*scene.window, 10ms);
    SubscriptionToken token = (*timer).tick().subscribe(ResetTimer(timer));
    const FrameTime base{};
    (*timer).start_at(base + 10ms);
    static_cast<void>((*scene.window).poll_frame_schedule(base + 10ms));
    require(!timer, "the timer was destroyed by its tick");
    static_cast<void>((*scene.window).poll_frame_schedule(base + 20ms));
    require((*scene.window).next_wake().absent(), "the destroyed timer left no wake");
    (*scene.window).perform_layout();
    (*scene.window).flush();
    token.disconnect();
}

// A control released in a timer tick; the window lays out, flushes and
// routes the next press.
void control_destroyed_in_timer_tick() {
    Scene scene{};
    const std::weak_ptr<Button> watched = scene.button;
    Timer timer(*scene.window, 10ms);
    SubscriptionToken token = timer.tick().subscribe(DropControl<Button>(scene.button));
    const FrameTime base{};
    timer.start_at(base + 10ms);
    static_cast<void>((*scene.window).poll_frame_schedule(base + 10ms));
    require(watched.expired(), "the button was released in the tick");
    (*scene.window).perform_layout();
    (*scene.window).flush();
    static_cast<void>((*scene.window).dispatch_pointer({PointerAction::down, PointerButton::primary, {20.0, 20.0}}));
    static_cast<void>((*scene.window).dispatch_pointer({PointerAction::up, PointerButton::primary, {20.0, 20.0}}));
    timer.dispose();
    token.disconnect();
}

// -- layout callbacks --------------------------------------------------------

// A control that releases the control held in `*held` at its next on_layout
// (itself, or another). Destroying the window there is refused (fail-fast
// test window_destroyed_in_layout).
class LayoutProbe final : public Control {
public:
    explicit LayoutProbe(StableId stable_id) : Control(std::move(stable_id)) {}

    void release_at_layout(Control::Ptr& held) noexcept { held_ = &held; }

protected:
    void on_layout() override {
        Control::on_layout();
        if (held_ == nullptr) return;
        Control::Ptr* const held = held_;
        held_ = nullptr;
        release(*held);
    }

private:
    Control::Ptr* held_{};
};

// The probe and a sibling button in a window; `held` and `sibling` are the
// test's only strong references beside the tree.
struct LayoutScene {
    LayoutScene() {
        (*root).set_requested_bounds({0.0, 0.0, 240.0, 160.0});
        (*probe).set_requested_bounds({10.0, 10.0, 80.0, 30.0});
        (*sibling).set_requested_bounds({10.0, 60.0, 80.0, 30.0});
        (*root).add_child(probe);
        (*root).add_child(sibling);
        window = std::make_unique<Window>(root, Size{240.0, 160.0});
        (*window).perform_layout();
        (*window).flush();
    }

    // Moves the probe, so the next layout arranges it again.
    void relayout() {
        if (probe) (*probe).set_requested_bounds({12.0, 12.0, 84.0, 30.0});
        (*window).perform_layout();
        (*window).flush();
    }

    std::shared_ptr<Panel> root = make_control<Panel>(StableId("layout.root"));
    Control::Ptr probe = make_control<LayoutProbe>(StableId("layout.probe"));
    Control::Ptr sibling = make_control<Button>(StableId("layout.sibling"));
    std::unique_ptr<Window> window;
};

void control_released_in_its_on_layout() {
    LayoutScene scene{};
    const std::weak_ptr<Control> watched = scene.probe;
    static_cast<LayoutProbe&>(*scene.probe).release_at_layout(scene.probe);
    scene.relayout();
    require(watched.expired(), "the probe released itself in its on_layout");
    (*scene.window).perform_layout();
    (*scene.window).flush();
    require((*scene.window).find("layout.sibling") == scene.sibling, "the window keeps its other controls");
}

void sibling_released_in_on_layout() {
    LayoutScene scene{};
    const std::weak_ptr<Control> watched = scene.sibling;
    static_cast<LayoutProbe&>(*scene.probe).release_at_layout(scene.sibling);
    scene.relayout();
    require(watched.expired(), "the probe released its sibling in its on_layout");
    scene.relayout();
    require((*scene.window).find("layout.sibling") == nullptr, "the released sibling left the window");
}

// -- DockSite ----------------------------------------------------------------

// What a dock panel's factory does when it builds `trigger`'s content.
enum class FactoryAction : std::uint8_t { none, hide_panel, release_site };

// Builds each panel's content (a panel named content.<id>); building
// `trigger`'s runs `action` first, as application code may.
class DockFactory final {
public:
    void create(DockPanelCreation& creation) {
        ++made;
        if (creation.panel.value == trigger) {
            switch (action) {
            case FactoryAction::hide_panel:
                if (workspace != nullptr) static_cast<void>((*workspace).hide_panel(DockPanelId(hides)));
                break;
            case FactoryAction::release_site:
                if (site != nullptr) release(*site);
                break;
            case FactoryAction::none:
            default:
                break;
            }
        }
        creation.content = make_control<Panel>(StableId("content." + creation.panel.value));
    }

    std::size_t made{};
    std::string trigger;
    FactoryAction action{FactoryAction::none};
    DockWorkspace* workspace{};
    std::string hides;
    Control::Ptr* site{};
};

DockPanelRegistration dock_panel(DockFactory& factory, std::string id, DockPanelKind kind, DockSide side) {
    DockPanelRegistration registration{};
    registration.descriptor.id = DockPanelId(id);
    registration.descriptor.kind = kind;
    registration.descriptor.minimum_size = {80.0, 60.0};
    registration.descriptor.default_placement.side = side;
    registration.descriptor.default_placement.ratio = 0.25;
    registration.title = std::move(id);
    registration.factory = Delegate<DockPanelCreation&>::bind<DockFactory, &DockFactory::create>(factory);
    return registration;
}

// A workspace of a left tool, a right tool (hidden) and a document, realized
// by a site inside a panel, in a 640 by 400 window.
struct DockScene {
    DockScene() {
        workspace = std::make_unique<DockWorkspace>("lifetime.workspace");
        require((*workspace).register_panel(dock_panel(factory, "left", DockPanelKind::tool, DockSide::left)) &&
                    (*workspace).register_panel(dock_panel(factory, "right", DockPanelKind::tool, DockSide::right)) &&
                    (*workspace).register_panel(dock_panel(factory, "doc", DockPanelKind::document, DockSide::left)),
                "the panels register");
        require((*workspace).show_panel(DockPanelId("doc")).applied &&
                    (*workspace).show_panel(DockPanelId("left")).applied,
                "the document and the left tool show");
        (*root).set_requested_bounds({0.0, 0.0, 640.0, 400.0});
        site = make_control<DockSite>(StableId("lifetime.site"), *workspace);
        (*site).set_requested_bounds({0.0, 0.0, 640.0, 400.0});
        (*root).add_child(site);
        window = std::make_unique<Window>(root, Size{640.0, 400.0});
        (*window).perform_layout();
        (*window).flush();
    }

    void settle() {
        if (!window) return;
        (*window).perform_layout();
        (*window).flush();
    }

    DockFactory factory{};
    std::unique_ptr<DockWorkspace> workspace;
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("lifetime.dock.root"));
    Control::Ptr site;
    std::unique_ptr<Window> window;
};

// The right tool's factory hides the left tool: a layout edit inside the
// site's realize (a nested realize).
void dock_factory_edits_the_layout() {
    DockScene scene{};
    scene.factory.trigger = "right";
    scene.factory.action = FactoryAction::hide_panel;
    scene.factory.workspace = scene.workspace.get();
    scene.factory.hides = "left";
    require((*scene.workspace).show_panel(DockPanelId("right")).applied, "the right tool shows");
    scene.settle();
    scene.settle();
    require(scene.site != nullptr && (*scene.site).is_alive(), "the site survives the nested realize");
    require((*scene.window).find("lifetime.site") == scene.site, "the site stays in the window");
}

// The right tool's factory releases the site that asked for the content.
void dock_factory_releases_the_site() {
    DockScene scene{};
    const std::weak_ptr<Control> watched = scene.site;
    scene.factory.trigger = "right";
    scene.factory.action = FactoryAction::release_site;
    scene.factory.site = &scene.site;
    static_cast<void>((*scene.workspace).show_panel(DockPanelId("right")));
    scene.settle();
    require(scene.factory.made == 0U || watched.expired(), "the factory released the site");
    scene.settle();
    require((*scene.window).find("lifetime.site") == nullptr || !watched.expired(), "a released site left the window");
}

void window_destroyed_in_dock_layout_change() {
    DockScene scene{};
    SubscriptionToken token =
        (*scene.workspace).layout_changed().subscribe(ResetWindow<const DockLayoutChange&>(scene.window));
    static_cast<void>((*scene.workspace).show_panel(DockPanelId("right")));
    require(!scene.window, "the layout change's handler destroyed the window");
    Window again(scene.root, Size{640.0, 400.0});
    again.perform_layout();
    again.flush();
    require(again.find("lifetime.site") == scene.site, "the site realizes in a new window");
    token.disconnect();
}

// Hides a panel when the activation changes.
class HideOnActivation final {
public:
    HideOnActivation(DockWorkspace& workspace, std::string panel) : workspace_(&workspace), panel_(std::move(panel)) {}
    void operator()(const DockActivationChange&) const {
        static_cast<void>((*workspace_).hide_panel(DockPanelId(panel_)));
    }

private:
    DockWorkspace* workspace_;
    std::string panel_;
};

void dock_layout_edited_in_activation_change() {
    DockScene scene{};
    require((*scene.workspace).show_panel(DockPanelId("right")).applied, "the right tool shows");
    scene.settle();
    SubscriptionToken token =
        (*scene.workspace).activation_changed().subscribe(HideOnActivation(*scene.workspace, "left"));
    static_cast<void>((*scene.workspace).activate_panel(DockPanelId("right")));
    scene.settle();
    static_cast<void>((*scene.workspace).activate_panel(DockPanelId("doc")));
    scene.settle();
    require((*scene.site).is_alive(), "the site survives layout edits made in activation handlers");
    token.disconnect();
}

// -- the help popup ----------------------------------------------------------

constexpr std::string_view help_locale =
    "<locale xml:lang=\"en\">\n"
    "  <controls>\n"
    "    <control name=\"app\" text=\"Sketch\" help-line=\"The drawing window.\">\n"
    "      <help keywords=\"window\">Read [the site](https://example.org) or [the tools](app.tools).</help>\n"
    "      <control name=\"tools\" text=\"Tools\" help-line=\"The tool panel.\">\n"
    "        <help keywords=\"tools\">Pick a tool.</help>\n"
    "      </control>\n"
    "    </control>\n"
    "  </controls>\n"
    "</locale>\n";

// What an external link's handler does.
enum class LinkAction : std::uint8_t { replace_popup, destroy_window };

class OnExternalLink final {
public:
    OnExternalLink(HelpBookSystem& help, Control::Ptr anchor, std::unique_ptr<Window>& window, LinkAction action,
                   bool& fired)
        : help_(&help), anchor_(std::move(anchor)), window_(&window), action_(action), fired_(&fired) {}

    void operator()(HelpLinkActivation& activation) const {
        *fired_ = true;
        activation.handled = true;
        switch (action_) {
        case LinkAction::destroy_window:
            (*window_).reset();
            break;
        case LinkAction::replace_popup:
        default:
            static_cast<void>((*help_).show_popup("app.tools", anchor_));
            break;
        }
    }

private:
    HelpBookSystem* help_;
    Control::Ptr anchor_;
    std::unique_ptr<Window>* window_;
    LinkAction action_;
    bool* fired_;
};

// The popup's external link is activated with only the help system holding
// the popup's book; its handler replaces the popup or destroys the window.
void help_popup_external_link(const LinkAction action) {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("app"));
    const std::shared_ptr<Panel> tools = make_control<Panel>(StableId("app.tools"));
    (*root).set_requested_bounds({0.0, 0.0, 640.0, 400.0});
    (*tools).set_requested_bounds({10.0, 10.0, 200.0, 120.0});
    (*root).add_child(tools);
    std::unique_ptr<Window> window = std::make_unique<Window>(root, Size{640.0, 400.0});
    (*window).perform_layout();
    HelpBookSystem help{};
    static_cast<void>(help.load_built_in(help_locale));
    help.attach(*window);
    require(help.show_popup("app", tools) && help.popup_open(), "the page popup opens");
    (*window).perform_layout();
    bool fired = false;
    SubscriptionToken token = help.external_link().subscribe(OnExternalLink(help, tools, window, action, fired));
    // Borrowed from the help system, which holds the popup's book (and, once
    // the popup is replaced, keeps it until the window's next dispatcher
    // turn): the test holds no reference of its own.
    HelpBook& book = *help.popup_book();
    for (std::size_t link = 0U; link < book.page().links.size() && !fired; ++link) {
        if (book.page().links[link].kind == HelpLinkKind::external) static_cast<void>(book.activate_link(link));
    }
    require(fired, "the popup's external link reached the program");
    if (action == LinkAction::replace_popup) {
        require(window != nullptr && help.popup_open(), "the replacing popup is open");
        static_cast<void>((*window).drain_posted_work());
        (*window).perform_layout();
        (*window).flush();
        require(help.popup_book() != nullptr && (*help.popup_book()).page().stable_id == "app.tools",
                "the popup shows the tools page");
    } else {
        require(!window, "the handler destroyed the window");
        Window again(root, Size{640.0, 400.0});
        again.perform_layout();
        again.flush();
    }
    token.disconnect();
}

// -- the matrix: a stock control released inside each kind of event ----------

// The control the case releases, and whether the event ran.
struct Released final {
    Control::Ptr control;
    bool fired{};
};

// Releases Released::control when called (with the event's arguments).
template <typename... Arguments>
class Release final {
public:
    explicit Release(Released& released) noexcept : released_(&released) {}
    void operator()(Arguments...) const {
        (*released_).fired = true;
        release((*released_).control);
    }

private:
    Released* released_;
};

template <typename... Arguments>
SubscriptionToken release_on(Event<Arguments...>& event, Released& released) {
    SubscriptionToken token = event.subscribe(typename Event<Arguments...>::Callback(Release<Arguments...>(released)));
    return token;
}

// A window over a panel holding the target at (10, 10, 120, 60) and a
// button at (10, 150, 80, 30); Released::control is the test's only strong
// reference to the target beside the tree.
struct Stage final {
    Stage(Control::Ptr target, Released& released) : released_(&released) {
        (*root).set_requested_bounds({0.0, 0.0, 240.0, 200.0});
        (*target).set_requested_bounds({10.0, 10.0, 120.0, 60.0});
        (*other).set_requested_bounds({10.0, 150.0, 80.0, 30.0});
        (*root).add_child(target);
        (*root).add_child(other);
        (*released_).control = std::move(target);
        window = std::make_unique<Window>(root, Size{240.0, 200.0});
        (*window).perform_layout();
        (*window).flush();
    }

    void pointer(const PointerAction action, const PointerButton button, const Point at,
                 const std::uint32_t clicks = 1U) {
        PointerEvent event{};
        event.action = action;
        event.button = button;
        event.position = at;
        event.click_count = clicks;
        if (action == PointerAction::wheel) event.wheel_delta = Point{0.0, -1.0};
        static_cast<void>((*window).dispatch_pointer(event));
    }

    void key(const std::uint32_t physical_key, const Modifier modifiers = Modifier::none) {
        KeyEvent down{KeyAction::down, physical_key};
        down.modifiers = modifiers;
        static_cast<void>((*window).dispatch_key(down));
        KeyEvent up{KeyAction::up, physical_key};
        up.modifiers = modifiers;
        static_cast<void>((*window).dispatch_key(up));
    }

    void text(const std::string_view typed) {
        TextInputEvent event{};
        event.text_utf8 = std::string(typed);
        static_cast<void>((*window).dispatch_text(event));
    }

    // Pointer, key, text, context and focus input over the target, then a
    // move that arranges it again; the window carries on whatever a handler
    // released.
    void drive() {
        const Point inside{40.0, 25.0};
        const Point outside{200.0, 100.0};
        pointer(PointerAction::move, PointerButton::none, outside);
        pointer(PointerAction::move, PointerButton::none, inside);
        pointer(PointerAction::move, PointerButton::none, Point{45.0, 27.0});
        pointer(PointerAction::down, PointerButton::primary, inside);
        pointer(PointerAction::up, PointerButton::primary, inside);
        pointer(PointerAction::down, PointerButton::primary, inside, 2U);
        pointer(PointerAction::up, PointerButton::primary, inside, 2U);
        pointer(PointerAction::wheel, PointerButton::none, inside);
        key(PhysicalKey::space);
        key(PhysicalKey::enter);
        key(PhysicalKey::up);
        key(PhysicalKey::down);
        key(PhysicalKey::right);
        key(PhysicalKey::down, Modifier::alt);
        key(PhysicalKey::escape);
        key(PhysicalKey::a);
        text("a");
        key(PhysicalKey::f1);
        static_cast<void>((*window).dispatch_context_request(ContextRequestOrigin::keyboard, inside));
        static_cast<void>((*window).dispatch_context_request(ContextRequestOrigin::pointer, inside));
        key(PhysicalKey::escape);
        pointer(PointerAction::move, PointerButton::none, outside);
        key(PhysicalKey::tab);
        pointer(PointerAction::down, PointerButton::primary, Point{20.0, 160.0});
        pointer(PointerAction::up, PointerButton::primary, Point{20.0, 160.0});
        if ((*released_).control) (*(*released_).control).set_requested_bounds({12.0, 12.0, 124.0, 62.0});
        (*window).perform_layout();
        (*window).flush();
    }

    std::shared_ptr<Panel> root = make_control<Panel>(StableId("matrix.root"));
    std::shared_ptr<Button> other = make_control<Button>(StableId("matrix.other"), "Other");
    std::unique_ptr<Window> window;

private:
    Released* released_;
};

// How many cases ran their event (and so released their control).
struct Tally final {
    std::size_t cases{};
    std::size_t fired{};
};

// One case: `made` released by its handler of the event `accessor` names,
// in a scripted run; the window then lays out, flushes and still finds its
// other button. `must_fire`: the script raises this event on this control.
template <typename ControlType, typename Accessor>
void release_case(std::shared_ptr<ControlType> made, Accessor accessor, const std::string& label, Tally& tally,
                  const bool must_fire = false) {
    Released released{};
    const std::weak_ptr<ControlType> watched = made;
    SubscriptionToken token = release_on(std::invoke(accessor, *made), released);
    Stage stage(std::move(made), released);
    stage.drive();
    ++tally.cases;
    if (released.fired) ++tally.fired;
    require_named(!must_fire || released.fired, label + ": the script raised the event");
    require_named(!released.fired || watched.expired(), label + ": the handler released the control");
    require_named(stage.window != nullptr, label + ": the window survives");
    (*stage.window).perform_layout();
    (*stage.window).flush();
    require_named((*stage.window).find("matrix.other") == stage.other, label + ": the window keeps its other button");
    token.disconnect();
}

// The stock controls of the matrix.
enum class Stock : std::uint8_t {
    button,
    check_box,
    radio_button,
    text_box,
    list_box,
    combo_box,
    numeric_up_down,
    tab_control,
    panel,
};

constexpr std::array<Stock, 9> stock_controls{Stock::button,          Stock::check_box,   Stock::radio_button,
                                              Stock::text_box,        Stock::list_box,    Stock::combo_box,
                                              Stock::numeric_up_down, Stock::tab_control, Stock::panel};

const char* stock_name(const Stock kind) noexcept {
    switch (kind) {
    case Stock::button: return "Button";
    case Stock::check_box: return "CheckBox";
    case Stock::radio_button: return "RadioButton";
    case Stock::text_box: return "TextBox";
    case Stock::list_box: return "ListBox";
    case Stock::combo_box: return "ComboBox";
    case Stock::numeric_up_down: return "NumericUpDown";
    case Stock::tab_control: return "TabControl";
    case Stock::panel:
    default: return "Panel";
    }
}

std::shared_ptr<ListBox> make_list_box() {
    std::shared_ptr<ListBox> list = make_control<ListBox>(StableId("matrix.target"));
    (*list).items = {"Alpha", "Beta", "Gamma", "Delta"};
    return list;
}

std::shared_ptr<ComboBox> make_combo_box() {
    std::shared_ptr<ComboBox> combo = make_control<ComboBox>(StableId("matrix.target"));
    (*combo).items = {"One", "Two", "Three"};
    return combo;
}

std::shared_ptr<TabControl> make_tab_control() {
    std::shared_ptr<TabControl> tabs = make_control<TabControl>(StableId("matrix.target"));
    (*tabs).add_page(make_control<TabPage>(StableId("matrix.target.first"), "First"));
    (*tabs).add_page(make_control<TabPage>(StableId("matrix.target.second"), "Second"));
    return tabs;
}

Control::Ptr make_stock(const Stock kind) {
    switch (kind) {
    case Stock::button: return make_control<Button>(StableId("matrix.target"), "Target");
    case Stock::check_box: return make_control<CheckBox>(StableId("matrix.target"), "Target");
    case Stock::radio_button: return make_control<RadioButton>(StableId("matrix.target"), "Target");
    case Stock::text_box: return make_control<TextBox>(StableId("matrix.target"), "text");
    case Stock::list_box: return make_list_box();
    case Stock::combo_box: return make_combo_box();
    case Stock::numeric_up_down: return make_control<NumericUpDown>(StableId("matrix.target"));
    case Stock::tab_control: return make_tab_control();
    case Stock::panel:
    default: return make_control<Panel>(StableId("matrix.target"));
    }
}

// The kinds of event every control raises, each released inside on every
// stock control.
void every_stock_control_released_in_each_input_event(Tally& tally) {
    for (const Stock kind : stock_controls) {
        const std::string name = stock_name(kind);
        release_case(make_stock(kind), &Control::mouse_down, name + " mouse_down", tally);
        release_case(make_stock(kind), &Control::mouse_up, name + " mouse_up", tally);
        release_case(make_stock(kind), &Control::mouse_move, name + " mouse_move", tally);
        release_case(make_stock(kind), &Control::mouse_wheel, name + " mouse_wheel", tally);
        release_case(make_stock(kind), &Control::mouse_enter, name + " mouse_enter", tally);
        release_case(make_stock(kind), &Control::mouse_leave, name + " mouse_leave", tally);
        release_case(make_stock(kind), &Control::click, name + " click", tally);
        release_case(make_stock(kind), &Control::mouse_click, name + " mouse_click", tally);
        release_case(make_stock(kind), &Control::double_click, name + " double_click", tally);
        release_case(make_stock(kind), &Control::mouse_double_click, name + " mouse_double_click", tally);
        release_case(make_stock(kind), &Control::mouse_capture_changed, name + " mouse_capture_changed", tally);
        release_case(make_stock(kind), &Control::preview_key_down, name + " preview_key_down", tally);
        release_case(make_stock(kind), &Control::key_down, name + " key_down", tally);
        release_case(make_stock(kind), &Control::key_press, name + " key_press", tally);
        release_case(make_stock(kind), &Control::key_up, name + " key_up", tally);
        release_case(make_stock(kind), &Control::focus_observed, name + " focus_observed", tally);
        release_case(make_stock(kind), &Control::validating, name + " validating", tally);
        release_case(make_stock(kind), &Control::validated, name + " validated", tally);
        release_case(make_stock(kind), &Control::help_requested, name + " help_requested", tally);
        release_case(make_stock(kind), &Control::context_menu_requested, name + " context_menu_requested", tally);
        release_case(make_stock(kind), &Control::arranged_bounds_changed, name + " arranged_bounds_changed", tally);
    }
}

// Each stock control's own events.
void each_stock_control_released_in_its_own_events(Tally& tally) {
    release_case(make_control<Button>(StableId("matrix.target"), "Target"), &ButtonBase::clicked, "Button clicked",
                 tally, true);
    release_case(make_control<CheckBox>(StableId("matrix.target"), "Target"), &CheckBox::checked_changed,
                 "CheckBox checked_changed", tally, true);
    release_case(make_control<CheckBox>(StableId("matrix.target"), "Target"), &CheckBox::check_state_changed,
                 "CheckBox check_state_changed", tally, true);
    release_case(make_control<RadioButton>(StableId("matrix.target"), "Target"), &RadioButton::checked_changed,
                 "RadioButton checked_changed", tally, true);
    release_case(make_control<TextBox>(StableId("matrix.target"), "text"), &TextBox::text_changed,
                 "TextBox text_changed", tally, true);
    release_case(make_control<TextBox>(StableId("matrix.target"), "text"), &TextBox::selection_changed,
                 "TextBox selection_changed", tally);
    release_case(make_control<TextBox>(StableId("matrix.target"), "text"), &TextBox::committed, "TextBox committed",
                 tally);
    release_case(make_control<TextBox>(StableId("matrix.target"), "text"), &TextBox::cancelled, "TextBox cancelled",
                 tally);
    release_case(make_list_box(), &ListBox::selection_changed, "ListBox selection_changed", tally);
    release_case(make_list_box(), &ListBox::item_activated, "ListBox item_activated", tally);
    release_case(make_combo_box(), &ComboBox::drop_down_changed, "ComboBox drop_down_changed", tally);
    release_case(make_combo_box(), &ComboBox::text_changed, "ComboBox text_changed", tally);
    release_case(make_control<NumericUpDown>(StableId("matrix.target")), &NumericUpDown::value_changed,
                 "NumericUpDown value_changed", tally);
    release_case(make_tab_control(), &TabControl::selected_index_changed, "TabControl selected_index_changed", tally);
    release_case(make_tab_control(), &TabControl::selecting, "TabControl selecting", tally);
    release_case(make_tab_control(), &TabControl::deselecting, "TabControl deselecting", tally);
}

} // namespace

int main() {
    try {
        window_destroyed_in_presentation_changed();
        window_destroyed_in_theme_changed();
        window_destroyed_in_active_changed();
        window_destroyed_in_focused_control_changed();
        window_destroyed_in_focus_scope_changed();
        window_destroyed_in_overlay_closed();
        window_destroyed_in_context_request();
        window_destroyed_in_click();
        control_destroyed_in_its_click();
        control_destroyed_in_focus_change();
        window_destroyed_in_timer_tick();
        timer_destroyed_in_its_tick();
        control_destroyed_in_timer_tick();
        control_released_in_its_on_layout();
        sibling_released_in_on_layout();
        dock_factory_edits_the_layout();
        dock_factory_releases_the_site();
        window_destroyed_in_dock_layout_change();
        dock_layout_edited_in_activation_change();
        help_popup_external_link(LinkAction::replace_popup);
        help_popup_external_link(LinkAction::destroy_window);
        Tally tally{};
        every_stock_control_released_in_each_input_event(tally);
        each_stock_control_released_in_its_own_events(tally);
        require(tally.fired > 0U, "the script raises the matrix's events");
        std::cout << "gui_forms_callback_lifetime_tests: " << tally.fired << " of " << tally.cases
                  << " matrix cases released their control\n";
        std::cout << "gui_forms_callback_lifetime_tests: all tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "gui_forms_callback_lifetime_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
