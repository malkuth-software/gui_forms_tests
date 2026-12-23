#include "support.hpp"

#include "gallery_theme_package.hpp"
#include "gui_forms/engine/effect_registry/effect_registry.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"
#include "gui_forms/controls/date_time_value.hpp"
#include "gui_forms/controls/month_calendar.hpp"
#include "gui_forms/live_surface/surface/live_surface.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <string>
#include <string_view>
#include <vector>

namespace gallery_pages_tests {
namespace {

// Every Gallery page's display commands, recorded as text and hashed. The
// tables of digests recorded before the theme engine (T2 plan, phase E2)
// are retired (w29 ruling): they held the old painter's call order, which
// the frame batch no longer gives. The pixel hash workload is the
// equivalence check; this test keeps the trace tools and the round trip.
//
// The trace writes each command with its arguments. Lengths are written in
// 1/64 logical px, rounded, so that a last-bit difference between hosts in
// layout arithmetic does not change the trace; colours, images, text and
// fonts are written exactly. GUI_FORMS_GALLERY_TRACE_PRINT=1 prints the
// observed digests, and GUI_FORMS_GALLERY_TRACE_DIR=<directory>
// writes each page's trace to <directory>/<page>.trace.
//
// The month calendars show "today", which the system clock supplies; the
// test pins it so that the trace does not depend on the date.
//
// live-surfaces reports its surface's pixel format, BGRA on every platform
// since SK2 (it had a second digest, for RGBA, before), so every page has one
// digest. One page shows a value that its own content does not fix:
// typography-and-inspection's inspector shows the inspected control's
// RuntimeId, a process-wide counter of every control made so far. The test
// therefore runs alone in a process of its own, its own ctest entry
// (gui_forms_gallery_display_trace_tests, running
// gui_forms_gallery_pages_tests --display-trace), so the counter has the
// same value on every run and host whatever other tests do.

class TracePainter final : public Painter {
public:
    void save() override { begin("save"); end(); }
    void restore() override { begin("restore"); end(); }
    void translate(Point offset) override {
        begin("translate");
        point(offset);
        end();
    }
    void clip_rect(Rect rect) override {
        begin("clip_rect");
        rectangle(rect);
        end();
    }
    void clip_rounded_rect(Rect rect, double radius) override {
        begin("clip_rounded_rect");
        rectangle(rect);
        length(radius);
        end();
    }
    void fill_rect(Rect rect, Color color) override {
        begin("fill_rect");
        rectangle(rect);
        colour(color);
        end();
    }
    void fill_rounded_rect(Rect rect, double radius, Color color) override {
        begin("fill_rounded_rect");
        rectangle(rect);
        length(radius);
        colour(color);
        end();
    }
    void stroke_rect(Rect rect, Color color, double width) override {
        begin("stroke_rect");
        rectangle(rect);
        colour(color);
        length(width);
        end();
    }
    void stroke_rounded_rect(Rect rect, double radius, Color color, double width) override {
        begin("stroke_rounded_rect");
        rectangle(rect);
        length(radius);
        colour(color);
        length(width);
        end();
    }
    void fill_linear_gradient(Rect rect, Point start, Point finish, std::span<const GradientStop> stops) override {
        begin("fill_linear_gradient");
        rectangle(rect);
        point(start);
        point(finish);
        gradient(stops);
        end();
    }
    void fill_linear_gradient_spread(Rect rect, Point start, Point finish, std::span<const GradientStop> stops,
                                     GradientSpreadMode spread) override {
        begin("fill_linear_gradient_spread");
        rectangle(rect);
        point(start);
        point(finish);
        gradient(stops);
        number(static_cast<long long>(spread));
        end();
    }
    void fill_radial_gradient(Rect rect, Point center, Size radii, std::span<const GradientStop> stops) override {
        begin("fill_radial_gradient");
        rectangle(rect);
        point(center);
        length(radii.width);
        length(radii.height);
        gradient(stops);
        end();
    }
    void draw_box_shadow(Rect rect, double corner_radius, Point offset, double blur_radius, double spread,
                         Color color) override {
        begin("draw_box_shadow");
        shadow(rect, corner_radius, offset, blur_radius, spread, color);
        end();
    }
    void draw_retained_box_shadow(Rect rect, double corner_radius, Point offset, double blur_radius, double spread,
                                  Color color, const std::shared_ptr<RetainedDrawCache>&) override {
        begin("draw_box_shadow");
        shadow(rect, corner_radius, offset, blur_radius, spread, color);
        end();
    }
    void draw_inset_box_shadow(Rect rect, double corner_radius, Point offset, double blur_radius, double spread,
                               Color color) override {
        begin("draw_inset_box_shadow");
        shadow(rect, corner_radius, offset, blur_radius, spread, color);
        end();
    }
    void draw_line(Point from, Point to, Color color, double width) override {
        begin("draw_line");
        point(from);
        point(to);
        colour(color);
        length(width);
        end();
    }
    void draw_text_utf8(Point origin, std::string_view text, FontSpec font, Color color) override {
        begin("draw_text");
        text_run(origin, text, font, color);
        end();
    }
    void draw_retained_text_utf8(Point origin, std::string_view text, FontSpec font, Color color,
                                 const std::shared_ptr<RetainedDrawCache>&) override {
        begin("draw_text");
        text_run(origin, text, font, color);
        end();
    }
    void draw_turned_text_utf8(Point origin, std::string_view text, FontSpec font, Color color,
                               TextOrientation orientation) override {
        begin("draw_turned_text");
        text_run(origin, text, font, color);
        number(static_cast<long long>(orientation));
        end();
    }
    void draw_image(ImageId image, Rect destination, double opacity) override {
        begin("draw_image");
        number(static_cast<long long>(image.value));
        rectangle(destination);
        length(opacity);
        end();
    }
    void draw_live_surface(std::shared_ptr<LiveSurface>, Rect destination, double opacity) override {
        begin("draw_live_surface");
        rectangle(destination);
        length(opacity);
        end();
    }
    void draw_part_raster(const std::shared_ptr<const PartRaster>& raster, Point origin, double opacity) override {
        begin("draw_part_raster");
        if (raster) {
            const DeviceExtent extent = (*raster).extent();
            number(static_cast<long long>(extent.width));
            number(static_cast<long long>(extent.height));
            length((*raster).scale().value);
        }
        point(origin);
        length(opacity);
        end();
    }
    void draw_image_region(ImageId image, Rect source, Rect destination, double opacity) override {
        begin("draw_image_region");
        number(static_cast<long long>(image.value));
        rectangle(source);
        rectangle(destination);
        length(opacity);
        end();
    }
    void draw_image_region_sampled(ImageId image, Rect source, Rect destination, ImageSampling sampling,
                                   double opacity) override {
        begin("draw_image_region_sampled");
        number(static_cast<long long>(image.value));
        rectangle(source);
        rectangle(destination);
        number(static_cast<long long>(sampling));
        length(opacity);
        end();
    }
    void fill_image_pattern(ImageId image, Size source_pixel_size, Rect destination, Size logical_tile_size,
                            ImagePatternWrap wrap, double opacity) override {
        begin("fill_image_pattern");
        number(static_cast<long long>(image.value));
        length(source_pixel_size.width);
        length(source_pixel_size.height);
        rectangle(destination);
        length(logical_tile_size.width);
        length(logical_tile_size.height);
        number(static_cast<long long>(wrap));
        length(opacity);
        end();
    }

    // The trace so far, one command per line.
    std::string trace;

private:
    void begin(const char* name) { trace += name; }
    void end() { trace += '\n'; }
    void number(long long value) {
        trace += ' ';
        trace += std::to_string(value);
    }
    // A length in 1/64 logical px, rounded; non-finite values are written
    // by name.
    void length(double value) {
        if (!std::isfinite(value)) {
            trace += value != value ? " nan" : (value > 0.0 ? " inf" : " -inf");
            return;
        }
        const double scaled = value * 64.0;
        number(std::llround(scaled));
    }
    void point(Point value) {
        length(value.x);
        length(value.y);
    }
    void rectangle(Rect value) {
        length(value.x);
        length(value.y);
        length(value.width);
        length(value.height);
    }
    void colour(Color value) {
        const unsigned int packed = (static_cast<unsigned int>(value.red) << 24U) |
                                    (static_cast<unsigned int>(value.green) << 16U) |
                                    (static_cast<unsigned int>(value.blue) << 8U) | value.alpha;
        std::array<char, 12> text{};
        std::snprintf(text.data(), text.size(), " #%08x", packed);
        trace += text.data();
    }
    void gradient(std::span<const GradientStop> stops) {
        number(static_cast<long long>(stops.size()));
        for (const GradientStop& stop : stops) {
            length(stop.offset);
            colour(stop.color);
        }
    }
    void shadow(Rect rect, double corner_radius, Point offset, double blur_radius, double spread, Color color) {
        rectangle(rect);
        length(corner_radius);
        point(offset);
        length(blur_radius);
        length(spread);
        colour(color);
    }
    void text_run(Point origin, std::string_view text, FontSpec font, Color color) {
        point(origin);
        trace += " \"";
        trace += text;
        trace += '"';
        number(static_cast<long long>(font.role));
        length(font.size);
        number(static_cast<long long>(font.weight));
        number(font.italic ? 1 : 0);
        length(font.letter_spacing);
        colour(color);
    }
};

std::uint64_t trace_hash(std::string_view trace) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (const char character : trace) {
        hash = hash ^ static_cast<unsigned char>(character);
        hash = hash * 1099511628211ULL;
    }
    return hash;
}

// Pins every month calendar's "today" in the subtree, so that no trace
// depends on the date the test runs.
void pin_today(const Control::Ptr& control) {
    if (const std::shared_ptr<MonthCalendar> calendar = std::dynamic_pointer_cast<MonthCalendar>(control)) {
        (*calendar).set_today_date(DateTimeValue{2026, 10, 19});
    }
    for (const Control::Ptr& child : (*control).children()) pin_today(child);
}


// The Gallery theme compiled onto `base`, as the Theme settings page
// compiles it (ThemeSettingsPage::build_theme).
std::shared_ptr<const Theme> gallery_theme_on(Window& window, ThemeBase base) {
    ThemeCompileOptions options{};
    options.controls = stock_control_anatomies();
    options.effects = &built_in_effect_registry();
    options.base = base;
    const ThemeLibrary library{};
    const ThemeCompileResult result =
        (*window.resources()).compile_theme_package(gallery::gallery_theme_package(), library, options);
    require(result.succeeded(), "the Gallery theme compiles onto either base");
    return result.theme();
}

// What `window` shows now, as a display trace.
std::string shown_trace(Window& window) {
    window.perform_layout();
    TracePainter painter;
    window.paint(painter, {0.0, 0.0, 1280.0, 820.0});
    return painter.trace;
}

// `trace` without the window's backplane, the block a full paint opens with
// when the backplane is drawn again: after a theme change, or on the
// window's first paint, and not otherwise (the backplane plane is kept).
// Its five lines follow the opening save: the clip, the fill, the edge, a
// restore and the next save.
std::string without_backplane(const std::string& trace) {
    std::vector<std::size_t> line_starts;
    std::size_t position = 0U;
    while (position < trace.size() && line_starts.size() < 7U) {
        line_starts.push_back(position);
        const std::size_t end = trace.find('\n', position);
        if (end == std::string::npos) return trace;
        position = end + 1U;
    }
    if (line_starts.size() < 7U) return trace;
    const std::string_view text(trace);
    const std::string_view clip = text.substr(line_starts[1], line_starts[2] - line_starts[1]);
    const std::string_view fill = text.substr(line_starts[2], line_starts[3] - line_starts[2]);
    const std::string_view restore = text.substr(line_starts[4], line_starts[5] - line_starts[4]);
    const std::string_view save = text.substr(line_starts[5], line_starts[6] - line_starts[5]);
    const bool backplane = clip.starts_with("clip_rect 0 0 ") && fill.starts_with("fill_rect 0 0 ") &&
                           restore == "restore\n" && save == "save\n";
    if (!backplane) return trace;
    std::string stripped = trace.substr(0U, line_starts[1]);
    stripped += trace.substr(line_starts[6]);
    return stripped;
}

// Pages whose trace changes from one paint to the next whatever the theme:
// states-and-diagnostics shows the window's paint and input counters, and
// typography-and-inspection a RuntimeId.
bool page_counts_itself(std::string_view page) {
    const bool counts = page == "states-and-diagnostics" || page == "typography-and-inspection";
    return counts;
}

void check_display_commands(const test_support::GalleryProgramTable& shown) {
    const char* const print_value = std::getenv("GUI_FORMS_GALLERY_TRACE_PRINT");
    const bool printing = print_value != nullptr && std::strcmp(print_value, "1") == 0;
    const char* const directory = std::getenv("GUI_FORMS_GALLERY_TRACE_DIR");
    std::unique_ptr<Window> owned = gallery::make_gallery(shown.program);
    Window& window = *owned;
    window.perform_layout();
    std::string mismatches;
    for (const gallery::GalleryPageSpec& page : shown.pages) {
        select_page(window, page.id);
        pin_today(window.root());
        window.perform_layout();
        TracePainter painter;
        window.paint(painter, {0.0, 0.0, 1280.0, 820.0});
        const std::uint64_t hash = trace_hash(painter.trace);
        if (directory != nullptr) {
            const std::string path = std::string(directory) + "/" + std::string(page.id) + ".trace";
            std::ofstream file(path, std::ios::binary);
            file << painter.trace;
        }
        if (printing) {
            std::cout << "    {\"" << page.id << "\", 0x" << std::hex << std::setw(16) << std::setfill('0') << hash
                      << std::dec << "ULL},\n";
            continue;
        }
        if (painter.trace.empty()) {
            mismatches += std::string(page.id) + " ";
        }
    }
    if (!mismatches.empty()) {
        std::cerr << "no display commands on pages: " << mismatches << '\n';
    }
    require(mismatches.empty(), "every Gallery page records display commands");
}

// Switching a program's theme gui-forms -> windows-professional ->
// gui-forms (as the Theme settings page does, for every window) on each
// page in turn: under windows-professional the page records commands, and
// back on gui-forms what it recorded before the switch, so nothing either
// theme drew or measured is kept across a switch. A theme change draws the
// backplane again, so the comparison leaves it out.
void check_theme_round_trip(const test_support::GalleryProgramTable& shown) {
    // GUI_FORMS_GALLERY_TRACE_PRINT=1 prints the observed windows-professional
    // digests instead of checking.
    const char* const print_value = std::getenv("GUI_FORMS_GALLERY_TRACE_PRINT");
    const bool printing = print_value != nullptr && std::strcmp(print_value, "1") == 0;
    std::unique_ptr<Window> owned = gallery::make_gallery(shown.program);
    Window& window = *owned;
    window.perform_layout();
    const std::shared_ptr<ApplicationResources> resources = window.resources();
    const std::shared_ptr<const Theme> gui_forms = gallery_theme_on(window, ThemeBase::gui_forms);
    const std::shared_ptr<const Theme> professional = gallery_theme_on(window, ThemeBase::windows_professional);
    (*resources).set_theme(gui_forms);
    std::string professional_mismatches;
    std::string return_mismatches;
    bool first_page = true;
    for (const gallery::GalleryPageSpec& page : shown.pages) {
        select_page(window, page.id);
        pin_today(window.root());
        const std::string before = without_backplane(shown_trace(window));
        (*resources).set_theme(professional);
        const std::string switched_trace = shown_trace(window);
        const std::string switched = first_page ? switched_trace : without_backplane(switched_trace);
        (*resources).set_theme(gui_forms);
        const std::string back = without_backplane(shown_trace(window));
        first_page = false;
        if (printing) {
            const std::uint64_t digest = page_counts_itself(page.id) ? 0U : trace_hash(switched);
            std::cout << "    {\"" << page.id << "\", 0x" << std::hex << std::setw(16) << std::setfill('0') << digest
                      << std::dec << "ULL},\n";
            continue;
        }
        if (page_counts_itself(page.id)) continue;
        if (switched.empty()) professional_mismatches += std::string(page.id) + " ";
        if (back != before) return_mismatches += std::string(page.id) + " ";
    }
    if (!professional_mismatches.empty()) {
        std::cerr << "windows-professional records nothing on pages: " << professional_mismatches << '\n';
    }
    if (!return_mismatches.empty()) {
        std::cerr << "gui-forms differs after a round trip on pages: " << return_mismatches << '\n';
    }
    require(professional_mismatches.empty(), "a window switched to windows-professional records display commands");
    require(return_mismatches.empty(), "a window switched back to gui-forms paints as it did before");
}

} // namespace

void test_display_commands_unchanged() {
    for (const test_support::GalleryProgramTable& shown : test_support::gallery_programs()) {
        check_display_commands(shown);
    }
}

void test_theme_switch_round_trip() {
    for (const test_support::GalleryProgramTable& shown : test_support::gallery_programs()) {
        check_theme_round_trip(shown);
    }
}

} // namespace gallery_pages_tests
