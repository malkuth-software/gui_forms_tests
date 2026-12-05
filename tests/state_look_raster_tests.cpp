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
// - Focus ring: a button focused from the keyboard draws the theme's ring
//   (the base theme's dark ink) along its edge.
// - Hover, pressed and disabled each draw a look of their own.

#include "gui_forms/capture/offscreen_raster/offscreen_raster.hpp"
#include "gui_forms/commands/command/command.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/ribbon.hpp"
#include "gui_forms/controls/ribbon_gallery.hpp"
#include "gui_forms/engine/motion_clock/motion_clock.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/theme/gui_forms_theme/gui_forms_theme.hpp"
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
// grain), how many are the base theme's dark ink (#1b2733, the focus ring)
// within `band` units of the rectangle's edge, and a hash over every pixel.
struct Region final {
    std::size_t pixels{};
    std::size_t warm{};
    std::size_t colours{};
    std::size_t edge_ink{};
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

std::optional<WindowCapture> capture(OffscreenAttachment& attached) {
    OffscreenCaptureOptions options{};
    options.scale = 1.0;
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

void test_selected_gallery_item_is_gold(OffscreenRaster& raster) {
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
        require(stands_gold(chosen), where + "a selected gallery item stands in the gold dithered bulge (warm " +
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
        const Rect around = grown((*scene.first).absolute_bounds(), 3.0);
        const std::optional<WindowCapture> unfocused = capture(attached);
        press_tab(window);
        settle(window, time);
        require(window.focused_control() == scene.first, "Tab focuses the first button");
        const std::optional<WindowCapture> focused = capture(attached);
        if (!unfocused || !focused) continue;
        const std::string where = retained ? "retained: " : "immediate: ";
        const Region before = region_of(*unfocused, around, 7.0);
        const Region after = region_of(*focused, around, 7.0);
        require(after.edge_ink > before.edge_ink + 8U,
                where + "a keyboard-focused button draws the theme's focus ring along its edge (ink " +
                    std::to_string(before.edge_ink) + " to " + std::to_string(after.edge_ink) + ")");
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
    test_selected_gallery_item_is_gold(*raster);
    test_keyboard_focus_draws_the_ring(*raster);
    test_hover_pressed_disabled_looks(*raster);
    if (failures != 0) return 1;
    std::cout << "gui_forms_state_look_raster_tests: pass\n";
    return 0;
}
