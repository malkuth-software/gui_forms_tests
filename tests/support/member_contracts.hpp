#pragma once

// Contracts every control family's member tests check the same way
// (tests/members_*_tests.cpp), so a member a family adds is held to them
// without a test of its own: a property table's shape, and the Windows
// Forms mouse events a control raises by its click styles.

#include "gui_forms/binding/property_table/property_table.hpp"
#include "gui_forms/binding/value/binding_value.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/event/subscription_token/subscription_token.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/events/mouse_events/mouse_events.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/named_callbacks.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace gui_forms::test_support {

inline void require_contract(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

// A property table's shape: each entry's name is its descriptor's, no name
// repeats, the table begins with its base's entries in their order and adds
// at least one, the control resolves each name to the entry's kind, and a
// readable entry that reads a value reads one of the descriptor's kind.
inline void check_property_table(const Control& control, std::span<const PropertyEntry> table,
                                 std::span<const PropertyEntry> base, const std::string& type) {
    require_contract(table.size() > base.size(), type + ": the table adds entries to its base's");
    std::set<std::string_view> names;
    for (std::size_t index = 0U; index < table.size(); ++index) {
        const PropertyEntry& entry = table[index];
        const std::string label = type + "." + std::string(entry.name);
        require_contract(entry.describe != nullptr, label + ": the entry has a descriptor");
        const PropertyDescriptor& descriptor = entry.describe();
        require_contract(descriptor.name == entry.name, label + ": the entry's name is its descriptor's");
        require_contract(names.insert(entry.name).second, label + ": no name repeats in the table");
        if (index < base.size()) {
            require_contract(base[index].name == entry.name, label + ": the base's entries come first, in order");
        }
        const std::optional<PropertyDescriptor> resolved = control.property_descriptor(entry.name);
        require_contract(resolved.has_value() && (*resolved).kind == descriptor.kind,
                         label + ": the control resolves the name to the entry's kind");
        if (entry.read == nullptr || !descriptor.readable) continue;
        const BindingValue value = entry.read(control);
        if (std::holds_alternative<std::monostate>(value)) continue;
        require_contract(binding_value_kind(value) == descriptor.kind, label + ": a value read has the descriptor's kind");
    }
}

// How many of each Windows Forms mouse event one control raised.
struct MouseEventCounts final {
    int enter{};
    int move{};
    int leave{};
    int click{};
    int mouse_click{};
    int double_click{};
    int mouse_double_click{};
};

enum class MouseTarget { control, parent };

// The Windows Forms mouse events a control raises for a pointer that enters
// it, clicks, double-clicks and leaves (Control's mouse events): MouseEnter,
// MouseMove and MouseLeave always; Click and MouseClick on each release
// with ControlStyles::standard_click; and on the second release, with
// standard_double_click as well, DoubleClick and MouseDoubleClick instead.
inline void check_mouse_events_by_click_style(const std::shared_ptr<Control>& control, const std::string& type,
                                              MouseTarget target = MouseTarget::control) {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("members.mouse.root"));
    (*control).set_requested_bounds({20.0, 20.0, 120.0, 40.0});
    (*root).add_child(control);
    Window window(root, {240.0, 120.0});
    window.perform_layout();

    MouseEventCounts counts;
    std::vector<SubscriptionToken> tokens;
    tokens.push_back((*control).mouse_enter().subscribe(IncrementCounter<int>(counts.enter)));
    tokens.push_back((*control).mouse_move().subscribe(IncrementCounter<int, const MouseEventArgs&>(counts.move)));
    tokens.push_back((*control).mouse_leave().subscribe(IncrementCounter<int>(counts.leave)));
    tokens.push_back((*control).click().subscribe(IncrementCounter<int>(counts.click)));
    tokens.push_back((*control).mouse_click().subscribe(IncrementCounter<int, const MouseEventArgs&>(counts.mouse_click)));
    tokens.push_back((*control).double_click().subscribe(IncrementCounter<int>(counts.double_click)));
    tokens.push_back(
        (*control).mouse_double_click().subscribe(IncrementCounter<int, const MouseEventArgs&>(counts.mouse_double_click)));

    const Point inside{80.0, 40.0};
    const Point outside{230.0, 110.0};
    if (target == MouseTarget::parent) {
        require_contract(window.hit_test(inside) == root, type + ": the panel receives input through a display");
    }
    // Enter, click, double-click (the host counts the second press), leave.
    const std::array<PointerAction, 6> actions{PointerAction::move, PointerAction::down, PointerAction::up,
                                               PointerAction::down, PointerAction::up,   PointerAction::move};
    const std::array<std::uint32_t, 6> clicks{0U, 1U, 1U, 2U, 2U, 0U};
    for (std::size_t step = 0U; step < actions.size(); ++step) {
        PointerEvent event{};
        event.action = actions[step];
        event.button = actions[step] == PointerAction::move ? PointerButton::none : PointerButton::primary;
        event.position = step + 1U == actions.size() ? outside : inside;
        event.pointer_id = 1U;
        event.click_count = clicks[step];
        static_cast<void>(window.dispatch_pointer(event));
    }

    if (target == MouseTarget::parent) {
        require_contract(counts.enter == 0 && counts.move == 0 && counts.leave == 0 &&
                             counts.click == 0 && counts.mouse_click == 0 &&
                             counts.double_click == 0 && counts.mouse_double_click == 0,
                         type + ": a pass-through display receives no mouse events");
        return;
    }
    const bool standard_click = (*control).has_style(ControlStyles::standard_click);
    const bool standard_double_click = standard_click && (*control).has_style(ControlStyles::standard_double_click);
    const int clicks_expected = standard_click ? (standard_double_click ? 1 : 2) : 0;
    const int double_clicks_expected = standard_double_click ? 1 : 0;
    require_contract(counts.enter == 1 && counts.move >= 1 && counts.leave == 1,
                     type + ": MouseEnter, MouseMove and MouseLeave follow the pointer");
    require_contract(counts.click == clicks_expected && counts.mouse_click == clicks_expected,
                     type + ": Click and MouseClick follow ControlStyles::standard_click");
    require_contract(counts.double_click == double_clicks_expected && counts.mouse_double_click == double_clicks_expected,
                     type + ": DoubleClick and MouseDoubleClick follow ControlStyles::standard_double_click");
}

} // namespace gui_forms::test_support
