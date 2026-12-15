// The window's focus ring (gui-study item 26) in pixels: the MCP band's
// sweep made small, sapphire with gold, around the active control. The
// class hunted is a ring the screen does not show where focus is: a ring a
// panel's clip or a scroll viewport cuts, a ring around what the user
// cannot see, a ring left behind when focus moves, a ring shown without the
// focus cue, a ring whose width follows the logical scale instead of the
// device pixel, a ring that moves under reduced motion, and a ring that
// leaks into a control's own picture.
//
// The two rules the cases read:
// 1. The ring belongs to the window, drawn above all controls as an
//    overlay, clipped only by the window. It goes around the part of the
//    focused control the user can see: a control its panel clips is ringed
//    around its visible part, the ring lying its outset past the panel's
//    edge; a control wholly out of view has none.
// 2. A window capture has the ring; a control capture is the control's own
//    paint and has none, even within its margin. The outer ring is read
//    from window captures only.
//
// The captures are the owner's artefacts: with GUI_FORMS_PREVIEW_DIR set,
// the program writes focus-ring-<scheme>-<scale>x.png (light and dark, 100%
// and 200%, a rounded key, a field and a key half outside its panel) and
// focus-ring-high-contrast.png there for the integrator to hand over.

#include "gui_forms/capture/offscreen_raster/offscreen_raster.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/layout/viewport_fit/viewport_fit.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/test_paths.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace {
using namespace gui_forms;

int failures = 0;

void require(bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << "gui_forms_focus_ring_raster_tests: " << message << '\n';
    ++failures;
}

// The ring's physical lengths, as the window draws them.
constexpr double ring_width_device = 3.0;
constexpr double ring_offset_device = 2.0;

struct RingWindow final {
    std::shared_ptr<Panel> root;
    std::shared_ptr<Button> first;
    std::shared_ptr<TextBox> field;
    std::shared_ptr<Panel> well;
    std::shared_ptr<Button> clipped;
    std::shared_ptr<Button> hidden;
    std::unique_ptr<Window> window;
};

constexpr Rect first_bounds{16.0, 16.0, 100.0, 30.0};
constexpr Rect field_bounds{140.0, 16.0, 120.0, 26.0};
constexpr Rect well_bounds{16.0, 70.0, 120.0, 50.0};
// In the well's coordinates: its right part lies outside the well.
constexpr Rect clipped_bounds{60.0, 10.0, 100.0, 30.0};
// In the well's coordinates: wholly outside the well, so never seen.
constexpr Rect hidden_bounds{130.0, 10.0, 40.0, 30.0};

RingWindow ring_window() {
    RingWindow made;
    made.root = make_control<Panel>(StableId("root"));
    made.first = make_control<Button>(StableId("root.first"), "Rounded key");
    (*made.first).set_requested_bounds(first_bounds);
    made.field = make_control<TextBox>(StableId("root.field"));
    (*made.field).set_requested_bounds(field_bounds);
    made.well = make_control<Panel>(StableId("root.well"));
    (*made.well).set_requested_bounds(well_bounds);
    // A plain clip: no scrolling, so focus brings nothing into view and the
    // keys stay where they are placed.
    (*made.well).auto_scroll = false;
    // And no contain: a Windows Forms panel contains overflowing content
    // by default (decision 4), which would scale the clipped key to fit.
    (*made.well).viewport_fit = ViewportFit{OverflowAnswer::clip};
    made.clipped = make_control<Button>(StableId("root.well.clipped"), "Half outside");
    (*made.clipped).set_requested_bounds(clipped_bounds);
    made.hidden = make_control<Button>(StableId("root.well.hidden"), "Hidden");
    (*made.hidden).set_requested_bounds(hidden_bounds);
    (*made.root).add_child(made.first);
    (*made.root).add_child(made.field);
    (*made.root).add_child(made.well);
    (*made.well).add_child(made.clipped);
    (*made.well).add_child(made.hidden);
    made.window = std::make_unique<Window>(made.root, Size{280.0, 136.0});
    (*made.window).set_active(true);
    (*made.window).perform_layout();
    return made;
}

void set_reduced_motion(Window& window, bool reduced) {
    PresentationSettings settings = window.presentation_base();
    settings.reduced_motion = reduced;
    window.set_presentation_settings(settings);
}

void press_tab(Window& window) {
    KeyEvent tab{};
    tab.action = KeyAction::down;
    tab.physical_key = PhysicalKey::tab;
    static_cast<void>(window.dispatch_key(tab));
    KeyEvent release = tab;
    release.action = KeyAction::up;
    static_cast<void>(window.dispatch_key(release));
}

struct Pixel final {
    std::uint8_t blue{};
    std::uint8_t green{};
    std::uint8_t red{};
    std::uint8_t alpha{};
};

Pixel pixel_at(const WindowCapture& picture, Point logical) {
    const double x = std::floor(logical.x * picture.scale);
    const double y = std::floor(logical.y * picture.scale);
    Pixel pixel{};
    if (x < 0.0 || y < 0.0 || x >= static_cast<double>(picture.pixel_width) ||
        y >= static_cast<double>(picture.pixel_height)) {
        return pixel;
    }
    const std::size_t index =
        (static_cast<std::size_t>(y) * picture.pixel_width + static_cast<std::size_t>(x)) * 4U;
    pixel.blue = static_cast<std::uint8_t>(picture.bgra[index]);
    pixel.green = static_cast<std::uint8_t>(picture.bgra[index + 1U]);
    pixel.red = static_cast<std::uint8_t>(picture.bgra[index + 2U]);
    pixel.alpha = static_cast<std::uint8_t>(picture.bgra[index + 3U]);
    return pixel;
}

// Sapphire: blue well above red and green.
bool sapphire(Pixel pixel) {
    const bool blue = static_cast<int>(pixel.blue) > static_cast<int>(pixel.red) + 60 &&
                      static_cast<int>(pixel.blue) > static_cast<int>(pixel.green) + 30;
    return blue;
}

bool same_pixel(Pixel left, Pixel right) {
    const bool same = left.blue == right.blue && left.green == right.green && left.red == right.red &&
                      left.alpha == right.alpha;
    return same;
}

// The middle of the ring's stroke above `bounds` (window coordinates), half
// way along its top edge, at `scale`.
Point ring_top(Rect bounds, double scale) {
    const double outset = (ring_offset_device + ring_width_device * 0.5) / scale;
    const Point point{bounds.x + bounds.width * 0.5, bounds.y - outset};
    return point;
}

// The middle of the ring's stroke right of `bounds`, half way down.
Point ring_right(Rect bounds, double scale) {
    const double outset = (ring_offset_device + ring_width_device * 0.5) / scale;
    const Point point{bounds.x + bounds.width + outset, bounds.y + bounds.height * 0.5};
    return point;
}

std::optional<WindowCapture> capture(OffscreenAttachment& attached, double scale, ColourScheme scheme,
                                     bool high_contrast) {
    OffscreenCaptureOptions options{};
    options.scale = scale;
    options.colour_scheme.set(scheme);
    options.high_contrast.set(high_contrast);
    std::optional<WindowCapture> picture = attached.capture_window(options);
    return picture;
}

void write_preview(const WindowCapture& picture, const std::string& name) {
    const char* const directory = std::getenv("GUI_FORMS_PREVIEW_DIR");
    if (directory == nullptr || *directory == '\0') return;
    std::vector<std::byte> png;
    if (!encode_window_capture_png(picture, png)) return;
    std::ofstream out(std::string(directory) + "/" + name + ".png", std::ios::binary);
    out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
}

std::unique_ptr<OffscreenRaster> make_raster() {
    OffscreenRasterOptions options{};
    options.font_directory = GUI_FORMS_TEST_FONT_DIR;
    OffscreenRasterCreateResult made = OffscreenRaster::create(options);
    require(made.succeeded(), "the bundled faces make a raster");
    if (!made.succeeded()) return nullptr;
    return made.take_raster();
}

// No cue, no ring; Tab shows it around the first key at the device widths
// at both scales, then moves it to the field with nothing left behind.
void test_ring_follows_focus(OffscreenRaster& raster) {
    for (const double scale : {1.0, 2.0}) {
        const std::string at = " at " + std::to_string(static_cast<int>(scale * 100.0)) + "%";
        RingWindow fresh = ring_window();
        set_reduced_motion(*fresh.window, true);
        OffscreenAttachment fresh_attached(raster, *fresh.window);
        const std::optional<WindowCapture> unfocused = capture(fresh_attached, scale, ColourScheme::light, false);
        require(unfocused.has_value(), "an unfocused window captures" + at);
        if (!unfocused) continue;
        const Pixel bare = pixel_at(*unfocused, ring_top(first_bounds, scale));
        require(!sapphire(bare), "no ring shows without focus" + at);
        press_tab(*fresh.window);
        require((*fresh.window).focus_cue_visible(), "Tab shows the focus cue" + at);
        const std::optional<WindowCapture> first = capture(fresh_attached, scale, ColourScheme::light, false);
        require(first.has_value(), "a focused window captures" + at);
        if (!first) continue;
        require(sapphire(pixel_at(*first, ring_top(first_bounds, scale))),
                "the ring lies its offset outside the focused key" + at);
        // One device pixel beyond the stroke's outer edge: the ground.
        const double beyond = (ring_offset_device + ring_width_device + 1.5) / scale;
        const Point outside{first_bounds.x + first_bounds.width * 0.5, first_bounds.y - beyond};
        require(!sapphire(pixel_at(*first, outside)), "the stroke is its device width wide" + at);
        press_tab(*fresh.window);
        const std::optional<WindowCapture> moved = capture(fresh_attached, scale, ColourScheme::light, false);
        require(moved.has_value(), "the window captures after focus moves" + at);
        if (!moved) continue;
        require(sapphire(pixel_at(*moved, ring_top(field_bounds, scale))), "the ring moves to the field" + at);
        require(same_pixel(pixel_at(*moved, ring_top(first_bounds, scale)), bare),
                "the first key's ring leaves nothing behind" + at);
        write_preview(*moved, "focus-ring-light-" + std::to_string(static_cast<int>(scale)) + "x-field");
    }
}

// Rule 1. A key half outside its panel: the ring goes around the part the
// panel shows, past the panel's edge by its outset (the panel's clip does
// not cut it), and not around the part the panel hides. A key wholly
// outside its panel shows no ring.
void test_ring_follows_the_visible_part(OffscreenRaster& raster) {
    for (const ColourScheme scheme : {ColourScheme::light, ColourScheme::dark}) {
        for (const double scale : {1.0, 2.0}) {
            const std::string name = std::string(scheme == ColourScheme::dark ? "dark" : "light") + "-" +
                                     std::to_string(static_cast<int>(scale)) + "x";
            RingWindow made = ring_window();
            set_reduced_motion(*made.window, true);
            OffscreenAttachment attached(raster, *made.window);
            press_tab(*made.window);
            press_tab(*made.window);
            press_tab(*made.window);
            require((*made.window).focused_control() == made.clipped, "the third Tab reaches the clipped key");
            const std::optional<WindowCapture> picture = capture(attached, scale, scheme, false);
            require(picture.has_value(), "the window captures: " + name);
            if (!picture) continue;
            const Rect placed = (*made.clipped).absolute_bounds();
            const Rect panel = (*made.well).absolute_bounds();
            std::cerr << "focus ring " << name << ": clipped key " << placed.x << ',' << placed.y << ' ' << placed.width
                      << 'x' << placed.height << ", panel " << panel.x << ',' << panel.y << ' ' << panel.width << 'x'
                      << panel.height << '\n';
            require(placed.x + placed.width > panel.x + panel.width && placed.x < panel.x + panel.width,
                    "the clipped key reaches past its panel: " + name);
            const Rect seen = Rect::intersection(placed, panel);
            require(sapphire(pixel_at(*picture, ring_right(seen, scale))),
                    "the ring past the panel's edge is drawn: " + name);
            require(sapphire(pixel_at(*picture, ring_top(seen, scale))),
                    "the ring runs along the visible part's top: " + name);
            require(!sapphire(pixel_at(*picture, ring_right(placed, scale))),
                    "no ring goes around the part the panel hides: " + name);
            write_preview(*picture, "focus-ring-" + name);

            // Programmatic focus keeps the keyboard's cue: the hidden key
            // has focus with the cue shown, and no ring anywhere near it.
            require((*made.window).request_focus(made.hidden), "the hidden key takes focus: " + name);
            require((*made.window).focus_cue_visible(), "the cue stays shown: " + name);
            const std::optional<WindowCapture> unseen = capture(attached, scale, scheme, false);
            require(unseen.has_value(), "the window captures with the hidden key focused: " + name);
            if (!unseen) continue;
            const Rect gone = (*made.hidden).absolute_bounds();
            require(!sapphire(pixel_at(*unseen, ring_top(gone, scale))) &&
                        !sapphire(pixel_at(*unseen, ring_right(gone, scale))),
                    "a key wholly out of view shows no ring: " + name);
            require(!sapphire(pixel_at(*unseen, ring_right(seen, scale))),
                    "the clipped key's ring leaves nothing behind: " + name);
        }
    }
}

// The point of a control capture that shows window point `point`: the
// capture's area is the control's bounds grown by `margin`, clipped to the
// window.
Point in_capture(Point point, Rect bounds, double margin) {
    const Point local{point.x - std::max(0.0, bounds.x - margin), point.y - std::max(0.0, bounds.y - margin)};
    return local;
}

// Rule 2. A control capture of the focused key and of the focused field,
// with a margin wide enough to hold the ring, shows none: its pixels where
// the window draws the ring are what the unfocused capture shows there,
// while the window capture shows the ring at the same place.
void test_control_capture_has_no_ring(OffscreenRaster& raster) {
    for (const double scale : {1.0, 2.0}) {
        const std::string at = " at " + std::to_string(static_cast<int>(scale * 100.0)) + "%";
        RingWindow made = ring_window();
        set_reduced_motion(*made.window, true);
        OffscreenAttachment attached(raster, *made.window);
        OffscreenCaptureOptions options{};
        options.scale = scale;
        options.margin = 8.0;
        const std::shared_ptr<Control> controls[] = {made.first, made.field};
        std::vector<std::optional<WindowCapture>> unfocused;
        for (const std::shared_ptr<Control>& control : controls) {
            unfocused.push_back(attached.capture_control(control, options));
        }
        std::size_t index = 0U;
        for (const std::shared_ptr<Control>& control : controls) {
            press_tab(*made.window);
            require((*made.window).focused_control() == control, "Tab reaches the next control" + at);
            const std::optional<WindowCapture> window_picture = capture(attached, scale, ColourScheme::light, false);
            const std::optional<WindowCapture> own = attached.capture_control(control, options);
            const std::optional<WindowCapture>& bare = unfocused[index];
            ++index;
            require(window_picture.has_value() && own.has_value() && bare.has_value(),
                    "the window and control captures are taken" + at);
            if (!window_picture || !own || !bare) continue;
            const Rect bounds = (*control).absolute_bounds();
            for (const Point point : {ring_top(bounds, scale), ring_right(bounds, scale)}) {
                const Pixel shown = pixel_at(*window_picture, point);
                if (!sapphire(shown)) {
                    std::cerr << "focus ring" << at << ": " << (*control).stable_id().value() << " at " << bounds.x
                              << "," << bounds.y << " " << bounds.width << "x" << bounds.height << ", the ring point "
                              << point.x << "," << point.y << " shows " << static_cast<int>(shown.red) << ","
                              << static_cast<int>(shown.green) << "," << static_cast<int>(shown.blue) << '\n';
                }
                require(sapphire(shown), "the window capture shows the ring" + at);
                const Point local = in_capture(point, bounds, options.margin);
                require(!sapphire(pixel_at(*own, local)) && same_pixel(pixel_at(*own, local), pixel_at(*bare, local)),
                        "a control capture has no window ring" + at);
            }
        }
    }
}

// Reduced motion holds the ring still: two captures a moment apart match.
void test_reduced_motion_holds_still(OffscreenRaster& raster) {
    RingWindow made = ring_window();
    set_reduced_motion(*made.window, true);
    OffscreenAttachment attached(raster, *made.window);
    press_tab(*made.window);
    const std::optional<WindowCapture> one = capture(attached, 1.0, ColourScheme::light, false);
    const std::optional<WindowCapture> two = capture(attached, 1.0, ColourScheme::light, false);
    require(one.has_value() && two.has_value(), "two captures are taken");
    if (!one || !two) return;
    require((*one).bgra == (*two).bgra, "under reduced motion the ring does not move");
    const std::optional<WindowCapture> contrast = capture(attached, 1.0, ColourScheme::light, true);
    require(contrast.has_value(), "the high-contrast window captures");
    if (contrast) {
        write_preview(*contrast, "focus-ring-high-contrast");
    }
}

} // namespace

int main() {
    const std::unique_ptr<OffscreenRaster> raster = make_raster();
    if (!raster) return 1;
    test_ring_follows_focus(*raster);
    test_ring_follows_the_visible_part(*raster);
    test_control_capture_has_no_ring(*raster);
    test_reduced_motion_holds_still(*raster);
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "focus ring raster tests passed\n";
    return 0;
}
