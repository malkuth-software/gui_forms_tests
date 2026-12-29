// The class of a keyboard trap inside a control (WCAG 2.1.2) and of a Tab
// stop the user cannot see (WCAG 2.4.7): over every stock specimen
// (stock_specimens(), one row per control type), a control that holds Tab
// stops, entered by Tab, is left by Tab within its own number of stops,
// and every stop Tab focuses inside it lies wholly inside what its
// ancestors show once the window has laid out (a focused control is never
// in part out of view); and a control that reports scrolling content
// scrolls any control it holds wholly into view when that control takes
// the focus; and nothing with no laid-out area is a Tab stop. A
// PropertyList scrolled at large text kept every row's editor and reset
// button as Tab stops (b50): Tab walked them all,
// out of sight, before it left the list; it now has the Windows Forms
// PropertyGrid's model, the list one stop and the selected row's controls
// the only others.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/stock_specimens.hpp"
#include "gui_forms/display/types/display_types.hpp"
#include "gui_forms/layout/types/layout_types.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"

#include <algorithm>
#include <cstddef>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;

// The stable ID rule admits '-' and '.', not '_'.
std::string specimen_id(std::string_view control_id) {
    std::string id = "tab-leaves.";
    for (const char letter : control_id) {
        id += letter == '_' ? '-' : letter;
    }
    return id;
}

// recursion-bound: maximum_control_tree_depth; about 64 bytes per level
std::size_t count_tab_stops(const Control& control) {
    std::size_t stops = control.focusable.read() && control.tab_stop.read() && control.eligible_for_input() ? 1U : 0U;
    for (const Control::Ptr& child : control.children()) {
        stops += count_tab_stops(*child);
    }
    return stops;
}

bool inside(const Control& subject, const Control::Ptr& focused) {
    return focused && (focused.get() == &subject || subject.contains(*focused));
}

// Whether `control` shows wholly through every ancestor (within half a
// unit, the layout's rounding).
bool wholly_shown(const Control& control) {
    const Rect own = control.absolute_bounds();
    if (!(own.width > 0.0) || !(own.height > 0.0)) return false;
    // An overlay-plane control paints over the window, clipped by its
    // layer's own box only, not by the boxes of the controls it lies in.
    if (control.paint_plane() == PaintPlane::overlay) return true;
    Rect seen = own;
    for (Control::Ptr ancestor = control.parent(); ancestor; ancestor = (*ancestor).parent()) {
        seen = Rect::intersection(seen, (*ancestor).absolute_bounds());
        if ((*ancestor).paint_plane() == PaintPlane::overlay) break;
    }
    constexpr double slack = 0.5;
    return seen.width + slack >= own.width && seen.height + slack >= own.height;
}

// The nearest control above `control` that reports scrolling content
// (Control::content_scrolls), or null.
const Control* scrolling_container(const Control& control) {
    for (Control::Ptr ancestor = control.parent(); ancestor; ancestor = (*ancestor).parent()) {
        if ((*ancestor).content_scrolls()) return ancestor.get();
    }
    return nullptr;
}

// The focusable controls inside `control` whose nearest scrolling
// container is `root` or lies inside it (not the walk's own holder), in
// tree order.
// recursion-bound: maximum_control_tree_depth; about 64 bytes per level
void collect_scrolled(const Control& root, const Control::Ptr& control, std::vector<Control::Ptr>& found) {
    for (const Control::Ptr& child : (*control).children()) {
        const Control* const container = scrolling_container(*child);
        const bool held = container != nullptr && (container == &root || root.contains(*container));
        if (held && (*child).focusable.read() && (*child).eligible_for_input()) found.push_back(child);
        collect_scrolled(root, child, found);
    }
}

void test_tab_leaves_every_control_and_stops_wholly_in_view() {
    std::string failures;
    std::string unscrolled;
    std::size_t walked = 0U;
    for (const StockSpecimen& row : stock_specimens()) {
        const StockSpecimenInstance instance = make_stock_specimen(row, StableId(specimen_id(row.control_id)));
        // The specimen, then a button after it: where Tab goes on leaving.
        const std::shared_ptr<Panel> holder = make_control<Panel>(StableId(specimen_id(row.control_id) + ".tab-walk"));
        (*instance.root).set_requested_bounds(Rect{0.0, 0.0, row.size.width, row.size.height});
        (*holder).add_child(instance.root);
        const std::shared_ptr<Button> after =
            make_control<Button>(StableId(specimen_id(row.control_id) + ".tab-walk.after"), "After");
        (*after).set_requested_bounds(Rect{0.0, row.size.height + 8.0, 96.0, 28.0});
        (*holder).add_child(after);
        Window window(holder, Size{std::max(row.size.width, 96.0), row.size.height + 44.0});
        // A reveal glides; the check reads where it ends.
        PresentationSettings calm = window.presentation_settings();
        calm.reduced_motion = true;
        window.set_presentation_settings(calm);
        window.perform_layout();
        present_stock_specimen(row, instance, window);
        window.perform_layout();
        // A root that does not scroll its content is laid out at least at
        // its content's size, as a form sizes it: the palette size clips
        // the sample content of a fixed card (a callout, a wizard), which no
        // reveal can show. A scrolling root keeps the smaller size, so its
        // reveal of the focused control is checked.
        if (!(*instance.root).content_scrolls()) {
            const Size natural = (*instance.root).measure_for_layout(
                LayoutConstraint{max_content_extent(), max_content_extent()});
            const Size placed{std::max(row.size.width, natural.width), std::max(row.size.height, natural.height)};
            (*instance.root).set_requested_bounds(Rect{0.0, 0.0, placed.width, placed.height});
            (*after).set_requested_bounds(Rect{0.0, placed.height + 8.0, 96.0, 28.0});
            window.resize(Size{std::max(placed.width, 96.0), placed.height + 44.0});
            window.perform_layout();
        }
        // A modal layer holds the focus by design.
        if (window.active_focus_scope_root()) continue;
        // The class rule: a control that reports scrolling content has a
        // scroll range covering it, so focusing any control it holds shows
        // that control whole (ScrollControlIntoView). A FontDialog and a
        // TableLayoutPanelCompat reported scrolling with no range and
        // clipped (b55).
        std::vector<Control::Ptr> scrolled;
        collect_scrolled(*instance.root, instance.root, scrolled);
        for (const Control::Ptr& inner : scrolled) {
            if (!window.request_focus(inner)) continue;
            window.perform_layout();
            const Control::Ptr focused = window.focused_control();
            if (focused && !wholly_shown(*focused)) {
                unscrolled += ' ' + std::string(row.control_id) + " (" +
                              std::string((*focused).stable_id().value()) + ')';
            }
        }
        Control& subject = *instance.subject;
        const std::size_t stops = count_tab_stops(subject);
        if (stops == 0U) continue;
        // Enter the subject by Tab from the button after it.
        if (!window.request_focus(after)) continue;
        bool entered = false;
        for (std::size_t step = 0U; step < 4U * stops + 16U && !entered; ++step) {
            if (!window.move_focus(true)) break;
            window.perform_layout();
            entered = inside(subject, window.focused_control());
        }
        if (!entered) continue;
        ++walked;
        std::size_t steps = 0U;
        bool left = false;
        std::string hidden;
        std::string empty;
        while (steps <= stops + 1U) {
            const Control::Ptr focused = window.focused_control();
            if (!inside(subject, focused)) {
                left = true;
                break;
            }
            // Nothing with no laid-out area takes the focus by Tab, as
            // nothing invisible takes a press.
            const Rect area = (*focused).committed_arranged_bounds();
            if (empty.empty() && !(area.width > 0.0 && area.height > 0.0)) {
                empty = std::string((*focused).stable_id().value());
            }
            if (hidden.empty() && !wholly_shown(*focused)) hidden = std::string((*focused).stable_id().value());
            if (!window.move_focus(true)) break;
            window.perform_layout();
            ++steps;
        }
        if (!left) {
            failures += ' ' + std::string(row.control_id) + " (Tab stays inside after " + std::to_string(steps) +
                        " presses, " + std::to_string(stops) + " stops)";
        }
        if (!empty.empty()) {
            failures += ' ' + std::string(row.control_id) + " (Tab focused " + empty + ", which has no area)";
        }
        if (!hidden.empty()) {
            failures += ' ' + std::string(row.control_id) + " (Tab focused " + hidden +
                        ", which its ancestors do not show whole)";
        }
    }
    if (!failures.empty()) {
        throw std::runtime_error("controls trap Tab or focus a stop not wholly in view:" + failures);
    }
    if (!unscrolled.empty()) {
        throw std::runtime_error("controls report scrolling content but focus leaves a control they hold "
                                 "in part out of view:" + unscrolled);
    }
    if (walked == 0U) throw std::runtime_error("no specimen held a Tab stop");
}

} // namespace

int main() {
    try {
        test_tab_leaves_every_control_and_stops_wholly_in_view();
        std::cout << "tab-leaves-control-tests: pass\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "tab-leaves-control-tests: fail: " << error.what() << '\n';
        return 1;
    }
}
