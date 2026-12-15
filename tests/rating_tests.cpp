// Rating (gui-study item 35): stars or pips over RangeControl. The tests
// hunt the input classes, not single cases:
// - a press on every item, its leading and trailing halves, whole and half
//   steps, and the same mirrored under right-to-left layout, lands on the
//   item's value;
// - every key lands on a step within the range, left and right swapped
//   when mirrored;
// - pressing the reached item clears the value, a drag onto another keeps
//   the one it reaches, and a hover changes nothing but paint;
// - the semantics publish the value, the minimum, the maximum and the step
//   for every range the control is given;
// - a value the program writes off a step is kept, and the parts follow
//   the item count.

#include "gui_forms/anatomy/types/anatomy_types.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/rating.hpp"
#include "gui_forms/window/window.hpp"

#include <cmath>
#include <cstddef>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;

int failures = 0;

void require(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}

[[nodiscard]] bool near(double left, double right) {
    return std::fabs(left - right) < 1e-9;
}

PointerEvent pointer(PointerAction action, Point at, PointerButton button) {
    PointerEvent event{};
    event.action = action;
    event.button = button;
    event.position = at;
    event.pointer_id = 1U;
    return event;
}

void click(Window& window, Point at) {
    static_cast<void>(window.dispatch_pointer(pointer(PointerAction::down, at, PointerButton::primary)));
    static_cast<void>(window.dispatch_pointer(pointer(PointerAction::up, at, PointerButton::primary)));
}

// A window holding one rating at (20, 20), 156 by 28.
struct Rig final {
    std::shared_ptr<Panel> root{make_control<Panel>(StableId("rating.root"))};
    std::shared_ptr<Rating> rating{make_control<Rating>(StableId("rating.under-test"))};
    std::unique_ptr<Window> window{};

    explicit Rig(bool mirrored) {
        (*rating).set_requested_bounds(Rect{20.0, 20.0, 156.0, 28.0});
        if (mirrored) {
            (*root).layout_direction = LayoutDirection::right_to_left;
        }
        (*root).add_child(rating);
        window = std::make_unique<Window>(root, Size{220.0, 80.0});
        (*window).perform_layout();
    }

    // The window point `share` of the way across item `index` from its
    // leading edge (the left, or the right when mirrored).
    [[nodiscard]] Point at(std::size_t index, double share, bool mirrored) const {
        const Rect item = (*rating).item_bounds(index);
        const Rect bounds = (*rating).absolute_bounds();
        const double across = mirrored ? item.width * (1.0 - share) : item.width * share;
        const Point point{bounds.x + item.x + across, bounds.y + item.y + item.height * 0.5};
        return point;
    }
};

void test_press_every_item() {
    for (const bool mirrored : {false, true}) {
        for (const bool half : {false, true}) {
            Rig rig(mirrored);
            Rating& rating = *rig.rating;
            rating.allow_half = half;
            const std::string where = std::string(mirrored ? "mirrored, " : "") + (half ? "half steps" : "whole steps");
            require(rating.item_count() == 5U, "press: five items by default (" + where + ")");
            for (std::size_t index = 0U; index < rating.item_count(); ++index) {
                // From a value no press reaches, so no press clears.
                rating.value = 0.0;
                click(*rig.window, rig.at(index, 0.25, mirrored));
                const double leading = half ? static_cast<double>(index) + 0.5 : static_cast<double>(index) + 1.0;
                require(near(rating.value.read(), leading),
                        "press: the leading half of item " + std::to_string(index) + " (" + where + ")");
                rating.value = 0.0;
                click(*rig.window, rig.at(index, 0.75, mirrored));
                require(near(rating.value.read(), static_cast<double>(index) + 1.0),
                        "press: the trailing half of item " + std::to_string(index) + " (" + where + ")");
            }
            if (mirrored) {
                const Rect first = rating.item_bounds(0U);
                const Rect last = rating.item_bounds(rating.item_count() - 1U);
                require(first.x > last.x, "press: a mirrored row leads from the right");
            }
        }
    }
}

void test_keys() {
    for (const bool mirrored : {false, true}) {
        for (const bool half : {false, true}) {
            Rig rig(mirrored);
            Rating& rating = *rig.rating;
            Window& window = *rig.window;
            rating.allow_half = half;
            const double step = half ? 0.5 : 1.0;
            const std::string where = std::string(mirrored ? "mirrored, " : "") + (half ? "half steps" : "whole steps");
            require(window.request_focus(rig.rating), "keys: the rating takes focus");
            const std::uint32_t forward = mirrored ? PhysicalKey::left : PhysicalKey::right;
            const std::uint32_t back = mirrored ? PhysicalKey::right : PhysicalKey::left;
            require(window.dispatch_key({KeyAction::down, PhysicalKey::home}) && near(rating.value.read(), 0.0),
                    "keys: Home is the minimum (" + where + ")");
            for (std::size_t press = 1U; press <= 12U; ++press) {
                static_cast<void>(window.dispatch_key({KeyAction::down, forward}));
                const double expected = std::fmin(step * static_cast<double>(press), 5.0);
                require(near(rating.value.read(), expected), "keys: forward moves one step (" + where + ")");
            }
            static_cast<void>(window.dispatch_key({KeyAction::down, back}));
            require(near(rating.value.read(), 5.0 - step), "keys: back moves one step (" + where + ")");
            static_cast<void>(window.dispatch_key({KeyAction::down, PhysicalKey::page_down}));
            require(near(rating.value.read(), 4.0 - step), "keys: Page Down moves one item (" + where + ")");
            static_cast<void>(window.dispatch_key({KeyAction::down, PhysicalKey::up}));
            require(near(rating.value.read(), 4.0), "keys: Up moves one step whatever the direction (" + where + ")");
            static_cast<void>(window.dispatch_key({KeyAction::down, PhysicalKey::end}));
            require(near(rating.value.read(), 5.0), "keys: End is the maximum (" + where + ")");
            // A program value off a step moves onto the nearest step.
            rating.value = 2.3;
            static_cast<void>(window.dispatch_key({KeyAction::down, forward}));
            require(near(rating.value.read(), half ? 2.5 : 3.0), "keys: a key lands on a step (" + where + ")");
        }
    }
}

void test_clear_drag_and_hover() {
    Rig rig(false);
    Rating& rating = *rig.rating;
    Window& window = *rig.window;
    click(window, rig.at(2U, 0.75, false));
    require(near(rating.value.read(), 3.0), "clear: a press sets three");
    click(window, rig.at(2U, 0.75, false));
    require(near(rating.value.read(), 0.0), "clear: pressing the reached item clears the value");
    // A press on the reached item, then a drag onto another: the drag wins.
    rating.value = 3.0;
    static_cast<void>(window.dispatch_pointer(pointer(PointerAction::down, rig.at(2U, 0.75, false),
                                                      PointerButton::primary)));
    static_cast<void>(window.dispatch_pointer(pointer(PointerAction::move, rig.at(4U, 0.75, false),
                                                      PointerButton::none)));
    require(near(rating.value.read(), 5.0), "drag: the drag follows the pointer");
    static_cast<void>(window.dispatch_pointer(pointer(PointerAction::up, rig.at(4U, 0.75, false),
                                                      PointerButton::primary)));
    require(near(rating.value.read(), 5.0), "drag: the release keeps what the drag reached");
    // A hover previews only.
    static_cast<void>(window.dispatch_pointer(pointer(PointerAction::move, rig.at(0U, 0.75, false),
                                                      PointerButton::none)));
    require(near(rating.value.read(), 5.0), "hover: the value is unchanged by a hover");
    // A press whose capture is lost clears nothing.
    static_cast<void>(window.dispatch_pointer(pointer(PointerAction::down, rig.at(4U, 0.75, false),
                                                      PointerButton::primary)));
    rating.set_pointer_capture(false);
    require(near(rating.value.read(), 5.0) && !rating.anatomy_states().contains(AnatomyState::pressed),
            "capture: a lost press clears nothing and stops tracking");
}

void test_semantics_and_ranges() {
    struct Range final {
        double minimum;
        double maximum;
        bool half;
        std::size_t items;
    };
    const std::vector<Range> ranges{{0.0, 5.0, false, 5U}, {0.0, 10.0, true, 10U}, {1.0, 4.0, false, 3U},
                                    {0.0, 2.5, true, 3U},  {0.0, 500.0, false, 100U}};
    for (const Range& range : ranges) {
        Rig rig(false);
        Rating& rating = *rig.rating;
        rating.set_range(range.minimum, range.maximum);
        rating.allow_half = range.half;
        rating.value = range.maximum;
        (*rig.window).perform_layout();
        const std::string where = std::to_string(range.minimum) + " to " + std::to_string(range.maximum);
        require(rating.item_count() == range.items, "range: the item count for " + where);
        const SemanticDescriptor semantics = rating.semantic_descriptor();
        require(semantics.role == SemanticRole::slider, "semantics: a slider (" + where + ")");
        require(semantics.numeric_value.present() && near(*semantics.numeric_value.value(), range.maximum) &&
                    semantics.minimum_value.present() && near(*semantics.minimum_value.value(), range.minimum) &&
                    semantics.maximum_value.present() && near(*semantics.maximum_value.value(), range.maximum),
                "semantics: the value, minimum and maximum (" + where + ")");
        require(semantics.small_step.present() && near(*semantics.small_step.value(), range.half ? 0.5 : 1.0),
                "semantics: the step (" + where + ")");
        require(rating.on_semantic_action(SemanticAction::set_value, "1.3") &&
                    near(rating.value.read(), range.half ? 1.5 : 1.0),
                "semantics: set-value lands on a step (" + where + ")");
        require(!rating.on_semantic_action(SemanticAction::set_value, "many"), "semantics: a non-number is refused");
        const Rating::Parts parts = rating.parts();
        require(parts.item.present && parts.focus.present, "parts: the row and its focus ring (" + where + ")");
        const Rect first = rating.item_bounds(0U);
        const Rect last = rating.item_bounds(range.items - 1U);
        require(!first.empty() && near(first.width, first.height) && last.x + last.width <= 156.0 + 1e-9,
                "parts: the items are squares inside the control (" + where + ")");
        require(rating.item_bounds(range.items).empty(), "parts: no item past the count (" + where + ")");
    }
    Rig rig(false);
    (*rig.rating).value = 3.7;
    require(near((*rig.rating).value.read(), 3.7), "program: a value off a step is kept");
    (*rig.rating).glyph = RatingGlyph::pip;
    require((*rig.rating).glyph.read() == RatingGlyph::pip, "program: the glyph is pips");
}

} // namespace

int main() {
    test_press_every_item();
    test_keys();
    test_clear_drag_and_hover();
    test_semantics_and_ranges();
    if (failures != 0) {
        std::cerr << failures << " rating check(s) failed\n";
        return 1;
    }
    return 0;
}
