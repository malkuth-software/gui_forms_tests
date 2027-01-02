// The Ribbon's look through the theme (look integration; the Plan Paint
// port's defects 1 to 7): every part is keyed, so `ribbon::part(...)` rules
// reach the tab rail, the tabs, their labels and the command plane; an
// authored command face stands at rest over the built-in flat face; the
// tab row's metrics (rail and plane heights, padding, gap, minimum widths,
// margins) and per-state label fonts come from the theme; the selected tab
// stands taller and runs into the plane; tabs take authored widths, a
// disabled state and, optionally, selection on release; the shapes (folder
// taper, lip, edge shadow) paint where a theme turns them on; Plan Paint's
// package compiles with them; and the default theme draws the rendering
// reference's tab row, every tab a tapered folder tucked under its left
// neighbour, and sets Backstage's column apart from its page.

#include "src/core/theme_language/package/theme_manifest.hpp"
#include "gui_forms/anatomy/types/anatomy_types.hpp"
#include "gui_forms/binding/property_type/property_type.hpp"
#include "gui_forms/commands/command/command.hpp"
#include "gui_forms/components/context_menu/context_menu.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/backstage_view.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/ribbon.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/engine/motion_clock/motion_clock.hpp"
#include "gui_forms/surface_material/paint_group_effect/paint_group_effect.hpp"
#include "gui_forms/types/part_raster/part_raster.hpp"
#include "gui_forms/types/engine_types/engine_types.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/metrics/types/metrics_types.hpp"
#include "gui_forms/resources/image_registry/image_registry.hpp"
#include "gui_forms/semantics/types/semantic_types.hpp"
#include "gui_forms/theme/gui_forms_theme/gui_forms_theme.hpp"
#include "gui_forms/engine/part_painting/part_painting.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"
#include "gui_forms/theme/theme/theme.hpp"
#include "gui_forms/theme/theme_compiler/theme_compiler.hpp"
#include "gui_forms/scheduler/types/scheduler_types.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/presentation/colour_scheme.hpp"
#include "gui_forms/presentation/presentation_types.hpp"
#include "gui_forms/visual_inspection.hpp"
#include "gui_forms/window/window.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;

int failures = 0;

void require(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

// Records solid fills, gradients, lines, strokes and text runs with their colours and
// fonts, in paint order. A face a rule's primitive draws arrives as an
// engine part raster: its centre pixel stands for the fill.
// A part raster as drawn: where (logical, after the painter's translations),
// its device extent, and how flat it is. `covered` is the share of its
// pixels with any alpha; `dominant` the share of the covered pixels in the
// commonest colour; `rim` the share of the outermost ring's pixels in the
// ring's commonest colour, when that colour is covered and differs from
// the commonest one (0 otherwise). A flat fill with an outline has all
// three near 1; a dithered rise covers a fraction of its pixels.
// `warm` counts covered pixels of the gold palette (red well above blue);
// `lit_upper_left` and `lit_lower_right` count the light side's dots
// (near-white, blue at least 250) in those quadrants, which tell a bulge
// (lit toward the upper-left light) from a dent (lit on the far slope);
// `hash` is over every pixel.
struct RasterFace final {
    Rect bounds{};
    DeviceExtent extent{};
    double covered{};
    double dominant{};
    double rim{};
    std::size_t warm{};
    std::size_t lit_upper_left{};
    std::size_t lit_lower_right{};
    std::uint64_t hash{};
};

std::uint32_t pixel_word(std::span<const std::uint8_t> pixels, std::size_t offset) {
    const std::uint32_t word = static_cast<std::uint32_t>(pixels[offset]) |
                               (static_cast<std::uint32_t>(pixels[offset + 1U]) << 8U) |
                               (static_cast<std::uint32_t>(pixels[offset + 2U]) << 16U) |
                               (static_cast<std::uint32_t>(pixels[offset + 3U]) << 24U);
    return word;
}

// The commonest word in `words` and its count; `words` is sorted here.
struct Commonest final {
    std::uint32_t word{};
    std::size_t count{};
};

Commonest commonest(std::vector<std::uint32_t>& words) {
    std::sort(words.begin(), words.end());
    Commonest best{};
    std::size_t run = 0U;
    for (std::size_t index = 0U; index < words.size(); ++index) {
        run = index > 0U && words[index] == words[index - 1U] ? run + 1U : 1U;
        if (run > best.count) {
            best.word = words[index];
            best.count = run;
        }
    }
    return best;
}

RasterFace raster_face(const PartRaster& raster, Rect bounds) {
    RasterFace face{};
    face.bounds = bounds;
    face.extent = raster.extent();
    face.hash = 14695981039346656037ULL;
    const std::span<const std::uint8_t> pixels = gui_forms::unchecked_view(raster.pixels());
    const std::size_t row_bytes = raster.row_bytes();
    std::vector<std::uint32_t> inside;
    std::vector<std::uint32_t> ring;
    std::size_t total = 0U;
    for (std::uint32_t row = 0U; row < face.extent.height; ++row) {
        for (std::uint32_t column = 0U; column < face.extent.width; ++column) {
            const std::size_t offset = static_cast<std::size_t>(row) * row_bytes + static_cast<std::size_t>(column) * 4U;
            const std::uint32_t word = pixel_word(pixels, offset);
            const bool edge = row == 0U || column == 0U || row + 1U == face.extent.height ||
                              column + 1U == face.extent.width;
            ++total;
            face.hash = (face.hash ^ word) * 1099511628211ULL;
            // BGRA8: blue is the low byte, red the third.
            const std::uint32_t blue = word & 0xFFU;
            const std::uint32_t red = (word >> 16U) & 0xFFU;
            if ((word >> 24U) != 0U && red > blue + 40U) ++face.warm;
            if ((word >> 24U) != 0U && red >= 230U && blue >= 250U) {
                const bool left = column * 2U < face.extent.width;
                const bool upper = row * 2U < face.extent.height;
                if (left && upper) ++face.lit_upper_left;
                if (!left && !upper) ++face.lit_lower_right;
            }
            if (edge) {
                ring.push_back(word);
            } else if ((word >> 24U) != 0U) {
                inside.push_back(word);
            }
        }
    }
    const std::size_t ring_size = ring.size();
    std::size_t ring_covered = 0U;
    for (const std::uint32_t word : ring) {
        if ((word >> 24U) != 0U) ++ring_covered;
    }
    const std::size_t inside_covered = inside.size();
    const Commonest body = commonest(inside);
    const Commonest edge = commonest(ring);
    if (total > 0U) face.covered = static_cast<double>(inside_covered + ring_covered) / static_cast<double>(total);
    if (inside_covered > 0U) face.dominant = static_cast<double>(body.count) / static_cast<double>(inside_covered);
    const bool outlined = ring_size > 0U && (edge.word >> 24U) != 0U && edge.word != body.word;
    if (outlined) face.rim = static_cast<double>(edge.count) / static_cast<double>(ring_size);
    return face;
}

class LookPainter final : public Painter {
public:
    void begin_group(const PaintGroup& group) override {
        if (group.effect && (*group.effect).drop_shadow.present()) {
            shadows.push_back(*(*group.effect).drop_shadow.value());
        }
        Painter::begin_group(group);
    }
    void save() override { saved.push_back(offset); }
    void restore() override {
        if (saved.empty()) return;
        offset = saved.back();
        saved.pop_back();
    }
    void translate(Point by) override {
        offset.x += by.x;
        offset.y += by.y;
    }
    void clip_rect(Rect) override {}
    void fill_rect(Rect, Color color) override { fills.push_back(color); }
    void fill_rounded_rect(Rect, double, Color color) override { fills.push_back(color); }
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point, Point, Color color, double) override { lines.push_back(color); }
    void stroke_path(PaintPathView path, const StrokeStyle& style) override {
        strokes.push_back(style);
        // The base draws the path's lines, which lined() reads (the keylines).
        Painter::stroke_path(path, style);
    }
    void fill_linear_gradient(Rect, Point, Point, std::span<const GradientStop> stops) override {
        ++gradients;
        for (const GradientStop& stop : stops) fills.push_back(stop.color);
    }
    void draw_text_utf8(Point, std::string_view text, FontSpec font, Color color) override {
        texts.emplace_back(text);
        text_grounds.push_back(fills.empty() ? Color{} : fills.back());
        text_colours.push_back(color);
        text_fonts.push_back(font);
    }
    void draw_image(ImageId, Rect, double) override {}
    void draw_part_raster(const std::shared_ptr<const PartRaster>& raster, Point origin, double) override {
        if (!raster) return;
        const DeviceExtent extent = (*raster).extent();
        if (extent.width == 0U || extent.height == 0U) return;
        const std::size_t middle = static_cast<std::size_t>(extent.height / 2U) * (*raster).row_bytes() +
                                   static_cast<std::size_t>(extent.width / 2U) * 4U;
        const std::span<const std::uint8_t> pixels = gui_forms::unchecked_view((*raster).pixels());
        fills.push_back(Color::rgba(pixels[middle + 2U], pixels[middle + 1U], pixels[middle], pixels[middle + 3U]));
        const double scale = (*raster).scale().value;
        const Rect bounds{origin.x + offset.x, origin.y + offset.y,
                          static_cast<double>(extent.width) / scale, static_cast<double>(extent.height) / scale};
        if (record_faces) faces.push_back(raster_face(*raster, bounds));
    }
    void draw_part_raster_scaled(const std::shared_ptr<const PartRaster>& raster, Rect bounds, double opacity) override {
        if (!raster) return;
        const DeviceExtent extent = (*raster).extent();
        if (extent.width == 0U || extent.height == 0U) return;
        const bool recording = record_faces;
        record_faces = false;
        draw_part_raster(raster, Point{}, opacity);
        record_faces = recording;
        const Rect placed{bounds.x + offset.x, bounds.y + offset.y, bounds.width, bounds.height};
        if (record_faces) faces.push_back(raster_face(*raster, placed));
    }

    [[nodiscard]] bool filled(Color color) const {
        for (const Color& fill : fills) {
            if (fill == color) return true;
        }
        return false;
    }
    // A fill in `color`'s red, green and blue at any alpha.
    [[nodiscard]] bool filled_rgb(Color color) const {
        for (const Color& fill : fills) {
            if (fill.red == color.red && fill.green == color.green && fill.blue == color.blue && fill.alpha != 0U) {
                return true;
            }
        }
        return false;
    }
    // The edge shadow (part_painting.cpp, paint_edge_shadow): the leaning
    // side stroked with round caps in 16 layers of one colour, the widest
    // twice the falloff. The layers in `ink`'s red, green and blue.
    [[nodiscard]] std::size_t shadow_layers(Color ink) const {
        std::size_t count = 0U;
        for (const StrokeStyle& stroke : strokes) {
            if (stroke.cap == StrokeCap::round && stroke.color.red == ink.red && stroke.color.green == ink.green &&
                stroke.color.blue == ink.blue && stroke.color.alpha != 0U) {
                ++count;
            }
        }
        return count;
    }
    // The widest of those layers; 0 when there are none.
    [[nodiscard]] double widest_shadow(Color ink) const {
        double widest = 0.0;
        for (const StrokeStyle& stroke : strokes) {
            if (stroke.cap == StrokeCap::round && stroke.color.red == ink.red && stroke.color.green == ink.green &&
                stroke.color.blue == ink.blue) {
                widest = std::max(widest, stroke.width);
            }
        }
        return widest;
    }
    // Round-capped layers in any colour: the shadow of a theme whose colour
    // the test does not name (dark).
    [[nodiscard]] std::size_t round_layers() const {
        std::size_t count = 0U;
        for (const StrokeStyle& stroke : strokes) {
            if (stroke.cap == StrokeCap::round && stroke.color.alpha != 0U) ++count;
        }
        return count;
    }
    [[nodiscard]] bool lined(Color color) const {
        const bool any = lines_in(color) > 0U;
        return any;
    }
    [[nodiscard]] std::size_t lines_in(Color color) const {
        std::size_t count = 0U;
        for (const Color& line : lines) {
            if (line == color) ++count;
        }
        return count;
    }
    [[nodiscard]] std::optional<std::size_t> text_index(std::string_view text) const {
        for (std::size_t index = 0U; index < texts.size(); ++index) {
            if (texts[index] == text) return index;
        }
        return std::nullopt;
    }

    std::vector<Color> fills{};
    std::vector<Color> text_grounds{};
    std::vector<MaterialDropShadow> shadows{};
    std::vector<Color> lines{};
    std::vector<RasterFace> faces{};
    bool record_faces{true};
    Point offset{};
    std::vector<Point> saved{};
    std::size_t gradients{};
    std::vector<StrokeStyle> strokes{};
    std::vector<std::string> texts{};
    std::vector<Color> text_colours{};
    std::vector<FontSpec> text_fonts{};
};

ThemePackage look_package(std::string_view sheet) {
    const std::string hash = theme_language::package_sha256_hex(theme_language::package_sha256(sheet));
    ThemePackage made{};
    made.manifest = "{\"format\": \"gui-forms-theme/1\", \"name\": \"look\", \"version\": \"1.0.0\", "
                    "\"engine\": \">=0.3\", \"sheet\": {\"path\": \"look.theme.css\", \"sha256\": \"" +
                    hash + "\"}}";
    made.files.push_back(ThemePackageFile{"look.theme.css", std::string(sheet)});
    return made;
}

std::shared_ptr<const Theme> theme_from_sheet(std::string_view text, std::string_view name) {
    ImageRegistry images{};
    const ThemeLibrary library{};
    ThemeCompileOptions options{};
    // Isolate authored changes against the original one-unit divider
    // and 88-unit plane. GUI.Theme already supplies an etched divider.
    options.base = ThemeBase::gui_forms;
    options.controls = stock_control_anatomies();
    const ThemeCompileResult result = compile_theme_package(look_package(text), library, images, options);
    // A literal colour warns that a derived variant cannot remap it (W201);
    // any other finding fails the sheet.
    bool clean = result.succeeded();
    for (const ThemeCompileDiagnostic& diagnostic : result.diagnostics()) {
        if (diagnostic.code == "W201") continue;
        clean = false;
        std::cerr << "  " << diagnostic.code << " " << diagnostic.name << '\n';
    }
    require(clean, name);
    std::shared_ptr<const Theme> theme = result.theme();
    return theme;
}

std::vector<RibbonTabSpec> two_tabs() {
    const std::shared_ptr<Command> paste = std::make_shared<Command>("paste", "Paste");
    std::vector<RibbonTabSpec> tabs;
    RibbonTabSpec home{.stable_id = "home", .text = "&Home"};
    RibbonGroupSpec clipboard{.stable_id = "clipboard", .caption = "Clipboard"};
    clipboard.commands.push_back({.stable_id = "paste", .command = paste, .image = ImageId{5}});
    home.groups.push_back(std::move(clipboard));
    RibbonTabSpec view{.stable_id = "view", .text = "&View"};
    RibbonGroupSpec zoom{.stable_id = "zoom", .caption = "Zoom"};
    zoom.commands.push_back({.stable_id = "zoom-in", .command = std::make_shared<Command>("zoom-in", "Zoom in")});
    view.groups.push_back(std::move(zoom));
    tabs.push_back(std::move(home));
    tabs.push_back(std::move(view));
    return tabs;
}

std::shared_ptr<Ribbon> ribbon_with(std::vector<RibbonTabSpec> tabs) {
    std::shared_ptr<Ribbon> ribbon = make_control<Ribbon>(StableId("ribbon"));
    (*ribbon).set_tabs(std::move(tabs));
    return ribbon;
}

Point centre(Rect bounds) {
    const Point point{bounds.x + bounds.width * 0.5, bounds.y + bounds.height * 0.5};
    return point;
}

bool near(double left, double right) {
    const double difference = left > right ? left - right : right - left;
    return difference < 0.001;
}

constexpr Color rail_blue = Color::rgba(0x93, 0xad, 0xd0);
constexpr Color selected_face = Color::rgba(0xe8, 0xf2, 0xff);
constexpr Color plane_blue = Color::rgba(0xca, 0xde, 0xfb);
constexpr Color selected_ink = Color::rgba(0x17, 0x3f, 0x79);
constexpr Color raised_face = Color::rgba(0x10, 0x20, 0x30);
constexpr Color keyline = Color::rgba(0x49, 0x6c, 0x9f);
constexpr Color shadow_ink = Color::rgba(24, 56, 97);

// Defect 1: the rail, the tabs, their labels and the plane take the rules
// naming them.
void test_parts_are_keyed() {
    const std::shared_ptr<const Theme> theme = theme_from_sheet(
        "ribbon::part(tab-rail) { background: #93add0; border: none; box-shadow: none; }\n"
        "ribbon::part(tab):state(selected) { background: #e8f2ff; border: none; box-shadow: none; }\n"
        "ribbon::part(tab-label):state(selected) { color: #173f79; }\n"
        "ribbon::part(command-plane) { background: #cadefb; border: none; box-shadow: none; }\n",
        "the keyed-parts sheet compiles cleanly");
    std::shared_ptr<Ribbon> ribbon = ribbon_with(two_tabs());
    (*ribbon).set_theme_override(theme);
    Window window(ribbon, {700.0, 130.0});
    window.perform_layout();
    LookPainter painter;
    static_cast<void>(window.paint(painter, {0.0, 0.0, 700.0, 130.0}));
    require(painter.filled(rail_blue), "the tab rail takes its rule");
    require(painter.filled(selected_face), "the selected tab takes its state's rule");
    require(painter.filled(plane_blue), "the command plane takes its rule");
    const std::optional<std::size_t> home = painter.text_index("Home");
    const std::optional<std::size_t> view = painter.text_index("View");
    require(home && view && painter.text_colours[*home] == selected_ink && !(painter.text_colours[*view] == selected_ink),
            "the selected tab's label takes its state's ink, the other tab's does not");
    require(home && view && *view < *home, "the selected tab paints after the others, over the plane's edge");
}

// Defect 2: a face a theme authors stands at rest over the built-in flat
// face.
void test_authored_face_at_rest() {
    const std::shared_ptr<const Theme> theme = theme_from_sheet(
        "ribbon::part(command-face) { background-color: #102030; border: none; }\n",
        "the raised-face sheet compiles cleanly");
    std::shared_ptr<Ribbon> ribbon = ribbon_with(two_tabs());
    (*ribbon).set_theme_override(theme);
    Window window(ribbon, {700.0, 130.0});
    window.perform_layout();
    LookPainter painter;
    static_cast<void>(window.paint(painter, {0.0, 0.0, 700.0, 130.0}));
    require(painter.filled(raised_face), "an authored command face paints at rest");
    std::shared_ptr<Ribbon> stock = ribbon_with(two_tabs());
    Window plain(stock, {700.0, 130.0});
    plain.perform_layout();
    LookPainter flat;
    static_cast<void>(plain.paint(flat, {0.0, 0.0, 700.0, 130.0}));
    require(!flat.filled(raised_face), "without the rule the face stays the stock flat face");
}

// Defects 3, 5 and 6: the tab row's metrics, the selected tab's rise and
// join, authored widths and per-state label fonts.
void test_theme_metrics() {
    const std::shared_ptr<const Theme> theme = theme_from_sheet(
        "ribbon::part(tab-rail) { height: 27px; }\n"
        "ribbon::part(command-plane) { height: 116px; }\n"
        "ribbon::part(application-button) { min-width: 61px; }\n"
        "ribbon::part(tab) { gap: 3px; padding-inline: 10px; min-width: 40px; margin-top: 3px; }\n"
        "ribbon::part(tab):state(selected) { margin-top: 0; margin-bottom: -2px; }\n"
        "ribbon::part(tab-label):state(selected) { font-weight: bold; font-size: 1.5em; }\n",
        "the metrics sheet compiles cleanly");
    std::vector<RibbonTabSpec> tabs = two_tabs();
    tabs[1].width.set(63.0);
    std::shared_ptr<Ribbon> ribbon = ribbon_with(std::move(tabs));
    (*ribbon).set_theme_override(theme);
    Window window(ribbon, {700.0, 200.0});
    window.perform_layout();
    require(near((*ribbon).measure({700.0, 400.0}).height, 27.0 + 116.0),
            "the rail's and the plane's heights come from the theme");
    const Ribbon::Parts parts = (*ribbon).parts();
    require(near(parts.application_button.bounds.width, 61.0) || parts.application_button.bounds.width > 61.0,
            "the File tab is at least the theme's minimum width");
    require(near(parts.command_plane.bounds.y, 27.0) && near(parts.command_plane.bounds.height, 116.0),
            "the plane starts under the themed rail");
    const std::vector<Ribbon::Tab> realized = (*ribbon).realized_tabs();
    require(realized.size() == 2U, "both tabs are realized");
    if (realized.size() != 2U) return;
    const Rect home = realized[0].parts.tab.bounds;
    const Rect view = realized[1].parts.tab.bounds;
    require(near(home.y, 0.0) && near(home.height, 29.0),
            "the selected tab stands to the rail's top and runs two units into the plane");
    require(near(view.y, 3.0) && near(view.height, 24.0), "a tab at rest sits three units below the rail's top");
    require(near(view.width, 63.0), "an authored tab width is kept");
    require(near(view.x - (home.x + home.width), 3.0), "the tabs keep the theme's gap");
    require(home.width >= 40.0, "a tab is at least the theme's minimum width");
    LookPainter painter;
    static_cast<void>(window.paint(painter, {0.0, 0.0, 700.0, 200.0}));
    const std::optional<std::size_t> home_label = painter.text_index("Home");
    const std::optional<std::size_t> view_label = painter.text_index("View");
    require(home_label && view_label &&
                painter.text_fonts[*home_label].size > painter.text_fonts[*view_label].size &&
                painter.text_fonts[*home_label].weight > painter.text_fonts[*view_label].weight,
            "the selected tab's label takes its state's larger, bolder font");
    // Selecting the other tab moves neither tab sideways: widths hold the
    // wider of the two fonts.
    (*ribbon).selected_tab = stxlib::Optional<std::size_t>::of(1U);
    window.perform_layout();
    const std::vector<Ribbon::Tab> after = (*ribbon).realized_tabs();
    require(after.size() == 2U && near(after[0].parts.tab.bounds.x, home.x) &&
                near(after[0].parts.tab.bounds.width, home.width) && near(after[1].parts.tab.bounds.x, view.x) &&
                near(after[0].parts.tab.bounds.y, 3.0) && near(after[1].parts.tab.bounds.y, 0.0),
            "selection raises the other tab without moving either sideways");
}

// A compact target minimum changes the large stack and each hosted
// row together. The ordinary pitch remains in use without a declaration.
void test_command_minimum_and_text_shadow() {
    const std::shared_ptr<const Theme> theme = theme_from_sheet(
        "ribbon::part(command-face) { min-height: 24px; }\n"
        "ribbon::part(tab-label):state(selected) { color: #173f79; text-shadow: 0 1px 0 #7196bf spread(2px); }\n",
        "a command minimum and a selected label shadow compile");
    std::vector<RibbonTabSpec> tabs = two_tabs();
    RibbonGroupSpec& group = tabs.front().groups.front();
    group.commands.push_back({.stable_id = "copy", .size = RibbonCommandSize::compact,
                              .command = std::make_shared<Command>("copy", "Copy")});
    group.commands.push_back({.stable_id = "cut", .size = RibbonCommandSize::compact,
                              .command = std::make_shared<Command>("cut", "Cut")});
    std::shared_ptr<Ribbon> ribbon = ribbon_with(std::move(tabs));
    (*ribbon).set_theme_override(theme);
    Window window(ribbon, {700.0, 200.0});
    window.perform_layout();
    const std::vector<Ribbon::CommandItem> commands = (*ribbon).realized_commands();
    require(commands.size() == 3U, "all three ribbon targets are present");
    if (commands.size() != 3U) return;
    const Rect large = commands[0].parts.command_face.bounds;
    const Rect copy = commands[1].parts.command_face.bounds;
    const Rect cut = commands[2].parts.command_face.bounds;
    require(near(large.height, 72.0) && near(copy.height, 24.0) && near(cut.y, copy.bottom()),
            "adjacent commands and the large control use the same pitch");
    LookPainter painter;
    static_cast<void>(window.paint(painter, {0.0, 0.0, 700.0, 200.0}));
    const std::optional<std::size_t> home = painter.text_index("Home");
    const MaterialDropShadow expected{.offset = {0.0, 1.0}, .blur_radius = 0.0,
                                      .color = Color::rgba(0x71, 0x96, 0xbf)};
    require(home && std::count(painter.texts.begin(), painter.texts.end(), "Home") == 1 &&
                painter.text_colours[*home] == selected_ink && painter.shadows.size() == 1U &&
                painter.shadows.front() == expected,
            "the selected label casts its own shadow from a single recorded glyph run");
    require(std::count(painter.texts.begin(), painter.texts.end(), "View") == 1,
            "a named shadow leaves the other tab alone");
    const VisualInspectionSnapshot inspected = window.visual_inspection_snapshot(VisualInspectionOptions{});
    const std::string json = inspected.to_json();
    require(json.find("\"shadow_spread\":2") != std::string::npos, "the glyph spread reaches the recorded group");
    PresentationOverrides forced{};
    forced.high_contrast.set(true);
    window.set_presentation_overrides(forced);
    window.perform_layout();
    LookPainter high;
    static_cast<void>(window.paint(high, {0.0, 0.0, 700.0, 200.0}));
    const std::optional<std::size_t> selected = high.text_index("Home");
    require(selected && high.shadows.empty() && std::count(high.texts.begin(), high.texts.end(), "Home") == 1 &&
                high.text_grounds[*selected] != high.text_colours[*selected],
            "forced colours keep the selected tab legible and drop its shadow");
}

// Plan Paint's soft fold (2026-11-17): a theme widens the group divider
// with min-width, so an etched divider's shade and light lines both fit; the
// group reserves the width, and the divider sits on whole units.
void test_divider_width() {
    std::shared_ptr<Ribbon> stock = ribbon_with(two_tabs());
    Window stock_window(stock, {700.0, 200.0});
    stock_window.set_theme(gui_forms_theme());
    stock_window.perform_layout();
    const std::vector<Ribbon::Group> stock_groups = (*stock).realized_groups();
    require(!stock_groups.empty() && near(stock_groups[0].parts.group_divider.bounds.width, 1.0),
            "without a rule the divider keeps its stock unit");
    const std::shared_ptr<const Theme> theme = theme_from_sheet(
        "ribbon::part(group-divider) { min-width: 2px; }\n", "the divider sheet compiles cleanly");
    std::shared_ptr<Ribbon> ribbon = ribbon_with(two_tabs());
    (*ribbon).set_theme_override(theme);
    Window window(ribbon, {700.0, 200.0});
    window.perform_layout();
    const std::vector<Ribbon::Group> groups = (*ribbon).realized_groups();
    require(!groups.empty(), "the themed ribbon realizes its group");
    if (groups.empty() || stock_groups.empty()) return;
    const Rect divider = groups[0].parts.group_divider.bounds;
    const Rect region = groups[0].parts.group_region.bounds;
    require(near(divider.width, 2.0), "the divider takes the theme's width");
    require(near(divider.x, std::floor(divider.x)) && divider.x + divider.width <= region.x + region.width + 0.001,
            "the divider starts on a whole unit inside its group");
    require(near(region.width, stock_groups[0].parts.group_region.bounds.width + 1.0),
            "the group reserves the wider divider");
}

// The owner's tab capabilities: the folder taper, the lip and the edge
// shadow paint where a theme turns them on. The lip stays a capability that
// neither the stock theme nor Plan Paint uses (the owner's folder
// correction, 2026-11-09).
void test_tab_shapes() {
    const std::shared_ptr<const Theme> theme = theme_from_sheet(
        "ribbon::part(tab) { taper: 4px #496c9f; }\n"
        "ribbon::part(tab):state(selected) { flare: 3px #e8f2ff; edge-shadow: 5px rgba(24, 56, 97, 0.30); }\n",
        "the shapes sheet compiles cleanly");
    std::shared_ptr<Ribbon> ribbon = ribbon_with(two_tabs());
    (*ribbon).set_theme_override(theme);
    Window window(ribbon, {700.0, 115.0});
    window.perform_layout();
    LookPainter painter;
    static_cast<void>(window.paint(painter, {0.0, 0.0, 700.0, 115.0}));
    require(painter.lined(keyline), "a tapered tab draws its slanted edge in the taper colour");
    require(painter.filled(selected_face), "the selected tab's lip fills in the flare colour");
    require(painter.shadow_layers(shadow_ink) >= 16U,
            "the edge shadow falls off from its colour beyond the trailing edge");
}

// Defect 4: a disabled tab shows disabled and cannot be selected.
void test_disabled_tab() {
    std::vector<RibbonTabSpec> tabs = two_tabs();
    tabs[1].enabled = false;
    std::shared_ptr<Ribbon> ribbon = ribbon_with(std::move(tabs));
    Window window(ribbon, {700.0, 115.0});
    window.perform_layout();
    std::vector<Ribbon::Tab> realized = (*ribbon).realized_tabs();
    require(realized.size() == 2U && realized[1].states.disabled && !realized[0].states.disabled,
            "a disabled tab is realized in the disabled state");
    if (realized.size() != 2U) return;
    const Point view = centre(realized[1].parts.tab.bounds);
    static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, view}));
    static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, view}));
    require((*ribbon).selected_tab.read() == stxlib::Optional<std::size_t>::of(0U), "a click on a disabled tab selects nothing");
    require(!(*ribbon).on_semantic_child_action("ribbon.tab.view", SemanticAction::select, {}) &&
                (*ribbon).selected_tab.read() == stxlib::Optional<std::size_t>::of(0U),
            "accessibility cannot select a disabled tab");
    bool refused = false;
    try {
        (*ribbon).selected_tab = stxlib::Optional<std::size_t>::of(1U);
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused && (*ribbon).selected_tab.read() == stxlib::Optional<std::size_t>::of(0U),
            "the application cannot select a disabled tab");
    const std::vector<SemanticNode> nodes = (*ribbon).semantic_virtual_children();
    require(nodes.size() >= 2U && nodes[1].children.size() == 2U &&
                !has_semantic_state(nodes[1].children[1].states, SemanticState::enabled) &&
                nodes[1].children[1].actions.empty() &&
                has_semantic_state(nodes[1].children[0].states, SemanticState::enabled),
            "a disabled tab is published neither enabled nor actionable");
    std::vector<RibbonTabSpec> first_disabled = two_tabs();
    first_disabled[0].enabled = false;
    std::shared_ptr<Ribbon> other = ribbon_with(std::move(first_disabled));
    require((*other).selected_tab.read() == stxlib::Optional<std::size_t>::of(1U), "the selection falls back past a disabled first tab");
}

// Defect 7: selection on release, as an option; on the press by default.
void test_release_activation() {
    std::shared_ptr<Ribbon> ribbon = ribbon_with(two_tabs());
    Window window(ribbon, {700.0, 115.0});
    window.perform_layout();
    const std::vector<Ribbon::Tab> realized = (*ribbon).realized_tabs();
    require(realized.size() == 2U, "both tabs are realized");
    if (realized.size() != 2U) return;
    const Point home = centre(realized[0].parts.tab.bounds);
    const Point view = centre(realized[1].parts.tab.bounds);
    require(!(*ribbon).tabs_activate_on_release.read(), "tabs select on the press by default");
    static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, view}));
    require((*ribbon).selected_tab.read() == stxlib::Optional<std::size_t>::of(1U), "by default the press selects");
    static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, view}));
    (*ribbon).tabs_activate_on_release = true;
    static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, home}));
    require((*ribbon).selected_tab.read() == stxlib::Optional<std::size_t>::of(1U), "on release, the press alone selects nothing");
    static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, home}));
    require((*ribbon).selected_tab.read() == stxlib::Optional<std::size_t>::of(0U), "the release over the pressed tab selects it");
    static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, view}));
    static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, home}));
    require((*ribbon).selected_tab.read() == stxlib::Optional<std::size_t>::of(0U) && !(*ribbon).minimized.read(),
            "a release over another tab selects nothing");
}

// An authored width outside (0, maximum_tab_width] is refused.
void test_width_refusals() {
    std::vector<RibbonTabSpec> zero = two_tabs();
    zero[0].width.set(0.0);
    std::vector<RibbonTabSpec> wide = two_tabs();
    wide[0].width.set(Ribbon::maximum_tab_width + 1.0);
    std::shared_ptr<Ribbon> ribbon = make_control<Ribbon>(StableId("ribbon"));
    bool zero_refused = false;
    try {
        (*ribbon).set_tabs(std::move(zero));
    } catch (const std::invalid_argument&) {
        zero_refused = true;
    }
    bool wide_refused = false;
    try {
        (*ribbon).set_tabs(std::move(wide));
    } catch (const std::invalid_argument&) {
        wide_refused = true;
    }
    require(zero_refused && wide_refused, "a tab width outside (0, maximum_tab_width] is refused");
}

// Plan Paint's package (themes/plan-paint/plan-paint.theme.css at 5520a92,
// the tab row) with the look integration's capabilities turned on, as the
// ledger's snippet gives them: it compiles cleanly, and reproduces the
// reference's row: 27 units of rail, a 116-unit plane, tabs three units
// apart, the selected tab joining the plane.
void test_plan_paint_package() {
    const std::shared_ptr<const Theme> theme = theme_from_sheet(
        "ribbon::part(tab-rail) { background-color: #9bb5d8; height: 27px; }\n"
        "ribbon::part(tab) {\n"
        "  background-color: #9bb6da;\n"
        "  background-image: linear-gradient(to bottom, rgba(34, 70, 116, 0.15) 0%, rgba(0, 0, 0, 0) 72%);\n"
        "  border: 0 solid transparent;\n"
        "  border-top-left-radius: 4px;\n"
        "  border-top-right-radius: 4px;\n"
        "  border-bottom-left-radius: 0;\n"
        "  border-bottom-right-radius: 0;\n"
        "  box-shadow: 2px 0 0 #496c9f, 3px 1px 2px rgba(24, 56, 97, 0.22), inset 0 1px 0 rgba(255, 255, 255, 0.49);\n"
        "  gap: 3px;\n"
        "  margin-top: 3px;\n"
        "  taper: 4px #496c9f;\n"
        "  edge-shadow: 5px rgba(24, 56, 97, 0.3);\n"
        "}\n"
        "ribbon::part(tab):hover { background-color: #acc6e7; }\n"
        "ribbon::part(tab):state(selected) {\n"
        "  background-color: #e8f2ff;\n"
        "  background-image: linear-gradient(to bottom, rgba(255, 255, 255, 0.57) 0%, rgba(0, 0, 0, 0) 72%);\n"
        "  box-shadow: 2px 0 0 #496c9f, 3px 1px 2px rgba(24, 56, 97, 0.22), inset 0 1px 0 #ffffff;\n"
        "  margin-top: 0;\n"
        "  margin-bottom: -2px;\n"
        "}\n"
        "ribbon::part(tab):disabled { background-color: #b9c4d2; }\n"
        "ribbon::part(tab-label) { color: #153765; }\n"
        "ribbon::part(tab-label):state(selected) { color: #173f79; font-weight: bold; font-size: 1.08em; }\n"
        "ribbon::part(application-button) {\n"
        "  background-image: linear-gradient(to bottom, #528be0 0%, #173f88 100%);\n"
        "  border: 0 solid transparent;\n"
        "  border-radius: 0;\n"
        "  box-shadow: none;\n"
        "  min-width: 61px;\n"
        "}\n"
        "ribbon::part(command-plane) {\n"
        "  background-image: linear-gradient(to bottom, #e8f2ff 0%, #cadefb 28%, #a5c4f1 62%, #769fdf 100%);\n"
        "  border-top: 1px solid #abc0d8;\n"
        "  border-bottom: 1px solid #91acca;\n"
        "  border-left: 0 solid transparent;\n"
        "  border-right: 0 solid transparent;\n"
        "  border-radius: 0;\n"
        "  box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.88), inset 0 -1px 0 rgba(245, 251, 255, 0.82);\n"
        "  height: 116px;\n"
        "}\n",
        "Plan Paint's package compiles cleanly with the tab capabilities");
    std::vector<RibbonTabSpec> tabs = two_tabs();
    tabs[0].width.set(63.0);
    tabs[1].width.set(100.0);
    std::shared_ptr<Ribbon> ribbon = ribbon_with(std::move(tabs));
    (*ribbon).set_theme_override(theme);
    Window window(ribbon, {700.0, 200.0});
    window.perform_layout();
    const std::vector<Ribbon::Tab> realized = (*ribbon).realized_tabs();
    require(realized.size() == 2U && near(realized[0].parts.tab.bounds.width, 63.0) &&
                near(realized[1].parts.tab.bounds.width, 100.0) && near(realized[0].parts.tab.bounds.height, 29.0) &&
                near(realized[1].parts.tab.bounds.x - (realized[0].parts.tab.bounds.x + 63.0), 3.0),
            "Plan Paint's row: authored widths, three units apart, the selected tab joining the plane");
    require(near((*ribbon).measure({700.0, 400.0}).height, 27.0 + 116.0), "Plan Paint's rail and plane heights");
    LookPainter painter;
    static_cast<void>(window.paint(painter, {0.0, 0.0, 700.0, 200.0}));
    // Each tab's shadow: 16 layers, the widest twice Plan Paint's 5px falloff.
    require(painter.lined(keyline) && painter.shadow_layers(shadow_ink) == 16U * realized.size() &&
                near(painter.widest_shadow(shadow_ink), 10.0),
            "Plan Paint's tabs draw their folder edges and shadow");
}

// The default theme draws the rendering reference's tab row (§4): a
// 27-unit rail, the tabs three units down, the selected one at the top
// running one unit into the plane, its label in #173F79; every tab, the
// selected one too, tapers on its right in the keyline and casts a shadow
// onto the next (the owner's folder correction, 2026-11-09).
void test_default_theme_row() {
    std::shared_ptr<Ribbon> ribbon = ribbon_with(two_tabs());
    (*ribbon).set_theme_override(gui_forms_theme());
    Window window(ribbon, {700.0, 200.0});
    window.perform_layout();
    const std::vector<Ribbon::Tab> realized = (*ribbon).realized_tabs();
    require(realized.size() == 2U && near(realized[0].parts.tab.bounds.y, 0.0) &&
                near(realized[0].parts.tab.bounds.height, 28.0) && near(realized[1].parts.tab.bounds.y, 3.0) &&
                near(realized[1].parts.tab.bounds.height, 24.0),
            "the default theme raises the selected tab into the plane");
    require(near((*ribbon).parts().command_plane.bounds.y, 27.0), "the default theme's rail is 27 units");
    LookPainter painter;
    static_cast<void>(window.paint(painter, {0.0, 0.0, 700.0, 200.0}));
    const std::optional<std::size_t> home = painter.text_index("Home");
    require(home && painter.text_colours[*home] == selected_ink, "the selected label is the reference's ink");
    require(painter.lines_in(keyline) >= realized.size(), "every tab draws its tapered folder edge");
    require(painter.shadow_layers(shadow_ink) >= 16U * realized.size(),
            "every tab's shadow falls off beyond its tapered edge");
}

// Plan Paint's tool tab (finding 2 on its 7c9c931 build): a tab in one
// application mode with an authored width of 142, relabelled through
// set_tabs and selected through the selected_tab property, with no class
// and no variant, is a selected ribbon tab like any other. The theme gives
// it the folder taper in the selected state, and it paints as the selected
// folder (its keyline, its label in the selected ink), never under the
// menu-item family's selection plate (#CFE2FA): its hover layer takes only
// the states a hover reads, so the plate cannot arrive through the layer's
// built-in fallback. In the default theme and in Plan Paint's sheet
// (the tab row of themes/plan-paint/plan-paint.theme.css at f517790).
constexpr Color selection_plate = Color::rgba(0xcf, 0xe2, 0xfa);

std::vector<RibbonTabSpec> tool_tabs(std::string_view tool_label) {
    std::vector<RibbonTabSpec> tabs = two_tabs();
    tabs[0].width.set(61.0);
    tabs[1].width.set(63.0);
    RibbonTabSpec tool{.stable_id = "tool-tab", .text = std::string(tool_label)};
    tool.modes = 1U;
    tool.width.set(142.0);
    RibbonGroupSpec settings{.stable_id = "tool-settings", .caption = "Tool settings"};
    settings.commands.push_back(
        {.stable_id = "tool-size", .command = std::make_shared<Command>("tool-size", "Size")});
    tool.groups.push_back(std::move(settings));
    tabs.push_back(std::move(tool));
    return tabs;
}

void check_selected_tool_tab(const std::shared_ptr<const Theme>& theme, std::string_view where) {
    const std::string name(where);
    std::shared_ptr<Ribbon> ribbon = ribbon_with(tool_tabs("Tool"));
    (*ribbon).set_theme_override(theme);
    (*ribbon).application_modes = 1U;
    Window window(ribbon, {700.0, 200.0});
    window.perform_layout();
    (*ribbon).set_tabs(tool_tabs("Pencil"));
    (*ribbon).selected_tab = stxlib::Optional<std::size_t>::of(2U);
    window.perform_layout();
    require((*ribbon).selected_tab.read() == stxlib::Optional<std::size_t>::of(2U), name + ": the tool tab is selected");
    AnatomyStateSet selected;
    selected.insert(AnatomyState::selected);
    const ResolvedControlRecipe resolved = (*ribbon).effective_theme().resolve(
        *ribbon, ControlVisualRole::menu_item, part_visual_context(*ribbon, selected), selected, "tab");
    require(resolved.recipe().part_metrics.taper > 0.0, name + ": the selected tool tab takes the folder taper");
    const std::vector<Ribbon::Tab> realized = (*ribbon).realized_tabs();
    require(realized.size() == 3U && near(realized[2].parts.tab.bounds.width, 142.0),
            name + ": the tool tab keeps its authored width");
    LookPainter painter;
    static_cast<void>(window.paint(painter, {0.0, 0.0, 700.0, 200.0}));
    const std::optional<std::size_t> label = painter.text_index("Pencil");
    require(label && painter.text_colours[*label] == selected_ink, name + ": the relabelled tab's label is selected");
    require(painter.lines_in(keyline) >= 3U, name + ": every tab, the selected tool tab too, draws its folder edge");
    require(!painter.filled_rgb(selection_plate), name + ": no selection plate covers the selected tool tab");
}

// The owner's steps for the Pencil tab (2026-11-17, on Plan Paint ce06a7a
// over SDK 31b48906e): select the Pencil tab, then hover that same
// selected tab. The tab shows flat with a rectangular outline over it,
// while hovering another selected tab looks right. A probe of those steps
// in Plan Paint's sheet: the hovered selected tool tab (authored width 142)
// must paint as the hovered selected Home tab does: never under the
// menu-item family's hot plate (white to #D5E9FA in #488BC4, the built-in
// recipe of the tab's hover layer wherever the engine draws no rise) or
// its selection plate, and with no primitive refused. Unverified: run
// without a build, so whether it fails before a fix is not known.
constexpr Color menu_item_hot_plate = Color::rgba(0xd5, 0xe9, 0xfa);

// The test's frame clock: the hover's rise (ribbon_rise, 75 ms) runs on
// it, so the check can step past it and paint the settled face.
class ManualTime final : public MotionTimeSource {
public:
    [[nodiscard]] FrameTime now() const noexcept override { return time; }
    FrameTime time{std::chrono::seconds(1000)};
};

// Whether a drawn raster lies within `tab` (logical, one unit of slack for
// outsets and taper) and is a flat fill with an outline: nearly every pixel
// covered, the commonest colour over most of the inside, and a ring of
// another colour. The owner saw that on the hovered selected Pencil tab at
// display scale 2 (2026-11-17); the dithered rise covers a fraction of its
// dots and has no ring.
bool flat_outlined_face_over(const LookPainter& painter, Rect tab) {
    for (const RasterFace& face : painter.faces) {
        const bool within = face.bounds.x >= tab.x - 12.0 && face.bounds.y >= tab.y - 12.0 &&
                            face.bounds.x + face.bounds.width <= tab.x + tab.width + 12.0 &&
                            face.bounds.y + face.bounds.height <= tab.y + tab.height + 12.0;
        const bool large = face.bounds.width >= tab.width * 0.5 && face.bounds.height >= tab.height * 0.5;
        if (!within || !large) continue;
        const bool flat = face.covered >= 0.9 && face.dominant >= 0.6 && face.rim >= 0.8;
        if (flat) {
            std::cerr << "  flat face " << face.extent.width << "x" << face.extent.height << " covered "
                      << face.covered << " dominant " << face.dominant << " rim " << face.rim << '\n';
            return true;
        }
    }
    return false;
}

// Plan Paint's selected tool tab, clicked and then hovered as the owner
// does (2026-11-17), at display `scale`, painted once the hover's rise has
// settled: no menu-item hot plate, no selection plate, no refused
// primitive or built-in fallback, and no flat outlined face over the tab.
void check_hovered_selected_tab(const std::shared_ptr<const Theme>& theme, std::size_t tab, double scale,
                                std::string_view where) {
    const std::string name = std::string(where) + " at scale " + std::to_string(scale);
    std::shared_ptr<Ribbon> ribbon = ribbon_with(tool_tabs("Tool"));
    (*ribbon).set_theme_override(theme);
    (*ribbon).application_modes = 1U;
    Window window(ribbon, {700.0, 200.0});
    ManualTime time{};
    window.motion_clock().set_time_source(&time);
    window.set_scale(scale);
    window.perform_layout();
    (*ribbon).set_tabs(tool_tabs("Pencil"));
    window.perform_layout();
    const std::vector<Ribbon::Tab> before = (*ribbon).realized_tabs();
    require(before.size() == 3U, name + ": three tabs are realized");
    if (before.size() != 3U) return;
    // Select it with a click, as the owner does, then hover it.
    const Point press = centre(before[tab].parts.tab.bounds);
    static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, press}));
    static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, press}));
    window.perform_layout();
    require((*ribbon).selected_tab.read() == stxlib::Optional<std::size_t>::of(tab), name + ": the click selects the tab");
    const Rect hovered = (*ribbon).realized_tabs()[tab].parts.tab.bounds;
    static_cast<void>(window.dispatch_pointer({PointerAction::move, PointerButton::none, centre(hovered)}));
    window.perform_layout();
    // Run 16 ms frames well past the rise, painting what each damages.
    LookPainter frames;
    frames.record_faces = false;
    for (int frame = 0; frame < 40; ++frame) {
        time.time += std::chrono::milliseconds(16);
        static_cast<void>(window.poll_frame_schedule(time.time));
        window.perform_layout();
        const DamageRegion damage = window.take_damage();
        if (!damage.empty()) static_cast<void>(window.paint(frames, damage.bounds()));
    }
    LookPainter painter;
    static_cast<void>(window.paint(painter, {0.0, 0.0, 700.0, 200.0}));
    require(!painter.filled_rgb(menu_item_hot_plate), name + ": no menu-item hot plate covers the hovered selected tab");
    require(!painter.filled_rgb(selection_plate), name + ": no selection plate covers the hovered selected tab");
    require(!flat_outlined_face_over(painter, hovered), name + ": no flat outlined face covers the hovered selected tab");
    const MetricsSnapshot metrics = window.metrics_snapshot();
    require(metrics.engine_primitive_refusals == 0U, name + ": no primitive is refused while the selected tab is hovered");
    require(metrics.engine_built_in_fallbacks == 0U && metrics.engine_raster_failures == 0U,
            name + ": every part bakes through its rule, none falls back to the built-in recipe");
}

void test_selected_tool_tab() {
    check_selected_tool_tab(gui_forms_theme(), "default theme");
    const std::shared_ptr<const Theme> plan_paint = theme_from_sheet(
        "ribbon::part(tab-rail) { background-color: #9bb5d8; height: 27px; }\n"
        "ribbon::part(tab) {\n"
        "  background-color: #9bb6da;\n"
        "  background-image: linear-gradient(to bottom, rgba(34, 70, 116, 0.15) 0%, rgba(0, 0, 0, 0) 72%);\n"
        "  border: 0 solid transparent;\n"
        "  border-top-left-radius: 4px;\n"
        "  border-top-right-radius: 4px;\n"
        "  border-bottom-left-radius: 0;\n"
        "  border-bottom-right-radius: 0;\n"
        "  box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.49);\n"
        "  gap: -4px;\n"
        "  margin-top: 3px;\n"
        "  taper: 4px #496c9f;\n"
        "  edge-shadow: 9px rgba(24, 56, 97, 0.45);\n"
        "}\n"
        "ribbon::part(tab):hover { background-color: #acc6e7; }\n"
        "ribbon::part(tab):state(selected) {\n"
        "  background-color: #e8f2ff;\n"
        "  background-image: linear-gradient(to bottom, rgba(255, 255, 255, 0.57) 0%, rgba(0, 0, 0, 0) 72%);\n"
        "  box-shadow: inset 0 1px 0 #ffffff;\n"
        "  margin-top: 0;\n"
        "  margin-bottom: -2px;\n"
        "}\n"
        "ribbon::part(tab):disabled { background-color: #b9c4d2; }\n"
        "ribbon::part(tab-label):state(selected) { color: #173f79; font-weight: bold; font-size: 1.08em; }\n"
        "ribbon::part(command-plane) { height: 88px; }\n",
        "Plan Paint's current tab row compiles cleanly");
    check_selected_tool_tab(plan_paint, "Plan Paint's sheet");
    // Plan Paint's interface hue (Settings, theme hue) tints the sheet's
    // colours; the owner's capture was mint. Hand-tinted to about hue 160:
    // the fault is in the plan's budget, not the colours, so any tint fails
    // or passes with the blue sheet.
    const std::shared_ptr<const Theme> plan_paint_mint = theme_from_sheet(
        "ribbon::part(tab-rail) { background-color: #9bd8c4; height: 27px; }\n"
        "ribbon::part(tab) {\n"
        "  background-color: #9bdac6;\n"
        "  background-image: linear-gradient(to bottom, rgba(34, 116, 92, 0.15) 0%, rgba(0, 0, 0, 0) 72%);\n"
        "  border: 0 solid transparent;\n"
        "  border-top-left-radius: 4px;\n"
        "  border-top-right-radius: 4px;\n"
        "  border-bottom-left-radius: 0;\n"
        "  border-bottom-right-radius: 0;\n"
        "  box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.49);\n"
        "  gap: -4px;\n"
        "  margin-top: 3px;\n"
        "  taper: 4px #49a083;\n"
        "  edge-shadow: 9px rgba(24, 97, 74, 0.45);\n"
        "}\n"
        "ribbon::part(tab):hover { background-color: #ace7d3; }\n"
        "ribbon::part(tab):state(selected) {\n"
        "  background-color: #e8fff6;\n"
        "  background-image: linear-gradient(to bottom, rgba(255, 255, 255, 0.57) 0%, rgba(0, 0, 0, 0) 72%);\n"
        "  box-shadow: inset 0 1px 0 #ffffff;\n"
        "  margin-top: 0;\n"
        "  margin-bottom: -2px;\n"
        "}\n"
        "ribbon::part(tab):disabled { background-color: #b9d2c9; }\n"
        "ribbon::part(tab-label):state(selected) { color: #177954; font-weight: bold; font-size: 1.08em; }\n"
        "ribbon::part(command-plane) { height: 88px; }\n",
        "Plan Paint's tab row in a mint interface hue compiles cleanly");
    const double scales[] = {1.0, 2.0};
    for (const double scale : scales) {
        check_hovered_selected_tab(plan_paint_mint, 0U, scale, "Plan Paint's mint sheet, the selected Home tab hovered");
        check_hovered_selected_tab(plan_paint_mint, 1U, scale, "Plan Paint's mint sheet, the selected View tab hovered");
        check_hovered_selected_tab(plan_paint_mint, 2U, scale, "Plan Paint's mint sheet, the selected Pencil tab hovered");
    }
    check_hovered_selected_tab(plan_paint, 1U, 1.0, "Plan Paint's sheet, the selected View tab hovered");
    check_hovered_selected_tab(plan_paint, 1U, 2.0, "Plan Paint's sheet, the selected View tab hovered");
    check_hovered_selected_tab(plan_paint, 0U, 1.0, "Plan Paint's sheet, the selected Home tab hovered");
    check_hovered_selected_tab(plan_paint, 2U, 1.0, "Plan Paint's sheet, the selected Pencil tab hovered");
    check_hovered_selected_tab(plan_paint, 0U, 2.0, "Plan Paint's sheet, the selected Home tab hovered");
    check_hovered_selected_tab(plan_paint, 2U, 2.0, "Plan Paint's sheet, the selected Pencil tab hovered");
}

// The folders stack (owner, 2026-11-09): in the default theme each tab
// overlaps the next by its five-unit taper, never File; the selected tab
// lies over both neighbours and takes the pointer there, and otherwise the
// left tab, on top, does. A deep negative gap stops at half the narrower
// tab, so every tab keeps a face to click.
void test_overlapping_tabs() {
    std::shared_ptr<Ribbon> ribbon = ribbon_with(two_tabs());
    (*ribbon).set_theme_override(gui_forms_theme());
    Window window(ribbon, {700.0, 200.0});
    window.perform_layout();
    const std::vector<Ribbon::Tab> realized = (*ribbon).realized_tabs();
    require(realized.size() == 2U, "both tabs are realized");
    if (realized.size() != 2U) return;
    const Rect file = (*ribbon).parts().application_button.bounds;
    const Rect home = realized[0].parts.tab.bounds;
    const Rect view = realized[1].parts.tab.bounds;
    require(home.x >= file.x + file.width, "File never overlaps the first tab");
    require(near(view.x, home.x + home.width - 5.0), "each tab overlaps the next by the five-unit taper");
    const Point shared{view.x + 2.0, view.y + view.height * 0.5};
    static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, centre(view)}));
    static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, centre(view)}));
    require((*ribbon).selected_tab.read() == stxlib::Optional<std::size_t>::of(1U), "the second tab is selected");
    static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, shared}));
    static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, shared}));
    require((*ribbon).selected_tab.read() == stxlib::Optional<std::size_t>::of(1U), "the selected tab lies over its left neighbour");
    static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, centre(home)}));
    static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, centre(home)}));
    window.perform_layout();
    const Rect raised = (*ribbon).realized_tabs()[1].parts.tab.bounds;
    const Point overlap{raised.x + 2.0, raised.y + raised.height * 0.5};
    static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, overlap}));
    static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, overlap}));
    require((*ribbon).selected_tab.read() == stxlib::Optional<std::size_t>::of(0U), "otherwise the left tab is on top where they overlap");
    LookPainter painter;
    static_cast<void>(window.paint(painter, {0.0, 0.0, 700.0, 200.0}));
    require(painter.shadow_layers(shadow_ink) >= 16U, "the upper tab casts its shadow onto the next");
    const std::shared_ptr<const Theme> deep = theme_from_sheet("ribbon::part(tab) { gap: -64px; }",
                                                               "a deep negative gap compiles cleanly");
    (*ribbon).set_theme_override(deep);
    window.perform_layout();
    const std::vector<Ribbon::Tab> stacked = (*ribbon).realized_tabs();
    require(stacked.size() == 2U, "both tabs are realized under the deep gap");
    if (stacked.size() != 2U) return;
    const Rect first = stacked[0].parts.tab.bounds;
    const Rect second = stacked[1].parts.tab.bounds;
    const double deepest = std::min(first.width, second.width) * 0.5;
    require(near(second.x, first.x + first.width - deepest), "an overlap stops at half the narrower tab");
}

// The two departures from the dithered look study the owner saw
// (2026-11-22; rendering reference §2 and §3; ledger R12, R13, R43):
// pressed is a dent, and a checked command shows its state. In the default
// theme: a hot command is the dithered bulge, lit toward the upper-left
// light; pressed, the dent, lit on the far slope; a checked toggle and a
// split whose Command is checked (a selected tool on a split, as Paint's
// Select) stand in the gold bulge at rest; an unchecked command is flat at
// rest; a tab held under the pointer shows the dent on its hover layer.
//
// The cp36 captures (owner, 2026-11-22) showed both looks still off: the
// gold was a sparse field of dots with no body, and a split pressed on its
// arrow half showed the button's flat light-blue hover plate on that half
// alone. Now the gold stands on its plate (a covered face with a border),
// a press shows the dent at once, without a settled hover, and a split
// whose menu is open shows the dent over the whole button, both halves.

// The largest face drawn within `bounds` (one unit of slack), if any.
std::optional<RasterFace> face_within(const LookPainter& painter, Rect bounds) {
    std::optional<RasterFace> found{};
    for (const RasterFace& face : painter.faces) {
        const bool within = face.bounds.x >= bounds.x - 1.0 && face.bounds.y >= bounds.y - 1.0 &&
                            face.bounds.x + face.bounds.width <= bounds.x + bounds.width + 1.0 &&
                            face.bounds.y + face.bounds.height <= bounds.y + bounds.height + 1.0;
        if (!within) continue;
        if (!found || face.bounds.width * face.bounds.height > (*found).bounds.width * (*found).bounds.height) {
            found = face;
        }
    }
    return found;
}

// Runs 16 ms frames well past the rise, painting what each damages.
void settle(Window& window, ManualTime& time) {
    LookPainter frames;
    frames.record_faces = false;
    for (int frame = 0; frame < 40; ++frame) {
        time.time += std::chrono::milliseconds(16);
        static_cast<void>(window.poll_frame_schedule(time.time));
        window.perform_layout();
        const DamageRegion damage = window.take_damage();
        if (!damage.empty()) static_cast<void>(window.paint(frames, damage.bounds()));
    }
}

Rect command_face_of(const Ribbon& ribbon, std::string_view id) {
    for (const Ribbon::CommandItem& item : ribbon.realized_commands()) {
        if (item.stable_id == id) return item.parts.command_face.bounds;
    }
    return Rect{};
}

// A command's published parts (empty when it is not realized).
Ribbon::CommandParts command_parts_of(const Ribbon& ribbon, std::string_view id) {
    for (const Ribbon::CommandItem& item : ribbon.realized_commands()) {
        if (item.stable_id == id) return item.parts;
    }
    return Ribbon::CommandParts{};
}

// Whether `face` lies over `bounds`, to a unit at each side.
bool covers(const RasterFace& face, Rect bounds) {
    const bool left = face.bounds.x <= bounds.x + 1.0;
    const bool top = face.bounds.y <= bounds.y + 1.0;
    const bool right = face.bounds.x + face.bounds.width >= bounds.x + bounds.width - 1.0;
    const bool bottom = face.bounds.y + face.bounds.height >= bounds.y + bounds.height - 1.0;
    const bool over = left && top && right && bottom;
    return over;
}

void test_pressed_dent_and_checked_gold() {
    const std::shared_ptr<Command> paste = std::make_shared<Command>("paste", "Paste");
    const std::shared_ptr<Command> pencil = std::make_shared<Command>("pencil", "Pencil");
    const std::shared_ptr<Command> select = std::make_shared<Command>("select", "Select");
    const std::shared_ptr<Command> region = std::make_shared<Command>("region", "Rectangular selection");
    const std::shared_ptr<Command> brush = std::make_shared<Command>("brush", "Brush");
    const std::shared_ptr<Command> round_brush = std::make_shared<Command>("round", "Round brush");
    (*pencil).set_checked(true);
    (*select).set_checked(true);
    std::vector<RibbonTabSpec> tabs = two_tabs();
    tabs[0].groups[0].commands[0].command = paste;
    RibbonGroupSpec tools{.stable_id = "tools", .caption = "Tools"};
    tools.commands.push_back({.stable_id = "pencil", .kind = RibbonCommandKind::toggle, .command = pencil,
                              .image = ImageId{6}});
    RibbonCommandSpec chooser{.stable_id = "select", .kind = RibbonCommandKind::split, .command = select,
                              .image = ImageId{7}};
    chooser.drop_down = {MenuItemSpec("select.region", MenuItemKind::command, region, "Rectangular selection")};
    tools.commands.push_back(chooser);
    RibbonCommandSpec brushes{.stable_id = "brush", .kind = RibbonCommandKind::split, .command = brush,
                              .image = ImageId{8}};
    brushes.drop_down = {MenuItemSpec("brush.round", MenuItemKind::command, round_brush, "Round brush")};
    tools.commands.push_back(brushes);
    tabs[0].groups.push_back(std::move(tools));
    std::shared_ptr<Ribbon> ribbon = ribbon_with(std::move(tabs));
    (*ribbon).set_theme_override(gui_forms_theme());
    Window window(ribbon, {700.0, 200.0});
    ManualTime time{};
    window.motion_clock().set_time_source(&time);
    window.perform_layout();

    bool split_checked = false;
    for (const Ribbon::CommandItem& item : (*ribbon).realized_commands()) {
        if (item.stable_id == "select") split_checked = item.states.checked;
    }
    require(split_checked, "a split whose Command is checked publishes checked");
    bool semantic_checked = false;
    for (const SemanticNode& tab : (*ribbon).semantic_virtual_children()) {
        for (const SemanticNode& group : tab.children) {
            for (const SemanticNode& node : group.children) {
                const bool checked = has_semantic_state(node.states, SemanticState::checked);
                if (node.name == "Select" && checked) semantic_checked = true;
            }
        }
    }
    require(semantic_checked, "and assistive technology reads it as checked");

    LookPainter rest;
    static_cast<void>(window.paint(rest, {0.0, 0.0, 700.0, 200.0}));
    const std::optional<RasterFace> pencil_face = face_within(rest, command_face_of(*ribbon, "pencil"));
    const std::optional<RasterFace> select_face = face_within(rest, command_face_of(*ribbon, "select"));
    const std::optional<RasterFace> paste_face = face_within(rest, command_face_of(*ribbon, "paste"));
    require(pencil_face && (*pencil_face).covered > 0.0 && (*pencil_face).warm > 0U,
            "a checked toggle stands in the gold dithered bulge at rest");
    require(select_face && (*select_face).covered > 0.0 && (*select_face).warm > 0U,
            "a selected tool on a split stands in the gold dithered bulge at rest");
    // The gold has a body: its plate covers the face, inside a border of
    // one colour along the rim (rendering reference §1, "active tool").
    require(pencil_face && (*pencil_face).covered > 0.9 && (*pencil_face).rim > 0.5,
            "the checked gold reads as a plate with its border, not a field of dots");
    require(select_face && (*select_face).covered > 0.9 && (*select_face).rim > 0.5,
            "and so does a selected tool on a split");
    require(!paste_face || (*paste_face).covered == 0.0, "an unchecked command is flat at rest");

    const Rect paste_bounds = command_face_of(*ribbon, "paste");
    const Point on_paste = centre(paste_bounds);
    static_cast<void>(window.dispatch_pointer({PointerAction::move, PointerButton::none, on_paste}));
    settle(window, time);
    LookPainter hot;
    static_cast<void>(window.paint(hot, {0.0, 0.0, 700.0, 200.0}));
    const std::optional<RasterFace> raised = face_within(hot, paste_bounds);
    require(raised && (*raised).warm == 0U && (*raised).lit_upper_left > (*raised).lit_lower_right,
            "a hot command is the dithered bulge, lit toward the upper-left light");
    static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, on_paste}));
    settle(window, time);
    LookPainter pressed;
    static_cast<void>(window.paint(pressed, {0.0, 0.0, 700.0, 200.0}));
    const std::optional<RasterFace> dent = face_within(pressed, paste_bounds);
    require(dent && raised && (*dent).hash != (*raised).hash && (*dent).lit_lower_right > (*dent).lit_upper_left,
            "pressed, it is the dithered dent, lit on the far slope");
    static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, on_paste}));
    settle(window, time);

    // A press that arrives with the pointer shows the dent at once: no
    // frame runs between the move and the press.
    static_cast<void>(window.dispatch_pointer({PointerAction::move, PointerButton::none, Point{690.0, 190.0}}));
    settle(window, time);
    static_cast<void>(window.dispatch_pointer({PointerAction::move, PointerButton::none, on_paste}));
    static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, on_paste}));
    LookPainter quick;
    static_cast<void>(window.paint(quick, {0.0, 0.0, 700.0, 200.0}));
    const std::optional<RasterFace> quick_dent = face_within(quick, paste_bounds);
    require(quick_dent && (*quick_dent).lit_lower_right > (*quick_dent).lit_upper_left,
            "a press shows the dent at once, without waiting for the hover's rise");
    static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, on_paste}));
    settle(window, time);

    // A split pressed on its arrow half opens its menu, and the dent covers
    // the whole button, both halves; the arrow half paints no plate of its
    // own.
    const Ribbon::CommandParts brush_parts = command_parts_of(*ribbon, "brush");
    require(brush_parts.command_arrow.present && brush_parts.command_face.present, "the split shows both halves");
    if (brush_parts.command_arrow.present) {
        const Point on_arrow = centre(brush_parts.command_arrow.bounds);
        static_cast<void>(window.dispatch_pointer({PointerAction::move, PointerButton::none, on_arrow}));
        static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, on_arrow}));
        require((*ribbon).menu_open(), "a press on the split's arrow half opens its menu");
        LookPainter opened;
        static_cast<void>(window.paint(opened, {0.0, 0.0, 700.0, 200.0}));
        const Rect whole = brush_parts.command_focus.bounds;
        const std::optional<RasterFace> split_dent = face_within(opened, whole);
        require(split_dent && covers(*split_dent, whole) && (*split_dent).warm == 0U &&
                    (*split_dent).lit_lower_right > (*split_dent).lit_upper_left,
                "with its menu open the split shows the dent over the whole button");
        const std::optional<RasterFace> arrow_face = face_within(opened, brush_parts.command_arrow.bounds);
        require(!arrow_face, "and its arrow half draws nothing of its own over it");
        static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, on_arrow}));
        (*ribbon).close_menus();
        settle(window, time);
    }

    // A tab held under the pointer: its hover layer is the dent.
    const std::vector<Ribbon::Tab> realized = (*ribbon).realized_tabs();
    require(realized.size() == 2U, "two tabs are realized");
    if (realized.size() != 2U) return;
    const Point on_view = centre(realized[1].parts.tab.bounds);
    static_cast<void>(window.dispatch_pointer({PointerAction::move, PointerButton::none, on_view}));
    static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, on_view}));
    settle(window, time);
    LookPainter held;
    static_cast<void>(window.paint(held, {0.0, 0.0, 700.0, 200.0}));
    // The hover face ends before the taper. The full hit box also
    // contains the larger, now continuously clipped folder underneath.
    const std::vector<Ribbon::Tab> held_tabs = (*ribbon).realized_tabs();
    require(held_tabs.size() == 2U, "both tabs remain visible while held");
    if (held_tabs.size() != 2U) return;
    const Rect hover_bounds = held_tabs[1].parts.tab_hover.drawn_bounds();
    const std::optional<RasterFace> tab_dent = face_within(held, hover_bounds);
    require(tab_dent && (*tab_dent).lit_lower_right > (*tab_dent).lit_upper_left,
            "a tab held under the pointer shows the dithered dent on its hover layer");
    static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, on_view}));
    const MetricsSnapshot metrics = window.metrics_snapshot();
    require(metrics.engine_primitive_refusals == 0U && metrics.engine_built_in_fallbacks == 0U,
            "every face bakes through its rule");
}

// RB decision 26: in the default theme Backstage's column takes the
// command plane's blue against the white page.
void test_backstage_column() {
    std::shared_ptr<BackstageView> view = make_control<BackstageView>(StableId("backstage"));
    BackstageItemSpec topic{};
    topic.stable_id = "info";
    topic.kind = BackstageItemKind::topic;
    topic.text = "Info";
    topic.page = make_control<Panel>(StableId("backstage.info"));
    (*view).set_items({topic});
    (*view).set_theme_override(gui_forms_theme());
    Window window(view, {600.0, 400.0});
    window.perform_layout();
    LookPainter painter;
    static_cast<void>(window.paint(painter, {0.0, 0.0, 600.0, 400.0}));
    // The column's gradient runs from #E8F2FF to #CADEFB: its raster's
    // centre lies between the two.
    bool column_blue = false;
    for (const Color& fill : painter.fills) {
        const bool red = fill.red >= 0xcaU && fill.red <= 0xe8U;
        const bool green = fill.green >= 0xdeU && fill.green <= 0xf2U;
        const bool blue = fill.blue >= 0xfbU;
        if (red && green && blue && fill.alpha == 0xffU) column_blue = true;
    }
    require(column_blue, "the column takes the plane's blue");
    require(painter.filled(Color::rgba(0xff, 0xff, 0xff)), "the page is white");
}

// RB decision 25: a contextual tab keeps its set's tint when a theme rule's
// primitive draws its face (the default theme styles every tab).
void test_contextual_tint() {
    std::vector<RibbonTabSpec> tabs = two_tabs();
    RibbonTabSpec format{.stable_id = "format", .text = "Format"};
    format.tab_set = "picture";
    RibbonGroupSpec arrange{.stable_id = "arrange", .caption = "Arrange"};
    arrange.commands.push_back({.stable_id = "front", .command = std::make_shared<Command>("front", "Front")});
    format.groups.push_back(std::move(arrange));
    tabs.push_back(std::move(format));
    std::shared_ptr<Ribbon> ribbon = make_control<Ribbon>(StableId("ribbon"));
    (*ribbon).set_tabs(std::move(tabs), {{"picture", "Picture Tools"}});
    (*ribbon).set_theme_override(gui_forms_theme());
    (*ribbon).set_tab_set_availability("picture", RibbonTabSetAvailability::available);
    Window window(ribbon, {700.0, 160.0});
    window.perform_layout();
    const stxlib::Optional<AccentIndex> accent = (*ribbon).tab_set_accent("picture");
    require(accent.present(), "the shown set has an accent");
    LookPainter painter;
    static_cast<void>(window.paint(painter, {0.0, 0.0, 700.0, 160.0}));
    require(accent.present() && painter.filled((*gui_forms_theme()).accent(*accent.value())),
            "the contextual tab's themed face carries its set's tint");
}

// The derived dark variant turns a rule's dark ink to the dark ink: the
// selected tab's #173F79 label is light on the dark tab, while the File
// tab's white label stays white.
void test_dark_tab_ink() {
    std::shared_ptr<Ribbon> ribbon = ribbon_with(two_tabs());
    (*ribbon).set_theme_override(gui_forms_theme());
    Window window(ribbon, {700.0, 160.0});
    PresentationOverrides dark{};
    dark.colour_scheme.set(ColourScheme::dark);
    window.set_presentation_overrides(dark);
    window.perform_layout();
    LookPainter painter;
    static_cast<void>(window.paint(painter, {0.0, 0.0, 700.0, 160.0}));
    const std::optional<std::size_t> home = painter.text_index("Home");
    const std::optional<std::size_t> file = painter.text_index("File");
    require(home.has_value() && file.has_value(), "the dark ribbon paints its labels");
    if (!home || !file) return;
    const Color ink = painter.text_colours[*home];
    const int ink_sum = static_cast<int>(ink.red) + static_cast<int>(ink.green) + static_cast<int>(ink.blue);
    require(ink_sum > 3 * 128, "the selected tab's ink is light in dark");
    require(painter.text_colours[*file] == Color::rgba(0xff, 0xff, 0xff), "the File tab's white label stays white");
    require(!painter.lined(keyline) && !painter.lines.empty() && painter.round_layers() >= 16U,
            "in dark the folder edge's keyline darkens with the face, and the shadow still falls");
}

} // namespace

int main() {
    test_parts_are_keyed();
    test_authored_face_at_rest();
    test_theme_metrics();
    test_command_minimum_and_text_shadow();
    test_divider_width();
    test_tab_shapes();
    test_disabled_tab();
    test_release_activation();
    test_width_refusals();
    test_plan_paint_package();
    test_contextual_tint();
    test_dark_tab_ink();
    test_default_theme_row();
    test_selected_tool_tab();
    test_overlapping_tabs();
    test_backstage_column();
    test_pressed_dent_and_checked_gold();
    if (failures != 0) {
        std::cerr << failures << " ribbon look check(s) failed\n";
        return 1;
    }
    std::cout << "Ribbon look: keyed parts, authored faces at rest, theme metrics, shapes, disabled tabs, release "
                 "activation, width refusals, Plan Paint's package and the default row passed\n";
    return 0;
}
