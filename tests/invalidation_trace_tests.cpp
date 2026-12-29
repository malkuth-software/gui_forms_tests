// The invalidation trace (GUI_FORMS_DIAGNOSTICS=invalidation; docs/user/
// debugging.md): every kind of mark the invalidation overlay draws writes
// its line, with the kind, the control, the rectangle and the marking site,
// readable from the window (SurfaceRoot::invalidation_trace) as MCP's
// inspect "invalidation" section reads it. Each case makes one kind and
// finds its line:
// - control: a control's paint invalidated;
// - layout: a control moved by a layout pass;
// - expose: an area painted that no mark asked for;
// - scroll copy: a declared pan of opaque content;
// - live surface and external: a producer's frame and a compatibility
//   endpoint's frame presented.
// The switch is read once per run: ctest sets it in the test's environment
// (cmake/sections/main.cmake). A high-integrity build reads no environment
// and never traces.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/live_surface/frame/live_surface_frame.hpp"
#include "gui_forms/live_surface/surface/live_surface.hpp"
#include "gui_forms/live_surface/types/live_surface_types.hpp"
#include "gui_forms/live_surface/write_lease/live_surface_write_lease.hpp"
#include "gui_forms/presentation/presentation_types.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"
#include "skia_raster.hpp"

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
    std::cerr << "gui_forms_invalidation_trace_tests: " << message << '\n';
    std::exit(1);
}

class Opaque final : public Control {
public:
    Opaque(StableId id, Color colour) : Control(std::move(id)), colour_(colour) {}
    void on_paint(Painter& painter, Rect) override {
        painter.fill_rect(client_rectangle(), colour_);
        report_opaque_cover(painter, client_rectangle());
    }

private:
    Color colour_{};
};

class LiveView final : public Control {
public:
    LiveView(StableId id, std::shared_ptr<LiveSurface> surface) : Control(std::move(id)), surface_(std::move(surface)) {}
    void on_paint(Painter& painter, Rect) override { painter.draw_live_surface(surface_, client_rectangle()); }

private:
    std::shared_ptr<LiveSurface> surface_;
};

std::shared_ptr<LiveSurface> make_surface(LiveSurfaceOrigin origin) {
    std::shared_ptr<LiveSurface> surface = LiveSurface::create({.width = 16U,
                                                                .height = 16U,
                                                                .pixel_format = LiveSurfacePixelFormat::bgra32_premultiplied_srgb,
                                                                .opaque = true,
                                                                .origin = origin});
    require(surface != nullptr, "a surface");
    return surface;
}

void publish(LiveSurface& surface) {
    LiveSurfaceWriteLease write = surface.try_acquire_write();
    require(static_cast<bool>(write), "a write lease");
    const std::span<std::byte> pixels = gui_forms::unchecked_view(write.pixels());
    for (std::byte& value : pixels) value = std::byte{255};
    require(write.publish() != 0U, "a frame published");
}

// Paints `area` of `window` into `raster` (begin, paint, end).
void paint(render::SkiaRaster& raster, Window& window, Rect area) {
    DamageRegion damage;
    damage.add(area);
    raster.begin_frame(damage);
    require(window.paint(raster, damage.rectangles()).present(), "the window paints");
    raster.end_frame();
}

// Whether a trace line of `window` names `kind` (and `control`, when given).
bool traced(const Window& window, std::string_view kind, std::string_view control) {
    const std::string kind_field = "kind=" + std::string(kind) + " ";
    const std::string control_field = "control=" + std::string(control) + " ";
    for (const std::string& line : window.invalidation_trace()) {
        if (line.find(kind_field) == std::string::npos) continue;
        if (!control.empty() && line.find(control_field) == std::string::npos) continue;
        require(line.find(" frame=") != std::string::npos && line.find(" rect=") != std::string::npos &&
                    line.find(" site=") != std::string::npos,
                "a trace line names the frame, the rectangle and the site");
        return true;
    }
    return false;
}

void every_kind_is_traced() {
    require(SurfaceRoot::invalidation_traced(), "the trace is on");
    const std::shared_ptr<Opaque> root = make_control<Opaque>(StableId("trace.root"), Color::rgba(250, 250, 250));
    const std::shared_ptr<Opaque> panel = make_control<Opaque>(StableId("trace.panel"), Color::rgba(30, 60, 90));
    const std::shared_ptr<LiveSurface> produced = make_surface(LiveSurfaceOrigin::producer);
    const std::shared_ptr<LiveSurface> external = make_surface(LiveSurfaceOrigin::compatibility_paint);
    const std::shared_ptr<LiveView> live = make_control<LiveView>(StableId("trace.live"), produced);
    const std::shared_ptr<LiveView> endpoint = make_control<LiveView>(StableId("trace.external"), external);
    (*panel).set_requested_bounds(Rect{0.0, 0.0, 32.0, 32.0});
    (*live).set_requested_bounds(Rect{40.0, 0.0, 16.0, 16.0});
    (*endpoint).set_requested_bounds(Rect{40.0, 20.0, 16.0, 16.0});
    (*root).add_child(panel);
    (*root).add_child(live);
    (*root).add_child(endpoint);
    Window window(root, Size{64.0, 64.0});
    window.set_scroll_copies_supported(true);
    window.perform_layout();
    render::SkiaRaster raster;
    require(raster.resize(Size{64.0, 64.0}, 1.0), "the raster is made");
    static_cast<void>(window.take_damage());
    paint(raster, window, Rect{0.0, 0.0, 64.0, 64.0});

    (*panel).invalidate(Dirty::paint);
    static_cast<void>(window.take_damage());
    require(traced(window, "control", "trace.panel"), "a control's paint mark is traced");

    (*panel).set_requested_bounds(Rect{2.0, 0.0, 30.0, 32.0});
    window.perform_layout();
    static_cast<void>(window.take_damage());
    require(traced(window, "layout", "trace.panel"), "a layout move is traced");
    paint(raster, window, Rect{0.0, 0.0, 64.0, 64.0});

    static_cast<void>(window.take_damage());
    paint(raster, window, Rect{0.0, 48.0, 8.0, 8.0});
    require(traced(window, "expose", ""), "an area painted that no mark asked for is traced");

    static_cast<void>((*panel).scroll_content(Rect{0.0, 0.0, 30.0, 32.0}, Point{0.0, 4.0}));
    static_cast<void>(window.take_damage());
    require(traced(window, "scroll copy", "trace.panel"), "a scroll copy is traced");

    require(window.queue_live_surface_presentation(live, produced), "the producer is registered");
    require(window.queue_live_surface_presentation(endpoint, external), "the endpoint is registered");
    publish(*produced);
    publish(*external);
    const std::vector<LiveSurfacePresentation> updates = window.take_live_surface_presentations(true);
    require(updates.size() >= 2U, "both surfaces are presented");
    for (const LiveSurfacePresentation& update : updates) window.note_live_surface_presented(update, update.clip);
    require(traced(window, "live surface", "trace.live"), "a live frame presented is traced");
    require(traced(window, "external", "trace.external"), "an external frame presented is traced");
}

} // namespace

int main() {
#if defined(GUI_FORMS_HIGH_INTEGRITY)
    std::cout << "gui_forms_invalidation_trace_tests: no trace in a high-integrity build\n";
    return 0;
#else
    every_kind_is_traced();
    std::cout << "gui_forms_invalidation_trace_tests: pass\n";
    return 0;
#endif
}
