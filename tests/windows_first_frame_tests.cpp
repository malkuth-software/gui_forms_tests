// The Windows first-frame show (owner: paint first, then display, so that a
// program stuck in contention never shows an empty frame): the first show
// paints the first frame into the raster before ShowWindow, the window
// appears with it, and its first WM_PAINT only copies it. Hunts the class
// of a window shown before its frame, or one whose first WM_PAINT paints
// again:
// - after show_with the frame is painted once and acknowledged, before any
//   WM_PAINT;
// - the first WM_PAINT paints nothing (the model starts no paint lease) and
//   leaves the raster's frame as the window's;
// - the start-up work that waits for the first frame (the drop target, the
//   accessibility attach) runs after it, from its posted message, never
//   before;
// - a show that maximizes the window paints at the maximized size: the
//   show's own WM_SIZE finds the raster current and the staged frame stays;
// - the paint ahead is a host draw: the draw re-entry flag is held while the
//   controls it settles are recorded and released after, and a show reached while one of the
//   window's draws runs paints nothing ahead, leaving the first WM_PAINT to
//   paint (the class: a host draw outside the re-entry guard).
// - DWM composes nothing of the window before its first frame is on it: the
//   first show cloaks the window (DWMWA_CLOAK) and the first WM_PAINT
//   uncloaks it, whether it copied the staged frame or painted one (the
//   class: a show that lets DWM compose the window before its WM_PAINT).
// The first window is a hidden, unactivated popup; the maximized window is
// shown and activated for a moment, then destroyed.
#include "gui_forms/basic_controls.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/window.hpp"
// windows_host.cpp uses the native input gate, whose header 1.0.5 includes
// only in an MCP build.
#include "src/core/host/session/session_directory.hpp"
#include "src/surface/windows/application/windows_host.cpp"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>

namespace gui_forms::host {
namespace {

constexpr Size scene_size{160.0, 100.0};

// Records, when it paints, whether the host's draw re-entry flag was set.
class DrawFlagProbe final : public Control {
public:
    explicit DrawFlagProbe(StableId id) : Control(std::move(id)) {}

    void on_paint(Painter&, Rect) override {
        painted = true;
        flag_held = flag != nullptr && *flag;
    }

    const bool* flag{};
    bool painted{};
    bool flag_held{};
};

struct FirstFrameHostFixture final {
    static void require(bool condition, const std::string& message) {
        if (!condition) throw std::runtime_error(message);
    }

    // The first show's machine (WindowsHostState::first_show_): shown, its
    // first WM_PAINT still to run, and the window cloaked for it.
    static bool cloaked_for_first_paint(const WindowsHostState& state) {
        const WindowsHostState::FirstShowAwaitingPaint* const awaiting =
            std::get_if<WindowsHostState::FirstShowAwaitingPaint>(&state.first_show_);
        const bool result = awaiting != nullptr && (*awaiting).cloaked;
        return result;
    }

    // Shown, and the frame painted before the show staged in the raster for
    // the first WM_PAINT to copy.
    static bool first_frame_staged(const WindowsHostState& state) {
        const WindowsHostState::FirstShowAwaitingPaint* const awaiting =
            std::get_if<WindowsHostState::FirstShowAwaitingPaint>(&state.first_show_);
        const bool result = awaiting != nullptr && (*awaiting).frame_staged;
        return result;
    }

    // The start-up work that waits for the first frame has not run yet
    // (pending, or posted and not dispatched).
    static bool start_up_waiting(const WindowsHostState& state) {
        const bool result = state.start_up_ != WindowsHostState::StartUpStep::done;
        return result;
    }

    // Whether DWM keeps `window` cloaked (DWMWA_CLOAKED): it composes
    // nothing of it.
    static bool cloaked(HWND window) {
        static const DwmGetWindowAttributeFunction get_attribute = load_dwm_get_window_attribute();
        if (get_attribute == nullptr) return false;
        DWORD value = 0U;
        if (FAILED(get_attribute(window, DWMWA_CLOAKED, &value, sizeof(value)))) return false;
        return value != 0U;
    }

    // After a first show: the window is shown cloaked where DWM offers the
    // cloak, and DWM reports it so.
    static void require_cloaked_until_first_paint(const WindowsHostState& state, HWND window,
                                                  const std::string& which) {
        require(cloaked_for_first_paint(state) || load_cloak_attribute() == nullptr,
                which + ": the first show cloaks the window where DWM offers the cloak");
        if (cloaked_for_first_paint(state))
            require(cloaked(window), which + ": DWM composes nothing of the window before its first frame");
    }

    // After the first WM_PAINT: the frame is on the window and DWM shows it.
    static void require_uncloaked(const WindowsHostState& state, HWND window, const std::string& which) {
        require(!cloaked_for_first_paint(state), which + ": the first WM_PAINT ends the cloak");
        require(!cloaked(window), which + ": DWM shows the window once its first frame is on it");
    }

    // Dispatches the posted start-up messages for `window`; the count.
    static unsigned dispatch_start_up(HWND window) {
        unsigned count = 0U;
        MSG message{};
        while (PeekMessageW(&message, window, start_up_message, start_up_message, PM_REMOVE) != FALSE) {
            DispatchMessageW(&message);
            count = count + 1U;
        }
        return count;
    }

    static std::unique_ptr<Window> make_model() {
        const std::shared_ptr<Panel> root = make_control<Panel>(StableId("first-frame.root"));
        const std::shared_ptr<Button> button = make_control<Button>(StableId("first-frame.button"));
        (*button).set_requested_bounds({10.0, 10.0, 80.0, 24.0});
        (*root).add_child(button);
        std::unique_ptr<Window> owned = std::make_unique<Window>(root, scene_size);
        return owned;
    }

    static void exercise_popup(const ATOM native_class) {
        std::unique_ptr<Window> owned = make_model();
        Window& model = *owned;
        WindowsHostOptions options{};
        options.quit_thread_on_close = false;
        options.print_metrics_on_close = false;
        options.scale_override = 1.0;
        WindowsHostState state(std::move(owned), options);
        HWND window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                                      reinterpret_cast<LPCWSTR>(static_cast<ULONG_PTR>(native_class)),
                                      L"First frame fixture", WS_POPUP, 0, 0, static_cast<int>(scene_size.width),
                                      static_cast<int>(scene_size.height), nullptr, nullptr,
                                      GetModuleHandleW(nullptr), &state);
        require(window != nullptr, "fixture native creation");
        require(state.initialize(window), "fixture host initialization");
        require(state.will_show(), "the window is ready to show");
        require(start_up_waiting(state), "the start-up work waits for the first frame");
#if !defined(GUI_FORMS_HIGH_INTEGRITY)
        require(!state.drop_registration_.registered(), "no drop target before the first frame");
#endif
        const std::uint64_t before = model.paint_lease_snapshot().leases_started;

        state.show_with(SW_SHOWNOACTIVATE);
        require(IsWindowVisible(window) != FALSE, "the window is shown");
        const PaintLeaseSnapshot staged = model.paint_lease_snapshot();
        require(staged.leases_started == before + 1U, "the first frame is painted once, before the show");
        require(staged.presented_revision == staged.rendered_revision,
                "the first frame is acknowledged before any WM_PAINT");
        require(first_frame_staged(state), "the raster holds the frame for the first WM_PAINT");
        require(state.raster_.holds_presentable_frame(), "the raster's frame is whole");
        require(dispatch_start_up(window) == 0U, "nothing of the start-up work is posted before the first frame");
        require_cloaked_until_first_paint(state, window, "popup");

        UpdateWindow(window);
        require_uncloaked(state, window, "popup");
        require(model.paint_lease_snapshot().leases_started == before + 1U, "the first WM_PAINT paints nothing");
        require(!first_frame_staged(state), "the first WM_PAINT copied the staged frame");
        require(start_up_waiting(state), "the start-up work runs after the first frame, from its message");
        require(dispatch_start_up(window) == 1U, "the first frame posts the start-up work once");
        require(!start_up_waiting(state), "the start-up work ran");
#if !defined(GUI_FORMS_HIGH_INTEGRITY)
        require(state.drop_registration_.registered(), "the drop target is registered after the first frame");
#endif
        InvalidateRect(window, nullptr, FALSE);
        UpdateWindow(window);
        require(dispatch_start_up(window) == 0U, "a later paint posts nothing");
        DestroyWindow(window);
    }

    static void exercise_maximized(const ATOM native_class) {
        std::unique_ptr<Window> owned = make_model();
        Window& model = *owned;
        WindowsHostOptions options{};
        options.quit_thread_on_close = false;
        options.print_metrics_on_close = false;
        WindowsHostState state(std::move(owned), options);
        HWND window = CreateWindowExW(0, reinterpret_cast<LPCWSTR>(static_cast<ULONG_PTR>(native_class)),
                                      L"First frame maximized fixture", WS_OVERLAPPEDWINDOW, 0, 0,
                                      static_cast<int>(scene_size.width), static_cast<int>(scene_size.height),
                                      nullptr, nullptr, GetModuleHandleW(nullptr), &state);
        require(window != nullptr, "maximized fixture native creation");
        require(state.initialize(window), "maximized fixture host initialization");
        require(state.will_show(), "the maximized window is ready to show");
        const std::uint64_t before = model.paint_lease_snapshot().leases_started;

        state.show_with(SW_SHOWMAXIMIZED);
        RECT client{};
        require(GetClientRect(window, &client) != FALSE, "the maximized client area reads");
        require(client.right - client.left == state.raster_.width() &&
                    client.bottom - client.top == state.raster_.height(),
                "the raster was sized for the maximized client area before the first frame");
        require(model.paint_lease_snapshot().leases_started == before + 1U,
                "one frame, painted at the maximized size");
        require(first_frame_staged(state), "the show's resize keeps the staged frame");
        require_cloaked_until_first_paint(state, window, "maximized");
        UpdateWindow(window);
        require(!first_frame_staged(state), "the first WM_PAINT copied the staged frame");
        require_uncloaked(state, window, "maximized");
        ShowWindow(window, SW_HIDE);
        DestroyWindow(window);
    }

    static void exercise_draw_guard(const ATOM native_class) {
        const std::shared_ptr<Panel> root = make_control<Panel>(StableId("first-frame.guard.root"));
        const std::shared_ptr<DrawFlagProbe> probe =
            make_control<DrawFlagProbe>(StableId("first-frame.guard.probe"));
        (*probe).set_requested_bounds({10.0, 10.0, 80.0, 24.0});
        (*root).add_child(probe);
        std::unique_ptr<Window> owned = std::make_unique<Window>(root, scene_size);
        Window& model = *owned;
        WindowsHostOptions options{};
        options.quit_thread_on_close = false;
        options.print_metrics_on_close = false;
        options.scale_override = 1.0;
        WindowsHostState state(std::move(owned), options);
        HWND window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                                      reinterpret_cast<LPCWSTR>(static_cast<ULONG_PTR>(native_class)),
                                      L"First frame guard fixture", WS_POPUP, 0, 0,
                                      static_cast<int>(scene_size.width), static_cast<int>(scene_size.height),
                                      nullptr, nullptr, GetModuleHandleW(nullptr), &state);
        require(window != nullptr, "guard fixture native creation");
        require(state.initialize(window), "guard fixture host initialization");
        (*probe).flag = &state.drawing_;
        // The attach's settle recorded the probe already, outside any host
        // draw (a settle records, a draw presents). Marked again, the probe
        // is recorded by the next settle: the one the draw under test runs.
        (*probe).painted = false;
        (*probe).invalidate(Dirty::paint);
        const std::uint64_t before = model.paint_lease_snapshot().leases_started;

        // A show reached while one of the window's draws runs.
        state.drawing_ = true;
        state.show_with(SW_SHOWNOACTIVATE);
        require(IsWindowVisible(window) != FALSE, "the window is shown from inside a draw");
        require(model.paint_lease_snapshot().leases_started == before, "a show inside a draw paints nothing ahead");
        require(!(*probe).painted, "no control painted inside the running draw");
        require(!first_frame_staged(state), "no staged frame: the first WM_PAINT paints");
        require(state.drawing_, "the running draw still holds the flag");
        require_cloaked_until_first_paint(state, window, "show inside a draw");
        state.drawing_ = false;
        UpdateWindow(window);
        require_uncloaked(state, window, "show inside a draw");
        require(model.paint_lease_snapshot().leases_started == before + 1U, "the first WM_PAINT painted the frame");
        require((*probe).painted && (*probe).flag_held, "WM_PAINT paints under the re-entry flag");
        require(!state.drawing_, "WM_PAINT released the flag");
        DestroyWindow(window);
    }

    static void exercise_guard_held(const ATOM native_class) {
        const std::shared_ptr<Panel> root = make_control<Panel>(StableId("first-frame.held.root"));
        const std::shared_ptr<DrawFlagProbe> probe =
            make_control<DrawFlagProbe>(StableId("first-frame.held.probe"));
        (*probe).set_requested_bounds({10.0, 10.0, 80.0, 24.0});
        (*root).add_child(probe);
        std::unique_ptr<Window> owned = std::make_unique<Window>(root, scene_size);
        WindowsHostOptions options{};
        options.quit_thread_on_close = false;
        options.print_metrics_on_close = false;
        options.scale_override = 1.0;
        WindowsHostState state(std::move(owned), options);
        HWND window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                                      reinterpret_cast<LPCWSTR>(static_cast<ULONG_PTR>(native_class)),
                                      L"First frame held fixture", WS_POPUP, 0, 0,
                                      static_cast<int>(scene_size.width), static_cast<int>(scene_size.height),
                                      nullptr, nullptr, GetModuleHandleW(nullptr), &state);
        require(window != nullptr, "held fixture native creation");
        require(state.initialize(window), "held fixture host initialization");
        (*probe).flag = &state.drawing_;
        // The attach's settle recorded the probe already, outside any host
        // draw (a settle records, a draw presents). Marked again, the probe
        // is recorded by the next settle: the one the draw under test runs.
        (*probe).painted = false;
        (*probe).invalidate(Dirty::paint);

        state.show_with(SW_SHOWNOACTIVATE);
        require((*probe).painted, "the paint ahead painted the probe");
        require((*probe).flag_held, "the paint ahead paints under the re-entry flag");
        require(!state.drawing_, "the paint ahead released the flag");
        require(first_frame_staged(state), "the paint ahead staged the frame");
        DestroyWindow(window);
    }

    static void run() {
        WNDCLASSEXW native_class{};
        native_class.cbSize = sizeof(native_class);
        native_class.lpfnWndProc = window_procedure;
        native_class.hInstance = GetModuleHandleW(nullptr);
        native_class.lpszClassName = L"GUIForms.FirstFrameFixture.v1";
        const ATOM registered_class = RegisterClassExW(&native_class);
        require(registered_class != 0, "fixture class registration");
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        exercise_popup(registered_class);
        exercise_maximized(registered_class);
        exercise_guard_held(registered_class);
        exercise_draw_guard(registered_class);
        if (SUCCEEDED(com)) CoUninitialize();
        require(UnregisterClassW(native_class.lpszClassName, native_class.hInstance) != FALSE,
                "fixture class release");
    }
};

} // namespace
} // namespace gui_forms::host

int main() {
    try {
        gui_forms::host::FirstFrameHostFixture::run();
    } catch (const std::exception& error) {
        std::cerr << "windows first frame failure: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "windows first frame tests passed\n";
    return EXIT_SUCCESS;
}
