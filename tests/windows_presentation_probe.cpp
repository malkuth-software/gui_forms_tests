// The Windows host's presentation preferences and assistive-technology fact
// on the real desktop (gui-study items 1 and 2), read as the host reads
// them (read_windows_compositor_state on a window of the probe's own). The
// state must be valid; on CI, where no screen reader runs, no UI Automation
// client may be reported. Skipped (77) when no window can be made (a
// session without a desktop).
#include "src/surface/windows/compositor/windows_compositor.hpp"

#include <windows.h>

#include <cstdlib>
#include <cstring>
#include <iostream>

int main() {
    using namespace gui_forms;
    HWND window = CreateWindowExW(0, L"STATIC", L"presentation probe", WS_OVERLAPPED, 0, 0, 100, 100, nullptr,
                                  nullptr, GetModuleHandleW(nullptr), nullptr);
    if (window == nullptr) {
        std::cout << "no window could be made\n";
        return 77;
    }
    const CompositorState state = host::detail::read_windows_compositor_state(window, CompositorGeneration{1U});
    DestroyWindow(window);
    std::cout << "high contrast " << state.high_contrast << ", reduced motion " << state.reduced_motion
              << ", reduced transparency " << state.reduced_transparency << ", dark " << state.dark_scheme
              << ", text scale " << state.text_scale << ", assistive technology " << state.assistive_technology
              << '\n';
    if (!compositor_state_valid(state)) {
        std::cerr << "the host's state is not valid\n";
        return EXIT_FAILURE;
    }
    if (state.assistive_technology != host::detail::windows_assistive_technology_listening()) {
        std::cerr << "the state's assistive technology differs from UiaClientsAreListening\n";
        return EXIT_FAILURE;
    }
    const char* const ci = std::getenv("CI");
    if (ci != nullptr && std::strcmp(ci, "true") == 0 && state.assistive_technology) {
        std::cerr << "no screen reader runs on CI, but a UI Automation client is reported\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
