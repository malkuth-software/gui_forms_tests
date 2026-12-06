// Generate's default from the payloads LEGACY_INVENTORY R1 stage 1 added
// (claude/legacy-r1-b): each call is recorded, its items are drawn through
// generate_paint_item onto the CPU raster, and the pixels are compared with
// the same call drawn straight through the painter on another raster.
// - an elliptical radial gradient (GradientPayload::radii), at scales 1
//   and 2, and an elliptical focal one;
// - an image pattern as tiled pixels (fill_image_pattern from the payload);
// - a hatch as tiled hatch pixels (fill_hatch from the payload);
// - a turned transform group's content (items carrying a turned map, under
//   the clip shape of the group's bounds), within a bound;
// - circle markers (the oval as a path of four quarter arcs, where the
//   raster draws its oval path), within a bound.
// The bound is 0 per channel for the gradients, the pattern and the hatch:
// the item route issues the very call the reference issues, with the same
// arguments, under an identity placement (the item's map is the picture's
// scale and no translation, so Generate opens no transform and no clip of
// its own). The turn and the markers are the two of writer A's expected
// differences (045cccdf4's risks) these routes reach; each is compared
// within a bound derived in its test, on edge pixels only, every other
// pixel exact.

#include "gui_forms/resources/image_registry/image_registry.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_marks/paint_marks.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "src/core/display/chunk/display_chunk.hpp"
#include "src/core/display/frame_plan/generate_paint_item.hpp"
#include "src/core/display/paint_list/paint_list.hpp"
#include "src/core/display/recording_painter/recording_painter.hpp"
#include "src/render/skia/raster/skia_raster.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;
using namespace gui_forms::detail;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_generate_payload_tests: " << message << '\n';
    std::exit(1);
}

const Size frame_size{64.0, 64.0};

// `raster` sized to the frame at `scale`, its images taken from `registry`
// when one is given, opened for a frame and filled white.
void open_white(render::SkiaRaster& raster, double scale, const ImageIndex* registry) {
    require(raster.resize(frame_size, scale), "the raster is made");
    if (registry != nullptr) require(raster.synchronize_images(*registry), "images synchronize");
    DamageRegion damage{};
    damage.add(Rect{0.0, 0.0, frame_size.width, frame_size.height});
    raster.begin_frame(damage);
    raster.fill_rect(Rect{0.0, 0.0, frame_size.width, frame_size.height}, Color{255, 255, 255, 255});
}

// Closes the frame and copies its rows (premultiplied BGRA, no padding).
std::vector<std::uint8_t> close_and_read(render::SkiaRaster& raster) {
    raster.end_frame();
    const std::uint8_t* const first = static_cast<const std::uint8_t*>(raster.pixels());
    require(first != nullptr, "the raster is readable");
    std::vector<std::uint8_t> pixels;
    pixels.reserve(static_cast<std::size_t>(raster.pixel_width()) * raster.pixel_height() * 4U);
    for (std::uint32_t row = 0U; row < raster.pixel_height(); ++row) {
        const std::uint8_t* const line = first + row * raster.row_bytes();
        pixels.insert(pixels.end(), line, line + raster.pixel_width() * 4U);
    }
    return pixels;
}

// Every item of `chunk`'s list drawn by Generate's default, in order, on a
// white raster at `scale`.
std::vector<std::uint8_t> draw_items(const DisplayChunk& chunk, double scale, const ImageIndex* registry) {
    render::SkiaRaster raster{};
    open_white(raster, scale, registry);
    const PaintList& list = chunk.paint_list();
    require(!list.empty() && list.dropped() == 0U, "the call is items, none dropped");
    for (const PaintItem& item : list.items()) {
        bool stale = false;
        require(generate_paint_item(raster, list, item, scale, stale), "Generate draws the item");
        require(!stale, "nothing is stale");
    }
    return close_and_read(raster);
}

std::shared_ptr<const DisplayChunk> finish(RecordingPainter& recorder) {
    return recorder.finish(1U, PaintPlane::control, Rect{0.0, 0.0, frame_size.width, frame_size.height});
}

std::size_t largest_difference(const std::vector<std::uint8_t>& first, const std::vector<std::uint8_t>& second) {
    require(first.size() == second.size(), "same sizes");
    std::size_t largest = 0U;
    for (std::size_t index = 0U; index < first.size(); ++index) {
        const std::size_t difference =
            first[index] > second[index] ? first[index] - second[index] : second[index] - first[index];
        if (difference > largest) largest = difference;
    }
    return largest;
}

// Whether pixel (x, y) of a `width` wide frame is white in `pixels`.
bool white_at(const std::vector<std::uint8_t>& pixels, std::size_t width, std::size_t x, std::size_t y) {
    const std::size_t at = (y * width + x) * 4U;
    return pixels[at] == 255U && pixels[at + 1U] == 255U && pixels[at + 2U] == 255U && pixels[at + 3U] == 255U;
}

// `drawn` against `expected` (both `width` wide): every pixel where they
// differ is an edge pixel (`edge`, one flag per pixel, row by row),
// differs by at most `channel_bound` in any channel, and at most
// `count_bound` pixels differ.
void require_within(const std::vector<std::uint8_t>& drawn, const std::vector<std::uint8_t>& expected,
                    std::size_t width, const std::vector<bool>& edge, std::size_t channel_bound,
                    std::size_t count_bound, std::string_view what) {
    require(drawn.size() == expected.size() && width > 0U, "same sizes");
    const std::size_t height = drawn.size() / (width * 4U);
    require(edge.size() == width * height, "an edge flag per pixel");
    std::size_t differing = 0U;
    for (std::size_t y = 0U; y < height; ++y) {
        for (std::size_t x = 0U; x < width; ++x) {
            const std::size_t at = (y * width + x) * 4U;
            std::size_t largest = 0U;
            for (std::size_t channel = 0U; channel < 4U; ++channel) {
                const std::uint8_t a = drawn[at + channel];
                const std::uint8_t b = expected[at + channel];
                const std::size_t difference = a > b ? a - b : b - a;
                if (difference > largest) largest = difference;
            }
            if (largest == 0U) continue;
            ++differing;
            if (!edge[y * width + x]) {
                std::cerr << "gui_forms_generate_payload_tests: " << what << ": pixel (" << x << ", " << y
                          << ") differs off the edge by " << largest << '\n';
                std::exit(1);
            }
            if (largest > channel_bound) {
                std::cerr << "gui_forms_generate_payload_tests: " << what << ": edge pixel (" << x << ", " << y
                          << ") differs by " << largest << ", bound " << channel_bound << '\n';
                std::exit(1);
            }
        }
    }
    if (differing > count_bound) {
        std::cerr << "gui_forms_generate_payload_tests: " << what << ": " << differing << " pixels differ, bound "
                  << count_bound << '\n';
        std::exit(1);
    }
}

// Whether `pixels` holds anything but white: the call drew.
bool drew_something(const std::vector<std::uint8_t>& pixels) {
    for (const std::uint8_t value : pixels) {
        if (value != 255U) return true;
    }
    return false;
}

const std::array<GradientStop, 3> ramp{
    {{0.0, Color{250, 220, 40, 255}}, {0.5, Color{200, 40, 40, 255}}, {1.0, Color{20, 30, 120, 255}}}};

void elliptical_radial_matches_the_call(double scale) {
    const Rect rect{4.0, 8.0, 56.0, 40.0};
    const Point centre{32.0, 28.0};
    const Size radii{26.0, 12.0};
    RecordingPainter recorder(nullptr, DeviceScale{scale});
    recorder.fill_radial_gradient(rect, centre, radii, ramp);
    const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
    require((*chunk).paint_list().size() == 1U && (*chunk).paint_list().item(0U).kind == PaintItemKind::gradient,
            "an elliptical radial gradient is one gradient item");
    const std::vector<std::uint8_t> drawn = draw_items(*chunk, scale, nullptr);
    render::SkiaRaster reference{};
    open_white(reference, scale, nullptr);
    reference.fill_radial_gradient(rect, centre, radii, ramp);
    const std::vector<std::uint8_t> expected = close_and_read(reference);
    require(drew_something(expected), "the reference draws the ellipse");
    require(largest_difference(drawn, expected) == 0U, "the item draws the call's ellipse exactly");
}

void elliptical_focal_matches_the_call() {
    const Rect rect{0.0, 0.0, 64.0, 48.0};
    const Point centre{32.0, 24.0};
    const Size radii{30.0, 14.0};
    const Point focus{40.0, 22.0};
    RecordingPainter recorder;
    recorder.fill_focal_radial_gradient(rect, centre, radii, focus, ramp, GradientSpreadMode::reflect);
    const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
    const std::vector<std::uint8_t> drawn = draw_items(*chunk, 1.0, nullptr);
    render::SkiaRaster reference{};
    open_white(reference, 1.0, nullptr);
    reference.fill_focal_radial_gradient(rect, centre, radii, focus, ramp, GradientSpreadMode::reflect);
    const std::vector<std::uint8_t> expected = close_and_read(reference);
    require(drew_something(expected), "the reference draws the focal ellipse");
    require(largest_difference(drawn, expected) == 0U, "the item draws the call's focal ellipse exactly");
}

// A 4 by 4 opaque image whose pixels all differ, so a wrong tile, offset or
// mirror shows.
std::vector<std::byte> tile_pixels() {
    std::vector<std::byte> pixels(4U * 4U * 4U);
    for (std::size_t index = 0U; index < 16U; ++index) {
        pixels[index * 4U] = std::byte(static_cast<std::uint8_t>(index * 15U));
        pixels[index * 4U + 1U] = std::byte(static_cast<std::uint8_t>(255U - index * 13U));
        pixels[index * 4U + 2U] = std::byte(static_cast<std::uint8_t>((index * 37U) % 256U));
        pixels[index * 4U + 3U] = std::byte{255};
    }
    return pixels;
}

void image_pattern_matches_the_call() {
    ImageRegistry registry;
    const std::vector<std::byte> pixels = tile_pixels();
    const ImageLoadResult loaded = registry.load_bgra32_premultiplied(4U, 4U, 16U, pixels);
    require(bool(loaded), "the tile image loads");
    const Rect destination{3.0, 5.0, 50.0, 40.0};
    const Size tile{8.0, 8.0};
    const Size source{4.0, 4.0};
    for (const ImagePatternWrap wrap : {ImagePatternWrap::tile, ImagePatternWrap::mirror}) {
        RecordingPainter recorder;
        recorder.fill_image_pattern(loaded.image, source, destination, tile, wrap, 1.0);
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        require((*chunk).paint_list().size() == 1U && (*chunk).paint_list().item(0U).kind == PaintItemKind::pixels,
                "an image pattern is one pixels item");
        const std::vector<std::uint8_t> drawn = draw_items(*chunk, 1.0, &registry.index());
        render::SkiaRaster reference{};
        open_white(reference, 1.0, &registry.index());
        reference.fill_image_pattern(loaded.image, source, destination, tile, wrap, 1.0);
        const std::vector<std::uint8_t> expected = close_and_read(reference);
        require(drew_something(expected), "the reference draws the pattern");
        require(largest_difference(drawn, expected) == 0U, "the item draws the call's pattern exactly");
    }
}

void hatch_matches_the_call() {
    HatchPattern hatch{};
    hatch.style = HatchStyle::diagonal_cross;
    hatch.cell = 8.0;
    hatch.fore = Color{20, 20, 20, 255};
    hatch.back = Color{230, 210, 180, 255};
    hatch.anchor = Point{2.0, 3.0};
    const Rect rect{1.0, 2.0, 60.0, 50.0};
    for (const double scale : {1.0, 2.0}) {
        RecordingPainter recorder(nullptr, DeviceScale{scale});
        recorder.fill_hatch(rect, hatch);
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        require((*chunk).paint_list().size() == 1U && (*chunk).paint_list().item(0U).kind == PaintItemKind::pixels,
                "a hatch is one pixels item");
        const std::vector<std::uint8_t> drawn = draw_items(*chunk, scale, nullptr);
        render::SkiaRaster reference{};
        open_white(reference, scale, nullptr);
        reference.fill_hatch(rect, hatch);
        const std::vector<std::uint8_t> expected = close_and_read(reference);
        require(drew_something(expected), "the reference draws the hatch");
        require(largest_difference(drawn, expected) == 0U, "the item draws the call's hatch exactly");
    }
}

// A group turned 30 degrees about (32, 32): a fill and a linear gradient
// well inside its 40 by 24 bounds.
void draw_turned_content(Painter& painter) {
    PaintTransformGroup group{};
    group.bounds = Rect{12.0, 20.0, 40.0, 24.0};
    group.transform = paint_rotation_about(Point{32.0, 32.0}, 30.0);
    require(valid_paint_transform(group.transform), "a valid turn");
    painter.begin_transform(group);
    painter.fill_rect(Rect{16.0, 24.0, 32.0, 6.0}, Color{30, 120, 200, 255});
    painter.fill_linear_gradient(Rect{16.0, 32.0, 32.0, 8.0}, Point{16.0, 32.0}, Point{48.0, 32.0},
                                 std::span<const GradientStop>(ramp.data(), ramp.size()));
    painter.end_transform();
}

void turned_map_matches_the_group() {
    RecordingPainter recorder;
    draw_turned_content(recorder);
    const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
    const PaintList& list = (*chunk).paint_list();
    bool turned = false;
    for (const PaintItem& item : list.items()) {
        if (!item.map.axis_aligned()) turned = true;
    }
    require(turned, "the group's content is items carrying the turned map");
    const std::vector<std::uint8_t> drawn = draw_items(*chunk, 1.0, nullptr);
    render::SkiaRaster reference{};
    open_white(reference, 1.0, nullptr);
    draw_turned_content(reference);
    const std::vector<std::uint8_t> expected = close_and_read(reference);
    require(drew_something(expected), "the reference draws the turned content");
    // Writer A's expected difference: under a turned map each item is drawn
    // by itself, clipped by the clip shape of the group's mapped bounds and
    // by its own box, where the reference draws the content under one
    // rotated clip_rect. The group's bounds lie 4 units outside the content
    // all round, so that clip touches no drawn pixel; what can differ is an
    // item's own edge, its antialiased coverage c taken once more by a clip
    // at the same edge (c * c for c). c - c * c is at most 1/4, so a pixel
    // differs by at most a quarter of the content's largest contrast with
    // the white ground: the ramp's (20, 30, 120) against 255, 235, so
    // 235 / 4 = 58.75, plus 1 for rounding: 60. Edge pixels are those with
    // a white and a drawn pixel in their 3 by 3 neighbourhood of the
    // reference. The two rectangles' edges are 76 + 80 = 156 units long; a
    // segment of length L at 30 degrees crosses at most L (cos 30 + sin 30)
    // + 1 pixels, so 156 * 1.366 + 8 = 221.1: at most 222 pixels differ.
    const std::size_t width = static_cast<std::size_t>(frame_size.width);
    const std::size_t height = static_cast<std::size_t>(frame_size.height);
    std::vector<bool> edge(width * height, false);
    for (std::size_t y = 0U; y < height; ++y) {
        for (std::size_t x = 0U; x < width; ++x) {
            bool white = false;
            bool drawn_here = false;
            for (std::size_t row = y == 0U ? 0U : y - 1U; row <= y + 1U && row < height; ++row) {
                for (std::size_t column = x == 0U ? 0U : x - 1U; column <= x + 1U && column < width; ++column) {
                    if (white_at(expected, width, column, row)) {
                        white = true;
                    } else {
                        drawn_here = true;
                    }
                }
            }
            edge[y * width + x] = white && drawn_here;
        }
    }
    require_within(drawn, expected, width, edge, 60U, 222U, "the turned group");
}

// Two circle markers with a fill and an edge, one centred on a pixel
// corner and one off whole pixels.
const std::array<Point, 2> marker_centres{{{16.0, 16.0}, {40.5, 30.25}}};

MarkerStyle circle_style() {
    MarkerStyle style{};
    style.shape = MarkerShape::circle;
    style.size = 12.0;
    style.fill = Color{200, 0, 0, 255};
    style.edge = Color{0, 0, 0, 255};
    style.edge_width = 1.0;
    return style;
}

void circle_markers_match_the_call() {
    RecordingPainter recorder;
    recorder.draw_markers(marker_centres, circle_style());
    const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
    const PaintList& list = (*chunk).paint_list();
    require(list.size() == 4U && list.count_of(PaintItemKind::shape) == 4U, "two circles are four shapes");
    for (const PaintItem& item : list.items()) {
        require(list.shape(item).geometry.outline == PaintOutline::path, "a circle marker is its oval as a path");
    }
    const std::vector<std::uint8_t> drawn = draw_items(*chunk, 1.0, nullptr);
    render::SkiaRaster reference{};
    open_white(reference, 1.0, nullptr);
    reference.draw_markers(marker_centres, circle_style());
    const std::vector<std::uint8_t> expected = close_and_read(reference);
    require(drew_something(expected), "the reference draws the markers");
    // A circle marker is its oval as a path of four quarter arcs (the
    // painter's default fills and strokes it as a path, unsnapped), where
    // the raster draws its oval path. It was a rounded rectangle of radius
    // half its size until w36: the painter snaps a rounded rectangle's
    // stroke ring to whole pixels (SkiaRaster::stroke_rounded_rect_corners),
    // which moved the first marker's ring by half a pixel and differed by
    // 103 at pixel (15, 9). The outlines are now the same circle, so only
    // the rasterizers' coverage estimates may differ (a path where the
    // raster may take its oval fast path), and only where a boundary
    // crosses a pixel: the stroke's outer circle (radius 6.5) and inner one
    // (5.5); the fill's edge (6) lies under the stroke. Neither estimate is
    // off by more than one of the 4 sub-scanlines Skia's coverage resolves a
    // crossing to, so coverage differs by at most 1/4 and a channel by at
    // most 255 / 4 = 63.75 (the red fill and the black edge against white or
    // each other), plus 1 for rounding: 65. Edge pixels lie within 2 pixels
    // of radius 6 of a centre. A circle of radius r crosses at most
    // 2 pi r sqrt 2 pixels: 57.8 at 6.5 and 48.9 at 5.5, so 107 per marker
    // and 214 for both.
    const std::size_t width = static_cast<std::size_t>(frame_size.width);
    const std::size_t height = static_cast<std::size_t>(frame_size.height);
    std::vector<bool> edge(width * height, false);
    for (std::size_t y = 0U; y < height; ++y) {
        for (std::size_t x = 0U; x < width; ++x) {
            for (const Point& centre : marker_centres) {
                const double dx = static_cast<double>(x) + 0.5 - centre.x;
                const double dy = static_cast<double>(y) + 0.5 - centre.y;
                if (std::abs(std::sqrt(dx * dx + dy * dy) - 6.0) <= 2.0) edge[y * width + x] = true;
            }
        }
    }
    require_within(drawn, expected, width, edge, 65U, 214U, "the circle markers");
}

} // namespace

int main() {
    elliptical_radial_matches_the_call(1.0);
    elliptical_radial_matches_the_call(2.0);
    elliptical_focal_matches_the_call();
    image_pattern_matches_the_call();
    hatch_matches_the_call();
    turned_map_matches_the_group();
    circle_markers_match_the_call();
    return 0;
}
