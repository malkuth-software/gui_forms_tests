// The window's focus ring (gui-study item 26) in pixels: the MCP band's
// sweep made small, blue (#0088FF) with gold, around the active control.
// The class hunted is a ring the screen does not show where focus is: a
// ring a panel's clip or a scroll viewport cuts, a ring around what the
// user cannot see, a ring left behind when focus moves, a ring shown
// without the focus cue, a ring that moves under reduced motion, and a ring
// that leaks into a control's own picture; (owner rulings, 2026-12-15) a
// ring the window's band covers, and a ring whose pulse or place costs the
// program anything (a poll, a wake, damage, a settle, a paint); and (owner rulings, 2026-12-17 and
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
// 3. The ring is a splash on top: where the host composes at present time it
//    is composed after the band, whole, so a ring at the window's edge shows
//    over the band's strips, and the raster holds none of it.
// 4. The ring is clean. Where it is composed at present time, a focus move
//    damages no plane for the ring: its old and new pieces are what the host
//    presents again (take_band_presentation), or they join the damage of a
//    frame that has some, so content and ring show together. The pulse's
//    steps (next_focus_ring_step, step_focus_ring) hand the host the
//    glints' pieces alone, inside the ring's reach: no frame request, no
//    wake, no damage, no settle, no control painted or described, and
//    outside those pieces not one composed pixel changes.
// 5. With a ring breathing, the program's frames, their times and their
//    contents are those of the same window without one, a moving band and
//    changing controls included.
// 6. The program comes first: a step due while a frame is owed presents
//    nothing, and the breath goes on after it.
// 7. A host whose raster holds the ring (nothing composed at present time)
//    shows it still, and it asks for nothing.
// 8. Focus is ringed only around a Tab stop whose show_focus_ring is true:
//    each type starts with its own value, a written one stands over it, and
//    either way the property changes the ring and nothing else. Show me
//    rings any control.
// 9. What the window hands its host is what its draw trace records (the
//    MCP inspect section "draw"): on the headless host, every frame the
//    trace keeps is one step's damage as the host took it, with the
//    platform's parts n/a. A trace that loses, merges, splits or misfiles
//    damage, or a host-side note that leaks into the window's parts, fails
//    here.
//
// The captures are the owner's artefacts: with GUI_FORMS_PREVIEW_DIR set,
// the program writes focus-ring-<scheme>-<scale>x.png (light and dark, 100%
// and 200%, a rounded key, a field and a key half outside its panel) and
// focus-ring-high-contrast.png there for the integrator to hand over.

#include "gui_forms/capture/offscreen_raster/offscreen_raster.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/content_text_editor.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/raster_canvas.hpp"
#include "gui_forms/controls/rich_text_box.hpp"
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
#include <utility>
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
// under the band, damages no plane; what the host presents again lies in the
// two rings' rectangles and reaches both. `label` names the case.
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
    require(step.overlay.empty(), label + ": an edge focus move damages no overlay");
    require(!step.band.empty(), label + ": an edge focus move hands the host the ring's pieces");
    bool reaches_old = false;
    bool reaches_new = false;
    for (const Rect& rectangle : step.band.rectangles()) {
        const bool in_old = old_ring.contains(rectangle);
        const bool in_new = new_ring.contains(rectangle);
        const bool inside = in_old || in_new || Rect::united(old_ring, new_ring).contains(rectangle);
        if (!inside) {
            std::cerr << label << ": the present's area " << rectangle.x << "," << rectangle.y << " "
                      << rectangle.width << "x" << rectangle.height << " leaves the two rings' rectangles\n";
        }
        require(inside, label + ": an edge focus move presents only the rings' rectangles");
        reaches_old = reaches_old || !Rect::intersection(rectangle, from.absolute_bounds()).empty() || in_old;
        reaches_new = reaches_new || !Rect::intersection(rectangle, to.absolute_bounds()).empty() || in_new;
    }
    require(reaches_old && reaches_new, label + ": the old ring's place and the new one's are both presented");
    const MetricsSnapshot after = window.metrics_snapshot();
    require(after.content_damage_area == before.content_damage_area &&
                after.overlay_damage_area == before.overlay_damage_area,
            label + ": the metrics count no damage for an edge focus move");
}

// Rule 3. A key near the window's top-left corner, its ring lying in the
// band's strips: compose_band, what each native host calls as it presents,
// draws the ring over the band there and the rest of the ring over the
// window's interior, whose other pixels it leaves to the raster.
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
    require(sapphire(frame.at(ring_right(bounds, 1.0), 1.0)), "inside the band the ring is composed too");
    const Point middle{bounds.x + bounds.width * 0.5, bounds.y + bounds.height * 0.5};
    require(frame.at(middle, 1.0).alpha == 0U, "compose_band leaves the key itself to the raster");
    // An edge focus move: from the corner key to its neighbour under the
    // same strip. Nothing is damaged, and the ring shows over the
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

// Composes `window` over a clear frame, as a host's present does.
ComposeFrame composed(Window& window) {
    const Size client = window.client_size();
    ComposeFrame frame(static_cast<std::uint32_t>(std::ceil(client.width)),
                       static_cast<std::uint32_t>(std::ceil(client.height)));
    window.compose_band(frame.target(), 1.0,
                        DevicePixelRect{0, 0, static_cast<std::int32_t>(frame.width),
                                        static_cast<std::int32_t>(frame.height)});
    return frame;
}

// The pixels that differ between two frames of one size, and those of them
// outside every one of `areas` (logical, at 100%).
struct ChangedPixels final {
    std::size_t changed{};
    std::size_t outside{};
};

ChangedPixels changed_pixels(const ComposeFrame& before, const ComposeFrame& after, const DamageRegion& areas) {
    ChangedPixels result{};
    for (std::uint32_t y = 0; y < after.height; ++y) {
        for (std::uint32_t x = 0; x < after.width; ++x) {
            const Point centre{static_cast<double>(x) + 0.5, static_cast<double>(y) + 0.5};
            if (same_pixel(before.at(centre, 1.0), after.at(centre, 1.0))) continue;
            ++result.changed;
            bool covered = false;
            for (const Rect& area : areas.rectangles()) {
                covered = covered || (centre.x >= std::floor(area.x) && centre.x < std::ceil(area.right()) &&
                                      centre.y >= std::floor(area.y) && centre.y < std::ceil(area.bottom()));
            }
            if (!covered) ++result.outside;
        }
    }
    return result;
}

// Counts the wakes a window asks its host for.
struct CountWake final {
    int* count{};
    void operator()() const { ++*count; }
};

// Rule 4, the class test: a whole breath, step by step at the ring's own
// clock. At the edge (`at_edge`), the keys lie under a 6-unit band's top
// strip and an edge focus move comes first. `wide` gives the ringed key a
// ring long enough to be cut into pieces.
void pulse_breath(OffscreenRaster& raster, const bool at_edge, const bool wide) {
    const std::string where = std::string("focus ring pulse") + (at_edge ? " at the edge" : "") + (wide ? ", wide" : "");
    ManualTime time{};
    RingWindow made = ring_window();
    Window& window = *made.window;
    window.motion_clock().set_time_source(&time);
    set_reduced_motion(window, false);
    if (wide) {
        (*made.first).set_requested_bounds(Rect{16.0, 16.0, 248.0, 104.0});
        window.perform_layout();
    }
    OffscreenAttachment attached(raster, window);
    declare_lit_band(window, at_edge ? 6.0 : 2.0);
    const std::shared_ptr<Button> edge = at_edge ? place_edge_keys(made) : nullptr;
    press_tab(window);
    require(window.focused_control() == made.first, where + ": Tab focuses the first key");
    if (edge) {
        check_edge_move(window, *made.first, *edge, where);
    }
    const Control& ringed = edge ? static_cast<const Control&>(*edge) : static_cast<const Control&>(*made.first);
    const Size client = window.client_size();
    paint_and_present(window, Rect{0.0, 0.0, client.width, client.height});
    static_cast<void>(window.take_damage());
    static_cast<void>(window.take_band_presentation());
    int wakes = 0;
    window.set_paint_wake_handler(CountWake{&wakes});
    window.set_schedule_wake_handler(CountWake{&wakes});
    static_cast<void>(window.take_damage());
    wakes = 0;
    const Rect allowed = ring_allowance(ringed.absolute_bounds(), 1.0);
    const MetricsSnapshot before = window.metrics_snapshot();
    ComposeFrame shown = composed(window);
    constexpr int steps = 48;
    int presented_steps = 0;
    std::size_t changed = 0U;
    bool contained = true;
    bool complete = true;
    for (int step = 0; step < steps; ++step) {
        const stxlib::Optional<FrameTime> due = window.next_focus_ring_step();
        require(due.present(), where + ": the ring breathes");
        if (due.absent()) break;
        require(*due.value() > time.time, where + ": the next step lies ahead");
        time.time = *due.value();
        const DamageRegion areas = window.step_focus_ring(time.time);
        if (!areas.empty()) ++presented_steps;
        for (const Rect& area : areas.rectangles()) {
            contained = contained && allowed.contains(area);
        }
        const ComposeFrame next = composed(window);
        const ChangedPixels pixels = changed_pixels(shown, next, areas);
        changed += pixels.changed;
        complete = complete && pixels.outside == 0U;
        shown = next;
    }
    const FrameInterval breath = time.time - ManualTime{}.time;
    const MetricsSnapshot after = window.metrics_snapshot();
    require(presented_steps == steps, where + ": every step presents its glints");
    require(changed > 0U, where + ": the gold breathes");
    require(contained, where + ": a step presents only the ring's own rectangle");
    require(complete, where + ": no pixel changes outside what a step presents");
    require(breath >= std::chrono::milliseconds(1990) && breath <= std::chrono::milliseconds(2010),
            where + ": 48 steps take one breath");
    require(wakes == 0, where + ": the pulse wakes nothing");
    require(window.next_wake().absent(), where + ": the pulse is no part of the window's schedule");
    require(after.settle_nanoseconds == before.settle_nanoseconds, where + ": the pulse settles nothing");
    require(after.display_chunks_rebuilt == before.display_chunks_rebuilt &&
                after.paint_invalidations_consumed == before.paint_invalidations_consumed,
            where + ": the pulse records no control");
    require(after.content_damage_area == before.content_damage_area &&
                after.overlay_damage_area == before.overlay_damage_area,
            where + ": the pulse damages nothing");
    require(window.take_damage().empty() && window.take_band_presentation().empty(),
            where + ": the pulse leaves nothing owed");
    window.set_paint_wake_handler({});
    window.set_schedule_wake_handler({});
    window.motion_clock().set_time_source(nullptr);
}

void test_pulse_costs_the_window_nothing(OffscreenRaster& raster) {
    pulse_breath(raster, false, false);
    pulse_breath(raster, true, false);
    pulse_breath(raster, false, true);
}

// One of the program's turns: when it ran, what its poll fired and what it
// handed the host.
struct ProgramTurn final {
    FrameTime time{};
    std::vector<Rect> damage{};
    std::vector<Rect> band{};
};

bool same_turn(const ProgramTurn& left, const ProgramTurn& right) {
    const bool same = left.time == right.time && left.damage == right.damage && left.band == right.band;
    return same;
}

// Two seconds of a window whose band sweeps and whose field's text changes
// at every tenth turn, on a host that turns at the window's own next wake;
// with `ring`, a ring breathes on its own clock beside it.
std::vector<ProgramTurn> program_turns(OffscreenRaster& raster, const bool ring, int& ring_steps) {
    ManualTime time{};
    RingWindow made = ring_window();
    Window& window = *made.window;
    window.motion_clock().set_time_source(&time);
    set_reduced_motion(window, false);
    const FrameInterval refresh = std::chrono::duration_cast<FrameInterval>(std::chrono::microseconds(16'667));
    static_cast<void>(window.set_display_timing(DisplayTiming::fixed_rate(refresh, time.time)));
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
    // Focus in both; the keyboard's shows the ring.
    if (ring) {
        press_tab(window);
    } else {
        require(window.request_focus(made.first), "the first key takes focus with no cue");
    }
    const Size client = window.client_size();
    paint_and_present(window, Rect{0.0, 0.0, client.width, client.height});
    static_cast<void>(window.take_damage());
    static_cast<void>(window.take_band_presentation());
    std::vector<ProgramTurn> turns;
    const FrameTime end = time.time + std::chrono::seconds(2);
    int turn_count = 0;
    while (turn_count < 1000) {
        const stxlib::Optional<FrameTime> wake = window.next_wake();
        if (wake.absent() || *wake.value() >= end) break;
        // The ring's own steps, up to the program's next turn.
        stxlib::Optional<FrameTime> step = window.next_focus_ring_step();
        while (step.present() && *step.value() < *wake.value()) {
            time.time = std::max(time.time, *step.value());
            if (!window.step_focus_ring(time.time).empty()) ++ring_steps;
            step = window.next_focus_ring_step();
        }
        time.time = std::max(time.time, *wake.value());
        ++turn_count;
        if (turn_count % 10 == 0) {
            (*made.field).text = std::to_string(turn_count);
        }
        static_cast<void>(window.poll_frame_schedule(time.time));
        ProgramTurn turn{};
        turn.time = time.time;
        const DamageRegion damage = window.take_damage();
        const DamageRegion band = window.take_band_presentation();
        turn.damage.assign(damage.rectangles().begin(), damage.rectangles().end());
        turn.band.assign(band.rectangles().begin(), band.rectangles().end());
        turns.push_back(turn);
        for (const Rect& rectangle : damage.rectangles()) {
            paint_and_present(window, rectangle);
        }
    }
    window.motion_clock().set_time_source(nullptr);
    return turns;
}

// Rule 5: the same program with a ring and without one.
void test_ring_leaves_the_program_alone(OffscreenRaster& raster) {
    int ring_steps = 0;
    int no_steps = 0;
    const std::vector<ProgramTurn> with_ring = program_turns(raster, true, ring_steps);
    const std::vector<ProgramTurn> without = program_turns(raster, false, no_steps);
    std::cerr << "focus ring beside a program: " << with_ring.size() << " turns with a ring, " << without.size()
              << " without, " << ring_steps << " ring steps\n";
    require(!without.empty(), "the program runs");
    require(ring_steps >= 40 && no_steps == 0, "the ring breathes beside the program");
    bool same = with_ring.size() == without.size();
    for (std::size_t index = 0; same && index < without.size(); ++index) {
        same = same_turn(with_ring[index], without[index]);
    }
    require(same, "the program's turns, their times and what they present do not change with a ring");
}

// Rules 4 and 6: a ring that moves in a frame with damage shows with it, and
// a step due while a frame is owed leaves the present to that frame.
void test_the_programs_frames_come_first(OffscreenRaster& raster) {
    ManualTime time{};
    RingWindow made = ring_window();
    Window& window = *made.window;
    window.motion_clock().set_time_source(&time);
    set_reduced_motion(window, false);
    OffscreenAttachment attached(raster, window);
    window.set_band_presented(true);
    press_tab(window);
    const Size client = window.client_size();
    paint_and_present(window, Rect{0.0, 0.0, client.width, client.height});
    static_cast<void>(window.take_damage());
    static_cast<void>(window.take_band_presentation());
    require(window.composes_at_present() && !window.band_presented(), "with no band the ring alone is composed");
    // Content changes and a step falls due before its frame.
    (*made.clipped).text = "Changed";
    time.time = *window.next_focus_ring_step().value();
    require(window.step_focus_ring(time.time).empty(), "a step due while damage is owed presents nothing");
    const DamageRegion owed = window.take_damage();
    require(!owed.empty(), "the content's frame is owed");
    time.time = *window.next_focus_ring_step().value();
    require(window.step_focus_ring(time.time).empty(), "a step due before the frame's paint presents nothing");
    for (const Rect& rectangle : owed.rectangles()) {
        paint_and_present(window, rectangle);
    }
    time.time = *window.next_focus_ring_step().value();
    require(!window.step_focus_ring(time.time).empty(), "the breath goes on once the frame is shown");
    // The key moves: its damage and both rings' places are one frame.
    const Rect before = (*made.first).absolute_bounds();
    (*made.first).set_requested_bounds(Rect{before.x, before.y + 12.0, before.width, before.height});
    const DamageRegion moved = window.take_damage();
    const Rect after = (*made.first).absolute_bounds();
    for (const Point point : {ring_top(before, 1.0), ring_right(after, 1.0)}) {
        bool covered = false;
        for (const Rect& area : moved.rectangles()) {
            covered = covered || (point.x >= area.x && point.x <= area.right() && point.y >= area.y &&
                                  point.y <= area.bottom());
        }
        require(covered, "the ring's old and new places join the damage of the frame it moved in");
    }
    require(window.take_band_presentation().empty(), "a ring that moved with a frame is not presented apart from it");
    window.motion_clock().set_time_source(nullptr);
}

// Rule 7: the raster holds the ring.
void test_a_raster_ring_is_still(OffscreenRaster& raster) {
    ManualTime time{};
    RingWindow made = ring_window();
    Window& window = *made.window;
    window.motion_clock().set_time_source(&time);
    set_reduced_motion(window, false);
    OffscreenAttachment attached(raster, window);
    press_tab(window);
    const Size client = window.client_size();
    paint_and_present(window, Rect{0.0, 0.0, client.width, client.height});
    static_cast<void>(window.take_damage());
    require(!window.composes_at_present(), "nothing is composed at present time");
    require(window.next_focus_ring_step().absent(), "a ring in the raster has no pulse");
    require(window.next_wake().absent(), "a ring in the raster asks for no frame");
    window.motion_clock().set_time_source(nullptr);
}

// Rule 9: the draw trace on the headless host, a key's text changing at
// every step beside a ring.
void test_draw_trace_records_what_the_host_took(OffscreenRaster& raster) {
    RingWindow made = ring_window();
    host::HeadlessHost headless(*made.window);
    Window& window = *made.window;
    set_reduced_motion(window, true);
    OffscreenAttachment attached(raster, window);
    press_tab(window);
    const Size client = window.client_size();
    paint_and_present(window, Rect{0.0, 0.0, client.width, client.height});
    static_cast<void>(window.take_damage());
    const DrawTraceHostReport& report = window.draw_trace_host();
    require(std::string_view(report.host) == "headless", "the headless host declares itself to the draw trace");
    require(!report.invalidations && !report.draws, "the headless host reports no platform parts");
    window.set_draw_trace(default_draw_trace_frames);
    require(window.draw_trace_limit() == default_draw_trace_frames, "the draw trace turns on");
    constexpr int steps = 48;
    std::vector<std::vector<Rect>> handed{};
    for (int step = 0; step < steps; ++step) {
        (*made.first).text = std::to_string(step);
        const DamageRegion damage = window.take_damage();
        if (damage.empty()) continue;
        const std::span<const Rect> rectangles = damage.rectangles();
        handed.emplace_back(rectangles.begin(), rectangles.end());
        for (const Rect& rectangle : rectangles) {
            paint_and_present(window, rectangle);
        }
    }
    std::vector<DrawTraceFrame> frames{};
    window.read_draw_trace(frames);
    require(handed.size() == static_cast<std::size_t>(steps), "every change damages");
    require(frames.size() == handed.size(), "the trace keeps one frame per step");
    const std::size_t compared = std::min(frames.size(), handed.size());
    bool same_as_taken = true;
    bool nothing_else = true;
    for (std::size_t index = 0; index < compared; ++index) {
        const DrawTraceFrame& frame = frames[index];
        same_as_taken = same_as_taken && frame.content == handed[index];
        nothing_else = nothing_else && frame.overlay.empty() && frame.band.empty() && frame.invalidated.empty() &&
                       frame.draws.empty() && frame.presented && frame.rectangles_dropped == 0U;
    }
    require(same_as_taken, "each traced frame records the damage the host took, as it took it");
    require(nothing_else, "the frames record no overlay or band damage, no platform part, and are presented");
    window.set_draw_trace(0U);
    std::vector<DrawTraceFrame> after{};
    window.read_draw_trace(after);
    require(window.draw_trace_limit() == 0U && after.empty(), "the draw trace turns off and keeps nothing");
}

// Rule 8: every kind of focused control, with the cue shown.
void test_who_is_ringed(OffscreenRaster& raster) {
    const Rect place{20.0, 20.0, 160.0, 60.0};
    struct Subject final {
        const char* name;
        std::shared_ptr<Control> control;
        bool ringed;
    };
    std::vector<Subject> subjects{};
    subjects.push_back({"a key", make_control<Button>(StableId("who.key"), "Key"), true});
    const std::shared_ptr<Button> passed = make_control<Button>(StableId("who.passed"), "Key");
    (*passed).tab_stop = false;
    subjects.push_back({"a key Tab passes over", passed, false});
    const std::shared_ptr<Panel> canvas = make_control<Panel>(StableId("who.canvas"));
    (*canvas).focusable = true;
    (*canvas).tab_stop = false;
    subjects.push_back({"a focusable surface Tab passes over", canvas, false});
    subjects.push_back({"a one-line field", make_control<TextBox>(StableId("who.field"), "text"), true});
    const std::shared_ptr<TextBox> page = make_control<TextBox>(StableId("who.page"));
    (*page).multiline = true;
    subjects.push_back({"a text page", page, false});
    const std::shared_ptr<TextBox> read_page = make_control<TextBox>(StableId("who.read-page"));
    (*read_page).multiline = true;
    (*read_page).read_only = true;
    subjects.push_back({"a read-only text page", read_page, true});
    subjects.push_back({"a rich text page", make_control<RichTextBox>(StableId("who.rich"), "text"), false});
    const std::shared_ptr<RichTextBox> read_rich = make_control<RichTextBox>(StableId("who.read-rich"), "text");
    (*read_rich).read_only = true;
    subjects.push_back({"a read-only rich text page", read_rich, true});
    const std::shared_ptr<ContentTextEditor> content = make_control<ContentTextEditor>(StableId("who.content"));
    (*content).set_multiline(true);
    subjects.push_back({"a content editor of several lines", content, false});
    subjects.push_back(
        {"a content editor of one line", make_control<ContentTextEditor>(StableId("who.content-line")), true});
    subjects.push_back({"a raster canvas", make_control<RasterCanvas>(StableId("who.raster")), false});
    // A written value stands over the type's, on any control.
    const std::shared_ptr<Button> plain = make_control<Button>(StableId("who.plain"), "Key");
    (*plain).show_focus_ring = false;
    subjects.push_back({"a key that shows no ring", plain, false});
    const std::shared_ptr<RasterCanvas> marked = make_control<RasterCanvas>(StableId("who.marked"));
    (*marked).show_focus_ring = true;
    subjects.push_back({"a raster canvas that shows the ring", marked, true});
    const std::shared_ptr<TextBox> marked_page = make_control<TextBox>(StableId("who.marked-page"));
    (*marked_page).show_focus_ring = true;
    (*marked_page).multiline = true;
    subjects.push_back({"a text page that shows the ring", marked_page, true});
    const std::shared_ptr<Button> marked_passed = make_control<Button>(StableId("who.marked-passed"), "Key");
    (*marked_passed).tab_stop = false;
    (*marked_passed).show_focus_ring = true;
    subjects.push_back({"a key Tab passes over that would show the ring", marked_passed, false});
    for (const Subject& subject : subjects) {
        const std::string name = subject.name;
        const std::shared_ptr<Panel> root = make_control<Panel>(StableId("who.root"));
        (*subject.control).set_requested_bounds(place);
        (*root).add_child(subject.control);
        Window window(root, Size{200.0, 100.0});
        window.set_active(true);
        window.perform_layout();
        set_reduced_motion(window, true);
        OffscreenAttachment attached(raster, window);
        require(window.perform_semantic_action((*subject.control).stable_id().value(), SemanticAction::focus) &&
                    window.focus_cue_visible(),
                name + " takes focus with the cue shown");
        const Rect box = (*subject.control).absolute_bounds();
        const std::optional<WindowCapture> focused = capture(attached, 1.0, ColourScheme::light, false);
        require(focused.has_value(), name + " captures");
        if (!focused) continue;
        require(sapphire(pixel_at(*focused, ring_top(box, 1.0))) == subject.ringed,
                name + (subject.ringed ? " is ringed" : " has no ring"));
        window.point_out(subject.control, std::chrono::minutes(1));
        const std::optional<WindowCapture> pointed = capture(attached, 1.0, ColourScheme::light, false);
        require(pointed && sapphire(pixel_at(*pointed, ring_top(box, 1.0))), name + " is ringed by Show me");
    }
}

// Rule 8: the value each editor type gives show_focus_ring follows its lines
// and read_only as they change, a written value stands through those changes,
// and a reset gives the type's back.
struct EditorCase final {
    const char* name;
    std::shared_ptr<Control> control;
    void (*set_read_only)(Control& control, bool read_only);
    // Null for a type that is always of several lines.
    void (*set_multiline)(Control& control, bool multiline);
};

void text_box_read_only(Control& control, bool read_only) { static_cast<TextBox&>(control).read_only = read_only; }
void text_box_multiline(Control& control, bool multiline) { static_cast<TextBox&>(control).multiline = multiline; }
void rich_text_read_only(Control& control, bool read_only) { static_cast<RichTextBox&>(control).read_only = read_only; }
void content_read_only(Control& control, bool read_only) {
    static_cast<ContentTextEditor&>(control).set_read_only(read_only);
}
void content_multiline(Control& control, bool multiline) {
    static_cast<ContentTextEditor&>(control).set_multiline(multiline);
}

void test_the_type_value_follows_the_editor() {
    const std::vector<EditorCase> cases{
        {"TextBox", make_control<TextBox>(StableId("type.text")), &text_box_read_only, &text_box_multiline},
        {"RichTextBox", make_control<RichTextBox>(StableId("type.rich"), "text"), &rich_text_read_only, nullptr},
        {"ContentTextEditor", make_control<ContentTextEditor>(StableId("type.content")), &content_read_only,
         &content_multiline},
    };
    for (const EditorCase& row : cases) {
        const std::string name = row.name;
        Control& control = *row.control;
        // Every order of the two switches ends at the same answer.
        for (const bool read_only_first : {false, true}) {
            for (const bool several : {false, true}) {
                if (!several && row.set_multiline == nullptr) continue;
                for (const bool read_only : {false, true}) {
                    if (read_only_first) row.set_read_only(control, read_only);
                    if (row.set_multiline != nullptr) row.set_multiline(control, several);
                    row.set_read_only(control, read_only);
                    require(control.show_focus_ring.read() == (!several || read_only),
                            name + " shows the ring except while it edits several lines");
                }
            }
        }
        require(!control.should_serialize_property("show_focus_ring"), name + "'s own value is not serialized");
        for (const bool written : {false, true}) {
            control.show_focus_ring = written;
            for (const bool read_only : {true, false, true}) {
                row.set_read_only(control, read_only);
                require(control.show_focus_ring.read() == written, name + " keeps a written value as read_only changes");
            }
            require(control.should_serialize_property("show_focus_ring"), name + " serializes a written value");
        }
        row.set_read_only(control, false);
        require(control.reset_property("show_focus_ring") && !control.show_focus_ring.read() &&
                    !control.should_serialize_property("show_focus_ring"),
                name + " has its type's value back after a reset");
    }
}

// Rule 8: a composite, whose focus lies in its edit part, reads that part's
// value until it has its own.
class PageField final : public Panel {
public:
    explicit PageField(StableId stable_id) : Panel(std::move(stable_id)) {}
    void set_page(const std::shared_ptr<TextBox>& page) {
        page_ = page;
        add_child(page);
    }
    [[nodiscard]] Ptr focus_target() const override { return page_; }

private:
    std::shared_ptr<TextBox> page_;
};

void test_a_composite_follows_its_edit_part() {
    const std::shared_ptr<PageField> field = make_control<PageField>(StableId("part.field"));
    require((*field).show_focus_ring.read(), "a control with no edit part has its type's value");
    const std::shared_ptr<TextBox> page = make_control<TextBox>(StableId("part.page"));
    (*field).set_page(page);
    for (const bool several : {false, true}) {
        (*page).multiline = several;
        for (const bool read_only : {false, true}) {
            (*page).read_only = read_only;
            require((*field).show_focus_ring.read() == (!several || read_only), "a composite reads its edit part's value");
        }
    }
    for (const bool written : {false, true}) {
        (*field).show_focus_ring = written;
        (*page).show_focus_ring = !written;
        require((*field).show_focus_ring.read() == written, "a composite's own written value stands over its edit part's");
    }
    require((*field).reset_property("show_focus_ring") && !(*field).show_focus_ring.read(),
            "a reset composite reads its edit part's value again");
}

// Everything a focusable control hears and tells, as text, for comparing two
// runs.
class Witness final : public Panel {
public:
    Witness(StableId stable_id, std::vector<std::string>& log) : Panel(std::move(stable_id)), log_(log) {
        focusable = true;
    }

    void on_focus_changed(bool focused) override {
        note(focused ? "focused" : "left");
        Panel::on_focus_changed(focused);
    }
    void on_focus_cue_changed(bool visible) override {
        note(visible ? "cue shown" : "cue hidden");
        Panel::on_focus_cue_changed(visible);
    }

protected:
    void on_key_down(KeyEventArgs& arguments) override {
        note("key " + std::to_string(arguments.physical_key));
        Panel::on_key_down(arguments);
    }

private:
    void note(const std::string& what) { log_.push_back(std::string(stable_id().value()) + " " + what); }

    std::vector<std::string>& log_;
};

std::vector<std::string> keyboard_run(bool shown) {
    std::vector<std::string> log{};
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("run.root"));
    std::vector<std::shared_ptr<Witness>> made{};
    for (const char* const id : {"run.a", "run.b", "run.c"}) {
        const std::shared_ptr<Witness> control = make_control<Witness>(StableId(id), log);
        (*control).set_requested_bounds(Rect{10.0 + 60.0 * static_cast<double>(made.size()), 20.0, 40.0, 40.0});
        (*root).add_child(control);
        made.push_back(control);
    }
    (*made[1]).show_focus_ring = shown;
    Window window(root, Size{200.0, 80.0});
    window.set_active(true);
    window.perform_layout();
    window.set_focus_regions({made[0], made[1]});
    struct Press final {
        std::uint32_t key;
        Modifier modifiers;
    };
    const std::vector<Press> presses{
        {PhysicalKey::tab, Modifier::none},   {PhysicalKey::tab, Modifier::none}, {PhysicalKey::a, Modifier::none},
        {PhysicalKey::tab, Modifier::none},   {PhysicalKey::tab, Modifier::shift}, {PhysicalKey::f6, Modifier::none},
        {PhysicalKey::f6, Modifier::none},    {PhysicalKey::enter, Modifier::none},
    };
    for (const Press& press : presses) {
        KeyEvent event{};
        event.action = KeyAction::down;
        event.physical_key = press.key;
        event.modifiers = press.modifiers;
        const bool handled = window.dispatch_key(event);
        event.action = KeyAction::up;
        static_cast<void>(window.dispatch_key(event));
        window.perform_layout();
        const Control::Ptr focused = window.focused_control();
        log.push_back(std::string(handled ? "taken" : "passed on") + ", keyboard at " +
                      (focused ? std::string((*focused).stable_id().value()) : std::string("nothing")));
        for (const std::shared_ptr<Witness>& control : made) {
            const AnatomyStateSet states = (*control).anatomy_states();
            log.push_back(std::string(states.contains(AnatomyState::focused) ? "focused" : "-") +
                          (states.contains(AnatomyState::focus_visible) ? " visible" : " -"));
        }
    }
    return log;
}

void test_show_focus_ring_changes_the_ring_only(OffscreenRaster& raster) {
    require(keyboard_run(true) == keyboard_run(false),
            "focus, Tab, F6, keys, cue notifications and focus states are the same with and without the ring");

    // Written while focused: the ring is presented away and back, the program
    // owes no frame, and accessibility reads the same.
    RingWindow made = ring_window();
    Window& window = *made.window;
    set_reduced_motion(window, true);
    OffscreenAttachment attached(raster, window);
    window.set_band_presented(true);
    press_tab(window);
    const Size client = window.client_size();
    paint_and_present(window, Rect{0.0, 0.0, client.width, client.height});
    SemanticSnapshot before = window.semantic_snapshot();
    before.generation = 0U;
    static_cast<void>(window.take_damage());
    static_cast<void>(window.take_band_presentation());
    for (const bool shown : {false, true}) {
        (*made.first).show_focus_ring = shown;
        const std::string now = shown ? "a ring that comes back" : "a ring taken away";
        require(window.take_damage().empty(), now + " damages nothing of the program's");
        require(!window.take_band_presentation().empty(), now + " is presented");
        (*made.first).show_focus_ring = shown;
        require(window.take_band_presentation().empty(), "an equal write presents nothing");
        SemanticSnapshot after = window.semantic_snapshot();
        after.generation = 0U;
        require(after.to_json() == before.to_json(), now + " changes nothing accessibility reports");
        require(window.focused_control() == made.first && window.focus_cue_visible(), now + " leaves the focus");
        const std::optional<WindowCapture> picture = capture(attached, 1.0, ColourScheme::light, false);
        require(picture && sapphire(pixel_at(*picture, ring_top(first_bounds, 1.0))) == shown,
                now + " shows so in the window");
        static_cast<void>(window.take_damage());
        static_cast<void>(window.take_band_presentation());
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
    test_ring_shows_over_the_band(*raster);
    test_pulse_costs_the_window_nothing(*raster);
    test_ring_leaves_the_program_alone(*raster);
    test_the_programs_frames_come_first(*raster);
    test_a_raster_ring_is_still(*raster);
    test_who_is_ringed(*raster);
    test_the_type_value_follows_the_editor();
    test_a_composite_follows_its_edit_part();
    test_show_focus_ring_changes_the_ring_only(*raster);
    test_draw_trace_records_what_the_host_took(*raster);
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "focus ring raster tests passed\n";
    return 0;
}
