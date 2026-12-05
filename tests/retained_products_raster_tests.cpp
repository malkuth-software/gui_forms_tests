// K-2: a retained command's costly product (a gradient's shader, an inset
// shadow's blurred mask, a turned run's coverage, a part raster's resampled
// image, a material's bake) is made by the preparing painter before the
// draw and kept in the command's cache; the draw only reads it. Each scene
// here is drawn twice into two rasters, once with its product prepared and
// once without (the draw then makes what it needs and keeps nothing), at
// device scales 1, 1.5, 2 and 3 and at two subpixel phases of the control's
// origin, and every byte of the two must agree. A prepared draw must also
// find its product (SkiaRaster::retained_memo_misses unchanged).
#include "gui_forms/engine/part_raster/part_raster.hpp"
#include "gui_forms/surface_material/types/surface_material_types.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "skia_raster.hpp"
#include "support/test_paths.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <span>
#include <vector>

namespace {
using namespace gui_forms;

void require(const bool condition, const char* message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}

// One retained call, made on the painter given with the cache given.
using RetainedCall = void (*)(Painter& painter, const std::shared_ptr<RetainedDrawCache>& cache);

// Where a scene is drawn: the frame's device scale, the control's origin
// (its fraction sets the subpixel phase) and the control's own frame scale
// (other than 1, it is drawn inside a transform group, as the window draws
// a control under a scale frame).
struct Placement final {
    double scale{1.0};
    Point origin{};
    double frame_scale{1.0};
};

constexpr Size scene_size{200.0, 120.0};

void place(Painter& painter, const Placement& placement) {
    if (placement.frame_scale == 1.0) {
        painter.save();
        painter.translate(placement.origin);
        return;
    }
    PaintTransformGroup scaled{};
    scaled.bounds = Rect{-1000.0, -1000.0, 4000.0, 4000.0};
    scaled.transform = PaintTransform{placement.frame_scale, 0.0, 0.0, placement.frame_scale, placement.origin.x,
                                      placement.origin.y};
    painter.begin_transform(scaled);
}

void unplace(Painter& painter, const Placement& placement) {
    if (placement.frame_scale == 1.0) {
        painter.restore();
        return;
    }
    painter.end_transform();
}

// Varied opaque and translucent destination pixels beneath the scene.
void paint_background(render::SkiaRaster& raster) {
    raster.fill_rect({0.0, 0.0, scene_size.width, scene_size.height}, Color::rgba(236, 240, 228, 255));
    for (int stripe = 0; stripe < 12; ++stripe) {
        const double x = static_cast<double>(stripe) * scene_size.width / 12.0;
        const std::uint8_t level = static_cast<std::uint8_t>(30 + stripe * 18);
        raster.fill_rect({x, 0.0, scene_size.width / 24.0, scene_size.height},
                         Color::rgba(level, 90, static_cast<std::uint8_t>(200 - level / 2), 160));
    }
}

void make_raster(render::SkiaRaster& raster, const double scale) {
    require(raster.resize(scene_size, scale), "raster allocated");
    require(raster.register_typeface_file(FontRole::control, 400, false, GUI_FORMS_TEST_CONTROL_FONT),
            "control font registered");
}

[[nodiscard]] std::vector<std::byte> draw_scene(render::SkiaRaster& raster, const Placement& placement,
                                                const RetainedCall call,
                                                const std::shared_ptr<RetainedDrawCache>& cache) {
    DamageRegion damage{};
    damage.add({0.0, 0.0, scene_size.width, scene_size.height});
    raster.begin_frame(damage);
    paint_background(raster);
    place(raster, placement);
    call(raster, cache);
    unplace(raster, placement);
    raster.end_frame();
    const std::byte* const bytes = static_cast<const std::byte*>(raster.pixels());
    require(bytes != nullptr, "raster readable");
    const std::size_t length = raster.row_bytes() * static_cast<std::size_t>(raster.pixel_height());
    return std::vector<std::byte>(bytes, bytes + length);
}

constexpr std::array<double, 4> device_scales{1.0, 1.5, 2.0, 3.0};
constexpr std::array<Point, 2> origins{Point{0.0, 0.0}, Point{0.37, 0.61}};

// Draws `call` with and without its product at every scale and phase, for
// each frame scale, and compares every byte. `kept`: the preparer keeps a
// product for it (false for a call that is to draw as today, unprepared).
void compare_kept(const char* name, const RetainedCall call, const bool kept,
                  const std::span<const double> frame_scales) {
    for (const double scale : device_scales) {
        for (const Point origin : origins) {
            for (const double frame_scale : frame_scales) {
                const Placement placement{scale, origin, frame_scale};
                render::SkiaRaster unkept{};
                make_raster(unkept, scale);
                const std::vector<std::byte> direct =
                    draw_scene(unkept, placement, call, std::make_shared<RetainedDrawCache>());
                render::SkiaRaster prepared{};
                make_raster(prepared, scale);
                const std::shared_ptr<RetainedDrawCache> cache = std::make_shared<RetainedDrawCache>();
                Painter& preparer = prepared.retained_preparer(scale);
                place(preparer, placement);
                call(preparer, cache);
                unplace(preparer, placement);
                if (kept && !(*cache).memo) {
                    std::cerr << name << ": no product at scale " << scale << ", frame scale " << frame_scale << '\n';
                    std::exit(1);
                }
                const std::uint64_t misses = prepared.retained_memo_misses();
                const std::vector<std::byte> drawn = draw_scene(prepared, placement, call, cache);
                if (drawn != direct) {
                    std::cerr << name << ": bytes differ at scale " << scale << ", origin (" << origin.x << ", "
                              << origin.y << "), frame scale " << frame_scale << '\n';
                    std::exit(1);
                }
                if (kept && prepared.retained_memo_misses() != misses) {
                    std::cerr << name << ": the prepared draw missed its product at scale " << scale << '\n';
                    std::exit(1);
                }
            }
        }
    }
}

constexpr std::array<double, 1> unit_frame{1.0};

// Item 1: gradient fills.
constexpr std::array<GradientStop, 3> warm_stops{GradientStop{0.0, Color::rgba(250, 80, 20, 255)},
                                                 GradientStop{0.45, Color::rgba(40, 200, 120, 180)},
                                                 GradientStop{1.0, Color::rgba(20, 30, 240, 255)}};

void linear_padded(Painter& painter, const std::shared_ptr<RetainedDrawCache>& cache) {
    painter.fill_retained_linear_gradient({10.3, 8.6, 150.25, 60.5}, {12.0, 10.0}, {140.0, 52.0}, warm_stops,
                                          GradientSpreadMode::pad, cache);
}

void linear_reflected(Painter& painter, const std::shared_ptr<RetainedDrawCache>& cache) {
    painter.fill_retained_linear_gradient({5.0, 70.4, 180.0, 40.0}, {30.0, 0.0}, {62.5, 0.0}, warm_stops,
                                          GradientSpreadMode::reflect, cache);
}

void radial_padded(Painter& painter, const std::shared_ptr<RetainedDrawCache>& cache) {
    painter.fill_retained_radial_gradient({20.5, 10.25, 120.0, 90.0}, {80.0, 55.0}, {50.0, 30.0}, warm_stops,
                                          GradientSpreadMode::pad, cache);
}

void radial_repeated(Painter& painter, const std::shared_ptr<RetainedDrawCache>& cache) {
    painter.fill_retained_radial_gradient({0.0, 0.0, 200.0, 120.0}, {100.3, 60.7}, {17.0, 11.0}, warm_stops,
                                          GradientSpreadMode::repeat, cache);
}

void gradients_keep_their_shaders() {
    compare_kept("linear padded gradient", linear_padded, true, unit_frame);
    compare_kept("linear reflected gradient", linear_reflected, true, unit_frame);
    compare_kept("radial padded gradient", radial_padded, true, unit_frame);
    compare_kept("radial repeated gradient", radial_repeated, true, unit_frame);
}

// Item 2: inset shadows. A rounded hole keeps its blurred coverage; a square
// hole (Skia's own nine patch), an unblurred one and one whose blur margin
// passes 128 pixels draw as today.
void inset_rounded(Painter& painter, const std::shared_ptr<RetainedDrawCache>& cache) {
    painter.draw_retained_inset_box_shadow({20.3, 15.6, 140.0, 80.0}, 14.0, {2.0, 3.0}, 8.0, 1.0,
                                           Color::rgba(10, 20, 60, 150), cache);
}

void inset_rounded_wide(Painter& painter, const std::shared_ptr<RetainedDrawCache>& cache) {
    painter.draw_retained_inset_box_shadow({8.0, 6.25, 180.5, 100.0}, 30.0, {-4.0, 0.0}, 22.0, -3.0,
                                           Color::rgba(0, 0, 0, 255), cache);
}

void inset_square(Painter& painter, const std::shared_ptr<RetainedDrawCache>& cache) {
    painter.draw_retained_inset_box_shadow({20.3, 15.6, 140.0, 80.0}, 0.0, {2.0, 3.0}, 8.0, 1.0,
                                           Color::rgba(10, 20, 60, 150), cache);
}

void inset_unblurred(Painter& painter, const std::shared_ptr<RetainedDrawCache>& cache) {
    painter.draw_retained_inset_box_shadow({20.3, 15.6, 140.0, 80.0}, 12.0, {2.0, 3.0}, 0.0, 2.0,
                                           Color::rgba(10, 20, 60, 150), cache);
}

void inset_past_margin(Painter& painter, const std::shared_ptr<RetainedDrawCache>& cache) {
    painter.draw_retained_inset_box_shadow({20.3, 15.6, 140.0, 80.0}, 12.0, {2.0, 3.0}, 100.0, 2.0,
                                           Color::rgba(10, 20, 60, 150), cache);
}

void inset_shadows_keep_their_masks() {
    compare_kept("rounded inset shadow", inset_rounded, true, unit_frame);
    compare_kept("wide rounded inset shadow", inset_rounded_wide, true, unit_frame);
    compare_kept("square inset shadow", inset_square, false, unit_frame);
    compare_kept("unblurred inset shadow", inset_unblurred, false, unit_frame);
    compare_kept("inset shadow past the blur margin", inset_past_margin, false, unit_frame);
}

// Item 3: outer shadows. A rounded shadow Skia draws from its nine patch is
// drawn directly once prepared (no mask kept); one too small to stretch
// keeps its full mask. Both must keep the bytes, also under a rounded clip.
void shadow_stretchable(Painter& painter, const std::shared_ptr<RetainedDrawCache>& cache) {
    painter.draw_retained_box_shadow({20.4, 18.2, 150.0, 70.0}, 10.0, {0.0, 4.0}, 9.0, 1.0,
                                     Color::rgba(0, 0, 0, 120), cache);
}

void shadow_unstretchable(Painter& painter, const std::shared_ptr<RetainedDrawCache>& cache) {
    painter.draw_retained_box_shadow({60.3, 40.7, 24.0, 18.0}, 9.0, {1.0, 2.0}, 14.0, 0.0,
                                     Color::rgba(30, 10, 80, 200), cache);
}

void shadow_under_rounded_clip(Painter& painter, const std::shared_ptr<RetainedDrawCache>& cache) {
    painter.save();
    painter.clip_rounded_rect({10.5, 12.25, 170.0, 90.0}, 24.0);
    painter.draw_retained_box_shadow({15.0, 20.0, 160.0, 76.0}, 16.0, {3.0, 6.0}, 18.0, 2.0,
                                     Color::rgba(255, 210, 90, 170), cache);
    painter.restore();
}

void outer_shadows_keep_their_bytes() {
    compare_kept("stretchable outer shadow", shadow_stretchable, true, unit_frame);
    compare_kept("unstretchable outer shadow", shadow_unstretchable, true, unit_frame);
    compare_kept("outer shadow under a rounded clip", shadow_under_rounded_clip, true, unit_frame);
}

// Item 4: turned and rotated text keeps its coverage, also under a control
// frame scale (a transform group, where the composites give way to Skia's
// blend).
constexpr std::array<double, 2> unit_and_scaled_frames{1.0, 1.5};
constexpr FontSpec label_font{.role = FontRole::control, .size = 15.0};

void turned_up(Painter& painter, const std::shared_ptr<RetainedDrawCache>& cache) {
    painter.draw_retained_oriented_text_utf8({40.3, 110.6}, "Pen the sheep", label_font, Color::rgba(20, 20, 30, 255),
                                             TextOrientation::bottom_to_top, 0.0, cache);
}

void turned_down(Painter& painter, const std::shared_ptr<RetainedDrawCache>& cache) {
    painter.draw_retained_oriented_text_utf8({150.7, 8.2}, "Pen the sheep", label_font, Color::rgba(90, 20, 30, 220),
                                             TextOrientation::top_to_bottom, 0.0, cache);
}

void rotated_thirty(Painter& painter, const std::shared_ptr<RetainedDrawCache>& cache) {
    painter.draw_retained_oriented_text_utf8({20.25, 90.5}, "Document properties", label_font,
                                             Color::rgba(10, 40, 90, 255), TextOrientation::horizontal, 30.0, cache);
}

void rotated_quarter(Painter& painter, const std::shared_ptr<RetainedDrawCache>& cache) {
    painter.draw_retained_oriented_text_utf8({100.4, 100.1}, "Save", label_font, Color::rgba(0, 0, 0, 255),
                                             TextOrientation::horizontal, 90.0, cache);
}

void oriented_text_keeps_its_coverage() {
    compare_kept("text turned up", turned_up, true, unit_frame);
    compare_kept("text turned down", turned_down, true, unit_frame);
    compare_kept("text rotated 30 degrees", rotated_thirty, true, unit_and_scaled_frames);
    compare_kept("text rotated a quarter", rotated_quarter, true, unit_and_scaled_frames);
}

// Item 5: under a control frame scale other than 1 (a transform group, where
// the composites give way), horizontal text keeps its coverage and a part
// raster its image, resampled where the frame minifies it.
constexpr std::array<double, 2> scaled_frames{0.5, 1.5};

void label_text(Painter& painter, const std::shared_ptr<RetainedDrawCache>& cache) {
    painter.draw_retained_text_utf8({6.25, 26.5}, "Help \xe2\x80\x94 Pen the Sheep", label_font,
                                    Color::rgba(20, 20, 30, 255), cache);
}

// The scene's part raster: 96 x 64 device pixels made at scale 2, a
// translucent diagonal ramp. Made once, before the scenes draw, and shared
// read-only by them (a kept image holds the raster it was made from).
std::shared_ptr<const PartRaster> scene_part_raster{};

std::shared_ptr<const PartRaster> make_ramp_raster() {
    std::shared_ptr<PartRaster> raster = PartRaster::create(DeviceExtent{96U, 64U}, DeviceScale{2.0});
    require(raster != nullptr, "the ramp raster must be made");
    const PartRasterView view = (*raster).view();
    for (std::size_t y = 0U; y < 64U; ++y) {
        for (std::size_t x = 0U; x < 96U; ++x) {
            const std::uint8_t alpha = static_cast<std::uint8_t>(96U + (x + 2U * y) % 160U);
            const std::size_t at = y * view.row_bytes + x * 4U;
            view.pixels[at] = static_cast<std::uint8_t>((static_cast<std::size_t>(alpha) * (x % 7U)) / 7U);
            view.pixels[at + 1U] = static_cast<std::uint8_t>((static_cast<std::size_t>(alpha) * (y % 5U)) / 5U);
            view.pixels[at + 2U] = alpha;
            view.pixels[at + 3U] = alpha;
        }
    }
    (*raster).record_opacity();
    return raster;
}

void part_raster_scene(Painter& painter, const std::shared_ptr<RetainedDrawCache>& cache) {
    painter.draw_retained_part_raster(scene_part_raster, {30.3, 20.6}, 0.8, cache);
}

void part_raster_scaled_scene(Painter& painter, const std::shared_ptr<RetainedDrawCache>& cache) {
    painter.draw_retained_part_raster_scaled(scene_part_raster, {12.5, 10.25, 70.0, 41.0}, 1.0, cache);
}

void frame_scaled_products_are_kept() {
    scene_part_raster = make_ramp_raster();
    compare_kept("text under a control frame scale", label_text, true, scaled_frames);
    compare_kept("part raster under a control frame scale", part_raster_scene, true, scaled_frames);
    compare_kept("stretched part raster under a control frame scale", part_raster_scaled_scene, true, scaled_frames);
    scene_part_raster.reset();
}

// Item 6: a material kept as a call (no raster, as window recordings keep
// materials) keeps its bake. Under a control frame scale the composites
// give way, and the material is drawn from the bake the settle made for
// that scale, never from its layers: as the same material drawn at that
// scale with no frame (frame_scaled_material_draws_its_bake).
std::shared_ptr<const SurfaceMaterial> scene_material{};

std::shared_ptr<const SurfaceMaterial> make_rounded_material() {
    std::shared_ptr<SurfaceMaterial> material = std::make_shared<SurfaceMaterial>();
    (*material).fills = {MaterialFillLayer::solid(Color::rgba(70, 130, 210, 230))};
    (*material).corner_radius = 9.0;
    return material;
}

void material_as_call(Painter& painter, const std::shared_ptr<RetainedDrawCache>& cache) {
    painter.draw_retained_baked_surface_material({25.3, 18.6, 120.0, 64.0}, scene_material, nullptr, 0.0, cache);
}

// One material scene on white: drawn with `cache` prepared first, at the
// device scale given, inside a frame scale where it is not 1.
[[nodiscard]] std::vector<std::byte> draw_material_on_white(const double scale, const double frame_scale) {
    render::SkiaRaster raster{};
    make_raster(raster, scale);
    const Placement placement{scale, Point{}, frame_scale};
    const std::shared_ptr<RetainedDrawCache> cache = std::make_shared<RetainedDrawCache>();
    Painter& preparer = raster.retained_preparer(scale);
    place(preparer, placement);
    material_as_call(preparer, cache);
    unplace(preparer, placement);
    require(static_cast<bool>((*cache).memo), "the settle bakes the material at the draw's scale");
    DamageRegion damage{};
    damage.add({0.0, 0.0, scene_size.width, scene_size.height});
    raster.begin_frame(damage);
    raster.fill_rect({0.0, 0.0, scene_size.width, scene_size.height}, Color::rgba(255, 255, 255, 255));
    const std::uint64_t misses = raster.retained_memo_misses();
    place(raster, placement);
    material_as_call(raster, cache);
    unplace(raster, placement);
    raster.end_frame();
    require(raster.retained_memo_misses() == misses, "the draw finds the bake");
    const std::byte* const bytes = static_cast<const std::byte*>(raster.pixels());
    require(bytes != nullptr, "raster readable");
    std::vector<std::byte> region{};
    const std::size_t row = static_cast<std::size_t>(scene_size.width) * 4U;
    for (std::size_t y = 0U; y < static_cast<std::size_t>(scene_size.height); ++y) {
        const std::byte* const start = bytes + y * raster.row_bytes();
        region.insert(region.end(), start, start + row);
    }
    return region;
}

// Device scale 2 under frame scale 0.5 draws at 1: its first 200 by 120
// device pixels match the scene at device scale 1 with no frame, within
// the blend's rounding.
void frame_scaled_material_draws_its_bake() {
    const std::vector<std::byte> framed = draw_material_on_white(2.0, 0.5);
    const std::vector<std::byte> plain = draw_material_on_white(1.0, 1.0);
    require(framed.size() == plain.size(), "regions of one size");
    int largest = 0;
    for (std::size_t index = 0U; index < framed.size(); ++index) {
        const int difference = std::abs(std::to_integer<int>(framed[index]) - std::to_integer<int>(plain[index]));
        largest = std::max(largest, difference);
    }
    if (largest > 1) {
        std::cerr << "material under a frame scale: differs from its bake by " << largest << '\n';
        std::exit(1);
    }
}

void materials_keep_their_bakes() {
    scene_material = make_rounded_material();
    compare_kept("material kept as a call", material_as_call, true, unit_frame);
    frame_scaled_material_draws_its_bake();
    scene_material.reset();
}

} // namespace

int main() {
    gradients_keep_their_shaders();
    inset_shadows_keep_their_masks();
    outer_shadows_keep_their_bytes();
    oriented_text_keeps_its_coverage();
    frame_scaled_products_are_kept();
    materials_keep_their_bakes();
    return 0;
}
