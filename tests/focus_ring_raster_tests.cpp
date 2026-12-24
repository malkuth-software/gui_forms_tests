// The window's focus ring (gui-study item 26) in pixels: the MCP band's
// sweep made small, blue (#0088FF) with gold, around the active control.
// The class hunted is a ring the screen does not show where focus is: a
// ring a panel's clip or a scroll viewport cuts, a ring around what the
// user cannot see, a ring left behind when focus moves, a ring shown
// without the focus cue, a ring that moves under reduced motion, and a ring
// that leaks into a control's own picture; (owner rulings, 2026-12-15) a
// ring the window's band covers, and a ring whose pulse damages anything
// but the overlay plane's own rectangle; and (owner rulings, 2026-12-17 and
// 2026-12-21) a ring too faint to see: one thinner than its logical width
// at any scale (a device-pixel ring), one that touches the control and
// reads as its border, one drawn dim when still, and a glint drawn as a
// hairline on the thick ring.
//
// The rules the cases read:
// 1. The ring belongs to the window, drawn above all controls as an
//    overlay, clipped only by the window. It goes around the part of the
//    focused control the user can see: a control its panel clips is ringed
//    around its visible part, the ring lying its outset past the panel's
//    edge; a control wholly out of view has none.
// 2. A window capture has the ring; a control capture is the control's own
//    paint and has none, even within its margin. The outer ring is read
//    from window captures only.
// 3. The ring is a splash on top: over a band composed at present time it
//    is composed after the band, so a ring at the window's edge shows over
//    the band's strips.
// 4. The ring is clean: through a whole breath of its pulse, the only
//    damage is the overlay plane's, inside the ring's own rectangle. The
//    backplane and control planes take none, the band's strips are not
//    presented again, and no control paints or is invalidated. The
//    window's metrics say the same to a host taking its damage whole
//    (MetricsSnapshot::overlay_damage_area and content_damage_area).
//    The same holds at the window's edge, where the ring lies in the
//    band's strips: a keyboard focus move there and the pulse there damage
//    the overlay plane's own rectangles alone, with no content damage
//    (RING_COST.md part 1 read 118 392 px of content per edge move).
// 5. What the window hands its host is what its draw trace records (the
//    MCP inspect section "draw"): on the headless host, through a whole
//    breath, every frame the trace keeps is one pulse step's damage as the
//    host took it, and that damage is the ring's one rectangle, the same
//    each step, in the overlay; no content, no band, and the platform's
//    parts n/a. A trace that loses, merges, splits or misfiles damage, or
//    a host-side note that leaks into the window's parts, fails here.
// 6. The window's motion runs on one clock (owner, 2026-12-16): with the
//    ring pulsing at its 24 steps a second and the band sweeping at its
//    30, a host that polls when the window next wants a frame gets at
//    most one frame per display refresh, steps that fall in the same
//    refresh share a frame, and every frame it gets is a step of one of
//    them (nothing presents between steps). Two motions armed on separate
//    clocks, waking the host twice a refresh, fail here.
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
#include "gui_forms/diagnostics/invalidation_overlay/invalidation_overlay.hpp"
#include "gui_forms/display/types/display_types.hpp"
#include "gui_forms/engine/motion_clock/motion_clock.hpp"
#include "gui_forms/metrics/types/metrics_types.hpp"
#include "gui_forms/presentation/band/window_band.hpp"
#include "gui_forms/scheduler/types/scheduler_types.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/layout/viewport_fit/viewport_fit.hpp"
#include "gui_forms/surface_root/draw_trace/draw_trace.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/test_paths.hpp"
#include "headless_host.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;

int failures = 0;

void require(bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << "gui_forms_focus_ring_raster_tests: " << message << '\n';
    ++failures;
}

// The ring's logical lengths, as the window draws them at every scale: a
// 3-unit stroke 2 units outside the control, its outer edge 5 units out.
constexpr double ring_width = 3.0;
constexpr double ring_offset = 2.0;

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
    window.perform_layout(); // presentation is decided at the settle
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

// The ring's blue: blue well above red and green.
bool sapphire(Pixel pixel) {
    const bool blue = static_cast<int>(pixel.blue) > static_cast<int>(pixel.red) + 60 &&
                      static_cast<int>(pixel.blue) > static_cast<int>(pixel.green) + 30;
    return blue;
}

// The ring's blue at full strength, #0088FF: a still ring drawn dim (the
// old sapphire, 15, 82, 186, or a faded stroke) fails.
bool bright_blue(Pixel pixel) {
    const bool bright = pixel.blue >= 235U && pixel.green >= 116U && pixel.green <= 156U && pixel.red <= 30U;
    return bright;
}

// The glint's gold: red well above blue, green above blue.
bool gold(Pixel pixel) {
    const bool warm = static_cast<int>(pixel.red) >= static_cast<int>(pixel.blue) + 40 &&
                      static_cast<int>(pixel.green) > static_cast<int>(pixel.blue);
    return warm;
}

bool same_pixel(Pixel left, Pixel right) {
    const bool same = left.blue == right.blue && left.green == right.green && left.red == right.red &&
                      left.alpha == right.alpha;
    return same;
}

// The middle of the ring's stroke above `bounds` (window coordinates), half
// way along its top edge, at `scale`.
// `scale` is the capture's: the ring's lengths are logical, the same at
// every scale.
Point ring_top(Rect bounds, double scale) {
    static_cast<void>(scale);
    const double outset = ring_offset + ring_width * 0.5;
    const Point point{bounds.x + bounds.width * 0.5, bounds.y - outset};
    return point;
}

// The middle of the ring's stroke right of `bounds`, half way down.
Point ring_right(Rect bounds, double scale) {
    static_cast<void>(scale);
    const double outset = ring_offset + ring_width * 0.5;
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

// No cue, no ring; Tab shows it around the first key at its logical width
// at both scales, apart from the key, bright when still, with a glint as
// wide as the stroke; then moves it to the field with nothing left behind.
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
        const Pixel middle = pixel_at(*first, ring_top(first_bounds, scale));
        if (!bright_blue(middle)) {
            std::cerr << "focus ring" << at << ": the still ring's middle shows " << static_cast<int>(middle.red) << ","
                      << static_cast<int>(middle.green) << "," << static_cast<int>(middle.blue) << '\n';
        }
        require(bright_blue(middle), "the still ring is #0088FF at full strength" + at);
        // Its logical width at every scale: three quarters of a unit inside
        // each of its edges is the ring, and a device pixel and a half past
        // its outer edge is the ground. A ring of device pixels is half as
        // wide at 200% and fails the outer sample.
        const double centre_x = first_bounds.x + first_bounds.width * 0.5;
        const Point inner{centre_x, first_bounds.y - ring_offset - 0.75};
        const Point outer{centre_x, first_bounds.y - ring_offset - ring_width + 0.75};
        require(sapphire(pixel_at(*first, inner)) && sapphire(pixel_at(*first, outer)),
                "the stroke is its logical width wide" + at);
        const double beyond = ring_offset + ring_width + 1.5 / scale;
        const Point outside{centre_x, first_bounds.y - beyond};
        require(!sapphire(pixel_at(*first, outside)), "the stroke ends at its outer edge" + at);
        // A gap of the ground between the key and the ring, so the ring
        // never reads as the key's own border.
        const Point gap{centre_x, first_bounds.y - ring_offset * 0.5};
        require(!sapphire(pixel_at(*first, gap)), "the ring stands apart from the key" + at);
        // The glint on the top edge, still at full gold: as wide as the
        // stroke, so a row a quarter of the width inside each edge is gold
        // about as often as the centre line is. A hairline glint is gold on
        // the centre line alone.
        int centre_gold = 0;
        int inner_gold = 0;
        int outer_gold = 0;
        const double top_centre = first_bounds.y - ring_offset - ring_width * 0.5;
        const double step = 1.0 / scale;
        for (double x = first_bounds.x - ring_offset - ring_width; x < centre_x; x += step) {
            if (gold(pixel_at(*first, Point{x, top_centre}))) ++centre_gold;
            if (gold(pixel_at(*first, Point{x, top_centre + ring_width * 0.25}))) ++inner_gold;
            if (gold(pixel_at(*first, Point{x, top_centre - ring_width * 0.25}))) ++outer_gold;
        }
        std::cerr << "focus ring" << at << ": glint gold along the top, centre " << centre_gold << ", inner "
                  << inner_gold << ", outer " << outer_gold << '\n';
        require(centre_gold > 0, "the still ring shows its gold glint" + at);
        require(inner_gold * 2 >= centre_gold && outer_gold * 2 >= centre_gold,
                "the glint covers the stroke's width, not a hairline" + at);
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

// The motion clock's time, set by the test. Declared before the window
// whose clock borrows it, so it outlives the installation.
class ManualTime final : public MotionTimeSource {
public:
    [[nodiscard]] FrameTime now() const noexcept override { return time; }
    FrameTime time{std::chrono::seconds(1000)};
};

// A paint target that draws nothing: the paint pass runs, presents and
// counts as a host's would, and the tests read the damage and the counters.
class NullPainter final : public Painter {
public:
    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    void fill_rect(Rect, Color) override {}
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    void draw_image(ImageId, Rect, double) override {}
};

// Paints `rectangle` and presents it, as a host does after taking damage.
void paint_and_present(Window& window, Rect rectangle) {
    NullPainter painter{};
    const stxlib::Optional<PaintReceipt> receipt = window.paint(painter, rectangle);
    if (receipt.present()) static_cast<void>(window.notify_presented(*receipt.value()));
}

// A premultiplied BGRA frame the band is composed onto, clear at first.
struct ComposeFrame final {
    ComposeFrame(std::uint32_t frame_width, std::uint32_t frame_height)
        : width(frame_width), height(frame_height),
          pixels(static_cast<std::size_t>(frame_width) * frame_height * 4U, std::byte{0}) {}
    InvalidationOverlayTarget target() {
        InvalidationOverlayTarget result{};
        result.pixels = std::span<std::byte>(pixels);
        result.width = width;
        result.height = height;
        result.row_bytes = static_cast<std::size_t>(width) * 4U;
        return result;
    }
    [[nodiscard]] Pixel at(Point logical, double scale) const {
        Pixel pixel{};
        const double x = std::floor(logical.x * scale);
        const double y = std::floor(logical.y * scale);
        if (x < 0.0 || y < 0.0 || x >= static_cast<double>(width) || y >= static_cast<double>(height)) return pixel;
        const std::size_t index = (static_cast<std::size_t>(y) * width + static_cast<std::size_t>(x)) * 4U;
        pixel.blue = std::to_integer<std::uint8_t>(pixels[index]);
        pixel.green = std::to_integer<std::uint8_t>(pixels[index + 1U]);
        pixel.red = std::to_integer<std::uint8_t>(pixels[index + 2U]);
        pixel.alpha = std::to_integer<std::uint8_t>(pixels[index + 3U]);
        return pixel;
    }

    std::uint32_t width{};
    std::uint32_t height{};
    std::vector<std::byte> pixels;
};

// The band's lit colour in these cases: opaque and far from sapphire.
constexpr Color band_red = Color::rgba(200, 60, 40);

bool band_coloured(Pixel pixel) {
    const bool red = pixel.alpha == 255U && pixel.red == band_red.red && pixel.green == band_red.green &&
                     pixel.blue == band_red.blue;
    return red;
}

// A window with a lit, opaque band of `band_width` composed at present
// time (the native hosts' way: set_band_presented with a framebuffer
// painter, here the attachment's).
void declare_lit_band(Window& window, double band_width) {
    window.declare_band(WindowBandOptions{band_width, WindowBandFullScreen::stays});
    WindowBandAppearance lit{};
    lit.state = WindowBandState::lit;
    lit.lit_colour.set(band_red);
    window.set_band_appearance(lit);
    window.perform_layout();
    window.set_band_presented(true);
}

// The rectangle a ring around `bounds` may damage: its stroke's outer
// edge, 5 logical units out, with the ring's reach past its centre line
// (its whole width, for the glints' round caps and anti-aliasing) and two
// device pixels of slack, at `scale`. The ring's outer edge is snapped to
// device pixels and its damage grown to whole pixels.
Rect ring_allowance(Rect bounds, double scale) {
    const double outset = ring_offset + ring_width * 1.5 + 2.0 / scale;
    const Rect allowed{bounds.x - outset, bounds.y - outset, bounds.width + outset * 2.0,
                       bounds.height + outset * 2.0};
    return allowed;
}

// The keys at the window's top edge (owner ruling, 2026-12-15: the ring is
// a splash on top of the band, and its only damage is the overlay's own
// rectangle): the first key moved to the content's top-left corner and a
// second key beside it, both under the band's top strip once the band
// insets the content. The other stops leave the tab order, so Tab moves
// from the first key straight to the edge key, as keyboard focus.
std::shared_ptr<Button> place_edge_keys(RingWindow& made) {
    (*made.first).set_requested_bounds(Rect{1.0, 1.0, 100.0, 30.0});
    (*made.field).tab_stop = false;
    (*made.clipped).tab_stop = false;
    (*made.hidden).tab_stop = false;
    std::shared_ptr<Button> edge = make_control<Button>(StableId("root.edge"), "Edge key");
    (*edge).set_requested_bounds(Rect{120.0, 1.0, 100.0, 30.0});
    (*made.root).add_child(edge);
    (*made.window).perform_layout();
    return edge;
}

// What one step of the window's frame declares, plane by plane, and what it
// hands the host of the band (take_band_presentation).
struct StepDamage final {
    DamageRegion backplane;
    DamageRegion control;
    DamageRegion overlay;
    DamageRegion band;
};

StepDamage take_step_damage(Window& window) {
    StepDamage step{};
    step.backplane = window.take_damage(PaintPlane::backplane);
    step.control = window.take_damage(PaintPlane::control);
    step.overlay = window.take_damage(PaintPlane::overlay);
    step.band = window.take_band_presentation();
    return step;
}

// Rule 4 at the edge: a keyboard focus move from `from` to `to`, both keys
// under the band, damages the overlay plane alone, inside the two rings'
// rectangles; no content plane and no band strip, and the metrics count no
// content damage. `label` names the case.
void check_edge_move(Window& window, const Control& from, const Control& to, const std::string& label) {
    const Size client = window.client_size();
    paint_and_present(window, Rect{0.0, 0.0, client.width, client.height});
    static_cast<void>(window.take_damage());
    static_cast<void>(window.take_band_presentation());
    const Rect old_ring = ring_allowance(from.absolute_bounds(), 1.0);
    const Rect new_ring = ring_allowance(to.absolute_bounds(), 1.0);
    const MetricsSnapshot before = window.metrics_snapshot();
    press_tab(window);
    require(window.focused_control().get() == &to, label + ": Tab moves focus to the edge key");
    const StepDamage step = take_step_damage(window);
    require(step.backplane.empty(), label + ": an edge focus move damages no backplane");
    require(step.control.empty(), label + ": an edge focus move damages no control plane");
    require(!step.overlay.empty(), label + ": an edge focus move damages the overlay");
    for (const Rect& rectangle : step.overlay.rectangles()) {
        const bool inside = old_ring.contains(rectangle) || new_ring.contains(rectangle) ||
                            Rect::united(old_ring, new_ring).contains(rectangle);
        if (!inside) {
            std::cerr << label << ": overlay damage " << rectangle.x << "," << rectangle.y << " "
                      << rectangle.width << "x" << rectangle.height << " leaves the two rings' rectangles\n";
        }
        require(inside, label + ": an edge focus move damages only the rings' rectangles");
        paint_and_present(window, rectangle);
    }
    require(step.band.empty(), label + ": an edge focus move hands no band strip to the host");
    const MetricsSnapshot after = window.metrics_snapshot();
    const double content = after.content_damage_area - before.content_damage_area;
    if (content != 0.0) {
        std::cerr << label << ": content damage " << content << " for an edge focus move\n";
    }
    require(content == 0.0, label + ": the metrics count no content damage for an edge focus move");
    // No chunk count here: a focus move changes the two keys' own focused
    // state, and their chunks may be described again with no pixel
    // changed. That is the keys' cost, not the ring's, and the same away
    // from the edge. The pulse, where nothing but the ring changes, holds
    // the chunks still (pulse_breath).
}

// Rule 3. A key near the window's top-left corner, its ring lying in the
// band's strips: compose_band, what each native host calls as it presents,
// draws the ring over the band there, and the band elsewhere; the window's
// interior it leaves to the raster.
void test_ring_shows_over_the_band(OffscreenRaster& raster) {
    RingWindow made = ring_window();
    set_reduced_motion(*made.window, true);
    OffscreenAttachment attached(raster, *made.window);
    constexpr double band_width = 6.0;
    declare_lit_band(*made.window, band_width);
    require((*made.window).band_presented(), "the band is composed at present time");
    const std::shared_ptr<Button> edge = place_edge_keys(made);
    press_tab(*made.window);
    require((*made.window).focused_control() == made.first, "Tab focuses the corner key");
    const Size client = (*made.window).client_size();
    paint_and_present(*made.window, Rect{0.0, 0.0, client.width, client.height});
    static_cast<void>((*made.window).take_damage());
    const Rect bounds = (*made.first).absolute_bounds();
    const Point ring = ring_top(bounds, 1.0);
    require(ring.y < band_width, "the key's ring lies in the band's top strip");
    ComposeFrame frame(static_cast<std::uint32_t>(std::ceil(client.width)),
                       static_cast<std::uint32_t>(std::ceil(client.height)));
    (*made.window).compose_band(frame.target(), 1.0,
                                DevicePixelRect{0, 0, static_cast<std::int32_t>(frame.width),
                                                static_cast<std::int32_t>(frame.height)});
    const Pixel over = frame.at(ring, 1.0);
    if (!sapphire(over)) {
        std::cerr << "focus ring over the band: the ring point " << ring.x << "," << ring.y << " shows "
                  << static_cast<int>(over.red) << "," << static_cast<int>(over.green) << ","
                  << static_cast<int>(over.blue) << "," << static_cast<int>(over.alpha) << '\n';
    }
    require(sapphire(over), "the ring shows over the band, not under it");
    require(band_coloured(frame.at(Point{client.width * 0.75, 2.0}, 1.0)), "the band shows away from the ring");
    const Pixel inside = frame.at(ring_right(bounds, 1.0), 1.0);
    require(inside.alpha == 0U, "inside the band, the ring is the raster's: compose_band leaves it alone");
    // An edge focus move: from the corner key to its neighbour under the
    // same strip. The overlay alone is damaged, and the ring shows over the
    // band at its new place with nothing left at the old.
    check_edge_move(*made.window, *made.first, *edge, "focus ring over the band");
    ComposeFrame moved(frame.width, frame.height);
    (*made.window).compose_band(moved.target(), 1.0,
                                DevicePixelRect{0, 0, static_cast<std::int32_t>(moved.width),
                                                static_cast<std::int32_t>(moved.height)});
    const Rect edge_bounds = (*edge).absolute_bounds();
    require(ring_top(edge_bounds, 1.0).y < band_width, "the edge key's ring lies in the band's top strip");
    require(sapphire(moved.at(ring_top(edge_bounds, 1.0), 1.0)), "after the move, the ring shows over the band");
    require(band_coloured(moved.at(ring, 1.0)), "after the move, the band shows where the old ring was");
}

// Rule 4, the class test (owner, 2026-12-15: the ring is clean, not
// damaging). A whole breath of the pulse, step by step at its own rate,
// with motion on and the band composed at present time: every step damages
// the overlay plane alone, inside the ring's rectangle; the backplane and
// control planes take nothing, the band's strips are not handed to the
// host again, and painting the steps records no control again (what lies
// under the ring is replayed from its kept chunks) and consumes no
// invalidation. The pulse runs (most steps damage): a ring stilled to pass
// would fail here.
//
// At the edge (`at_edge`), the keys lie under a 6-unit band's top strip: an
// edge focus move comes first (check_edge_move), then the breath runs on
// the edge key's ring, which lies in the strip.
void pulse_breath(OffscreenRaster& raster, const bool at_edge) {
    const std::string where = at_edge ? "focus ring pulse at the edge" : "focus ring pulse";
    ManualTime time{};
    RingWindow made = ring_window();
    (*made.window).motion_clock().set_time_source(&time);
    set_reduced_motion(*made.window, false);
    OffscreenAttachment attached(raster, *made.window);
    declare_lit_band(*made.window, at_edge ? 6.0 : 2.0);
    require((*made.window).band_presented(), "the band is composed at present time");
    const std::shared_ptr<Button> edge = at_edge ? place_edge_keys(made) : nullptr;
    press_tab(*made.window);
    require((*made.window).focused_control() == made.first, "Tab focuses the first key");
    if (edge) {
        check_edge_move(*made.window, *made.first, *edge, where);
    }
    const Control& ringed = edge ? static_cast<const Control&>(*edge) : static_cast<const Control&>(*made.first);
    const Size client = (*made.window).client_size();
    const Rect whole{0.0, 0.0, client.width, client.height};
    paint_and_present(*made.window, whole);
    static_cast<void>((*made.window).take_damage());
    static_cast<void>((*made.window).take_band_presentation());
    const Rect allowed = ring_allowance(ringed.absolute_bounds(), 1.0);
    const WindowBandSnapshot band_before = (*made.window).band_snapshot();
    const MetricsSnapshot before = (*made.window).metrics_snapshot();
    // One breath: two seconds at the pulse's 24 steps a second.
    constexpr int steps = 48;
    int damaging_steps = 0;
    bool content_clean = true;
    bool overlay_inside = true;
    bool band_untouched = true;
    for (int step = 0; step < steps; ++step) {
        time.time += std::chrono::microseconds(41'667);
        static_cast<void>((*made.window).poll_frame_schedule(time.time));
        const DamageRegion backplane = (*made.window).take_damage(PaintPlane::backplane);
        const DamageRegion control = (*made.window).take_damage(PaintPlane::control);
        const DamageRegion overlay = (*made.window).take_damage(PaintPlane::overlay);
        content_clean = content_clean && backplane.empty() && control.empty();
        if (!overlay.empty()) {
            ++damaging_steps;
            for (const Rect& rectangle : overlay.rectangles()) {
                if (!allowed.contains(rectangle)) {
                    std::cerr << where << " step " << step << ": overlay damage " << rectangle.x << ","
                              << rectangle.y << " " << rectangle.width << "x" << rectangle.height
                              << " leaves the ring's rectangle " << allowed.x << "," << allowed.y << " "
                              << allowed.width << "x" << allowed.height << '\n';
                    overlay_inside = false;
                }
                paint_and_present(*made.window, rectangle);
            }
        }
        band_untouched = band_untouched && (*made.window).take_band_presentation().empty();
    }
    const MetricsSnapshot after = (*made.window).metrics_snapshot();
    const WindowBandSnapshot band_after = (*made.window).band_snapshot();
    std::cerr << where << ": " << damaging_steps << " of " << steps << " steps damaged the overlay\n";
    require(damaging_steps >= steps - 2, where + ": the pulse runs through the breath, damaging each step");
    require(content_clean, where + ": the pulse damages no backplane or control plane");
    require(overlay_inside, where + ": the pulse damages only the ring's own rectangle");
    require(band_untouched, where + ": the pulse hands no band strip to the host");
    require(band_after.drawn == band_before.drawn, where + ": the pulse leaves the band's colour alone");
    // The keys under the ring are presented again from their kept chunks
    // (controls_painted counts those replays); none is described again.
    require(after.display_chunks_rebuilt == before.display_chunks_rebuilt,
            where + ": painting the pulse records no control again");
    require(after.paint_invalidations_consumed == before.paint_invalidations_consumed,
            where + ": the pulse invalidates no control");
    require(after.content_damage_area == before.content_damage_area,
            where + ": the metrics count no content damage for the pulse");
    (*made.window).motion_clock().set_time_source(nullptr);
}

void test_pulse_damages_only_the_overlay(OffscreenRaster& raster) {
    pulse_breath(raster, false);
    pulse_breath(raster, true);
}

// Rule 4 through the metrics, the host's way: a window whose only changing
// thing is its focused, pulsing key takes all its damage each step
// (take_damage) and paints it. Across a whole breath MetricsSnapshot counts
// overlay damage and no content damage, and the frames' settles are timed.
void test_pulse_metrics_show_overlay_damage_only(OffscreenRaster& raster) {
    ManualTime time{};
    RingWindow made = ring_window();
    (*made.window).motion_clock().set_time_source(&time);
    set_reduced_motion(*made.window, false);
    OffscreenAttachment attached(raster, *made.window);
    press_tab(*made.window);
    require((*made.window).focused_control() == made.first, "Tab focuses the first key");
    const Size client = (*made.window).client_size();
    paint_and_present(*made.window, Rect{0.0, 0.0, client.width, client.height});
    static_cast<void>((*made.window).take_damage());
    const MetricsSnapshot before = (*made.window).metrics_snapshot();
    constexpr int steps = 48;
    int damaging_steps = 0;
    for (int step = 0; step < steps; ++step) {
        time.time += std::chrono::microseconds(41'667);
        static_cast<void>((*made.window).poll_frame_schedule(time.time));
        const DamageRegion damage = (*made.window).take_damage();
        if (damage.empty()) continue;
        ++damaging_steps;
        for (const Rect& rectangle : damage.rectangles()) {
            paint_and_present(*made.window, rectangle);
        }
    }
    const MetricsSnapshot after = (*made.window).metrics_snapshot();
    const double overlay = after.overlay_damage_area - before.overlay_damage_area;
    const double content = after.content_damage_area - before.content_damage_area;
    std::cerr << "focus ring pulse metrics: " << damaging_steps << " of " << steps << " steps, overlay damage "
              << overlay << ", content damage " << content << ", settle "
              << (after.settle_nanoseconds - before.settle_nanoseconds) << " ns, record "
              << (after.record_nanoseconds - before.record_nanoseconds) << " ns\n";
    require(damaging_steps >= steps - 2, "the pulse runs through the breath");
    require(overlay > 0.0, "the metrics count the pulse's overlay damage");
    require(content == 0.0, "the metrics count no content damage for the pulse");
    require(after.settle_nanoseconds > before.settle_nanoseconds, "the frames' settles are timed");
    (*made.window).motion_clock().set_time_source(nullptr);
}

// Rule 5: the draw trace through a breath on the headless host.
void test_pulse_draw_trace_records_the_ring(OffscreenRaster& raster) {
    ManualTime time{};
    RingWindow made = ring_window();
    host::HeadlessHost headless(*made.window);
    (*made.window).motion_clock().set_time_source(&time);
    set_reduced_motion(*made.window, false);
    OffscreenAttachment attached(raster, *made.window);
    press_tab(*made.window);
    require((*made.window).focused_control() == made.first, "Tab focuses the first key");
    const Size client = (*made.window).client_size();
    paint_and_present(*made.window, Rect{0.0, 0.0, client.width, client.height});
    static_cast<void>((*made.window).take_damage());
    const DrawTraceHostReport& report = (*made.window).draw_trace_host();
    require(std::string_view(report.host) == "headless", "the headless host declares itself to the draw trace");
    require(!report.invalidations && !report.draws, "the headless host reports no platform parts");
    (*made.window).set_draw_trace(default_draw_trace_frames);
    require((*made.window).draw_trace_limit() == default_draw_trace_frames, "the draw trace turns on");
    const Rect key = (*made.first).absolute_bounds();
    const Rect allowed = ring_allowance(key, 1.0);
    constexpr int steps = 48;
    std::vector<std::vector<Rect>> handed{};
    for (int step = 0; step < steps; ++step) {
        time.time += std::chrono::microseconds(41'667);
        static_cast<void>((*made.window).poll_frame_schedule(time.time));
        const DamageRegion damage = (*made.window).take_damage();
        if (damage.empty()) continue;
        const std::span<const Rect> rectangles = damage.rectangles();
        handed.emplace_back(rectangles.begin(), rectangles.end());
        for (const Rect& rectangle : rectangles) {
            paint_and_present(*made.window, rectangle);
        }
    }
    std::vector<DrawTraceFrame> frames{};
    (*made.window).read_draw_trace(frames);
    std::cerr << "focus ring draw trace: " << frames.size() << " frames for " << handed.size()
              << " damaging steps\n";
    require(handed.size() >= static_cast<std::size_t>(steps - 2), "the pulse damages through the breath");
    require(frames.size() == handed.size(), "the trace keeps one frame per damaging step");
    const std::size_t compared = std::min(frames.size(), handed.size());
    bool same_as_taken = true;
    bool one_ring = true;
    bool same_ring = true;
    bool nothing_else = true;
    for (std::size_t index = 0; index < compared; ++index) {
        const DrawTraceFrame& frame = frames[index];
        same_as_taken = same_as_taken && frame.overlay == handed[index];
        const bool single = frame.overlay.size() == 1U;
        one_ring = one_ring && single && frame.overlay.front().contains(key) && allowed.contains(frame.overlay.front());
        same_ring = same_ring && single && frames.front().overlay.size() == 1U &&
                    frame.overlay.front() == frames.front().overlay.front();
        nothing_else = nothing_else && frame.content.empty() && frame.band.empty() && frame.invalidated.empty() &&
                       frame.draws.empty() && frame.presented && frame.rectangles_dropped == 0U;
        if (!single && !frame.overlay.empty()) {
            const Rect first = frame.overlay.front();
            std::cerr << "focus ring draw trace frame " << frame.sequence << ": " << frame.overlay.size()
                      << " overlay rectangles, the first " << first.x << "," << first.y << " " << first.width << "x"
                      << first.height << '\n';
        }
    }
    require(same_as_taken, "each traced frame records the overlay damage the host took, as it took it");
    require(one_ring, "each pulse step's recorded damage is the ring's one rectangle, around the key");
    require(same_ring, "the ring's recorded rectangle is the same every step");
    require(nothing_else, "the pulse's frames record no content or band damage, no platform part, and are presented");
    (*made.window).set_draw_trace(0U);
    std::vector<DrawTraceFrame> after{};
    (*made.window).read_draw_trace(after);
    require((*made.window).draw_trace_limit() == 0U && after.empty(), "the draw trace turns off and keeps nothing");
    (*made.window).motion_clock().set_time_source(nullptr);
}

// Rule 6: the ring's pulse and the band's sweep together, through two
// seconds, on a host that polls at the window's own next wake (not at the
// display's refresh, which would hide a second clock).
void test_ring_and_sweep_share_one_clock(OffscreenRaster& raster) {
    ManualTime time{};
    RingWindow made = ring_window();
    Window& window = *made.window;
    window.motion_clock().set_time_source(&time);
    set_reduced_motion(window, false);
    const FrameInterval refresh = std::chrono::duration_cast<FrameInterval>(std::chrono::microseconds(16'667));
    require(window.set_display_timing(DisplayTiming::fixed_rate(refresh, time.time)), "the test's display timing holds");
    OffscreenAttachment attached(raster, window);
    window.declare_band(WindowBandOptions{2.0, WindowBandFullScreen::stays});
    WindowBandAppearance sweeping{};
    sweeping.state = WindowBandState::sweeping;
    sweeping.rest_colour.set(Color::rgba(20, 70, 160));
    sweeping.lit_colour.set(Color::rgba(255, 255, 255));
    sweeping.frequency = 0.6;
    window.set_band_appearance(sweeping);
    window.perform_layout();
    window.set_band_presented(true);
    press_tab(window);
    require(window.focused_control() == made.first, "Tab focuses the first key");
    require(window.band_snapshot().moving, "the band sweeps");
    const Size client = window.client_size();
    paint_and_present(window, Rect{0.0, 0.0, client.width, client.height});
    static_cast<void>(window.take_damage());
    static_cast<void>(window.take_band_presentation());

    const FrameTime end = time.time + std::chrono::seconds(2);
    int frames = 0;
    int ring_steps = 0;
    int band_steps = 0;
    int shared = 0;
    int idle_polls = 0;
    int between_steps = 0;
    FrameInterval closest = std::chrono::duration_cast<FrameInterval>(std::chrono::seconds(1));
    bool framed = false;
    FrameTime last_frame{};
    std::uint64_t band_frames = window.band_snapshot().motion_frames;
    for (int poll = 0; poll < 1000; ++poll) {
        const stxlib::Optional<FrameTime> wake = window.next_wake();
        if (wake.absent()) break;
        if (*wake.value() > time.time) time.time = *wake.value();
        if (time.time >= end) break;
        static_cast<void>(window.poll_frame_schedule(time.time));
        const DamageRegion backplane = window.take_damage(PaintPlane::backplane);
        const DamageRegion control = window.take_damage(PaintPlane::control);
        const DamageRegion overlay = window.take_damage(PaintPlane::overlay);
        const DamageRegion band = window.take_band_presentation();
        const std::uint64_t now_frames = window.band_snapshot().motion_frames;
        const bool ring_stepped = !overlay.empty();
        const bool band_stepped = now_frames != band_frames;
        band_frames = now_frames;
        const bool presented = ring_stepped || !band.empty() || !backplane.empty() || !control.empty();
        if (!presented) {
            ++idle_polls;
            continue;
        }
        ++frames;
        if (ring_stepped) ++ring_steps;
        if (band_stepped) ++band_steps;
        if (ring_stepped && band_stepped) ++shared;
        if (!ring_stepped && !band_stepped) ++between_steps;
        if (!backplane.empty() || !control.empty()) ++between_steps;
        if (framed) closest = std::min(closest, time.time - last_frame);
        framed = true;
        last_frame = time.time;
        for (const Rect& rectangle : overlay.rectangles()) {
            paint_and_present(window, rectangle);
        }
    }
    const double display_rate = 1.0 / std::chrono::duration<double>(refresh).count();
    std::cerr << "ring and sweep: " << frames << " frames in 2 s (" << ring_steps << " ring steps, " << band_steps
              << " band steps, " << shared << " shared), " << idle_polls << " idle polls, closest frames "
              << std::chrono::duration<double, std::milli>(closest).count() << " ms\n";
    require(ring_steps >= 46, "the ring pulses at its own rate, 24 steps a second");
    require(band_steps >= 58, "the band sweeps at its own rate, 30 steps a second");
    require(static_cast<double>(frames) <= 2.0 * display_rate + 1.0,
            "with both running, frames per second stay at or below the display rate");
    require(closest >= refresh - std::chrono::duration_cast<FrameInterval>(std::chrono::microseconds(10)),
            "no two frames fall within one display refresh");
    require(shared > 0 && frames == ring_steps + band_steps - shared,
            "steps due within the same refresh share one frame");
    require(between_steps == 0, "nothing presents between steps");
    window.motion_clock().set_time_source(nullptr);
}

} // namespace

int main() {
    const std::unique_ptr<OffscreenRaster> raster = make_raster();
    if (!raster) return 1;
    test_ring_follows_focus(*raster);
    test_ring_follows_the_visible_part(*raster);
    test_control_capture_has_no_ring(*raster);
    test_reduced_motion_holds_still(*raster);
    test_ring_shows_over_the_band(*raster);
    test_pulse_damages_only_the_overlay(*raster);
    test_pulse_metrics_show_overlay_damage_only(*raster);
    test_pulse_draw_trace_records_the_ring(*raster);
    test_ring_and_sweep_share_one_clock(*raster);
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "focus ring raster tests passed\n";
    return 0;
}
