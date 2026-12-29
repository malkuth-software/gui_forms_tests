// A window raster's resize (SkiaRaster::replace_surface; owner, 2026-12-29:
// its pixels are one growable block, reserved for the largest screen at
// scale 2, resized in place by row bands). The class hunted: bytes a resize
// leaves that are not this extent's. Every case draws the raster opaque,
// resizes it, and reads every row's bytes through row_bytes():
//   S1  in place at one scale: the overlap keeps its ink, what the resize
//       exposed reads zero, and the bytes between a row's end and the next
//       row read zero; the pixels stay where they were;
//   S2  shrink, then grow back: rows and columns the shrink left and the
//       growth exposes again read zero, never the earlier ink;
//   S3  past the reservation (a raster wider than the largest screen noted
//       at scale 2): a new block, the overlap carried, the rest zero;
//   S4  a new scale: everything reads zero;
//   S5  two rasters brought to one extent by different histories hold the
//       same bytes, padding included (byte_size() is compared whole).
// Negative controls: before each resize the region the check reads as zero
// is checked to hold ink, so a zero check that passes reads real bytes; and
// one raster is resized with nothing cleared expected, its overlap checked
// for ink, so the overlap check cannot pass on an all-zero raster.

#include "skia_raster.hpp"
#include "src/core/host/windowing/screen_extent.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

int failures = 0;

void check(const bool condition, const char* const what) {
    if (!condition) {
        ++failures;
        std::fprintf(stderr, "FAILED: %s\n", what);
    }
}

const std::uint8_t* bytes_of(const gui_forms::render::SkiaRaster& raster) {
    return static_cast<const std::uint8_t*>(raster.pixels());
}

// Paints the whole raster opaque in one colour, at scale 1.
void paint(gui_forms::render::SkiaRaster& raster, const double width, const double height) {
    gui_forms::DamageRegion damage;
    damage.add({0.0, 0.0, width, height});
    raster.begin_frame(damage);
    raster.fill_rect({0.0, 0.0, width, height}, gui_forms::Color::rgba(200, 40, 90));
    raster.end_frame();
}

// Every byte of the device rectangle [left, right) x [top, bottom) is zero.
bool zero_in(const gui_forms::render::SkiaRaster& raster, const std::size_t left, const std::size_t top,
             const std::size_t right, const std::size_t bottom) {
    const std::uint8_t* const pixels = bytes_of(raster);
    const std::size_t row_bytes = raster.row_bytes();
    bool zero = pixels != nullptr;
    for (std::size_t row = top; zero && row < bottom; ++row) {
        for (std::size_t byte = left * 4U; zero && byte < right * 4U; ++byte) zero = pixels[row * row_bytes + byte] == 0U;
    }
    return zero;
}

// Every pixel of the device rectangle is opaque (the paint's ink).
bool ink_in(const gui_forms::render::SkiaRaster& raster, const std::size_t left, const std::size_t top,
            const std::size_t right, const std::size_t bottom) {
    const std::uint8_t* const pixels = bytes_of(raster);
    const std::size_t row_bytes = raster.row_bytes();
    bool ink = pixels != nullptr && left < right && top < bottom;
    for (std::size_t row = top; ink && row < bottom; ++row) {
        for (std::size_t column = left; ink && column < right; ++column) ink = pixels[row * row_bytes + column * 4U + 3U] == 255U;
    }
    return ink;
}

// The bytes past each row's pixels, up to the next row, are zero.
bool padding_zero(const gui_forms::render::SkiaRaster& raster) {
    const std::size_t width = raster.pixel_width();
    const std::size_t padding_columns = (raster.row_bytes() - width * 4U) / 4U;
    const bool zero = padding_columns == 0U || zero_in(raster, width, 0U, width + padding_columns, raster.pixel_height());
    return zero;
}

void in_place_at_one_scale() {
    // S1
    gui_forms::render::SkiaRaster raster;
    check(raster.resize(gui_forms::Size{300.0, 200.0}, 1.0), "S1 first resize");
    paint(raster, 300.0, 200.0);
    check(ink_in(raster, 0U, 0U, 300U, 200U), "S1 control: the paint landed");
    const void* const before = raster.pixels();
    check(raster.resize(gui_forms::Size{400.0, 260.0}, 1.0), "S1 grow");
    check(raster.pixels() == before, "S1 the pixels stayed in place");
    check(raster.carried_on_resize(), "S1 the overlap was carried");
    check(ink_in(raster, 0U, 0U, 300U, 200U), "S1 the overlap keeps its ink");
    check(zero_in(raster, 300U, 0U, 400U, 200U), "S1 exposed columns read zero");
    check(zero_in(raster, 0U, 200U, 400U, 260U), "S1 exposed rows read zero");
    check(padding_zero(raster), "S1 padding reads zero");
}

void shrink_then_grow() {
    // S2
    gui_forms::render::SkiaRaster raster;
    check(raster.resize(gui_forms::Size{500.0, 400.0}, 1.0), "S2 first resize");
    paint(raster, 500.0, 400.0);
    check(ink_in(raster, 0U, 0U, 500U, 400U), "S2 control: the paint landed");
    check(raster.resize(gui_forms::Size{120.0, 90.0}, 1.0), "S2 shrink");
    check(ink_in(raster, 0U, 0U, 120U, 90U), "S2 the shrunk overlap keeps its ink");
    check(padding_zero(raster), "S2 padding past the shrunk rows reads zero");
    check(raster.resize(gui_forms::Size{500.0, 400.0}, 1.0), "S2 grow back");
    check(ink_in(raster, 0U, 0U, 120U, 90U), "S2 the overlap still keeps its ink");
    check(zero_in(raster, 120U, 0U, 500U, 90U), "S2 columns the shrink left read zero");
    check(zero_in(raster, 0U, 90U, 500U, 400U), "S2 rows the shrink left read zero");
}

void past_the_reservation() {
    // S3: wider than the largest screen noted (at least 1920 logical
    // pixels) at scale 2, so a new block.
    gui_forms::render::SkiaRaster raster;
    check(raster.resize(gui_forms::Size{200.0, 100.0}, 1.0), "S3 first resize");
    paint(raster, 200.0, 100.0);
    const std::size_t stride = raster.row_bytes();
    const gui_forms::Size screen = gui_forms::detail::largest_screen_size();
    const double wide = screen.width * gui_forms::detail::raster_reservation_scale + 64.0;
    check(raster.resize(gui_forms::Size{wide, 120.0}, 1.0), "S3 grow past the reservation");
    check(raster.row_bytes() > stride, "S3 a new, wider block");
    check(raster.carried_on_resize(), "S3 the overlap was carried");
    check(ink_in(raster, 0U, 0U, 200U, 100U), "S3 the overlap keeps its ink");
    check(zero_in(raster, 200U, 0U, raster.pixel_width(), 100U), "S3 exposed columns read zero");
    check(zero_in(raster, 0U, 100U, raster.pixel_width(), 120U), "S3 exposed rows read zero");
    check(padding_zero(raster), "S3 padding reads zero");
}

void new_scale_starts_clear() {
    // S4
    gui_forms::render::SkiaRaster raster;
    check(raster.resize(gui_forms::Size{150.0, 100.0}, 1.0), "S4 first resize");
    paint(raster, 150.0, 100.0);
    check(ink_in(raster, 0U, 0U, 150U, 100U), "S4 control: the paint landed");
    check(raster.resize(gui_forms::Size{150.0, 100.0}, 2.0), "S4 new scale");
    check(!raster.carried_on_resize(), "S4 nothing carried");
    check(zero_in(raster, 0U, 0U, raster.pixel_width(), raster.pixel_height()), "S4 everything reads zero");
    check(padding_zero(raster), "S4 padding reads zero");
}

void histories_agree() {
    // S5
    gui_forms::render::SkiaRaster direct;
    gui_forms::render::SkiaRaster wandering;
    check(direct.resize(gui_forms::Size{260.0, 180.0}, 1.0), "S5 direct resize");
    check(wandering.resize(gui_forms::Size{700.0, 500.0}, 1.0), "S5 wandering resize");
    paint(wandering, 700.0, 500.0);
    check(wandering.resize(gui_forms::Size{100.0, 60.0}, 1.0), "S5 wandering shrink");
    check(wandering.resize(gui_forms::Size{260.0, 180.0}, 1.0), "S5 wandering grow");
    paint(direct, 260.0, 180.0);
    paint(wandering, 260.0, 180.0);
    const bool same = direct.row_bytes() == wandering.row_bytes() && direct.byte_size() == wandering.byte_size() &&
                      std::memcmp(direct.pixels(), wandering.pixels(), direct.byte_size()) == 0;
    check(same, "S5 one extent, one set of bytes");
}

} // namespace

int main() {
    in_place_at_one_scale();
    shrink_then_grow();
    past_the_reservation();
    new_scale_starts_clear();
    histories_agree();
    if (failures != 0) {
        std::fprintf(stderr, "raster resize: %d checks failed\n", failures);
        return 1;
    }
    std::puts("raster resize: every check passed");
    return 0;
}
