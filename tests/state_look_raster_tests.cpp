// The theme's state looks in pixels, through the window's own capture (the
// frame plan's Gather and Generate in retained presenting): the Plan Paint
// dogfood at d52e3d249 showed checked ribbon tools in the menu item's plain
// checked plate (a light blue fill, a blue border) where 1.2 drew the gold
// dithered bulge (owner's crops, 2026-12-04).
//
// - Checked gold: a checked ribbon toggle stands in the gold bulge, warm
//   pixels with the dither's grain, retained and immediate alike; an
//   unchecked one is not gold.
// - Kept back and presented: the retained capture specifies the ribbon (its
//   parts are stored by specified_part_stored and drawn at presentation);
//   its checked face is as gold as the immediate path's, at the first
//   capture, after state marks on another command, and under published
//   checking.
// - Selected gallery item: a selected in-ribbon gallery item stands in the
//   gold bulge; an unselected one does not.
// - Plan Paint's setup: a checked tool keeps the gold under a package sheet
//   that authors the command face's disabled look, the command label and
//   the plane (as Plan Paint's themes/plan-paint package does), and when
//   its Command is checked after the window is up (as Plan Paint's Ribbon
//   synchronizes its tools), toggle and split alike, at scale 1 and 2.
// - Focus ring: a button focused from the keyboard shows the window's ring
//   (#0088FF) just outside its edge in a window capture. The ring is the
//   window's, drawn above all controls, so only a window capture has it; a
//   control capture is the control's own paint and has none.
// - Hover, pressed and disabled each draw a look of their own.

#include "src/core/theme_language/package/theme_manifest.hpp"
#include "gui_forms/capture/offscreen_raster/offscreen_raster.hpp"
#include "gui_forms/commands/command/command.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/ribbon.hpp"
#include "gui_forms/controls/ribbon_gallery.hpp"
#include "gui_forms/engine/motion_clock/motion_clock.hpp"
#include "gui_forms/resources/image_registry/image_registry.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/theme/gui_forms_theme/gui_forms_theme.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"
#include "gui_forms/theme/theme/theme.hpp"
#include "gui_forms/theme/theme_compiler/theme_compiler.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/command_log_painter.hpp"
#include "support/test_paths.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;

int failures = 0;

void require(bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << "gui_forms_state_look_raster_tests: " << message << '\n';
    ++failures;
}

class ManualTime final : public MotionTimeSource {
public:
    [[nodiscard]] FrameTime now() const noexcept override { return time; }
    FrameTime time{std::chrono::seconds(1000)};
};

struct Pixel final {
    std::uint8_t red{};
    std::uint8_t green{};
    std::uint8_t blue{};
};

// The capture's pixel at device (column, row): premultiplied BGRA8, made
// opaque by the window's backplane.
Pixel pixel_at(const WindowCapture& capture, std::size_t column, std::size_t row) {
    Pixel pixel{};
    const std::size_t offset = (row * static_cast<std::size_t>(capture.pixel_width) + column) * 4U;
    if (column >= capture.pixel_width || row >= capture.pixel_height || offset + 3U >= capture.bgra.size()) {
        return pixel;
    }
    pixel.blue = static_cast<std::uint8_t>(capture.bgra[offset]);
    pixel.green = static_cast<std::uint8_t>(capture.bgra[offset + 1U]);
    pixel.red = static_cast<std::uint8_t>(capture.bgra[offset + 2U]);
    return pixel;
}

// What a rectangle of the capture holds: how many pixels, how many are gold
// (red well above blue, green above blue: the gold palette, never the menu
// item's light blue #cfe2fa), how many distinct colours (the dither's
// grain), how many are the base theme's dark ink (#1b2733) and how many
// the window focus ring's blue (blue well above red and green) within
// `band` units of the rectangle's edge, and a hash over every pixel.
struct Region final {
    std::size_t pixels{};
    std::size_t warm{};
    std::size_t colours{};
    std::size_t edge_ink{};
    std::size_t edge_sapphire{};
    std::uint64_t hash{};
};

bool near_channel(std::uint8_t value, int wanted, int slack) {
    const int difference = static_cast<int>(value) - wanted;
    const bool near = difference <= slack && difference >= -slack;
    return near;
}

Region region_of(const WindowCapture& capture, Rect bounds, double band) {
    Region region{};
    region.hash = 14695981039346656037ULL;
    const double scale = capture.scale > 0.0 ? capture.scale : 1.0;
    const std::size_t left = static_cast<std::size_t>(std::max(0.0, std::floor(bounds.x * scale)));
    const std::size_t top = static_cast<std::size_t>(std::max(0.0, std::floor(bounds.y * scale)));
    const std::size_t right = static_cast<std::size_t>(std::max(0.0, std::ceil((bounds.x + bounds.width) * scale)));
    const std::size_t bottom = static_cast<std::size_t>(std::max(0.0, std::ceil((bounds.y + bounds.height) * scale)));
    const double edge = band * scale;
    std::set<std::uint32_t> seen;
    for (std::size_t row = top; row < bottom && row < capture.pixel_height; ++row) {
        for (std::size_t column = left; column < right && column < capture.pixel_width; ++column) {
            const Pixel pixel = pixel_at(capture, column, row);
            ++region.pixels;
            const std::uint32_t word = static_cast<std::uint32_t>(pixel.red) << 16U |
                                       static_cast<std::uint32_t>(pixel.green) << 8U | pixel.blue;
            region.hash = (region.hash ^ word) * 1099511628211ULL;
            static_cast<void>(seen.insert(word));
            if (pixel.red >= pixel.blue + 40U && pixel.green > pixel.blue) ++region.warm;
            const double from_edge = std::min(std::min(static_cast<double>(column - left), static_cast<double>(right - 1U - column)),
                                              std::min(static_cast<double>(row - top), static_cast<double>(bottom - 1U - row)));
            const bool ink = near_channel(pixel.red, 0x1b, 24) && near_channel(pixel.green, 0x27, 24) &&
                             near_channel(pixel.blue, 0x33, 24);
            if (ink && from_edge < edge) ++region.edge_ink;
            const bool sapphire = static_cast<int>(pixel.blue) > static_cast<int>(pixel.red) + 60 &&
                                  static_cast<int>(pixel.blue) > static_cast<int>(pixel.green) + 30;
            if (sapphire && from_edge < edge) ++region.edge_sapphire;
        }
    }
    region.colours = seen.size();
    return region;
}

Rect grown(Rect bounds, double by) {
    const Rect result{bounds.x - by, bounds.y - by, bounds.width + 2.0 * by, bounds.height + 2.0 * by};
    return result;
}

std::unique_ptr<OffscreenRaster> make_raster() {
    OffscreenRasterOptions options{};
    options.font_directory = GUI_FORMS_TEST_FONT_DIR;
    OffscreenRasterCreateResult made = OffscreenRaster::create(options);
    require(made.succeeded(), "the bundled faces make a raster");
    if (!made.succeeded()) return nullptr;
    return made.take_raster();
}

std::optional<WindowCapture> capture(OffscreenAttachment& attached, double scale = 1.0) {
    OffscreenCaptureOptions options{};
    options.scale = scale;
    std::optional<WindowCapture> picture = attached.capture_window(options);
    require(picture.has_value(), "the window is captured");
    return picture;
}

// Runs 16 ms frames well past any transition, painting what each damages,
// so that a state's look stands at its end before the capture.
void settle(Window& window, ManualTime& time) {
    for (int frame = 0; frame < 40; ++frame) {
        time.time += std::chrono::milliseconds(16);
        static_cast<void>(window.poll_frame_schedule(time.time));
        window.perform_layout();
        const DamageRegion damage = window.take_damage();
        if (damage.empty()) continue;
        test_support::CommandLogPainter painter{};
        static_cast<void>(window.paint(painter, damage.bounds()));
    }
}

void move_pointer(Window& window, Point position) {
    static_cast<void>(window.dispatch_pointer({PointerAction::move, PointerButton::none, position}));
}

Point centre(Rect bounds) {
    const Point point{bounds.x + bounds.width * 0.5, bounds.y + bounds.height * 0.5};
    return point;
}

// -- the checked ribbon tool -------------------------------------------------

std::shared_ptr<Ribbon> tool_ribbon() {
    const std::shared_ptr<Command> paste = std::make_shared<Command>("paste", "Paste");
    const std::shared_ptr<Command> pencil = std::make_shared<Command>("pencil", "Pencil");
    const std::shared_ptr<Command> eraser = std::make_shared<Command>("eraser", "Eraser");
    (*pencil).set_checked(true);
    std::vector<RibbonTabSpec> tabs;
    RibbonTabSpec home{.stable_id = "home", .text = "&Home"};
    RibbonGroupSpec clipboard{.stable_id = "clipboard", .caption = "Clipboard"};
    clipboard.commands.push_back({.stable_id = "paste", .command = paste});
    home.groups.push_back(std::move(clipboard));
    RibbonGroupSpec tools{.stable_id = "tools", .caption = "Tools"};
    tools.commands.push_back({.stable_id = "pencil", .kind = RibbonCommandKind::toggle, .command = pencil});
    tools.commands.push_back({.stable_id = "eraser", .kind = RibbonCommandKind::toggle, .command = eraser});
    home.groups.push_back(std::move(tools));
    tabs.push_back(std::move(home));
    std::shared_ptr<Ribbon> ribbon = make_control<Ribbon>(StableId("ribbon"));
    (*ribbon).set_tabs(std::move(tabs));
    return ribbon;
}

Rect command_face_of(const Ribbon& ribbon, std::string_view id) {
    for (const Ribbon::CommandItem& item : ribbon.realized_commands()) {
        if (item.stable_id == id) return item.parts.command_face.bounds;
    }
    return Rect{};
}

// The checked and unchecked faces in one capture.
struct ToolFaces final {
    Region checked{};
    Region unchecked{};
};

ToolFaces tool_faces(const WindowCapture& picture, const Ribbon& ribbon) {
    ToolFaces faces{};
    faces.checked = region_of(picture, command_face_of(ribbon, "pencil"), 0.0);
    faces.unchecked = region_of(picture, command_face_of(ribbon, "eraser"), 0.0);
    return faces;
}

// Gold: most of the face warm, with the dither's grain (several colours).
bool stands_gold(const Region& face) {
    const bool gold = face.pixels > 0U && face.warm * 2U > face.pixels && face.colours >= 3U;
    return gold;
}

ToolFaces captured_tool_faces(OffscreenRaster& raster, bool retained, bool checking) {
    detail::set_retained_presenting(retained);
    detail::set_published_checking(checking);
    const std::shared_ptr<Ribbon> ribbon = tool_ribbon();
    Window window(ribbon, {700.0, 200.0});
    window.set_theme(gui_forms_theme());
    ManualTime time{};
    window.motion_clock().set_time_source(&time);
    window.perform_layout();
    OffscreenAttachment attached(raster, window);
    settle(window, time);
    ToolFaces faces{};
    const std::optional<WindowCapture> picture = capture(attached);
    if (picture) faces = tool_faces(*picture, *ribbon);
    detail::set_published_checking(false);
    detail::set_retained_presenting(true);
    return faces;
}

void test_checked_ribbon_tool_is_gold(OffscreenRaster& raster) {
    const ToolFaces immediate = captured_tool_faces(raster, false, false);
    require(immediate.checked.pixels > 0U, "the checked tool's face is laid out");
    require(stands_gold(immediate.checked),
            "immediate: a checked ribbon tool stands in the gold dithered bulge (warm " +
                std::to_string(immediate.checked.warm) + " of " + std::to_string(immediate.checked.pixels) +
                ", colours " + std::to_string(immediate.checked.colours) + ")");
    require(immediate.unchecked.warm * 10U < immediate.unchecked.pixels + 1U,
            "immediate: an unchecked tool is not gold at rest");
}

// The retained capture specifies the ribbon first: its parts are stored by
// specified_part_stored and drawn by the presenter. The checked face must
// come out of that as gold as the immediate path draws it.
void test_kept_back_checked_tool_presents_gold(OffscreenRaster& raster) {
    const ToolFaces retained = captured_tool_faces(raster, true, false);
    require(stands_gold(retained.checked),
            "retained: the checked tool, kept back by the specification run, still presents gold (warm " +
                std::to_string(retained.checked.warm) + " of " + std::to_string(retained.checked.pixels) +
                ", colours " + std::to_string(retained.checked.colours) + ")");
    require(retained.unchecked.warm * 10U < retained.unchecked.pixels + 1U,
            "retained: an unchecked tool is not gold at rest");
    const ToolFaces checked = captured_tool_faces(raster, true, true);
    require(stands_gold(checked.checked), "retained under published checking: the checked tool presents gold");

    // After state marks on another command (a hover on and off the
    // eraser): the ribbon's specification is presented again, or a
    // remembered variant, and the checked face is still gold.
    detail::set_retained_presenting(true);
    const std::shared_ptr<Ribbon> ribbon = tool_ribbon();
    Window window(ribbon, {700.0, 200.0});
    window.set_theme(gui_forms_theme());
    ManualTime time{};
    window.motion_clock().set_time_source(&time);
    window.perform_layout();
    OffscreenAttachment attached(raster, window);
    settle(window, time);
    const std::optional<WindowCapture> first = capture(attached);
    move_pointer(window, centre(command_face_of(*ribbon, "eraser")));
    settle(window, time);
    move_pointer(window, Point{690.0, 195.0});
    settle(window, time);
    const std::optional<WindowCapture> again = capture(attached);
    if (!first || !again) return;
    const Region before = region_of(*first, command_face_of(*ribbon, "pencil"), 0.0);
    const Region after = region_of(*again, command_face_of(*ribbon, "pencil"), 0.0);
    require(stands_gold(after), "retained, after state marks on another command: the checked tool is still gold");
    require(before.hash == after.hash, "and its face is the same pixels as at the first capture");
}

// -- Plan Paint's setup --------------------------------------------------------

// A package of one sheet, compiled onto the GUI.Forms base as an
// application's embedded theme is (gui_forms_add_theme).
std::shared_ptr<const Theme> theme_from_sheet(std::string_view sheet) {
    const std::string hash = theme_language::package_sha256_hex(theme_language::package_sha256(sheet));
    ThemePackage package{};
    package.manifest = "{\"format\": \"gui-forms-theme/1\", \"name\": \"tools\", \"version\": \"1.0.0\", "
                       "\"engine\": \">=0.3\", \"sheet\": {\"path\": \"tools.theme.css\", \"sha256\": \"" +
                       hash + "\"}}";
    package.files.push_back(ThemePackageFile{"tools.theme.css", std::string(sheet)});
    ImageRegistry images{};
    const ThemeLibrary library{};
    ThemeCompileOptions options{};
    options.controls = stock_control_anatomies();
    const ThemeCompileResult result = compile_theme_package(package, library, images, options);
    require(result.succeeded(), "the tool sheet compiles");
    std::shared_ptr<const Theme> theme = result.theme();
    return theme;
}

// What Plan Paint's package authors for the ribbon's commands (its sheet at
// 23161e7): the disabled face's frame and gradient, the label's ink, and a
// gradient plane under the groups; no rest, hover, pressed or checked face.
constexpr std::string_view tool_sheet =
    "ribbon::part(command-face):disabled {\n"
    "  border-radius: 3px;\n"
    "  border: 1px solid #8ea6c4;\n"
    "  background-image: linear-gradient(to bottom, #becfe4 0%, #b5c7de 100%);\n"
    "  box-shadow: inset 0 1px 0 rgba(255, 255, 255, 0.39);\n"
    "}\n"
    "ribbon::part(command-label) { color: #1b3a63; }\n"
    "ribbon::part(command-plane) {\n"
    "  background-image: linear-gradient(to bottom, #e8f2ff 0%, #cadefb 28%, #a5c4f1 62%, #769fdf 100%);\n"
    "}\n";

void test_tool_sheet_keeps_gold(OffscreenRaster& raster) {
    const std::shared_ptr<const Theme> theme = theme_from_sheet(tool_sheet);
    if (theme == nullptr) return;
    for (const bool retained : {false, true}) {
        detail::set_retained_presenting(retained);
        const std::shared_ptr<Ribbon> ribbon = tool_ribbon();
        Window window(ribbon, {700.0, 200.0});
        window.set_theme(theme);
        ManualTime time{};
        window.motion_clock().set_time_source(&time);
        window.perform_layout();
        OffscreenAttachment attached(raster, window);
        settle(window, time);
        const std::optional<WindowCapture> picture = capture(attached);
        if (!picture) continue;
        const ToolFaces faces = tool_faces(*picture, *ribbon);
        const std::string where = retained ? "retained, " : "immediate, ";
        require(stands_gold(faces.checked), where + "under a sheet authoring the disabled face: a checked tool stands "
                                                    "gold (warm " + std::to_string(faces.checked.warm) + " of " +
                                                    std::to_string(faces.checked.pixels) + ")");
        require(faces.unchecked.warm * 10U < faces.unchecked.pixels + 1U, where + "and an unchecked one is not gold");
    }
    detail::set_retained_presenting(true);
}

// Plan Paint's Ribbon checks a tool's Command once the editor is up
// (synchronize_commands): the face first paints flat, then is checked.
struct LateTools final {
    std::shared_ptr<Ribbon> ribbon;
    std::shared_ptr<Command> pencil;
    std::shared_ptr<Command> select;
    std::shared_ptr<Command> edge;
};

LateTools late_tools() {
    LateTools made{};
    made.pencil = std::make_shared<Command>("pencil", "Pencil");
    made.select = std::make_shared<Command>("select", "Select");
    made.edge = std::make_shared<Command>("edge", "Edge");
    const std::shared_ptr<Command> region = std::make_shared<Command>("region", "Rectangular selection");
    const std::shared_ptr<Command> eraser = std::make_shared<Command>("eraser", "Eraser");
    std::vector<RibbonTabSpec> tabs;
    RibbonTabSpec home{.stable_id = "home", .text = "&Home"};
    RibbonGroupSpec tools{.stable_id = "tools", .caption = "Tools"};
    RibbonCommandSpec chooser{.stable_id = "select", .kind = RibbonCommandKind::split, .command = made.select};
    chooser.size = RibbonCommandSize::compact;
    chooser.text = "Select";
    chooser.drop_down = {MenuItemSpec("select.region", MenuItemKind::command, region, "Rectangular selection")};
    tools.commands.push_back(chooser);
    RibbonCommandSpec pencil{.stable_id = "pencil", .kind = RibbonCommandKind::toggle, .command = made.pencil};
    pencil.size = RibbonCommandSize::compact;
    pencil.text = "Pencil";
    tools.commands.push_back(pencil);
    RibbonCommandSpec eraser_spec{.stable_id = "eraser", .kind = RibbonCommandKind::toggle, .command = eraser};
    eraser_spec.size = RibbonCommandSize::compact;
    eraser_spec.text = "Eraser";
    tools.commands.push_back(eraser_spec);
    home.groups.push_back(std::move(tools));
    RibbonGroupSpec shapes{.stable_id = "shapes", .caption = "Shapes"};
    RibbonCommandSpec edge{.stable_id = "edge", .kind = RibbonCommandKind::toggle, .command = made.edge};
    edge.size = RibbonCommandSize::compact;
    edge.text = "Edge";
    shapes.commands.push_back(edge);
    home.groups.push_back(std::move(shapes));
    tabs.push_back(std::move(home));
    made.ribbon = make_control<Ribbon>(StableId("ribbon"));
    (*made.ribbon).set_tabs(std::move(tabs));
    return made;
}

void test_checked_after_attach_is_gold(OffscreenRaster& raster) {
    const std::shared_ptr<const Theme> sheet = theme_from_sheet(tool_sheet);
    for (const bool retained : {false, true}) {
        for (const double scale : {1.0, 2.0}) {
            for (const bool packaged : {false, true}) {
                if (packaged && sheet == nullptr) continue;
                detail::set_retained_presenting(retained);
                const LateTools made = late_tools();
                Window window(made.ribbon, {700.0, 200.0});
                window.set_theme(packaged ? sheet : gui_forms_theme());
                ManualTime time{};
                window.motion_clock().set_time_source(&time);
                window.perform_layout();
                OffscreenAttachment attached(raster, window);
                settle(window, time);
                const std::optional<WindowCapture> before = capture(attached, scale);
                (*made.pencil).set_checked(true);
                (*made.select).set_checked(true);
                (*made.edge).set_checked(true);
                settle(window, time);
                const std::optional<WindowCapture> after = capture(attached, scale);
                if (!before || !after) continue;
                const std::string where = std::string(retained ? "retained" : "immediate") + ", scale " +
                                          std::to_string(static_cast<int>(scale)) +
                                          (packaged ? ", tool sheet: " : ", stock theme: ");
                const Region flat = region_of(*before, command_face_of(*made.ribbon, "pencil"), 0.0);
                require(flat.warm * 10U < flat.pixels + 1U, where + "an unchecked tool is not gold");
                for (const std::string_view id : {std::string_view("pencil"), std::string_view("select"),
                                                  std::string_view("edge")}) {
                    const Region face = region_of(*after, command_face_of(*made.ribbon, id), 0.0);
                    require(face.pixels > 0U, where + std::string(id) + " is laid out");
                    require(stands_gold(face), where + std::string(id) + ", checked after the window is up, stands "
                                                       "gold (warm " + std::to_string(face.warm) + " of " +
                                                       std::to_string(face.pixels) + ")");
                }
                const Region eraser = region_of(*after, command_face_of(*made.ribbon, "eraser"), 0.0);
                require(eraser.warm * 10U < eraser.pixels + 1U, where + "the unchecked eraser is not gold");
            }
        }
    }
    detail::set_retained_presenting(true);
}

// -- the selected gallery item -----------------------------------------------

std::vector<RibbonGalleryItem> numbered_items(std::size_t count) {
    std::vector<RibbonGalleryItem> items;
    for (std::size_t index = 0U; index < count; ++index) {
        RibbonGalleryItem item;
        item.stable_id = "item." + std::to_string(index);
        item.label = "Item " + std::to_string(index);
        items.push_back(std::move(item));
    }
    return items;
}

Rect item_face_of(const RibbonGallery& gallery, std::string_view id) {
    const Rect absolute = gallery.absolute_bounds();
    for (const RibbonGallery::Item& item : gallery.realized_items()) {
        if (item.stable_id != id) continue;
        const Rect local = item.parts.item_face.bounds;
        const Rect placed{absolute.x + local.x, absolute.y + local.y, local.width, local.height};
        return placed;
    }
    return Rect{};
}

void test_selected_gallery_item_is_plated(OffscreenRaster& raster) {
    for (const bool retained : {false, true}) {
        detail::set_retained_presenting(retained);
        const std::shared_ptr<Panel> root = make_control<Panel>(StableId("gallery.root"));
        const std::shared_ptr<RibbonGallery> gallery = make_control<RibbonGallery>(StableId("gallery"));
        (*gallery).item_size = Size{40.0, 40.0};
        (*gallery).visible_rows = 2U;
        (*gallery).set_column_range(3U, 6U);
        (*gallery).columns = 6U;
        (*gallery).set_items({}, numbered_items(12U));
        (*root).add_child(gallery);
        (*gallery).set_requested_bounds({10.0, 10.0, 260.0, 84.0});
        Window window(root, {300.0, 120.0});
        window.set_theme(gui_forms_theme());
        ManualTime time{};
        window.motion_clock().set_time_source(&time);
        window.perform_layout();
        (*gallery).selected_id = std::string("item.1");
        OffscreenAttachment attached(raster, window);
        settle(window, time);
        const std::optional<WindowCapture> picture = capture(attached);
        if (!picture) continue;
        const std::string where = retained ? "retained: " : "immediate: ";
        const Region chosen = region_of(*picture, item_face_of(*gallery, "item.1"), 0.0);
        const Region other = region_of(*picture, item_face_of(*gallery, "item.0"), 0.0);
        require(chosen.pixels > 0U && other.pixels > 0U, where + "the gallery's items are laid out");
        // Outside a ribbon the selected item is the theme's blue plate; the
        // gold plate is the ribbon's own (gui-forms theme, Astra's
        // snapshot: the rule on ribbon ribbon-gallery::part(item-face)).
        require(chosen.hash != other.hash && chosen.warm * 10U < chosen.pixels + 1U,
                where + "a selected gallery item outside a ribbon stands in the blue plate, not gold (warm " +
                    std::to_string(chosen.warm) + " of " + std::to_string(chosen.pixels) + ")");
        require(other.warm * 10U < other.pixels + 1U, where + "an unselected item is not gold");
    }
    detail::set_retained_presenting(true);
}

// -- the button's focus ring and its states ----------------------------------

void press_tab(Window& window) {
    KeyEvent tab{};
    tab.action = KeyAction::down;
    tab.physical_key = PhysicalKey::tab;
    static_cast<void>(window.dispatch_key(tab));
    KeyEvent release = tab;
    release.action = KeyAction::up;
    static_cast<void>(window.dispatch_key(release));
}

struct ButtonScene final {
    std::shared_ptr<Panel> root;
    std::shared_ptr<Button> first;
    std::shared_ptr<Button> second;
};

ButtonScene button_scene() {
    ButtonScene scene{};
    scene.root = make_control<Panel>(StableId("buttons.root"));
    scene.first = make_control<Button>(StableId("buttons.first"), "First");
    scene.second = make_control<Button>(StableId("buttons.second"), "Second");
    (*scene.first).set_bounds(Rect{20.0, 20.0, 100.0, 30.0});
    (*scene.second).set_bounds(Rect{150.0, 20.0, 100.0, 30.0});
    (*scene.root).add_child(scene.first);
    (*scene.root).add_child(scene.second);
    return scene;
}

void test_keyboard_focus_draws_the_ring(OffscreenRaster& raster) {
    for (const bool retained : {false, true}) {
        detail::set_retained_presenting(retained);
        const ButtonScene scene = button_scene();
        Window window(scene.root, {280.0, 70.0});
        window.set_theme(gui_forms_theme());
        ManualTime time{};
        window.motion_clock().set_time_source(&time);
        window.perform_layout();
        OffscreenAttachment attached(raster, window);
        settle(window, time);
        // The window's ring lies its offset (2 units) and width (3) outside
        // the button: the band from 1 to 8 units out holds it.
        const Rect around = grown((*scene.first).absolute_bounds(), 8.0);
        const std::optional<WindowCapture> unfocused = capture(attached);
        press_tab(window);
        settle(window, time);
        require(window.focused_control() == scene.first, "Tab focuses the first button");
        const std::optional<WindowCapture> focused = capture(attached);
        if (!unfocused || !focused) continue;
        const std::string where = retained ? "retained: " : "immediate: ";
        const Region before = region_of(*unfocused, around, 7.0);
        const Region after = region_of(*focused, around, 7.0);
        require(after.edge_sapphire > before.edge_sapphire + 8U,
                where + "a keyboard-focused button shows the window's focus ring along its edge (sapphire " +
                    std::to_string(before.edge_sapphire) + " to " + std::to_string(after.edge_sapphire) + ")");
        require(before.hash != after.hash, where + "focus changes the button's pixels");
    }
    detail::set_retained_presenting(true);
}

void test_hover_pressed_disabled_looks(OffscreenRaster& raster) {
    for (const bool retained : {false, true}) {
        detail::set_retained_presenting(retained);
        const ButtonScene scene = button_scene();
        Window window(scene.root, {280.0, 70.0});
        window.set_theme(gui_forms_theme());
        ManualTime time{};
        window.motion_clock().set_time_source(&time);
        window.perform_layout();
        OffscreenAttachment attached(raster, window);
        settle(window, time);
        const Rect bounds = (*scene.second).absolute_bounds();
        const Point on = centre(bounds);
        const std::optional<WindowCapture> rest = capture(attached);
        move_pointer(window, on);
        settle(window, time);
        const std::optional<WindowCapture> hot = capture(attached);
        static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, on}));
        settle(window, time);
        const std::optional<WindowCapture> pressed = capture(attached);
        static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, on}));
        move_pointer(window, Point{275.0, 65.0});
        settle(window, time);
        (*scene.second).enabled = false;
        settle(window, time);
        const std::optional<WindowCapture> disabled = capture(attached);
        if (!rest || !hot || !pressed || !disabled) continue;
        const std::string where = retained ? "retained: " : "immediate: ";
        const std::uint64_t at_rest = region_of(*rest, bounds, 0.0).hash;
        const std::uint64_t hovered = region_of(*hot, bounds, 0.0).hash;
        const std::uint64_t held = region_of(*pressed, bounds, 0.0).hash;
        const std::uint64_t off = region_of(*disabled, bounds, 0.0).hash;
        require(hovered != at_rest, where + "hover draws its own look");
        require(held != at_rest && held != hovered, where + "pressed draws its own look");
        require(off != at_rest && off != hovered && off != held, where + "disabled draws its own look");
    }
    detail::set_retained_presenting(true);
}

} // namespace

int main() {
    const std::unique_ptr<OffscreenRaster> raster = make_raster();
    if (raster == nullptr) return 1;
    test_checked_ribbon_tool_is_gold(*raster);
    test_kept_back_checked_tool_presents_gold(*raster);
    test_selected_gallery_item_is_plated(*raster);
    test_tool_sheet_keeps_gold(*raster);
    test_checked_after_attach_is_gold(*raster);
    test_keyboard_focus_draws_the_ring(*raster);
    test_hover_pressed_disabled_looks(*raster);
    if (failures != 0) return 1;
    std::cout << "gui_forms_state_look_raster_tests: pass\n";
    return 0;
}
