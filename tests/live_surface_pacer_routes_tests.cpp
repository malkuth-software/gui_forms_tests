// A producer driven only by its surface's pacer, on every route a frame can
// take to the screen (owner, 2026-12-06: "that's how this is supposed to
// work. that it doesn't, is ceremony"). The class: a route on which a shown
// frame never reaches the pacer (LiveSurface::notify_presented), so the
// producer waits out the pacer's deadline at every frame, or a route that
// reads frames without taking them, so their predecessors stay granted and
// the producer is refused its buffers. A host-neutral harness paints the
// window into a SkiaRaster as the shared surface manager does
// (live_surface_frame_tests.cpp); the producer runs on the UI thread, its
// step posted to the window's dispatcher by its pacer (connect_ready), and
// starts a frame only when its pacer allows.
// The view registers its surface with the window
// (Window::queue_live_surface_presentation), as every view showing one does;
// without it no route learns of a new frame.
// - directly presented: the host takes each frame and reports it;
// - painted by its control: the host paints the placement's clip, so the
//   control's draw_live_surface draws the newest frame, and the window
//   reports it when the paint's receipt is presented;
// - painted after a direct present (a presenter has taken once, so frames
//   are no longer retired as they are replaced);
// - presented directly and painted in the same present: reported once;
// - at rest: an idle pacer publishes nothing however many presents pass,
//   and arm() starts it again.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/live_surface/frame/live_surface_frame.hpp"
#include "gui_forms/live_surface/pacer/live_surface_pacer.hpp"
#include "gui_forms/live_surface/surface/live_surface.hpp"
#include "gui_forms/live_surface/types/live_surface_types.hpp"
#include "gui_forms/live_surface/write_lease/live_surface_write_lease.hpp"
#include "gui_forms/presentation/presentation_types.hpp"
#include "gui_forms/scheduler/display_timing/display_timing.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"
#include "skia_raster.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_live_surface_pacer_routes_tests: " << message << '\n';
    std::exit(1);
}

// Draws its live surface over its client rectangle, as a game's view does.
class LiveView final : public Control {
public:
    LiveView(StableId id, std::shared_ptr<LiveSurface> surface) : Control(std::move(id)), surface_(std::move(surface)) {}
    void on_paint(Painter& painter, Rect) override { painter.draw_live_surface(surface_, client_rectangle()); }

private:
    std::shared_ptr<LiveSurface> surface_;
};

// A UI-thread producer scheduled by its pacer alone: its step is posted to
// the window's dispatcher by the pacer (connect_ready) after each frame shown
// and after arm(); it asks the pacer and draws a frame only when allowed. No
// timer, no paint or show event.
class PacedProducer final {
public:
    PacedProducer(Window& window, std::shared_ptr<LiveSurface> surface) : surface_(surface), pacer_(surface) {
        pacer_.connect_ready(window.dispatcher(), Step{this});
    }

    // One step: asks the pacer, and draws and publishes when it allows.
    void run() {
        ++steps;
        const LivePacingResult decision = pacer_.plan(FrameClock::now());
        if (decision.outcome != LivePacingOutcome::frame && decision.outcome != LivePacingOutcome::deadline) return;
        LiveSurfaceWriteLease write = (*surface_).try_acquire_write();
        if (!write) {
            ++refused;
            return;
        }
        const std::span<std::byte> pixels = gui_forms::unchecked_view(write.pixels());
        const std::byte shade = static_cast<std::byte>(published * 16U);
        for (std::size_t index = 0U; index + 3U < pixels.size(); index += 4U) {
            pixels[index] = shade;
            pixels[index + 1U] = shade;
            pixels[index + 2U] = shade;
            pixels[index + 3U] = std::byte{255};
        }
        require(write.publish() != 0U, "a frame published");
        ++published;
    }

    void rest() noexcept { pacer_.idle(); }
    // Input started motion: the pacer is armed, which posts the step.
    void wake() noexcept { pacer_.arm(); }

    int published{};
    int refused{};
    int steps{};

private:
    // The posted step.
    struct Step final {
        PacedProducer* producer;
        void operator()() const { (*producer).run(); }
    };

    std::shared_ptr<LiveSurface> surface_;
    LiveSurfacePacer pacer_;
};

enum class Route : std::uint8_t { direct, painted, both };

// One present tick of the shared surface manager at scale 1. Direct: take
// each presentation's frame, copy it into its clip and report it. Painted:
// paint each presentation's clip, so its control's paint draws the frame.
// Both: the two in one present (the frame is reported once).
class Host final {
public:
    Host(Window& window, Size size) : window_(window), size_(size) {
        require(raster_.resize(size, 1.0), "the raster is made");
    }

    void tick(Route route, bool everything) {
        std::vector<LiveSurfacePresentation> updates = window_.take_live_surface_presentations();
        DamageRegion damage = window_.take_damage();
        if (everything) damage.add(Rect{0.0, 0.0, size_.width, size_.height});
        DamageRegion screen = damage;
        std::vector<LiveSurfaceFrame> frames;
        for (const LiveSurfacePresentation& update : updates) {
            LiveSurfaceFrame taken{};
            if (route != Route::painted && update.surface) taken = (*update.surface).acquire_for_presentation(this);
            if (route != Route::direct) damage.add(update.clip);
            screen.add(update.clip);
            frames.push_back(std::move(taken));
        }
        raster_.begin_frame(screen);
        for (std::size_t index = 0U; index < updates.size(); ++index) {
            if (!frames[index]) continue;
            raster_.save();
            raster_.clip_rect(updates[index].clip);
            const bool drawn = raster_.draw_live_surface_frame(frames[index], updates[index].destination, 1.0);
            raster_.restore();
            if (drawn) window_.report_live_surface_shown(*updates[index].surface, frames[index].generation());
        }
        stxlib::Optional<PaintReceipt> receipt{};
        if (!damage.empty()) receipt = window_.paint(raster_, damage.rectangles());
        raster_.end_frame();
        if (receipt.present()) static_cast<void>(window_.notify_presented(*receipt.value()));
    }

private:
    Window& window_;
    Size size_{};
    render::SkiaRaster raster_{};
};

std::shared_ptr<LiveSurface> make_surface() {
    std::shared_ptr<LiveSurface> surface = LiveSurface::create(
        {.width = 32U, .height = 32U, .pixel_format = LiveSurfacePixelFormat::bgra32_premultiplied_srgb, .opaque = true});
    require(surface != nullptr, "a surface");
    return surface;
}

// A producer on one route publishes once per present, indefinitely, with no
// input and no repaint asked for, and is never refused a buffer.
void runs_on_route(Route route, bool taken_first, std::string_view name) {
    const std::shared_ptr<LiveSurface> surface = make_surface();
    const std::shared_ptr<LiveView> view = make_control<LiveView>(StableId("pacer-routes.view"), surface);
    Window window(view, {32.0, 32.0});
    window.perform_layout();
    // Registered for presentation, as a view that shows a live surface is
    // (Window::queue_live_surface_presentation): the window then offers each
    // new frame to the host, which presents it directly or paints its clip.
    require(window.queue_live_surface_presentation(view, surface), "the surface is registered with its window");
    Host host(window, {32.0, 32.0});
    PacedProducer producer(window, surface);
    producer.run();
    host.tick(taken_first ? Route::direct : route, true);
    constexpr int presents = 240;
    for (int present = 0; present < presents; ++present) {
        // The window's turn: the step the pacer posted for the last present.
        static_cast<void>(window.drain_posted_work());
        host.tick(route, false);
    }
    const LivePresentationRecord record = (*surface).presentation_record();
    if (producer.published != presents + 1 || producer.refused != 0 ||
        record.presented_generation != static_cast<std::uint64_t>(presents + 1)) {
        std::cerr << name << ": published " << producer.published << ", refused " << producer.refused
                  << ", presented generation " << record.presented_generation << '\n';
    }
    require(producer.published == presents + 1, "a paced producer publishes once per present on every route");
    require(producer.refused == 0, "and is never refused a buffer");
    require(record.presented_generation == static_cast<std::uint64_t>(presents + 1),
            "every frame shown reaches the pacer");
    require(record.presents == static_cast<std::uint64_t>(presents + 1), "once per present, by whichever route");
}

// A resting producer publishes nothing however many presents pass; input
// arms it and it runs again on the presents that follow.
void rests_and_arms() {
    const std::shared_ptr<LiveSurface> surface = make_surface();
    const std::shared_ptr<LiveView> view = make_control<LiveView>(StableId("pacer-routes.rest"), surface);
    Window window(view, {32.0, 32.0});
    window.perform_layout();
    // Registered for presentation, as a view that shows a live surface is
    // (Window::queue_live_surface_presentation): the window then offers each
    // new frame to the host, which presents it directly or paints its clip.
    require(window.queue_live_surface_presentation(view, surface), "the surface is registered with its window");
    Host host(window, {32.0, 32.0});
    PacedProducer producer(window, surface);
    producer.run();
    host.tick(Route::direct, true);
    producer.rest();
    const int before = producer.published;
    for (int present = 0; present < 60; ++present) {
        static_cast<void>(window.drain_posted_work());
        host.tick(Route::direct, false);
        host.tick(Route::painted, false);
    }
    require(producer.published == before, "a resting producer publishes nothing");
    const int steps_at_rest = producer.steps;
    for (int present = 0; present < 10; ++present) static_cast<void>(window.drain_posted_work());
    require(producer.steps == steps_at_rest, "and, with nothing shown, is not woken");
    producer.wake();
    static_cast<void>(window.drain_posted_work());
    require(producer.published == before + 1, "input arms it and it draws at the next turn");
    for (int present = 0; present < 30; ++present) {
        host.tick(Route::direct, false);
        static_cast<void>(window.drain_posted_work());
    }
    require(producer.published == before + 31, "and it runs once per present after");
}

} // namespace

int main() {
    runs_on_route(Route::direct, false, "directly presented");
    runs_on_route(Route::painted, false, "painted by its control");
    runs_on_route(Route::painted, true, "painted after a direct present");
    runs_on_route(Route::both, false, "presented directly and painted in one present");
    rests_and_arms();
    std::cout << "gui_forms_live_surface_pacer_routes_tests: all tests passed\n";
    return 0;
}
