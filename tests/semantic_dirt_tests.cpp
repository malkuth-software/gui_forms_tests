// Semantics and accessibility dirt (structure refactor stage C, SC-16 fix
// 1): Dirty::semantics and Dirty::accessibility on a control are cleared
// when the window's semantic snapshot reaches its stable pass over it,
// which they were never before. A read straight after the mark still sees
// them.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <string_view>

namespace {
using namespace gui_forms;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_semantic_dirt_tests: " << message << '\n';
    std::exit(1);
}

void test_the_stable_snapshot_clears_semantic_dirt() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("dirt.root"));
    std::shared_ptr<Panel> child = make_control<Panel>(StableId("dirt.child"));
    (*child).set_bounds(Rect{4.0, 4.0, 40.0, 20.0});
    (*root).add_child(child);
    Window window(root, Size{100.0, 60.0});
    window.perform_layout();
    (*child).invalidate(Dirty::semantics | Dirty::accessibility);
    require(has_dirty((*child).dirty(), Dirty::semantics), "the mark is read straight after it");
    static_cast<void>(window.semantic_snapshot());
    require(!has_dirty((*child).dirty(), Dirty::semantics) && !has_dirty((*child).dirty(), Dirty::accessibility),
            "the stable snapshot cleared the semantics and accessibility dirt");
}

} // namespace

int main() {
    test_the_stable_snapshot_clears_semantic_dirt();
    std::cout << "gui_forms_semantic_dirt_tests: pass\n";
    return 0;
}
