// A live surface through the CPU Skia raster, as one item of the frame's
// batch (owner, 2026-12-04: a live surface has nothing to do with
// presentation batching). Its newest frame covers when it is promised
// opaque (so solid), at opacity 1 under a scale and translation (so it
// replaces), over whole device pixels with no clip cutting holes; that is
// asked at Gather every frame (SurfaceRoot::live_surface_window_cover).
//
// - a painting canvas (benchmarks/canvas_pan_benchmark.cpp draws the same
//   scene) draws the same bytes whether its sheet's frame is promised
//   opaque (its cover is asked and promised) or not (nothing is promised),
//   at device scales 1 and 2, sheet positions on and off whole pixels,
//   inside the canvas and past its edges, and under a clipped save;
// - a covering frame hides a control beneath it (counted hidden, the bytes
//   unchanged), and over a rectangle it spans it starts the draw: the
//   backplane and the control beneath are not drawn there;
// - a frame not promised opaque hides neither;
// - a control drawn over the surface (PlaySuite's capsule over a game)
//   blends over the newest frame, frame after frame;
// - a pattern drawn through the kept device tile is within one level of
//   the direct draw, opaque or translucent, at opacity 0.75 and 1 (an
//   opaque tile at full opacity is copied), at scales 1, 1.5 and 2.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/live_surface/surface/live_surface.hpp"
#include "gui_forms/live_surface/types/live_surface_types.hpp"
#include "gui_forms/live_surface/write_lease/live_surface_write_lease.hpp"
#include "gui_forms/resources/types/image_resource_types.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"
#include "gui_forms/live_surface.hpp"
#include "skia_raster.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace gui_forms::render {
struct SkiaCanvasTestAccess final {
    static void sample_directly(SkiaRaster& raster, bool direct) { raster.direct_patterns_ = direct; }
    static std::uint64_t covers_promised(const SkiaRaster& raster) { return raster.covers_promised_; }
};
} // namespace gui_forms::render

namespace {

using namespace gui_forms;
using gui_forms::render::SkiaRaster;

void require(const bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << "gui_forms_canvas_occlusion_raster_tests: " << message << '\n';
    std::exit(1);
}

constexpr Size window_size{320.0, 240.0};
constexpr Rect canvas_bounds{0.0, 20.0, 320.0, 200.0};
constexpr std::uint32_t felt_pixels = 16U;

// The felt: opaque, or with a translucent stripe when `translucent`.
std::vector<std::byte> felt_bytes(const bool translucent) {
    std::vector<std::byte> bytes(static_cast<std::size_t>(felt_pixels) * felt_pixels * 4U);
    for (std::uint32_t y = 0U; y < felt_pixels; ++y) {
        for (std::uint32_t x = 0U; x < felt_pixels; ++x) {
            const std::size_t at = (static_cast<std::size_t>(y) * felt_pixels + x) * 4U;
            const unsigned alpha = translucent && y < 4U ? 128U : 255U;
            const unsigned grain = (x * 37U + y * 101U) % 64U;
            bytes[at] = static_cast<std::byte>((150U + grain) * alpha / 255U);
            bytes[at + 1U] = static_cast<std::byte>((120U + grain) * alpha / 255U);
            bytes[at + 2U] = static_cast<std::byte>((90U + grain) * alpha / 255U);
            bytes[at + 3U] = static_cast<std::byte>(alpha);
        }
    }
    return bytes;
}

class SheetCanvas final : public Control {
public:
    explicit SheetCanvas(StableId id) : Control(std::move(id)) {}

    ImageId felt{};
    Rect sheet{};
    std::shared_ptr<LiveSurface> surface;
    // Draws the surface inside a save with a clip, as an application
    // limiting it to the visible part of the sheet does.
    bool clipped{};

    void on_paint(Painter& painter, Rect) override {
        const Rect bounds = client_rectangle();
        painter.fill_image_pattern(felt, {static_cast<double>(felt_pixels), static_cast<double>(felt_pixels)}, bounds,
                                   {16.0, 16.0});
        const GradientStop light[] = {{0.0, Color::rgba(255, 255, 255, 22)}, {1.0, Color::rgba(60, 77, 95, 15)}};
        painter.fill_linear_gradient(bounds, {0.0, 0.0}, {0.0, bounds.height}, light);
        painter.draw_box_shadow(sheet, 0.0, {1.5, 2.5}, 6.0, 0.0, Color::rgba(42, 53, 67, 75));
        painter.stroke_rect({sheet.x - 0.5, sheet.y - 0.5, sheet.width + 1.0, sheet.height + 1.0},
                            Color::rgba(93, 111, 130, 155), 1.0);
        if (clipped) {
            painter.save();
            painter.clip_rect(Rect::intersection(sheet, bounds));
            painter.draw_live_surface(surface, sheet);
            painter.restore();
        } else {
            painter.draw_live_surface(surface, sheet);
        }
        painter.fill_rect({4.0, 4.0, 12.0, 12.0}, Color::rgba(200, 30, 30, 160));
    }
};

// A surface of `width` x `height` opaque pixels in a gradient, marked
// opaque or not.
std::shared_ptr<LiveSurface> make_surface(std::uint32_t width, std::uint32_t height, bool opaque) {
    LiveSurfaceDescription description{};
    description.width = width;
    description.height = height;
    description.pixel_format = LiveSurfacePixelFormat::bgra32_premultiplied_srgb;
    description.opaque = opaque;
    std::shared_ptr<LiveSurface> surface = LiveSurface::create(description);
    require(static_cast<bool>(surface), "surface not created");
    LiveSurfaceWriteLease write = (*surface).try_acquire_write();
    require(static_cast<bool>(write), "surface write refused");
    for (std::uint32_t y = 0U; y < height; ++y) {
        std::byte* row = write.pixels().data() + static_cast<std::size_t>(y) * write.row_bytes();
        for (std::uint32_t x = 0U; x < width; ++x) {
            row[x * 4U] = static_cast<std::byte>(x * 255U / width);
            row[x * 4U + 1U] = static_cast<std::byte>(y * 255U / height);
            row[x * 4U + 2U] = std::byte{160};
            row[x * 4U + 3U] = std::byte{255};
        }
    }
    static_cast<void>(write.publish());
    return surface;
}

struct Frame final {
    std::vector<std::byte> pixels;
    std::uint64_t covers_promised{};
};

// Paints the whole window once at `scale` and returns its bytes.
Frame paint_scene(double scale, Rect sheet, bool opaque, bool clipped) {
    const Control::Ptr root = make_control<Control>(StableId("occlusion.root"));
    (*root).set_requested_bounds({0.0, 0.0, window_size.width, window_size.height});
    const std::shared_ptr<SheetCanvas> canvas = make_control<SheetCanvas>(StableId("occlusion.canvas"));
    (*canvas).set_requested_bounds(canvas_bounds);
    (*root).add_child(canvas);
    Window window(root, window_size);
    window.set_scale(scale);
    const std::vector<std::byte> felt = felt_bytes(false);
    const ImageLoadResult loaded = window.load_bgra32_premultiplied(felt_pixels, felt_pixels, felt_pixels * 4U, felt);
    require(static_cast<bool>(loaded), "felt image refused");
    (*canvas).felt = loaded.image;
    (*canvas).sheet = sheet;
    (*canvas).clipped = clipped;
    // Device-sized when the sheet lies on whole device pixels, so the
    // raster copies it; otherwise it is resampled.
    const std::uint32_t width = static_cast<std::uint32_t>(sheet.width * scale);
    const std::uint32_t height = static_cast<std::uint32_t>(sheet.height * scale);
    (*canvas).surface = make_surface(width, height, opaque);
    window.perform_layout();
    SkiaRaster raster;
    require(raster.resize(window_size, scale), "raster resize failed");
    require(raster.synchronize_images(window.image_resources()), "image synchronization failed");
    DamageRegion full;
    full.add({0.0, 0.0, window_size.width, window_size.height});
    raster.begin_frame(full);
    static_cast<void>(window.paint(raster, full.rectangles()));
    raster.end_frame();
    Frame frame;
    frame.covers_promised = render::SkiaCanvasTestAccess::covers_promised(raster);
    const std::byte* bytes = static_cast<const std::byte*>(raster.pixels());
    frame.pixels.assign(bytes, bytes + raster.byte_size());
    return frame;
}

void test_a_live_cover_keeps_the_canvas_bytes() {
    const std::array<double, 2> scales{1.0, 2.0};
    const std::array<Rect, 5> sheets{{
        {20.0, 16.0, 280.0, 160.0},    // inside the canvas, whole pixels
        {20.25, 16.5, 280.0, 160.0},   // off whole pixels
        {-40.0, -30.0, 400.0, 300.0},  // past every edge: covers the canvas
        {100.0, -50.0, 60.0, 120.0},   // across the top edge
        {300.0, 150.0, 80.0, 80.0},    // across the bottom right corner
    }};
    for (const double scale : scales) {
        for (std::size_t index = 0U; index < sheets.size(); ++index) {
            for (const bool clipped : {false, true}) {
                const Frame hidden = paint_scene(scale, sheets[index], true, clipped);
                const Frame shown = paint_scene(scale, sheets[index], false, clipped);
                const std::string where = "scale " + std::to_string(scale) + ", sheet " + std::to_string(index) +
                                          (clipped ? ", clipped" : "");
                require(hidden.pixels == shown.pixels,
                        "a live surface's cover changed the canvas's bytes (" + where + ")");
                require(hidden.covers_promised > 0U && shown.covers_promised == 0U,
                        "only a frame promised opaque may cover (" + where + ")");
            }
        }
    }
}

// The felt drawn over a canvas at `scale` and `origin` through the kept
// device tile or sampled directly.
std::vector<std::byte> paint_pattern(double scale, Point origin, bool translucent, double opacity, bool direct) {
    const Control::Ptr root = make_control<Control>(StableId("pattern.root"));
    Window window(root, window_size);
    window.set_scale(scale);
    const std::vector<std::byte> felt = felt_bytes(translucent);
    const ImageLoadResult loaded = window.load_bgra32_premultiplied(felt_pixels, felt_pixels, felt_pixels * 4U, felt);
    require(static_cast<bool>(loaded), "felt image refused");
    SkiaRaster raster;
    require(raster.resize(window_size, scale), "raster resize failed");
    require(raster.synchronize_images(window.image_resources()), "image synchronization failed");
    render::SkiaCanvasTestAccess::sample_directly(raster, direct);
    DamageRegion full;
    full.add({0.0, 0.0, window_size.width, window_size.height});
    raster.begin_frame(full);
    raster.fill_rect({0.0, 0.0, window_size.width, window_size.height}, Color::rgba(30, 60, 90));
    // Twice, so the second draw uses the tile the first one kept.
    for (int pass = 0; pass < 2; ++pass) {
        raster.fill_image_pattern(loaded.image, {static_cast<double>(felt_pixels), static_cast<double>(felt_pixels)},
                                  {origin.x, origin.y, 200.5, 150.0}, {24.0, 24.0}, ImagePatternWrap::tile, opacity);
    }
    raster.end_frame();
    const std::byte* bytes = static_cast<const std::byte*>(raster.pixels());
    return std::vector<std::byte>(bytes, bytes + raster.byte_size());
}

// The largest byte difference between two frames of one size.
int largest_difference(const std::vector<std::byte>& first, const std::vector<std::byte>& second) {
    require(first.size() == second.size(), "pattern frames differ in size");
    int largest = 0;
    for (std::size_t index = 0U; index < first.size(); ++index) {
        const int difference = std::abs(std::to_integer<int>(first[index]) - std::to_integer<int>(second[index]));
        largest = std::max(largest, difference);
    }
    return largest;
}

void test_device_tile_matches_the_direct_pattern() {
    const std::array<double, 3> scales{1.0, 2.0, 1.5};
    const std::array<Point, 2> origins{{{10.0, 6.0}, {-3.0, 14.0}}};
    const std::array<bool, 2> translucencies{false, true};
    const std::array<double, 2> opacities{0.75, 1.0};
    for (const double scale : scales) {
        for (const Point origin : origins) {
            for (const bool translucent : translucencies) {
                for (const double opacity : opacities) {
                    const std::vector<std::byte> kept = paint_pattern(scale, origin, translucent, opacity, false);
                    const std::vector<std::byte> direct = paint_pattern(scale, origin, translucent, opacity, true);
                    require(largest_difference(kept, direct) <= 1,
                            "a kept pattern tile differs from the direct draw by more than one level (scale " +
                                std::to_string(scale) + ")");
                }
            }
        }
    }
}

// A window over a backplane: a control beneath (`under`), the screen that
// draws the live surface over its whole client area, and, when asked, a
// translucent capsule drawn over the screen.
class FillControl final : public Control {
public:
    FillControl(StableId id, Color colour) : Control(std::move(id)), colour_(colour) {}
    void on_paint(Painter& painter, Rect) override { painter.fill_rect(client_rectangle(), colour_); }

private:
    Color colour_{};
};

class ScreenControl final : public Control {
public:
    explicit ScreenControl(StableId id) : Control(std::move(id)) {}
    std::shared_ptr<LiveSurface> surface;
    void on_paint(Painter& painter, Rect) override { painter.draw_live_surface(surface, client_rectangle()); }
};

constexpr Rect screen_bounds{20.0, 20.0, 200.0, 150.0};
constexpr Rect under_bounds{40.0, 40.0, 100.0, 80.0};
constexpr Rect capsule_bounds{60.0, 60.0, 60.0, 30.0};
constexpr Color capsule_colour{200, 30, 30, 128};

// Publishes one frame of a single colour (premultiplied BGRA, solid).
void publish_uniform(LiveSurface& surface, std::uint8_t blue, std::uint8_t green, std::uint8_t red) {
    LiveSurfaceWriteLease write = surface.try_acquire_write();
    require(static_cast<bool>(write), "surface write refused");
    const std::uint32_t width = static_cast<std::uint32_t>(screen_bounds.width);
    const std::uint32_t height = static_cast<std::uint32_t>(screen_bounds.height);
    for (std::uint32_t y = 0U; y < height; ++y) {
        std::byte* row = write.pixels().data() + static_cast<std::size_t>(y) * write.row_bytes();
        for (std::uint32_t x = 0U; x < width; ++x) {
            row[x * 4U] = static_cast<std::byte>(blue);
            row[x * 4U + 1U] = static_cast<std::byte>(green);
            row[x * 4U + 2U] = static_cast<std::byte>(red);
            row[x * 4U + 3U] = std::byte{255};
        }
    }
    static_cast<void>(write.publish());
}

struct ScreenScene final {
    std::unique_ptr<Window> window;
    std::shared_ptr<ScreenControl> screen;
    std::shared_ptr<LiveSurface> surface;
};

ScreenScene make_screen_scene(const bool promised_opaque, const bool capsule) {
    ScreenScene scene;
    const Control::Ptr root = make_control<Control>(StableId("screen.root"));
    (*root).set_requested_bounds({0.0, 0.0, window_size.width, window_size.height});
    const std::shared_ptr<FillControl> under =
        make_control<FillControl>(StableId("screen.under"), Color{20, 160, 40, 255});
    (*under).set_requested_bounds(under_bounds);
    (*root).add_child(under);
    scene.screen = make_control<ScreenControl>(StableId("screen.screen"));
    (*scene.screen).set_requested_bounds(screen_bounds);
    LiveSurfaceDescription description{};
    description.width = static_cast<std::uint32_t>(screen_bounds.width);
    description.height = static_cast<std::uint32_t>(screen_bounds.height);
    description.pixel_format = LiveSurfacePixelFormat::bgra32_premultiplied_srgb;
    description.opaque = promised_opaque;
    scene.surface = LiveSurface::create(description);
    require(static_cast<bool>(scene.surface), "surface not created");
    publish_uniform(*scene.surface, 180U, 90U, 30U);
    (*scene.screen).surface = scene.surface;
    (*root).add_child(scene.screen);
    if (capsule) {
        const std::shared_ptr<FillControl> over = make_control<FillControl>(StableId("screen.capsule"), capsule_colour);
        (*over).set_requested_bounds(capsule_bounds);
        (*root).add_child(over);
    }
    scene.window = std::make_unique<Window>(root, window_size);
    (*scene.window).perform_layout();
    return scene;
}

// Paints `rectangle` of the scene's window at scale 1 into `raster`.
FrameDrawCounts paint_screen(ScreenScene& scene, SkiaRaster& raster, const Rect rectangle) {
    static_cast<void>((*scene.window).take_damage());
    DamageRegion damage;
    damage.add(rectangle);
    raster.begin_frame(damage);
    static_cast<void>((*scene.window).paint(raster, damage.rectangles()));
    raster.end_frame();
    return (*scene.window).frame_draw_counts();
}

std::vector<std::byte> raster_bytes(const SkiaRaster& raster) {
    const std::byte* bytes = static_cast<const std::byte*>(raster.pixels());
    return std::vector<std::byte>(bytes, bytes + raster.byte_size());
}

void test_a_covering_frame_hides_the_backplane_and_a_control_beneath() {
    ScreenScene covering = make_screen_scene(true, false);
    ScreenScene plain = make_screen_scene(false, false);
    SkiaRaster covering_raster;
    SkiaRaster plain_raster;
    require(covering_raster.resize(window_size, 1.0) && plain_raster.resize(window_size, 1.0), "raster resize failed");
    const Rect whole{0.0, 0.0, window_size.width, window_size.height};
    const FrameDrawCounts covered = paint_screen(covering, covering_raster, whole);
    const FrameDrawCounts drawn = paint_screen(plain, plain_raster, whole);
    require(covered.through_plan && !covered.through_transaction,
            "a window with a live surface gathers from the plan, as any window");
    require(covered.hidden_items >= 1U && covered.hidden_items > drawn.hidden_items,
            "a covering frame hides the control wholly beneath it");
    require(raster_bytes(covering_raster) == raster_bytes(plain_raster),
            "what the cover hid changes no byte: the frame replaces those pixels");
    // A rectangle inside the screen: the cover spans it, so the plane's
    // draw starts at the screen; neither the backplane nor the control
    // beneath is drawn there.
    const Rect inside{60.0, 60.0, 40.0, 40.0};
    const FrameDrawCounts started = paint_screen(covering, covering_raster, inside);
    const FrameDrawCounts walked = paint_screen(plain, plain_raster, inside);
    require(started.chunks_replayed < walked.chunks_replayed,
            "over a rectangle the frame spans, the control beneath is not drawn");
    require(started.items < walked.items, "and neither is the backplane");
    require(raster_bytes(covering_raster) == raster_bytes(plain_raster), "with the same bytes");
}

// K-2's preparation is counted: a first draw prepares the chunks it
// places; drawing them again at the same scale and phase prepares none.
void test_chunks_prepared_once_per_placement() {
    ScreenScene plain = make_screen_scene(false, false);
    SkiaRaster raster;
    require(raster.resize(window_size, 1.0), "raster resize failed");
    const Rect whole{0.0, 0.0, window_size.width, window_size.height};
    const FrameDrawCounts first = paint_screen(plain, raster, whole);
    require(first.chunks_prepared >= 1U, "a first draw prepares the chunks it places");
    const FrameDrawCounts again = paint_screen(plain, raster, whole);
    require(again.chunks_replayed >= 1U && again.chunks_prepared == 0U,
            "drawing the same chunks again at the same placement prepares none");
}

void test_a_frame_not_promised_opaque_hides_nothing() {
    ScreenScene plain = make_screen_scene(false, false);
    SkiaRaster raster;
    require(raster.resize(window_size, 1.0), "raster resize failed");
    const FrameDrawCounts drawn = paint_screen(plain, raster, {0.0, 0.0, window_size.width, window_size.height});
    require(drawn.hidden_items == 0U, "a frame not promised opaque hides no item beneath it");
    require(render::SkiaCanvasTestAccess::covers_promised(raster) == 0U, "and its cover is never promised");
    const FrameDrawCounts inside = paint_screen(plain, raster, {60.0, 60.0, 40.0, 40.0});
    require(inside.hidden_items == 0U && inside.chunks_replayed >= 2U,
            "over a rectangle inside it, the control beneath is still drawn");
}

// The byte of channel `channel` (BGRA) at window pixel (x, y), scale 1.
int pixel_channel(const SkiaRaster& raster, const int x, const int y, const int channel) {
    const std::byte* bytes = static_cast<const std::byte*>(raster.pixels());
    const std::size_t at = static_cast<std::size_t>(y) * raster.row_bytes() + static_cast<std::size_t>(x) * 4U +
                           static_cast<std::size_t>(channel);
    return std::to_integer<int>(bytes[at]);
}

// The capsule's straight colour over a solid `beneath` channel value.
int capsule_over(const int capsule, const int beneath) {
    const int alpha = static_cast<int>(capsule_colour.alpha);
    return (capsule * alpha + beneath * (255 - alpha) + 127) / 255;
}

void test_a_capsule_blends_over_the_newest_frame() {
    ScreenScene scene = make_screen_scene(true, true);
    SkiaRaster raster;
    require(raster.resize(window_size, 1.0), "raster resize failed");
    const Rect whole{0.0, 0.0, window_size.width, window_size.height};
    const int x = static_cast<int>(capsule_bounds.x + capsule_bounds.width / 2.0);
    const int y = static_cast<int>(capsule_bounds.y + capsule_bounds.height / 2.0);
    static_cast<void>(paint_screen(scene, raster, whole));
    require(std::abs(pixel_channel(raster, x, y, 2) - capsule_over(capsule_colour.red, 30)) <= 3 &&
                std::abs(pixel_channel(raster, x, y, 0) - capsule_over(capsule_colour.blue, 180)) <= 3,
            "the capsule blends over the first frame");
    publish_uniform(*scene.surface, 20U, 200U, 240U);
    static_cast<void>(paint_screen(scene, raster, whole));
    require(std::abs(pixel_channel(raster, x, y, 2) - capsule_over(capsule_colour.red, 240)) <= 3 &&
                std::abs(pixel_channel(raster, x, y, 1) - capsule_over(capsule_colour.green, 200)) <= 3 &&
                std::abs(pixel_channel(raster, x, y, 0) - capsule_over(capsule_colour.blue, 20)) <= 3,
            "and over the newest frame after a publication");
    const int beside_x = static_cast<int>(screen_bounds.x + screen_bounds.width - 10.0);
    require(pixel_channel(raster, beside_x, y, 2) == 240 && pixel_channel(raster, beside_x, y, 1) == 200,
            "beside the capsule the newest frame shows as published");
}

} // namespace

int main() {
    test_a_live_cover_keeps_the_canvas_bytes();
    test_a_covering_frame_hides_the_backplane_and_a_control_beneath();
    test_a_frame_not_promised_opaque_hides_nothing();
    test_chunks_prepared_once_per_placement();
    test_a_capsule_blends_over_the_newest_frame();
    test_device_tile_matches_the_direct_pattern();
    std::cout << "gui_forms_canvas_occlusion_raster_tests: all tests passed\n";
    return EXIT_SUCCESS;
}
