// Frames in flight, on every host's surface (SurfaceRoot::hold_for_present;
// docs/user/presentation.md, "Frames in flight"). The class: a window that
// paints again while its surface still has a frame in flight, so one shown
// frame costs several paints (the web page's scroll and animation stalls),
// or a hold that outlives its surface, so the window's timers wait for
// input.
//
// Each case runs on each host's surface as the window model sees it: the
// web page's, which shows a frame after it takes it, and the macOS,
// Windows, X11, framebuffer, Haiku and headless surfaces, which show it at
// once. The surfaces differ only in when they say a frame is shown; the
// mechanism is the model's, so a host that holds wrongly fails here.
//
// The negative control drives the web surface without the hold, as the
// window manager did before it held (two paints for one shown frame), and
// checks that the measure the cases use sees the extra paints.
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/presentation/presentation_types.hpp"
#include "gui_forms/scheduler/frame_request_token/frame_request_token.hpp"
#include "gui_forms/scheduler/types/scheduler_types.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <stxlib/optional.hpp>

namespace {

using namespace gui_forms;
using namespace std::chrono_literals;

void expect(const bool condition, const std::string_view surface, const std::string_view message) {
    if (condition) {
        return;
    }
    std::cerr << "present hold failure (" << surface << "): " << message << '\n';
    std::exit(EXIT_FAILURE);
}

// Counts draws; where they land does not matter here.
class CountingPainter final : public Painter {
public:
    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    void clip_rounded_rect(Rect, double) override {}
    void fill_rect(Rect, Color) override { ++draws; }
    void fill_rounded_rect(Rect, double, Color) override { ++draws; }
    void stroke_rect(Rect, Color, double) override { ++draws; }
    void stroke_rounded_rect(Rect, double, Color, double) override { ++draws; }
    void fill_linear_gradient(Rect, Point, Point, std::span<const GradientStop>) override { ++draws; }
    void fill_radial_gradient(Rect, Point, Size, std::span<const GradientStop>) override { ++draws; }
    void draw_box_shadow(Rect, double, Point, double, double, Color) override { ++draws; }
    void draw_line(Point, Point, Color, double) override { ++draws; }
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override { ++draws; }
    void draw_image(ImageId, Rect, double) override { ++draws; }

    std::uint64_t draws{};
};

// The host's paint wake (SurfaceRoot::set_paint_wake_handler), counted.
class CountWakes final {
public:
    explicit CountWakes(std::shared_ptr<std::uint64_t> count) : count_(std::move(count)) {}
    void operator()() const { ++(*count_); }

private:
    std::shared_ptr<std::uint64_t> count_;
};

// When a host's surface says a frame it took is shown.
enum class Shows : std::uint8_t {
    // After it took it: the web page's presented message.
    later,
    // Inside the paint: a copy into the window system's storage, or the
    // window manager's surface on a host that presents at once.
    at_once,
};

struct HostSurface final {
    std::string_view name;
    Shows shows;
};

constexpr std::array<HostSurface, 7> host_surfaces{{
    {"web", Shows::later},
    {"macos", Shows::at_once},
    {"windows", Shows::at_once},
    {"x11", Shows::at_once},
    {"framebuffer", Shows::at_once},
    {"haiku", Shows::at_once},
    {"headless", Shows::at_once},
}};

// One window on one host's surface, driven as its host drives it: a turn
// takes the window's damage, keeps it while the surface holds a frame, and
// otherwise paints it, reports it presented when the raster holds it (as
// the window manager and the X11 host do), and hands it to the surface.
class SurfaceDriver final {
public:
    SurfaceDriver(HostSurface surface, bool holds)
        : surface_(surface), holds_(holds), root_(make_control<Panel>(StableId("hold.root"))),
          tile_(make_control<Panel>(StableId("hold.tile"))), wakes_(std::make_shared<std::uint64_t>(0U)) {
        (*tile_).set_bounds({20.0, 20.0, 80.0, 40.0});
        (*root_).add_child(tile_);
        window_ = std::make_unique<Window>(root_, Size{200.0, 120.0});
        (*window_).set_paint_wake_handler(CountWakes(wakes_));
        (*window_).perform_layout();
    }

    [[nodiscard]] Window& window() noexcept { return *window_; }
    [[nodiscard]] const std::shared_ptr<Panel>& tile() const noexcept { return tile_; }
    [[nodiscard]] std::uint64_t wakes() const noexcept { return *wakes_; }
    [[nodiscard]] std::uint64_t paints() const noexcept { return paints_; }
    [[nodiscard]] bool in_flight() const noexcept { return in_flight_; }
    // Paints made while the surface had a frame in flight: the class.
    [[nodiscard]] std::uint64_t paints_in_flight() const noexcept { return paints_in_flight_; }

    // A change the window paints.
    void change(const std::uint8_t shade) {
        (*tile_).set_background(Color::rgba(shade, 40, 40));
        (*window_).flush();
    }

    // One host turn.
    void turn() {
        const DamageRegion fresh = (*window_).take_damage();
        for (std::size_t index = 0U; index < fresh.rectangles().size(); ++index) {
            kept_.add(fresh.rectangles()[index]);
        }
        if (kept_.empty() || (*window_).present_held()) {
            return;
        }
        CountingPainter painter;
        const stxlib::Optional<PaintReceipt> receipt = (*window_).paint(painter, kept_.rectangles());
        if (receipt.absent()) {
            return;
        }
        ++paints_;
        if (in_flight_) {
            ++paints_in_flight_;
        }
        kept_.clear();
        static_cast<void>((*window_).notify_presented(*receipt.value()));
        if (surface_.shows == Shows::later) {
            in_flight_ = true;
            if (holds_) {
                (*window_).hold_for_present();
            }
        }
    }

    // The surface says the frame in flight is shown.
    void shown() {
        in_flight_ = false;
        (*window_).show_held_present();
    }

    // The surface is torn down, hidden or lost with the frame in flight.
    void released() {
        in_flight_ = false;
        (*window_).release_held_present();
    }

private:
    HostSurface surface_;
    bool holds_;
    std::shared_ptr<Panel> root_;
    std::shared_ptr<Panel> tile_;
    std::shared_ptr<std::uint64_t> wakes_;
    std::unique_ptr<Window> window_;
    DamageRegion kept_;
    std::uint64_t paints_{};
    std::uint64_t paints_in_flight_{};
    bool in_flight_{};
};

// Three changes, each followed by a turn, while the first painted frame is
// in flight; then the surface shows it.
void three_changes_in_flight(SurfaceDriver& driver) {
    driver.turn();
    driver.change(80U);
    driver.turn();
    driver.change(120U);
    driver.turn();
    driver.change(160U);
    driver.turn();
}

// The hold, and one paint per shown frame; on a surface that shows at once,
// every change paints as before and nothing holds.
void one_paint_per_shown_frame(const HostSurface surface) {
    SurfaceDriver driver(surface, true);
    driver.turn();
    const std::uint64_t first = driver.paints();
    expect(first == 1U, surface.name, "the first frame paints");
    const PaintLeaseSnapshot before = driver.window().paint_lease_snapshot();
    const std::uint64_t wakes_before = driver.wakes();
    const FrameRequestToken pending =
        driver.window().schedule_paint(driver.tile(), FrameClock::now() + 5ms);
    three_changes_in_flight(driver);
    const PaintLeaseSnapshot during = driver.window().paint_lease_snapshot();
    expect(driver.paints_in_flight() == 0U, surface.name, "no paint while a frame is in flight");
    if (surface.shows == Shows::at_once) {
        expect(driver.paints() == first + 3U, surface.name, "a surface that shows at once paints every change");
        expect(!during.present_held, surface.name, "a surface that shows at once never holds");
        expect(during.paints_held == before.paints_held, surface.name, "nothing is declined");
        expect(driver.window().next_wake().present(), surface.name, "its frame requests still wake it");
        return;
    }
    expect(driver.paints() == first, surface.name, "the held window paints nothing");
    expect(during.present_held, surface.name, "the window holds while its frame is in flight");
    expect(during.leases_started == before.leases_started, surface.name, "no lease starts while held");
    expect(driver.wakes() == wakes_before, surface.name, "no paint wake is asked of the host while held");
    expect(driver.window().next_wake().absent(), surface.name, "no frame request wakes the held window");
    driver.shown();
    const PaintLeaseSnapshot shown = driver.window().paint_lease_snapshot();
    expect(!shown.present_held, surface.name, "the shown frame ends the hold");
    expect(shown.present_holds_shown == before.present_holds_shown + 1U, surface.name, "the hold ended shown");
    expect(driver.wakes() > wakes_before || driver.window().next_wake().present(), surface.name,
           "the end of the hold wakes the host for what waited");
    driver.turn();
    expect(driver.paints() == first + 1U, surface.name, "the turn after the shown frame paints once");
    static_cast<void>(pending);
}

// A surface torn down, hidden or lost with a frame in flight releases the
// hold, so the window's frame requests wake it again without input.
void torn_down_surface_releases(const HostSurface surface) {
    SurfaceDriver driver(surface, true);
    driver.turn();
    driver.change(90U);
    const FrameRequestToken pending =
        driver.window().schedule_paint(driver.tile(), FrameClock::now() + 5ms);
    driver.turn();
    driver.released();
    const PaintLeaseSnapshot released = driver.window().paint_lease_snapshot();
    expect(!released.present_held, surface.name, "a released surface holds nothing");
    expect(driver.window().next_wake().present(), surface.name, "the frame request wakes the window again");
    if (surface.shows == Shows::later) {
        expect(released.present_holds_released == 1U, surface.name, "the hold ended unshown");
    } else {
        expect(released.present_holds_released == 0U, surface.name, "nothing was held to release");
    }
    driver.turn();
    expect(driver.paints() == 2U, surface.name, "the kept change paints after the release");

    // Hidden: an occluded window releases its own hold and takes none.
    driver.change(100U);
    driver.turn();
    driver.window().set_occluded(true, FrameClock::now());
    expect(!driver.window().present_held(), surface.name, "an occluded window holds nothing");
    driver.window().hold_for_present();
    expect(!driver.window().present_held(), surface.name, "a hidden surface's frame is not waited on");
    driver.window().set_occluded(false, FrameClock::now());
    // Show and release with nothing held change nothing.
    const PaintLeaseSnapshot idle = driver.window().paint_lease_snapshot();
    driver.window().show_held_present();
    driver.window().release_held_present();
    const PaintLeaseSnapshot after = driver.window().paint_lease_snapshot();
    expect(after.present_holds_shown == idle.present_holds_shown &&
               after.present_holds_released == idle.present_holds_released,
           surface.name, "show and release without a hold count nothing");
    static_cast<void>(pending);
}

// The measure sees the class: the web surface driven without the hold
// paints while its frame is in flight.
void negative_control_without_hold() {
    const HostSurface web = host_surfaces[0];
    SurfaceDriver driver(web, false);
    driver.turn();
    three_changes_in_flight(driver);
    expect(driver.paints_in_flight() >= 1U, "negative control",
           "without the hold the web surface paints while its frame is in flight");
}

} // namespace

int main() {
    try {
        negative_control_without_hold();
        for (std::size_t index = 0U; index < host_surfaces.size(); ++index) {
            one_paint_per_shown_frame(host_surfaces[index]);
            torn_down_surface_releases(host_surfaces[index]);
        }
    } catch (const std::exception& failure) {
        std::cerr << "present hold failure: " << failure.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "present hold tests passed\n";
    return EXIT_SUCCESS;
}
