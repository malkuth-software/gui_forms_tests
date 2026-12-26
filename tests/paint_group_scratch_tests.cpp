// The paint groups' isolation surfaces (src/render/skia/raster/skia_raster.cpp,
// SkiaRaster::begin_group and end_frame). The class these tests hunt: a
// scratch buffer sized by the largest thing it ever held rather than by what
// the frame needs, which pins that memory for the raster's life (on the web,
// for the page's life: linear memory never shrinks).
//   1. A window-sized group's surface is let go once frames no longer need
//      it: after a frame whose only group is small, the raster holds at most
//      twice that group's area, and after a frame with no group, nothing.
//      Negative control: right after the frame that drew the window-sized
//      group, the measure sees a surface at least that large.
//   2. The pixels do not depend on the surface's size or age: a frame drawn
//      over the damage on a raster whose surfaces were trimmed equals the same
//      frame drawn whole on a fresh raster, where the small group reuses the
//      window-sized group's surface within one frame. Negative control: the
//      same frame without its small group differs, so the comparison sees a
//      group's pixels.

#include "skia_raster.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>

namespace {

using gui_forms::Color;
using gui_forms::DamageRegion;
using gui_forms::PaintGroup;
using gui_forms::Rect;
using gui_forms::render::SkiaRaster;

constexpr double width = 400.0;
constexpr double height = 300.0;
constexpr Rect small{40.0, 60.0, 24.0, 18.0};

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << "gui_forms_paint_group_scratch_tests: " << message << '\n';
    std::exit(1);
}

PaintGroup group_of(Rect bounds, double opacity) {
    PaintGroup group{};
    group.bounds = bounds;
    group.opacity = opacity;
    return group;
}

// The scene: a ground, a window-sized group at half opacity, and, when
// asked, a small group at a quarter over it. Drawn under the frame's damage.
void draw_scene(SkiaRaster& raster, const DamageRegion& damage, bool with_small) {
    raster.begin_frame(damage);
    raster.fill_rect({0.0, 0.0, width, height}, Color::rgba(250, 248, 240));
    raster.begin_group(group_of({0.0, 0.0, width, height}, 0.5));
    raster.fill_rect({10.0, 10.0, width - 20.0, height - 20.0}, Color::rgba(30, 90, 200));
    raster.end_group();
    if (with_small) {
        raster.begin_group(group_of(small, 0.25));
        raster.fill_rect(small, Color::rgba(220, 40, 20));
        raster.end_group();
    }
    raster.end_frame();
}

DamageRegion damage_of(Rect rect) {
    DamageRegion damage;
    damage.add(rect);
    return damage;
}

bool same_pixels(const SkiaRaster& a, const SkiaRaster& b) {
    const bool same = a.byte_size() == b.byte_size() && a.byte_size() > 0U &&
                      std::memcmp(a.pixels(), b.pixels(), a.byte_size()) == 0;
    return same;
}

void trimmed_after_the_frame() {
    SkiaRaster raster;
    require(raster.resize({width, height}, 1.0), "the raster is made");
    const std::uint64_t window_bytes = static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height) * 4U;
    draw_scene(raster, damage_of({0.0, 0.0, width, height}), false);
    // Control: the measure sees the window-sized group's surface.
    require(raster.group_surface_bytes() >= window_bytes, "a window-sized group's surface is seen after its frame");
    // A frame over a small damage: the window-sized group covers only the
    // damage, and the small group its bounds within it.
    draw_scene(raster, damage_of(small), true);
    const std::uint64_t small_bytes = static_cast<std::uint64_t>(small.width) * static_cast<std::uint64_t>(small.height) * 4U;
    require(raster.group_surface_bytes() > 0U, "a frame's groups keep their surfaces for the next");
    require(raster.group_surface_bytes() <= 2U * 2U * small_bytes,
            "after a frame of small groups the surfaces are the size of those groups");
    raster.begin_frame(damage_of(small));
    raster.fill_rect(small, Color::rgba(250, 248, 240));
    raster.end_frame();
    require(raster.group_surface_bytes() == 0U, "a frame with no group lets every surface go");
}

void pixels_do_not_depend_on_the_surface() {
    // Trimmed: drawn whole, then again over the small damage, where the
    // surfaces made are the damage's size.
    SkiaRaster trimmed;
    require(trimmed.resize({width, height}, 1.0), "the trimmed raster is made");
    draw_scene(trimmed, damage_of({0.0, 0.0, width, height}), true);
    draw_scene(trimmed, damage_of(small), true);
    // Fresh: drawn whole once, the small group reusing the window-sized
    // group's surface within the frame.
    SkiaRaster fresh;
    require(fresh.resize({width, height}, 1.0), "the fresh raster is made");
    draw_scene(fresh, damage_of({0.0, 0.0, width, height}), true);
    require(same_pixels(trimmed, fresh), "a trimmed surface and a reused one give the same pixels");
    // Control: without the small group the frame differs.
    SkiaRaster without;
    require(without.resize({width, height}, 1.0), "the control raster is made");
    draw_scene(without, damage_of({0.0, 0.0, width, height}), false);
    require(!same_pixels(without, fresh), "the comparison sees the small group's pixels");
}

} // namespace

int main() {
    trimmed_after_the_frame();
    pixels_do_not_depend_on_the_surface();
    std::cout << "gui_forms_paint_group_scratch_tests: passed\n";
    return 0;
}
