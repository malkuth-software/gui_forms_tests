// The macOS host's presentation preferences and assistive-technology fact
// on the real desktop (gui-study items 1 and 2), read as the host reads
// them (read_macos_compositor_state: NSWorkspace's accessibility display
// options and voiceOverEnabled). The state must be valid; on CI, where
// VoiceOver does not run, it must say none. Skipped (77) without a window
// server session.
#include "src/surface/macos/compositor/macos_compositor.hpp"

#import <AppKit/AppKit.h>

#include <cstdlib>
#include <cstring>
#include <iostream>

int main() {
    @autoreleasepool {
        using namespace gui_forms;
        if (NSApplication.sharedApplication == nil || NSScreen.screens.count == 0) {
            std::cout << "no window server session\n";
            return 77;
        }
        const CompositorState state = host::detail::read_macos_compositor_state(CompositorGeneration{1U});
        std::cout << "high contrast " << state.high_contrast << ", increased contrast " << state.increased_contrast
                  << ", reduced motion " << state.reduced_motion << ", reduced transparency "
                  << state.reduced_transparency << ", dark " << state.dark_scheme << ", assistive technology "
                  << state.assistive_technology << '\n';
        if (!compositor_state_valid(state)) {
            std::cerr << "the host's state is not valid\n";
            return EXIT_FAILURE;
        }
        // Owner ruling T5-Q7: Increase Contrast never reports high contrast.
        if (state.high_contrast) {
            std::cerr << "the macOS host reported high contrast\n";
            return EXIT_FAILURE;
        }
        const char* const ci = std::getenv("CI");
        if (ci != nullptr && std::strcmp(ci, "true") == 0 && state.assistive_technology) {
            std::cerr << "VoiceOver does not run on CI, but the state says an assistive technology is active\n";
            return EXIT_FAILURE;
        }
    }
    return EXIT_SUCCESS;
}
