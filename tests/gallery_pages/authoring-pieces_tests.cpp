#include "support.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/check_box.hpp"
#include "gui_forms/controls/color_value_editor.hpp"
#include "gui_forms/controls/drawing_surface.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/list_box.hpp"
#include "gui_forms/controls/search_field.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/controls/value_bar.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

// The authoring-pieces composition page: each piece is driven the way a
// user drives it (pointer and keys through the window), and the page's
// status line and undo history are read back.
namespace gallery_pages_tests {

// Declared in page_tests.hpp once main.cpp sequences it.
void test_authoring_pieces(Window& window);

namespace {

template <typename Kind>
std::shared_ptr<Kind> find_as(Window& window, std::string_view id) {
    const std::shared_ptr<Kind> found = std::dynamic_pointer_cast<Kind>(window.find(id));
    if (!found) throw std::runtime_error("missing control " + std::string(id));
    return found;
}

std::string status_text(Window& window) {
    return (*find_as<Label>(window, "gallery.authoring.status")).text.read();
}

void press(Window& window, Point point) {
    static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, point}));
}

void move_to(Window& window, Point point) {
    static_cast<void>(window.dispatch_pointer({PointerAction::move, PointerButton::none, point}));
}

void release(Window& window, Point point) {
    static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, point}));
}

// A point of `control` given in its own coordinates, in the window's.
Point local_point(const Control::Ptr& control, double x, double y) {
    return (*control).point_to_window(Point{x, y});
}

void require_status(Window& window, std::string_view expected, const char* message) {
    const std::string shown = status_text(window);
    if (shown != expected) {
        throw std::runtime_error(std::string(message) + " (status: \"" + shown + "\")");
    }
}

void require_status_starts(Window& window, std::string_view expected, const char* message) {
    const std::string shown = status_text(window);
    if (!shown.starts_with(expected)) {
        throw std::runtime_error(std::string(message) + " (status: \"" + shown + "\")");
    }
}

} // namespace

void test_authoring_pieces(Window& window) {
    select_page(window, "authoring-pieces");
    // The menu's search field and list are the content of its popup, which
    // is in the window only while open: they are checked once it opens.
    constexpr std::array<std::string_view, 28> ids{
        "gallery.authoring.undo",           "gallery.authoring.redo",
        "gallery.authoring.bars.location-x", "gallery.authoring.bars.location-y",
        "gallery.authoring.bars.location-z", "gallery.authoring.bars.scale",
        "gallery.authoring.bars.overlay",   "gallery.authoring.vector.x",
        "gallery.authoring.vector.y",       "gallery.authoring.vector.z",
        "gallery.authoring.sweep.box.0",    "gallery.authoring.sweep.box.5",
        "gallery.authoring.pie.open",       "gallery.authoring.pie.surface",
        "gallery.authoring.ramp.surface",   "gallery.authoring.ramp.colour",
        "gallery.authoring.curve.surface",  "gallery.authoring.curve.reset",
        "gallery.authoring.menu.open",      "gallery.authoring.panels.transform.header",
        "gallery.authoring.panels.overlay", "gallery.authoring.eyedropper.pick",
        "gallery.authoring.eyedropper.swatch", "gallery.authoring.eyedropper.field",
        "gallery.authoring.hotkey.field",   "gallery.authoring.decorator.mark",
        "gallery.authoring.ball.surface",   "gallery.authoring.status"};
    for (const std::string_view id : ids) {
        if (window.find(id) == nullptr) throw std::runtime_error("authoring pieces lacks " + std::string(id));
    }
    require(!(*find_as<Button>(window, "gallery.authoring.undo")).enabled.read(),
            "Undo starts disabled: nothing has been edited");

    // A value written to a bar shows on the status line.
    const std::shared_ptr<ValueBar> location_x = find_as<ValueBar>(window, "gallery.authoring.bars.location-x");
    const std::shared_ptr<ValueBar> location_y = find_as<ValueBar>(window, "gallery.authoring.bars.location-y");
    const std::shared_ptr<ValueBar> location_z = find_as<ValueBar>(window, "gallery.authoring.bars.location-z");
    const std::shared_ptr<ValueBar> scale = find_as<ValueBar>(window, "gallery.authoring.bars.scale");
    (*location_x).value = 2.5;
    require_status(window, "Location X: 2.50", "a bar's value shows on the status line");
    (*find_as<ValueBar>(window, "gallery.authoring.vector.y")).value = -1.25;
    require_status(window, "Vector: X 1.20, Y -1.25, Z 2.00", "the vector field reports its three values");

    // The checkbox sweep: one stroke from the first box across three more.
    std::array<std::shared_ptr<CheckBox>, 6> boxes{};
    for (std::size_t box = 0; box < boxes.size(); ++box) {
        boxes[box] = find_as<CheckBox>(window, "gallery.authoring.sweep.box." + std::to_string(box));
    }
    reveal_in_page_viewport(window, boxes[0]);
    const std::array<bool, 6> before{(*boxes[0]).checked.read(), (*boxes[1]).checked.read(),
                                     (*boxes[2]).checked.read(), (*boxes[3]).checked.read(),
                                     (*boxes[4]).checked.read(), (*boxes[5]).checked.read()};
    press(window, center(boxes[0]));
    move_to(window, center(boxes[1]));
    move_to(window, center(boxes[3]));
    release(window, center(boxes[3]));
    const bool swept = !before[0];
    require((*boxes[0]).checked.read() == swept && (*boxes[1]).checked.read() == swept &&
                (*boxes[2]).checked.read() == swept && (*boxes[3]).checked.read() == swept &&
                (*boxes[4]).checked.read() == before[4],
            "the sweep sets every box it crosses to the first box's new state, and no other");
    require_status_starts(window, "Sweep: ", "the sweep reports itself");

    // Undo puts the sweep back as one step; Redo does it again.
    const std::shared_ptr<Button> undo = find_as<Button>(window, "gallery.authoring.undo");
    const std::shared_ptr<Button> redo = find_as<Button>(window, "gallery.authoring.redo");
    require((*undo).enabled.read() && !(*redo).enabled.read(), "Undo is enabled after an edit, Redo is not");
    click(window, undo);
    for (std::size_t box = 0; box < boxes.size(); ++box) {
        require((*boxes[box]).checked.read() == before[box], "Undo restores the whole sweep");
    }
    require((*redo).enabled.read(), "Redo is enabled after an undo");
    click(window, redo);
    require((*boxes[2]).checked.read() == swept, "Redo applies the sweep again");

    // The colour ramp: a click on the bar adds a stop, a drag moves it, a
    // drag far below the bar removes it.
    const std::shared_ptr<DrawingSurface> ramp = find_as<DrawingSurface>(window, "gallery.authoring.ramp.surface");
    reveal_in_page_viewport(window, ramp);
    const Rect ramp_client = (*ramp).client_rectangle();
    const double bar_width = ramp_client.width - 16.0;
    const Point quarter = local_point(ramp, 8.0 + 0.25 * bar_width, 19.0);
    press(window, quarter);
    release(window, quarter);
    require((*ramp).accessible_name.read() == "Colour ramp, 4 stops", "a click on the bar adds a stop");
    const Point marker = local_point(ramp, 8.0 + 0.25 * bar_width, 44.0);
    const Point moved_marker = local_point(ramp, 8.0 + 0.35 * bar_width, 44.0);
    press(window, marker);
    move_to(window, moved_marker);
    release(window, moved_marker);
    require_status(window, "Ramp: stop 2 at 35%", "a stop moves with its marker");
    const Point dropped = local_point(ramp, 8.0 + 0.35 * bar_width, 110.0);
    press(window, moved_marker);
    move_to(window, dropped);
    release(window, dropped);
    require((*ramp).accessible_name.read() == "Colour ramp, 3 stops", "a stop dragged far below the bar goes");

    // The curve editor: a click on the curve adds a point there (the
    // default curve passes through the middle), Delete removes it.
    const std::shared_ptr<DrawingSurface> curve = find_as<DrawingSurface>(window, "gallery.authoring.curve.surface");
    reveal_in_page_viewport(window, curve);
    const Rect curve_client = (*curve).client_rectangle();
    const Point middle = local_point(curve, curve_client.width * 0.5, curve_client.height * 0.5);
    press(window, middle);
    release(window, middle);
    require((*curve).accessible_name.read() == "Curve, 5 points", "a click on the curve adds a point");
    static_cast<void>(window.dispatch_key({KeyAction::down, PhysicalKey::delete_forward}));
    require((*curve).accessible_name.read() == "Curve, 4 points", "Delete removes the selected point");

    // The pie menu: Open pie, then a click straight up picks the first item.
    const std::shared_ptr<DrawingSurface> pie = find_as<DrawingSurface>(window, "gallery.authoring.pie.surface");
    reveal_in_page_viewport(window, pie);
    click(window, window.find("gallery.authoring.pie.open"));
    const Rect pie_client = (*pie).client_rectangle();
    const double reach_x = 62.0 + 33.0 + 2.0;
    const double reach_y = 62.0 + 10.0 + 2.0;
    const double centre_x = std::clamp(pie_client.width * 0.5, reach_x, std::max(reach_x, pie_client.width - reach_x));
    const double centre_y = std::clamp(pie_client.height * 0.5, reach_y, std::max(reach_y, pie_client.height - reach_y));
    const Point up = local_point(pie, centre_x, centre_y - 62.0);
    press(window, up);
    release(window, up);
    require_status(window, "Pie: picked Move", "a click on the top item picks it");

    // Panel reorder: the first panel's grip dragged below the last.
    const std::shared_ptr<DrawingSurface> transform =
        find_as<DrawingSurface>(window, "gallery.authoring.panels.transform.header");
    const std::shared_ptr<DrawingSurface> visibility =
        find_as<DrawingSurface>(window, "gallery.authoring.panels.visibility.header");
    reveal_in_page_viewport(window, transform);
    const Rect transform_client = (*transform).client_rectangle();
    const Point grip = local_point(transform, 6.0, transform_client.height * 0.5);
    const Rect last = (*visibility).absolute_bounds();
    const Point below{grip.x, last.bottom() + 40.0};
    press(window, grip);
    move_to(window, below);
    release(window, below);
    require_status(window, "Panels: Transform moved to place 3", "a grip drag reorders the panels");
    window.perform_layout();
    require((*transform).absolute_bounds().y > (*visibility).absolute_bounds().y, "the moved panel is laid out last");
    click(window, undo);
    window.perform_layout();
    require((*transform).absolute_bounds().y < (*visibility).absolute_bounds().y, "Undo puts the panel back first");

    // The multi-field drag: down across three bars, then sideways; one
    // amount for all, one undo step.
    reveal_in_page_viewport(window, location_x);
    const double x_before = (*location_x).value.read();
    const double y_before = (*location_y).value.read();
    const double z_before = (*location_z).value.read();
    const double scale_before = (*scale).value.read();
    const Point start = center(location_x);
    press(window, start);
    move_to(window, Point{start.x, center(location_y).y});
    move_to(window, Point{start.x, center(location_z).y});
    move_to(window, Point{start.x + 40.0, center(location_z).y});
    release(window, Point{start.x + 40.0, center(location_z).y});
    const double moved = (*location_x).value.read() - x_before;
    require(moved > 0.0, "the sideways drag moves the collected bars");
    require(std::fabs(((*location_y).value.read() - y_before) - moved) < 1e-9 &&
                std::fabs(((*location_z).value.read() - z_before) - moved) < 1e-9,
            "every collected bar moves by the same amount");
    require((*scale).value.read() == scale_before, "a bar the drag never crossed keeps its value");
    require_status_starts(window, "Multi-field: 3 bars moved by", "the multi-field drag reports itself");
    // The press left the focus on the first bar, inside the page.
    require(window.dispatch_key({KeyAction::down, PhysicalKey::z, Modifier::control}), "Ctrl+Z is the page's undo");
    require((*location_x).value.read() == x_before && (*location_y).value.read() == y_before &&
                (*location_z).value.read() == z_before,
            "one undo restores every bar of the multi-field drag");

    // Type-to-search in the menu: "ad cu" puts Add Cube first; Enter runs it.
    require(window.find("gallery.authoring.menu.search") == nullptr, "the closed menu's search is in no window");
    click(window, window.find("gallery.authoring.menu.open"));
    require(window.find("gallery.authoring.menu.list") != nullptr, "the open menu shows its list");
    const std::shared_ptr<SearchField> search = find_as<SearchField>(window, "gallery.authoring.menu.search");
    (*(*search).editor()).text = "ad cu";
    (*search).search_now();
    window.perform_layout();
    require(window.dispatch_key({KeyAction::down, PhysicalKey::enter}), "Enter in the open menu is taken");
    require_status(window, "Menu: ran Add Cube", "word-initial matching ranks Add Cube first");

    // The decorator cycles its states into the bar's label.
    const std::shared_ptr<DrawingSurface> decorator =
        find_as<DrawingSurface>(window, "gallery.authoring.decorator.mark");
    reveal_in_page_viewport(window, decorator);
    press(window, center(decorator));
    release(window, center(decorator));
    require((*find_as<ValueBar>(window, "gallery.authoring.decorator.bar")).label.read() == "Strength (keyed)",
            "the decorator's first click marks the value keyed");
}

} // namespace gallery_pages_tests
