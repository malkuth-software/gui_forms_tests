// The draw's paths (the draw engine, D-1, D-3): an ordinary frame is built
// as one frame batch and handed to the host painter in one draw_frame call;
// a frame the blend study counts takes the transaction (recorded, then
// replayed). Both issue the same calls to the painter, in the same order,
// and the batch's items come in drawing order.

#include "gui_forms/basic_controls.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/diagnostics/blend_study/blend_study.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/command_log_painter.hpp"

#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stxlib/optional.hpp>
#include <string>
#include <string_view>

namespace {
using namespace gui_forms;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_draw_path_tests: " << message << '\n';
    std::exit(1);
}

// One whole-window paint's single calls, and in `items` the batch's items
// (none when the frame took the transaction).
std::string paint_log(Window& window, std::string& items) {
    static_cast<void>(window.take_damage());
    gui_forms::test_support::CommandLogPainter painter{};
    const Size client = window.client_size();
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, client.width, client.height}));
    items = painter.items;
    return painter.log;
}

std::size_t line_count(const std::string& text) {
    std::size_t lines = 0U;
    for (const char character : text) {
        if (character == '\n') ++lines;
    }
    return lines;
}

// Where the first item drawn at `origin` (a chunk or a paint item) begins.
std::size_t first_item_at(const std::string& items, const std::string& origin) {
    const std::size_t chunk = items.find("chunk " + origin);
    const std::size_t item = items.find("paint_item " + origin);
    if (chunk == std::string::npos) return item;
    if (item == std::string::npos) return chunk;
    return chunk < item ? chunk : item;
}

// The first line where the batch's calls and the transaction's part, with
// a few lines of each around it, so a failing run names the call.
void report_first_difference(const std::string& batch, const std::string& transaction) {
    std::size_t line_start = 0U;
    std::size_t line = 0U;
    const std::size_t shorter = batch.size() < transaction.size() ? batch.size() : transaction.size();
    for (std::size_t index = 0U; index < shorter && batch[index] == transaction[index]; ++index) {
        if (batch[index] == '\n') {
            line_start = index + 1U;
            ++line;
        }
    }
    std::cerr << "gui_forms_draw_path_tests: the paths part at call line " << line << '\n';
    std::cerr << "batch:\n" << batch.substr(line_start, 600U) << '\n';
    std::cerr << "transaction:\n" << transaction.substr(line_start, 600U) << '\n';
}

void test_paths() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("path.root"));
    std::shared_ptr<Button> button = make_control<Button>(StableId("path.button"), "Draw");
    std::shared_ptr<Label> label = make_control<Label>(StableId("path.label"), "Straight");
    (*button).set_requested_bounds(Rect{10.0, 10.0, 90.0, 26.0});
    (*label).set_requested_bounds(Rect{10.0, 50.0, 120.0, 20.0});
    (*root).add_child(button);
    (*root).add_child(label);
    Window window(root, Size{200.0, 100.0});
    std::string items{};
    const std::string direct = paint_log(window, items);
    require(!window.frame_draw_counts().through_transaction, "an ordinary frame is handed over as a batch");
    require(window.frame_draw_counts().commands > 0U, "the batch counts its commands");
    require(!items.empty() && line_count(items) == window.frame_draw_counts().items,
            "the painter receives the frame's items in one draw_frame call");
    require(window.frame_draw_counts().batch_bytes == window.frame_draw_counts().items * sizeof(FrameBatchItem),
            "the batch's bytes are its items at their fixed size");
    // The button's first item comes before the label's: drawing order. A
    // picture whose calls the recorder mapped comes as paint items (drawing
    // plan, sub-plan 7), one with nothing mapped as a whole chunk.
    const std::size_t button_item = first_item_at(items, "10.000000 10.000000");
    const std::size_t label_item = first_item_at(items, "10.000000 50.000000");
    require(button_item != std::string::npos && label_item != std::string::npos && button_item < label_item,
            "the items come in drawing order");
    window.set_blend_study(stxlib::Optional<BlendStudyMode>::of(BlendStudyMode::counters));
    std::string transaction_items{};
    const std::string counted = paint_log(window, transaction_items);
    require(window.frame_draw_counts().through_transaction, "a frame the blend study counts takes the transaction");
    require(transaction_items.empty(), "the transaction's recording reaches the host painter, not a batch");
    window.set_blend_study(stxlib::Optional<BlendStudyMode>::of(BlendStudyMode::off));
    if (direct != counted) report_first_difference(direct, counted);
    require(direct == counted, "both paths issue the same calls in the same order");
}

} // namespace

int main() {
    test_paths();
    std::cout << "gui_forms_draw_path_tests: all tests passed\n";
    return EXIT_SUCCESS;
}
