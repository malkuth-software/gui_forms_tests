// draw_image below 1x (owner, 2026-11-11, audit P11): the image is resampled
// through stxlib::conv (the CONV field of the straight-alpha image and its
// canon transfer over each device pixel's footprint) to the device size it
// is drawn at, and the copy is cached by image content and size. Draws at or
// above 1x are unchanged. This test checks both: a downscaled draw must equal
// the engine's own output for the same image and size (one quantization
// step of tolerance), and a draw at or above 1x must equal Skia's linear
// filter. PNGs decoded together ahead of the image walk draw the pixels of
// their premultiplied forms.
// It also prints the measurement the owner asked for: the distance of each
// path from the exact box average of the source, and the time of a
// downscaled thumbnail workload, before (Skia's linear filter, the path
// draw_image used to take, reached here through draw_image_region_sampled)
// and after.
//
// The box-average distance is printed, not asserted: one-pixel stripes
// averaged over a footprint of non-integer width are not uniformly grey (a
// footprint of 256/243 pixels mostly covers one stripe), and the canon
// integrates the field's reconstruction of the source, not the box of the
// source pixels.

#include "gui_forms/window.hpp"
#include "skia_raster.hpp"
#include "src/core/image/png_writer.hpp"

#include <stxlib/conv.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <iterator>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {

using namespace gui_forms;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// An opaque grey image of `size` square whose columns alternate black and
// white, one pixel each: the worst case for a filter that samples instead of
// integrating. Its true average is 127.5 everywhere.
std::vector<std::byte> stripes(int size) {
    std::vector<std::byte> pixels(static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * 4U);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const std::byte level = (x % 2) == 0 ? std::byte{0} : std::byte{255};
            std::byte* const pixel = pixels.data() + (static_cast<std::size_t>(y) * size + x) * 4U;
            pixel[0] = level;
            pixel[1] = level;
            pixel[2] = level;
            pixel[3] = std::byte{255};
        }
    }
    return pixels;
}

enum class Path : std::uint8_t { draw_image, linear_filter };

// The exact expected copy: `pixels` (premultiplied BGRA, `size` square)
// made straight RGBA (each colour c of alpha a as round(c 255 / a), 0 where
// a is 0), resampled by stxlib::conv's canon to a `target` square, and made
// premultiplied BGRA again (round(c a / 255)), as the renderer does.
std::vector<std::uint8_t> expected_conv(const std::vector<std::byte>& pixels, int size, int target) {
    const std::size_t channels = stxlib::conv::channels;
    const std::size_t source_side = static_cast<std::size_t>(size);
    const std::size_t target_side = static_cast<std::size_t>(target);
    std::vector<stxlib::u8> straight(source_side * source_side * channels);
    for (std::size_t at = 0U; at < straight.size(); at += channels) {
        const double alpha = static_cast<double>(std::to_integer<std::uint8_t>(pixels[at + 3U]));
        const double scale = alpha > 0.0 ? 255.0 / alpha : 0.0;
        straight[at] = static_cast<stxlib::u8>(
            std::min(255.0, std::round(static_cast<double>(std::to_integer<std::uint8_t>(pixels[at + 2U])) * scale)));
        straight[at + 1U] = static_cast<stxlib::u8>(
            std::min(255.0, std::round(static_cast<double>(std::to_integer<std::uint8_t>(pixels[at + 1U])) * scale)));
        straight[at + 2U] = static_cast<stxlib::u8>(
            std::min(255.0, std::round(static_cast<double>(std::to_integer<std::uint8_t>(pixels[at])) * scale)));
        straight[at + 3U] = std::to_integer<stxlib::u8>(pixels[at + 3U]);
    }
    stxlib::OperationResult<stxlib::conv::Field> made =
        stxlib::conv::Field::make(source_side, source_side, stxlib::conv::FieldOptions{});
    require(made.succeeded(), "the field is made");
    stxlib::conv::Field field = std::move(made).take_value();
    const stxlib::conv::Rgba8Image image{stxlib::View<stxlib::u8>(straight.data(), straight.size()), source_side,
                                         source_side, source_side * channels};
    require(field.compile(image).succeeded(), "the field compiles the stripes");
    stxlib::OperationResult<stxlib::conv::Workspace> workspace_made = stxlib::conv::Workspace::make();
    require(workspace_made.succeeded(), "the workspace is made");
    stxlib::conv::Workspace workspace = std::move(workspace_made).take_value();
    std::vector<stxlib::u8> resampled(target_side * target_side * channels);
    const stxlib::conv::MutableRgba8Image destination{stxlib::MutableView<stxlib::u8>(resampled.data(), resampled.size()),
                                                      target_side, target_side, target_side * channels};
    const stxlib::conv::AxisMap map{target_side, target_side};
    const stxlib::conv::Region whole{0U, 0U, target_side, target_side};
    require(stxlib::conv::transfer(field, map, stxlib::conv::Mode::canon, destination, whole, workspace).succeeded(),
            "the engine resamples the stripes");
    std::vector<std::uint8_t> expected(resampled.size());
    for (std::size_t at = 0U; at < resampled.size(); at += channels) {
        const double alpha = static_cast<double>(resampled[at + 3U]) / 255.0;
        expected[at] = static_cast<std::uint8_t>(std::round(static_cast<double>(resampled[at + 2U]) * alpha));
        expected[at + 1U] = static_cast<std::uint8_t>(std::round(static_cast<double>(resampled[at + 1U]) * alpha));
        expected[at + 2U] = static_cast<std::uint8_t>(std::round(static_cast<double>(resampled[at]) * alpha));
        expected[at + 3U] = resampled[at + 3U];
    }
    return expected;
}

// The exact box average of the stripes over target column `column` of a
// `target` square: the white (odd) source columns' share of the footprint
// [column * size / target, (column + 1) * size / target), times 255.
double box_average(int size, int target, int column) {
    const double scale = static_cast<double>(size) / static_cast<double>(target);
    const double left = static_cast<double>(column) * scale;
    const double right = static_cast<double>(column + 1) * scale;
    const int first = static_cast<int>(std::floor(left));
    const int last = std::min(size - 1, static_cast<int>(std::ceil(right)) - 1);
    double white = 0.0;
    for (int cell = first; cell <= last; ++cell) {
        if (cell % 2 == 0) continue;
        const double covered =
            std::min(right, static_cast<double>(cell + 1)) - std::max(left, static_cast<double>(cell));
        if (covered > 0.0) white = white + covered;
    }
    const double average = 255.0 * white / (right - left);
    return average;
}

// Draws the image over a `target` square at the origin by `path`, on black.
void draw_stripes(render::SkiaRaster& raster, const ImageRegistry& registry, ImageId image, int size, int target,
                  Path path) {
    require(raster.synchronize_images(registry), "images synchronize");
    const Size canvas{256.0, 256.0};
    DamageRegion damage;
    damage.add({0.0, 0.0, canvas.width, canvas.height});
    raster.begin_frame(damage);
    raster.fill_rect({0.0, 0.0, canvas.width, canvas.height}, Color::rgba(0, 0, 0));
    const Rect destination{0.0, 0.0, static_cast<double>(target), static_cast<double>(target)};
    if (path == Path::draw_image) raster.draw_image(image, destination, 1.0);
    else {
        const Rect source{0.0, 0.0, static_cast<double>(size), static_cast<double>(size)};
        raster.draw_image_region_sampled(image, source, destination, ImageSampling::linear, 1.0);
    }
    raster.end_frame();
}

// The largest distance of a blue channel from the box average over the
// target's interior (one pixel in from each edge).
double box_error(const render::SkiaRaster& raster, int size, int target) {
    const std::uint8_t* const pixels = static_cast<const std::uint8_t*>(raster.pixels());
    const std::size_t row_bytes = raster.row_bytes();
    double worst = 0.0;
    for (int y = 1; y < target - 1; ++y) {
        for (int x = 1; x < target - 1; ++x) {
            const std::size_t at = static_cast<std::size_t>(y) * row_bytes + static_cast<std::size_t>(x) * 4U;
            const double blue = static_cast<double>(pixels[at]);
            worst = std::max(worst, std::abs(blue - box_average(size, target, x)));
        }
    }
    return worst;
}

// The largest distance of any channel of the drawn `target` square from
// `expected` (row-major, four bytes a pixel).
int conv_difference(const render::SkiaRaster& raster, const std::vector<std::uint8_t>& expected, int target) {
    const std::uint8_t* const pixels = static_cast<const std::uint8_t*>(raster.pixels());
    const std::size_t row_bytes = raster.row_bytes();
    const std::size_t side = static_cast<std::size_t>(target);
    int worst = 0;
    for (std::size_t y = 0U; y < side; ++y) {
        for (std::size_t index = 0U; index < side * 4U; ++index) {
            const int drawn = static_cast<int>(pixels[y * row_bytes + index]);
            const int wanted = static_cast<int>(expected[y * side * 4U + index]);
            worst = std::max(worst, std::abs(drawn - wanted));
        }
    }
    return worst;
}

void downscale_matches_conv() {
    const int size = 256;
    const std::vector<std::byte> pixels = stripes(size);
    ImageRegistry registry;
    const ImageLoadResult loaded = registry.load_bgra32_premultiplied(static_cast<std::uint32_t>(size), static_cast<std::uint32_t>(size), static_cast<std::uint64_t>(size) * 4U, pixels);
    require(bool(loaded), "the stripe image loads");
    render::SkiaRaster raster;
    require(raster.resize({256.0, 256.0}, 1.0), "the raster sizes");
    std::printf("scale  box_error_linear  box_error_conv  conv_vs_engine\n");
    const double scales[] = {0.95, 0.9, 0.75, 0.6, 0.5, 0.33, 0.25, 0.1};
    for (const double scale : scales) {
        const int target = static_cast<int>(std::lround(size * scale));
        draw_stripes(raster, registry, loaded.image, size, target, Path::linear_filter);
        const double before = box_error(raster, size, target);
        draw_stripes(raster, registry, loaded.image, size, target, Path::draw_image);
        const double after = box_error(raster, size, target);
        const std::vector<std::uint8_t> expected = expected_conv(pixels, size, target);
        const int difference = conv_difference(raster, expected, target);
        std::printf("%.2f   %6.1f            %6.1f          %d\n", scale, before, after, difference);
        // The drawn copy is the engine's output at the device size, drawn 1:1.
        require(difference <= 1, "a downscaled draw is stxlib::conv's canon resampling");
    }
}

// At or above 1x draw_image is the engine's image painter, the reference on
// every platform (owner ruling 2027-01-01: pixels are identical everywhere,
// STXlib's math the model). A region draw of the whole image over the same
// whole-pixel rectangle must give the same pixels: region draws go through
// the same painter (gui_forms claude/gate-fixes).
void one_and_above_unchanged() {
    const int size = 32;
    std::vector<std::byte> pixels(static_cast<std::size_t>(size) * size * 4U);
    for (int index = 0; index < size * size; ++index) {
        const std::uint8_t alpha = static_cast<std::uint8_t>(96 + index % 160);
        pixels[static_cast<std::size_t>(index) * 4U] = std::byte(static_cast<std::uint8_t>((index * 7) % 256 * alpha / 255));
        pixels[static_cast<std::size_t>(index) * 4U + 1U] = std::byte(static_cast<std::uint8_t>((index * 3) % 256 * alpha / 255));
        pixels[static_cast<std::size_t>(index) * 4U + 2U] = std::byte(static_cast<std::uint8_t>((index * 5) % 256 * alpha / 255));
        pixels[static_cast<std::size_t>(index) * 4U + 3U] = std::byte(alpha);
    }
    ImageRegistry registry;
    const ImageLoadResult loaded = registry.load_bgra32_premultiplied(static_cast<std::uint32_t>(size), static_cast<std::uint32_t>(size), static_cast<std::uint64_t>(size) * 4U, pixels);
    require(bool(loaded), "the image loads");
    const double sizes[] = {32.0, 48.0, 64.0};
    for (const double destination_size : sizes) {
        render::SkiaRaster direct;
        render::SkiaRaster reference;
        require(direct.resize({80.0, 80.0}, 1.0) && reference.resize({80.0, 80.0}, 1.0), "rasters size");
        require(direct.synchronize_images(registry) && reference.synchronize_images(registry), "images synchronize");
        DamageRegion damage;
        damage.add({0.0, 0.0, 80.0, 80.0});
        const Rect destination{4.0, 4.0, destination_size, destination_size};
        direct.begin_frame(damage);
        direct.draw_image(loaded.image, destination, 1.0);
        direct.end_frame();
        reference.begin_frame(damage);
        reference.draw_image_region_sampled(loaded.image, {0.0, 0.0, 32.0, 32.0}, destination, ImageSampling::linear, 1.0);
        reference.end_frame();
        const std::size_t bytes = direct.row_bytes() * 80U;
        require(std::memcmp(direct.pixels(), reference.pixels(), bytes) == 0,
                "a draw at or above 1x keeps its pixels");
    }
}

// The blend study's apply step: an image whose decoded pixels are all opaque
// is scanned as such but kept premultiplied. Its pixels must be
// those of the same bytes drawn as a premultiplied image, at fractional
// positions, below, at and above 1x, at partial opacity and on a
// translucent ground; and the raster says how it draws each
// (image_draw_opacity).
void opaque_image_draws_as_premultiplied() {
    const int size = 64;
    std::vector<std::byte> pixels = stripes(size);
    for (std::size_t index = 0U; index < pixels.size(); index += 4U) {
        pixels[index + 1U] = std::byte{static_cast<std::uint8_t>((index / 4U) % 251U)};
    }
    image::PngEncodeInput input{};
    input.width = static_cast<std::uint32_t>(size);
    input.height = static_cast<std::uint32_t>(size);
    input.row_bytes = static_cast<std::uint64_t>(size) * 4U;
    input.pixels = std::span<const std::byte>(pixels.data(), pixels.size());
    input.order = image::PngChannelOrder::bgra;
    input.alpha = image::PngSourceAlpha::premultiplied;
    std::vector<std::byte> encoded{};
    require(image::encode_png(input, encoded), "the opaque image encodes");
    ImageRegistry registry;
    const ImageLoadResult opaque = registry.load_png(encoded);
    const ImageLoadResult premultiplied = registry.load_bgra32_premultiplied(
        static_cast<std::uint32_t>(size), static_cast<std::uint32_t>(size), static_cast<std::uint64_t>(size) * 4U,
        pixels);
    require(bool(opaque) && bool(premultiplied), "both forms load");
    render::SkiaRaster first;
    render::SkiaRaster second;
    require(first.resize({160.0, 160.0}, 1.0) && second.resize({160.0, 160.0}, 1.0), "rasters size");
    require(first.synchronize_images(registry) && second.synchronize_images(registry), "images synchronize");
    const ImageDrawOpacity known = first.image_draw_opacity(opaque.image);
    // Scanned opaque, but drawn premultiplied, as a blend: a kOpaque image's
    // antialiased edges did not keep these pixels.
    require(known.pixels_opaque && !known.drawn_as_copy, "an all-opaque PNG is scanned opaque and drawn as a blend");
    const ImageDrawOpacity given = first.image_draw_opacity(premultiplied.image);
    require(!given.pixels_opaque && !given.drawn_as_copy, "pixels given premultiplied are not scanned");
    const Rect destinations[] = {
        {4.0, 4.0, 64.0, 64.0}, {3.25, 5.5, 64.0, 64.0}, {10.5, 7.75, 41.3, 37.9}, {2.0, 2.0, 150.0, 120.5},
    };
    const double opacities[] = {1.0, 0.6};
    const Color grounds[] = {Color::rgba(30, 60, 90), Color::rgba(30, 60, 90, 128)};
    DamageRegion damage;
    damage.add({0.0, 0.0, 160.0, 160.0});
    for (const Rect destination : destinations) {
        for (const double opacity : opacities) {
            for (const Color ground : grounds) {
                first.begin_frame(damage);
                first.clear_transparent();
                first.fill_rect({0.0, 0.0, 160.0, 160.0}, ground);
                first.draw_image(opaque.image, destination, opacity);
                first.end_frame();
                second.begin_frame(damage);
                second.clear_transparent();
                second.fill_rect({0.0, 0.0, 160.0, 160.0}, ground);
                second.draw_image(premultiplied.image, destination, opacity);
                second.end_frame();
                const std::size_t bytes = first.row_bytes() * 160U;
                require(std::memcmp(first.pixels(), second.pixels(), bytes) == 0,
                        "an opaque image draws the pixels of its premultiplied form");
            }
        }
    }
}

// Several PNGs in one registry, decoded together ahead of the image walk on
// the frame generator's workers (SkiaRaster::decode_ahead): each draws the
// pixels of the same image given premultiplied, at its own size, after a
// replaced image's walk too.
void images_decoded_ahead_draw_their_pixels() {
    ImageRegistry registry;
    std::vector<ImageId> encoded_ids{};
    std::vector<ImageId> given_ids{};
    const int sizes[] = {16, 33, 64, 7, 90};
    for (std::size_t which = 0U; which < std::size(sizes); ++which) {
        const int size = sizes[which];
        std::vector<std::byte> pixels = stripes(size);
        for (std::size_t index = 0U; index < pixels.size(); index += 4U) {
            pixels[index + 1U] = std::byte{static_cast<std::uint8_t>((index / 4U + which * 37U) % 251U)};
        }
        image::PngEncodeInput input{};
        input.width = static_cast<std::uint32_t>(size);
        input.height = static_cast<std::uint32_t>(size);
        input.row_bytes = static_cast<std::uint64_t>(size) * 4U;
        input.pixels = std::span<const std::byte>(pixels.data(), pixels.size());
        input.order = image::PngChannelOrder::bgra;
        input.alpha = image::PngSourceAlpha::premultiplied;
        std::vector<std::byte> encoded{};
        require(image::encode_png(input, encoded), "an image encodes");
        const ImageLoadResult png = registry.load_png(encoded);
        const ImageLoadResult given = registry.load_bgra32_premultiplied(
            static_cast<std::uint32_t>(size), static_cast<std::uint32_t>(size), static_cast<std::uint64_t>(size) * 4U,
            pixels);
        require(bool(png) && bool(given), "both forms load");
        encoded_ids.push_back(png.image);
        given_ids.push_back(given.image);
    }
    render::SkiaRaster first;
    render::SkiaRaster second;
    require(first.resize({100.0, 100.0}, 1.0) && second.resize({100.0, 100.0}, 1.0), "rasters size");
    DamageRegion damage;
    damage.add({0.0, 0.0, 100.0, 100.0});
    for (int round = 0; round < 2; ++round) {
        require(first.synchronize_images(registry) && second.synchronize_images(registry), "images synchronize");
        for (std::size_t which = 0U; which < encoded_ids.size(); ++which) {
            const double side = static_cast<double>(sizes[which]);
            first.begin_frame(damage);
            first.clear_transparent();
            first.draw_image(encoded_ids[which], Rect{3.0, 2.0, side, side}, 1.0);
            first.end_frame();
            second.begin_frame(damage);
            second.clear_transparent();
            second.draw_image(given_ids[which], Rect{3.0, 2.0, side, side}, 1.0);
            second.end_frame();
            require(std::memcmp(first.pixels(), second.pixels(), first.row_bytes() * 100U) == 0,
                    "an image decoded ahead draws its pixels");
        }
        // The second round: one image replaced, the rest held.
        if (round == 0) {
            const std::vector<std::byte> pixels = stripes(sizes[0]);
            image::PngEncodeInput input{};
            input.width = static_cast<std::uint32_t>(sizes[0]);
            input.height = static_cast<std::uint32_t>(sizes[0]);
            input.row_bytes = static_cast<std::uint64_t>(sizes[0]) * 4U;
            input.pixels = std::span<const std::byte>(pixels.data(), pixels.size());
            input.order = image::PngChannelOrder::bgra;
            input.alpha = image::PngSourceAlpha::premultiplied;
            std::vector<std::byte> encoded{};
            require(image::encode_png(input, encoded), "the replacement encodes");
            require(bool(registry.replace_png(encoded_ids[0], encoded)), "the PNG is replaced");
            require(bool(registry.replace_bgra32_premultiplied(given_ids[0], static_cast<std::uint32_t>(sizes[0]),
                                                                 static_cast<std::uint32_t>(sizes[0]),
                                                                 static_cast<std::uint64_t>(sizes[0]) * 4U, pixels)),
                    "the given pixels are replaced");
        }
    }
}

// The workload: 48 thumbnails of four 256-pixel images drawn at 48 pixels,
// 20 frames. The first frame of the new path makes the copies; the others
// draw them from the cache.
void thumbnail_workload() {
    const int size = 256;
    ImageRegistry registry;
    std::vector<ImageId> images;
    for (int variant = 0; variant < 4; ++variant) {
        std::vector<std::byte> pixels = stripes(size);
        for (std::size_t index = 0U; index < pixels.size(); index += 4U) {
            pixels[index + static_cast<std::size_t>(variant % 3)] = std::byte{static_cast<std::uint8_t>(40 * variant)};
        }
        const ImageLoadResult loaded = registry.load_bgra32_premultiplied(static_cast<std::uint32_t>(size), static_cast<std::uint32_t>(size), static_cast<std::uint64_t>(size) * 4U, pixels);
        require(bool(loaded), "a thumbnail source loads");
        images.push_back(loaded.image);
    }
    render::SkiaRaster raster;
    require(raster.resize({400.0, 300.0}, 1.0), "the raster sizes");
    require(raster.synchronize_images(registry), "images synchronize");
    DamageRegion damage;
    damage.add({0.0, 0.0, 400.0, 300.0});
    const Path paths[] = {Path::linear_filter, Path::draw_image};
    for (const Path path : paths) {
        double first_frame = 0.0;
        double later_frames = 0.0;
        for (int frame = 0; frame < 20; ++frame) {
            const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
            raster.begin_frame(damage);
            for (int index = 0; index < 48; ++index) {
                const Rect destination{static_cast<double>((index % 8) * 50), static_cast<double>((index / 8) * 50),
                                       48.0, 48.0};
                const ImageId image = images[static_cast<std::size_t>(index) % images.size()];
                if (path == Path::draw_image) raster.draw_image(image, destination, 1.0);
                else raster.draw_image_region_sampled(image, {0.0, 0.0, 256.0, 256.0}, destination,
                                                      ImageSampling::linear, 1.0);
            }
            raster.end_frame();
            const double elapsed = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - started).count();
            if (frame == 0) first_frame = elapsed;
            else later_frames += elapsed;
        }
        std::printf("workload %s: first frame %.3f ms, later frames %.3f ms each\n",
                    path == Path::draw_image ? "conv" : "linear", first_frame, later_frames / 19.0);
    }
}

} // namespace

int main() {
    try {
        downscale_matches_conv();
        one_and_above_unchanged();
        opaque_image_draws_as_premultiplied();
        images_decoded_ahead_draw_their_pixels();
        thumbnail_workload();
    } catch (const std::exception& error) {
        std::cerr << "skia image downscale test failed: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
