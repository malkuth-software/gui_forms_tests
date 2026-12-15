// The overlay image on screen (owner, 2026-11-29; MaterialOverlay): a
// panel's face with `overlay-image: url("bundle:window-light") right
// bottom / 520px screen`, captured offscreen, shows the window light at
// its lower right, brighter than its plain grey face, and nothing at its
// upper left, where the image does not reach: there it has the same bytes
// as the same face without the overlay. The engine draws the light as an
// image over the part's raster (a screen paint group clipped to the
// face), not in the material bake.

#include "gui_forms/capture/offscreen_raster/offscreen_raster.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/resources/image_registry/image_registry.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/theme.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"
#include "gui_forms/theme/theme_compiler/theme_compiler.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/test_paths.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;

int failures = 0;

void require(bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << "gui_forms_overlay_image_capture_tests: " << message << '\n';
    failures = failures + 1;
}

// A flat grey well, square-cornered and without a border, so that the
// light is the only thing that differs across the face.
constexpr std::string_view plain_sheet = ":family(panel)::role(face) {\n"
                                         "  primitive: material;\n"
                                         "  background: #707070;\n"
                                         "  border: none;\n"
                                         "  border-radius: 0;\n"
                                         "}\n";
constexpr std::string_view lit_sheet = ":family(panel)::role(face) {\n"
                                       "  primitive: material;\n"
                                       "  background: #707070;\n"
                                       "  border: none;\n"
                                       "  border-radius: 0;\n"
                                       "  overlay-image: url(\"bundle:window-light\") right bottom / 520px screen;\n"
                                       "}\n";

// The well's size: the light, 520 x 327 units at the lower right, starts
// at (180, 123), clear of an upper-left region of (16, 16) to (160, 110).
constexpr double well_width = 700.0;
constexpr double well_height = 450.0;

std::shared_ptr<const Theme> compiled_theme(std::string_view sheet, std::string_view name, ImageRegistry& images) {
    const ThemeLibrary library{};
    ThemeCompileOptions options{};
    options.controls = stock_control_anatomies();
    const ThemePackage package = theme_sheet_package(sheet, name);
    const ThemeCompileResult compiled = compile_theme_package(package, library, images, options);
    require(compiled.succeeded(), std::string(name) + ": the sheet compiles");
    if (!compiled.succeeded()) {
        for (const ThemeCompileDiagnostic& diagnostic : compiled.diagnostics()) {
            std::cerr << "  " << format_theme_diagnostic(diagnostic) << '\n';
        }
        return nullptr;
    }
    return compiled.theme();
}

// The mean of the three colour channels over capture pixels [x0, x1) x
// [y0, y1), and the largest difference of one channel between `left` and
// `right` there.
struct RegionReading final {
    double mean{};
    std::uint32_t largest_difference{};
};

RegionReading read_region(const WindowCapture& left, const WindowCapture& right, std::uint32_t x0, std::uint32_t y0,
                          std::uint32_t x1, std::uint32_t y1) {
    RegionReading reading{};
    double sum = 0.0;
    double count = 0.0;
    for (std::uint32_t y = y0; y < y1; ++y) {
        for (std::uint32_t x = x0; x < x1; ++x) {
            const std::size_t at = (static_cast<std::size_t>(y) * left.pixel_width + x) * 4U;
            for (std::size_t channel = 0U; channel < 3U; ++channel) {
                const std::uint32_t own = std::to_integer<std::uint32_t>(left.bgra[at + channel]);
                const std::uint32_t other = std::to_integer<std::uint32_t>(right.bgra[at + channel]);
                sum = sum + static_cast<double>(own);
                count = count + 1.0;
                const std::uint32_t difference = own > other ? own - other : other - own;
                reading.largest_difference = std::max(reading.largest_difference, difference);
            }
        }
    }
    reading.mean = count > 0.0 ? sum / count : 0.0;
    return reading;
}

// The well captured in `theme` at `scale`, without the window behind it.
std::optional<WindowCapture> capture_well(OffscreenAttachment& attached, Window& window,
                                          const std::shared_ptr<Panel>& well, const std::shared_ptr<const Theme>& theme,
                                          double scale) {
    window.set_theme(theme);
    window.perform_layout();
    OffscreenCaptureOptions options{};
    options.scale = scale;
    options.include_backplane = false;
    std::optional<WindowCapture> picture = attached.capture_control(well, options);
    return picture;
}

void test_light_at_the_lower_right() {
    OffscreenRasterOptions raster_options{};
    raster_options.font_directory = GUI_FORMS_TEST_FONT_DIR;
    OffscreenRasterCreateResult made_raster = OffscreenRaster::create(raster_options);
    require(made_raster.succeeded(), "the bundled faces make a raster");
    if (!made_raster.succeeded()) return;
    const std::unique_ptr<OffscreenRaster> raster = made_raster.take_raster();
    // The registry outlives the themes, which own images loaded into it.
    ImageRegistry images{};
    const std::shared_ptr<const Theme> plain = compiled_theme(plain_sheet, "overlay-plain", images);
    const std::shared_ptr<const Theme> lit = compiled_theme(lit_sheet, "overlay-lit", images);
    if (plain == nullptr || lit == nullptr) return;

    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("root"));
    const std::shared_ptr<Panel> well = make_control<Panel>(StableId("root.well"));
    (*well).set_requested_bounds({20.0, 20.0, well_width, well_height});
    (*root).add_child(well);
    Window window(root, Size{well_width + 40.0, well_height + 40.0});
    window.set_active(true);
    window.perform_layout();
    OffscreenAttachment attached(*raster, window);
    const double scales[] = {1.0, 2.0};
    for (const double scale : scales) {
        const std::string at_scale = " (scale " + std::to_string(static_cast<int>(scale)) + ")";
        const std::optional<WindowCapture> without = capture_well(attached, window, well, plain, scale);
        const std::optional<WindowCapture> with = capture_well(attached, window, well, lit, scale);
        require(without.has_value() && with.has_value(), "both wells are captured" + at_scale);
        if (!without.has_value() || !with.has_value()) continue;
        require((*with).pixel_width == (*without).pixel_width && (*with).pixel_height == (*without).pixel_height &&
                    (*with).pixel_width == static_cast<std::uint32_t>(well_width * scale),
                "the captures cover the well" + at_scale);
        if ((*with).pixel_width != (*without).pixel_width || (*with).pixel_height != (*without).pixel_height) continue;
        const std::uint32_t k = static_cast<std::uint32_t>(scale);
        // The upper left, where the light does not reach: the same bytes.
        const RegionReading upper_lit = read_region(*with, *without, 16U * k, 16U * k, 160U * k, 110U * k);
        require(upper_lit.largest_difference == 0U, "no light at the upper left" + at_scale);
        // The lower right, inside the face, where the light piles up: the
        // screened light brightens the grey.
        const RegionReading lower_lit = read_region(*with, *without, 560U * k, 360U * k, 680U * k, 430U * k);
        const RegionReading lower_plain = read_region(*without, *with, 560U * k, 360U * k, 680U * k, 430U * k);
        require(lower_lit.mean > lower_plain.mean + 4.0, "the light brightens the lower right" + at_scale + ": " +
                                                             std::to_string(lower_lit.mean) + " against " +
                                                             std::to_string(lower_plain.mean));
        require(lower_lit.mean > upper_lit.mean + 4.0, "the lower right is lighter than the upper left" + at_scale);
        // Without the overlay the lower right is the face's own grey
        // (0x70), so the brightening there is the light's alone.
        require(lower_plain.mean >= 111.0 && lower_plain.mean <= 113.0, "the plain face is its grey" + at_scale);
    }
}

// A clear layer over the whole window (as a popup's overlay layer is: a
// panel whose authored ground is transparent) adds nothing (owner
// 2026-11-29: opening a drop-down relit the scene). The lit sheet styles
// every panel's face, so without the authored-ground rule the layer would
// draw the window light at its own lower right and a rim round the window.
// The window is captured whole without the layer, then with it, and twice
// with it (a repeated paint composites the light once): the same bytes.
void test_clear_layer_adds_nothing() {
    OffscreenRasterOptions raster_options{};
    raster_options.font_directory = GUI_FORMS_TEST_FONT_DIR;
    OffscreenRasterCreateResult made_raster = OffscreenRaster::create(raster_options);
    require(made_raster.succeeded(), "the bundled faces make a raster (clear layer)");
    if (!made_raster.succeeded()) return;
    const std::unique_ptr<OffscreenRaster> raster = made_raster.take_raster();
    ImageRegistry images{};
    const std::shared_ptr<const Theme> lit = compiled_theme(lit_sheet, "overlay-lit-layer", images);
    if (lit == nullptr) return;
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("root"));
    // The layer fills the root exactly, and with auto_scroll (on by
    // default) its margin pushes the root's scroll extent past it: a bar
    // would show down the right (b20: the first change at device 1448,0).
    (*root).auto_scroll = false;
    const std::shared_ptr<Panel> well = make_control<Panel>(StableId("root.well"));
    (*well).set_requested_bounds({20.0, 20.0, well_width, well_height});
    (*root).add_child(well);
    const Size window_size{well_width + 40.0, well_height + 40.0};
    Window window(root, window_size);
    window.set_active(true);
    window.set_theme(lit);
    window.perform_layout();
    OffscreenAttachment attached(*raster, window);
    OffscreenCaptureOptions options{};
    options.scale = 2.0;
    options.include_backplane = false;
    const std::optional<WindowCapture> without = attached.capture_window(options);
    const std::shared_ptr<Panel> layer = make_control<Panel>(StableId("root.layer"));
    (*layer).set_requested_bounds({0.0, 0.0, window_size.width, window_size.height});
    (*layer).set_background(Color::rgba(0, 0, 0, 0));
    (*root).add_child(layer);
    window.perform_layout();
    const std::optional<WindowCapture> with = attached.capture_window(options);
    const std::optional<WindowCapture> again = attached.capture_window(options);
    require(without.has_value() && with.has_value() && again.has_value(), "the window is captured (clear layer)");
    if (!without.has_value() || !with.has_value() || !again.has_value()) return;
    if ((*with).bgra != (*without).bgra && (*with).bgra.size() == (*without).bgra.size()) {
        std::size_t differing = 0U;
        std::size_t first = (*with).bgra.size();
        for (std::size_t at = 0U; at + 3U < (*with).bgra.size(); at += 4U) {
            const bool same = (*with).bgra[at] == (*without).bgra[at] &&
                              (*with).bgra[at + 1U] == (*without).bgra[at + 1U] &&
                              (*with).bgra[at + 2U] == (*without).bgra[at + 2U] &&
                              (*with).bgra[at + 3U] == (*without).bgra[at + 3U];
            if (same) continue;
            ++differing;
            if (first == (*with).bgra.size()) first = at / 4U;
        }
        const std::size_t width = (*with).pixel_width == 0U ? 1U : (*with).pixel_width;
        std::cerr << "clear layer: " << differing << " pixels differ, the first at " << first % width << ","
                  << first / width << " (device pixels)\n";
    }
    require((*with).bgra == (*without).bgra, "a clear layer over the window adds nothing");
    require((*again).bgra == (*with).bgra, "a repeated paint gives the same bytes");
}

// Each well draws its own variant of the light (owner 2026-11-29: not one
// repeated fingerprint), chosen by its control's stable ID, and keeps it
// from paint to paint. Two wells of one size, root.well (variant 1 of 6 by
// its ID's hash) and root.first (variant 5): their lower right corners
// differ, and a well captured again has the same bytes.
void test_wells_draw_their_own_light() {
    OffscreenRasterOptions raster_options{};
    raster_options.font_directory = GUI_FORMS_TEST_FONT_DIR;
    OffscreenRasterCreateResult made_raster = OffscreenRaster::create(raster_options);
    require(made_raster.succeeded(), "the bundled faces make a raster (variants)");
    if (!made_raster.succeeded()) return;
    const std::unique_ptr<OffscreenRaster> raster = made_raster.take_raster();
    ImageRegistry images{};
    const std::shared_ptr<const Theme> lit = compiled_theme(lit_sheet, "overlay-lit-variants", images);
    if (lit == nullptr) return;
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("root"));
    const std::shared_ptr<Panel> one = make_control<Panel>(StableId("root.well"));
    const std::shared_ptr<Panel> two = make_control<Panel>(StableId("root.first"));
    (*one).set_requested_bounds({20.0, 20.0, well_width, well_height});
    (*two).set_requested_bounds({40.0 + well_width, 20.0, well_width, well_height});
    (*root).add_child(one);
    (*root).add_child(two);
    Window window(root, Size{well_width * 2.0 + 60.0, well_height + 40.0});
    window.set_active(true);
    window.set_theme(lit);
    window.perform_layout();
    OffscreenAttachment attached(*raster, window);
    OffscreenCaptureOptions options{};
    options.scale = 1.0;
    options.include_backplane = false;
    const std::optional<WindowCapture> first = attached.capture_control(one, options);
    const std::optional<WindowCapture> second = attached.capture_control(two, options);
    const std::optional<WindowCapture> again = attached.capture_control(one, options);
    require(first.has_value() && second.has_value() && again.has_value(), "the wells are captured (variants)");
    if (!first.has_value() || !second.has_value() || !again.has_value()) return;
    const RegionReading corner = read_region(*first, *second, 520U, 300U, 690U, 440U);
    require(corner.largest_difference > 8U, "two wells draw different light: largest difference " +
                                                std::to_string(corner.largest_difference));
    require((*again).bgra == (*first).bgra, "a well keeps its light from paint to paint");
}

} // namespace

int main() {
    test_light_at_the_lower_right();
    test_clear_layer_adds_nothing();
    test_wells_draw_their_own_light();
    if (failures > 0) {
        std::cerr << "gui_forms_overlay_image_capture_tests: " << failures << " failures\n";
        return 1;
    }
    return 0;
}
