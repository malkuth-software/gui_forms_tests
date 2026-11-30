// The LCD pane and the LCD needle gauge in pixels, in gui.material (owner,
// 2026-11-29; theme-perception/LCD-PANE.md): the text set onto the dot grid
// by the over-half rule in Portsmouth Mono, the film's colour, the lamp
// adding light (never above the half level) and the dots staying dark
// over it, the gauge's red needle, and the plain drawing in forced high
// contrast. Each layer is a part drawn by its theme's texture generator
// (part_generator.hpp): an unchanged repaint bakes nothing, and the lamp
// draws again only the layers it lights, never the glass.

#include "gui_forms/capture/offscreen_raster/offscreen_raster.hpp"
#include "gui_forms/controls/lcd_gauge.hpp"
#include "gui_forms/controls/lcd_pane.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/engine/lcd_film/lcd_film.hpp"
#include "gui_forms/theme/familiar_themes/familiar_themes.hpp"
#include "gui_forms/window/window.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <string>

namespace {
using namespace gui_forms;

int failures = 0;

void require(bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << "gui_forms_lcd_pane_raster_tests: " << message << '\n';
    ++failures;
}

struct Pixel final {
    int red{};
    int green{};
    int blue{};
};

Pixel pixel_at(const WindowCapture& capture, double x, double y) {
    const std::size_t column = static_cast<std::size_t>(x);
    const std::size_t row = static_cast<std::size_t>(y);
    const std::size_t offset = (row * static_cast<std::size_t>(capture.pixel_width) + column) * 4U;
    Pixel pixel{};
    if (column >= capture.pixel_width || row >= capture.pixel_height || offset + 3U >= capture.bgra.size()) {
        return pixel;
    }
    pixel.blue = static_cast<int>(capture.bgra[offset]);
    pixel.green = static_cast<int>(capture.bgra[offset + 1U]);
    pixel.red = static_cast<int>(capture.bgra[offset + 2U]);
    return pixel;
}

int brightness(Pixel pixel) {
    const int sum = pixel.red + pixel.green + pixel.blue;
    return sum;
}

// The mean brightness over a box of the capture, in device pixels.
double mean_brightness(const WindowCapture& capture, double x, double y, double width, double height) {
    double total = 0.0;
    int count = 0;
    for (double row = y; row < y + height; row += 1.0) {
        for (double column = x; column < x + width; column += 1.0) {
            total += static_cast<double>(brightness(pixel_at(capture, column, row)));
            ++count;
        }
    }
    const double mean = count > 0 ? total / static_cast<double>(count) : 0.0;
    return mean;
}

std::optional<WindowCapture> capture(OffscreenAttachment& attached, bool high_contrast = false) {
    OffscreenCaptureOptions options{};
    options.scale = 2.0;
    options.high_contrast.set(high_contrast);
    std::optional<WindowCapture> picture = attached.capture_window(options);
    return picture;
}

void test_pane_and_gauge() {
    OffscreenRasterOptions raster_options{};
    raster_options.font_directory = GUI_FORMS_TEST_FONT_DIR;
    OffscreenRasterCreateResult made_raster = OffscreenRaster::create(raster_options);
    require(made_raster.succeeded(), "the bundled faces make a raster");
    if (!made_raster.succeeded()) return;
    const std::unique_ptr<OffscreenRaster> raster = made_raster.take_raster();

    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("lcd.raster.root"));
    std::shared_ptr<LcdPane> pane = make_control<LcdPane>(StableId("lcd.raster.pane"));
    (*pane).set_requested_bounds(Rect{10.0, 10.0, 280.0, 56.0});
    (*pane).text = std::string{"8888"};
    (*root).add_child(pane);
    std::shared_ptr<LcdGauge> gauge = make_control<LcdGauge>(StableId("lcd.raster.gauge"));
    (*gauge).set_requested_bounds(Rect{10.0, 80.0, 280.0, 165.0});
    (*gauge).set_range(0.0, 100.0);
    (*gauge).tick_frequency = 2.0;
    (*gauge).value = 50.0;
    (*root).add_child(gauge);
    Window window(root, Size{300.0, 260.0});
    window.set_theme(familiar_theme(FamiliarTheme::gui_material));
    window.perform_layout();
    OffscreenAttachment attached(*raster, window);

    const std::optional<WindowCapture> dark = capture(attached);
    require(dark.has_value(), "the window is captured");
    if (!dark.has_value()) return;

    // The text is set onto the grid: "8888" lights dots in its first cells.
    const engine_lcd::DotBuffer& lit = (*pane).lit_dots();
    require(lit.columns() == 133U && lit.rows() == 21U, "gui.material's pane holds 133 x 21 dots");
    require(lit.lit_count() > 40U, "the digits light dots on the grid");
    bool beyond = false;
    for (std::uint32_t row = 0U; row < lit.rows(); ++row) {
        for (std::uint32_t column = 50U; column < lit.columns(); ++column) beyond = beyond || lit.lit(column, row);
    }
    require(!beyond, "nothing is lit past the four digits");

    // The film: study 1's grey-green base, lighter towards the upper left.
    const Pixel film = pixel_at(*dark, 2.0 * 250.0, 2.0 * 20.0);
    require(film.green > film.red && film.green > film.blue && film.green > 150 && film.green < 230,
            "the backing is the pearly grey-green film");
    const engine_lcd::LcdGridShape shape = (*pane).grid();
    // A lit dot is dark ink over the film.
    std::uint32_t lit_column = 0U;
    std::uint32_t lit_row = 0U;
    for (std::uint32_t row = 0U; row < lit.rows() && lit_column == 0U; ++row) {
        for (std::uint32_t column = 0U; column < lit.columns(); ++column) {
            if (lit.lit(column, row) && lit.lit(column + 1U, row) && lit.lit(column, row + 1U)) {
                lit_column = column;
                lit_row = row;
                break;
            }
        }
    }
    const double pitch = 2.0;
    const double dot_x = 2.0 * (10.0 + shape.left + (static_cast<double>(lit_column) + 0.4) * pitch);
    const double dot_y = 2.0 * (10.0 + shape.top + (static_cast<double>(lit_row) + 0.4) * pitch);
    const Pixel ink = pixel_at(*dark, dot_x, dot_y);
    require(brightness(ink) < brightness(film) / 2, "a lit dot is dark liquid-crystal ink");

    // Retained: the layers are kept, so a repaint with nothing changed
    // bakes nothing.
    const std::optional<WindowCapture> unchanged = capture(attached);
    require(unchanged.has_value(), "the window is captured again");
    const std::uint64_t settled = window.engine_parts().cache_statistics().bakes;
    const std::optional<WindowCapture> repainted = capture(attached);
    require(repainted.has_value() && window.engine_parts().cache_statistics().bakes == settled,
            "an unchanged repaint bakes nothing: the generators' layers are kept");

    // The lamp adds light on the same film, hottest at the lower edge, and
    // the dots stay dark over it.
    const double low_dark = mean_brightness(*dark, 2.0 * 200.0, 2.0 * 58.0, 40.0, 6.0);
    (*pane).backlight = LcdBacklight::on;
    const std::optional<WindowCapture> lit_up = capture(attached);
    require(lit_up.has_value(), "the lit window is captured");
    if (!lit_up.has_value()) return;
    const std::uint64_t lamp_bakes = window.engine_parts().cache_statistics().bakes - settled;
    require(lamp_bakes >= 1U && lamp_bakes <= 2U,
            "the lamp draws again the pane's film and dots alone: not its glass, not the gauge");
    const double low_lit = mean_brightness(*lit_up, 2.0 * 200.0, 2.0 * 58.0, 40.0, 6.0);
    require(low_lit > low_dark + 15.0, "the lamp adds light at the lower edge");
    const Pixel lamp_film = pixel_at(*lit_up, 2.0 * 200.0, 2.0 * 60.0);
    require(lamp_film.blue >= film.blue, "the aqua lamp tints the film towards blue-green");
    const Pixel lamp_ink = pixel_at(*lit_up, dot_x, dot_y);
    require(brightness(lamp_ink) < brightness(lamp_film) / 2, "the dots stay dark over the lamp");

    // The gauge: its red needle crosses the face above the pivot at 50%
    // (straight up), and its face is the same film.
    const Pixel needle = pixel_at(*lit_up, 2.0 * (10.0 + 140.0), 2.0 * (80.0 + 165.0 * 0.8 - 70.0));
    require(needle.red > needle.green + 60 && needle.red > needle.blue + 60, "the needle is a red blade");
    const Pixel face = pixel_at(*lit_up, 2.0 * 30.0, 2.0 * 230.0);
    require(face.green > face.red && face.green > 140, "the gauge's face is the film");

    // Forced high contrast: drawn plainly, with no film.
    const std::optional<WindowCapture> contrast = capture(attached, true);
    require(contrast.has_value(), "the high-contrast window is captured");
    if (!contrast.has_value()) return;
    const Pixel plain = pixel_at(*contrast, 2.0 * 250.0, 2.0 * 20.0);
    const bool film_like = plain.green > plain.red + 5 && plain.green > plain.blue + 5;
    require(!film_like, "in forced high contrast the pane is drawn plainly, without the film");
}

} // namespace

int main() {
    test_pane_and_gauge();
    if (failures != 0) return EXIT_FAILURE;
    std::cout << "gui_forms_lcd_pane_raster_tests: all tests passed\n";
    return EXIT_SUCCESS;
}
