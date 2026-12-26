// The Linux host's session-bus reads on a real desktop (gui-study items 1
// and 2): the desktop portal's appearance and the accessibility status
// through STXlib's D-Bus client, as the X11 host reads them. Skipped (77)
// without a session bus, or where the desktop's portal names no appearance
// key. On CI, where no screen reader runs, the status must say none.
#include "src/surface/linux/services/linux_desktop_bus.hpp"
#include "src/surface/linux/settings/desktop_bus_watch.hpp"

#include <poll.h>

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <optional>

namespace {

using gui_forms::host::linux_detail::DesktopBusWatch;
using gui_forms::host::linux_detail::LinuxDesktopBus;
using gui_forms::host::linux_detail::PortalAppearance;

const char* flag_text(const std::optional<bool>& flag) {
    if (!flag.has_value()) return "unnamed";
    return *flag ? "on" : "off";
}

} // namespace

int main() {
    LinuxDesktopBus* const bus = LinuxDesktopBus::acquire();
    if (bus == nullptr || !(*bus).session().open_now()) {
        std::cout << "no session bus\n";
        if (bus != nullptr) LinuxDesktopBus::release();
        return 77;
    }
    int result = EXIT_SUCCESS;
    {
        const std::unique_ptr<DesktopBusWatch> watch = std::make_unique<DesktopBusWatch>(*bus);
        const std::chrono::steady_clock::time_point deadline =
            std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!(*watch).answered() && std::chrono::steady_clock::now() < deadline) {
            pollfd descriptor{(*bus).wait_descriptor(), POLLIN, 0};
            static_cast<void>(poll(&descriptor, descriptor.fd < 0 ? 0U : 1U, 50));
            (*bus).serve();
        }
        const PortalAppearance& appearance = (*watch).appearance();
        std::cout << "answered " << ((*watch).answered() ? "yes" : "no") << ", high contrast "
                  << flag_text(appearance.high_contrast) << ", dark " << flag_text(appearance.dark_scheme)
                  << ", reduced motion " << flag_text(appearance.reduced_motion) << ", assistive technology "
                  << ((*watch).assistive_technology() ? "on" : "off") << '\n';
        const char* const ci = std::getenv("CI");
        const bool on_ci = ci != nullptr && std::strcmp(ci, "true") == 0;
        if (!(*watch).answered()) {
            std::cerr << "the session bus did not answer within 5 s\n";
            result = EXIT_FAILURE;
        } else if (on_ci && (*watch).assistive_technology()) {
            std::cerr << "no screen reader runs on CI, but the status says an assistive technology is active\n";
            result = EXIT_FAILURE;
        } else if (!appearance.high_contrast.has_value() && !appearance.dark_scheme.has_value() &&
                   !appearance.reduced_motion.has_value()) {
            std::cout << "the desktop's portal names no appearance key\n";
            result = 77;
        }
    }
    LinuxDesktopBus::release();
    return result;
}
