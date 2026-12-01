// The familiar themes' buttons in pixels (GUI.Forms 1.0.7, the macos-style
// Accent button): drawn through the offscreen raster in every familiar
// theme, light and dark, an accent button, a default push button and a
// plain push button each show their label in a colour that stands apart
// from their face. The face is sampled inside the button's left edge, away
// from the label; the label is the pixel of the button's middle that
// differs most from the face. Each pair is held to a contrast ratio of 3:1
// (WCAG's large-text and component minimum; the anti-aliased label's
// stems are fully covered at scale 2).
//
// The defect it holds: macos-style's light parts sheet painted every
// button's face white (`button::part(face)`), the accent button's too,
// under the accent family's white text, so the Gallery's Accent button was
// blank. The contrast report (familiar_themes_tests) reads recipes only and
// could not see a part rule's face.
//
// With GUI_FORMS_PREVIEW_DIR set, the test also writes each capture as
// <dir>/accent_<theme>_<scheme>_<button>.png.

#include "gui_forms/capture/offscreen_raster/offscreen_raster.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/button_values.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/theme/familiar_themes/familiar_themes.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/presentation/colour_scheme.hpp"
#include "gui_forms/window/window.hpp"
#include "support/test_paths.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <stxlib/optional.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;

int failures = 0;

void require(bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << "gui_forms_familiar_accent_button_raster_tests: " << message << '\n';
    ++failures;
}

// The three buttons, side by side in one window.
struct ButtonWindow final {
    std::shared_ptr<Panel> root;
    std::shared_ptr<Button> accent;
    std::shared_ptr<Button> preferred;
    std::shared_ptr<Button> plain;
    std::unique_ptr<Window> window;
};

constexpr Size button_size{140.0, 32.0};

ButtonWindow button_window() {
    ButtonWindow made;
    made.root = make_control<Panel>(StableId("root"));
    made.accent = make_control<Button>(StableId("root.accent"), "Accent");
    (*made.accent).visual_style = ButtonVisualStyle::accent;
    (*made.accent).set_requested_bounds({8.0, 8.0, button_size.width, button_size.height});
    (*made.root).add_child(made.accent);
    made.preferred = make_control<Button>(StableId("root.default"), "Default");
    (*made.preferred).set_requested_bounds({156.0, 8.0, button_size.width, button_size.height});
    (*made.root).add_child(made.preferred);
    made.plain = make_control<Button>(StableId("root.plain"), "Push");
    (*made.plain).set_requested_bounds({304.0, 8.0, button_size.width, button_size.height});
    (*made.root).add_child(made.plain);
    made.window = std::make_unique<Window>(made.root, Size{452.0, 48.0});
    (*made.window).set_active(true);
    (*made.window).set_accept_button(made.preferred);
    (*made.window).perform_layout();
    return made;
}

struct Rgb final {
    double red{};
    double green{};
    double blue{};
};

// The pixel at (x, y) of `picture`, made straight from premultiplied BGRA
// (the window's backplane is opaque, so alpha is 255 inside the button).
Rgb pixel_at(const WindowCapture& picture, std::uint32_t x, std::uint32_t y) {
    const std::size_t at = (static_cast<std::size_t>(y) * picture.pixel_width + x) * 4U;
    const double blue = static_cast<double>(static_cast<unsigned>(picture.bgra[at]));
    const double green = static_cast<double>(static_cast<unsigned>(picture.bgra[at + 1U]));
    const double red = static_cast<double>(static_cast<unsigned>(picture.bgra[at + 2U]));
    const double alpha = static_cast<double>(static_cast<unsigned>(picture.bgra[at + 3U]));
    Rgb colour{};
    if (alpha <= 0.0) return colour;
    const double unpremultiply = 255.0 / alpha;
    colour.red = red * unpremultiply;
    colour.green = green * unpremultiply;
    colour.blue = blue * unpremultiply;
    return colour;
}

// WCAG 2's relative luminance of an sRGB channel in [0, 255].
double linear_channel(double channel) {
    const double unit = channel / 255.0;
    const double linear = unit <= 0.04045 ? unit / 12.92 : std::pow((unit + 0.055) / 1.055, 2.4);
    return linear;
}

double luminance(Rgb colour) {
    const double value = 0.2126 * linear_channel(colour.red) + 0.7152 * linear_channel(colour.green) +
                         0.0722 * linear_channel(colour.blue);
    return value;
}

double contrast_ratio(Rgb first, Rgb second) {
    const double a = luminance(first);
    const double b = luminance(second);
    const double lighter = a > b ? a : b;
    const double darker = a > b ? b : a;
    const double ratio = (lighter + 0.05) / (darker + 0.05);
    return ratio;
}

void write_preview(const WindowCapture& picture, const std::string& name) {
    const char* const directory = std::getenv("GUI_FORMS_PREVIEW_DIR");
    if (directory == nullptr || *directory == '\0') return;
    std::vector<std::byte> png;
    if (!encode_window_capture_png(picture, png)) return;
    std::ofstream out(std::string(directory) + "/" + name + ".png", std::ios::binary);
    out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
}

constexpr double capture_scale = 2.0;
constexpr double minimum_ratio = 3.0;

// The face, sampled ten units inside the button's left edge at its middle
// (clear of every theme's border, default ring and keylines, and of the
// centred label), and the label: the pixel of the middle third that
// differs most from the face. Their contrast ratio must reach the minimum.
void check_button(OffscreenAttachment& attached, const std::shared_ptr<Button>& button, ColourScheme scheme,
                  const std::string& name) {
    OffscreenCaptureOptions options{};
    options.scale = capture_scale;
    options.colour_scheme = stxlib::Optional<ColourScheme>::of(scheme);
    options.include_overlays = false;
    const std::optional<WindowCapture> picture = attached.capture_control(button, options);
    require(picture.has_value(), name + ": the button is captured");
    if (!picture) return;
    write_preview(*picture, "accent_" + name);
    const WindowCapture& shot = *picture;
    require(shot.pixel_width >= 40U && shot.pixel_height >= 20U, name + ": the capture has the button's size");
    if (shot.pixel_width < 40U || shot.pixel_height < 20U) return;
    const std::uint32_t middle_row = shot.pixel_height / 2U;
    const std::uint32_t face_column = static_cast<std::uint32_t>(10.0 * capture_scale);
    const Rgb face = pixel_at(shot, face_column, middle_row);
    const std::uint32_t left = shot.pixel_width / 3U;
    const std::uint32_t right = shot.pixel_width - shot.pixel_width / 3U;
    const std::uint32_t top = shot.pixel_height / 3U;
    const std::uint32_t bottom = shot.pixel_height - shot.pixel_height / 3U;
    double best = 1.0;
    for (std::uint32_t y = top; y < bottom; ++y) {
        for (std::uint32_t x = left; x < right; ++x) {
            const double ratio = contrast_ratio(face, pixel_at(shot, x, y));
            if (ratio > best) best = ratio;
        }
    }
    char line[160]{};
    std::snprintf(line, sizeof(line), "%s: face #%02X%02X%02X, label contrast %.2f (at least %.1f)", name.c_str(),
                  static_cast<unsigned>(face.red), static_cast<unsigned>(face.green),
                  static_cast<unsigned>(face.blue), best, minimum_ratio);
    std::cout << line << '\n';
    require(best >= minimum_ratio, std::string(line) + ": the label stands apart from the face");
}

void test_every_familiar_theme() {
    OffscreenRasterOptions options{};
    options.font_directory = GUI_FORMS_TEST_FONT_DIR;
    OffscreenRasterCreateResult made_raster = OffscreenRaster::create(options);
    require(made_raster.succeeded(), "the bundled faces make a raster");
    if (!made_raster.succeeded()) return;
    const std::unique_ptr<OffscreenRaster> raster = made_raster.take_raster();
    ButtonWindow made = button_window();
    OffscreenAttachment attached(*raster, *made.window);
    require((*made.preferred).default_button.read(), "the accept button draws as the default");
    constexpr std::array<ColourScheme, 2> schemes{ColourScheme::light, ColourScheme::dark};
    for (std::size_t index = 0U; index < familiar_theme_count; ++index) {
        const FamiliarTheme which = static_cast<FamiliarTheme>(index);
        (*made.window).set_theme_override(familiar_theme(which));
        const std::string id(familiar_theme_id(which));
        for (const ColourScheme scheme : schemes) {
            const std::string prefix = id + (scheme == ColourScheme::dark ? "_dark" : "_light");
            check_button(attached, made.accent, scheme, prefix + "_accent");
            check_button(attached, made.preferred, scheme, prefix + "_default");
            check_button(attached, made.plain, scheme, prefix + "_plain");
        }
    }
}

} // namespace

int main() {
    test_every_familiar_theme();
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "familiar accent buttons: every label stands apart from its face\n";
    return 0;
}
