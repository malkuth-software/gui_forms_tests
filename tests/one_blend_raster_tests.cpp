// One blend arithmetic on every path the CPU raster paints by (ADR-004):
// a painter call gives the same bytes drawn as a window's frame batch
// (SkiaRaster::draw_frame, the items the frame kernels take) and drawn
// immediately on a PaintFramebuffer (the painter's own calls, which take
// the same kernels through SkiaRaster's kernel_draw).
//
// The class held: for every kind of operation (translucent and opaque
// rectangle fills, rectangle and rounded-rectangle strokes, antialiased
// rounded rectangles, lines and hairlines, filled and stroked paths,
// polygons, markers, linear and radial gradients, a blurred box shadow,
// text, an image and a paint group), on a background, at scales 1 and 2,
// with no clip and under a rounded clip, the two paths' pixels are equal
// byte for byte. A difference names the operation, the scale, the clip,
// the first differing byte and both values.
//
// Negative control: Skia's own blitter (an SkCanvas over the same pixels,
// what the immediate path drew with before) fills the translucent
// rectangle with other bytes than the window's batch, so the comparison
// above would fail on an immediate path that blends by any other
// arithmetic.

#include "gui_forms/paint_framebuffer.hpp"
#include "gui_forms/resources/image_registry/image_registry.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_marks/paint_marks.hpp"
#include "gui_forms/types/paint_path/paint_path.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "skia_raster.hpp"
#include "src/core/display/chunk/display_chunk.hpp"
#include "src/core/display/paint_list/paint_list.hpp"
#include "src/core/display/recording_painter/recording_painter.hpp"
#include "src/core/resources/fonts/bundled_font_set.hpp"
#include "src/render/skia/executor/sealed_pages.hpp"
#include "support/test_paths.hpp"

#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkRect.h"
#include "include/core/SkSurface.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;
using namespace gui_forms::detail;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_one_blend_raster_tests: " << message << '\n';
    std::exit(1);
}

constexpr Size scene_size{96.0, 64.0};

// What a scene draws with: an image registered in `registry`.
struct SceneInputs final {
    ImageRegistry registry;
    ImageId image{};
};

void make_inputs(SceneInputs& inputs) {
    std::vector<std::byte> bytes(24U * 16U * 4U);
    for (std::uint32_t row = 0U; row < 16U; ++row) {
        for (std::uint32_t column = 0U; column < 24U; ++column) {
            std::byte* const pixel = bytes.data() + (row * 24U + column) * 4U;
            const std::uint32_t alpha = (row + column) % 3U == 0U ? 150U : 255U;
            pixel[0] = static_cast<std::byte>((column * 10U * alpha) / 255U);
            pixel[1] = static_cast<std::byte>((row * 15U * alpha) / 255U);
            pixel[2] = static_cast<std::byte>((200U * alpha) / 255U);
            pixel[3] = static_cast<std::byte>(alpha);
        }
    }
    const ImageLoadResult loaded = inputs.registry.load_bgra32_premultiplied(24U, 16U, 96U, bytes);
    require(static_cast<bool>(loaded), "the image loads");
    inputs.image = loaded.image;
}

// The opaque background every case draws first.
void background(Painter& painter) {
    painter.fill_rect(Rect{0.0, 0.0, scene_size.width, scene_size.height}, Color{231, 224, 206, 255});
    painter.fill_rect(Rect{48.0, 0.0, 48.0, 64.0}, Color{38, 52, 71, 255});
}

void translucent_fills(Painter& painter, const SceneInputs&) {
    painter.fill_rect(Rect{7.3, 5.6, 50.2, 31.7}, Color{214, 96, 31, 77});
    painter.fill_rect(Rect{30.0, 20.0, 50.0, 30.0}, Color{180, 40, 200, 141});
    painter.fill_rect(Rect{60.0, 4.0, 20.0, 50.0}, Color{20, 220, 120, 255});
}

void rect_strokes(Painter& painter, const SceneInputs&) {
    painter.stroke_rect(Rect{10.4, 8.2, 60.0, 30.0}, Color{30, 140, 220, 150}, 3.0);
    painter.stroke_rect(Rect{20.0, 30.0, 50.0, 20.0}, Color{230, 30, 30, 200}, 1.0);
}

void rounded_fills(Painter& painter, const SceneInputs&) {
    painter.fill_rounded_rect(Rect{6.5, 7.25, 70.0, 40.0}, 9.0, Color{40, 200, 90, 120});
    painter.fill_rounded_rect_corners(Rect{40.0, 20.0, 45.0, 35.0}, PaintCornerRadii{12.0, 2.0, 7.0, 0.0},
                                      Color{250, 200, 30, 160});
}

void rounded_strokes(Painter& painter, const SceneInputs&) {
    painter.stroke_rounded_rect(Rect{9.0, 7.0, 50.0, 30.0}, 8.0, Color{90, 30, 200, 130}, 2.0);
    painter.stroke_rounded_rect_corners(Rect{30.0, 20.0, 60.0, 38.0}, PaintCornerRadii{10.0, 3.0, 12.0, 0.0},
                                        Color{200, 30, 90, 170}, 2.5);
}

void lines(Painter& painter, const SceneInputs&) {
    painter.draw_line(Point{5.0, 6.0}, Point{80.0, 50.0}, Color{10, 20, 200, 140}, 3.0);
    painter.draw_line(Point{4.5, 58.5}, Point{90.5, 10.5}, Color{200, 10, 10, 200}, 1.0);
}

void path_fills(Painter& painter, const SceneInputs&) {
    PaintPath path;
    path.move_to(Point{8.0, 50.0});
    path.cubic_to(Point{20.0, 2.0}, Point{70.0, 4.0}, Point{88.0, 40.0});
    path.quad_to(Point{50.0, 70.0}, Point{8.0, 50.0});
    path.close();
    painter.fill_path(path.view(), Color{120, 60, 200, 110}, PolygonFillRule::nonzero);
    const std::array<Point, 5> star{Point{48.0, 4.0}, Point{60.0, 56.0}, Point{12.0, 22.0}, Point{84.0, 22.0},
                                    Point{36.0, 56.0}};
    painter.fill_polygon(std::span<const Point>(star.data(), star.size()), Color{250, 180, 0, 130},
                         PolygonFillRule::even_odd);
}

void path_strokes(Painter& painter, const SceneInputs&) {
    PaintPath path;
    path.move_to(Point{10.0, 50.0});
    path.line_to(Point{30.0, 10.0});
    path.cubic_to(Point{50.0, 0.0}, Point{70.0, 60.0}, Point{86.0, 14.0});
    StrokeStyle style{};
    style.color = Color{20, 120, 60, 180};
    style.width = 4.0;
    style.join = StrokeJoin::round;
    painter.stroke_path(path.view(), style);
    StrokeStyle dashed{};
    dashed.color = Color{220, 60, 20, 150};
    dashed.width = 2.0;
    dashed.dashes[0] = 6.0;
    dashed.dashes[1] = 3.0;
    dashed.dash_count = 2U;
    const std::array<Point, 4> polyline{Point{6.0, 8.0}, Point{40.0, 30.0}, Point{60.0, 12.0}, Point{90.0, 58.0}};
    painter.stroke_polyline(std::span<const Point>(polyline.data(), polyline.size()), dashed);
}

void markers(Painter& painter, const SceneInputs&) {
    const std::array<Point, 4> centres{Point{12.0, 12.0}, Point{30.5, 30.5}, Point{55.25, 20.0}, Point{80.0, 48.0}};
    MarkerStyle circles{};
    circles.shape = MarkerShape::circle;
    circles.size = 14.0;
    circles.fill = Color{30, 160, 220, 140};
    circles.edge = Color{10, 30, 60, 200};
    circles.edge_width = 1.5;
    painter.draw_markers(std::span<const Point>(centres.data(), centres.size()), circles);
}

void gradients(Painter& painter, const SceneInputs&) {
    const std::array<GradientStop, 3> stops{GradientStop{0.0, Color{255, 0, 0, 200}},
                                            GradientStop{0.4, Color{0, 200, 40, 255}},
                                            GradientStop{1.0, Color{0, 0, 255, 60}}};
    const std::span<const GradientStop> view(stops.data(), stops.size());
    painter.fill_linear_gradient(Rect{4.5, 3.5, 80.0, 30.0}, Point{4.5, 3.5}, Point{84.5, 20.0}, view);
    painter.fill_radial_gradient(Rect{10.0, 30.0, 70.0, 30.0}, Point{45.0, 45.0}, Size{30.0, 20.0}, view);
}

void shadows(Painter& painter, const SceneInputs&) {
    painter.draw_box_shadow(Rect{20.0, 15.0, 40.0, 25.0}, 6.0, Point{3.0, 4.0}, 6.0, 1.0, Color{0, 0, 0, 120});
}

void text(Painter& painter, const SceneInputs&) {
    FontSpec font{};
    font.size = 15.0;
    painter.draw_text_utf8(Point{6.0, 30.0}, "Blend 1:2", font, Color{20, 30, 40, 200});
    painter.draw_text_utf8(Point{8.3, 52.6}, "one arithmetic", font, Color{240, 240, 250, 170});
}

void images(Painter& painter, const SceneInputs& inputs) {
    painter.draw_image(inputs.image, Rect{5.3, 4.6, 60.0, 40.0}, 0.7);
    painter.draw_image(inputs.image, Rect{60.0, 30.0, 24.0, 16.0}, 1.0);
}

void groups(Painter& painter, const SceneInputs&) {
    PaintGroup group{};
    group.bounds = Rect{4.0, 4.0, 80.0, 52.0};
    group.opacity = 0.55;
    painter.begin_group(group);
    painter.fill_rect(Rect{10.0, 10.0, 50.0, 30.0}, Color{200, 40, 40, 255});
    painter.fill_rounded_rect(Rect{30.0, 20.0, 50.0, 30.0}, 8.0, Color{40, 40, 200, 180});
    painter.end_group();
}

using SceneDraw = void (*)(Painter&, const SceneInputs&);

struct Operation final {
    const char* name;
    SceneDraw draw;
};

constexpr std::array<Operation, 13> operations{{
    {"translucent fills", translucent_fills},
    {"rectangle strokes", rect_strokes},
    {"rounded fills", rounded_fills},
    {"rounded strokes", rounded_strokes},
    {"lines", lines},
    {"path fills", path_fills},
    {"path strokes", path_strokes},
    {"markers", markers},
    {"gradients", gradients},
    {"shadows", shadows},
    {"text", text},
    {"images", images},
    {"groups", groups},
}};

// The scene: the background, then the operation, under a rounded clip
// when `rounded`.
void paint_scene(Painter& painter, const Operation& operation, const SceneInputs& inputs, const bool rounded) {
    background(painter);
    if (rounded) {
        painter.save();
        painter.clip_rounded_rect(Rect{3.5, 2.5, 86.0, 57.0}, 13.0);
    }
    operation.draw(painter, inputs);
    if (rounded) {
        painter.restore();
    }
}

// The bundled faces, so that text draws glyphs.
std::shared_ptr<BundledFontSet> bundled_fonts() {
#if defined(_WIN32)
    const SealedPageFunctions pages = host::windows_sealed_pages();
#else
    const SealedPageFunctions pages = host::posix_sealed_pages();
#endif
    std::shared_ptr<BundledFontSet> set = shared_bundled_font_set(GUI_FORMS_TEST_FONT_DIRECTORY, pages);
    return set;
}

// The raster's rows without padding.
std::vector<std::uint8_t> rows_of(const std::uint8_t* first, const std::size_t row_bytes, const std::uint32_t width,
                                  const std::uint32_t height) {
    std::vector<std::uint8_t> pixels;
    for (std::uint32_t row = 0U; row < height; ++row) {
        const std::uint8_t* const line = first + static_cast<std::size_t>(row) * row_bytes;
        pixels.insert(pixels.end(), line, line + static_cast<std::size_t>(width) * 4U);
    }
    return pixels;
}

// The window's route: the scene recorded, its list prepared and drawn as a
// frame batch (the kernels take the items they draw; the default replays
// the rest).
std::vector<std::uint8_t> window_pixels(render::SkiaRaster& raster, const Operation& operation,
                                        const SceneInputs& inputs, const bool rounded, const double scale) {
    // False when the raster already has this size and scale (it is reused
    // from case to case); its size is checked instead.
    static_cast<void>(raster.resize(scene_size, scale));
    require(raster.pixel_width() == static_cast<std::uint32_t>(scene_size.width * scale), "the window raster is made");
    require(raster.synchronize_images(inputs.registry), "the window raster holds the image");
    RecordingPainter recorder(nullptr, DeviceScale{scale});
    paint_scene(recorder, operation, inputs, rounded);
    const std::shared_ptr<const DisplayChunk> chunk =
        recorder.finish(1U, PaintPlane::control, Rect{0.0, 0.0, scene_size.width, scene_size.height});
    require(chunk != nullptr, "the scene is recorded");
    FrameBatchItem whole{};
    whole.kind = FrameBatchItemKind::chunk;
    whole.chunk = chunk.get();
    whole.clip = Rect{0.0, 0.0, scene_size.width, scene_size.height};
    whole.local_clip = whole.clip;
    require(raster.prepare_commands(whole, scale), "the raster keeps the chunk's products");
    std::vector<FrameBatchItem> items;
    for (std::size_t index = 0U; index < (*chunk).paint_list().size(); ++index) {
        FrameBatchItem item{};
        item.kind = FrameBatchItemKind::paint_item;
        item.chunk = chunk.get();
        item.clip = whole.clip;
        item.local_clip = whole.clip;
        item.paint_index = static_cast<std::uint32_t>(index);
        item.level = static_cast<std::uint32_t>(index);
        items.push_back(item);
    }
    DamageRegion damage{};
    damage.add(whole.clip);
    raster.begin_frame(damage);
    std::vector<std::uint8_t> stale(items.size(), 0U);
    FrameBatch batch{};
    batch.items = std::span<const FrameBatchItem>(items);
    batch.scale = scale;
    batch.stale = std::span<std::uint8_t>(stale);
    static_cast<void>(raster.draw_frame(batch));
    raster.end_frame();
    const std::uint8_t* const first = static_cast<const std::uint8_t*>(raster.pixels());
    require(first != nullptr, "the window raster is readable");
    return rows_of(first, raster.row_bytes(), raster.pixel_width(), raster.pixel_height());
}

// The framebuffer's route: the scene's calls drawn immediately.
std::vector<std::uint8_t> framebuffer_pixels(render::SkiaRaster& window, const Operation& operation,
                                             const SceneInputs& inputs, const bool rounded, const double scale) {
    const std::unique_ptr<PaintFramebuffer> framebuffer = window.create_framebuffer(scene_size, scale);
    require(framebuffer != nullptr, "the framebuffer is made");
    require((*framebuffer).begin(inputs.registry, Rect{0.0, 0.0, scene_size.width, scene_size.height}),
            "the framebuffer begins");
    paint_scene((*framebuffer).painter(), operation, inputs, rounded);
    (*framebuffer).end();
    const std::span<std::byte> bytes = (*framebuffer).pixels();
    const std::uint8_t* const first = static_cast<const std::uint8_t*>(static_cast<const void*>(bytes.data()));
    require(first != nullptr, "the framebuffer is readable");
    return rows_of(first, (*framebuffer).row_bytes(), (*framebuffer).width(), (*framebuffer).height());
}

// Whether the two are equal byte for byte; prints the first difference.
bool same_bytes(const std::vector<std::uint8_t>& window, const std::vector<std::uint8_t>& framebuffer,
                const char* name, const double scale, const bool rounded) {
    require(window.size() == framebuffer.size(), "the two routes draw the same size");
    for (std::size_t index = 0U; index < window.size(); ++index) {
        if (window[index] == framebuffer[index]) continue;
        const std::size_t pixel = index / 4U;
        const std::size_t width = static_cast<std::size_t>(scene_size.width * scale);
        std::cerr << "gui_forms_one_blend_raster_tests: " << name << " at scale " << scale
                  << (rounded ? " under a rounded clip" : " unclipped") << ": pixel (" << pixel % width << ", "
                  << pixel / width << ") channel " << index % 4U << ": window " << static_cast<int>(window[index])
                  << ", framebuffer " << static_cast<int>(framebuffer[index]) << '\n';
        return false;
    }
    return true;
}

void every_operation_matches(const SceneInputs& inputs) {
    render::SkiaRaster window{};
    require(window.register_bundled_fonts(bundled_fonts()), "the raster holds the bundled faces");
    bool all = true;
    constexpr std::array<double, 2> scales{1.0, 2.0};
    constexpr std::array<bool, 2> clip_kinds{false, true};
    for (const double scale : scales) {
        for (const bool rounded : clip_kinds) {
            for (const Operation& operation : operations) {
                const std::vector<std::uint8_t> batch = window_pixels(window, operation, inputs, rounded, scale);
                const std::vector<std::uint8_t> immediate =
                    framebuffer_pixels(window, operation, inputs, rounded, scale);
                if (!same_bytes(batch, immediate, operation.name, scale, rounded)) all = false;
            }
        }
    }
    require(all, "every operation gives the same bytes on a window's batch and on a framebuffer");
}

// The negative control: the translucent fills by Skia's own blitter on the
// background's pixels differ from the window's batch.
void skia_blitter_differs(const SceneInputs& inputs) {
    render::SkiaRaster window{};
    const std::vector<std::uint8_t> batch = window_pixels(window, operations[0], inputs, false, 1.0);
    const std::int32_t width = static_cast<std::int32_t>(scene_size.width);
    const std::int32_t height = static_cast<std::int32_t>(scene_size.height);
    const SkImageInfo info =
        SkImageInfo::Make(width, height, kBGRA_8888_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
    const sk_sp<SkSurface> surface = SkSurfaces::Raster(info);
    require(surface != nullptr, "the control surface is made");
    SkCanvas& canvas = *(*surface).getCanvas();
    SkPaint paint;
    paint.setColor(SkColorSetARGB(255, 231, 224, 206));
    canvas.drawRect(SkRect::MakeWH(96.0F, 64.0F), paint);
    paint.setColor(SkColorSetARGB(255, 38, 52, 71));
    canvas.drawRect(SkRect::MakeXYWH(48.0F, 0.0F, 48.0F, 64.0F), paint);
    // translucent_fills' rectangles, snapped to whole pixels as the painter
    // snaps them.
    paint.setColor(SkColorSetARGB(77, 214, 96, 31));
    canvas.drawRect(SkRect::MakeLTRB(7.0F, 6.0F, 58.0F, 37.0F), paint);
    paint.setColor(SkColorSetARGB(141, 180, 40, 200));
    canvas.drawRect(SkRect::MakeXYWH(30.0F, 20.0F, 50.0F, 30.0F), paint);
    paint.setColor(SkColorSetARGB(255, 20, 220, 120));
    canvas.drawRect(SkRect::MakeXYWH(60.0F, 4.0F, 20.0F, 50.0F), paint);
    const std::optional<SkPixmap> peeked = (*surface).peekPixels();
    require(peeked.has_value(), "the control surface is readable");
    const SkPixmap& pixels = *peeked;
    const std::vector<std::uint8_t> skia = rows_of(static_cast<const std::uint8_t*>(pixels.addr()),
                                                   pixels.rowBytes(), static_cast<std::uint32_t>(width),
                                                   static_cast<std::uint32_t>(height));
    require(skia.size() == batch.size(), "the control draws the same size");
    std::size_t differing = 0U;
    for (std::size_t index = 0U; index < skia.size(); ++index) {
        if (skia[index] != batch[index]) ++differing;
    }
    require(differing > 0U, "Skia's blitter blends the translucent fills to other bytes (the control)");
}

} // namespace

int main() {
    SceneInputs inputs;
    make_inputs(inputs);
    skia_blitter_differs(inputs);
    every_operation_matches(inputs);
    std::cout << "gui_forms_one_blend_raster_tests: passed\n";
    return 0;
}
