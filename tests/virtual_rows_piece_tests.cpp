// VirtualRowsView's rows as item pieces (structure refactor stage C,
// SC-11): a scroll copies the pixels and marks the items moved, so the
// rows that stayed are kept and only the rows that entered are drawn by
// the delegate. The reference: forty rows of 20 units in a view showing
// five, scrolled by whole rows and by half a row, then a row's content
// refreshed and scrolled again; after each step the window's drawing,
// flattened to absolute places, equals the drawing with item pieces off,
// and the delegate is called no more often with pieces on than off. The
// same steps under published checking reach the end.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/virtual_rows_view.hpp"
#include "gui_forms/delegate.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/engine/part_painting/part_painting.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/flattening_painter.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_virtual_rows_piece_tests: " << message << '\n';
    std::exit(1);
}

// Rows of 20 units, each drawn as a fill whose shade is its row number and
// its content revision.
class Rows final {
public:
    void measure(VirtualRowMeasure& request) { request.height = 20.0; }
    void paint(VirtualRowPaint& request) {
        ++painted;
        const std::uint8_t shade = static_cast<std::uint8_t>((request.row.value * 5U + revision) % 256U);
        (*request.painter).fill_rect(Rect{request.bounds.x + 2.0, request.bounds.y + 2.0,
                                          request.bounds.width - 4.0, request.bounds.height - 4.0},
                                     Color{shade, 10U, 10U, 255U});
    }
    [[nodiscard]] VirtualRowsCallbacks callbacks() {
        VirtualRowsCallbacks bound{};
        bound.measure = Delegate<VirtualRowMeasure&>::bind<Rows, &Rows::measure>(*this);
        bound.paint = Delegate<VirtualRowPaint&>::bind<Rows, &Rows::paint>(*this);
        return bound;
    }

    std::size_t painted{};
    std::uint64_t revision{};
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
    std::size_t delegate_calls{};
};

Steps run_steps(bool pieces) {
    detail::set_item_pieces(pieces);
    Rows rows{};
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("rows.root"));
    std::shared_ptr<VirtualRowsView> view = make_control<VirtualRowsView>(StableId("rows.view"));
    (*view).set_estimated_row_height(20.0);
    (*view).set_row_callbacks(rows.callbacks());
    (*view).reset_rows(40U);
    (*view).set_bounds(Rect{4.0, 4.0, 160.0, 100.0});
    (*root).add_child(view);
    Window window(root, Size{200.0, 120.0});
    Steps steps{};
    steps.logs.push_back(paint_log(window));
    const std::array<double, 5> offsets{20.0, 40.0, 50.0, 90.0, 60.0};
    for (const double offset : offsets) {
        (*view).scroll_to_offset(offset);
        steps.logs.push_back(paint_log(window));
    }
    rows.revision = 1U;
    (*view).refresh_rows(VirtualRowIndex{0U}, 40U);
    steps.logs.push_back(paint_log(window));
    (*view).scroll_to_offset(80.0);
    steps.logs.push_back(paint_log(window));
    steps.delegate_calls = rows.painted;
    detail::set_item_pieces(true);
    return steps;
}

void test_kept_rows_draw_as_the_delegate_would() {
    const Steps on = run_steps(true);
    const Steps off = run_steps(false);
    require(on.logs.size() == off.logs.size(), "the step counts differ");
    for (std::size_t index = 0U; index < on.logs.size(); ++index) {
        require(on.logs[index] == off.logs[index], "a step draws differently with item pieces on");
    }
    require(on.delegate_calls <= off.delegate_calls, "item pieces called the delegate more often");
}

void test_rows_as_pieces_under_checking() {
    detail::set_published_checking(true);
    static_cast<void>(run_steps(true));
    detail::set_published_checking(false);
}

} // namespace

int main() {
    test_kept_rows_draw_as_the_delegate_would();
    test_rows_as_pieces_under_checking();
    std::cout << "gui_forms_virtual_rows_piece_tests: pass\n";
    return 0;
}
