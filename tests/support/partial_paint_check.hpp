#pragma once

// A partial paint against a whole repaint (structure refactor, the three
// engines): the check that the region a frame collects is complete. Off
// unless GUI_FORMS_PARTIAL_PAINT_CHECK=1, when a test's paints go through
// it: each takes the window's damage, paints it into the test's painter and
// into a raster kept across frames (the host's framebuffer), then paints the
// whole window into a scratch raster and compares the two, pixel for pixel.
// A difference ends the process naming the frame and the bounding rectangle
// of the differing pixels (device pixels): a pixel the frame changed that its
// region did not cover. Off, it paints the pending damage as the test did.
// Test support only: nothing of it is in the toolkit. A target that links
// the skia raster defines GUI_FORMS_PARTIAL_PAINT_RASTER; without it the
// check only paints, as the test did.

#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"
#if defined(GUI_FORMS_PARTIAL_PAINT_RASTER)
#include "skia_raster.hpp"
#endif

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string_view>

#include <stxlib/optional.hpp>

namespace test_support {

// Whether GUI_FORMS_PARTIAL_PAINT_CHECK is "1".
[[nodiscard]] inline bool partial_paint_check_enabled() noexcept {
    const char* const value = std::getenv("GUI_FORMS_PARTIAL_PAINT_CHECK");
    const bool enabled = value != nullptr && value[0] == '1' && value[1] == '\0';
    return enabled;
}

#if defined(GUI_FORMS_PARTIAL_PAINT_RASTER)

// The bounding rectangle of the pixels in which two rasters of one extent
// differ, in device pixels; empty when they agree. Rasters of different
// extents differ everywhere (the left one's extent).
struct RasterDifference final {
    std::uint32_t left{};
    std::uint32_t top{};
    std::uint32_t right{};
    std::uint32_t bottom{};
    std::size_t pixels{};
};

[[nodiscard]] inline RasterDifference raster_difference(const gui_forms::render::SkiaRaster& first,
                                                        const gui_forms::render::SkiaRaster& second) noexcept {
    RasterDifference difference{};
    const std::uint32_t width = first.pixel_width();
    const std::uint32_t height = first.pixel_height();
    if (width != second.pixel_width() || height != second.pixel_height()) {
        difference.right = width;
        difference.bottom = height;
        difference.pixels = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
        return difference;
    }
    const std::uint8_t* const first_bytes = static_cast<const std::uint8_t*>(first.pixels());
    const std::uint8_t* const second_bytes = static_cast<const std::uint8_t*>(second.pixels());
    difference.left = width;
    difference.top = height;
    for (std::uint32_t row = 0U; row < height; ++row) {
        const std::uint8_t* const a = first_bytes + static_cast<std::size_t>(row) * first.row_bytes();
        const std::uint8_t* const b = second_bytes + static_cast<std::size_t>(row) * second.row_bytes();
        for (std::uint32_t column = 0U; column < width; ++column) {
            const std::size_t at = static_cast<std::size_t>(column) * 4U;
            const bool same = a[at] == b[at] && a[at + 1U] == b[at + 1U] && a[at + 2U] == b[at + 2U] &&
                              a[at + 3U] == b[at + 3U];
            if (same) continue;
            ++difference.pixels;
            if (column < difference.left) difference.left = column;
            if (row < difference.top) difference.top = row;
            if (column + 1U > difference.right) difference.right = column + 1U;
            if (row + 1U > difference.bottom) difference.bottom = row + 1U;
        }
    }
    if (difference.pixels == 0U) difference = RasterDifference{};
    return difference;
}

// One window's check: its client size and scale fixed for its life.
class PartialPaintCheck final {
public:
    PartialPaintCheck(gui_forms::Size size, double scale)
        : size_(size), scale_(scale), enabled_(partial_paint_check_enabled()) {
        if (enabled_ && !raster_.resize(size_, scale_)) fail("the kept raster is not allocated");
    }
    PartialPaintCheck(const PartialPaintCheck&) = delete;
    PartialPaintCheck& operator=(const PartialPaintCheck&) = delete;
    PartialPaintCheck(PartialPaintCheck&&) = delete;
    PartialPaintCheck& operator=(PartialPaintCheck&&) = delete;
    ~PartialPaintCheck() = default;

    // Paints `window`'s pending damage into `painter`; checked when enabled.
    void paint(gui_forms::Window& window, gui_forms::Painter& painter) {
        if (!enabled_) {
            static_cast<void>(window.paint(painter));
            return;
        }
        ++frame_;
        const gui_forms::DamageRegion damage = window.take_damage();
        if (damage.empty()) {
            compare(window);
            return;
        }
        static_cast<void>(window.paint(painter, damage.rectangles()));
        raster_.begin_frame(damage);
        raster_.save();
        raster_.clip_damage(damage);
        const stxlib::Optional<gui_forms::PaintReceipt> receipt = window.paint(raster_, damage.rectangles());
        raster_.restore();
        raster_.end_frame();
        if (receipt.present()) static_cast<void>(window.notify_presented(*receipt.value()));
        compare(window);
    }

    // Paints `area` of `window` into `painter` (an explicit request, which
    // consumes the damage it covers); when enabled, the same request into
    // the kept raster, then the check.
    void paint_area(gui_forms::Window& window, gui_forms::Painter& painter, gui_forms::Rect area) {
        if (!enabled_) {
            static_cast<void>(window.paint(painter, area));
            return;
        }
        ++frame_;
        static_cast<void>(window.paint(painter, area));
        gui_forms::DamageRegion requested{};
        requested.add(area);
        raster_.begin_frame(requested);
        raster_.save();
        raster_.clip_damage(requested);
        const stxlib::Optional<gui_forms::PaintReceipt> receipt = window.paint(raster_, requested.rectangles());
        raster_.restore();
        raster_.end_frame();
        if (receipt.present()) static_cast<void>(window.notify_presented(*receipt.value()));
        compare(window);
    }

private:
    [[noreturn]] static void fail(std::string_view message) {
        std::cerr << "partial paint check: " << message << '\n';
        std::exit(1);
    }

    // The whole window into a fresh scratch raster, against the kept one.
    void compare(gui_forms::Window& window) {
        gui_forms::render::SkiaRaster scratch{};
        if (!scratch.resize(size_, scale_)) fail("the scratch raster is not allocated");
        const gui_forms::Rect whole{0.0, 0.0, size_.width, size_.height};
        gui_forms::DamageRegion everything{};
        everything.add(whole);
        scratch.begin_frame(everything);
        static_cast<void>(window.paint(scratch, everything.rectangles()));
        scratch.end_frame();
        const RasterDifference difference = raster_difference(raster_, scratch);
        if (difference.pixels == 0U) return;
        std::cerr << "partial paint check: frame " << frame_ << ": " << difference.pixels
                  << " pixels differ from a whole repaint, first differing rectangle (" << difference.left << ", "
                  << difference.top << ", " << (difference.right - difference.left) << ", "
                  << (difference.bottom - difference.top) << ") in device pixels\n";
        std::exit(1);
    }

    gui_forms::Size size_{};
    double scale_{};
    bool enabled_{};
    std::uint64_t frame_{};
    gui_forms::render::SkiaRaster raster_{};
};

#else

// Without the raster: the paints alone.
class PartialPaintCheck final {
public:
    PartialPaintCheck(gui_forms::Size, double) noexcept {}
    PartialPaintCheck(const PartialPaintCheck&) = delete;
    PartialPaintCheck& operator=(const PartialPaintCheck&) = delete;
    PartialPaintCheck(PartialPaintCheck&&) = delete;
    PartialPaintCheck& operator=(PartialPaintCheck&&) = delete;
    ~PartialPaintCheck() = default;

    void paint(gui_forms::Window& window, gui_forms::Painter& painter) {
        static_cast<void>(window.paint(painter));
    }
    void paint_area(gui_forms::Window& window, gui_forms::Painter& painter, gui_forms::Rect area) {
        static_cast<void>(window.paint(painter, area));
    }
};

#endif

} // namespace test_support
