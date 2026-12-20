#include "gui_forms/input_controls.hpp"
#include "gui_forms/window.hpp"
#include "headless_host.hpp"
#include "support/typography_painter.hpp"
#include "support/clip_tracking_painter.hpp"
#include "support/named_callbacks.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace gui_forms;
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

class Metrics final : public TextMetricsProvider {
public:
    ResolvedTextLayout resolve_text_layout_utf8(std::string_view text, FontSpec font) override {
        ++calls;
        bytes += text.size();
        ResolvedTextLayout result = estimate_text_layout_utf8(text, font);
        const TextStore store(text);
        result.logical_size = {static_cast<double>(store.grapheme_count().value()) * advance, line_height};
        result.ascent = ascent;
        result.descent = line_height - ascent;
        result.line_gap = 0.0;
        return result;
    }
    std::size_t calls{};
    std::size_t bytes{};
    double advance{10.0};
    double line_height{20.0};
    double ascent{15.0};
};

struct Fixture {
    std::shared_ptr<TextBox> field = make_control<TextBox>(StableId("multiline"));
    TextBox& editor{*field};
    Metrics metrics{};
    test_support::TypographyPainter painter{};
    // Window borrows metrics; declaration order destroys it before the provider.
    Window window{field, {110.0, 68.0}};
    // Reduced motion unless `smooth`: wheel and paging scrolls land at once,
    // so the tests read positions right after the input.
    Fixture() : Fixture(false) {}
    explicit Fixture(bool smooth) {
        editor.set_requested_bounds({0, 0, 110, 68});
        editor.multiline = true;
        // The box's own scrolling, as the cases were written for: the cases
        // that test ScrollableControl's turn auto_scroll on (it is on by
        // default since the scroll-bar ruling of 2026-12-14, and its bars
        // change the wrap width under the cases' small window).
        editor.auto_scroll = false;
        window.set_text_metrics_provider(&metrics);
        if (!smooth) {
            PresentationSettings settings = window.presentation_settings();
            settings.reduced_motion = true;
            window.set_presentation_settings(settings);
        }
        window.perform_layout();
        const bool focused = window.request_focus(field);
        require(focused, "focus");
    }
    void key(std::uint32_t key, Modifier modifier = Modifier::none) {
        const KeyEvent event{.action = KeyAction::down, .physical_key = key, .modifiers = modifier};
        const bool handled = window.dispatch_key(event);
        require(handled, "key must be handled");
    }
    void caret(std::size_t position) { editor.select(Utf8Offset(position), Utf8Offset(position)); }
    std::size_t caret() const {
        const TextSelection selected = editor.selection();
        const std::size_t position = selected.caret.value();
        return position;
    }
    // Dispatch one fully specified input before asserting its effect.
    void pointer(const PointerEvent& event) {
        const bool handled = window.dispatch_pointer(event);
        require(handled, "pointer event must be handled");
    }
    void paint() { editor.on_paint(painter, {0, 0, 110, 68}); }
};

class ScrollbarPainter final : public Painter {
public:
    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(const Rect bounds) override { clips.push_back(bounds); }
    // A scroll bar's track is a flat or gradient fill, as the theme draws it.
    void fill_rect(const Rect bounds, Color) override { fills.push_back(bounds); }
    void fill_linear_gradient_spread(const Rect bounds, Point, Point, std::span<const GradientStop>,
                                     GradientSpreadMode) override {
        fills.push_back(bounds);
    }
    // A padded gradient (GUI.Theme's channel) comes here.
    void fill_linear_gradient(const Rect bounds, Point, Point, std::span<const GradientStop>) override {
        fills.push_back(bounds);
    }
    // A part the engine bakes (a many-stop channel) comes as its raster, at
    // scale 1 one pixel per unit, grown by the raster's outsets on every
    // side; one shown at another size comes stretched over its destination.
    void draw_part_raster(const std::shared_ptr<const PartRaster>& raster, Point origin, double) override {
        if (!raster) return;
        rasters.push_back(Rect{origin.x, origin.y, static_cast<double>((*raster).extent().width),
                               static_cast<double>((*raster).extent().height)});
    }
    void draw_part_raster_scaled(const std::shared_ptr<const PartRaster>& raster, Rect destination,
                                 double) override {
        if (raster) rasters.push_back(destination);
    }
    // Whether a fill covers `bar` exactly, or a raster covers it grown by
    // one outset on every side.
    [[nodiscard]] bool painted(Rect bar) const {
        if (std::find(fills.begin(), fills.end(), bar) != fills.end()) return true;
        for (const Rect given : rasters) {
            const double outset = bar.x - given.x;
            const Rect grown{bar.x - outset, bar.y - outset, bar.width + 2.0 * outset, bar.height + 2.0 * outset};
            if (outset >= 0.0 && grown == given) return true;
        }
        return false;
    }
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_image(ImageId, Rect, double) override {}
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    std::vector<Rect> clips{};
    std::vector<Rect> fills{};
    std::vector<Rect> rasters{};
};

void exact_editing() {
    Fixture f{};
    const std::string source = "alpha\r\nbeta\rgamma\n";
    f.editor.text = source;
    const std::size_t visual_count_1 = f.editor.visual_line_count();
    require(f.editor.text.read() == source && visual_count_1 == 4, "preserve mixed line endings");
    f.editor.text = "a\xC2\x85" "b\xE2\x80\xA8" "c\xE2\x80\xA9";
    const std::size_t visual_count_2 = f.editor.visual_line_count();
    require(visual_count_2 == 4, "TextStore Unicode line separators");
    f.editor.text = source;
    f.editor.newline_sequence = "\r\n";
    f.caret(5);
    f.key(PhysicalKey::enter);
    require(f.editor.text.read() == "alpha\r\n\r\nbeta\rgamma\n" && f.caret() == 7, "configured Enter");
    f.key(PhysicalKey::z, Modifier::control);
    require(f.editor.text.read() == source && f.caret() == 5, "undo newline and selection");
    f.key(PhysicalKey::y, Modifier::control);
    require(f.caret() == 7, "redo newline");
    f.editor.accepts_tab = true;
    f.key(PhysicalKey::tab);
    require(f.editor.text.read().substr(7, 1) == "\t", "literal Tab");
    f.editor.read_only = true;
    const std::string before(f.editor.text.read());
    f.key(PhysicalKey::enter);
    f.key(PhysicalKey::tab);
    require(f.editor.text.read() == before, "read-only Enter/Tab");

    f.editor.read_only = false;
    f.editor.text = "\rX";
    f.caret(1);
    const bool inserted_newline = f.editor.replace_selection("\n");
    require(inserted_newline && f.caret() == 2, "CRLF merge caret remains valid");
    f.key(PhysicalKey::backspace);
    require(f.editor.text.read() == "X", "delete complete CRLF grapheme");
    f.editor.text = "a\n\xCC\x81";
    f.editor.select(Utf8Offset(1), Utf8Offset(2));
    const bool deleted_newline = f.editor.delete_selection();
    require(deleted_newline && f.caret() == 3, "deletion joining combining mark snaps caret");
}

void document_scrollbars() {
    Fixture f{};
    f.window.resize({360.0, 240.0});
    f.editor.auto_scroll = true;
    f.editor.text = "short";
    f.window.perform_layout();
    require(!f.editor.hscroll() && !f.editor.vscroll(), "fitting text has no bars");
    std::string source{};
    for (unsigned int row = 0; row < 80; ++row) {
        source.append(140, 'x');
        source.append("\n");
    }
    f.editor.text = source;
    f.editor.select(Utf8Offset(0), Utf8Offset(4));
    f.window.perform_layout();
    require(f.editor.hscroll() && f.editor.vscroll(), "text extent exposes both scrollbars");
    const TextSelection selection = f.editor.selection();
    const bool undo = f.editor.can_undo();
    const std::size_t measured = f.metrics.calls;
    const bool moved = f.editor.scroll_to({120.0, 300.0}, ScrollEventType::thumb_track, true);
    require(moved && f.editor.scroll_offset() == Point{120.0, 300.0} &&
            f.editor.scroll_offset() == f.editor.scroll_position(), "API scroll moves text immediately");
    f.window.perform_layout();
    f.paint();
    require(f.editor.scroll_offset() == Point{120.0, 300.0}, "paint does not undo explicit scrolling");
    require(f.metrics.calls == measured, "scrolling reuses retained text measurements");
    require(f.editor.text.read() == source && f.editor.selection() == selection &&
            f.editor.can_undo() == undo, "scroll preserves document selection and history");
    // The whole window, explicitly: a paint mark that changes nothing
    // collects no damage (E-3), so the pending damage's bounds would be
    // empty and nothing would replay.
    ScrollbarPainter painter{};
    f.editor.invalidate(Dirty::paint);
    static_cast<void>(f.window.take_damage());
    const Size client = f.window.client_size();
    const stxlib::Optional<PaintReceipt> receipt = f.window.paint(painter, Rect{0.0, 0.0, client.width, client.height});
    require(receipt.present(), "retained document paint completes");
    const Rect viewport = f.editor.viewport_rectangle();
    const Rect clip{6.0, 4.0, viewport.width - 10.0, viewport.height - 8.0};
    // Each bar takes the client beside the viewport, as thick as the theme
    // makes it.
    const Rect client_area = f.editor.client_rectangle();
    const Rect horizontal_bar{0.0, viewport.height, viewport.width, client_area.height - viewport.height};
    const Rect vertical_bar{viewport.width, 0.0, client_area.width - viewport.width, viewport.height};
    // The text is clipped to the viewport beside both bars: one clip of
    // that rectangle, or one per visible line (each line drawn as its own
    // piece, clipped to the line's band within the viewport), whose bands
    // lie inside it and tile it from top to bottom. The text column's clips
    // are those of its left edge and width; the bars' and the window's
    // differ in both.
    const double tolerance = 1.0e-9;
    double top = 0.0;
    double bottom = 0.0;
    bool any = false;
    bool inside = true;
    double covered = 0.0;
    for (const Rect given : painter.clips) {
        if (std::fabs(given.x - clip.x) > tolerance || std::fabs(given.width - clip.width) > tolerance) continue;
        inside = inside && given.y >= clip.y - tolerance && given.bottom() <= clip.bottom() + tolerance;
        top = any ? std::min(top, given.y) : given.y;
        bottom = any ? std::max(bottom, given.bottom()) : given.bottom();
        covered += given.height;
        any = true;
    }
    // The bands meet without gaps: their heights add up to the span they
    // cover (a band given twice, as one viewport clip and its lines, is
    // allowed: at least the span).
    const bool tiles = any && std::fabs(top - clip.y) <= tolerance &&
                       std::fabs(bottom - clip.bottom()) <= tolerance && covered + tolerance >= clip.height;
    if (!(inside && tiles)) {
        // The evidence for the next run: the clips the paint gave.
        std::cerr << "expected the text clipped to " << clip.x << ',' << clip.y << ' ' << clip.width << 'x'
                  << clip.height << "; clips:";
        for (const Rect given : painter.clips) {
            std::cerr << ' ' << given.x << ',' << given.y << ' ' << given.width << 'x' << given.height;
        }
        std::cerr << '\n';
    }
    require(inside && tiles, "text paint clips to the viewport beside both scrollbars");
    const bool both_bars = painter.painted(horizontal_bar) && painter.painted(vertical_bar);
    if (!both_bars) {
        // The evidence for the next run: the fills the paint gave.
        std::cerr << "expected bars " << horizontal_bar.x << ',' << horizontal_bar.y << ' ' << horizontal_bar.width
                  << 'x' << horizontal_bar.height << " and " << vertical_bar.x << ',' << vertical_bar.y << ' '
                  << vertical_bar.width << 'x' << vertical_bar.height << "; fills:";
        for (const Rect given : painter.fills) {
            std::cerr << ' ' << given.x << ',' << given.y << ' ' << given.width << 'x' << given.height;
        }
        std::cerr << "; rasters:";
        for (const Rect given : painter.rasters) {
            std::cerr << ' ' << given.x << ',' << given.y << ' ' << given.width << 'x' << given.height;
        }
        std::cerr << '\n';
    }
    require(both_bars, "retained overlay paints both document scrollbars");

    f.editor.word_wrap = true;
    f.window.perform_layout();
    const std::size_t wrapped = f.editor.visual_line_count();
    require(f.editor.vscroll() && !f.editor.hscroll() && f.editor.scroll_offset().x == 0.0,
            "wrap removes horizontal overflow");
    require(wrapped == 401, "wrap uses width remaining beside the vertical scrollbar");
    f.editor.word_wrap = false;
    f.window.perform_layout();
    require(f.editor.hscroll(), "unwrapping restores horizontal bar");
    f.window.resize({2400.0, 2400.0});
    f.window.perform_layout();
    require(!f.editor.vscroll() && !f.editor.hscroll() && f.editor.scroll_offset() == Point{},
            "resize clamps both offsets when content fits");
    f.window.resize({360.0, 240.0});
    f.window.perform_layout();
    require(f.editor.vscroll() && f.editor.hscroll(), "shrinking restores overflow");
    f.editor.text = "short again";
    f.window.perform_layout();
    require(!f.editor.vscroll() && !f.editor.hscroll() && f.editor.scroll_offset() == Point{},
            "short replacement clears text scroll ranges");
}

void document_scrollbar_input() {
    Fixture f{};
    f.window.resize({360.0, 240.0});
    f.editor.auto_scroll = true;
    std::string source{};
    for (unsigned int row = 0; row < 80; ++row) source.append("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ\n");
    f.editor.text = source;
    f.caret(0);
    f.window.perform_layout();
    f.paint();
    const TextSelection selection = f.editor.selection();
    const Rect viewport = f.editor.viewport_rectangle();
    const double bar_x = viewport.right() + 8.0;
    const double bar_y = viewport.bottom() + 8.0;
    f.pointer({.action = PointerAction::down, .button = PointerButton::primary, .position = {bar_x, 24.0}});
    require(f.editor.has_pointer_capture(), "vertical thumb captures pointer");
    f.pointer({.action = PointerAction::move, .position = {bar_x, 124.0}});
    f.pointer({.action = PointerAction::up, .button = PointerButton::primary, .position = {bar_x, 124.0}});
    require(!f.editor.has_pointer_capture() && f.editor.scroll_offset().y > 0.0,
            "vertical thumb drag changes document position and releases capture");
    f.pointer({.action = PointerAction::down, .button = PointerButton::primary, .position = {24.0, bar_y}});
    f.pointer({.action = PointerAction::move, .position = {124.0, bar_y}});
    f.pointer({.action = PointerAction::up, .button = PointerButton::primary, .position = {124.0, bar_y}});
    require(f.editor.scroll_offset().x > 0.0 && f.editor.selection() == selection,
            "horizontal thumb moves text without selecting it");
    static_cast<void>(f.editor.scroll_to({}));
    f.pointer({.action = PointerAction::wheel, .position = {20.0, 20.0}, .wheel_delta = {0.0, -1.0}});
    require(f.editor.scroll_offset().y > 0.0 && f.editor.scroll_offset() == f.editor.scroll_position(),
            "wheel and scrollbar positions agree");
    f.paint();
    require(f.editor.scroll_offset().y > 0.0, "wheel scroll survives paint");
    const bool semantic = f.editor.on_semantic_child_action("multiline.vertical-scroll", SemanticAction::set_value, "200");
    require(semantic && f.editor.scroll_offset().y == 200.0, "accessibility scrollbar moves text");
    f.caret(source.size());
    f.paint();
    require(f.editor.scroll_offset().y > 200.0 && f.editor.scroll_offset() == f.editor.scroll_position(),
            "caret reveal updates the retained scrollbar position");
    f.editor.auto_scroll = false;
    f.window.perform_layout();
    require(!f.editor.hscroll() && !f.editor.vscroll(), "opting out removes document bars");
}

void document_scrollbar_reflow() {
    Fixture f{};
    f.editor.auto_scroll = true;
    f.editor.word_wrap = true;
    f.editor.text = "abcdefghijklmnopqrst";
    f.caret(0);
    f.window.perform_layout();
    require(!f.editor.hscroll() && !f.editor.vscroll(), "two wrapped rows fit initial viewport");
    f.metrics.advance = 20.0;
    f.metrics.line_height = 30.0;
    f.window.set_scale(1.5);
    f.window.perform_layout();
    const std::size_t lines = f.editor.visual_line_count();
    require(lines == 5 && f.editor.vscroll() && !f.editor.hscroll(),
            "DPI transition reflows against narrower scrollbar viewport");
    f.caret(20);
    f.paint();
    require(f.editor.scroll_offset().y > 0.0, "DPI geometry reveals final line");
    f.metrics.advance = 10.0;
    f.metrics.line_height = 20.0;
    FontSpec font = f.editor.font.read();
    font.size += 1.0;
    f.editor.font = font;
    f.window.perform_layout();
    require(!f.editor.hscroll() && !f.editor.vscroll() && f.editor.scroll_offset() == Point{},
            "font reflow can remove a previously visible bar without oscillation");
    f.window.resize({12.0, 12.0});
    f.window.perform_layout();
    const std::size_t narrow = f.editor.visual_line_count();
    require(narrow == 20 && !f.editor.hscroll() && f.editor.vscroll(),
            "a grapheme wider than the wrapped viewport never enables horizontal scrolling");
    f.paint();
    const Point offset = f.editor.scroll_offset();
    require(std::isfinite(offset.x) && std::isfinite(offset.y), "tiny viewport retains finite positions");
    f.editor.multiline = false;
    f.window.resize({110.0, 68.0});
    f.window.perform_layout();
    require(!f.editor.hscroll() && !f.editor.vscroll(), "single-line mode removes document bars");
    f.paint();
    require(f.editor.scroll_offset().x > 0.0, "single-line caret scrolling retains its existing behavior");
}

void navigation() {
    Fixture f{};
    f.editor.text = "abcdef\nx\nabcdef\nlast\n";
    f.caret(4);
    f.key(PhysicalKey::down);
    require(f.caret() == 8, "down clamps short line");
    f.key(PhysicalKey::down);
    require(f.caret() == 13, "down retains preferred x across short line");
    f.key(PhysicalKey::home);
    require(f.caret() == 9, "Home visual line start");
    f.key(PhysicalKey::end, Modifier::shift);
    require(f.editor.selected_text() == "abcdef", "Shift End selection");
    f.key(PhysicalKey::home, Modifier::control);
    require(f.caret() == 0, "Ctrl Home document start");
    f.key(PhysicalKey::page_down);
    require(f.caret() == 16, "PageDown uses visible rows");
    f.key(PhysicalKey::page_up);
    require(f.caret() == 0, "PageUp uses visible rows");
    f.key(PhysicalKey::end, Modifier::control | Modifier::shift);
    require(f.editor.selected_text() == f.editor.text.read(), "Ctrl Shift End document selection");
    f.paint();
    require(f.editor.scroll_offset().y > 0, "caret selection scrolls into view");
    const PointerEvent wheel{.action = PointerAction::wheel, .position = {20.0, 20.0}, .wheel_delta = {0.0, 1000.0}};
    f.pointer(wheel);
    f.paint();
    require(f.editor.scroll_offset().y == 0, "wheel scroll persists despite offscreen caret");

    f.editor.text = "a\xCC\x81\xF0\x9F\x9A\x80\r\nabc";
    f.caret(7);
    f.key(PhysicalKey::left);
    require(f.caret() == 3, "emoji left boundary");
    f.key(PhysicalKey::left);
    require(f.caret() == 0, "combining grapheme left boundary");
    f.key(PhysicalKey::down);
    require(f.caret() == 9, "vertical Unicode line navigation");
}

void wrapping_metrics_and_hit_testing() {
    Fixture f{};
    f.editor.word_wrap = true;
    f.editor.text = "one two three four";
    const std::size_t visual_count_3 = f.editor.visual_line_count();
    require(visual_count_3 == 2, "word wrap splits at whitespace");
    f.editor.arrange({0, 0, 60, 68});
    const std::size_t visual_count_4 = f.editor.visual_line_count();
    require(visual_count_4 > 2, "resize invalidates retained wrap geometry");
    f.editor.arrange({0, 0, 110, 68});
    f.caret(0);
    f.key(PhysicalKey::end);
    require(f.caret() == 8, "End reaches soft wrap boundary");
    f.key(PhysicalKey::home);
    require(f.caret() == 0, "soft wrap upstream affinity survives End then Home");
    f.key(PhysicalKey::down);
    require(f.caret() == 8, "down enters wrapped row");
    f.paint();
    const std::size_t calls = f.metrics.calls;
    f.paint();
    require(f.metrics.calls == calls, "repaint reuses cached metrics");
    const PointerEvent press{.action = PointerAction::down, .button = PointerButton::primary, .position = {26.0, 29.0}};
    f.pointer(press);
    require(f.caret() == 10, "hit test uses y and provider width");
    const PointerEvent drag{.action = PointerAction::move, .position = {46.0, 9.0}};
    f.pointer(drag);
    require(f.editor.selected_text() == "two th", "cross-row pointer selection uses exact bytes");
    const PointerEvent release{.action = PointerAction::up, .button = PointerButton::primary, .position = {46.0, 9.0}};
    f.pointer(release);
    f.editor.word_wrap = false;
    const std::size_t visual_count_5 = f.editor.visual_line_count();
    require(visual_count_5 == 1 && f.editor.text.read() == "one two three four", "wrap toggle preserves exact source");
    f.key(PhysicalKey::end, Modifier::control);
    f.paint();
    require(f.editor.scroll_offset().x > 0, "unwrapped caret horizontal reveal");
    f.editor.word_wrap = true;
    f.paint();
    require(f.editor.scroll_offset().x == 0, "wrap resets horizontal offset");
    FontSpec font = f.editor.font.read();
    font.size += 2;
    f.editor.font = font;
    f.paint();
    require(f.metrics.calls > calls, "font change remeasures");
    const std::string long_run(300U, 'a');
    f.editor.text = long_run;
    f.editor.word_wrap = false;
    f.caret(0);
    f.painter.texts.clear();
    f.paint();
    require(f.painter.texts.size() == 1 && f.painter.texts.front().text.size() == 300,
        "long shaping run must not be arbitrarily split");
    const std::string joining = "العربية العربية العربية العربية العربية العربية العربية العربية";
    f.editor.text = joining;
    f.caret(0);
    f.painter.texts.clear();
    f.paint();
    require(f.painter.texts.size() == 1 && f.painter.texts.front().text == joining,
        "joining-script painter input remains one complete run");
}

void tab_wrap_and_reused_rows() {
    Fixture f{};
    f.editor.word_wrap = true;
    f.editor.text = "a\tb";
    f.editor.arrange({0.0, 0.0, 40.0, 68.0});
    f.caret(0U);
    const std::size_t narrow_rows = f.editor.visual_line_count();
    require(narrow_rows == 3U, "oversize tab must advance on its own wrapped row");
    f.paint();
    require(f.painter.texts.size() == 2U, "tab spacing must not create a drawn text run");
    require(f.painter.texts[0].text == "a" && f.painter.texts[1].text == "b",
        "tab boundaries preserve complete adjacent text runs");
    require(f.painter.texts[1].origin.y - f.painter.texts[0].origin.y == 40.0,
        "tab-only wrapped row contributes its full height");
    f.editor.arrange({0.0, 0.0, 110.0, 68.0});
    const std::size_t wide_rows = f.editor.visual_line_count();
    require(wide_rows == 1U, "widening removes stale retained rows");
    f.editor.arrange({0.0, 0.0, 40.0, 68.0});
    const std::size_t rebuilt_rows = f.editor.visual_line_count();
    require(rebuilt_rows == narrow_rows && f.editor.text.read() == "a\tb",
        "narrowing again rebuilds rows without changing exact source");
}

void clipboard_and_limits() {
    Fixture f{};
    host::HeadlessHost host(f.window);
    f.editor.text = "first\r\nsecond";
    f.editor.select(Utf8Offset(3), Utf8Offset(10));
    f.key(PhysicalKey::x, Modifier::control);
    HostServices& services = host.services();
    const HostClipboardTextResult clipboard = services.read_clipboard_text();
    require(f.editor.text.read() == "firond" && clipboard.text_utf8 == "st\r\nsec", "cross-line cut");
    f.key(PhysicalKey::v, Modifier::control);
    require(f.editor.text.read() == "first\r\nsecond", "exact clipboard paste");
    const std::string oversized_line(4097U, 'x');
    const std::string oversized_document(1048577U, '\n');
    const TextBox::MultilineValidation line_status = TextBox::validate_multiline_text(oversized_line);
    const TextBox::MultilineValidation document_status = TextBox::validate_multiline_text(oversized_document);
    const TextBox::MultilineValidation encoding_status = TextBox::validate_multiline_text("\xFF");
    require(line_status == TextBox::MultilineValidation::line_too_long,
        "queryable long-line refusal");
    require(document_status == TextBox::MultilineValidation::document_too_large,
        "queryable document refusal");
    require(encoding_status == TextBox::MultilineValidation::invalid_utf8,
        "queryable invalid UTF8 refusal");
    const std::string before(f.editor.text.read());
    const TextSelection selected = f.editor.selection();
    bool rejected{};
    try {
        f.editor.text = oversized_line;
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    require(rejected && f.editor.text.read() == before && f.editor.selection() == selected, "set_text refusal atomicity");
    const bool oversized_edit = f.editor.replace_selection(oversized_line);
    require(!oversized_edit && f.editor.text.read() == before &&
        f.editor.selection() == selected, "edit refusal atomicity");
    const bool semantic_edit = f.editor.on_semantic_action(SemanticAction::set_value, oversized_line);
    require(!semantic_edit &&
        f.editor.selection() == selected, "semantic refusal preserves selection");
    const bool undone = f.editor.undo();
    require(undone && f.editor.text.read() == "firond", "refused edit leaves undo unchanged");
}

void dpi_transition_remeasures_same_provider() {
    Fixture f{};
    f.editor.word_wrap = true;
    f.editor.text = "abcdefghijklmnopqrst";
    f.caret(0);
    f.paint();
    const std::size_t visual_count_6 = f.editor.visual_line_count();
    require(visual_count_6 == 2, "initial DPI wrap geometry");
    const std::size_t calls = f.metrics.calls;
    const FontSpec font = f.editor.font.read();
    const Rect bounds = f.editor.arranged_bounds();

    // Native providers stay at the same address across a DPI change; rounded
    // device font metrics can produce different advances in logical units.
    f.metrics.advance = 20.0;
    f.metrics.line_height = 30.0;
    f.metrics.ascent = 23.0;
    f.window.set_scale(1.5);
    f.window.perform_layout();
    f.painter.texts.clear();
    f.paint();
    require(f.metrics.calls > calls, "DPI change must invalidate same-provider multiline metrics");
    require(f.editor.font.read() == font && f.editor.arranged_bounds() == bounds &&
        f.window.text_metrics_provider() == &f.metrics, "DPI regression keeps other cache keys unchanged");
    const std::size_t visual_count_7 = f.editor.visual_line_count();
    require(visual_count_7 == 4, "DPI transition updates wrapping");
    require(f.painter.texts.size() >= 2 && f.painter.texts[0].origin.y == 27.0 &&
        f.painter.texts[1].origin.y == 57.0, "DPI transition updates ascent and row height");
    const PointerEvent press{.action = PointerAction::down, .button = PointerButton::primary, .position = {46.0, 39.0}};
    f.pointer(press);
    require(f.caret() == 7, "DPI hit-test uses updated row height and advances");
    const PointerEvent release{.action = PointerAction::up, .button = PointerButton::primary, .position = {46.0, 39.0}};
    f.pointer(release);
    f.key(PhysicalKey::end, Modifier::control);
    f.paint();
    require(f.editor.scroll_offset().y == 60.0, "DPI caret reveal uses updated document height");
    const std::size_t warm_calls = f.metrics.calls;
    f.paint();
    require(f.metrics.calls == warm_calls, "unchanged DPI repaint reuses refreshed metrics");

    f.metrics.advance = 10.0;
    f.metrics.line_height = 20.0;
    f.metrics.ascent = 15.0;
    f.window.set_scale(1.0);
    f.paint();
    const std::size_t visual_count_8 = f.editor.visual_line_count();
    require(visual_count_8 == 2 && f.editor.scroll_offset().y == 0.0,
        "return DPI transition remeasures and clamps viewport");
}

void clear_history_establishes_save_boundary() {
    Fixture f{};
    f.editor.text = "alpha\r\nbeta\r\ngamma\r\ndelta\r\nepsilon";
    const bool first_edit = f.editor.replace_selection("1");
    require(first_edit, "first save-boundary edit");
    const bool second_edit = f.editor.replace_selection("2");
    require(second_edit, "second save-boundary edit");
    const bool initial_undo = f.editor.undo();
    require(initial_undo && f.editor.can_undo() && f.editor.can_redo(),
        "save-boundary fixture has both undo and redo history");
    f.editor.select(Utf8Offset(2), Utf8Offset(f.editor.text.read().size()));
    f.editor.read_only = true;
    f.paint();
    const std::string text(f.editor.text.read());
    const TextSelection selection = f.editor.selection();
    const Point viewport = f.editor.scroll_offset();
    const Dirty dirty = f.editor.dirty();
    const std::size_t metric_calls = f.metrics.calls;
    std::size_t text_events{};
    std::size_t selection_events{};
    const SubscriptionToken text_subscription = f.editor.text_changed().subscribe(
        test_support::IncrementCounter<std::size_t, const std::string&>(text_events));
    const SubscriptionToken selection_subscription = f.editor.selection_changed().subscribe(
        test_support::IncrementCounter<std::size_t, const TextSelection&>(selection_events));

    f.editor.clear_undo_history();
    f.editor.clear_undo_history();
    require(!f.editor.can_undo() && !f.editor.can_redo(), "clear history removes both directions and is idempotent");
    require(f.editor.text.read() == text && f.editor.selection() == selection &&
        f.editor.scroll_offset() == viewport && f.editor.dirty() == dirty &&
        f.metrics.calls == metric_calls && text_events == 0 && selection_events == 0,
        "clearing history preserves document, selection, viewport and notifications");
    f.editor.read_only = false;
    const bool old_undo = f.editor.undo();
    const bool old_redo = f.editor.redo();
    require(!old_undo && !old_redo, "old states cannot cross save boundary");
    const bool replacement = f.editor.replace_selection("replacement");
    require(replacement, "post-save replacement");
    const bool new_undo = f.editor.undo();
    require(new_undo &&
        f.editor.text.read() == text && f.editor.selection() == selection && !f.editor.can_undo(),
        "next edit can undo exactly to successful-save boundary");
    const bool new_redo = f.editor.redo();
    require(new_redo && f.editor.text.read() != text, "redo works after new post-save edit");

    const std::shared_ptr<TextBox> single = make_control<TextBox>(StableId("single.history"), "saved");
    const bool single_edit = (*single).replace_selection(" edit");
    require(single_edit, "single-line edit");
    (*single).clear_undo_history();
    const bool single_undo = (*single).undo();
    require((*single).text.read() == "saved edit" && !single_undo, "single-line history boundary preserves value");
}

void bounded_workload() {
    Fixture f{};
    std::string many{};
    many.reserve(140000U);
    for (std::size_t i = 0; i < 10000; ++i) many += "line fixture\r\n";
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    f.editor.text = many;
    const std::size_t visual_count_9 = f.editor.visual_line_count();
    require(visual_count_9 == 10001, "10k logical lines");
    f.paint();
    const std::chrono::steady_clock::time_point finish = std::chrono::steady_clock::now();
    const std::chrono::duration<double, std::milli> duration = finish - start;
    const double elapsed = duration.count();
    require(f.painter.texts.size() <= 4, "paint only visible lines");
    const std::size_t count = f.metrics.calls;
    f.paint();
    require(f.metrics.calls == count, "large document warm repaint performs no measurements");
    std::cout << "10k lines: " << elapsed << " ms; cold metric calls=" << count << "; warm=0\n";
    const std::string maximum_line(4096U, 'x');
    f.editor.text = maximum_line;
    start = std::chrono::steady_clock::now();
    const std::size_t visual_count_10 = f.editor.visual_line_count();
    require(visual_count_10 == 1, "maximum admitted line");
    const std::chrono::steady_clock::time_point line_finish = std::chrono::steady_clock::now();
    const std::chrono::duration<double, std::milli> line_duration = line_finish - start;
    const double line_elapsed = line_duration.count();
    std::cout << "4096-byte line cold layout: " << line_elapsed << " ms\n";
}

class CaretPainter final : public Painter {
public:
    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    // The caret is a fill at most two units wide and taller than it is wide,
    // as the theme draws it, in the caret's ink; it is recorded as the line
    // down its middle, where the stroke it replaced was centred. The ink is
    // the first such fill's, from a whole-window paint, where only the caret
    // is that narrow. A repaint of a narrow damage strip also fills the strip
    // with the window's backplane (a fill item cut to the damage), which is
    // as narrow but not in the caret's ink, so it is no caret.
    void fill_rect(const Rect bounds, Color color) override {
        if (bounds.width > 2.0 || bounds.height <= bounds.width) return;
        if (!ink.has_value()) ink = color;
        if (!(color == *ink)) return;
        ++lines;
        const double middle = bounds.x + bounds.width * 0.5;
        start = {middle, bounds.y};
        end = {middle, bounds.y + bounds.height};
    }
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    void draw_image(ImageId, Rect, double) override {}
    std::size_t lines{0};
    Point start{};
    Point end{};
    std::optional<Color> ink{};
};

// Paints the whole window, whatever was damaged: the checks read what the
// caret draws, and a paint mark whose description comes out the same
// damages nothing (engines decision 6), so the fixture's
// invalidate(Dirty::paint) after a drained take leaves nothing pending.
void paint_retained(Fixture& fixture, CaretPainter& painter) {
    fixture.window.perform_layout();
    static_cast<void>(fixture.window.take_damage());
    const Size client = fixture.window.client_size();
    const stxlib::Optional<PaintReceipt> receipt =
        fixture.window.paint(painter, Rect{0.0, 0.0, client.width, client.height});
    require(receipt.present(), "retained caret fixture must paint");
}

Rect blink_damage(Fixture& fixture) {
    const stxlib::Optional<FrameTime> deadline = fixture.window.next_wake();
    require(deadline.present(), "focused caret must retain a deadline");
    const FramePollResult poll = fixture.window.poll_frame_schedule(*deadline.value());
    // ADR-016: the caret blinks on its own UI timer, which damages only the
    // caret; no paint deadline repaints the whole box.
    require(poll.ui_timer_ticks == 1U && poll.deadlines_fired == 0U,
            "the caret blink timer must supply its own damage");
    const DamageRegion damage = fixture.window.take_damage();
    const Rect bounds = damage.bounds();
    return bounds;
}

// The caret follows the window's CaretSettings (audit N75): a set phase
// times the blink, 0 keeps the caret shown with no timer, and a change to 0
// while blinking stops at the next toggle with the caret shown.
void caret_blink_follows_settings() {
    Fixture fixture{};
    CaretPainter painter{};
    paint_retained(fixture, painter);
    PresentationSettings fast = fixture.window.presentation_settings();
    fast.caret = CaretSettings{200U, SettingOrigin::host};
    fixture.window.set_presentation_settings(fast);
    require(fixture.window.request_focus({}) && fixture.window.request_focus(fixture.field), "refocus succeeds");
    const FrameTime before = FrameClock::now();
    const stxlib::Optional<FrameTime> deadline = fixture.window.next_wake();
    require(deadline.present() && *deadline.value() <= before + std::chrono::milliseconds(200),
            "a 200 ms phase times the next blink");

    PresentationSettings never = fixture.window.presentation_settings();
    never.caret = CaretSettings{0U, SettingOrigin::host};
    fixture.window.set_presentation_settings(never);
    static_cast<void>(fixture.window.poll_frame_schedule(*deadline.value()));
    static_cast<void>(fixture.window.take_damage());
    require(fixture.window.next_wake().absent(), "turning blinking off stops the running timer");
    painter.lines = 0U;
    fixture.editor.invalidate(Dirty::paint);
    paint_retained(fixture, painter);
    require(painter.lines == 1U, "the caret stays shown when blinking stops");

    require(fixture.window.request_focus({}) && fixture.window.request_focus(fixture.field), "refocus succeeds");
    require(fixture.window.next_wake().absent(), "a caret that never blinks holds no wake");
    painter.lines = 0U;
    paint_retained(fixture, painter);
    require(painter.lines == 1U && fixture.window.next_wake().absent(),
            "it is drawn shown, and painting starts no timer");
}

void localized_caret_blinks() {
    const std::array<bool, 2> modes{false, true};
    for (const bool multiline : modes) {
        Fixture fixture{};
        fixture.editor.multiline = multiline;
        CaretPainter painter{};
        paint_retained(fixture, painter);
        require(painter.lines == 1U, "empty editor initially draws its visible caret");
        const Point old_start = painter.start;
        const Point old_end = painter.end;
        fixture.window.reset_activity_metrics();
        const Rect hidden_damage = blink_damage(fixture);
        require(hidden_damage.width > 0.0 && hidden_damage.width <= 3.0 &&
                    hidden_damage.height <= 63.0,
                "empty caret damage must remain a narrow padded strip");
        require(hidden_damage.x <= old_start.x &&
                    hidden_damage.x + hidden_damage.width > old_start.x &&
                    hidden_damage.y <= old_start.y &&
                    hidden_damage.y + hidden_damage.height >= old_end.y,
                "erase damage must contain the previously recorded caret endpoints");
        painter.lines = 0U;
        const stxlib::Optional<PaintReceipt> hidden = fixture.window.paint(painter, hidden_damage);
        require(hidden.present() && painter.lines == 0U,
                "hidden blink must remove the recorded caret line");
        const Rect visible_damage = blink_damage(fixture);
        require(visible_damage == hidden_damage,
                "show and erase must damage the same retained caret pixels");
        const stxlib::Optional<PaintReceipt> visible = fixture.window.paint(painter, visible_damage);
        require(visible.present() && painter.lines == 1U,
                "visible blink must restore the recorded caret line");
        const MetricsSnapshot metrics = fixture.window.metrics_snapshot();
        require(metrics.display_chunks_rebuilt == 2U && metrics.measure_passes == 0U &&
                    metrics.arrange_passes == 0U && metrics.painted_damage_area < 400.0,
                "blink keeps chunk rebuilding but bounds raster damage without layout");
        // The blink timer rests while the window is occluded: the window
        // holds no caret wake from the transition on (it used to run until
        // its paint gate stopped it, up to two phases later, which the macOS
        // idle-visibility probe counted as a hidden wake), and a poll long
        // after the deadline runs no tick. Shown again, it blinks on, its
        // next tick no earlier than the transition.
        fixture.window.set_occluded(true, FrameClock::now());
        require(fixture.window.next_wake().absent(), "an occluded caret holds no wake");
        const FramePollResult hidden_poll =
            fixture.window.poll_frame_schedule(FrameClock::now() + std::chrono::seconds(5));
        require(hidden_poll.ui_timer_ticks == 0U, "an occluded caret does not tick");
        const FrameTime shown = FrameClock::now();
        fixture.window.set_occluded(false, shown);
        const stxlib::Optional<FrameTime> resumed = fixture.window.next_wake();
        require(resumed.present() && *resumed.value() >= shown, "a shown caret blinks again");
    }

    Fixture fixture{};
    fixture.editor.text = "alpha\nbeta\ngamma";
    fixture.caret(7U);
    CaretPainter painter{};
    paint_retained(fixture, painter);
    const Rect damage = blink_damage(fixture);
    require(damage.width <= 3.0 && damage.height <= 23.0 && damage.y > 4.0,
            "multiline caret damage follows the selected row");

    const std::array<double, 3> scales{0.5, 1.5, 2.0};
    for (const double scale : scales) {
        Fixture scaled{};
        scaled.editor.text = "abc";
        scaled.caret(1U);
        scaled.window.set_scale(scale);
        CaretPainter scaled_painter{};
        paint_retained(scaled, scaled_painter);
        const Rect scaled_damage = blink_damage(scaled);
        const double expected_width = 1.0 + 2.0 / scale;
        require(std::abs(scaled_damage.width - expected_width) < 1.0e-9,
                "unclipped caret damage includes one device pixel beyond each stroke edge");
    }
}

// The motion clock's time, set by the test. Declared before the fixture
// whose window borrows it.
class ManualTime final : public MotionTimeSource {
public:
    [[nodiscard]] FrameTime now() const noexcept override { return time; }
    FrameTime time{std::chrono::seconds(1000)};
};

// PageDown's caret reveal glides (smooth scrolling); a paint while it moves
// restates the position and leaves it moving; it settles on the reveal.
void paging_reveal_glides() {
    ManualTime time{};
    Fixture f{true};
    f.window.motion_clock().set_time_source(&time);
    f.window.resize({360.0, 240.0});
    f.editor.auto_scroll = true;
    std::string source{};
    for (unsigned int row = 0; row < 80; ++row) source.append("abcdefghijklmnopqrstuvwxyz\n");
    f.editor.text = source;
    f.caret(0);
    f.window.perform_layout();
    f.paint();
    require(f.editor.scroll_offset().y == 0.0, "the document starts at its top");
    f.key(PhysicalKey::page_down);
    f.paint();
    const double target = f.editor.scroll_target().y;
    require(target > 0.0 && f.editor.scroll_offset().y == 0.0 && f.editor.scrolling_smoothly(),
            "PageDown's reveal must glide toward the caret rather than jump");
    time.time += std::chrono::milliseconds(32);
    static_cast<void>(f.window.poll_frame_schedule(time.time));
    f.paint();
    require(f.editor.scroll_offset().y > 0.0 && f.editor.scroll_offset().y < target &&
                f.editor.scrolling_smoothly(),
            "a paint during the glide must leave it moving");
    for (int frame = 0; frame < 60; ++frame) {
        time.time += std::chrono::milliseconds(16);
        static_cast<void>(f.window.poll_frame_schedule(time.time));
    }
    require(f.editor.scroll_offset().y == target && !f.editor.scrolling_smoothly(),
            "the reveal's glide settles on the reveal");
}

// CaretPainter's caret line, in window coordinates: the translations in
// force are followed (a scrolled box, a chunk's scope).
class WindowCaretPainter final : public Painter {
public:
    void save() override { saved_.push_back(offset_); }
    void restore() override {
        if (saved_.empty()) return;
        offset_ = saved_.back();
        saved_.pop_back();
    }
    void translate(const Point by) override { offset_ = Point{offset_.x + by.x, offset_.y + by.y}; }
    void clip_rect(Rect) override {}
    void fill_rect(const Rect bounds, Color) override {
        if (bounds.width > 2.0 || bounds.height <= bounds.width) return;
        ++lines;
        const double middle = offset_.x + bounds.x + bounds.width * 0.5;
        start = {middle, offset_.y + bounds.y};
        end = {middle, offset_.y + bounds.y + bounds.height};
    }
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    void draw_image(ImageId, Rect, double) override {}
    std::size_t lines{0};
    Point start{};
    Point end{};

private:
    Point offset_{};
    std::vector<Point> saved_;
};

// The caret line `painter` recorded lies inside `damage` (its centre line,
// to a unit's rounding).
bool damage_holds_caret(const Rect damage, const WindowCaretPainter& painter) {
    constexpr double slack = 1.0;
    const bool across = painter.start.x >= damage.x - slack && painter.start.x <= damage.x + damage.width + slack;
    const bool down = painter.start.y >= damage.y - slack && painter.end.y <= damage.y + damage.height + slack;
    return across && down;
}

// A blink after a change of the caret's geometry (coordinator ruling
// 2026-12-06, option 1): the caret's mark is a paint mark whose region is
// where the box's new description draws differently from the old (E-3,
// decision 6), so the blink damages the caret where it is now, never stale
// geometry, and not the whole box. Where the caret is now is read from a
// whole paint in the phase that shows it (after a second blink when the
// first hid it); the geometry does not change between the two blinks.
void require_blink_covers_caret(Fixture& fixture, const char* message) {
    // Drain the prior mutation's region while leaving its dirty state pending.
    const DamageRegion pending = fixture.window.take_damage();
    static_cast<void>(pending);
    const Rect damage = blink_damage(fixture);
    require(!damage.empty(), message);
    require(damage.width < fixture.editor.client_rectangle().width, message);
    const Size client = fixture.window.client_size();
    const Rect whole{0.0, 0.0, client.width, client.height};
    WindowCaretPainter shown{};
    static_cast<void>(fixture.window.paint(shown, whole));
    if (shown.lines == 0U) {
        static_cast<void>(blink_damage(fixture));
        static_cast<void>(fixture.window.paint(shown, whole));
    }
    require(shown.lines > 0U, message);
    require(damage_holds_caret(damage, shown), message);
}

void caret_geometry_fallbacks() {
    Metrics replacement_metrics{};
    Fixture fixture{};
    CaretPainter painter{};
    require_blink_covers_caret(fixture, "an unpainted caret blink damages the caret");
    fixture.editor.invalidate(Dirty::paint);
    paint_retained(fixture, painter);
    fixture.editor.text = "alpha\nbeta\ngamma\ndelta\nepsilon";
    require_blink_covers_caret(fixture, "text replacement invalidates caret geometry");
    fixture.editor.invalidate(Dirty::paint);
    paint_retained(fixture, painter);
    fixture.editor.arrange({0.0, 0.0, 90.0, 60.0});
    require_blink_covers_caret(fixture, "resize invalidates caret geometry");
    fixture.editor.invalidate(Dirty::paint);
    paint_retained(fixture, painter);
    const PointerEvent wheel{.action = PointerAction::wheel,
                             .position = {20.0, 20.0}, .wheel_delta = {0.0, 1.0}};
    // The wheel shows the top: the caret (line 5) leaves the view, and its
    // blink damages nothing.
    fixture.pointer(wheel);
    static_cast<void>(fixture.window.take_damage());
    require(blink_damage(fixture).empty(), "a blink of a caret scrolled out of view damages nothing");
    // Back: the caret is in view where the scroll put it.
    const PointerEvent back{.action = PointerAction::wheel,
                            .position = {20.0, 20.0}, .wheel_delta = {0.0, -1.0}};
    fixture.pointer(back);
    require_blink_covers_caret(fixture, "scroll invalidates caret geometry");
    fixture.editor.invalidate(Dirty::paint);
    paint_retained(fixture, painter);
    fixture.window.set_scale(1.5);
    require_blink_covers_caret(fixture, "device scale invalidates caret geometry");
    fixture.editor.invalidate(Dirty::paint);
    paint_retained(fixture, painter);
    FontSpec font = fixture.editor.font.read();
    font.size += 2.0;
    fixture.editor.font = font;
    require_blink_covers_caret(fixture, "font invalidates caret geometry");
    fixture.editor.invalidate(Dirty::paint);
    paint_retained(fixture, painter);
    fixture.window.set_text_metrics_provider(&replacement_metrics);
    require_blink_covers_caret(fixture, "metrics provider invalidates caret geometry");
    fixture.editor.invalidate(Dirty::paint);
    paint_retained(fixture, painter);
    fixture.caret(0U);
    require_blink_covers_caret(fixture, "selection invalidates caret geometry");
    fixture.editor.invalidate(Dirty::paint);
    paint_retained(fixture, painter);
    const bool blurred = fixture.window.request_focus({});
    require(blurred, "blur must succeed");
    require(fixture.window.next_wake().absent(), "blur revokes caret scheduling");
    const bool focused = fixture.window.request_focus(fixture.field);
    require(focused, "refocus must succeed");
    require_blink_covers_caret(fixture, "refocus cannot reuse previous caret geometry");
}
}

// A selected line draws each glyph once: the text's ink beside the band and
// the selection's ink inside it, under clips that do not overlap (a glyph
// drawn twice antialiases heavier than its neighbours).
void selected_text_drawn_once() {
    Fixture f;
    f.editor.text = "abc def";
    f.window.perform_layout();
    f.editor.select(Utf8Offset(2U), Utf8Offset(5U));
    test_support::ClipTrackingPainter multiline{};
    f.editor.on_paint(multiline, {0, 0, 110, 68});
    require(multiline.texts.size() >= 3U && !multiline.overdraws(), "a multiline row draws each glyph once");

    std::shared_ptr<TextBox> line = make_control<TextBox>(StableId("single"));
    (*line).set_requested_bounds({0, 0, 200, 28});
    (*line).text = "hello world";
    Window window(line, {200.0, 28.0});
    window.perform_layout();
    require(window.request_focus(line), "the single-line box takes focus");
    (*line).select(Utf8Offset(2U), Utf8Offset(7U));
    test_support::ClipTrackingPainter single{};
    (*line).on_paint(single, {0, 0, 200, 28});
    require(single.count("hello world") == 3U && !single.overdraws(),
            "a single-line box draws each selected glyph once, in three clips");
    (*line).select(Utf8Offset(0U), Utf8Offset(0U));
    test_support::ClipTrackingPainter unselected{};
    (*line).on_paint(unselected, {0, 0, 200, 28});
    require(unselected.count("hello world") == 1U, "without a selection the line is one draw");
}

// Counts text measurements; draws nothing.
class MeasureCountingPainter final : public Painter {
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
    Size measure_text_utf8(const std::string_view text, const FontSpec font) override {
        ++measurements;
        const Size measured = Painter::measure_text_utf8(text, font);
        return measured;
    }
    std::size_t measurements{0};
};

// A-gf-controls-09-F4: a single-line box measures its grapheme prefixes
// once per measuring source, text, font and scale; a repaint with the same
// painter for a caret blink or a selection change reuses them, a text
// change measures again, and another painter (whose metrics may differ)
// measures again.
void single_line_positions_survive_repaints() {
    std::shared_ptr<TextBox> line = make_control<TextBox>(StableId("positions"));
    (*line).set_requested_bounds({0, 0, 200, 28});
    (*line).text = "hello world";
    Window window(line, {200.0, 28.0});
    window.perform_layout();
    require(window.request_focus(line), "the single-line box takes focus");
    MeasureCountingPainter painter{};
    (*line).on_paint(painter, {0, 0, 200, 28});
    require(painter.measurements >= 12U, "the first paint measures every grapheme prefix");
    painter.measurements = 0U;
    (*line).on_paint(painter, {0, 0, 200, 28});
    require(painter.measurements < 12U, "a repaint of the same text reuses the prefix positions");
    (*line).select(Utf8Offset(2U), Utf8Offset(7U));
    painter.measurements = 0U;
    (*line).on_paint(painter, {0, 0, 200, 28});
    require(painter.measurements < 12U, "a selection change reuses the prefix positions");
    MeasureCountingPainter other{};
    (*line).on_paint(other, {0, 0, 200, 28});
    require(other.measurements >= 12U && other.measurement_identity() != painter.measurement_identity(),
            "another painter measures the prefixes again");
    (*line).text = "hello there, world";
    window.perform_layout();
    other.measurements = 0U;
    (*line).on_paint(other, {0, 0, 200, 28});
    require(other.measurements >= 19U, "a text change measures the new prefixes");
}

// Types `text` as one text input event, as an input method or a key would.
void type_text(Fixture& f, const char* text) {
    TextInputEvent input{};
    input.text_utf8 = text;
    const bool handled = f.window.dispatch_text(input);
    require(handled, "text input must be handled");
}

// N52: consecutive typing is one undo step per word; a caret move, undo and
// redo end the step.
void typing_undoes_a_word_at_a_time() {
    Fixture f{};
    f.editor.text = "";
    type_text(f, "h");
    type_text(f, "i");
    type_text(f, " ");
    type_text(f, "y");
    type_text(f, "o");
    require(f.editor.text.read() == "hi yo", "typed two words");
    require(f.editor.undo() && f.editor.text.read() == "hi " && f.caret() == 3, "undo takes the last word");
    require(f.editor.undo() && f.editor.text.read().empty() && f.caret() == 0, "undo takes the first word");
    require(!f.editor.can_undo(), "two words are two steps");
    require(f.editor.redo() && f.editor.redo() && f.editor.text.read() == "hi yo", "redo restores both");
    type_text(f, "u");
    require(f.editor.undo() && f.editor.text.read() == "hi yo", "typing after redo is a step of its own");
    f.caret(2);
    type_text(f, "!");
    type_text(f, "?");
    f.key(PhysicalKey::end);
    type_text(f, "s");
    require(f.editor.text.read() == "hi!? yos", "typed around a caret move");
    require(f.editor.undo() && f.editor.text.read() == "hi!? yo", "the caret move ended the step");
    require(f.editor.undo() && f.editor.text.read() == "hi yo", "the inner typing is one step");
}

// N52: the history keeps edits, not texts, so a large text keeps its full
// depth (whole-text copies of 1 MiB held at most eight steps in 8 MiB).
void deep_history_for_a_large_text() {
    Fixture f{};
    f.editor.multiline = false;
    const std::string large(1024U * 1024U, 'a');
    f.editor.text = large;
    constexpr std::size_t edits = 40U;
    for (std::size_t index = 0U; index < edits; ++index) {
        f.caret(index * 2U);
        const bool replaced = f.editor.replace_selection("b");
        require(replaced, "edit a large text");
    }
    std::size_t undone = 0U;
    while (f.editor.undo()) ++undone;
    require(undone == edits, "every edit of a large text stays undoable");
    require(f.editor.text.read() == large, "undo restores the large text exactly");
}

// One typed character re-lays out only its own logical line (audit P3).
// A 64-line document of 400-byte lines is laid out, then one character is
// inserted in line 32: the shaping bytes of that relayout are measured
// against the whole document's, and the rows equal a fresh layout's.
void edit_relays_out_one_line() {
    Fixture f{};
    f.editor.word_wrap = false;
    std::string source{};
    const std::size_t line_count = 64U;
    for (std::size_t line = 0; line < line_count; ++line) {
        source.append(400U, static_cast<char>('a' + line % 26U));
        source += '\n';
    }
    f.editor.text = source;
    f.metrics.calls = 0U;
    f.metrics.bytes = 0U;
    const std::size_t rows = f.editor.visual_line_count();
    const std::size_t whole_bytes = f.metrics.bytes;
    const std::size_t edited_at = 32U * 401U + 200U;
    f.caret(edited_at);
    f.metrics.calls = 0U;
    f.metrics.bytes = 0U;
    const bool typed = f.editor.replace_selection("Z");
    const std::size_t edited_rows = f.editor.visual_line_count();
    const std::size_t edit_bytes = f.metrics.bytes;
    std::cout << "multiline relayout (audit P3): whole document " << whole_bytes << " shaped bytes, one typed character "
              << edit_bytes << " shaped bytes in " << f.metrics.calls << " calls\n";
    require(typed && rows == line_count + 1U && edited_rows == rows, "edit relayout: the rows");
    require(edit_bytes * 16U < whole_bytes, "edit relayout: only the edited line is shaped again");
    // Vertical moves read the rows above (kept) and below (kept, shifted by
    // the inserted byte) at the caret's x, 201 advances in.
    f.caret(edited_at + 1U);
    f.key(PhysicalKey::down);
    require(f.caret() == 33U * 401U + 1U + 201U, "edit relayout: a shifted row below");
    f.caret(edited_at + 1U);
    f.key(PhysicalKey::up);
    require(f.caret() == 31U * 401U + 201U, "edit relayout: a kept row above");
}

int main() {
    try {
        edit_relays_out_one_line();
        exact_editing();
        document_scrollbars();
        document_scrollbar_input();
        document_scrollbar_reflow();
        navigation();
        wrapping_metrics_and_hit_testing();
        tab_wrap_and_reused_rows();
        clipboard_and_limits();
        dpi_transition_remeasures_same_provider();
        clear_history_establishes_save_boundary();
        localized_caret_blinks();
        caret_blink_follows_settings();
        caret_geometry_fallbacks();
        paging_reveal_glides();
        selected_text_drawn_once();
        single_line_positions_survive_repaints();
        bounded_workload();
        typing_undoes_a_word_at_a_time();
        deep_history_for_a_large_text();
        std::cout << "gui_forms_multiline_text_box_tests: passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
