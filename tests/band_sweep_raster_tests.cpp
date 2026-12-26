// The window band's sweep (the MCP in-use sign's motion) in pixels: each
// step hands the host only the parts of the band its glint left and
// reached (owner, 2026-12-16: a band animation must not draw more than
// its own strips, and the macOS host presents what it is handed in the
// band's own layers). The class hunted is a sweep step whose kept
// presentation misses band pixels that changed (a stale glint left on the
// screen, or a glint that does not appear), at either scale, square or
// rounded, across the outline's start; and a step that hands over the
// whole band again.
//
// The rule the cases read: compose the band over a frame before a step
// and after it (compose_band, the hosts' own composition). Every pixel
// that differs lies inside a rectangle take_band_presentation returned
// for that step; and the step's rectangles cover well under the strips'
// whole area.

#include "gui_forms/capture/offscreen_raster/offscreen_raster.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/diagnostics/invalidation_overlay/invalidation_overlay.hpp"
#include "gui_forms/engine/motion_clock/motion_clock.hpp"
#include "gui_forms/host/types/host_types.hpp"
#include "gui_forms/presentation/presentation_types.hpp"
#include "gui_forms/presentation/band/window_band.hpp"
#include "gui_forms/scheduler/types/scheduler_types.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"
#include "headless_host.hpp"
#include "support/test_paths.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;

int failures = 0;

void require(bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << "gui_forms_band_sweep_raster_tests: " << message << '\n';
    ++failures;
}

// The motion clock's time, set by the test; declared before the window.
class ManualTime final : public MotionTimeSource {
public:
    [[nodiscard]] FrameTime now() const noexcept override { return time; }
    FrameTime time{std::chrono::seconds(1000)};
};

class NullPainter final : public Painter {
public:
    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    void fill_rect(Rect, Color) override {}
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    void draw_image(ImageId, Rect, double) override {}
};

std::unique_ptr<OffscreenRaster> make_raster() {
    OffscreenRasterOptions options{};
    options.font_directory = GUI_FORMS_TEST_FONT_DIR;
    OffscreenRasterCreateResult made = OffscreenRaster::create(options);
    require(made.succeeded(), "the bundled faces make a raster");
    if (!made.succeeded()) return nullptr;
    return made.take_raster();
}

// The band composed over a clear frame of the client at `scale`.
std::vector<std::byte> composed_band(Window& window, Size client, double scale, std::uint32_t& width,
                                     std::uint32_t& height) {
    width = static_cast<std::uint32_t>(std::ceil(client.width * scale));
    height = static_cast<std::uint32_t>(std::ceil(client.height * scale));
    std::vector<std::byte> pixels(static_cast<std::size_t>(width) * height * 4U, std::byte{0});
    InvalidationOverlayTarget target{};
    target.pixels = std::span<std::byte>(pixels);
    target.width = width;
    target.height = height;
    target.row_bytes = static_cast<std::size_t>(width) * 4U;
    window.compose_band(target, scale,
                        DevicePixelRect{0, 0, static_cast<std::int32_t>(width), static_cast<std::int32_t>(height)});
    return pixels;
}

// Whether the device pixel (x, y) at `scale` lies inside one of `kept`.
bool kept_pixel(std::span<const Rect> kept, std::uint32_t x, std::uint32_t y, double scale) {
    const Point centre{(static_cast<double>(x) + 0.5) / scale, (static_cast<double>(y) + 0.5) / scale};
    for (const Rect& rectangle : kept) {
        if (rectangle.contains(centre)) return true;
    }
    return false;
}

// One sweep through `steps` steps of a 30th of a second on a 6-unit band,
// square or (through the headless host's corner report) rounded.
void sweep_case(OffscreenRaster& raster, double scale, bool rounded, int steps) {
    const std::string where = std::string(rounded ? "rounded" : "square") + " sweep at " +
                              std::to_string(static_cast<int>(scale * 100.0)) + "%";
    ManualTime time{};
    const Size client{300.0, 200.0};
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("sweep.root"));
    Window window(root, client);
    window.set_active(true);
    window.motion_clock().set_time_source(&time);
    PresentationSettings settings = window.presentation_base();
    settings.reduced_motion = false;
    window.set_presentation_settings(settings);
    window.perform_layout(); // presentation is decided at the settle
    host::HeadlessHost headless(window);
    if (rounded) {
        require(headless.dispatch(HostAttachEvent{client, 1.0}, 1).accepted(), where + ": the host attaches");
        WindowCornerReport corners{};
        corners.shape = WindowCornerShape::rounded;
        corners.radius = 10.0;
        corners.complied = true;
        headless.headless_services().set_corner_report(WindowCornerPreference::system, corners);
        // The window starts at the system preference: a move away and back
        // asks the host again, which then reports the rounded corners.
        window.set_corner_preference(WindowCornerPreference::round);
        window.set_corner_preference(WindowCornerPreference::system);
        require(window.band_snapshot().corners.shape == WindowCornerShape::rounded,
                where + ": the band follows the rounded corners");
    }
    OffscreenAttachment attached(raster, window);
    window.declare_band(WindowBandOptions{6.0, WindowBandFullScreen::stays});
    WindowBandAppearance sweeping{};
    sweeping.state = WindowBandState::sweeping;
    sweeping.rest_colour.set(Color::rgba(20, 70, 160));
    sweeping.lit_colour.set(Color::rgba(255, 255, 255));
    sweeping.frequency = 0.6;
    window.set_band_appearance(sweeping);
    window.perform_layout();
    window.set_band_presented(true);
    require(window.band_presented(), where + ": the band is composed at present time");
    require(window.band_snapshot().moving, where + ": the sweep moves");
    NullPainter painter{};
    const stxlib::Optional<PaintReceipt> receipt = window.paint(painter, Rect{0.0, 0.0, client.width, client.height});
    if (receipt.present()) static_cast<void>(window.notify_presented(*receipt.value()));
    static_cast<void>(window.take_damage());
    static_cast<void>(window.take_band_presentation());

    const double band_area = 2.0 * client.width * 6.0 + 2.0 * (client.height - 12.0) * 6.0;
    std::uint32_t width = 0U;
    std::uint32_t height = 0U;
    std::vector<std::byte> before = composed_band(window, client, scale, width, height);
    int missed_steps = 0;
    int whole_steps = 0;
    int changed_steps = 0;
    double largest = 0.0;
    for (int step = 0; step < steps; ++step) {
        time.time += std::chrono::microseconds(33'400);
        static_cast<void>(window.poll_frame_schedule(time.time));
        const DamageRegion kept = window.take_band_presentation();
        require(window.take_damage().empty(), where + ": a sweep step paints nothing");
        const std::vector<std::byte> after = composed_band(window, client, scale, width, height);
        bool changed = false;
        bool missed = false;
        for (std::uint32_t y = 0U; y < height; ++y) {
            for (std::uint32_t x = 0U; x < width; ++x) {
                const std::size_t at = (static_cast<std::size_t>(y) * width + x) * 4U;
                const bool same = before[at] == after[at] && before[at + 1U] == after[at + 1U] &&
                                  before[at + 2U] == after[at + 2U] && before[at + 3U] == after[at + 3U];
                if (same) continue;
                changed = true;
                if (!kept_pixel(kept.rectangles(), x, y, scale)) {
                    if (!missed) {
                        std::cerr << where << " step " << step << ": pixel " << x << "," << y
                                  << " changed outside the kept rectangles\n";
                    }
                    missed = true;
                }
            }
        }
        double area = 0.0;
        for (const Rect& rectangle : kept.rectangles()) {
            area += rectangle.area();
        }
        largest = std::max(largest, area);
        if (changed) ++changed_steps;
        if (missed) ++missed_steps;
        if (area >= band_area * 0.9) ++whole_steps;
        before = after;
    }
    std::cerr << where << ": " << changed_steps << " of " << steps << " steps changed the band; the largest step kept "
              << largest << " of " << band_area << " square units\n";
    require(changed_steps >= steps - 2, where + ": the glint moves every step");
    require(missed_steps == 0, where + ": every band pixel a step changed lies in what the step handed the host");
    require(whole_steps == 0, where + ": no step hands the whole band over again");
    window.motion_clock().set_time_source(nullptr);
}

void test_sweep_hands_over_only_its_glint(OffscreenRaster& raster) {
    // 60 steps pass the outline's start once (a lap is 50 steps at 0.6 Hz).
    sweep_case(raster, 1.0, false, 60);
    sweep_case(raster, 2.0, false, 24);
    sweep_case(raster, 1.0, true, 60);
    sweep_case(raster, 2.0, true, 24);
}

} // namespace

int main() {
    const std::unique_ptr<OffscreenRaster> raster = make_raster();
    if (!raster) return 1;
    test_sweep_hands_over_only_its_glint(*raster);
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "band sweep raster tests passed\n";
    return 0;
}
