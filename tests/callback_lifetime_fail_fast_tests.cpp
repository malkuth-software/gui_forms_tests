// The debug poison of callback lifetimes (decision 2026-12-05, option c,
// item 4): in a debug build a component or a window used after its
// destruction fails fast at the use. Each mode builds its object in storage
// the test keeps, ends its lifetime with an explicit destructor call, and
// then uses it; cmake/expect_fail_fast.cmake checks the report and that
// "survived" is never printed. A build with NDEBUG has no poison: the mode
// says it is skipped and the script passes it.
// - component_after_destruction: Component::is_alive reads the destroyed
//   code (component.lifecycle);
// - window_after_destruction: SurfaceRoot::check_access reads RootPoison's
//   destroyed code (surface_root.poison).
// - window_destroyed_in_layout: a control's on_layout destroys its window;
//   Window::~Window refuses it inside the layout pass
//   (window.destroyed_in_layout), in every build.

#include "gui_forms/component/component/component.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"

#include "gui_forms/control/control/control.hpp"

#include <array>
#include <cstddef>
#include <cstdio>
#include <memory>
#include <new>
#include <string_view>
#include <utility>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace {

using namespace gui_forms;

void quiet_crash_reporting() {
#if defined(_WIN32)
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#if defined(_MSC_VER) || defined(_UCRT)
    _set_abort_behavior(0U, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
#endif
}

class PlainComponent final : public Component {};

void component_after_destruction_mode() {
    alignas(PlainComponent) std::array<std::byte, sizeof(PlainComponent)> storage{};
    PlainComponent* const component = ::new (static_cast<void*>(storage.data())) PlainComponent();
    (*component).~PlainComponent();
    const bool alive = (*component).is_alive();
    std::printf("survived: alive=%d\n", alive ? 1 : 0);
}

void window_after_destruction_mode() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("poison.root"));
    alignas(Window) static std::array<std::byte, sizeof(Window)> storage{};
    Window* const window = ::new (static_cast<void*>(storage.data())) Window(root, Size{120.0, 80.0});
    (*window).~Window();
    const bool access = (*window).check_access();
    std::printf("survived: access=%d\n", access ? 1 : 0);
}

// Destroys the window held in `*window` at its next on_layout once armed.
class DestroyWindowAtLayout final : public Control {
public:
    DestroyWindowAtLayout(StableId stable_id, std::unique_ptr<Window>& window)
        : Control(std::move(stable_id)), window_(&window) {}

    void arm() noexcept { armed_ = true; }

protected:
    void on_layout() override {
        Control::on_layout();
        if (armed_) (*window_).reset();
    }

private:
    std::unique_ptr<Window>* window_;
    bool armed_{};
};

void window_destroyed_in_layout_mode() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("refusal.root"));
    std::unique_ptr<Window> window;
    const std::shared_ptr<DestroyWindowAtLayout> probe =
        make_control<DestroyWindowAtLayout>(StableId("refusal.probe"), window);
    (*root).set_requested_bounds({0.0, 0.0, 120.0, 80.0});
    (*probe).set_requested_bounds({10.0, 10.0, 40.0, 20.0});
    (*root).add_child(probe);
    window = std::make_unique<Window>(root, Size{120.0, 80.0});
    (*window).perform_layout();
    (*probe).arm();
    (*probe).set_requested_bounds({12.0, 12.0, 40.0, 20.0});
    (*window).perform_layout();
    std::printf("survived: window=%d\n", window ? 1 : 0);
}

} // namespace

int main(int argc, char** argv) {
    quiet_crash_reporting();
    const std::string_view mode = argc > 1 ? std::string_view(argv[1]) : std::string_view();
#if defined(NDEBUG)
    if (mode == "component_after_destruction" || mode == "window_after_destruction") {
        std::printf("callback lifetimes: skipped, the mode needs a debug build\n");
        return 0;
    }
#endif
    if (mode == "component_after_destruction") {
        component_after_destruction_mode();
    } else if (mode == "window_after_destruction") {
        window_after_destruction_mode();
    } else if (mode == "window_destroyed_in_layout") {
        window_destroyed_in_layout_mode();
    } else {
        std::fprintf(stderr, "usage: gui_forms_callback_lifetime_fail_fast_tests "
                             "component_after_destruction|window_after_destruction|window_destroyed_in_layout\n");
        return 2;
    }
    return 0;
}
