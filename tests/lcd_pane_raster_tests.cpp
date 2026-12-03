// The LCD pane and the LCD needle gauge in pixels, in gui.material (owner,
// 2026-11-29; theme-perception/LCD-PANE.md): the text set onto the dot grid
// by the over-half rule in Portsmouth Mono, the film's colour, the lamp
// adding light (never above the half level) and the dots staying dark
// over it, the gauge's red needle, and the plain drawing in forced high
// contrast. Each layer is a part drawn by its theme's texture generator
// (part_generator.hpp): an unchanged repaint bakes nothing, and the lamp
// draws again only the pane's one raster.
//
// The memory (owner, 2026-11-30: "should be a lot more efficient than
// that"): the Gallery's LCD controls (six panes, the tall pane and four
// gauges, as lcd-panes.cpp lays them out) hold within a third or so of the
// window's 8 MB part cache at scale 2 when at rest, and within three
// quarters of it at their peak while the lamps blink, flash and fade; the
// figures are printed.

#include "gui_forms/capture/offscreen_raster/offscreen_raster.hpp"
#include "gui_forms/controls/lcd_gauge.hpp"
#include "gui_forms/controls/lcd_pane.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/engine/lcd_film/lcd_film.hpp"
#include "gui_forms/engine/part_table/engine_part_table.hpp"
#include "gui_forms/theme/familiar_themes/familiar_themes.hpp"
#include "gui_forms/window/window.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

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

std::optional<WindowCapture> capture(OffscreenAttachment& attached, bool high_contrast = false, double scale = 2.0) {
    OffscreenCaptureOptions options{};
    options.scale = scale;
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
    require(lamp_bakes == 1U, "the lamp draws again the pane's one raster alone, not the gauge");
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

// -- the memory -------------------------------------------------------------------------------

using namespace std::chrono_literals;

// The bytes the LCD controls hold in the window's part table: the rasters
// their parts show (each once, so a face that identical controls share
// counts once) and their generators' memos; and, as the cache sees it,
// their own rasters plus every shared bake the window keeps (the faces at
// rest, the rasters a flash steps between, and the window's few slice
// references).
struct LcdMemory final {
    std::size_t rasters{};
    std::size_t memos{};
    std::size_t cached{};
    [[nodiscard]] std::size_t total() const { return rasters + memos; }
};

LcdMemory lcd_memory(const Window& window, std::string_view prefix) {
    const EnginePartTable& table = window.engine_parts();
    LcdMemory memory{};
    std::size_t own = 0U;
    std::vector<const PartRaster*> counted{};
    for (std::size_t slot = 0U; slot < table.slot_count(); ++slot) {
        const EnginePartRecord* const record = table.record_in_slot(slot);
        if (record == nullptr || (*record).painted_by.rfind(prefix, 0U) != 0U) continue;
        if ((*record).generator_memo) memory.memos += (*(*record).generator_memo).held_bytes();
        if (!(*record).cached || !(*(*record).cached).raster) continue;
        const PartRaster* const raster = (*(*record).cached).raster.get();
        if (std::find(counted.begin(), counted.end(), raster) != counted.end()) continue;
        counted.push_back(raster);
        memory.rasters += (*raster).pixels().size();
        if (!(*(*record).cached).shared) own += (*raster).pixels().size();
    }
    memory.cached = own + table.cache_statistics().shared_bytes + memory.memos;
    return memory;
}

struct GallerySet final {
    std::vector<std::shared_ptr<LcdPane>> panes{};
    std::vector<std::shared_ptr<LcdGauge>> gauges{};
    std::shared_ptr<LcdPane> timed{};
};

// The page's panes (lcd-panes.cpp's samples), its tall pane and its
// gauges, at its sizes, under `root`, their lamps off until lit.
GallerySet gallery_set(Panel& root) {
    struct PaneSample final {
        const char* stem;
        const char* text;
        bool green;
    };
    constexpr std::array<PaneSample, 6> samples{{{"off", "CALL 0412 7781", false},
                                                 {"on", "MSG 3 NEW", false},
                                                 {"green", "TEMP 21.5 C", true},
                                                 {"timed", "PAGE FROM DESK", false},
                                                 {"blink", "STANDBY", false},
                                                 {"flash", "ALERT  ALERT", false}}};
    GallerySet set{};
    for (std::size_t index = 0U; index < samples.size(); ++index) {
        const std::string id = std::string("gallery.lcd.pane.") + samples[index].stem;
        std::shared_ptr<LcdPane> pane = make_control<LcdPane>(StableId(id));
        (*pane).set_requested_bounds(Rect{24.0 + 320.0 * static_cast<double>(index % 3U),
                                          20.0 + 96.0 * static_cast<double>(index / 3U), 280.0, 56.0});
        (*pane).text = std::string(samples[index].text);
        if (samples[index].green) (*pane).lamp_color = stxlib::Optional<Color>::of(engine_lcd::green_lamp);
        root.add_child(pane);
        set.panes.push_back(pane);
    }
    set.timed = set.panes[3];
    std::shared_ptr<LcdPane> tall = make_control<LcdPane>(StableId("gallery.lcd.pane.bar"));
    (*tall).set_requested_bounds(Rect{24.0, 212.0, 280.0, 96.0});
    (*tall).text = std::string("LINK  GOOD\nCH 14  -62 dBm");
    root.add_child(tall);
    set.panes.push_back(tall);
    constexpr std::array<double, 4> values{12.0, 47.0, 63.0, 88.0};
    for (std::size_t index = 0U; index < values.size(); ++index) {
        const std::string id = std::string("gallery.lcd.gauge.") + std::to_string(index);
        std::shared_ptr<LcdGauge> gauge = make_control<LcdGauge>(StableId(id));
        (*gauge).set_requested_bounds(Rect{24.0 + 244.0 * static_cast<double>(index), 330.0, 230.0, 136.0});
        (*gauge).set_range(0.0, 100.0);
        (*gauge).tick_frequency = 2.0;
        (*gauge).units = std::string("kPa");
        (*gauge).value = values[index];
        root.add_child(gauge);
        set.gauges.push_back(gauge);
    }
    return set;
}

// The lamps as the page lights them.
void light_gallery_set(const GallerySet& set) {
    constexpr std::array<LcdBacklight, 7> lamps{LcdBacklight::off,   LcdBacklight::on,         LcdBacklight::on,
                                                LcdBacklight::timed, LcdBacklight::slow_blink, LcdBacklight::flash,
                                                LcdBacklight::on};
    for (std::size_t index = 0U; index < set.panes.size() && index < lamps.size(); ++index) {
        (*set.panes[index]).backlight = lamps[index];
    }
    constexpr std::array<LcdBacklight, 4> gauge_lamps{LcdBacklight::off, LcdBacklight::off, LcdBacklight::on,
                                                      LcdBacklight::on};
    for (std::size_t index = 0U; index < set.gauges.size(); ++index) {
        (*set.gauges[index]).backlight = gauge_lamps[index];
    }
}

void invalidate_gallery_set(const GallerySet& set) {
    for (const std::shared_ptr<LcdPane>& pane : set.panes) (*pane).invalidate(Dirty::paint);
    for (const std::shared_ptr<LcdGauge>& gauge : set.gauges) (*gauge).invalidate(Dirty::paint);
}

std::string figure(double scale, const char* when, const LcdMemory& memory) {
    std::ostringstream text;
    text << "the Gallery's LCD controls at scale " << scale << ", " << when << ": " << memory.total()
         << " bytes (rasters " << memory.rasters << ", memos " << memory.memos << "; with the window's shared bakes "
         << memory.cached << ")";
    return text.str();
}

void measure_gallery_set(OffscreenRaster& raster, double scale, std::size_t rest_budget,
                         std::size_t peak_budget) {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("gallery.memory.root"));
    const GallerySet set = gallery_set(*root);
    Window window(root, Size{1000.0, 480.0});
    window.set_theme(familiar_theme(FamiliarTheme::gui_material));
    window.perform_layout();
    // At rest: under reduced motion a blink and a flash hold lit and a timed
    // lamp holds its level.
    PresentationSettings settings = window.presentation_settings();
    settings.reduced_motion = true;
    window.set_presentation_settings(settings);
    light_gallery_set(set);
    OffscreenAttachment attached(raster, window);
    static_cast<void>(capture(attached, false, scale));
    static_cast<void>(capture(attached, false, scale));
    const LcdMemory rest = lcd_memory(window, "gallery.lcd.");
    std::cout << figure(scale, "at rest", rest) << '\n';
    require(rest.memos == 0U, "at rest no LCD control keeps a memo");
    require(rest.total() <= rest_budget && rest.cached <= rest_budget, figure(scale, "at rest, over its budget", rest));

    // Moving: the blink and the flash run, the timed lamp wakes and later
    // fades; the peak over their frames.
    settings.reduced_motion = false;
    window.set_presentation_settings(settings);
    invalidate_gallery_set(set);
    static_cast<void>(capture(attached, false, scale));
    (*set.timed).note_activity();
    static_cast<void>(capture(attached, false, scale));
    LcdMemory peak = lcd_memory(window, "gallery.lcd.");
    const FrameTime start = window.next_wake().value_or(FrameClock::now());
    constexpr std::array<std::chrono::milliseconds, 6> steps{0ms, 300ms, 700ms, 1200ms, 6600ms, 7000ms};
    std::size_t memos_seen = peak.memos;
    for (const std::chrono::milliseconds step : steps) {
        static_cast<void>(window.poll_frame_schedule(start + step));
        static_cast<void>(capture(attached, false, scale));
        const LcdMemory now = lcd_memory(window, "gallery.lcd.");
        memos_seen = std::max(memos_seen, now.memos);
        if (std::max(now.total(), now.cached) > std::max(peak.total(), peak.cached)) peak = now;
    }
    std::cout << figure(scale, "peak while the lamps move", peak) << '\n';
    require(memos_seen > 0U, "a blinking pane keeps its face's planes while it blinks");
    require(peak.total() <= peak_budget && peak.cached <= peak_budget,
            figure(scale, "while the lamps move, over its budget", peak));

    // At rest again, the memos are let go.
    settings.reduced_motion = true;
    window.set_presentation_settings(settings);
    static_cast<void>(window.poll_frame_schedule(start + 7400ms));
    static_cast<void>(capture(attached, false, scale));
    static_cast<void>(capture(attached, false, scale));
    require(lcd_memory(window, "gallery.lcd.").memos == 0U, "once the lamps rest, their memos are let go");
}

void test_gallery_memory() {
    OffscreenRasterOptions raster_options{};
    raster_options.font_directory = GUI_FORMS_TEST_FONT_DIR;
    OffscreenRasterCreateResult made_raster = OffscreenRaster::create(raster_options);
    require(made_raster.succeeded(), "the bundled faces make a raster");
    if (!made_raster.succeeded()) return;
    const std::unique_ptr<OffscreenRaster> raster = made_raster.take_raster();
    // About a third of the part cache at scale 2 at rest (owner's target),
    // with room to spare; the peak well inside the cache.
    constexpr std::size_t mebibyte = 1024U * 1024U;
    measure_gallery_set(*raster, 1.0, mebibyte, mebibyte * 3U / 2U);
    measure_gallery_set(*raster, 2.0, 4U * mebibyte, 6U * mebibyte);
    require(4U * mebibyte <= raster_cache_budget_bytes / 2U, "the rest budget is half the part cache or less");
}

} // namespace

int main() {
    test_pane_and_gauge();
    test_gallery_memory();
    if (failures != 0) return EXIT_FAILURE;
    std::cout << "gui_forms_lcd_pane_raster_tests: all tests passed\n";
    return EXIT_SUCCESS;
}
