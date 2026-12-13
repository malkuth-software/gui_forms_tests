// The Wayland host under a real compositor (tests/wayland_host_smoke.sh
// starts a headless Weston and runs this with GUI_FORMS_LINUX_HOST=wayland
// and no DISPLAY, so an X11 fallback fails instead of passing): one window
// with a label and a button, captured once its first frame is presented.
// The capture proves the path a touch panel takes: the registry and its
// globals, the configure, the first paint before the map, the shm buffer
// and the frame callback. Exit 0 when the capture was saved.
#include "gui_forms/basic_controls.hpp"
#include "gui_forms/platform/linux_host.hpp"
#include "gui_forms/window.hpp"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

int main(int argc, char **argv) {
    using namespace gui_forms;
    if (argc < 2) {
        std::cerr << "usage: gui_forms_wayland_host_smoke <capture.png>\n";
        return 2;
    }
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("smoke.root"));
    std::shared_ptr<Label> label = make_control<Label>(StableId("smoke.label"), "GUI.Forms on Wayland");
    (*label).set_requested_bounds({16.0, 16.0, 240.0, 24.0});
    std::shared_ptr<Button> button = make_control<Button>(StableId("smoke.button"), "Press");
    (*button).set_requested_bounds({16.0, 56.0, 120.0, 32.0});
    (*root).add_child(label);
    (*root).add_child(button);
    host::LinuxApplicationWindow entry;
    entry.stable_id = "smoke.window";
    entry.model = std::make_unique<Window>(root, Size{320.0, 200.0});
    entry.options.title = "GUI.Forms Wayland smoke";
    entry.options.initial_size = Size{320.0, 200.0};
    entry.options.capture_path = argv[1];
    entry.options.print_metrics_on_close = false;
    std::vector<host::LinuxApplicationWindow> windows;
    windows.push_back(std::move(entry));
    const std::int32_t code = host::run_linux_application(std::move(windows));
    return static_cast<int>(code);
}
