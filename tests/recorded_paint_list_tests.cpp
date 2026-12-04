// The recorder's paint list (drawing plan, sub-plans 2, 4 and 7): what
// RecordingPainter::finish writes into the chunk's list.
// - Sub-plan 2: a picture's commands are covered by legacy items in order,
//   with its extent (in its device space) and the state at their first
//   command; an empty recording writes none.

#include "gui_forms/display/types/display_types.hpp"
#include "gui_forms/engine/types/engine_types.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_marks/paint_marks.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "src/core/display/chunk/display_chunk.hpp"
#include "src/core/display/paint_list/paint_list.hpp"
#include "src/core/display/paint_list/paint_list_writer.hpp"
#include "src/core/display/recording_painter/recording_painter.hpp"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <string_view>

namespace {
using namespace gui_forms;
using namespace gui_forms::detail;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_recorded_paint_list_tests: " << message << '\n';
    std::exit(1);
}

std::shared_ptr<const DisplayChunk> finish(RecordingPainter& recorder) {
    return recorder.finish(1U, PaintPlane::control, Rect{0.0, 0.0, 200.0, 100.0});
}

// Every command of `chunk` lies in exactly one legacy item, or is a state
// call, a scope delimiter or an item's call; ranges never overlap and keep
// the commands' order.
bool legacy_ranges_ordered(const DisplayChunk& chunk) {
    const PaintList& list = chunk.paint_list();
    std::uint32_t next = 0U;
    for (const PaintItem& item : list.items()) {
        if (item.kind != PaintItemKind::legacy) continue;
        const LegacyPayload& legacy = list.legacy(item);
        if (legacy.first < next || legacy.end < legacy.first || legacy.end > chunk.commands().size()) return false;
        next = legacy.end;
    }
    return true;
}

// `rect` times `scale`.
Rect scaled(Rect rect, double scale) {
    return Rect{rect.x * scale, rect.y * scale, rect.width * scale, rect.height * scale};
}

// A drawing no sub-plan maps (a pattern has no kind): it stays legacy.
void draw_checker(RecordingPainter& recorder, Rect rect) {
    CheckerPattern pattern{};
    pattern.cell = 4.0;
    pattern.first = Color{0, 0, 0, 255};
    pattern.second = Color{255, 255, 255, 255};
    recorder.fill_checker(rect, pattern);
}

void test_one_legacy_item_per_picture() {
    {
        RecordingPainter recorder;
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        require((*chunk).paint_list().empty() && (*chunk).paint_list().closed(),
                "an empty recording writes no item");
    }
    for (const bool folded : {true, false}) {
        RecordingPainter recorder;
        recorder.set_folding(folded);
        recorder.save();
        recorder.translate(Point{5.0, 5.0});
        recorder.clip_rect(Rect{0.0, 0.0, 50.0, 50.0});
        draw_checker(recorder, Rect{0.0, 0.0, 20.0, 20.0});
        recorder.restore();
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        const PaintList& list = (*chunk).paint_list();
        require(list.size() == 1U && list.count_of(PaintItemKind::legacy) == 1U && list.closed() &&
                    list.dropped() == 0U,
                "one legacy item for the picture");
        const PaintItem& item = list.item(0U);
        const LegacyPayload& legacy = list.legacy(item);
        require(legacy.first == 0U && legacy.end == (*chunk).commands().size(), "it covers every command");
        require((*chunk).extent().has_value() && item.box == *(*chunk).extent(), "its box is the picture's extent");
        require(item.plane == PaintPlane::control && !item.replaces() && !item.has_covers(),
                "a legacy item blends");
        if (folded) {
            require(legacy.state_offset == Point{5.0, 5.0} && legacy.state_clipped &&
                        legacy.state_clip == Rect{5.0, 5.0, 50.0, 50.0},
                    "folded: the state at its first command, in the picture's coordinates");
        } else {
            require(legacy.state_offset == Point{} && !legacy.state_clipped,
                    "unfolded: the range starts from no state, its state calls inside it");
        }
        require(legacy_ranges_ordered(*chunk), "the range lies within the commands");
    }
    {
        RecordingPainter recorder(nullptr, DeviceScale{2.0});
        draw_checker(recorder, Rect{10.0, 10.0, 20.0, 20.0});
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        const PaintList& list = (*chunk).paint_list();
        require(list.size() == 1U && (*chunk).extent().has_value() &&
                    list.item(0U).box == scaled(*(*chunk).extent(), 2.0),
                "the box is in the picture's device space");
    }
}

} // namespace

int main() {
    test_one_legacy_item_per_picture();
    return 0;
}
