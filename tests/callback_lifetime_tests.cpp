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
// from routed input (context request, Button::clicked), and a control
// destroyed by a handler of a focus change it caused. The fail-fast side
// (a use after destruction ends the process in a debug build) is
// callback_lifetime_fail_fast_tests.cpp.

#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/event/subscription_token/subscription_token.hpp"
#include "gui_forms/events/mouse_events/mouse_events.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/professional_theme.hpp"

#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {

using namespace gui_forms;

void require(const bool condition, const char* const message) {
    if (!condition) throw std::runtime_error(message);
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
    (*scene.window).set_text_scale(2.0);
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
    (*scene.window).set_active(true);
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
        std::cout << "gui_forms_callback_lifetime_tests: all tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "gui_forms_callback_lifetime_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
