// The control point's live-surface rules (gui_forms main fb6cda57f;
// ~/Developer/work/refactor/LIVE_SURFACE_CONTROL_POINT.md), checked on the
// batch path where a live surface is an ordinary item. Each case is one rule:
// - rule 1 (the copy's region): an overlay-plane control over a registered,
//   promised-opaque surface is left out of the copy;
// - rule 4 (overlay damage): a new frame damages the overlay's share and the
//   window paints it in the same tick, the overlay over the new frame;
// - the control plane: a control painted after the surface is left out of
//   the copy and painted over the new frame like an overlay (the copy used
//   to overwrite it: live_surface_frame_tests' scenario); one painted
//   before it lies beneath and is copied over with no window paint;
// - rule 2 (cadence): an unchanged generation at an unchanged placement
//   gives no presentation and paints nothing.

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
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_live_surface_control_point_tests: " << message << '\n';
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


std::uint64_t paints(const Window& window) { return window.metrics_snapshot().paint_passes; }

struct Scene final {
    std::shared_ptr<LiveSurface> surface;
    std::shared_ptr<Solid> root;
    std::shared_ptr<LiveView> view;
    std::shared_ptr<Solid> chip;
};

// `chip_above`: the chip is added after the view, so it paints over it;
// else before, beneath it.
Scene scene(std::string_view name, PaintPlane chip_plane, bool chip_above = true) {
    Scene made{};
    made.surface = make_surface();
    made.root = make_control<Solid>(StableId(std::string(name) + ".root"), Color::rgba(255, 255, 255));
    made.view = make_control<LiveView>(StableId(std::string(name) + ".view"), made.surface);
    made.chip = make_control<Solid>(StableId(std::string(name) + ".chip"), Color::rgba(255, 0, 0));
    (*made.view).set_requested_bounds(Rect{0.0, 0.0, 32.0, 32.0});
    (*made.chip).set_requested_bounds(Rect{8.0, 8.0, 8.0, 8.0});
    (*made.chip).set_paint_plane(chip_plane);
    if (!chip_above) (*made.root).add_child(made.chip);
    (*made.root).add_child(made.view);
    if (chip_above) (*made.root).add_child(made.chip);
    return made;
}

const Pixel red{255U, 0U, 0U, 255U};
const Pixel green{0U, 255U, 0U, 255U};

// Rules 1 and 4: the overlay is left out of the copy, damaged by the new
// frame and painted over it in the same tick.
void overlay_plane_control_is_kept() {
    const Scene made = scene("overlay", PaintPlane::overlay);
    Window window(made.root, Size{32.0, 32.0});
    window.perform_layout();
    require(window.queue_live_surface_presentation(made.view, made.surface), "the surface is registered");
    Host host(window, Size{32.0, 32.0});
    host.tick(true);
    require(pixel(host.raster(), 10U, 10U) == red, "rule 1: the overlay chip is drawn over the first frame");
    const std::uint64_t before = paints(window);
    publish(*made.surface, 0U, 255U, 0U);
    host.tick(false);
    require(pixel(host.raster(), 2U, 2U) == green, "rule 1: the new frame is copied beside the overlay");
    require(pixel(host.raster(), 20U, 20U) == green, "rule 1: and below and right of it");
    require(pixel(host.raster(), 10U, 10U) == red, "rule 4: the overlay is painted over the new frame");
    require(pixel(host.raster(), 15U, 15U) == red, "rule 4: to its last pixel");
    require(paints(window) == before + 1U, "rule 4: the overlay's share is painted in the same tick");
}

// The control plane: a control painted after the surface is drawn above it
// as an overlay is, so the copy leaves it out and the new frame's share
// beneath it is painted, the chip over the frame (live_surface_frame_tests'
// scenario: the copy used to overwrite it).
void control_plane_control_above_is_kept() {
    const Scene made = scene("control", PaintPlane::control);
    Window window(made.root, Size{32.0, 32.0});
    window.perform_layout();
    require(window.queue_live_surface_presentation(made.view, made.surface), "the surface is registered");
    Host host(window, Size{32.0, 32.0});
    host.tick(true);
    require(pixel(host.raster(), 10U, 10U) == red, "the control-plane chip is drawn over the first frame");
    const std::uint64_t before = paints(window);
    publish(*made.surface, 0U, 255U, 0U);
    host.tick(false);
    require(pixel(host.raster(), 2U, 2U) == green, "the new frame is copied beside the chip");
    require(pixel(host.raster(), 20U, 20U) == green, "and below and right of it");
    require(pixel(host.raster(), 10U, 10U) == red, "the chip keeps its pixels over the new frame");
    require(pixel(host.raster(), 15U, 15U) == red, "to its last pixel");
    require(paints(window) == before + 1U, "the chip's share is painted in the same tick");
}

// A control painted before the surface lies beneath it: the copy covers it
// and nothing repaints it.
void control_plane_control_beneath_is_copied_over() {
    const Scene made = scene("beneath", PaintPlane::control, false);
    Window window(made.root, Size{32.0, 32.0});
    window.perform_layout();
    require(window.queue_live_surface_presentation(made.view, made.surface), "the surface is registered");
    Host host(window, Size{32.0, 32.0});
    host.tick(true);
    require(pixel(host.raster(), 10U, 10U) != red, "the surface hides the chip beneath it");
    const std::uint64_t before = paints(window);
    publish(*made.surface, 0U, 255U, 0U);
    host.tick(false);
    require(pixel(host.raster(), 10U, 10U) == green, "the new frame is copied over the chip beneath");
    require(paints(window) == before, "and the window paints nothing for it");
}

// Rule 2: an unchanged generation at an unchanged placement is not
// presented again.
void unchanged_generation_is_not_presented() {
    const Scene made = scene("cadence", PaintPlane::overlay);
    Window window(made.root, Size{32.0, 32.0});
    window.perform_layout();
    require(window.queue_live_surface_presentation(made.view, made.surface), "the surface is registered");
    Host host(window, Size{32.0, 32.0});
    host.tick(true);
    require(window.take_live_surface_presentations().empty(), "rule 2: nothing new, nothing presented");
    require(window.take_damage().empty(), "rule 2: and no damage");
}

} // namespace

int main() {
    overlay_plane_control_is_kept();
    control_plane_control_above_is_kept();
    control_plane_control_beneath_is_copied_over();
    unchanged_generation_is_not_presented();
    std::cout << "gui_forms_live_surface_control_point_tests: pass\n";
    return 0;
}
