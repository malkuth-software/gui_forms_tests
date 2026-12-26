#include "src/surface/linux/accessibility/linux_accessibility.hpp"
#include "gui_forms/basic_controls.hpp"
#include "gui_forms/input_controls.hpp"
#if defined(GUI_FORMS_LINUX_ACCESSIBILITY_ATSPI)
#include "src/host/linux/accessibility/atspi_mapping.hpp"
#endif
#include <X11/Xlib.h>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <iostream>
using namespace gui_forms;
using namespace gui_forms::host::linux_detail;
namespace {
struct Fixture {
    int presses = 0;
    void pressed(ButtonBase&) { ++presses; }
};
}
#if defined(GUI_FORMS_LINUX_ACCESSIBILITY_ATSPI)
namespace {
// --signatures: the bridge's wire contract, one line per entry, for
// tests/atspi_introspection_client.py to compare with the bus's own.
void print_signatures() {
    for (std::size_t i = 0; i < atspi::served_method_count(); ++i) {
        const atspi::MethodSignature& method = atspi::served_method(i);
        std::cout << "served\t" << method.interface << '\t' << method.member << '\t' << method.in << '\t' << method.out << '\n';
    }
    for (std::size_t i = 0; i < atspi::called_method_count(); ++i) {
        const atspi::MethodSignature& method = atspi::called_method(i);
        std::cout << "called\t" << method.interface << '\t' << method.member << '\t' << method.in << '\t' << method.out << '\n';
    }
    for (std::size_t i = 0; i < atspi::signal_count(); ++i) {
        const atspi::SignalSignature& signal = atspi::signal_signature(i);
        std::cout << "signal\t" << signal.interface << '\t' << signal.member << '\t' << signal.signature << '\n';
    }
    for (std::size_t i = 0; i < atspi::property_count(); ++i) {
        const atspi::PropertySignature& property = atspi::property_signature(i);
        std::cout << "property\t" << property.interface << '\t' << property.name << '\t' << property.type << '\t'
                  << (property.writable ? "readwrite" : "read") << '\n';
    }
}
}
#endif
int main(int argc, char** argv) {
    // --events: stay up until terminated, toggling the window's activation
    // each second and forwarding a key ("a") every 100 ms, for the AT-SPI
    // client's window, focus and key-forwarding checks.
    bool events = false;
#if defined(GUI_FORMS_LINUX_ACCESSIBILITY_ATSPI)
    if (argc == 2 && std::strcmp(argv[1], "--signatures") == 0) { print_signatures(); return 0; }
    events = argc == 2 && std::strcmp(argv[1], "--events") == 0;
#else
    static_cast<void>(argc); static_cast<void>(argv);
#endif
    Display* display = XOpenDisplay(nullptr);
    if (!display) { return 1; }
    ::Window native = XCreateSimpleWindow(display, DefaultRootWindow(display), 0, 0, 400, 300, 0, 0, 0xffffff);
    XMapWindow(display, native); XFlush(display);
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("root"));
    std::shared_ptr<Button> button = make_control<Button>(StableId("press"), "Draw mark");
    (*button).set_requested_bounds({10, 10, 160, 30}); (*root).add_child(button);
    std::shared_ptr<NumericUpDown> number = make_control<NumericUpDown>(StableId("position"));
    (*number).accessible_name = "Canvas X"; (*number).set_range(0, 200); (*number).set_requested_bounds({10, 50, 160, 30}); (*root).add_child(number);
    std::shared_ptr<TextBox> text = make_control<TextBox>(StableId("text"));
    (*text).accessible_name = "Artwork text"; (*text).set_requested_bounds({10, 90, 160, 30}); (*root).add_child(text);
    Fixture fixture; SubscriptionToken token = (*button).clicked().subscribe(Delegate<ButtonBase&>::bind<Fixture, &Fixture::pressed>(fixture));
    gui_forms::Window model(root, {400, 300}); model.perform_layout();
    LinuxAccessibility accessibility(display, native, model, "Plan accessibility fixture");
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(25);
    // The event schedule runs on the clock, not on loop passes: each pass
    // that forwards a key gets replies on the bus, which end the next wait
    // at once, so a pass count would toggle and forward as fast as the bus
    // answers and flood the client.
    using Clock = std::chrono::steady_clock;
    bool active = false;
    std::uint32_t keys = 0U;
    Clock::time_point next_toggle = Clock::now();
    Clock::time_point next_key = Clock::now();
    while (events || Clock::now() < deadline) {
        accessibility_dispatch(); accessibility.update();
        if (events) {
            const Clock::time_point now = Clock::now();
            if (now >= next_toggle) {
                active = !active; accessibility.set_active(active);
                next_toggle = now + std::chrono::seconds(1);
            }
            if (now >= next_key) {
                ++keys;
                AccessibleKey key{}; key.keysym = 0x61U; key.keycode = 38U; key.time = keys;
                key.text = "a"; key.is_text = true;
                key.pressed = true; accessibility.forward_key(key);
                key.pressed = false; accessibility.forward_key(key);
                next_key = now + std::chrono::milliseconds(100);
            }
            const Clock::time_point next = std::min(next_toggle, next_key);
            const long long wait = std::chrono::duration_cast<std::chrono::milliseconds>(next - Clock::now()).count();
            accessibility_wait(ConnectionNumber(display), -1, static_cast<int>(std::clamp(wait, 1LL, 100LL)));
            while (XPending(display)) { XEvent event{}; XNextEvent(display, &event); }
            continue;
        }
        // The client's last request puts the caret after the combining
        // sequence of "e", U+0301 and "x" (byte 3), after the Text checks.
        if (fixture.presses == 1 && (*number).value.read() == 37 && (*text).text.read() == "e\xCC\x81x" &&
            (*text).selection().caret == Utf8Offset(3U)) {
            std::cout << "AT-SPI action, numeric value, UTF-8 text edit and Text interface passed\n";
            accessibility.detach(); XDestroyWindow(display, native); XCloseDisplay(display); return 0;
        }
        accessibility_wait(ConnectionNumber(display), -1, 100);
        while (XPending(display)) { XEvent event{}; XNextEvent(display, &event); }
    }
    std::cerr << "AT-SPI fixture timed out: presses=" << fixture.presses << " value=" << (*number).value.read() << " text=" << (*text).text.read() << '\n';
    accessibility.detach(); XDestroyWindow(display, native); XCloseDisplay(display); return 2;
}
