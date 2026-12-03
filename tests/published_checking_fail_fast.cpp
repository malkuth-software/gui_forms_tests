// Published checking's negative test (structure refactor S2-13): a test
// control answers paints_content differently after a segment has indexed it
// (its type constants were sampled at attach). With published checking on,
// the root's next read of that answer (paint_damage_bounds_of, at the
// settle of a paint mark) fails fast naming the control's type and the
// question. Run through cmake/expect_fail_fast.cmake:
//   plain    the answer changes, checking off: the root reads the sample
//            and the program ends normally ("published checking: ok");
//   shifted  the same with checking on: the fail-fast report, and never
//            "survived".

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"

#include <cstdio>
#include <memory>
#include <string_view>
#include <utility>

namespace {
using namespace gui_forms;

// A panel whose paints_content answer the test changes after it is indexed,
// which a real control type never does.
class ShiftingPanel final : public Panel {
public:
    explicit ShiftingPanel(StableId stable_id) : Panel(std::move(stable_id)) {}
    [[nodiscard]] bool paints_content() const noexcept override { return paints_; }
    void shift() noexcept { paints_ = !paints_; }

private:
    bool paints_{true};
};

int run(bool checking) {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("checking.fail.root"));
    std::shared_ptr<ShiftingPanel> shifting = make_control<ShiftingPanel>(StableId("checking.fail.shifting"));
    (*shifting).set_bounds(Rect{4.0, 4.0, 40.0, 20.0});
    (*root).add_child(shifting);
    Window window(root, Size{100.0, 60.0});
    window.perform_layout();
    static_cast<void>(window.take_damage());
    (*shifting).shift();
    detail::set_published_checking(checking);
    (*shifting).invalidate(Dirty::paint);
    static_cast<void>(window.take_damage());
    detail::set_published_checking(false);
    if (checking) {
        std::fputs("published checking: survived\n", stderr);
        return 1;
    }
    std::fputs("published checking: ok\n", stdout);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    const std::string_view mode = argc > 1 ? std::string_view{argv[1]} : std::string_view{"plain"};
    if (mode == "shifted") return run(true);
    return run(false);
}
