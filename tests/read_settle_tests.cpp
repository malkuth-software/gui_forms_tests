// The named settle for a control's reads (structure refactor stage C,
// SC-3): a mark read from another thread does not settle. Before SC-3,
// Control::dirty() read from a worker settled the window's pending touches
// on that thread; now it returns the stored value, changes nothing, and is
// counted with the wrong-thread rejections. The mark's own bits are set at
// the write; what the settle adds is the ancestors' subtree summary, which
// subtree_dirty() reads. Read again on the window's thread it settles and
// shows the mark.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/clip_tracking_painter.hpp"

#include <cstdint>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <string_view>
#include <thread>

namespace {
using namespace gui_forms;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_read_settle_tests: " << message << '\n';
    std::exit(1);
}

// The worker's read: the control's subtree summary, as stored.
void read_marks(const Control& control, Dirty& read) {
    read = control.subtree_dirty();
}

void test_a_mark_read_off_thread_does_not_settle() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("read.root"));
    std::shared_ptr<Panel> child = make_control<Panel>(StableId("read.child"));
    (*child).set_bounds(Rect{4.0, 4.0, 40.0, 20.0});
    (*root).add_child(child);
    Window window(root, Size{100.0, 60.0});
    window.perform_layout();
    test_support::ClipTrackingPainter painter{};
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, 100.0, 60.0}));
    static_cast<void>(window.take_damage());
    require(!has_dirty((*root).subtree_dirty(), Dirty::paint), "the root's subtree is still marked after a paint");
    const std::uint64_t rejected = window.metrics_snapshot().rejected_wrong_thread_operations;
    // The touch waits for its settle.
    (*child).invalidate(Dirty::paint);
    Dirty read{Dirty::none};
    std::thread worker(read_marks, std::cref(*root), std::ref(read));
    worker.join();
    require(!has_dirty(read, Dirty::paint), "a read from another thread settled the window");
    require(window.metrics_snapshot().rejected_wrong_thread_operations == rejected + 1U,
            "the read from another thread was not counted");
    require(has_dirty((*root).subtree_dirty(), Dirty::paint), "the read on the window's thread did not settle");
}

} // namespace

int main() {
    test_a_mark_read_off_thread_does_not_settle();
    std::cout << "gui_forms_read_settle_tests: pass\n";
    return 0;
}
