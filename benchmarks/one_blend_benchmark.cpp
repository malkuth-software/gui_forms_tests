// The immediate path's cost, operation by operation (one blend arithmetic,
// ADR-004). Measurement only: it selects nothing and claims nothing about
// speed by itself.
//
// Each operation is drawn as a grid of 12 x 12 copies (each in a 96 x 64
// cell, 1152 x 768 device pixels at scale 1) on a 1280 x 800 framebuffer
// made by the CPU raster (SkiaRaster::create_framebuffer), the painter's
// calls drawn immediately, as a framebuffer, a group's layer or a frame
// batch's default draws them. Built against GUI.Forms before the immediate
// path took the frame kernels it times Skia's blitters; after, the kernels.
// The opaque background is a case of its own and is not drawn under the
// others.
//
// Output: one CSV row per operation: its name, the median frame time in
// nanoseconds over the measured frames, and the frames measured (after
// three warm-up frames, at least 15 and 0.3 s).
//
// Usage: gui_forms_one_blend_benchmark [<operation> [<seconds>]]
//   With an operation named, only it, measured for at least `seconds`
//   (default 0.3): long enough for a sampling profiler to attach.

#include "gui_forms/paint_framebuffer.hpp"
#include "gui_forms/resources/image_registry/image_registry.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_marks/paint_marks.hpp"
#include "gui_forms/types/paint_path/paint_path.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "skia_raster.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>
#include <vector>

namespace {
using namespace gui_forms;

constexpr Size frame_size{1280.0, 800.0};
constexpr Size cell_size{96.0, 64.0};
constexpr std::size_t cells_across = 12U;
constexpr std::size_t cells_down = 12U;

void opaque_fills(Painter& painter) {
    painter.fill_rect(Rect{2.0, 2.0, 92.0, 60.0}, Color{231, 224, 206, 255});
    painter.fill_rect(Rect{48.0, 0.0, 48.0, 64.0}, Color{38, 52, 71, 255});
}

void translucent_fills(Painter& painter) {
    painter.fill_rect(Rect{7.3, 5.6, 50.2, 31.7}, Color{214, 96, 31, 77});
    painter.fill_rect(Rect{30.0, 20.0, 50.0, 30.0}, Color{180, 40, 200, 141});
}

void rect_strokes(Painter& painter) {
    painter.stroke_rect(Rect{10.4, 8.2, 60.0, 30.0}, Color{30, 140, 220, 150}, 3.0);
    painter.stroke_rect(Rect{20.0, 30.0, 50.0, 20.0}, Color{230, 30, 30, 200}, 1.0);
}

void rounded_fills(Painter& painter) {
    painter.fill_rounded_rect(Rect{6.5, 7.25, 70.0, 40.0}, 9.0, Color{40, 200, 90, 120});
    painter.fill_rounded_rect(Rect{40.0, 20.0, 45.0, 35.0}, 6.0, Color{250, 200, 30, 255});
}

void rounded_strokes(Painter& painter) {
    painter.stroke_rounded_rect(Rect{9.0, 7.0, 50.0, 30.0}, 8.0, Color{90, 30, 200, 130}, 2.0);
}

void lines(Painter& painter) {
    painter.draw_line(Point{5.0, 6.0}, Point{80.0, 50.0}, Color{10, 20, 200, 140}, 3.0);
    painter.draw_line(Point{4.5, 58.5}, Point{90.5, 10.5}, Color{200, 10, 10, 200}, 1.0);
}

void path_fills(Painter& painter) {
    PaintPath path;
    path.move_to(Point{8.0, 50.0});
    path.cubic_to(Point{20.0, 2.0}, Point{70.0, 4.0}, Point{88.0, 40.0});
    path.quad_to(Point{50.0, 70.0}, Point{8.0, 50.0});
    path.close();
    painter.fill_path(path.view(), Color{120, 60, 200, 110}, PolygonFillRule::nonzero);
}

void path_strokes(Painter& painter) {
    PaintPath path;
    path.move_to(Point{10.0, 50.0});
    path.line_to(Point{30.0, 10.0});
    path.cubic_to(Point{50.0, 0.0}, Point{70.0, 60.0}, Point{86.0, 14.0});
    StrokeStyle style{};
    style.color = Color{20, 120, 60, 180};
    style.width = 4.0;
    style.join = StrokeJoin::round;
    painter.stroke_path(path.view(), style);
}

void gradients(Painter& painter) {
    const std::array<GradientStop, 2> stops{GradientStop{0.0, Color{255, 0, 0, 200}},
                                            GradientStop{1.0, Color{0, 0, 255, 255}}};
    painter.fill_linear_gradient(Rect{4.5, 3.5, 80.0, 50.0}, Point{4.5, 3.5}, Point{84.5, 20.0},
                                 std::span<const GradientStop>(stops.data(), stops.size()));
}

void shadows(Painter& painter) {
    painter.draw_box_shadow(Rect{20.0, 15.0, 40.0, 25.0}, 6.0, Point{3.0, 4.0}, 6.0, 1.0, Color{0, 0, 0, 120});
}

using CellDraw = void (*)(Painter&);

struct Operation final {
    const char* name;
    CellDraw draw;
};

constexpr std::array<Operation, 10> operations{{
    {"opaque_fills", opaque_fills},
    {"translucent_fills", translucent_fills},
    {"rect_strokes", rect_strokes},
    {"rounded_fills", rounded_fills},
    {"rounded_strokes", rounded_strokes},
    {"lines", lines},
    {"path_fills", path_fills},
    {"path_strokes", path_strokes},
    {"gradients", gradients},
    {"shadows", shadows},
}};

void draw_frame(PaintFramebuffer& framebuffer, const ImageRegistry& images, const Operation& operation) {
    static_cast<void>(framebuffer.begin(images, Rect{0.0, 0.0, frame_size.width, frame_size.height}));
    Painter& painter = framebuffer.painter();
    for (std::size_t row = 0U; row < cells_down; ++row) {
        for (std::size_t column = 0U; column < cells_across; ++column) {
            painter.save();
            painter.translate(Point{static_cast<double>(column) * cell_size.width,
                                    static_cast<double>(row) * cell_size.height});
            operation.draw(painter);
            painter.restore();
        }
    }
    framebuffer.end();
}

} // namespace

int main(int argc, char** argv) {
    const char* const only = argc >= 2 ? argv[1] : nullptr;
    const double seconds = argc >= 3 ? std::strtod(argv[2], nullptr) : 0.3;
    render::SkiaRaster window{};
    if (!window.resize(frame_size, 1.0)) return 2;
    const std::unique_ptr<PaintFramebuffer> framebuffer = window.create_framebuffer(frame_size, 1.0);
    if (framebuffer == nullptr) return 3;
    const ImageRegistry images;
    constexpr int warm_up_frames = 3;
    constexpr std::size_t minimum_frames = 15U;
    const double minimum_seconds = seconds;
    std::printf("operation,median_ns,frames\n");
    for (const Operation& operation : operations) {
        if (only != nullptr && std::strcmp(only, operation.name) != 0) continue;
        for (int frame = 0; frame < warm_up_frames; ++frame) draw_frame(*framebuffer, images, operation);
        std::vector<double> frame_ns;
        double total = 0.0;
        while (frame_ns.size() < minimum_frames || total < minimum_seconds) {
            const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
            draw_frame(*framebuffer, images, operation);
            const std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
            const double seconds = std::chrono::duration<double>(end - start).count();
            total += seconds;
            frame_ns.push_back(seconds * 1e9);
        }
        const std::size_t middle = frame_ns.size() / 2U;
        std::nth_element(frame_ns.begin(), frame_ns.begin() + static_cast<std::ptrdiff_t>(middle), frame_ns.end());
        std::printf("%s,%.0f,%zu\n", operation.name, frame_ns[middle], frame_ns.size());
    }
    return 0;
}
