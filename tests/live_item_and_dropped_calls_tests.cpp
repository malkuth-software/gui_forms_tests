// Two R1 stage 1 routes through a window's planned frame (writer B's
// 38d4eba77 and c71ac5734):
// - a live surface is a live item, and Generate draws its newest frame
//   (Painter::draw_live_surface from LivePayload under the item's clip and
//   map): the window's planned frame on the CPU raster has the bytes of the
//   same calls drawn straight on that raster outside a translucent fill over
//   the surface, and inside it the fill's exact blend over the frame (the
//   direct raster's within one), whether the frame is promised opaque or not
//   (bound 0 outside the fill: one control's calls on whole pixels at scale
//   1, its first fill covering the backplane); the scene with no surface
//   differs, so the surface was drawn, not dropped;
// - a call the painter draws nothing for (an invalid path) is left out
//   with no item and counted: FrameDrawCounts::dropped_calls is 1 for one
//   such call in a control's paint; replacing the control's picture
//   replaces its count (3, then 0, never a running sum); MetricsView's
//   frame text says "N calls left out".

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/metrics_view.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/live_surface.hpp"
#include "gui_forms/live_surface/surface/live_surface.hpp"
#include "gui_forms/live_surface/types/live_surface_types.hpp"
#include "gui_forms/live_surface/write_lease/live_surface_write_lease.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_path/paint_path.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"
#include "skia_raster.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;
using gui_forms::render::SkiaRaster;

void require(const bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << "gui_forms_live_item_and_dropped_calls_tests: " << message << '\n';
    std::exit(1);
}

constexpr Size window_size{96.0, 64.0};
constexpr Rect sheet{20.0, 16.0, 32.0, 24.0};
constexpr Rect over{24.0, 20.0, 10.0, 8.0};
const Color ground = Color::rgba(20, 40, 60, 255);
const Color glass = Color::rgba(200, 30, 30, 160);

// A surface of the sheet's size in a gradient, promised opaque or not.
std::shared_ptr<LiveSurface> make_surface(const bool opaque) {
    LiveSurfaceDescription description{};
    description.width = static_cast<std::uint32_t>(sheet.width);
    description.height = static_cast<std::uint32_t>(sheet.height);
    description.pixel_format = LiveSurfacePixelFormat::bgra32_premultiplied_srgb;
    description.opaque = opaque;
    std::shared_ptr<LiveSurface> surface = LiveSurface::create(description);
    require(static_cast<bool>(surface), "a live surface");
    LiveSurfaceWriteLease write = (*surface).try_acquire_write();
    require(static_cast<bool>(write), "the surface takes a write");
    for (std::uint32_t y = 0U; y < description.height; ++y) {
        std::byte* row = write.pixels().data() + static_cast<std::size_t>(y) * write.row_bytes();
        for (std::uint32_t x = 0U; x < description.width; ++x) {
            row[x * 4U] = static_cast<std::byte>(x * 255U / description.width);
            row[x * 4U + 1U] = static_cast<std::byte>(y * 255U / description.height);
            row[x * 4U + 2U] = std::byte{160};
            row[x * 4U + 3U] = std::byte{255};
        }
    }
    static_cast<void>(write.publish());
    return surface;
}

// The scene's calls: the ground, the surface (when there is one), a
// translucent fill over it.
void draw_scene(Painter& painter, const std::shared_ptr<LiveSurface>& surface) {
    painter.fill_rect(Rect{0.0, 0.0, window_size.width, window_size.height}, ground);
    if (surface) painter.draw_live_surface(surface, sheet);
    painter.fill_rect(over, glass);
}

class SceneControl final : public Control {
public:
    explicit SceneControl(StableId id) : Control(std::move(id)) {}
    std::shared_ptr<LiveSurface> surface;
    void on_paint(Painter& painter, Rect) override { draw_scene(painter, surface); }
};

std::vector<std::byte> read_back(const SkiaRaster& raster) {
    const std::byte* const bytes = static_cast<const std::byte*>(raster.pixels());
    require(bytes != nullptr, "the raster has pixels");
    return std::vector<std::byte>(bytes, bytes + raster.byte_size());
}

DamageRegion whole_window() {
    DamageRegion full;
    full.add(Rect{0.0, 0.0, window_size.width, window_size.height});
    return full;
}

// The scene drawn by a window's planned frame.
std::vector<std::byte> window_frame(const std::shared_ptr<LiveSurface>& surface) {
    const std::shared_ptr<SceneControl> scene = make_control<SceneControl>(StableId("live-item.scene"));
    (*scene).set_requested_bounds(Rect{0.0, 0.0, window_size.width, window_size.height});
    (*scene).surface = surface;
    Window window(scene, window_size);
    window.perform_layout();
    SkiaRaster raster;
    require(raster.resize(window_size, 1.0), "the raster resizes");
    const DamageRegion full = whole_window();
    raster.begin_frame(full);
    static_cast<void>(window.paint(raster, full.rectangles()));
    raster.end_frame();
    const FrameDrawCounts drawn = window.frame_draw_counts();
    require(drawn.through_plan && !drawn.through_transaction, "the window's frame is planned");
    require(drawn.dropped_items == 0U, "no item dropped in the planned frame");
    return read_back(raster);
}

// The same calls drawn straight on the raster.
std::vector<std::byte> direct_frame(const std::shared_ptr<LiveSurface>& surface) {
    SkiaRaster raster;
    require(raster.resize(window_size, 1.0), "the raster resizes");
    raster.begin_frame(whole_window());
    draw_scene(raster, surface);
    raster.end_frame();
    return read_back(raster);
}

// The glass blended exactly over a surface byte: round(c·a + d·(255 − a)) / 255
// with the glass straight colour c, its alpha a and the surface byte d.
std::uint8_t exact_glass(const std::uint8_t glass_byte, const std::uint8_t surface_byte) {
    constexpr unsigned alpha = 160U;
    const unsigned sum = static_cast<unsigned>(glass_byte) * alpha + static_cast<unsigned>(surface_byte) * (255U - alpha);
    return static_cast<std::uint8_t>((sum + 127U) / 255U);
}

bool inside_glass(const std::size_t x, const std::size_t y) {
    return static_cast<double>(x) >= over.x && static_cast<double>(x) < over.x + over.width &&
           static_cast<double>(y) >= over.y && static_cast<double>(y) < over.y + over.height;
}

// The not-promised frame: every byte outside the glass equals the direct
// draw; every glass byte is the exact blend of the glass over the surface's
// byte (the surface is opaque in its bytes, so the blend is over the surface
// pixel the gradient wrote). The direct raster's own glass may truncate a
// half step lower (green 53 at row 21: 30·160 + 53·95 = 9835, 9835/255 =
// 38.57, exact 39, the direct rect blit gives 38), so it is held within one.
void require_exact_glass(const std::vector<std::byte>& planned, const std::vector<std::byte>& direct,
                         const std::string& where) {
    const std::size_t rows = static_cast<std::size_t>(window_size.height);
    const std::size_t stride = planned.size() / rows;
    const std::size_t columns = static_cast<std::size_t>(window_size.width);
    require(stride >= columns * 4U, "the raster rows hold the window's width" + where);
    const std::uint32_t width = static_cast<std::uint32_t>(sheet.width);
    const std::uint32_t height = static_cast<std::uint32_t>(sheet.height);
    for (std::size_t y = 0U; y < rows; ++y) {
        for (std::size_t x = 0U; x < columns; ++x) {
            const std::size_t at = y * stride + x * 4U;
            if (!inside_glass(x, y)) {
                for (std::size_t channel = 0U; channel < 4U; ++channel) {
                    require(planned[at + channel] == direct[at + channel],
                            "the live item draws the surface's bytes exactly outside the glass" + where);
                }
                continue;
            }
            const std::uint32_t sx = static_cast<std::uint32_t>(x) - static_cast<std::uint32_t>(sheet.x);
            const std::uint32_t sy = static_cast<std::uint32_t>(y) - static_cast<std::uint32_t>(sheet.y);
            // Raster bytes in B, G, R, A order, as the surface's.
            const std::array<std::uint8_t, 4> expected{
                exact_glass(30U, static_cast<std::uint8_t>(sx * 255U / width)),
                exact_glass(30U, static_cast<std::uint8_t>(sy * 255U / height)),
                exact_glass(200U, 160U),
                exact_glass(255U, 255U),
            };
            for (std::size_t channel = 0U; channel < 4U; ++channel) {
                const int got = static_cast<int>(std::to_integer<std::uint8_t>(planned[at + channel]));
                const int straight = static_cast<int>(std::to_integer<std::uint8_t>(direct[at + channel]));
                require(got == static_cast<int>(expected[channel]),
                        "the glass is the exact blend over the surface" + where);
                require(std::abs(straight - got) <= 1, "the direct glass is within one of the exact blend" + where);
            }
        }
    }
}

void test_live_item_draws_the_newest_frame() {
    for (const bool opaque : {false, true}) {
        const std::string where = opaque ? " (promised opaque)" : " (not promised)";
        const std::shared_ptr<LiveSurface> surface = make_surface(opaque);
        const std::vector<std::byte> planned = window_frame(surface);
        const std::vector<std::byte> direct = direct_frame(surface);
        require(planned.size() == direct.size(), "same sizes" + where);
        require(direct != direct_frame(nullptr), "the surface shows in the direct draw" + where);
        // Both cases alike: the live frame goes to the blit kernel (gui_forms
        // a62a01e67), so the glass over a promised-opaque frame is the fill
        // kernel's exact blend too, and the more exact kernel stands (the
        // rule 68feb5d6 applied to the not-promised case).
        require_exact_glass(planned, direct, where);
    }
}

// A painter that draws nothing: the counts are the window's.
class QuietPainter final : public Painter {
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

// A control making `invalid` calls the painter draws nothing for (a path
// of one move with no point) beside one fill.
class RefusedPaths final : public Control {
public:
    explicit RefusedPaths(StableId id) : Control(std::move(id)) {}
    std::size_t invalid{1U};
    void set_invalid(const std::size_t count) {
        invalid = count;
        invalidate(Dirty::paint);
    }
    void on_paint(Painter& painter, Rect) override {
        painter.fill_rect(Rect{0.0, 0.0, 20.0, 20.0}, Color::rgba(0, 0, 0, 255));
        const std::array<PaintPathVerb, 1> verbs{{PaintPathVerb::move_to}};
        const PaintPathView path{std::span<const PaintPathVerb>(verbs.data(), verbs.size()),
                                 std::span<const Point>()};
        for (std::size_t index = 0U; index < invalid; ++index) {
            painter.fill_path(path, Color::rgba(200, 0, 0, 255), PolygonFillRule::nonzero);
        }
    }
};

void paint_all(Window& window) {
    window.perform_layout();
    static_cast<void>(window.take_damage());
    QuietPainter painter{};
    const Size size = window.client_size();
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, size.width, size.height}));
}

std::uint64_t dropped_after_paint(Window& window, const std::string& frame) {
    paint_all(window);
    const FrameDrawCounts drawn = window.frame_draw_counts();
    require(drawn.through_plan && !drawn.through_transaction, frame + ": the frame is planned");
    return drawn.dropped_calls;
}

void test_dropped_calls_are_counted_per_picture() {
    const Control::Ptr root = make_control<Control>(StableId("dropped.root"));
    (*root).set_requested_bounds(Rect{0.0, 0.0, 200.0, 120.0});
    const std::shared_ptr<RefusedPaths> refused = make_control<RefusedPaths>(StableId("dropped.paths"));
    (*refused).set_requested_bounds(Rect{0.0, 0.0, 40.0, 40.0});
    (*root).add_child(refused);
    const std::shared_ptr<MetricsView> metrics = make_control<MetricsView>(StableId("dropped.metrics"));
    (*metrics).set_requested_bounds(Rect{0.0, 50.0, 200.0, 60.0});
    (*root).add_child(metrics);
    Window window(root, Size{200.0, 120.0});
    require(dropped_after_paint(window, "the first frame") == 1U, "one invalid path is one call left out");
    require((*metrics).frame_text().find(" 1 calls left out") != std::string::npos,
            "the metrics frame text names the call left out");
    (*refused).set_invalid(3U);
    require(dropped_after_paint(window, "three invalid paths") == 3U,
            "a replaced picture replaces its count, not adds to it");
    (*refused).set_invalid(0U);
    require(dropped_after_paint(window, "no invalid path") == 0U, "a picture with no refused call counts none");
}

} // namespace

int main() {
    test_live_item_draws_the_newest_frame();
    test_dropped_calls_are_counted_per_picture();
    std::cout << "live item and dropped calls checks passed\n";
    return EXIT_SUCCESS;
}
