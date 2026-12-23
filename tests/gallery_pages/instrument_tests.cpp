#include "support.hpp"
#include "demo/gallery_instrument.hpp"

#include <memory>

// The instrument page: an application's own control on a paint-gated timer.
namespace gallery_pages_tests {

void test_instrument(Window& window) {
    select_page(window, "instrument");
    const std::shared_ptr<gallery::Instrument> instrument =
        std::dynamic_pointer_cast<gallery::Instrument>(window.find("gallery.instrument"));
    require(instrument != nullptr && window.find("gallery.instrument-group") != nullptr,
            "the custom instrument resolves by stable ID in its group");
    require((*instrument).value() == 0.42, "the instrument shows the model's starting level");
    // The instrument sweeps on its own paint-gated UI timer (ADR-016), which
    // starts when the shown instrument is first painted.
    CountingPainter painter;
    window.perform_layout();
    const Size size = window.client_size();
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, size.width, size.height}));
    require(window.next_wake().present(), "the instrument schedules its sweep timer while shown");
}

} // namespace gallery_pages_tests
