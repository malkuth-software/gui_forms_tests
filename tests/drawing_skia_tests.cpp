#include "drawing_skia.hpp"
#include "image/png_test_files.hpp"
#include "gui_forms/drawing/recorder_raster/recorder_raster.hpp"
#include "gui_forms/types/linear_light/linear_light.hpp"
#include "support/test_paths.hpp"
#if defined(__APPLE__)
#include "core_text_font_bytes.hpp"
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace gui_drawing;
using namespace gui_drawing::render;

[[noreturn]] void fail(const char* expression, int line) {
    std::cerr << "drawing_skia_tests:" << line << ": " << expression << '\n';
    std::exit(1);
}

#define CHECK(expression) do { if (!(expression)) fail(#expression, __LINE__); } while (false)

std::vector<std::byte> read_file(const char* path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    CHECK(static_cast<bool>(input));
    const std::streamsize size = input.tellg();
    CHECK(size > 0);
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(bytes.data()), size);
    CHECK(static_cast<bool>(input));
    return bytes;
}

std::uint64_t checksum(const ImageSnapshot& image) {
    std::uint64_t value = UINT64_C(1469598103934665603);
    for (const std::byte byte : image.pixels()) {
        value ^= std::to_integer<std::uint8_t>(byte);
        value *= UINT64_C(1099511628211);
    }
    return value;
}

class ExecuteSkiaOffThread final {
public:
    ExecuteSkiaOffThread(SkiaExecutor& executor,
                         const GraphicsRecorder& recorder, Bitmap& target,
                         std::atomic<RasterError>& result)
        : executor_(executor), recorder_(recorder), target_(target),
          result_(result) {}

    void operator()() const {
        result_ = executor_.execute(recorder_, target_).error;
    }

private:
    SkiaExecutor& executor_;
    const GraphicsRecorder& recorder_;
    Bitmap& target_;
    std::atomic<RasterError>& result_;
};

void command_execution_and_png_round_trip() {
    SkiaExecutor executor;
    const std::vector<std::byte> font = read_file(GUI_DRAWING_TEST_FONT);
    CHECK(executor.register_typeface("Portsmouth Rapids", font));

    Bitmap target(64, 48);
    SolidBrush red(Color::from_name("red"));
    SolidBrush green(Color::from_name("lime"));
    Pen blue(Color::from_name("blue"), 2.0);
    Font title("Portsmouth Rapids", 12.0, FontStyle::bold);
    StringFormat format;
    GraphicsPath path(FillMode::winding);
    path.add_rectangle({42, 4, 12, 10});
    path.add_ellipse({45, 7, 8, 8});

    GraphicsRecorder recorder;
    recorder.clear(Color::from_name("white"));
    recorder.fill_rectangle(red, {2, 2, 12, 10});
    recorder.draw_ellipse(blue, {18, 2, 14, 12});
    const PointF triangle[] = {{4, 20}, {16, 20}, {10, 32}};
    recorder.fill_polygon(green, triangle, FillMode::winding);
    recorder.draw_path(blue, path);
    recorder.draw_string("M11f", title, red, {34, 34}, format);
    const RasterResult rendered = executor.execute(recorder, target);
    CHECK(rendered && rendered.commands_executed == recorder.commands().size());
    CHECK(target.get_pixel(3, 3).argb() == UINT32_C(0xffff0000));
    CHECK(target.get_pixel(0, 0).argb() == UINT32_C(0xffffffff));
    CHECK(target.get_pixel(10, 24).green() > 200U);
    const std::uint64_t first_checksum = checksum(target.snapshot());
    CHECK(first_checksum != UINT64_C(1469598103934665603));

    RasterError encode_error = RasterError::internal_error;
    const std::vector<std::byte> png = executor.encode_png(target, &encode_error);
    CHECK(encode_error == RasterError::none && png.size() > 32U);
    constexpr std::array<std::uint8_t, 8> signature{
        0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a};
    for (std::size_t index = 0; index < signature.size(); ++index) {
        CHECK(std::to_integer<std::uint8_t>(png[index]) == signature[index]);
    }
    const std::vector<std::byte> repeated = executor.encode_png(target, &encode_error);
    CHECK(repeated == png);

    DecodeResult decoded = executor.decode_png(png);
    CHECK(decoded && (*decoded.bitmap).width() == 64U &&
          (*decoded.bitmap).height() == 48U);
    CHECK(checksum((*decoded.bitmap).snapshot()) == first_checksum);

    // Owner decision D1, option 2: GUI.Drawing decode refuses an embedded
    // ICC profile; gAMA is converted to sRGB (stage I6) unless an sRGB chunk
    // outranks it. The encoder writes an sRGB chunk; start from a file
    // without one.
    const std::vector<std::byte> untagged = gui_forms_png_files::without_chunk(png, "sRGB");
    DecodeResult untagged_decoded = executor.decode_png(untagged);
    CHECK(untagged_decoded && checksum((*untagged_decoded.bitmap).snapshot()) == first_checksum);
    const std::vector<std::byte> profiled = gui_forms_png_files::with_chunk_after_header(
        untagged, "iCCP", gui_forms_png_files::icc_profile_payload());
    CHECK(executor.decode_png(profiled).error == RasterError::decode_failed);
    const std::vector<std::byte> gamma = gui_forms_png_files::with_chunk_after_header(
        untagged, "gAMA", gui_forms_png_files::gamma_payload(100000));
    DecodeResult gamma_decoded = executor.decode_png(gamma);
    CHECK(gamma_decoded && checksum((*gamma_decoded.bitmap).snapshot()) != first_checksum);
    // sRGB outranks gAMA: the original file plus gAMA decodes unchanged.
    const std::vector<std::byte> ranked = gui_forms_png_files::with_chunk_after_header(
        png, "gAMA", gui_forms_png_files::gamma_payload(100000));
    DecodeResult ranked_decoded = executor.decode_png(ranked);
    CHECK(ranked_decoded && checksum((*ranked_decoded.bitmap).snapshot()) == first_checksum);

    std::vector<std::byte> malformed = png;
    malformed[0] = std::byte{0};
    CHECK(executor.decode_png(malformed).error == RasterError::decode_failed);
    PngCodecLimits tiny;
    tiny.maximum_encoded_bytes = 16;
    CHECK(executor.decode_png(png, tiny).error == RasterError::encoded_limit_exceeded);
    CHECK(executor.encode_png(target, &encode_error, tiny).empty());
    CHECK(encode_error == RasterError::encoded_limit_exceeded);
}

void image_attributes_clip_and_snapshot_execution() {
    SkiaExecutor executor;
    Bitmap source(2, 2);
    source.set_pixel(0, 0, Color::from_name("blue"));
    source.set_pixel(1, 0, Color::from_name("red"));
    source.set_pixel(0, 1, Color::from_name("white"));
    source.set_pixel(1, 1, Color::from_name("black"));
    ImageAttributes attributes;
    std::array<double, 25> matrix{};
    matrix[0] = matrix[6] = matrix[12] = matrix[18] = matrix[24] = 1.0;
    matrix[18] = 0.5;
    attributes.set_color_matrix(matrix);
    const ImageAttributesSnapshot::ColorRemap remap[] = {
        {Color::from_name("blue"), Color::from_name("yellow")},
    };
    attributes.set_remap_table(remap);

    GraphicsRecorder recorder;
    recorder.set_quality(SmoothingMode::anti_alias, InterpolationMode::nearest,
                         PixelOffsetMode::none, CompositingMode::source_copy,
                         CompositingQuality::high_quality);
    recorder.translate(4, 3);
    recorder.set_clip({0, 0, 4, 4});
    recorder.draw_image(source, {0, 0, 4, 4}, {0, 0, 2, 2}, attributes);
    source.set_pixel(0, 0, Color::from_name("lime"));

    Bitmap target(12, 10);
    CHECK(executor.execute(recorder, target));
    const Color retained_yellow = target.get_pixel(4, 3);
    CHECK(retained_yellow.red() > 240U && retained_yellow.green() > 240U &&
          retained_yellow.blue() < 8U && retained_yellow.alpha() == 128U);
    CHECK(target.get_pixel(8, 3).alpha() == 0U);

    GraphicsRecorder missing;
    ImageReference logical_only(99, 2, 2, PixelFormat::bgra32_premultiplied);
    missing.clear(Color::from_name("red"));
    missing.draw_image(logical_only, {0, 0, 2, 2}, {0, 0, 2, 2}, attributes);
    const ImageSnapshot before_failed_execution = target.snapshot();
    const std::uint64_t before_failed_checksum = checksum(before_failed_execution);
    const std::uint64_t before_failed_generation = target.generation();
    CHECK(executor.execute(missing, target).error == RasterError::missing_image_pixels);
    CHECK(target.generation() == before_failed_generation);
    CHECK(checksum(target.snapshot()) == before_failed_checksum);

    std::atomic<RasterError> foreign_error{RasterError::none};
    std::thread foreign(ExecuteSkiaOffThread(
        executor, recorder, target, foreign_error));
    foreign.join();
    CHECK(foreign_error.load() == RasterError::wrong_thread);
}

void texture_brush_tiles_and_mirrors_retained_pixels() {
    SkiaExecutor executor;
    Bitmap source(2, 1);
    source.set_pixel(0, 0, Color::from_name("blue"));
    source.set_pixel(1, 0, Color::from_name("red"));
    TextureBrush texture(source, WrapMode::tile_flip_x);

    GraphicsRecorder recorder;
    recorder.set_quality(SmoothingMode::none, InterpolationMode::nearest,
                         PixelOffsetMode::none, CompositingMode::source_copy,
                         CompositingQuality::high_speed);
    recorder.fill_rectangle(texture, {0.0, 0.0, 6.0, 2.0});
    source.set_pixel(0, 0, Color::from_name("lime"));

    Bitmap target(6, 2);
    CHECK(executor.execute(recorder, target));
    const std::array<std::uint32_t, 6> expected{
        Color::from_name("blue").argb(), Color::from_name("red").argb(),
        Color::from_name("red").argb(), Color::from_name("blue").argb(),
        Color::from_name("blue").argb(), Color::from_name("red").argb()};
    for (std::uint32_t x = 0; x < expected.size(); ++x) {
        CHECK(target.get_pixel(x, 0).argb() == expected[x]);
    }
}

// A radial gradient brush, plain and with a focus, clamped and repeated.
void radial_gradient_brush_rasterizes() {
    SkiaExecutor executor;
    GraphicsRecorder recorder;
    RadialGradientBrush plain({16, 16}, 8.0, Color::from_name("red"), Color::from_name("blue"));
    recorder.fill_rectangle(plain, {0, 0, 32, 32});
    RadialGradientBrush repeated({48, 16}, 8.0, Color::from_name("red"), Color::from_name("blue"), WrapMode::tile);
    recorder.fill_rectangle(repeated, {32, 0, 32, 32});
    RadialGradientBrush focal({16, 48}, 8.0, Color::from_name("red"), Color::from_name("blue"));
    focal.set_focus({12, 48});
    recorder.fill_rectangle(focal, {0, 32, 32, 32});
    Bitmap target(64, 64);
    const RasterResult result = executor.execute(recorder, target);
    CHECK(result);
    CHECK(result.commands_executed == 3U);
    // The centre is red; past the circle the clamp holds blue. The centre
    // pixel lies at t = 0.09, where linear light gives blue about 84.
    CHECK(target.get_pixel(16, 16).red() > 220U && target.get_pixel(16, 16).blue() < 100U);
    CHECK(target.get_pixel(29, 16).blue() > 240U && target.get_pixel(29, 16).red() < 15U);
    // Repeated, the colours start again past the circle: red-dominant
    // just beyond the radius, where the clamp gave blue.
    CHECK(target.get_pixel(57, 16).red() > target.get_pixel(57, 16).blue());
    // The focus is red, and the colours crowd towards the edge nearer it.
    CHECK(target.get_pixel(12, 48).red() > 180U && target.get_pixel(12, 48).red() > target.get_pixel(12, 48).blue());
    CHECK(target.get_pixel(9, 48).blue() > target.get_pixel(15, 48).blue());
}

// An elliptical radial gradient brush: 16 across and 4 down, so a point 12
// pixels right of the centre is still inside (t = 0.75) while one 6 pixels
// below is past the edge and takes the clamped edge colour.
void elliptical_radial_gradient_brush_rasterizes() {
    SkiaExecutor executor;
    GraphicsRecorder recorder;
    RadialGradientBrush ellipse({16, 16}, 8.0, Color::from_name("red"), Color::from_name("blue"));
    ellipse.set_radii(16.0, 4.0);
    recorder.fill_rectangle(ellipse, {0, 0, 32, 32});
    Bitmap target(32, 32);
    const RasterResult result = executor.execute(recorder, target);
    CHECK(result);
    // In linear light: the centre pixel (t = 0.13) has blue about 100, and
    // t = 0.78 has red about 129 and blue about 229, short of the clamp's 255.
    CHECK(target.get_pixel(16, 16).red() > 220U && target.get_pixel(16, 16).blue() < 115U);
    CHECK(target.get_pixel(28, 16).red() > 30U && target.get_pixel(28, 16).blue() < 245U);
    CHECK(target.get_pixel(16, 22).blue() > 240U && target.get_pixel(16, 22).red() < 15U);
    // Mirror images across both axes give the same colour: pixel centres
    // (8.5, 14.5) and (23.5, 17.5) lie 7.5 and 1.5 either side of (16, 16).
    CHECK(target.get_pixel(8, 14).argb() == target.get_pixel(23, 17).argb());
}

void transparent_png_channels_are_premultiplied() {
    constexpr std::array<std::uint8_t, 70> encoded{
        0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a,
        0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52,
        0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01,
        0x08, 0x06, 0x00, 0x00, 0x00, 0x1f, 0x15, 0xc4,
        0x89, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x44, 0x41,
        0x54, 0x78, 0x9c, 0x63, 0xf8, 0xf8, 0xf1, 0x23,
        0x03, 0x00, 0x08, 0x7e, 0x02, 0xd4, 0x4f, 0x05,
        0x2f, 0xd9, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45,
        0x4e, 0x44, 0xae, 0x42, 0x60, 0x82,
    };
    std::array<std::byte, encoded.size()> bytes{};
    for (std::size_t index = 0; index < encoded.size(); ++index) {
        bytes[index] = static_cast<std::byte>(encoded[index]);
    }
    SkiaExecutor executor;
    DecodeResult decoded = executor.decode_png(bytes);
    CHECK(decoded && (*decoded.bitmap).width() == 1U &&
          (*decoded.bitmap).height() == 1U);
    const ImageSnapshot snapshot = (*decoded.bitmap).snapshot();
    CHECK(snapshot.pixels().size() == 4U);
    CHECK(snapshot.pixels()[0] == std::byte{0} &&
          snapshot.pixels()[1] == std::byte{0} &&
          snapshot.pixels()[2] == std::byte{0} &&
          snapshot.pixels()[3] == std::byte{0});
}

void gradients_and_hatches_are_native_raster_commands() {
    SkiaExecutor executor;
    Bitmap target(48, 16);
    LinearGradientBrush linear({0, 0, 16, 16}, Color::from_name("red"),
                               Color::from_name("blue"), 0.0,
                               WrapMode::clamp);
    HatchBrush hatch(HatchStyle::diagonal_cross, Color::from_name("white"),
                     Color::from_name("black"));
    const PointF boundary[] = {{32, 0}, {48, 0}, {48, 16}, {32, 16}};
    PathGradientBrush radial(boundary);
    radial.set_center_point({40, 8});
    radial.set_center_color(Color::from_name("white"));
    const Color surround[] = {Color::from_name("black")};
    radial.set_surround_colors(surround);

    GraphicsRecorder recorder;
    recorder.fill_rectangle(linear, {0, 0, 16, 16});
    recorder.fill_rectangle(hatch, {16, 0, 16, 16});
    recorder.fill_rectangle(radial, {32, 0, 16, 16});
    CHECK(executor.execute(recorder, target));

    CHECK(target.get_pixel(1, 8).red() > target.get_pixel(1, 8).blue());
    CHECK(target.get_pixel(14, 8).blue() > target.get_pixel(14, 8).red());
    CHECK(target.get_pixel(16, 0).argb() != target.get_pixel(17, 0).argb() ||
          target.get_pixel(16, 1).argb() != target.get_pixel(17, 1).argb());
    const Color center = target.get_pixel(40, 8);
    const Color edge = target.get_pixel(47, 8);
    CHECK(center.red() > edge.red());
}

// A hatch brush with a translucent colour draws it premultiplied
// (A-gf-core-09-F3): a transparent white background (System.Drawing's
// Color.Transparent) leaves black black, and the opaque red line draws.
void translucent_hatch_colours_are_premultiplied() {
    SkiaExecutor executor;
    Bitmap target(8, 8);
    HatchBrush hatch(HatchStyle::horizontal, Color::from_name("red"), Color::from_argb(0x00FFFFFFU));
    GraphicsRecorder recorder;
    recorder.set_quality(SmoothingMode::none, InterpolationMode::nearest,
                         PixelOffsetMode::none, CompositingMode::source_over,
                         CompositingQuality::high_speed);
    recorder.clear(Color::from_name("black"));
    recorder.fill_rectangle(hatch, {0, 0, 8, 8});
    CHECK(executor.execute(recorder, target));
    CHECK(target.get_pixel(1, 0).argb() == Color::from_name("black").argb());
    CHECK(target.get_pixel(1, 3).argb() == Color::from_name("red").argb());
}

// A gradient brush whose geometry stx_skia refuses (bounds wider than float can
// hold, so an end point is infinite) fails its command with invalid_argument and
// leaves the target untouched, instead of filling with the paint's plain color.
void refused_gradient_fails_without_drawing() {
    SkiaExecutor executor;
    Bitmap target(8, 8);
    target.set_pixel(3, 3, Color::from_name("lime"));
    const ImageSnapshot before = target.snapshot();
    const std::uint64_t before_checksum = checksum(before);
    const std::uint64_t before_generation = target.generation();

    LinearGradientBrush overflowing({0, 0, 1e39, 8}, Color::from_name("red"),
                                    Color::from_name("blue"), 0.0, WrapMode::clamp);
    GraphicsRecorder recorder;
    recorder.fill_rectangle(overflowing, {0, 0, 8, 8});
    const RasterResult refused = executor.execute(recorder, target);
    CHECK(refused.error == RasterError::invalid_argument);
    CHECK(refused.commands_executed == 0U);
    CHECK(target.generation() == before_generation);
    CHECK(checksum(target.snapshot()) == before_checksum);
}

// A pen whose dash pattern stx_skia refuses (an entry wider than float can hold)
// fails its command with invalid_argument and leaves the target untouched,
// instead of drawing a solid line.
void refused_dash_fails_without_drawing() {
    SkiaExecutor executor;
    Bitmap target(8, 8);
    target.set_pixel(3, 3, Color::from_name("lime"));
    const std::uint64_t before_checksum = checksum(target.snapshot());
    const std::uint64_t before_generation = target.generation();

    Pen overflowing(Color::from_name("blue"), 2.0);
    const double pattern[] = {1e39, 1.0};
    overflowing.set_dash_pattern(pattern);
    GraphicsRecorder recorder;
    recorder.draw_line(overflowing, {0, 4}, {8, 4});
    const RasterResult refused = executor.execute(recorder, target);
    CHECK(refused.error == RasterError::invalid_argument);
    CHECK(refused.commands_executed == 0U);
    CHECK(target.generation() == before_generation);
    CHECK(checksum(target.snapshot()) == before_checksum);
}

// The drawing-primitives commands as native raster work: each mark lands in
// its own region of one target, sampled at interior pixels.
void batched_marks_brushes_grid_and_proportion_rasterize() {
    SkiaExecutor executor;
    Bitmap target(64, 64);
    Pen green(Color::from_name("lime"), 4.0);
    green.set_line_join(LineJoin::round, 4.0);
    SolidBrush red(Color::from_name("red"));
    SolidBrush blue(Color::from_name("blue"));
    Pen thin_blue(Color::from_name("blue"), 2.0);
    Pen square_cap(Color::from_name("blue"), 4.0);
    square_cap.set_line_cap(LineCap::square);
    Pen flat_cap(Color::from_name("blue"), 4.0);

    GraphicsRecorder recorder;
    const PointF polyline[] = {{2, 4}, {16, 4}, {30, 4}};
    recorder.draw_lines(green, polyline);
    const RectF rects[] = {{0, 8, 4, 4}, {8, 8, 4, 4}};
    recorder.fill_rectangles(red, rects);
    const PointF segments[] = {{0, 20}, {10, 20}, {20, 20}, {30, 20}};
    recorder.draw_line_segments(thin_blue, segments);
    MarkerStyle marker;
    marker.shape = MarkerShape::square;
    marker.size = 6.0;
    marker.fill = Color::from_name("red");
    marker.edge = Color::empty();
    marker.edge_width = 0.0;
    const PointF centers[] = {{40, 5}, {52, 5}};
    recorder.draw_markers(centers, marker);
    ConicGradientBrush conic({40, 24}, 0.0, Color::from_name("red"), Color::from_name("blue"));
    recorder.fill_rectangle(conic, {32, 16, 16, 16});
    CheckerBrush checker(4.0, Color::from_name("white"), Color::from_name("black"));
    recorder.fill_rectangle(checker, {0, 32, 16, 16});
    GridPatternStyle grid;
    grid.origin = PointF{16, 32};
    grid.spacing = 8.0;
    grid.major_every = 2U;
    grid.minor = Color::from_name("lime");
    grid.major = Color::from_name("red");
    grid.line_width = 2.0;
    recorder.fill_grid_pattern({16, 32, 32, 16}, grid);
    recorder.fill_proportion(blue, {0, 52, 40, 10}, CornerRadii{5, 5, 5, 5}, 0.5, FillDirection::left_to_right);
    const PointF capped[] = {{50, 40}, {56, 40}};
    recorder.draw_line_segments(square_cap, capped);
    const PointF flat[] = {{50, 46}, {56, 46}};
    recorder.draw_line_segments(flat_cap, flat);
    const RasterResult result = executor.execute(recorder, target);
    CHECK(result);
    CHECK(result.commands_executed == 10U);

    CHECK(target.get_pixel(16, 4).green() > 200U);
    CHECK(target.get_pixel(16, 10).alpha() == 0U);
    CHECK(target.get_pixel(2, 10).red() > 200U);
    CHECK(target.get_pixel(6, 10).alpha() == 0U);
    CHECK(target.get_pixel(10, 10).red() > 200U);
    CHECK(target.get_pixel(5, 20).blue() > 200U);
    CHECK(target.get_pixel(15, 20).alpha() == 0U);
    CHECK(target.get_pixel(25, 20).blue() > 200U);
    CHECK(target.get_pixel(40, 5).red() > 200U);
    CHECK(target.get_pixel(46, 5).alpha() == 0U);
    CHECK(target.get_pixel(52, 5).red() > 200U);
    // Just clockwise of the start angle the sweep is still red; just
    // anticlockwise of it, one turn later, it has reached blue.
    CHECK(target.get_pixel(46, 25).red() > target.get_pixel(46, 25).blue());
    CHECK(target.get_pixel(46, 22).blue() > target.get_pixel(46, 22).red());
    // A first (white) cell's corner sits at the origin: cells alternate
    // every 4 units in both directions.
    CHECK(target.get_pixel(1, 33).red() == 255U);
    CHECK(target.get_pixel(5, 33).red() == 0U);
    CHECK(target.get_pixel(5, 33).alpha() == 255U);
    CHECK(target.get_pixel(5, 37).red() == 255U);
    // Minor line through x = 24, major through x = 32, nothing between.
    CHECK(target.get_pixel(24, 36).green() > 200U);
    CHECK(target.get_pixel(24, 36).red() < 50U);
    CHECK(target.get_pixel(32, 36).red() > 200U);
    CHECK(target.get_pixel(28, 36).alpha() == 0U);
    // Half the track filled from the left, the rounded corner left clear.
    CHECK(target.get_pixel(10, 57).blue() > 200U);
    CHECK(target.get_pixel(30, 57).alpha() == 0U);
    CHECK(target.get_pixel(0, 52).alpha() < 128U);
    // A square cap reaches half the width beyond the end; a flat one stops.
    CHECK(target.get_pixel(57, 40).blue() > 200U);
    CHECK(target.get_pixel(57, 46).alpha() == 0U);
}

// Text over a fill draws in the on-fill colour inside the fill and the
// plain colour outside, with the two parts meeting at the fill's edge.
void text_over_fill_splits_at_the_fill_edge() {
    SkiaExecutor executor;
    const std::vector<std::byte> font_bytes = read_file(GUI_DRAWING_TEST_FONT);
    CHECK(executor.register_typeface("Portsmouth Rapids", font_bytes));
    const Font font("Portsmouth Rapids", 24.0, FontStyle::regular, GraphicsUnit::pixel);
    Bitmap target(120, 40);
    SolidBrush black(Color::from_name("black"));
    SolidBrush white(Color::from_name("white"));
    GraphicsRecorder recorder;
    recorder.clear(Color::from_name("gray"));
    recorder.draw_string_over_fill("HHHHHHHH", font, black, white, {2, 4}, StringFormat(), {0, 0, 60, 40});
    CHECK(executor.execute(recorder, target));
    std::uint32_t light_left = 0U;
    std::uint32_t dark_right = 0U;
    std::uint32_t light_right = 0U;
    for (std::uint32_t y = 0; y < target.height(); ++y) {
        for (std::uint32_t x = 0; x < target.width(); ++x) {
            const std::uint8_t red_channel = target.get_pixel(x, y).red();
            const bool left = x < 60U;
            light_left += left && red_channel > 200U ? 1U : 0U;
            light_right += !left && red_channel > 200U ? 1U : 0U;
            dark_right += !left && red_channel < 60U ? 1U : 0U;
        }
    }
    CHECK(light_left > 0U);
    CHECK(dark_right > 0U);
    CHECK(light_right == 0U);
}

void connected_line_figures_fill_as_one_contour() {
    SkiaExecutor executor;
    Bitmap target(20, 20);
    SolidBrush green(Color::from_name("lime"));
    GraphicsPath path(FillMode::winding);
    path.add_line({2, 2}, {17, 2});
    path.add_line({17, 2}, {17, 17});
    path.add_line({17, 17}, {2, 17});
    path.close_figure();

    GraphicsRecorder recorder;
    recorder.fill_path(green, path);
    CHECK(executor.execute(recorder, target));
    CHECK(target.get_pixel(10, 10).green() > 240U);
    CHECK(target.get_pixel(10, 10).alpha() == 255U);
    CHECK(target.get_pixel(0, 0).alpha() == 0U);
}

void quadratic_bezier_polygon_and_pie_paths_rasterize() {
    SkiaExecutor executor;
    Bitmap target(64, 40);
    SolidBrush green(Color::from_name("lime"));
    SolidBrush blue(Color::from_name("blue"));

    GraphicsPath curved(FillMode::winding);
    curved.start_figure();
    curved.add_line({2, 20}, {2, 12});
    curved.add_quadratic({2, 12}, {10, 2}, {18, 12});
    curved.add_bezier({18, 12}, {22, 2}, {30, 2}, {34, 12});
    curved.add_line({34, 12}, {34, 28});
    curved.add_line({34, 28}, {2, 28});
    curved.close_figure();

    GraphicsPath primitives;
    const PointF triangle[] = {{40, 4}, {60, 4}, {50, 18}};
    primitives.add_polygon(triangle);
    primitives.add_pie({40, 18, 20, 20}, 180.0, 180.0);

    GraphicsRecorder recorder;
    recorder.fill_path(green, curved);
    recorder.fill_path(blue, primitives);
    CHECK(executor.execute(recorder, target));
    CHECK(target.get_pixel(16, 20).green() > 240U);
    CHECK(target.get_pixel(50, 10).blue() > 240U);
    CHECK(target.get_pixel(50, 24).blue() > 240U);
    CHECK(target.get_pixel(0, 0).alpha() == 0U);
}

// Sum of darkness on a white target: 255 - red per pixel.
std::uint64_t ink(const Bitmap& bitmap) {
    std::uint64_t total = 0;
    for (std::uint32_t y = 0; y < bitmap.height(); ++y) {
        for (std::uint32_t x = 0; x < bitmap.width(); ++x) total += 255U - bitmap.get_pixel(x, y).red();
    }
    return total;
}

std::uint64_t draw_ink(SkiaExecutor& executor, const Font& font, const Matrix& transform) {
    Bitmap target(200, 200);
    GraphicsRecorder recorder;
    recorder.clear(Color::from_name("white"));
    recorder.set_transform(transform);
    recorder.draw_string("Hamburgefonstiv", font, SolidBrush(Color::from_name("black")), {0, 0}, StringFormat());
    CHECK(executor.execute(recorder, target));
    return ink(target);
}

// ADR-004 phase 5: draw_string and measure_string use the shared text engine
// (over STXlib's glyphs) and compositor, so their pixels are the same on every host.
void text_uses_the_shared_engine() {
    SkiaExecutor executor;
    const std::vector<std::byte> regular = read_file(GUI_DRAWING_TEST_FONT);
    CHECK(executor.register_typeface("Portsmouth Rapids", regular));
    const Font font("Portsmouth Rapids", 16.0, FontStyle::regular, GraphicsUnit::pixel);
    const Font bold("Portsmouth Rapids", 16.0, FontStyle::bold, GraphicsUnit::pixel);
    const Font italic("Portsmouth Rapids", 16.0, FontStyle::italic, GraphicsUnit::pixel);
    const Matrix shifted(1.0, 0.0, 0.0, 1.0, 20.0, 40.0);

    // Unhinted advances: the measured advance is linear in size.
    const Font large("Portsmouth Rapids", 32.0, FontStyle::regular, GraphicsUnit::pixel);
    const SizeF small_size = executor.measure_string("Hamburgefonstiv", font.snapshot(), StringFormat().snapshot());
    const SizeF large_size = executor.measure_string("Hamburgefonstiv", large.snapshot(), StringFormat().snapshot());
    const double small_advance = small_size.width - 2.0 * 16.0 / 6.0;
    const double large_advance = large_size.width - 2.0 * 32.0 / 6.0;
    CHECK(small_advance > 50.0 && std::abs(large_advance - 2.0 * small_advance) < 1e-3);
    CHECK(large_size.height > small_size.height * 1.9 && large_size.height < small_size.height * 2.1);

    // Synthesized bold thickens, italic shears; neither changes advances.
    const std::uint64_t plain_ink = draw_ink(executor, font, shifted);
    const std::uint64_t bold_ink = draw_ink(executor, bold, shifted);
    CHECK(bold_ink > plain_ink + plain_ink / 8U);
    const std::uint64_t italic_ink = draw_ink(executor, italic, shifted);
    CHECK(italic_ink * 100U > plain_ink * 94U && italic_ink * 100U < plain_ink * 106U);
    CHECK(executor.measure_string("Hamburgefonstiv", bold.snapshot(), StringFormat().snapshot()).width == small_size.width);

    // A quarter turn keeps the ink; rotated text is unhinted.
    const std::uint64_t turned_ink = draw_ink(executor, font, Matrix(0.0, 1.0, -1.0, 0.0, 120.0, 10.0));
    CHECK(turned_ink * 100U > plain_ink * 92U && turned_ink * 100U < plain_ink * 108U);

    // A registered bold face replaces synthesis.
    SkiaExecutor faced;
    CHECK(faced.register_typeface("Portsmouth Rapids", regular));
    CHECK(faced.register_typeface("Portsmouth Rapids", read_file(GUI_DRAWING_TEST_BOLD_FONT), 1U));
    CHECK(draw_ink(faced, bold, shifted) != bold_ink);
    CHECK(draw_ink(faced, font, shifted) == plain_ink);

    // One scene with every text path, hashed. The hash is the same on every
    // platform (ADR-004). Since text shapes and measures through STXlib
    // (5de07b996) it was produced on Linux x64 and arm64 (CI at #483
    // 08db4966c); macOS arm64 is to confirm it.
    Bitmap target(160, 96);
    GraphicsRecorder recorder;
    recorder.clear(Color::from_name("white"));
    recorder.draw_string("Plain 0123", font, SolidBrush(Color::from_name("black")), {2.25, 1.5}, StringFormat());
    recorder.draw_string("Bold", bold, SolidBrush(Color::from_argb(160, 0, 0, 255)), {2, 22}, StringFormat());
    recorder.draw_string("Italic", italic, SolidBrush(Color::from_name("red")), {60, 22}, StringFormat());
    StringFormat centred;
    centred.set_alignment(StringAlignment::center);
    recorder.draw_string("Two\nlines", font, SolidBrush(Color::from_name("black")), {80, 40}, centred);
    recorder.set_clip({120, 30, 20, 30});
    recorder.draw_string("Clip", large, SolidBrush(Color::from_name("green")), {110, 30}, StringFormat());
    recorder.reset_clip();
    recorder.set_quality(SmoothingMode::default_mode, InterpolationMode::default_mode, PixelOffsetMode::default_mode,
                         CompositingMode::source_copy, CompositingQuality::default_mode);
    recorder.draw_string("Copy", font, SolidBrush(Color::from_argb(128, 255, 0, 0)), {2, 76}, StringFormat());
    recorder.set_quality(SmoothingMode::default_mode, InterpolationMode::default_mode, PixelOffsetMode::default_mode,
                         CompositingMode::source_over, CompositingQuality::default_mode);
    recorder.set_transform(Matrix(0.8660254, 0.5, -0.5, 0.8660254, 100.0, 60.0));
    recorder.draw_string("Turn", font, SolidBrush(Color::from_name("black")), {0, 0}, StringFormat());
    CHECK(executor.execute(recorder, target));
    const std::uint64_t scene = checksum(target.snapshot());
    std::cout << "text scene " << std::hex << scene << std::dec << '\n';
    if (const char* path = std::getenv("GUI_DRAWING_TEXT_PNG"); path != nullptr) {
        const std::vector<std::byte> png = executor.encode_png(target);
        std::ofstream output(path, std::ios::binary);
        output.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    }
    if (std::getenv("GUI_DRAWING_TEXT_PRINT") == nullptr) CHECK(scene == UINT64_C(0x64066c51435b3723));
}

// Stage F: a registered italic face draws unsheared, and an alias draws
// one family's requests with another's faces.
void italic_faces_and_aliases_draw_registered_faces() {
    const std::vector<std::byte> regular = read_file(GUI_DRAWING_TEST_FONT);
    const std::vector<std::byte> italic_face = read_file(GUI_DRAWING_TEST_ITALIC_FONT);
    const Font font("Portsmouth Rapids", 16.0, FontStyle::regular, GraphicsUnit::pixel);
    const Font italic("Portsmouth Rapids", 16.0, FontStyle::italic, GraphicsUnit::pixel);
    const Font aliased("Arial", 16.0, FontStyle::regular, GraphicsUnit::pixel);
    const Matrix shifted(1.0, 0.0, 0.0, 1.0, 20.0, 40.0);

    SkiaExecutor sheared;
    CHECK(sheared.register_typeface("Portsmouth Rapids", regular));
    SkiaExecutor faced;
    CHECK(faced.register_typeface("Portsmouth Rapids", regular));
    CHECK(faced.register_typeface("Portsmouth Rapids", italic_face, 2U));
    CHECK(draw_ink(faced, font, shifted) == draw_ink(sheared, font, shifted));
    CHECK(draw_ink(faced, italic, shifted) != draw_ink(sheared, italic, shifted));

    CHECK(!faced.alias_family("Arial", "GUI Forms Absent Family"));
    CHECK(faced.alias_family("Arial", "Portsmouth Rapids"));
    CHECK(draw_ink(faced, aliased, shifted) == draw_ink(faced, font, shifted));
    const StringFormat format;
    CHECK(faced.measure_string("Hamburgefonstiv", aliased.snapshot(), format.snapshot()).width ==
          faced.measure_string("Hamburgefonstiv", font.snapshot(), format.snapshot()).width);
    // One registry (cp32): a registry family is one family whatever the case of its name, and
    // an unknown name falls back to the registry's Portsmouth Rapids.
    const Font shouted("PORTSMOUTH RAPIDS", 16.0, FontStyle::regular, GraphicsUnit::pixel);
    const Font unknown("GUI Forms Absent Family", 16.0, FontStyle::regular, GraphicsUnit::pixel);
    CHECK(draw_ink(faced, shouted, shifted) == draw_ink(faced, font, shifted));
    CHECK(draw_ink(faced, unknown, shifted) == draw_ink(faced, font, shifted));
}

#if defined(__APPLE__)
// ADR-004 phase 7 and stage F: the raster module asks CoreText for a family
// the substitution table does not map, with the family name mandatory, since
// Skia has no font backend. An absent family has no bytes rather than a
// CoreText substitute. Helvetica ships with every macOS and has a real bold
// face, whose advances are wider; synthesized bold keeps advances.
void installed_families_are_located_through_core_text() {
    constexpr std::size_t maximum_bytes = 64U * 1024U * 1024U;
    CHECK(!gui_drawing::render::core_text_font_bytes("GUI Forms Absent Family", false, maximum_bytes));
    const std::optional<std::vector<std::byte>> located_regular =
        gui_drawing::render::core_text_font_bytes("Helvetica", false, maximum_bytes);
    const std::optional<std::vector<std::byte>> located_bold =
        gui_drawing::render::core_text_font_bytes("Helvetica", true, maximum_bytes);
    CHECK(located_regular && located_bold);
    SkiaExecutor executor;
    CHECK(executor.register_typeface("Portsmouth Rapids", read_file(GUI_DRAWING_TEST_FONT)));
    CHECK(executor.register_typeface("Helvetica", *located_regular, 0U));
    CHECK(executor.register_typeface("Helvetica", *located_bold, 1U));
    const StringFormat format;
    const Font fallback("Portsmouth Rapids", 16.0, FontStyle::regular, GraphicsUnit::pixel);
    const Font missing("GUI Forms Absent Family", 16.0, FontStyle::regular, GraphicsUnit::pixel);
    const Font helvetica("Helvetica", 16.0, FontStyle::regular, GraphicsUnit::pixel);
    const Font helvetica_bold("Helvetica", 16.0, FontStyle::bold, GraphicsUnit::pixel);
    const double fallback_width = executor.measure_string("Hamburgefonstiv", fallback.snapshot(), format.snapshot()).width;
    const double missing_width = executor.measure_string("Hamburgefonstiv", missing.snapshot(), format.snapshot()).width;
    const double regular_width = executor.measure_string("Hamburgefonstiv", helvetica.snapshot(), format.snapshot()).width;
    const double bold_width = executor.measure_string("Hamburgefonstiv", helvetica_bold.snapshot(), format.snapshot()).width;
    CHECK(missing_width == fallback_width);
    CHECK(regular_width != fallback_width);
    CHECK(bold_width > regular_width);
    CHECK(draw_ink(executor, helvetica, Matrix(1.0, 0.0, 0.0, 1.0, 20.0, 40.0)) > 0U);
}
#endif

} // namespace


// -- canvas state, owned targets and the image row copy --------------------------------

// What the state steps draw with.
struct StateStepTools final {
    SolidBrush red{Color::from_name("red")};
    SolidBrush translucent{Color::from_argb(128U, 20U, 90U, 200U)};
    Pen blue{Color::from_name("blue"), 2.0};
    Pen thin{Color::from_argb(200U, 10U, 160U, 40U), 1.0};
    GraphicsPath path{FillMode::winding};
    Bitmap image{12U, 8U};
    Bitmap opaque_image{12U, 8U};
    ImageAttributes attributes;
    MarkerStyle marker;
    GridPatternStyle grid;
};

void prepare_state_step_tools(StateStepTools& tools) {
    tools.path.add_rectangle({30, 30, 14, 10});
    tools.path.add_ellipse({34, 33, 9, 9});
    for (std::uint32_t y = 0U; y < 8U; ++y) {
        for (std::uint32_t x = 0U; x < 12U; ++x) {
            const std::uint8_t alpha = static_cast<std::uint8_t>(80U + (x * 13U + y * 7U) % 176U);
            tools.image.set_pixel(x, y, Color::from_argb(alpha, static_cast<std::uint8_t>(x * 20U),
                                                         static_cast<std::uint8_t>(y * 30U), 90U));
            tools.opaque_image.set_pixel(x, y, Color::from_argb(255U, static_cast<std::uint8_t>(x * 21U),
                                                                static_cast<std::uint8_t>(y * 31U), 140U));
        }
    }
    tools.marker.shape = MarkerShape::square;
    tools.marker.size = 5.0;
    tools.marker.fill = Color::from_name("red");
    tools.marker.edge = Color::from_name("blue");
    tools.marker.edge_width = 1.0;
    tools.grid.origin = PointF{2, 2};
    tools.grid.spacing = 6.0;
    tools.grid.major_every = 2U;
    tools.grid.minor = Color::from_name("lime");
    tools.grid.major = Color::from_argb(160U, 255U, 0U, 0U);
    tools.grid.line_width = 1.0;
}

// The steps of state_is_set_only_where_it_changes: one command kind each,
// under a state that repeats from one step to the next (no clip or one of
// two clips, a translation of 0 or 3), so that consecutive commands share
// their clip, their transform, both or neither. Each step sets its whole
// state, so that it draws alike in a list of its own.
constexpr std::size_t state_steps = 17U;

void record_state_step(GraphicsRecorder& recorder, std::size_t step, const StateStepTools& tools) {
    recorder.set_transform(Matrix(1.0, 0.0, 0.0, 1.0, 0.0, 0.0));
    recorder.reset_clip();
    const bool first_clip = (step / 2U) % 2U == 0U;
    if (step % 3U != 0U) recorder.set_clip(first_clip ? RectF{4, 2, 50, 40} : RectF{10, 6, 44, 50});
    recorder.translate(first_clip ? 0.0 : 3.0, 0.0);
    const PointF triangle[] = {{6, 30}, {26, 34}, {14, 50}};
    const PointF polyline[] = {{2, 44}, {20, 40}, {40, 56}, {60, 44}};
    const RectF rects[] = {{40, 4, 6, 5}, {48, 10, 5, 7}, {52, 2, 8, 3}};
    const PointF segments[] = {{2, 2}, {60, 60}, {60, 2}, {2, 60}};
    const PointF centres[] = {{12, 12}, {30, 20}, {50, 50}};
    switch (step) {
    case 0U: recorder.clear(Color::from_argb(255U, 236U, 238U, 242U)); break;
    case 1U: recorder.fill_rectangle(tools.red, {6, 4, 20, 12}); break;
    case 2U: recorder.draw_rectangle(tools.blue, {8, 8, 30, 20}); break;
    case 3U: recorder.draw_line(tools.thin, {0, 0}, {60, 50}); break;
    case 4U: recorder.draw_ellipse(tools.blue, {20, 10, 30, 18}); break;
    case 5U: recorder.fill_ellipse(tools.translucent, {4, 20, 26, 22}); break;
    case 6U: recorder.fill_polygon(tools.red, triangle, FillMode::winding); break;
    case 7U: recorder.draw_path(tools.thin, tools.path); break;
    case 8U: recorder.fill_path(tools.translucent, tools.path); break;
    case 9U: recorder.draw_image(tools.image, {30, 2, 24, 16}, {0, 0, 12, 8}, tools.attributes); break;
    case 10U: recorder.draw_image(tools.opaque_image, {5, 40, 12, 8}, {0, 0, 12, 8}, tools.attributes); break;
    case 11U: recorder.draw_lines(tools.blue, polyline); break;
    case 12U: recorder.fill_rectangles(tools.translucent, rects); break;
    case 13U: recorder.draw_line_segments(tools.thin, segments); break;
    case 14U: recorder.draw_markers(centres, tools.marker); break;
    case 15U: recorder.fill_grid_pattern({20, 20, 30, 30}, tools.grid); break;
    default: recorder.fill_proportion(tools.red, {4, 50, 40, 10}, CornerRadii{5, 5, 5, 5}, 0.6,
                                      FillDirection::left_to_right); break;
    }
}

bool same_pixels(const Bitmap& first, const Bitmap& second) {
    const ImageSnapshot left = first.snapshot();
    const ImageSnapshot right = second.snapshot();
    const std::span<const std::byte> left_pixels = left.pixels();
    const std::span<const std::byte> right_pixels = right.pixels();
    const bool same = left_pixels.size() == right_pixels.size() &&
                      std::equal(left_pixels.begin(), left_pixels.end(), right_pixels.begin());
    return same;
}

// The executor sets the canvas state only where a command's differs from
// the command before's. Every command kind, drawn after the step before it
// in one list, gives the bytes of the two drawn each in a list of its own
// (each list starts from a fresh canvas state); so does the whole list.
// The same list on a borrowed target gives the same bytes as on an owned
// one: both are drawn in place.
void state_is_set_only_where_it_changes() {
    SkiaExecutor executor;
    StateStepTools tools;
    prepare_state_step_tools(tools);
    for (std::size_t step = 1U; step < state_steps; ++step) {
        GraphicsRecorder pair;
        record_state_step(pair, step - 1U, tools);
        record_state_step(pair, step, tools);
        Bitmap together(64U, 64U);
        CHECK(executor.execute(pair, together));
        Bitmap apart(64U, 64U);
        GraphicsRecorder before;
        record_state_step(before, step - 1U, tools);
        GraphicsRecorder alone;
        record_state_step(alone, step, tools);
        CHECK(executor.execute(before, apart));
        CHECK(executor.execute(alone, apart));
        if (!same_pixels(together, apart)) {
            std::cerr << "state step " << step << " differs when its state is kept\n";
            CHECK(false);
        }
    }
    GraphicsRecorder whole;
    for (std::size_t step = 0U; step < state_steps; ++step) record_state_step(whole, step, tools);
    Bitmap together(64U, 64U);
    CHECK(executor.execute(whole, together));
    Bitmap apart(64U, 64U);
    for (std::size_t step = 0U; step < state_steps; ++step) {
        GraphicsRecorder alone;
        record_state_step(alone, step, tools);
        CHECK(executor.execute(alone, apart));
    }
    CHECK(same_pixels(together, apart));
    std::vector<std::uint32_t> memory(64U * 64U, 0U);
    const std::unique_ptr<Bitmap> borrowed =
        Bitmap::borrow(64U, 64U, 64U * 4U, reinterpret_cast<std::byte*>(memory.data()));
    CHECK(executor.execute(whole, *borrowed));
    CHECK(same_pixels(together, *borrowed));
}

// An opaque image drawn at its own size under an integer translation and a
// whole-pixel clip is its source rows, placed and clipped (the executor
// copies them instead of drawing): every target pixel is checked, partly
// off the target too. A failed list leaves an owned target untouched even
// after commands that would have drawn.
void opaque_image_draws_as_row_copy() {
    SkiaExecutor executor;
    Bitmap source(40U, 20U);
    for (std::uint32_t y = 0U; y < 20U; ++y) {
        for (std::uint32_t x = 0U; x < 40U; ++x) {
            source.set_pixel(x, y, Color::from_argb(255U, static_cast<std::uint8_t>(x * 6U),
                                                    static_cast<std::uint8_t>(y * 12U),
                                                    static_cast<std::uint8_t>((x * y) % 256U)));
        }
    }
    const ImageAttributes attributes;
    constexpr std::array<std::array<double, 2>, 2> moves{{{5.0, 7.0}, {-9.0, 31.0}}};
    for (const std::array<double, 2>& move : moves) {
        Bitmap target(64U, 48U);
        GraphicsRecorder recorder;
        recorder.set_clip({8, 9, 30, 40});
        recorder.translate(move[0], move[1]);
        recorder.draw_image(source, {2, 3, 40, 20}, {0, 0, 40, 20}, attributes);
        CHECK(executor.execute(recorder, target));
        const std::int64_t left = 2 + static_cast<std::int64_t>(move[0]);
        const std::int64_t top = 3 + static_cast<std::int64_t>(move[1]);
        for (std::uint32_t y = 0U; y < 48U; ++y) {
            for (std::uint32_t x = 0U; x < 64U; ++x) {
                const std::int64_t column = static_cast<std::int64_t>(x) - left;
                const std::int64_t row = static_cast<std::int64_t>(y) - top;
                const bool clipped_in = x >= 8U && x < 38U && y >= 9U && y < 49U;
                const bool covered = column >= 0 && row >= 0 && column < 40 && row < 20;
                const Color drawn = target.get_pixel(x, y);
                if (!(clipped_in && covered)) {
                    CHECK(drawn.alpha() == 0U);
                    continue;
                }
                const Color expected =
                    source.get_pixel(static_cast<std::uint32_t>(column), static_cast<std::uint32_t>(row));
                CHECK(drawn.argb() == expected.argb());
            }
        }
    }
    Bitmap target(16U, 16U);
    const std::uint64_t before_checksum = checksum(target.snapshot());
    const std::uint64_t before_generation = target.generation();
    GraphicsRecorder failing;
    failing.clear(Color::from_name("red"));
    failing.draw_image(source, {0, 0, 16, 16}, {0, 0, 16, 16}, attributes);
    LinearGradientBrush overflowing({0, 0, 1e39, 8}, Color::from_name("red"), Color::from_name("blue"), 0.0,
                                    WrapMode::clamp);
    failing.fill_rectangle(overflowing, {0, 0, 8, 8});
    const RasterResult refused = executor.execute(failing, target);
    CHECK(refused.error == RasterError::invalid_argument);
    CHECK(refused.commands_executed == 2U);
    CHECK(target.generation() == before_generation);
    CHECK(checksum(target.snapshot()) == before_checksum);
}

// The ink's bounding box: the columns and rows holding any non-white pixel,
// as {x, y, width, height}, or all zero for a blank bitmap.
RectF ink_box(const Bitmap& bitmap) {
    std::uint32_t left = bitmap.width();
    std::uint32_t top = bitmap.height();
    std::uint32_t right = 0U;
    std::uint32_t bottom = 0U;
    for (std::uint32_t y = 0; y < bitmap.height(); ++y) {
        for (std::uint32_t x = 0; x < bitmap.width(); ++x) {
            if (bitmap.get_pixel(x, y).red() == 255U) continue;
            left = std::min(left, x);
            top = std::min(top, y);
            right = std::max(right, x + 1U);
            bottom = std::max(bottom, y + 1U);
        }
    }
    if (right == 0U) return {};
    const RectF box{static_cast<double>(left), static_cast<double>(top), static_cast<double>(right - left),
                    static_cast<double>(bottom - top)};
    return box;
}

RectF laid_out_ink(SkiaExecutor& executor, const Font& font, std::string_view text, RectF layout,
                   const StringFormat& format) {
    Bitmap target(240, 80);
    GraphicsRecorder recorder;
    recorder.clear(Color::from_name("white"));
    recorder.draw_string_in_rect(text, font, SolidBrush(Color::from_name("black")), layout, format);
    CHECK(executor.execute(recorder, target));
    return ink_box(target);
}

// gd_* ABI 0.5 (the flame graph demonstrator's D2): a string laid out in a
// box is aligned in it, trimmed to it and clipped to it.
void laid_out_text_aligns_trims_and_clips() {
    SkiaExecutor executor;
    CHECK(executor.register_typeface("Portsmouth Rapids", read_file(GUI_DRAWING_TEST_FONT)));
    const Font font("Portsmouth Rapids", 16.0, FontStyle::regular, GraphicsUnit::pixel);
    const RectF wide{20, 10, 200, 40};
    StringFormat near;
    const RectF at_near = laid_out_ink(executor, font, "Name", wide, near);
    StringFormat far;
    far.set_alignment(StringAlignment::end);
    far.set_line_alignment(StringAlignment::end);
    const RectF at_far = laid_out_ink(executor, font, "Name", wide, far);
    CHECK(at_near.width > 0.0 && at_near.x >= 20.0 && at_near.x < 30.0);
    CHECK(at_far.x + at_far.width <= 220.0 && at_far.x + at_far.width > 205.0);
    CHECK(at_far.y > at_near.y);
    CHECK(std::abs(at_far.width - at_near.width) <= 1.0);

    // A narrow box: none clips at the box; the ellipsis trims inside it.
    const RectF narrow{20, 10, 50, 40};
    StringFormat clipped;
    const RectF cut = laid_out_ink(executor, font, "Hamburgefonstiv", narrow, clipped);
    CHECK(cut.x + cut.width <= 70.0);
    StringFormat trimmed;
    trimmed.set_trimming(StringTrimming::ellipsis_character);
    const RectF elided = laid_out_ink(executor, font, "Hamburgefonstiv", narrow, trimmed);
    CHECK(elided.width > 0.0 && elided.x + elided.width <= 70.0);
    // The no-clip flag lets an untrimmed line run past the box.
    StringFormat open;
    open.set_flags(UINT32_C(0x4000));
    const RectF run_on = laid_out_ink(executor, font, "Hamburgefonstiv", narrow, open);
    CHECK(run_on.x + run_on.width > 70.0);
}

// A bundled face registered from the embedded font pack (font pack stage 4)
// draws exactly what the same face read from its file draws; a name the
// pack does not hold registers nothing.
void bundled_faces_come_from_the_pack() {
    SkiaExecutor from_pack;
    CHECK(from_pack.register_bundled_typeface("Arimo", "Arimo-Regular.ttf"));
    CHECK(!from_pack.register_bundled_typeface("Arimo", "Wingdings.ttf"));
    SkiaExecutor from_file;
    const std::vector<std::byte> font = read_file(GUI_DRAWING_TEST_ARIMO_FONT);
    CHECK(from_file.register_typeface("Arimo", font));
    const Font face("Arimo", 14.0, FontStyle::regular);
    SolidBrush black(Color::from_name("black"));
    StringFormat format;
    GraphicsRecorder recorder;
    recorder.clear(Color::from_name("white"));
    recorder.draw_string("Arimo Hag", face, black, {2, 4}, format);
    Bitmap packed(96, 24);
    Bitmap filed(96, 24);
    CHECK(from_pack.execute(recorder, packed));
    CHECK(from_file.execute(recorder, filed));
    CHECK(checksum(packed.snapshot()) == checksum(filed.snapshot()));
    const Bitmap blank(96, 24);
    CHECK(checksum(packed.snapshot()) != checksum(blank.snapshot()));
}

// Shaded triangles (owner, 2026-11-17; GraphicsRecorder::fill_triangles).

// The recorder's quality with `smoothing` and source-over compositing.
void set_triangle_smoothing(GraphicsRecorder& recorder, SmoothingMode smoothing) {
    recorder.set_quality(smoothing, InterpolationMode::default_mode, PixelOffsetMode::default_mode,
                         CompositingMode::source_over, CompositingQuality::default_mode);
}

// The linear-light blend interpolate_linear_light gives `weight` of the way
// from `from` to `to`, as a drawing colour.
Color linear_light_mix(Color from, Color to, std::uint32_t weight) {
    const gui_forms::Color first{from.red(), from.green(), from.blue(), from.alpha()};
    const gui_forms::Color second{to.red(), to.green(), to.blue(), to.alpha()};
    const gui_forms::Color mixed = gui_forms::interpolate_linear_light(first, second, weight);
    return Color::from_argb(mixed.alpha, mixed.red, mixed.green, mixed.blue);
}

// One triangle drawn with hard edges on white, its corners at pixel
// centres, into a 64 by 64 bitmap.
std::uint64_t draw_hard_triangle(SkiaExecutor& executor, std::span<const PointF> points,
                                 std::span<const Color> colors, Bitmap& target) {
    GraphicsRecorder recorder;
    recorder.clear(Color::from_name("white"));
    set_triangle_smoothing(recorder, SmoothingMode::none);
    CHECK(recorder.fill_triangles(points, colors) == TriangleFillStatus::recorded);
    const RasterResult drawn = executor.execute(recorder, target);
    CHECK(drawn && drawn.commands_executed == 3U);
    return checksum(target.snapshot());
}

// A corner's pixel is the corner's colour exactly, an edge's midpoint the
// two corners' linear-light midpoint, whatever order or orientation the
// corners are given in.
void shaded_triangle_corners_and_midpoints_are_exact() {
    SkiaExecutor executor;
    const Color black = Color::from_argb(0xff000000U);
    const Color white = Color::from_argb(0xffffffffU);
    const Color red = Color::from_argb(0xffff0000U);
    // The top-left corner sits on a top edge and a left edge, so its
    // sample (the pixel centre) belongs to the triangle.
    const PointF points[] = {{10.5, 10.5}, {40.5, 10.5}, {10.5, 40.5}};
    const Color colors[] = {black, white, red};
    Bitmap first(64, 64);
    const std::uint64_t drawn = draw_hard_triangle(executor, points, colors, first);
    CHECK(first.get_pixel(10, 10) == black);
    const Color top_middle = linear_light_mix(black, white, gui_forms::linear_light_weight_one / 2U);
    const Color left_middle = linear_light_mix(black, red, gui_forms::linear_light_weight_one / 2U);
    CHECK(first.get_pixel(25, 10) == top_middle);
    CHECK(first.get_pixel(10, 25) == left_middle);
    // Linear light's midpoint of black and white is sRGB 188, not 128.
    CHECK(top_middle.red() >= 186U && top_middle.red() <= 190U);
    // Next to the other corners, nearly their colours.
    const Color near_white = first.get_pixel(38, 11);
    CHECK(near_white.red() > 220U && near_white.green() > 220U && near_white.blue() > 220U);
    const Color near_red = first.get_pixel(11, 38);
    CHECK(near_red.red() > 220U && near_red.green() < 80U && near_red.blue() < 80U);

    // The same triangle rotated in the list, and turned the other way.
    const PointF rotated[] = {{40.5, 10.5}, {10.5, 40.5}, {10.5, 10.5}};
    const Color rotated_colors[] = {white, red, black};
    Bitmap second(64, 64);
    CHECK(draw_hard_triangle(executor, rotated, rotated_colors, second) == drawn);
    const PointF reversed[] = {{10.5, 10.5}, {10.5, 40.5}, {40.5, 10.5}};
    const Color reversed_colors[] = {black, red, white};
    Bitmap third(64, 64);
    CHECK(draw_hard_triangle(executor, reversed, reversed_colors, third) == drawn);

    // A triangle whose corners lie on one line draws nothing.
    const PointF flat[] = {{10.5, 10.5}, {20.5, 20.5}, {30.5, 30.5}};
    Bitmap fourth(64, 64);
    draw_hard_triangle(executor, flat, colors, fourth);
    CHECK(fourth.get_pixel(20, 20) == white);
}

// A quad of two triangles in one translucent colour fills uniformly: no
// gap and no double coverage along the shared diagonal, with hard edges and
// with 16 samples a pixel.
void shaded_triangles_share_edges_without_seams() {
    SkiaExecutor executor;
    const Color tint = Color::from_argb(0x803366ccU);
    const PointF a{10.3, 10.7};
    const PointF b{50.2, 10.1};
    const PointF c{50.6, 39.6};
    const PointF d{10.1, 40.4};
    const PointF quad[] = {a, b, c, a, c, d};
    const std::vector<Color> colors(6U, tint);
    const SmoothingMode modes[] = {SmoothingMode::none, SmoothingMode::anti_alias};
    for (const SmoothingMode mode : modes) {
        Bitmap target(64, 64);
        GraphicsRecorder recorder;
        recorder.clear(Color::from_name("white"));
        set_triangle_smoothing(recorder, mode);
        CHECK(recorder.fill_triangles(quad, colors) == TriangleFillStatus::recorded);
        CHECK(executor.execute(recorder, target));
        // (30, 25) lies on the diagonal from a to c.
        const Color reference = target.get_pixel(30, 25);
        CHECK(!(reference == Color::from_argb(0xffffffffU)));
        CHECK(reference.alpha() == 255U && reference.blue() > reference.red());
        for (std::uint32_t y = 12U; y <= 38U; ++y) {
            for (std::uint32_t x = 12U; x <= 48U; ++x) CHECK(target.get_pixel(x, y) == reference);
        }
        // Outside the quad the target is as it was.
        CHECK(target.get_pixel(5, 5) == Color::from_argb(0xffffffffU));
        CHECK(target.get_pixel(55, 45) == Color::from_argb(0xffffffffU));
    }
}

// The clip in force cuts whole pixels and the transform moves the corners.
void shaded_triangles_follow_clip_and_transform() {
    SkiaExecutor executor;
    const Color white = Color::from_argb(0xffffffffU);
    const Color blue = Color::from_argb(0xff0000ffU);
    const PointF cover[] = {{-100, -100}, {200, -100}, {-100, 200}};
    const Color blues[] = {blue, blue, blue};
    Bitmap clipped(32, 32);
    GraphicsRecorder recorder;
    recorder.clear(Color::from_name("white"));
    recorder.set_clip({8, 8, 10, 10});
    CHECK(recorder.fill_triangles(cover, blues) == TriangleFillStatus::recorded);
    CHECK(executor.execute(recorder, clipped));
    CHECK(clipped.get_pixel(8, 8) == blue && clipped.get_pixel(17, 17) == blue);
    CHECK(clipped.get_pixel(7, 8) == white && clipped.get_pixel(18, 8) == white);
    CHECK(clipped.get_pixel(8, 7) == white && clipped.get_pixel(8, 18) == white);

    Bitmap moved(32, 32);
    GraphicsRecorder translated;
    translated.clear(Color::from_name("white"));
    set_triangle_smoothing(translated, SmoothingMode::none);
    translated.translate(10, 10);
    const PointF small[] = {{0.5, 0.5}, {10.5, 0.5}, {0.5, 10.5}};
    CHECK(translated.fill_triangles(small, blues) == TriangleFillStatus::recorded);
    CHECK(executor.execute(translated, moved));
    CHECK(moved.get_pixel(10, 10) == blue && moved.get_pixel(12, 12) == blue);
    CHECK(moved.get_pixel(5, 5) == white && moved.get_pixel(0, 0) == white);
}

// A recording replays to the same bytes: drawn again, through
// execute_recorder, and framed at scale 1 into another recorder. A corner
// beyond the coordinate limit refuses the command and leaves an owned
// target as it was.
void shaded_triangles_replay_exactly() {
    SkiaExecutor executor;
    const PointF points[] = {{4.2, 3.7}, {58.9, 8.1}, {30.4, 55.3}, {4.2, 3.7}, {30.4, 55.3}, {2.0, 60.5},
                             {20.0, 20.0}, {44.0, 24.0}, {28.0, 40.0}};
    const Color colors[] = {Color::from_argb(0xffd04020U), Color::from_argb(0xff20a0d0U),
                            Color::from_argb(0xc0f0e030U), Color::from_argb(0xffd04020U),
                            Color::from_argb(0xc0f0e030U), Color::from_argb(0x40102030U),
                            Color::from_argb(0xff00ff00U), Color::from_argb(0xffff00ffU),
                            Color::empty()};
    GraphicsRecorder recorder;
    recorder.clear(Color::from_name("white"));
    CHECK(recorder.fill_triangles(points, colors) == TriangleFillStatus::recorded);
    Bitmap first(64, 64);
    Bitmap second(64, 64);
    CHECK(executor.execute(recorder, first));
    CHECK(executor.execute(recorder, second));
    const std::uint64_t drawn = checksum(first.snapshot());
    CHECK(checksum(second.snapshot()) == drawn);
    Bitmap through_seam(64, 64);
    const RecorderRasterResult seam = execute_recorder(recorder, through_seam, 0U);
    CHECK(seam.status == RecorderRasterStatus::executed && seam.commands_executed == 2U);
    CHECK(checksum(through_seam.snapshot()) == drawn);
    GraphicsRecorder framed;
    recorder.frame_into(framed, 1.0, RectF{0, 0, 64, 64});
    Bitmap from_frame(64, 64);
    CHECK(executor.execute(framed, from_frame));
    CHECK(checksum(from_frame.snapshot()) == drawn);

    GraphicsRecorder too_far;
    too_far.clear(Color::from_name("white"));
    const PointF beyond[] = {{0, 0}, {1.0e7, 0}, {0, 10}};
    CHECK(too_far.fill_triangles(beyond, std::span<const Color>(colors, 3U)) == TriangleFillStatus::recorded);
    Bitmap untouched(64, 64);
    const std::uint64_t blank = checksum(untouched.snapshot());
    const RasterResult refused = executor.execute(too_far, untouched);
    CHECK(refused.error == RasterError::dimension_limit_exceeded && refused.commands_executed == 1U);
    CHECK(checksum(untouched.snapshot()) == blank);
}

int main() {
    command_execution_and_png_round_trip();
    bundled_faces_come_from_the_pack();
    image_attributes_clip_and_snapshot_execution();
    texture_brush_tiles_and_mirrors_retained_pixels();
    radial_gradient_brush_rasterizes();
    elliptical_radial_gradient_brush_rasterizes();
    transparent_png_channels_are_premultiplied();
    gradients_and_hatches_are_native_raster_commands();
    translucent_hatch_colours_are_premultiplied();
    refused_gradient_fails_without_drawing();
    refused_dash_fails_without_drawing();
    state_is_set_only_where_it_changes();
    opaque_image_draws_as_row_copy();
    batched_marks_brushes_grid_and_proportion_rasterize();
    shaded_triangle_corners_and_midpoints_are_exact();
    shaded_triangles_share_edges_without_seams();
    shaded_triangles_follow_clip_and_transform();
    shaded_triangles_replay_exactly();
    text_over_fill_splits_at_the_fill_edge();
    connected_line_figures_fill_as_one_contour();
    quadratic_bezier_polygon_and_pie_paths_rasterize();
    text_uses_the_shared_engine();
    laid_out_text_aligns_trims_and_clips();
    italic_faces_and_aliases_draw_registered_faces();
#if defined(__APPLE__)
    installed_families_are_located_through_core_text();
#endif
    return 0;
}
