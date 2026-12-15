// A container laid out again for one child's change asks its other children
// nothing new, so they are answered from their measure caches and their
// measure() never runs (retained layout: lay out on change, measure only
// what is measure-dirty). The class: a container's arrange or extent that
// measures its children uncached (ScrollableControl's scroll extent asked
// get_preferred_size, so every auto-size sibling of a changed child was
// measured again, and a colour-scheme switch that changed one label's font
// measured every label beside it). The containers are a table: a stock
// container that lays out by anchors and docks joins it.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/group_box.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/scrollable_control.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"

#include <array>
#include <cstddef>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace {

using namespace gui_forms;

int failures = 0;

void require(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

// A label that counts the calls of its measure().
class CountingLabel final : public Label {
public:
    CountingLabel(StableId stable_id, std::string text, std::size_t& measures)
        : Label(std::move(stable_id), std::move(text)), measures_(measures) {}

    Size measure(Size available) override {
        ++measures_;
        const Size measured = Label::measure(available);
        return measured;
    }

private:
    std::size_t& measures_;
};

std::shared_ptr<Control> make_panel() { return make_control<Panel>(StableId("container")); }
std::shared_ptr<Control> make_scrollable() { return make_control<ScrollableControl>(StableId("container")); }
std::shared_ptr<Control> make_group_box() { return make_control<GroupBox>(StableId("container"), "Group"); }

std::shared_ptr<Control> make_scrolling_panel() {
    std::shared_ptr<Panel> panel = make_control<Panel>(StableId("container"));
    (*panel).auto_scroll = true;
    return panel;
}

struct ContainerCase final {
    std::string_view name;
    std::shared_ptr<Control> (*make)();
};

const std::array<ContainerCase, 4> container_cases{{
    {.name = "Panel", .make = &make_panel},
    {.name = "Panel with auto_scroll", .make = &make_scrolling_panel},
    {.name = "ScrollableControl", .make = &make_scrollable},
    {.name = "GroupBox", .make = &make_group_box},
}};

// The container as the window's root, and inside a root panel.
void check_container(const ContainerCase& container_case, bool nested) {
    const std::string name = std::string(container_case.name) + (nested ? " (nested)" : "");
    std::size_t changed_measures = 0U;
    std::size_t sibling_measures = 0U;
    const std::shared_ptr<Control> container = container_case.make();
    const std::shared_ptr<CountingLabel> changed =
        make_control<CountingLabel>(StableId("changed"), "Short", changed_measures);
    const std::shared_ptr<CountingLabel> sibling =
        make_control<CountingLabel>(StableId("sibling"), "Sibling", sibling_measures);
    (*changed).auto_size = true;
    (*sibling).auto_size = true;
    (*sibling).set_bounds({0.0, 40.0, 0.0, 0.0});
    (*container).add_child(changed);
    (*container).add_child(sibling);
    std::shared_ptr<Control> root = container;
    if (nested) {
        root = make_control<Panel>(StableId("root"));
        (*container).set_bounds({10.0, 10.0, 280.0, 180.0});
        (*root).add_child(container);
    }
    Window window(root, Size{300.0, 200.0});
    window.perform_layout();
    require(changed_measures > 0U && sibling_measures > 0U, name + ": the first layout measures both labels");
    const std::size_t changed_before = changed_measures;
    const std::size_t sibling_before = sibling_measures;
    (*changed).text = "A much longer text";
    window.perform_layout();
    require(changed_measures > changed_before, name + ": the changed label is measured again");
    require(sibling_measures == sibling_before, name + ": its sibling is answered from its measure cache");
}

} // namespace

int main() {
    for (const ContainerCase& container_case : container_cases) {
        check_container(container_case, false);
        check_container(container_case, true);
    }
    if (failures != 0) {
        std::cerr << failures << " sibling measure check(s) failed\n";
        return 1;
    }
    std::cout << "sibling measures: a container laid out for one child measures no unchanged sibling\n";
    return 0;
}
