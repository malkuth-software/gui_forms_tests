// Item pieces (structure refactor stage C, SC-10): a list's routine opens a
// PartItemScope around each row; with retained presenting and item pieces
// on, a scroll marked by Control::mark_items_moved keeps the rows specified
// before, which the routine then does not draw again, and presents them at
// their new places. Any other paint mark specifies every row again.
// - A test list of twelve rows, four shown, scrolled one row at a time:
//   after each step the window's drawing, flattened (every fill at its
//   absolute place, translations applied), equals the drawing with item
//   pieces off; with pieces on the routine draws only the row that entered
//   on a step, and every row after a content change.
// - The same steps under published checking reach the end.
// - A routine that never asks keep(), or asks after drawing (SC fix): the
//   row is drawn and never also kept; the drawing equals the drawing with
//   item pieces off.
// - A scroll and a resize before the same paint (SC fix): rows specified at
//   the old width are not kept at the new one; the drawing equals the
//   drawing with item pieces off.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/engine/part_painting/part_painting.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"
#include "support/flattening_painter.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_item_piece_tests: " << message << '\n';
    std::exit(1);
}

// Twelve rows of 10 units, four shown in a 40-unit viewport, scrolled by
// whole rows; each row a fill whose shade is its index (and the content
// revision).
// How the routine asks keep(): before drawing (right), never, or after
// drawing (wrong).
enum class KeepAsked : std::uint8_t { first, never, after };

class RowList final : public Panel {
public:
    explicit RowList(StableId stable_id, KeepAsked asked = KeepAsked::first)
        : Panel(std::move(stable_id)), asked_(asked) {}

    void scroll_to(std::size_t top) {
        top_ = top;
        mark_items_moved();
    }
    void change_content() {
        ++revision_;
        invalidate(Dirty::paint);
    }
    [[nodiscard]] std::size_t rows_drawn() const noexcept { return rows_drawn_; }

    void on_paint(Painter& painter, Rect) override {
        const double width = client_rectangle().width;
        const Rect viewport{0.0, 0.0, width, 40.0};
        painter.fill_rect(viewport, Color{200U, 200U, 200U, 255U});
        painter.save();
        painter.clip_rect(viewport);
        for (std::size_t row = top_; row < top_ + 4U && row < 12U; ++row) {
            const double y = static_cast<double>(row - top_) * 10.0;
            const Rect bounds{0.0, y, width, 10.0};
            PartItemScope scope(painter, *this, PartItemIdentity{row, revision_}, bounds);
            if (asked_ == KeepAsked::first && scope.keep()) continue;
            ++rows_drawn_;
            const std::uint8_t shade = static_cast<std::uint8_t>(row * 10U + revision_);
            painter.fill_rect(Rect{2.0, y + 1.0, width - 4.0, 8.0}, Color{shade, 0U, 0U, 255U});
            if (asked_ == KeepAsked::after) static_cast<void>(scope.keep());
        }
        painter.restore();
    }

private:
    KeepAsked asked_{KeepAsked::first};
    std::size_t top_{};
    std::uint64_t revision_{};
    std::size_t rows_drawn_{};
};

std::string paint_log(Window& window) {
    window.perform_layout();
    test_support::FlatteningPainter painter{};
    const Size client = window.client_size();
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, client.width, client.height}));
    static_cast<void>(window.take_damage());
    return painter.log;
}

struct Steps final {
    std::vector<std::string> logs{};
    std::vector<std::size_t> drawn{};
};

Steps run_steps(bool pieces, KeepAsked asked = KeepAsked::first) {
    detail::set_item_pieces(pieces);
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("pieces.root"));
    std::shared_ptr<RowList> list = make_control<RowList>(StableId("pieces.list"), asked);
    (*list).set_bounds(Rect{4.0, 4.0, 60.0, 40.0});
    (*root).add_child(list);
    Window window(root, Size{80.0, 60.0});
    Steps steps{};
    steps.logs.push_back(paint_log(window));
    steps.drawn.push_back((*list).rows_drawn());
    for (std::size_t top = 1U; top <= 3U; ++top) {
        (*list).scroll_to(top);
        steps.logs.push_back(paint_log(window));
        steps.drawn.push_back((*list).rows_drawn());
    }
    (*list).change_content();
    steps.logs.push_back(paint_log(window));
    steps.drawn.push_back((*list).rows_drawn());
    (*list).scroll_to(2U);
    steps.logs.push_back(paint_log(window));
    steps.drawn.push_back((*list).rows_drawn());
    detail::set_item_pieces(true);
    return steps;
}

void test_kept_rows_present_as_drawn_rows() {
    const Steps on = run_steps(true);
    const Steps off = run_steps(false);
    require(on.logs.size() == off.logs.size(), "the step counts differ");
    for (std::size_t index = 0U; index < on.logs.size(); ++index) {
        require(on.logs[index] == off.logs[index], "a step draws differently with item pieces on");
    }
    // Off: every step draws the four shown rows.
    require(off.drawn[1] - off.drawn[0] == 4U, "with pieces off a scroll draws every shown row");
    // On: a one-row scroll draws only the row that entered; a content
    // change draws every row; a scroll back keeps the rows it had.
    require(on.drawn[0] == 4U, "the first paint draws the four rows");
    require(on.drawn[1] - on.drawn[0] == 1U, "a one-row scroll draws only the entered row");
    require(on.drawn[4] - on.drawn[3] == 4U, "a content change draws every shown row");
    require(on.drawn[5] - on.drawn[4] == 1U, "a scroll back draws only the row that entered");
}

std::vector<std::string> run_resize(bool pieces) {
    detail::set_item_pieces(pieces);
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("resize.root"));
    std::shared_ptr<RowList> list = make_control<RowList>(StableId("resize.list"));
    (*list).set_bounds(Rect{4.0, 4.0, 60.0, 40.0});
    (*root).add_child(list);
    Window window(root, Size{120.0, 60.0});
    std::vector<std::string> logs{};
    logs.push_back(paint_log(window));
    (*list).scroll_to(1U);
    (*list).set_bounds(Rect{4.0, 4.0, 90.0, 40.0});
    logs.push_back(paint_log(window));
    detail::set_item_pieces(true);
    return logs;
}

void test_a_row_is_never_both_kept_and_drawn() {
    const Steps off = run_steps(false);
    const Steps never = run_steps(true, KeepAsked::never);
    const Steps after = run_steps(true, KeepAsked::after);
    require(never.logs == off.logs, "a routine that never asks keep draws differently");
    require(after.logs == off.logs, "a routine that asks keep after drawing draws differently");
    require(never.drawn == off.drawn && after.drawn == off.drawn, "a row not kept by keep() was not drawn");
}

void test_a_resize_keeps_no_row() {
    const std::vector<std::string> on = run_resize(true);
    const std::vector<std::string> off = run_resize(false);
    require(on == off, "rows kept across a resize draw at the old width");
}

void test_item_pieces_under_checking() {
    detail::set_published_checking(true);
    static_cast<void>(run_steps(true));
    detail::set_published_checking(false);
}

} // namespace

int main() {
    // Item pieces exist only with retained presenting: with it off
    // (GUI_FORMS_DIAGNOSTICS=immediate-presenting) every row is drawn, and the file says
    // so and passes.
    if (!gui_forms::detail::retained_presenting()) {
        std::cout << "gui_forms_item_piece_tests: skipped, item pieces need retained presenting\n";
        return 0;
    }
    test_kept_rows_present_as_drawn_rows();
    test_item_pieces_under_checking();
    test_a_resize_keeps_no_row();
    test_a_row_is_never_both_kept_and_drawn();
    std::cout << "gui_forms_item_piece_tests: pass\n";
    return 0;
}
