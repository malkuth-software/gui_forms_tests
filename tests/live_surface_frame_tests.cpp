// Live surfaces across a new frame (owner, 2026-12-03: "add tests for both
// bugs"; fixed by the coordinator's ruling of 2026-12-04: the per-tick copy
// writes only what nothing drawn above the surface covers, and those
// rectangles are damaged and composited again from their kept items in the
// same tick). Each case paints a window into a SkiaRaster
// the way the shared surface manager does (src/host/surface/manager/
// surface_manager.cpp: gather_live_frames, compose_live_frames, then the
// window's paint of its damage), in a host-neutral harness: no native host
// runs, so the macOS, Windows and X11 presenters' own copies to the screen
// are not covered, only the compose order the shared manager gives them all.
// - live_surface_control_plane_overlap: a control-plane control over a
//   registered, promised-opaque live surface keeps its pixels on top after
//   the producer publishes a new frame and the host copies the frame's rows.
// - live_surface_under_content_effect: a live surface under an ancestor with
//   a content effect (an inverting colour filter) shows the effect applied
//   after a new frame and the host's copy, not the raw frame.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/live_surface/frame/live_surface_frame.hpp"
#include "gui_forms/live_surface/surface/live_surface.hpp"
#include "gui_forms/live_surface/types/live_surface_types.hpp"
#include "gui_forms/live_surface/write_lease/live_surface_write_lease.hpp"
#include "gui_forms/presentation/presentation_types.hpp"
#include "gui_forms/surface_material/colour_matrix/colour_matrix.hpp"
#include "gui_forms/surface_material/paint_group_effect/paint_group_effect.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"
#include "skia_raster.hpp"

#include <array>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_live_surface_frame_tests: " << message << '\n';
    std::exit(1);
}

using Pixel = std::array<unsigned, 4>;

// Publishes a frame of one opaque colour (red, green, blue) into `surface`.
void publish(LiveSurface& surface, unsigned red, unsigned green, unsigned blue) {
    LiveSurfaceWriteLease write = surface.try_acquire_write();
    require(static_cast<bool>(write), "a write lease");
    const std::span<std::byte> pixels = write.pixels();
    for (std::size_t index = 0U; index + 3U < pixels.size(); index += 4U) {
        pixels[index] = static_cast<std::byte>(blue);
        pixels[index + 1U] = static_cast<std::byte>(green);
        pixels[index + 2U] = static_cast<std::byte>(red);
        pixels[index + 3U] = std::byte{255};
    }
    require(write.publish() != 0U, "a frame published");
}

std::shared_ptr<LiveSurface> make_surface() {
    std::shared_ptr<LiveSurface> surface = LiveSurface::create(
        {.width = 32U, .height = 32U, .pixel_format = LiveSurfacePixelFormat::bgra32_premultiplied_srgb, .opaque = true});
    require(surface != nullptr, "a surface");
    publish(*surface, 0U, 0U, 255U);
    return surface;
}

// The raster's pixel at (x, y) as red, green, blue, alpha.
Pixel pixel(const render::SkiaRaster& raster, std::size_t x, std::size_t y) {
    const std::byte* const bytes = static_cast<const std::byte*>(raster.pixels());
    require(bytes != nullptr, "the raster is readable");
    const std::size_t at = y * raster.row_bytes() + x * 4U;
    const Pixel result{std::to_integer<unsigned>(bytes[at + 2U]), std::to_integer<unsigned>(bytes[at + 1U]),
                       std::to_integer<unsigned>(bytes[at]), std::to_integer<unsigned>(bytes[at + 3U])};
    return result;
}

class Solid final : public Control {
public:
    Solid(StableId id, Color colour) : Control(std::move(id)), colour_(colour) {}
    void on_paint(Painter& painter, Rect) override { painter.fill_rect(client_rectangle(), colour_); }

private:
    Color colour_{};
};

// Draws its live surface over its client rectangle, as an application's
// view of a producer does.
class LiveView final : public Control {
public:
    LiveView(StableId id, std::shared_ptr<LiveSurface> surface) : Control(std::move(id)), surface_(std::move(surface)) {}
    void on_paint(Painter& painter, Rect) override { painter.draw_live_surface(surface_, client_rectangle()); }

private:
    std::shared_ptr<LiveSurface> surface_;
};

// One present tick of the shared surface manager, at scale 1: take the
// window's live presentations and acquire their frames, begin the frame,
// copy each opaque frame's rows into its clip, paint the window's damage
// over it, end the frame and report the receipt.
class Host final {
public:
    Host(Window& window, Size size) : window_(window), size_(size) {
        require(raster_.resize(size, 1.0), "the raster is made");
    }

    void tick(bool everything) {
        std::vector<LiveSurfacePresentation> updates = window_.take_live_surface_presentations();
        std::vector<LiveSurfaceFrame> frames;
        DamageRegion damage = window_.take_damage();
        if (everything) damage.add(Rect{0.0, 0.0, size_.width, size_.height});
        DamageRegion screen = damage;
        std::vector<Rect> regions;
        for (std::size_t index = 0U; index < updates.size(); ++index) {
            LiveSurfaceFrame taken{};
            if (updates[index].surface) taken = (*updates[index].surface).acquire_for_presentation(this);
            const Rect region = taken ? updates[index].clip : Rect{};
            if (!region.empty()) {
                if (taken.opaque()) {
                    regions.push_back(region);
                } else {
                    damage.add(region);
                    regions.push_back(Rect{});
                }
                screen.add(region);
            } else {
                regions.push_back(Rect{});
            }
            frames.push_back(std::move(taken));
        }
        raster_.begin_frame(screen);
        for (std::size_t index = 0U; index < regions.size(); ++index) {
            if (regions[index].empty()) continue;
            raster_.save();
            raster_.clip_rect(regions[index]);
            const bool drawn = raster_.draw_live_surface_frame(frames[index], updates[index].destination, 1.0);
            raster_.restore();
            if (drawn) window_.note_live_surface_presented(updates[index], regions[index]);
            else damage.add(regions[index]);
        }
        stxlib::Optional<PaintReceipt> receipt{};
        if (!damage.empty()) receipt = window_.paint(raster_, damage.rectangles());
        raster_.end_frame();
        if (receipt.present()) static_cast<void>(window_.notify_presented(*receipt.value()));
    }

    [[nodiscard]] const render::SkiaRaster& raster() const noexcept { return raster_; }

private:
    Window& window_;
    Size size_{};
    render::SkiaRaster raster_{};
};

void live_surface_control_plane_overlap() {
    const std::shared_ptr<LiveSurface> surface = make_surface();
    const std::shared_ptr<Solid> root = make_control<Solid>(StableId("overlap.root"), Color::rgba(255, 255, 255));
    const std::shared_ptr<LiveView> view = make_control<LiveView>(StableId("overlap.view"), surface);
    const std::shared_ptr<Solid> chip = make_control<Solid>(StableId("overlap.chip"), Color::rgba(255, 0, 0));
    (*view).set_requested_bounds(Rect{0.0, 0.0, 32.0, 32.0});
    // A control-plane control (the default plane) over the surface.
    (*chip).set_requested_bounds(Rect{8.0, 8.0, 8.0, 8.0});
    (*root).add_child(view);
    (*root).add_child(chip);
    Window window(root, Size{32.0, 32.0});
    window.perform_layout();
    require(window.queue_live_surface_presentation(view, surface), "the surface is registered");
    Host host(window, Size{32.0, 32.0});
    host.tick(true);
    const Pixel red{255U, 0U, 0U, 255U};
    const Pixel blue{0U, 0U, 255U, 255U};
    const Pixel green{0U, 255U, 0U, 255U};
    require(pixel(host.raster(), 10U, 10U) == red, "the chip is drawn over the first frame");
    require(pixel(host.raster(), 2U, 2U) == blue, "the first frame is shown beside it");
    publish(*surface, 0U, 255U, 0U);
    host.tick(false);
    require(pixel(host.raster(), 2U, 2U) == green, "the new frame is copied");
    require(pixel(host.raster(), 10U, 10U) == red, "the chip keeps its pixels over the new frame");
    require(pixel(host.raster(), 15U, 15U) == red, "to its last pixel");
}

void live_surface_under_content_effect() {
    const std::shared_ptr<LiveSurface> surface = make_surface();
    const std::shared_ptr<Solid> root = make_control<Solid>(StableId("effect.root"), Color::rgba(255, 255, 255));
    const std::shared_ptr<Solid> panel = make_control<Solid>(StableId("effect.panel"), Color::rgba(0, 0, 0));
    const std::shared_ptr<LiveView> view = make_control<LiveView>(StableId("effect.view"), surface);
    (*panel).set_requested_bounds(Rect{0.0, 0.0, 32.0, 32.0});
    (*view).set_requested_bounds(Rect{0.0, 0.0, 32.0, 32.0});
    PaintGroupEffect effect{};
    effect.colour_filter = MaterialColourFilter(MaterialColourMatrix::invert(1.0));
    (*panel).set_content_effect(std::make_shared<const PaintGroupEffect>(effect));
    (*panel).add_child(view);
    (*root).add_child(panel);
    Window window(root, Size{32.0, 32.0});
    window.perform_layout();
    require(window.queue_live_surface_presentation(view, surface), "the surface is registered");
    Host host(window, Size{32.0, 32.0});
    host.tick(true);
    publish(*surface, 0U, 255U, 0U);
    host.tick(false);
    const Pixel raw{0U, 255U, 0U, 255U};
    const Pixel shown = pixel(host.raster(), 16U, 16U);
    require(shown != raw, "the new frame is not shown raw under the effect");
    require(shown[0] >= 250U && shown[1] <= 5U && shown[2] >= 250U, "the effect is applied to the new frame");
}

} // namespace

int main() {
    live_surface_control_plane_overlap();
    live_surface_under_content_effect();
    return 0;
}
