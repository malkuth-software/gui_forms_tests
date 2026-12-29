// The window outer band (owner, 2026-11-08; the active border study,
// section 2.2, and the owner's answers): the root is measured against the
// client size less the band and arranged inside it, coordinates follow
// the inset, the band hits nothing (overlays included), lighting and
// flashing repaint the strips only and never lay out, the width snaps to
// whole device pixels, the band is drawn after every plane, the theme's
// `window` rule styles it, high contrast and reduced motion still it,
// full screen hides it on request, and its corners follow the host's
// report, including after the host reports a change of window state
// (HostWindowStateEvent: full screen, maximize, snap, restore). Phase 3
// (cp33): per-edge reservations, cycling and the limiter, colour roles,
// textures, and the host's shaping report (docs/user/window-band.md). The
// band composed at present time (owner ruling, 2026-12-04): the paint
// leaves it out, a flash paints nothing, compose_band draws the strips.

#include "src/core/theme_language/compiler/theme_compiler.hpp"
#include "support/theme_definition_heap.hpp"
#include "gui_forms/basic_controls.hpp"
#include "gui_forms/container_controls.hpp"
#include "gui_forms/binding/property_type/property_type.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/engine/motion_clock/motion_clock.hpp"
#include "gui_forms/engine/primitive_registry/primitive_registry.hpp"
#include "gui_forms/engine/theme_rules/theme_rules.hpp"
#include "gui_forms/types/engine_types/engine_types.hpp"
#include "gui_forms/host/types/host_capability/host_capability.hpp"
#include "gui_forms/host/types/host_types.hpp"
#include "gui_forms/scheduler/types/scheduler_types.hpp"
#include "gui_forms/semantics/types/semantic_types.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/theme/theme/theme.hpp"
#include "gui_forms/theme/types/theme_types.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/borrow/borrowed_view/borrowed_view.hpp"
#include "gui_forms/diagnostics/invalidation_overlay/invalidation_overlay.hpp"
#include "gui_forms/paint_framebuffer.hpp"
#include "gui_forms/resources/image_registry/image_registry.hpp"
#include "gui_forms/presentation/band/window_band.hpp"
#include "gui_forms/presentation/presentation_types.hpp"
#include "gui_forms/window/window.hpp"
#include "headless_host.hpp"

#include <stxlib/optional.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;
using theme_language::CompileOutcome;
using theme_language::DiagnosticCode;
using theme_language::SelectorVocabulary;
using theme_language::ThemeCompileInput;
using theme_language::ThemeCompiler;
using theme_language::ThemeDiagnostic;
using theme_language::ThemeDiagnosticList;
using theme_language::ThemeSource;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

bool near(double left, double right) noexcept {
    const bool close = std::fabs(left - right) < 1.0e-9;
    return close;
}

bool near(Rect left, Rect right) noexcept {
    const bool close =
        near(left.x, right.x) && near(left.y, right.y) && near(left.width, right.width) && near(left.height, right.height);
    return close;
}

// A panel that records the size the layout pass hands it.
class SlotProbe final : public Panel {
public:
    explicit SlotProbe(StableId stable_id) : Panel(std::move(stable_id)) {}

    Size measure(Size available) override {
        handed = available;
        const Size measured = Panel::measure(available);
        return measured;
    }

    Size handed{};
};

// The motion clock's time, set by the test. Declared before the window
// whose clock borrows it, so it outlives the installation.
class ManualTime final : public MotionTimeSource {
public:
    [[nodiscard]] FrameTime now() const noexcept override { return time; }
    FrameTime time{std::chrono::seconds(1000)};
};

// One drawing operation the window replayed, in order.
struct PaintedShape final {
    Rect rect{};
    Color colour{};
    bool rounded_stroke{};
    double radius{};
    double width{};
};

// Records the window's drawing operations, in replay order.
class ShapePainter final : public Painter {
public:
    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    void fill_rect(Rect rect, Color colour) override {
        PaintedShape shape{};
        shape.rect = rect;
        shape.colour = colour;
        shapes.push_back(shape);
    }
    void stroke_rect(Rect rect, Color colour, double width) override {
        PaintedShape shape{};
        shape.rect = rect;
        shape.colour = colour;
        shape.width = width;
        shapes.push_back(shape);
    }
    void stroke_rounded_rect(Rect rect, double radius, Color colour, double width) override {
        PaintedShape shape{};
        shape.rect = rect;
        shape.colour = colour;
        shape.rounded_stroke = true;
        shape.radius = radius;
        shape.width = width;
        shapes.push_back(shape);
    }
    // A path stroke (a moving band's outline) records its colour and width;
    // a trimmed stroke (a glint) is marked by a zero rect width.
    void stroke_path(PaintPathView, const StrokeStyle& style) override {
        PaintedShape shape{};
        shape.rect = Rect{0.0, 0.0, stroke_trim_keeps_whole(style.trim) ? 1.0 : 0.0, 0.0};
        shape.colour = style.color;
        shape.width = style.width;
        shapes.push_back(shape);
    }
    void draw_line(Point from, Point to, Color colour, double width) override {
        PaintedShape shape{};
        shape.rect = Rect{from.x, from.y, to.x - from.x, to.y - from.y};
        shape.colour = colour;
        shape.width = width;
        shapes.push_back(shape);
    }
    // An image or text draws no colour the tests look for, but holds its
    // place in the order.
    void draw_image(ImageId, Rect destination, double) override {
        PaintedShape shape{};
        shape.rect = destination;
        shapes.push_back(shape);
    }
    void draw_text_utf8(Point origin, std::string_view, FontSpec, Color colour) override {
        PaintedShape shape{};
        shape.rect = Rect{origin.x, origin.y, 0.0, 0.0};
        shape.colour = colour;
        shapes.push_back(shape);
    }

    // Groups begun with an effect (the content wash), and with none.
    void begin_group(const PaintGroup& group) override {
        if (group.effect) ++effect_groups;
        Painter::begin_group(group);
    }

    std::vector<PaintedShape> shapes;
    std::size_t effect_groups{};
};

// A framebuffer's painter that draws fills only: premultiplied BGRA bytes at
// its scale, after its translation, inside its clip (what compose_band reads
// back from a strip).
class FillPainter final : public Painter {
public:
    FillPainter(std::vector<std::byte>& pixels, std::uint32_t width, std::uint32_t height, double scale)
        : pixels_(&pixels), width_(width), height_(height), scale_(scale) {}

    void reset() {
        offset_ = Point{};
        clip_ = whole_clip();
        saved_.clear();
    }
    void save() override { saved_.push_back(State{offset_, clip_}); }
    void restore() override {
        if (saved_.empty()) return;
        offset_ = saved_.back().offset;
        clip_ = saved_.back().clip;
        saved_.pop_back();
    }
    void translate(Point by) override {
        offset_.x += by.x;
        offset_.y += by.y;
    }
    void clip_rect(Rect rect) override {
        clip_ = Rect::intersection(clip_, Rect{rect.x + offset_.x, rect.y + offset_.y, rect.width, rect.height});
    }
    void fill_rect(Rect rect, Color colour) override {
        const Rect placed =
            Rect::intersection(clip_, Rect{rect.x + offset_.x, rect.y + offset_.y, rect.width, rect.height});
        if (placed.empty()) return;
        const std::uint32_t left = device(placed.x, width_);
        const std::uint32_t right = device(placed.right(), width_);
        const std::uint32_t top = device(placed.y, height_);
        const std::uint32_t bottom = device(placed.y + placed.height, height_);
        const std::array<std::byte, 4> bgra{premultiplied(colour.blue, colour.alpha),
                                            premultiplied(colour.green, colour.alpha),
                                            premultiplied(colour.red, colour.alpha), std::byte{colour.alpha}};
        for (std::uint32_t y = top; y < bottom; ++y) {
            for (std::uint32_t x = left; x < right; ++x) {
                const std::size_t at = (static_cast<std::size_t>(y) * width_ + x) * 4U;
                std::copy(bgra.begin(), bgra.end(), (*pixels_).begin() + static_cast<std::ptrdiff_t>(at));
            }
        }
    }
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    void draw_image(ImageId, Rect, double) override {}

private:
    struct State final {
        Point offset{};
        Rect clip{};
    };
    static Rect whole_clip() noexcept { return Rect{-1.0e9, -1.0e9, 2.0e9, 2.0e9}; }
    // A logical coordinate in device pixels, to the nearest, within [0, limit].
    [[nodiscard]] std::uint32_t device(double logical, std::uint32_t limit) const noexcept {
        const double rounded = std::floor(logical * scale_ + 0.5);
        return static_cast<std::uint32_t>(std::clamp(rounded, 0.0, static_cast<double>(limit)));
    }
    static std::byte premultiplied(std::uint8_t channel, std::uint8_t alpha) noexcept {
        return std::byte{static_cast<std::uint8_t>((static_cast<unsigned>(channel) * alpha + 127U) / 255U)};
    }

    std::vector<std::byte>* pixels_{};
    std::uint32_t width_{};
    std::uint32_t height_{};
    double scale_{1.0};
    Point offset_{};
    Rect clip_{whole_clip()};
    std::vector<State> saved_;
};

// The framebuffer FillRaster makes: rows of premultiplied BGRA, tightly
// packed, drawn by a FillPainter.
class FillFramebuffer final : public PaintFramebuffer {
public:
    FillFramebuffer(std::uint32_t width, std::uint32_t height, double scale)
        : width_(width), height_(height), pixels_(static_cast<std::size_t>(width) * height * 4U, std::byte{0x5A}),
          painter_(pixels_, width, height, scale) {}
    bool begin(const ImageRegistry&, Rect) override {
        painter_.reset();
        return true;
    }
    void end() override {}
    Painter& painter() noexcept override { return painter_; }
    BorrowedMutableSpan<std::byte> pixels() noexcept override {
        return detail::lend_mutable_view(pixels_.data(), pixels_.size(), lender_);
    }
    std::size_t row_bytes() const noexcept override { return static_cast<std::size_t>(width_) * 4U; }
    std::uint32_t width() const noexcept override { return width_; }
    std::uint32_t height() const noexcept override { return height_; }

private:
    std::uint32_t width_{};
    std::uint32_t height_{};
    std::vector<std::byte> pixels_;
    detail::BorrowLender lender_;
    FillPainter painter_;
};

// The framebuffer painter a test installs (Window::set_framebuffer_painter):
// makes FillFramebuffers and counts them.
class FillRaster final : public Painter {
public:
    std::unique_ptr<PaintFramebuffer> create_framebuffer(Size logical_size, double scale) override {
        ++made;
        const std::uint32_t width = static_cast<std::uint32_t>(std::ceil(logical_size.width * scale));
        const std::uint32_t height = static_cast<std::uint32_t>(std::ceil(logical_size.height * scale));
        std::unique_ptr<PaintFramebuffer> framebuffer = std::make_unique<FillFramebuffer>(width, height, scale);
        return framebuffer;
    }
    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    void fill_rect(Rect, Color) override {}
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    void draw_image(ImageId, Rect, double) override {}

    std::size_t made{};
};

// A frame of `width` by `height` premultiplied BGRA pixels, all zero.
struct TestFrame final {
    TestFrame(std::uint32_t frame_width, std::uint32_t frame_height)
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
    // Whether the pixel at (x, y) is `colour`, opaque, premultiplied BGRA.
    [[nodiscard]] bool shows(std::uint32_t x, std::uint32_t y, Color colour) const {
        const std::size_t at = (static_cast<std::size_t>(y) * width + x) * 4U;
        return std::to_integer<std::uint8_t>(pixels[at]) == colour.blue &&
               std::to_integer<std::uint8_t>(pixels[at + 1U]) == colour.green &&
               std::to_integer<std::uint8_t>(pixels[at + 2U]) == colour.red &&
               std::to_integer<std::uint8_t>(pixels[at + 3U]) == colour.alpha;
    }
    [[nodiscard]] bool clear(std::uint32_t x, std::uint32_t y) const {
        return shows(x, y, Color::rgba(0, 0, 0, 0));
    }

    std::uint32_t width{};
    std::uint32_t height{};
    std::vector<std::byte> pixels;
};

// Whether any of the painter's operations drew `colour`.
bool painted_colour(const ShapePainter& painter, Color colour) {
    for (const PaintedShape& shape : painter.shapes) {
        if (shape.colour == colour) return true;
    }
    return false;
}

// The node with `stable_id` among `nodes` and their descendants, or null.
const SemanticNode* find_node(const std::vector<SemanticNode>& nodes, std::string_view stable_id) {
    for (const SemanticNode& node : nodes) {
        if (node.stable_id == stable_id) return &node;
        const SemanticNode* found = find_node(node.children, stable_id);
        if (found != nullptr) return found;
    }
    return nullptr;
}
const SemanticNode* find_node(std::vector<SemanticNode>&& nodes, std::string_view stable_id) = delete;

// Whether every damaged rectangle lies in the band `width` wide along the
// edges of `client`: none reaches into the content rectangle.
bool damage_only_in_band(const DamageRegion& damage, Size client, double width) {
    if (damage.empty()) return false;
    const Rect content{width, width, client.width - 2.0 * width, client.height - 2.0 * width};
    for (const Rect& rectangle : damage.rectangles()) {
        const Rect inside = Rect::intersection(rectangle, content);
        if (!inside.empty()) return false;
    }
    return true;
}

// Paints the whole client area and reports it presented, so that no
// earlier damage or paint mark is left pending.
void paint_all(Window& window) {
    ShapePainter painter{};
    const Size client = window.client_size();
    const stxlib::Optional<PaintReceipt> receipt = window.paint(painter, Rect{0.0, 0.0, client.width, client.height});
    if (receipt.present()) static_cast<void>(window.notify_presented(*receipt.value()));
    static_cast<void>(window.take_damage());
}

bool refused(Window& window, WindowBandOptions options) {
    const WindowBandSnapshot before = window.band_snapshot();
    bool thrown = false;
    try {
        window.declare_band(options);
    } catch (const std::invalid_argument&) {
        thrown = true;
    }
    const WindowBandSnapshot after = window.band_snapshot();
    return thrown && after.declared == before.declared && after.options == before.options;
}

std::shared_ptr<const Theme> theme_of(std::string_view text, std::vector<ThemeDiagnostic>& diagnostics) {
    const PrimitiveRegistry& registry = builtin_primitive_registry();
    ThemeSource source{};
    source.file = "band.theme.css";
    source.text = text;
    const ThemeCompileInput input{.source = source,
                                  .registry = registry,
                                  .vocabulary = SelectorVocabulary{},
                                  .published_values = {},
                                  .resources = {},
                                  .images = {},
                                  .requires_engine = current_engine_version};
    ThemeCompiler compiler{};
    ThemeDiagnosticList list{};
    ThemeRuleSheet sheet{};
    const CompileOutcome outcome = compiler.compile(input, sheet, list);
    require(outcome == CompileOutcome::compiled, "the band sheet compiles");
    for (const ThemeDiagnostic& diagnostic : list.records()) diagnostics.push_back(diagnostic);
    const std::unique_ptr<ThemeDefinition> definition = test_support::professional_definition();
    (*definition).id = "band-theme";
    (*definition).rules = sheet;
    std::shared_ptr<const Theme> theme = Theme::create(*definition);
    return theme;
}

void test_layout_inset() {
    std::shared_ptr<SlotProbe> root = make_control<SlotProbe>(StableId("band.root"));
    std::shared_ptr<Button> child = make_control<Button>(StableId("band.child"));
    (*child).set_requested_bounds({0.0, 0.0, 20.0, 20.0});
    (*root).add_child(child);
    Window window(root, Size{200.0, 100.0});
    window.perform_layout();
    require(!window.band_snapshot().declared, "a window starts with no band");
    require(window.content_rect() == Rect{0.0, 0.0, 200.0, 100.0}, "no band: the content is the client area");

    window.declare_band(WindowBandOptions{4.0, WindowBandFullScreen::stays});
    window.perform_layout();
    const WindowBandSnapshot snapshot = window.band_snapshot();
    require(snapshot.declared && snapshot.reserved && near(snapshot.width, 4.0), "the band reserves its width");
    require(window.content_rect() == Rect{4.0, 4.0, 192.0, 92.0}, "the content rectangle is the client less the band");
    require(window.root_slot() == Rect{4.0, 4.0, 192.0, 92.0}, "the root slot is inset by the band");
    require((*root).committed_arranged_bounds() == Rect{4.0, 4.0, 192.0, 92.0}, "the root is arranged inside the band");
    require((*root).handed == Size{192.0, 92.0}, "the root is measured against the client less the band");

    // Coordinates derived from the root's arranged bounds follow the inset.
    require((*child).absolute_bounds() == Rect{4.0, 4.0, 20.0, 20.0}, "a child's absolute bounds follow the inset");
    require((*child).point_to_window(Point{1.0, 2.0}) == Point{5.0, 6.0}, "point_to_window follows the inset");
    require((*child).point_from_window(Point{5.0, 6.0}) == Point{1.0, 2.0}, "point_from_window follows the inset");
    const SemanticSnapshot semantics = window.semantic_snapshot();
    const SemanticNode* child_node = find_node(semantics.roots, "band.child");
    require(child_node != nullptr && (*child_node).bounds == Rect{4.0, 4.0, 20.0, 20.0},
            "the accessibility frame follows the inset");

    // The chrome insets are measured inside the band.
    window.set_chrome_insets(Insets{10.0, 0.0, 0.0, 0.0});
    window.perform_layout();
    require(window.root_slot() == Rect{14.0, 4.0, 182.0, 92.0}, "chrome insets lie inside the band");
    window.set_chrome_insets(Insets{});

    // A resize keeps the reservation, and its damage reaches the old band.
    static_cast<void>(window.take_damage());
    window.resize(Size{240.0, 100.0});
    const DamageRegion resized = window.take_damage();
    require(resized.bounds().contains(Rect{196.0, 0.0, 4.0, 100.0}), "a resize damages the old right band");
    require(resized.bounds().contains(Rect{236.0, 0.0, 4.0, 100.0}), "a resize damages the new right band");
    window.perform_layout();
    require((*root).committed_arranged_bounds() == Rect{4.0, 4.0, 232.0, 92.0}, "a resize keeps the band");

    window.undeclare_band();
    window.perform_layout();
    require(!window.band_snapshot().declared && !window.band_snapshot().reserved, "undeclared, nothing is reserved");
    require((*root).committed_arranged_bounds() == Rect{0.0, 0.0, 240.0, 100.0},
            "undeclaring lays the root out at the origin again");

    const double nan = std::numeric_limits<double>::quiet_NaN();
    require(refused(window, WindowBandOptions{-1.0, WindowBandFullScreen::stays}), "a negative width is refused");
    require(refused(window, WindowBandOptions{nan, WindowBandFullScreen::stays}), "a NaN width is refused");
    require(refused(window, WindowBandOptions{33.0, WindowBandFullScreen::stays}), "a width past 32 is refused");
    require(refused(window, WindowBandOptions{1.0, static_cast<WindowBandFullScreen>(7)}),
            "an unknown full-screen choice is refused");
}

void test_band_hits_nothing() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("hit.root"));
    std::shared_ptr<Button> child = make_control<Button>(StableId("hit.child"));
    (*child).set_requested_bounds({0.0, 0.0, 20.0, 20.0});
    (*root).add_child(child);
    Window window(root, Size{200.0, 100.0});
    // An overlay covering the whole client area.
    std::shared_ptr<Button> cover = make_control<Button>(StableId("hit.cover"));
    (*cover).set_requested_bounds({0.0, 0.0, 200.0, 100.0});
    OverlayToken token = window.open_overlay(child, cover);
    window.perform_layout();
    require(window.hit_test(Point{2.0, 50.0}) == cover, "without a band the overlay is hit at the edge");

    window.declare_band(WindowBandOptions{4.0, WindowBandFullScreen::stays});
    require(window.hit_test(Point{2.0, 50.0}) == nullptr, "the left band hits nothing, overlays included");
    require(window.hit_test(Point{100.0, 98.0}) == nullptr, "the bottom band hits nothing");
    require(window.hit_test(Point{199.0, 0.0}) == nullptr, "a corner of the band hits nothing");
    require(window.hit_test(Point{100.0, 50.0}) == cover, "inside the content the overlay is hit");
    token.disconnect();
    window.perform_layout();
    require(window.hit_test(Point{5.0, 5.0}) == child, "inside the content the inset child is hit");
    require(window.hit_test(Point{3.0, 5.0}) == nullptr, "just outside the content, nothing");
}

void test_appearance_touches_paint_only() {
    ManualTime time{};
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("flash.root"));
    Window window(root, Size{200.0, 100.0});
    window.motion_clock().set_time_source(&time);
    window.declare_band(WindowBandOptions{2.0, WindowBandFullScreen::stays});
    window.perform_layout();
    paint_all(window);
    const Rect arranged = (*root).committed_arranged_bounds();
    const std::uint64_t arranges = window.metrics_snapshot().arrange_passes;
    const std::uint64_t measures = window.metrics_snapshot().measure_passes;

    // Blue: a saturated red never flashes (test_limiter).
    const Color blue = Color::rgba(0, 90, 200);
    const Color grey = Color::rgba(90, 90, 90);
    WindowBandAppearance lit{};
    lit.state = WindowBandState::lit;
    lit.lit_colour.set(blue);
    lit.rest_colour.set(grey);
    window.set_band_appearance(lit);
    require(window.band_snapshot().drawn == blue, "lit, the band draws the lit colour");
    const DamageRegion lit_damage = window.take_damage();
    require(damage_only_in_band(lit_damage, Size{200.0, 100.0}, 2.0), "lighting damages the band strips only");
    window.perform_layout();
    require(window.metrics_snapshot().arrange_passes == arranges && window.metrics_snapshot().measure_passes == measures,
            "lighting lays nothing out");
    require((*root).committed_arranged_bounds() == arranged, "lighting moves no content");

    // Flashing: the colour changes every half second, the strips only.
    WindowBandAppearance flashing = lit;
    flashing.state = WindowBandState::flashing;
    window.set_band_appearance(flashing);
    require(window.band_snapshot().flashing, "a flash runs");
    static_cast<void>(window.take_damage());
    time.time += std::chrono::milliseconds(400);
    static_cast<void>(window.poll_frame_schedule(time.time));
    require(window.band_snapshot().flash_changes == 0U, "no change before half a second");
    time.time += std::chrono::milliseconds(200);
    static_cast<void>(window.poll_frame_schedule(time.time));
    require(window.band_snapshot().flash_changes == 1U && window.band_snapshot().drawn == grey,
            "half a second on, the band shows its rest colour");
    require(damage_only_in_band(window.take_damage(), Size{200.0, 100.0}, 2.0), "a flash damages the strips only");
    time.time += std::chrono::milliseconds(500);
    static_cast<void>(window.poll_frame_schedule(time.time));
    require(window.band_snapshot().flash_changes == 2U && window.band_snapshot().drawn == blue,
            "a second half second on, lit again");
    window.perform_layout();
    require(window.metrics_snapshot().arrange_passes == arranges, "flashing lays nothing out");

    // Reduced motion stills the flash at its lit pose.
    PresentationSettings settings = window.presentation_settings();
    settings.reduced_motion = true;
    window.set_presentation_settings(settings);
    // The write's consequences run at the window's next settle, here a layout.
    window.perform_layout();
    require(!window.band_snapshot().flashing && window.band_snapshot().drawn == blue,
            "reduced motion stills the flash, lit, at the next settle");
    time.time += std::chrono::milliseconds(2000);
    static_cast<void>(window.poll_frame_schedule(time.time));
    require(window.band_snapshot().flash_changes == 2U, "a stilled flash changes nothing");
    settings.reduced_motion = false;
    window.set_presentation_settings(settings);
    window.perform_layout();
    require(window.band_snapshot().flashing, "the flash runs again after the next settle");

    // Resting shows the rest colour; an appearance set while undeclared is
    // kept and shown once declared.
    WindowBandAppearance rest = lit;
    rest.state = WindowBandState::rest;
    window.set_band_appearance(rest);
    require(!window.band_snapshot().flashing && window.band_snapshot().drawn == grey, "at rest, the rest colour");
    window.undeclare_band();
    window.set_band_appearance(lit);
    window.declare_band(WindowBandOptions{2.0, WindowBandFullScreen::stays});
    require(window.band_snapshot().drawn == blue, "the appearance set while undeclared shows");
    window.motion_clock().set_time_source(nullptr);
}

// The band composed at present time (owner ruling, 2026-12-04): asked for,
// with a framebuffer painter, the paint leaves the band out of the raster;
// a flash's change paints nothing and keeps the strips for the host; and
// compose_band draws the strips over a copy of the frame, inside its clip,
// rendered once a change.
void test_band_composed_at_present() {
    ManualTime time{};
    FillRaster raster{};
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("present.root"));
    Window window(root, Size{200.0, 100.0});
    window.motion_clock().set_time_source(&time);
    window.declare_band(WindowBandOptions{2.0, WindowBandFullScreen::stays});
    // Blue: a saturated red never flashes (test_limiter).
    const Color blue = Color::rgba(0, 90, 200);
    const Color grey = Color::rgba(90, 90, 90);
    WindowBandAppearance lit{};
    lit.state = WindowBandState::lit;
    lit.lit_colour.set(blue);
    lit.rest_colour.set(grey);
    window.set_band_appearance(lit);
    window.perform_layout();
    paint_all(window);

    // Asked for with no framebuffer painter: not in force, nothing changes.
    window.set_band_presented(true);
    require(window.band_presented_requested() && !window.band_presented(),
            "with no framebuffer painter the band is not composed at present time");
    require(window.take_damage().empty(), "asking with no painter damages nothing");

    // The painter puts it in force: the strips are painted once, without
    // the band.
    window.set_framebuffer_painter(&raster);
    require(window.band_presented(), "with a framebuffer painter the band is composed at present time");
    require(damage_only_in_band(window.take_damage(), Size{200.0, 100.0}, 2.0),
            "coming into force damages the band strips only");
    ShapePainter without{};
    const stxlib::Optional<PaintReceipt> receipt = window.paint(without, Rect{0.0, 0.0, 200.0, 100.0});
    if (receipt.present()) static_cast<void>(window.notify_presented(*receipt.value()));
    require(!painted_colour(without, blue), "the paint leaves the band out");
    static_cast<void>(window.take_damage());

    // A flash: each change keeps the strips for the host and paints nothing.
    WindowBandAppearance flashing = lit;
    flashing.state = WindowBandState::flashing;
    window.set_band_appearance(flashing);
    require(window.band_snapshot().flashing, "a flash runs");
    require(window.take_damage().empty(), "starting a flash paints nothing");
    static_cast<void>(window.take_band_presentation());
    time.time += std::chrono::milliseconds(600);
    static_cast<void>(window.poll_frame_schedule(time.time));
    require(window.band_snapshot().flash_changes == 1U && window.band_snapshot().drawn == grey,
            "half a second on, the band shows its rest colour");
    require(window.take_damage().empty(), "a flash's change damages nothing");
    const DamageRegion strips = window.take_band_presentation();
    require(damage_only_in_band(strips, Size{200.0, 100.0}, 2.0), "the change keeps the band strips for the host");
    require(window.take_band_presentation().empty(), "taking the strips clears them");

    // compose_band draws the strips over the frame, inside the clip.
    TestFrame frame(200U, 100U);
    window.compose_band(frame.target(), 1.0, DevicePixelRect{0, 0, 200, 100});
    require(frame.shows(0U, 0U, grey) && frame.shows(199U, 99U, grey), "the corners show the band");
    require(frame.shows(1U, 50U, grey) && frame.clear(2U, 50U), "the left strip is two pixels wide");
    require(frame.shows(100U, 1U, grey) && frame.clear(100U, 2U), "the top strip is two pixels high");
    require(frame.clear(100U, 50U), "the content is left alone");
    const std::size_t made = raster.made;
    require(made == 4U, "the four strips are rendered once");
    TestFrame clipped(200U, 100U);
    window.compose_band(clipped.target(), 1.0, DevicePixelRect{100, 0, 200, 100});
    require(clipped.clear(0U, 0U) && clipped.shows(150U, 0U, grey), "the band is composed inside the clip only");
    require(raster.made == made, "an unchanged band renders no strip again");
    TestFrame doubled(400U, 200U);
    window.compose_band(doubled.target(), 2.0, DevicePixelRect{0, 0, 400, 200});
    require(doubled.shows(3U, 100U, grey) && doubled.clear(4U, 100U), "at twice the scale the strip is four pixels");

    // The band over a frame that is not clear: source over, opaque.
    TestFrame covered(200U, 100U);
    std::fill(covered.pixels.begin(), covered.pixels.end(), std::byte{0xFF});
    window.compose_band(covered.target(), 1.0, DevicePixelRect{0, 0, 200, 100});
    require(covered.shows(0U, 0U, grey) && covered.shows(100U, 50U, Color::rgba(255, 255, 255, 255)),
            "the opaque band covers the frame in its strips only");

    // Out of force again: the strips are painted once, with the band.
    window.set_band_presented(false);
    require(!window.band_presented(), "the band is painted again");
    require(damage_only_in_band(window.take_damage(), Size{200.0, 100.0}, 2.0),
            "leaving damages the band strips only");
    ShapePainter with{};
    const stxlib::Optional<PaintReceipt> painted = window.paint(with, Rect{0.0, 0.0, 200.0, 100.0});
    if (painted.present()) static_cast<void>(window.notify_presented(*painted.value()));
    require(painted_colour(with, window.band_snapshot().drawn), "the paint draws the band again");
    time.time += std::chrono::milliseconds(600);
    static_cast<void>(window.poll_frame_schedule(time.time));
    require(damage_only_in_band(window.take_damage(), Size{200.0, 100.0}, 2.0),
            "painted, a flash's change damages the strips");
    require(window.take_band_presentation().empty(), "painted, nothing is kept for the host");
    window.set_framebuffer_painter(nullptr);
    window.motion_clock().set_time_source(nullptr);
}

// compose_band_region (Windows start-up: the host presents its interior
// from the raster and only the band's strips through a strip-sized
// scratch): composed onto a copy of any rectangle of a frame, the band
// gives exactly the pixels compose_band gives in that rectangle of the
// whole frame. Hunts the class of offset errors between a region's own
// rows and columns and the frame's (a strip placed by the region's origin
// instead of the frame's, a row stride taken from the frame), over
// rectangles inside, across and outside the strips, at two scales.
void test_band_composed_in_regions() {
    FillRaster raster{};
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("region.root"));
    Window window(root, Size{200.0, 100.0});
    window.declare_band(WindowBandOptions{3.0, WindowBandFullScreen::stays});
    WindowBandAppearance lit{};
    lit.state = WindowBandState::lit;
    lit.lit_colour.set(Color::rgba(0, 90, 200));
    lit.rest_colour.set(Color::rgba(90, 90, 90));
    window.set_band_appearance(lit);
    window.perform_layout();
    paint_all(window);
    window.set_band_presented(true);
    window.set_framebuffer_painter(&raster);
    require(window.band_presented(), "the band is composed at present time");
    static_cast<void>(window.take_damage());
    const std::array<double, 2> scales{1.0, 2.0};
    for (const double scale : scales) {
        const std::uint32_t width = static_cast<std::uint32_t>(200.0 * scale);
        const std::uint32_t height = static_cast<std::uint32_t>(100.0 * scale);
        // A frame whose every byte differs from its neighbours', so a pixel
        // read or written one place off shows.
        TestFrame base(width, height);
        for (std::size_t index = 0U; index < base.pixels.size(); ++index) {
            base.pixels[index] = std::byte{static_cast<std::uint8_t>((index * 7U + index / 4U) & 0xFFU)};
        }
        TestFrame whole = base;
        window.compose_band(whole.target(), scale, DevicePixelRect{0, 0, static_cast<std::int32_t>(width),
                                                                   static_cast<std::int32_t>(height)});
        const std::int32_t w = static_cast<std::int32_t>(width);
        const std::int32_t h = static_cast<std::int32_t>(height);
        const std::array<DevicePixelRect, 9> placements{
            DevicePixelRect{0, 0, w, h},
            DevicePixelRect{0, 0, w, 2},
            DevicePixelRect{0, h - 5, w, h},
            DevicePixelRect{1, 1, 9, h - 1},
            DevicePixelRect{w - 7, 3, w, h - 3},
            DevicePixelRect{w / 2, 0, w / 2 + 11, 13},
            DevicePixelRect{w - 13, h - 17, w, h},
            DevicePixelRect{20, 20, 40, 40},
            DevicePixelRect{0, h / 2, 1, h / 2 + 1},
        };
        for (const DevicePixelRect& placed : placements) {
            const std::uint32_t columns = static_cast<std::uint32_t>(placed.right - placed.left);
            const std::uint32_t rows = static_cast<std::uint32_t>(placed.bottom - placed.top);
            TestFrame region(columns, rows);
            for (std::uint32_t row = 0U; row < rows; ++row) {
                const std::size_t from = (static_cast<std::size_t>(placed.top) + row) * width * 4U +
                                         static_cast<std::size_t>(placed.left) * 4U;
                std::copy(base.pixels.begin() + static_cast<std::ptrdiff_t>(from),
                          base.pixels.begin() + static_cast<std::ptrdiff_t>(from + columns * 4U),
                          region.pixels.begin() + static_cast<std::ptrdiff_t>(row * columns * 4U));
            }
            window.compose_band_region(region.target(), placed, width, height, scale);
            std::size_t differing = 0U;
            for (std::uint32_t row = 0U; row < rows; ++row) {
                for (std::uint32_t column = 0U; column < columns * 4U; ++column) {
                    const std::size_t expected = (static_cast<std::size_t>(placed.top) + row) * width * 4U +
                                                 static_cast<std::size_t>(placed.left) * 4U + column;
                    if (region.pixels[row * columns * 4U + column] != whole.pixels[expected]) ++differing;
                }
            }
            require(differing == 0U, "a region composes the band exactly as the whole frame does there");
        }
        // A region smaller than its placement is refused, changing nothing.
        TestFrame small(4U, 4U);
        const std::vector<std::byte> before = small.pixels;
        window.compose_band_region(small.target(), DevicePixelRect{0, 0, 8, 8}, width, height, scale);
        require(small.pixels == before, "a region smaller than its placement is left alone");
    }
    window.set_framebuffer_painter(nullptr);
}

void test_device_pixel_snapping() {
    require(near(snapped_band_width(1.0, 1.0), 1.0), "1 at scale 1 is one pixel");
    require(near(snapped_band_width(1.0, 1.25), 0.8), "1 at 1.25 rounds to one device pixel");
    require(near(snapped_band_width(1.0, 1.5), 2.0 / 1.5), "1 at 1.5 rounds to two device pixels");
    require(near(snapped_band_width(0.1, 1.0), 1.0), "a thin band is at least one device pixel");
    require(near(snapped_band_width(3.0, 2.0), 3.0), "3 at scale 2 is six device pixels");
    require(snapped_band_width(0.0, 1.0) == 0.0, "no width snaps to none");
    require(snapped_band_width(1.0, 0.0) == 0.0, "no scale snaps to none");

    std::shared_ptr<Panel> root = make_control<Panel>(StableId("dpi.root"));
    Window window(root, Size{200.0, 100.0});
    window.declare_band(WindowBandOptions{1.0, WindowBandFullScreen::stays});
    window.set_scale(1.5);
    window.perform_layout();
    const double width = 2.0 / 1.5;
    require(near(window.band_snapshot().width, width), "the band snaps at the new scale");
    require(near((*root).committed_arranged_bounds(), Rect{width, width, 200.0 - 2.0 * width, 100.0 - 2.0 * width}),
            "the root lands on the device grid inside the snapped band");
    window.set_scale(1.25);
    window.perform_layout();
    require(near(window.band_snapshot().width, 0.8), "and again at 1.25");
}

void test_drawn_above_every_plane() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("paint.root"));
    Window window(root, Size{120.0, 80.0});
    std::shared_ptr<Button> cover = make_control<Button>(StableId("paint.cover"));
    (*cover).set_requested_bounds({0.0, 0.0, 120.0, 80.0});
    OverlayToken token = window.open_overlay(root, cover, OverlayOptions{});
    const Color band_colour = Color::rgba(1, 2, 3);
    window.declare_band(WindowBandOptions{3.0, WindowBandFullScreen::stays});
    WindowBandAppearance lit{};
    lit.state = WindowBandState::lit;
    lit.lit_colour.set(band_colour);
    window.set_band_appearance(lit);
    ShapePainter painter{};
    const stxlib::Optional<PaintReceipt> receipt = window.paint(painter, Rect{0.0, 0.0, 120.0, 80.0});
    require(receipt.present(), "the window paints");
    static_cast<void>(window.notify_presented(*receipt.value()));
    std::size_t first_band = painter.shapes.size();
    std::size_t last_other = 0U;
    std::size_t band_fills = 0U;
    for (std::size_t index = 0U; index < painter.shapes.size(); ++index) {
        const PaintedShape& shape = painter.shapes[index];
        if (shape.colour == band_colour) {
            if (first_band == painter.shapes.size()) first_band = index;
            ++band_fills;
        } else {
            last_other = index;
        }
    }
    require(band_fills == 4U, "the band draws its four strips");
    // Nothing else is drawn once the band starts.
    const bool only_band = band_fills == painter.shapes.size();
    const bool others_first = last_other < first_band || only_band;
    require(first_band < painter.shapes.size() && others_first,
            "the band is drawn after everything else, overlays included");

    // At rest with no rest colour the band draws nothing: the window's base
    // shows in the reserved space.
    WindowBandAppearance rest{};
    window.set_band_appearance(rest);
    ShapePainter resting{};
    static_cast<void>(window.paint(resting, Rect{0.0, 0.0, 120.0, 80.0}));
    for (const PaintedShape& shape : resting.shapes) {
        require(!(shape.colour == band_colour), "a resting band with no rest colour draws nothing");
    }
    token.disconnect();
}

void test_theme_band() {
    std::vector<ThemeDiagnostic> diagnostics{};
    const std::shared_ptr<const Theme> theme =
        theme_of("window { band-width: 3px; band-color: #102030; band-lit-color: #405060; band-effect: flash }\n"
                 "#pad { band-width: 2px }\n",
                 diagnostics);
    bool warned = false;
    for (const ThemeDiagnostic& diagnostic : diagnostics) {
        if (diagnostic.code == DiagnosticCode::band_not_on_window) warned = true;
    }
    require(warned, "a band property off a window rule warns (band_not_on_window)");

    std::shared_ptr<Panel> root = make_control<Panel>(StableId("theme.root"));
    Window window(root, Size{200.0, 100.0});
    window.set_theme(theme);
    window.declare_band(WindowBandOptions{});
    require(near(window.band_snapshot().width, 3.0), "the theme's band-width when the window asks for none");
    require(window.band_snapshot().drawn == Color::rgba(0x10, 0x20, 0x30), "at rest, the theme's band-color");
    WindowBandAppearance lit{};
    lit.state = WindowBandState::lit;
    window.set_band_appearance(lit);
    require(window.band_snapshot().flashing, "band-effect: flash makes a lit band flash");
    require(window.band_snapshot().drawn == Color::rgba(0x40, 0x50, 0x60), "lit, the theme's band-lit-color");

    // The window's own width wins over the theme's.
    window.declare_band(WindowBandOptions{5.0, WindowBandFullScreen::stays});
    require(near(window.band_snapshot().width, 5.0), "the window's width wins");

    // High contrast: the palette's focus colour, solid, no flash.
    PresentationSettings settings = window.presentation_settings();
    settings.high_contrast = true;
    window.set_presentation_settings(settings);
    // Presentation is decided at the settle, never at the write.
    window.perform_layout();
    ControlVisualContext context{};
    context.high_contrast = true;
    const ControlVisualRecipe& contrast = window.theme().resolve(ControlVisualRole::window, context);
    require(!window.band_snapshot().flashing, "high contrast stills the band");
    require(window.band_snapshot().drawn == contrast.focus_ring, "high contrast draws the palette's focus colour");
    require(window.band_snapshot().width >= contrast.focus_width, "at least the palette's focus width");
}

void test_full_screen() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("full.root"));
    Window window(root, Size{200.0, 100.0});
    window.declare_band(WindowBandOptions{2.0, WindowBandFullScreen::hides});
    window.perform_layout();
    window.report_native_window_state(NativeWindowState::full_screen);
    window.perform_layout();
    require(window.band_snapshot().declared && !window.band_snapshot().reserved, "hides: no reservation in full screen");
    require((*root).committed_arranged_bounds() == Rect{0.0, 0.0, 200.0, 100.0}, "the root fills the screen");
    window.report_native_window_state(NativeWindowState::normal);
    window.perform_layout();
    require((*root).committed_arranged_bounds() == Rect{2.0, 2.0, 196.0, 96.0}, "the band returns after");

    window.declare_band(WindowBandOptions{2.0, WindowBandFullScreen::stays});
    window.report_native_window_state(NativeWindowState::full_screen);
    window.perform_layout();
    require(window.band_snapshot().reserved, "stays: the band keeps its reservation in full screen");
}

// The reports a host makes right after attaching may ride with the attach
// (Windows start-up: one write and one settle in the model). Hunts the
// class of a riding report treated unlike its own event: each reaches the
// window as its event would (the compositor state, the input settings, a
// full-screen state the band follows), a later report is judged against
// the riding one, and each invalid kind refuses the whole attach, leaving
// the session unattached and the window untouched.
void test_attach_carries_reports() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("attach.root"));
    Window window(root, Size{200.0, 100.0});
    window.declare_band(WindowBandOptions{2.0, WindowBandFullScreen::hides});
    window.perform_layout();
    host::HeadlessHost host(window);
    HostAttachEvent attach{{200.0, 100.0}, 1.0};
    CompositorState compositor{};
    compositor.generation = CompositorGeneration{1U};
    attach.compositor.set(compositor);
    attach.input_settings.set(HostInputSettingsEvent{650U, SettingOrigin::host});
    attach.window_state.set(NativeWindowState::full_screen);
    require(host.dispatch(attach, 1U).accepted(), "an attach with its reports is accepted");
    window.perform_layout();
    require(host.session().snapshot().phase == HostLifecyclePhase::attached, "the session is attached");
    require(window.compositor_state().generation == CompositorGeneration{1U},
            "the riding compositor state reaches the window");
    require(window.presentation_settings().double_click_milliseconds == 650U &&
                window.presentation_settings().double_click_origin == SettingOrigin::host,
            "the riding input settings reach the window");
    require(window.band_snapshot().declared && !window.band_snapshot().reserved,
            "the riding full-screen state reaches the band");
    require(host.dispatch(HostCompositorEvent{compositor}, 2U).error == HostDispatchError::invalid_payload,
            "a later compositor report must be later than the riding one");

    // Each invalid riding report refuses the whole attach.
    for (std::size_t invalid = 0U; invalid < 3U; ++invalid) {
        std::shared_ptr<Panel> refused_root = make_control<Panel>(StableId("attach.refused"));
        Window refused(refused_root, Size{200.0, 100.0});
        host::HeadlessHost refusing(refused);
        HostAttachEvent bad{{200.0, 100.0}, 1.0};
        if (invalid == 0U) bad.compositor.set(CompositorState{});
        if (invalid == 1U) bad.input_settings.set(HostInputSettingsEvent{0U, SettingOrigin::host});
        if (invalid == 2U) bad.window_state.set(static_cast<NativeWindowState>(9U));
        require(refusing.dispatch(bad, 1U).error == HostDispatchError::invalid_payload,
                "an invalid riding report refuses the attach");
        require(refusing.session().snapshot().phase == HostLifecyclePhase::constructed,
                "a refused attach leaves the session unattached");
        require(refused.presentation_settings().double_click_milliseconds == default_double_click_milliseconds,
                "a refused attach leaves the window untouched");
        require(refusing.dispatch(HostAttachEvent{{200.0, 100.0}, 1.0}, 2U).accepted(),
                "a plain attach is accepted after");
    }
}

void test_host_corners() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("corner.root"));
    Window window(root, Size{120.0, 90.0});
    window.set_corner_preference(WindowCornerPreference::round);
    require(window.band_snapshot().corners.shape == WindowCornerShape::unknown,
            "with no host, the corners are unknown and the band draws square");

    host::HeadlessHost host(window);
    require(host.dispatch(HostAttachEvent{{120.0, 90.0}, 1.0}, 1).accepted(), "attach refused");
    host::HeadlessHostServices& services = host.headless_services();
    require(services.native_corner_preference() == WindowCornerPreference::round,
            "attaching sends the window's preference to the host");
    WindowCornerReport rounded{};
    rounded.shape = WindowCornerShape::rounded;
    rounded.radius = 8.0;
    rounded.complied = true;
    services.set_corner_report(WindowCornerPreference::system, rounded);
    window.set_corner_preference(WindowCornerPreference::system);
    require(window.band_snapshot().corners == rounded, "the band follows the host's reported corners");

    const Color band_colour = Color::rgba(4, 5, 6);
    window.declare_band(WindowBandOptions{2.0, WindowBandFullScreen::stays});
    WindowBandAppearance lit{};
    lit.state = WindowBandState::lit;
    lit.lit_colour.set(band_colour);
    window.set_band_appearance(lit);
    ShapePainter painter{};
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, 120.0, 90.0}));
    bool stroked = false;
    for (const PaintedShape& shape : painter.shapes) {
        if (shape.colour == band_colour && shape.rounded_stroke && near(shape.width, 2.0) && near(shape.radius, 7.0)) {
            stroked = true;
        }
    }
    require(stroked, "a rounded band is one stroke along the window's outline");

    // The opt-out: square corners where the host complies.
    WindowCornerReport square{};
    square.shape = WindowCornerShape::square;
    square.complied = true;
    services.set_corner_report(WindowCornerPreference::square, square);
    window.set_corner_preference(WindowCornerPreference::square);
    require(window.band_snapshot().corners == square, "square corners on request");
    require(window.corner_preference() == WindowCornerPreference::square, "the preference is kept");
}

// The host's window-state report: full screen reaches the band, and the
// corners are asked for again, so a host that squares a maximized or
// snapped window's corners squares the band's with them.
void test_window_state_reports() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("state.root"));
    Window window(root, Size{120.0, 90.0});
    window.declare_band(WindowBandOptions{2.0, WindowBandFullScreen::hides});
    host::HeadlessHost host(window);
    require(host.dispatch(HostAttachEvent{{120.0, 90.0}, 1.0}, 1).accepted(), "attach refused");
    require(host::headless_capabilities().supports(HostCapability::window_state_reports),
            "the reference host reports window state");
    host::HeadlessHostServices& services = host.headless_services();
    WindowCornerReport rounded{};
    rounded.shape = WindowCornerShape::rounded;
    rounded.radius = 8.0;
    rounded.complied = true;
    services.set_corner_report(WindowCornerPreference::system, rounded);
    require(host.dispatch(HostWindowStateEvent{NativeWindowState::normal}, 2).accepted(), "a window state report is accepted");
    require(window.band_snapshot().corners == rounded, "the report asks the host for the corners again");
    window.perform_layout();
    require((*root).committed_arranged_bounds() == Rect{2.0, 2.0, 116.0, 86.0}, "the band is reserved");

    // Maximized: the simulated platform squares the corners.
    WindowCornerReport squared{};
    squared.shape = WindowCornerShape::square;
    squared.complied = true;
    services.set_corner_report(WindowCornerPreference::system, squared);
    require(host.dispatch(HostWindowStateEvent{NativeWindowState::normal}, 3).accepted(), "a second report is accepted");
    require(window.band_snapshot().corners == squared, "a squared window squares the band's corners");
    require(window.band_snapshot().reserved, "not full screen: the band stays");

    // Full screen: a band that hides gives up its reservation.
    require(host.dispatch(HostWindowStateEvent{NativeWindowState::full_screen}, 4).accepted(), "a full-screen report is accepted");
    window.perform_layout();
    require(!window.band_snapshot().reserved, "full screen hides the band");
    require((*root).committed_arranged_bounds() == Rect{0.0, 0.0, 120.0, 90.0}, "the root fills the screen");

    // Restored.
    services.set_corner_report(WindowCornerPreference::system, rounded);
    require(host.dispatch(HostWindowStateEvent{NativeWindowState::normal}, 5).accepted(), "a restore report is accepted");
    window.perform_layout();
    require(window.band_snapshot().reserved && window.band_snapshot().corners == rounded,
            "restored: the band and its rounded corners return");
    require((*root).committed_arranged_bounds() == Rect{2.0, 2.0, 116.0, 86.0}, "the root is inset again");
    require(host_event_name(HostEventPayload{HostWindowStateEvent{}}) == std::string("window_state"),
            "the event is named window_state");
    require(window.content_rect() == Rect{2.0, 2.0, 116.0, 86.0},
            "the content rectangle, which accessibility roots cover, leaves the band out");
}

// Per-edge reservations: each edge keeps its own snapped width, the
// content and the root follow it, an edge of 0 reserves nothing, and only
// declaring or undeclaring lays out; appearance changes never do.
void test_per_edge_reservation() {
    std::shared_ptr<SlotProbe> root = make_control<SlotProbe>(StableId("edge.root"));
    std::shared_ptr<Button> child = make_control<Button>(StableId("edge.child"));
    (*child).set_requested_bounds({0.0, 0.0, 20.0, 20.0});
    (*root).add_child(child);
    Window window(root, Size{200.0, 100.0});
    WindowBandOptions options{};
    options.edges.set(WindowBandEdges{0.0, 6.0, 3.0, 2.0});
    window.declare_band(options);
    window.perform_layout();
    const WindowBandSnapshot declared = window.band_snapshot();
    require(declared.reserved && declared.edges == Insets{0.0, 6.0, 3.0, 2.0}, "each edge reserves its own width");
    require(near(declared.width, 6.0), "the snapshot's width is the widest edge");
    require(window.content_rect() == Rect{0.0, 6.0, 197.0, 92.0}, "the content leaves each edge's width out");
    require((*root).committed_arranged_bounds() == Rect{0.0, 6.0, 197.0, 92.0}, "the root is arranged inside");
    require((*root).handed == Size{197.0, 92.0}, "the root is measured against the client less the edges");
    paint_all(window);

    // Toggling the appearance, through every state and a texture, keeps
    // the reservation: no measure, no arrange, no move.
    const std::uint64_t arranges = window.metrics_snapshot().arrange_passes;
    const std::uint64_t measures = window.metrics_snapshot().measure_passes;
    WindowBandAppearance appearance{};
    appearance.lit_colour.set(Color::rgba(0, 120, 60));
    const WindowBandState states[] = {WindowBandState::lit, WindowBandState::flashing, WindowBandState::cycling,
                                      WindowBandState::rest, WindowBandState::lit};
    for (const WindowBandState state : states) {
        appearance.state = state;
        window.set_band_appearance(appearance);
        window.perform_layout();
    }
    WindowBandTexture texture{};
    texture.procedural.pattern = ProceduralPattern::pinstripe;
    appearance.texture.set(texture);
    window.set_band_appearance(appearance);
    window.perform_layout();
    appearance.texture.reset();
    window.set_band_appearance(appearance);
    window.perform_layout();
    require(window.metrics_snapshot().arrange_passes == arranges && window.metrics_snapshot().measure_passes == measures,
            "appearance toggles lay nothing out");
    require(window.band_snapshot().edges == Insets{0.0, 6.0, 3.0, 2.0}, "the reservation is fixed across toggles");
    require((*root).committed_arranged_bounds() == Rect{0.0, 6.0, 197.0, 92.0}, "no content moves");

    // Re-declaring the same options changes nothing; undeclaring lays out.
    window.declare_band(options);
    window.perform_layout();
    require(window.metrics_snapshot().arrange_passes == arranges, "the same declaration lays nothing out");
    window.undeclare_band();
    window.perform_layout();
    require(window.metrics_snapshot().arrange_passes > arranges, "undeclaring lays the window out");
    require((*root).committed_arranged_bounds() == Rect{0.0, 0.0, 200.0, 100.0}, "and the root fills the client");

    // A per-edge band hits nothing on its reserved edges only.
    window.declare_band(options);
    window.perform_layout();
    require(window.hit_test(Point{100.0, 3.0}) == nullptr, "the top edge hits nothing");
    require(window.hit_test(Point{198.5, 50.0}) == nullptr, "the right edge hits nothing");
    require(window.hit_test(Point{100.0, 99.0}) == nullptr, "the bottom edge hits nothing");
    require(window.hit_test(Point{0.5, 10.0}) == child, "the left edge, of width 0, is content");

    // Refusals leave the declaration as it was.
    const double nan = std::numeric_limits<double>::quiet_NaN();
    WindowBandOptions bad = options;
    bad.edges.set(WindowBandEdges{0.0, -1.0, 0.0, 0.0});
    require(refused(window, bad), "a negative edge is refused");
    bad.edges.set(WindowBandEdges{nan, 1.0, 0.0, 0.0});
    require(refused(window, bad), "a NaN edge is refused");
    bad.edges.set(WindowBandEdges{0.0, 0.0, 33.0, 0.0});
    require(refused(window, bad), "an edge past 32 is refused");

    // Full screen: hides gives up every edge, stays keeps them.
    WindowBandOptions hiding = options;
    hiding.full_screen = WindowBandFullScreen::hides;
    window.declare_band(hiding);
    window.report_native_window_state(NativeWindowState::full_screen);
    window.perform_layout();
    require(!window.band_snapshot().reserved && window.content_rect() == Rect{0.0, 0.0, 200.0, 100.0},
            "hides: no edge is reserved in full screen");
    window.declare_band(options);
    window.perform_layout();
    require(window.band_snapshot().edges == Insets{0.0, 6.0, 3.0, 2.0}, "stays: every edge is kept in full screen");
    require(window.shaping_report().full_screen, "the shaping report says full screen");
}

// Each edge snaps to whole device pixels on its own.
void test_per_edge_snapping() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("edge.dpi.root"));
    Window window(root, Size{200.0, 100.0});
    WindowBandOptions options{};
    options.edges.set(WindowBandEdges{1.0, 0.0, 2.0, 0.3});
    window.declare_band(options);
    window.set_scale(1.25);
    window.perform_layout();
    // At 1.25: 1 is one device pixel (0.8), 2 is 2.5 pixels, rounded to
    // three (2.4), and 0.3 is at least one pixel (0.8).
    const Insets at_125 = window.band_snapshot().edges;
    require(near(at_125.left, 0.8) && at_125.top == 0.0 && near(at_125.right, 2.4) && near(at_125.bottom, 0.8),
            "each edge snaps at 1.25");
    window.set_scale(1.5);
    window.perform_layout();
    // At 1.5: 1.5 pixels rounds to two (4/3), 3 pixels (2), 0.45 to one.
    const Insets at_15 = window.band_snapshot().edges;
    require(near(at_15.left, 2.0 / 1.5) && at_15.top == 0.0 && near(at_15.right, 2.0) && near(at_15.bottom, 1.0 / 1.5),
            "each edge snaps at 1.5");
    const Rect arranged = (*root).committed_arranged_bounds();
    require(near(arranged, Rect{2.0 / 1.5, 0.0, 200.0 - 2.0 / 1.5 - 2.0, 100.0 - 1.0 / 1.5}),
            "the root lands on the device grid inside the snapped edges");
}

// The engine limiter: a saturated red never flashes, a cycle blends at
// most once a second, and reduced motion stills a cycle lit.
void test_limiter_and_cycling() {
    ManualTime time{};
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("cycle.root"));
    Window window(root, Size{200.0, 100.0});
    window.motion_clock().set_time_source(&time);
    window.declare_band(WindowBandOptions{2.0, WindowBandFullScreen::stays});
    window.perform_layout();
    paint_all(window);

    WindowBandAppearance red{};
    red.state = WindowBandState::flashing;
    red.lit_colour.set(Color::rgba(220, 10, 10));
    red.rest_colour.set(Color::rgba(90, 90, 90));
    window.set_band_appearance(red);
    require(!window.band_snapshot().flashing && window.band_snapshot().drawn == Color::rgba(220, 10, 10),
            "a saturated red never flashes: it holds lit");

    const Color lit = Color::rgba(0, 90, 200);
    const Color rest = Color::rgba(200, 200, 200);
    WindowBandAppearance cycling{};
    cycling.state = WindowBandState::cycling;
    cycling.lit_colour.set(lit);
    cycling.rest_colour.set(rest);
    cycling.frequency = 4.0;
    window.set_band_appearance(cycling);
    const WindowBandSnapshot started = window.band_snapshot();
    require(started.cycling && !started.flashing, "a cycle runs");
    require(near(started.frequency, maximum_band_frequency), "the limiter lowers the frequency to one a second");
    require(started.drawn == lit, "a cycle starts lit");
    static_cast<void>(window.take_damage());
    for (int frame = 0; frame < 15; ++frame) {
        time.time += std::chrono::milliseconds(34);
        static_cast<void>(window.poll_frame_schedule(time.time));
    }
    const WindowBandSnapshot halfway = window.band_snapshot();
    require(halfway.cycle_frames > 0U, "cycle frames are drawn");
    require(!(halfway.drawn == lit), "half a second on, the cycle has moved off its lit colour");
    require(damage_only_in_band(window.take_damage(), Size{200.0, 100.0}, 2.0), "a cycle damages the strips only");

    PresentationSettings settings = window.presentation_settings();
    settings.reduced_motion = true;
    window.set_presentation_settings(settings);
    window.perform_layout(); // presentation is decided at the settle
    require(!window.band_snapshot().cycling && window.band_snapshot().drawn == lit, "reduced motion stills it, lit");
    const std::uint64_t frames = window.band_snapshot().cycle_frames;
    time.time += std::chrono::milliseconds(1000);
    static_cast<void>(window.poll_frame_schedule(time.time));
    require(window.band_snapshot().cycle_frames == frames, "a stilled cycle draws no frames");
    settings.reduced_motion = false;
    window.set_presentation_settings(settings);
    window.perform_layout(); // presentation is decided at the settle
    require(window.band_snapshot().cycling, "the cycle runs again after");

    // A frequency of 0 holds the band lit.
    cycling.frequency = 0.0;
    window.set_band_appearance(cycling);
    require(!window.band_snapshot().cycling && window.band_snapshot().drawn == lit, "frequency 0 holds lit");

    WindowBandAppearance bad = cycling;
    bad.frequency = -1.0;
    bool thrown = false;
    try {
        window.set_band_appearance(bad);
    } catch (const std::invalid_argument&) {
        thrown = true;
    }
    require(thrown && window.band_snapshot().appearance == cycling, "a negative frequency is refused, nothing changed");
    window.motion_clock().set_time_source(nullptr);
}

// Colour roles and textures: a role lights the band in a theme colour
// when no lit colour is given; a texture draws beneath the colour, one
// surface per strip; the glint and a bad tile are refused.
void test_roles_and_texture() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("role.root"));
    Window window(root, Size{120.0, 80.0});
    window.declare_band(WindowBandOptions{3.0, WindowBandFullScreen::stays});
    const BasicControlStyle& style = window.theme().basic_style();
    WindowBandAppearance role{};
    role.state = WindowBandState::lit;
    role.lit_role = WindowBandColourRole::accent;
    window.set_band_appearance(role);
    require(window.band_snapshot().drawn == style.accent, "the accent role lights in the theme's accent");
    role.lit_role = WindowBandColourRole::text;
    window.set_band_appearance(role);
    require(window.band_snapshot().drawn == style.text, "the text role lights in the theme's text colour");
    role.lit_colour.set(Color::rgba(7, 8, 9));
    window.set_band_appearance(role);
    require(window.band_snapshot().drawn == Color::rgba(7, 8, 9), "a lit colour wins over the role");

    WindowBandTexture texture{};
    texture.source = WindowBandTextureSource::finish;
    texture.finish.kind = FinishKind::orange_peel;
    role.texture.set(texture);
    window.set_band_appearance(role);
    require(window.band_snapshot().textured, "the band reports its texture");
    ShapePainter painter{};
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, 120.0, 80.0}));
    std::size_t colour_fills = 0U;
    for (const PaintedShape& shape : painter.shapes) {
        if (shape.colour == Color::rgba(7, 8, 9)) ++colour_fills;
    }
    require(colour_fills == 4U, "the colour is drawn over each textured strip");

    WindowBandAppearance glint = role;
    WindowBandTexture glinting = texture;
    glinting.finish.kind = FinishKind::glint;
    glint.texture.set(glinting);
    require(!window_band_appearance_valid(glint), "the glint is refused over the band");
    WindowBandTexture tiled{};
    tiled.procedural.tile = 0.0;
    require(!window_band_texture_valid(tiled), "a texture with no tile is refused");
    WindowBandTexture faint{};
    faint.opacity = 1.5;
    require(!window_band_texture_valid(faint), "an opacity past 1 is refused");
    bool thrown = false;
    try {
        window.set_band_appearance(glint);
    } catch (const std::invalid_argument&) {
        thrown = true;
    }
    require(thrown && window.band_snapshot().appearance == role, "a refused texture changes nothing");

    // High contrast draws solid and untextured.
    PresentationSettings settings = window.presentation_settings();
    settings.high_contrast = true;
    window.set_presentation_settings(settings);
    window.perform_layout(); // presentation is decided at the settle
    require(!window.band_snapshot().textured, "high contrast draws no texture");
}

// What the attached host lets the band rely on.
void test_shaping_report() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("shape.root"));
    Window window(root, Size{120.0, 90.0});
    window.set_corner_preference(WindowCornerPreference::square);
    const WindowShapingReport alone = window.shaping_report();
    require(!alone.host_attached && !alone.corners_reported && !alone.state_reported && !alone.native_border,
            "with no host, nothing is reported");
    require(alone.preference == WindowCornerPreference::square, "the preference is in the report");

    host::HeadlessHost host(window);
    require(host.dispatch(HostAttachEvent{{120.0, 90.0}, 1.0}, 1).accepted(), "attach refused");
    WindowCornerReport square{};
    square.shape = WindowCornerShape::square;
    square.complied = true;
    host.headless_services().set_corner_report(WindowCornerPreference::square, square);
    window.set_corner_preference(WindowCornerPreference::system);
    window.set_corner_preference(WindowCornerPreference::square);
    const WindowShapingReport attached = window.shaping_report();
    require(attached.host_attached && attached.corners_reported && attached.state_reported,
            "the reference host reports corners and window state");
    require(attached.square_corners && attached.rounded_corners, "the reference host may report either shape");
    require(!attached.native_border, "no host draws the band natively yet");
    require(attached.corners == square && !attached.full_screen, "the corners now, and not full screen");
    require(host::headless_capabilities().window_corner_shapes == WindowCornerShapes{true, true},
            "the capabilities carry the shapes");
}

// The corner report names its source (MCP round 1, owner 2026-11-24): the
// band follows the report whole, a source change is a change, and the
// corners are read again when the safe area moves (a title bar or toolbar
// change can make them rounder).
void test_corner_sources() {
    require(std::string_view(window_corner_source_name(WindowCornerSource::unknown)) == "unknown" &&
                std::string_view(window_corner_source_name(WindowCornerSource::platform)) == "platform" &&
                std::string_view(window_corner_source_name(WindowCornerSource::layout_region)) == "layout_region" &&
                std::string_view(window_corner_source_name(WindowCornerSource::private_getter)) == "private_getter",
            "each corner source has its name");
    WindowCornerReport layout{};
    layout.shape = WindowCornerShape::rounded;
    layout.radius = 16.0;
    layout.complied = true;
    layout.source = WindowCornerSource::layout_region;
    WindowCornerReport getter = layout;
    getter.source = WindowCornerSource::private_getter;
    require(!(layout == getter), "reports from different sources differ");

    std::shared_ptr<Panel> root = make_control<Panel>(StableId("source.root"));
    Window window(root, Size{200.0, 120.0});
    host::HeadlessHost host(window);
    require(host.dispatch(HostAttachEvent{{200.0, 120.0}, 1.0}, 1).accepted(), "attach refused");
    host::HeadlessHostServices& services = host.headless_services();
    services.set_corner_report(WindowCornerPreference::system, layout);
    require(host.dispatch(HostWindowStateEvent{NativeWindowState::normal}, 2).accepted(), "a window state report is accepted");
    require(window.band_snapshot().corners == layout, "the band follows a layout-region report");
    WindowCornerReport toolbar = layout;
    toolbar.radius = 26.0;
    services.set_corner_report(WindowCornerPreference::system, toolbar);
    require(host.dispatch(HostSafeInsetsEvent{SafeInsets{0.0, 0.0, 0.0, 0.0}}, 3U).accepted(),
            "a safe-area report is accepted");
    require(window.band_snapshot().corners == toolbar, "a safe-area change reads the corners again");

    // The in-use sign's system border colour: kept, and given to the host
    // (the reference host draws no system border and says so).
    window.set_system_border_colour(stxlib::Optional<Color>::of(Color::rgba(38, 114, 185)));
    require(host.dispatch(HostWindowStateEvent{NativeWindowState::normal}, 4).accepted(), "the colour is given again on a state report");
    window.set_system_border_colour(stxlib::Optional<Color>{});
}

// The sign's band (owner, 2026-11-24): sweeping draws the rest colour with
// a glint running round; where motion is stilled it draws one stroke in a
// tint between rest and lit instead.
void test_sweeping_and_its_still_tint() {
    ManualTime time{};
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("sweep.root"));
    Window window(root, Size{200.0, 100.0});
    window.motion_clock().set_time_source(&time);
    window.declare_band(WindowBandOptions{5.0, WindowBandFullScreen::stays});
    window.perform_layout();
    paint_all(window);
    const Color rest = Color::rgba(0, 0, 200);
    const Color lit = Color::rgba(255, 255, 255);
    WindowBandAppearance sweeping{};
    sweeping.state = WindowBandState::sweeping;
    sweeping.rest_colour.set(rest);
    sweeping.lit_colour.set(lit);
    sweeping.frequency = 0.6;
    window.set_band_appearance(sweeping);
    require(window.band_snapshot().moving, "a sweep moves");
    paint_all(window);
    require(window.next_wake().present() && window.next_settling_wake().absent(),
            "a sweep wakes the window, but a caller waiting for it to settle does not wait on the sweep");
    ShapePainter moving{};
    static_cast<void>(window.paint(moving, Rect{0.0, 0.0, 200.0, 100.0}));
    std::size_t glints = 0U;
    bool rest_drawn = false;
    for (const PaintedShape& shape : moving.shapes) {
        if (!near(shape.width, 5.0)) continue;
        if (shape.rect.width == 0.0) ++glints;
        if (shape.rect.width != 0.0 && shape.colour == rest) rest_drawn = true;
    }
    require(rest_drawn && glints == 3U, "a moving sweep draws the rest colour and a three-layer glint");

    sweeping.frequency = 0.0;
    window.set_band_appearance(sweeping);
    require(!window.band_snapshot().moving, "a sweep below the slowest frequency stands still");
    ShapePainter still{};
    static_cast<void>(window.paint(still, Rect{0.0, 0.0, 200.0, 100.0}));
    std::size_t tinted = 0U;
    std::size_t trimmed = 0U;
    for (const PaintedShape& shape : still.shapes) {
        if (!near(shape.width, 5.0)) continue;
        if (shape.rect.width == 0.0) ++trimmed;
        const bool between = shape.colour.blue >= rest.blue && shape.colour.red > rest.red &&
                             shape.colour.red < lit.red;
        if (shape.rect.width != 0.0 && between) ++tinted;
    }
    require(trimmed == 0U && tinted != 0U, "a stilled sweep draws one tinted stroke and no glint");
    window.motion_clock().set_time_source(nullptr);
}

// The MCP in-use sign's wash (owner, 2026-11-24): while set, a frame draws
// the application's planes in one group carrying the wash; at 1, none.
void test_content_wash_group() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("wash.root"));
    std::shared_ptr<Button> button = make_control<Button>(StableId("wash.button"), "Washed");
    (*button).set_requested_bounds(Rect{10.0, 10.0, 80.0, 28.0});
    (*root).add_child(button);
    Window window(root, Size{200.0, 100.0});
    window.perform_layout();
    ShapePainter plain{};
    static_cast<void>(window.paint(plain, Rect{0.0, 0.0, 200.0, 100.0}));
    const std::size_t own = plain.effect_groups;
    window.set_content_wash(0.12);
    ShapePainter washed{};
    static_cast<void>(window.paint(washed, Rect{0.0, 0.0, 200.0, 100.0}));
    require(washed.effect_groups == own + 1U, "a washed frame draws its content in one wash group");
    window.set_content_wash(1.0);
    ShapePainter restored{};
    static_cast<void>(window.paint(restored, Rect{0.0, 0.0, 200.0, 100.0}));
    require(restored.effect_groups == own, "the wash ends with no group left");
}

void test_capability_names() {
    const std::string json = host::headless_capabilities().to_json();
    require(json.find("\"window_corners\"") != std::string::npos &&
                json.find("\"window_state_reports\"") != std::string::npos &&
                json.find("\"transient_surfaces\"") != std::string::npos,
            "the capability report names bits 32 to 35");
    require(json.find("\"window_corner_shapes\":{\"square\":true,\"rounded\":true}") != std::string::npos,
            "the capability report names the corner shapes");
}

} // namespace

int main() {
    try {
        test_layout_inset();
        test_band_hits_nothing();
        test_appearance_touches_paint_only();
        test_band_composed_at_present();
        test_band_composed_in_regions();
        test_device_pixel_snapping();
        test_drawn_above_every_plane();
        test_theme_band();
        test_full_screen();
        test_host_corners();
        test_attach_carries_reports();
        test_window_state_reports();
        test_per_edge_reservation();
        test_per_edge_snapping();
        test_limiter_and_cycling();
        test_roles_and_texture();
        test_shaping_report();
        test_capability_names();
        test_corner_sources();
        test_sweeping_and_its_still_tint();
        test_content_wash_group();
        std::cout << "gui_forms_window_band_tests: all tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "gui_forms_window_band_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
