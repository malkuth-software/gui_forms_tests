// What is hidden is not drawn (K-4): sweep_hidden_commands over a frame
// batch marks a command skipped only when its reach lies wholly inside an
// opaque rectangle a later item leaves, within the same group scope, never
// on unfolded chunks; draw_frame's default skips what it marks.

#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "src/core/display/chunk/display_chunk.hpp"
#include "src/core/display/frame_batch/frame_sweep.hpp"
#include "src/core/display/recording_painter/recording_painter.hpp"
#include "support/command_log_painter.hpp"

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
    std::cerr << "gui_forms_frame_sweep_tests: " << message << '\n';
    std::exit(1);
}

constexpr Color opaque{10U, 20U, 30U, 255U};
constexpr Color translucent{10U, 20U, 30U, 128U};
constexpr Rect area{0.0, 0.0, 200.0, 200.0};

std::shared_ptr<const detail::DisplayChunk> fill(Rect rect, Color color, bool folded = true) {
    detail::RecordingPainter recorder(nullptr, DeviceScale{1.0});
    recorder.set_folding(folded);
    recorder.fill_rect(rect, color);
    return recorder.finish(1U, PaintPlane::control, area);
}

FrameBatchItem chunk_item(const std::shared_ptr<const detail::DisplayChunk>& chunk) {
    FrameBatchItem item{};
    item.kind = FrameBatchItemKind::chunk;
    item.chunk = chunk.get();
    item.clip = area;
    item.local_clip = area;
    return item;
}

FrameBatchItem group_item(FrameBatchItemKind kind) {
    FrameBatchItem item{};
    item.kind = kind;
    item.clipped = true;
    item.clip = area;
    item.bounds = area;
    return item;
}

detail::FrameSweepScratch sweep(const std::vector<FrameBatchItem>& items) {
    FrameBatch batch{};
    batch.items = std::span<const FrameBatchItem>(items);
    batch.scale = 1.0;
    detail::FrameSweepScratch scratch{};
    gui_forms::test_support::CommandLogPainter measurer{};
    static_cast<void>(detail::sweep_hidden_commands(batch, measurer, scratch));
    return scratch;
}

void test_a_later_opaque_fill_hides_a_command_whole() {
    const std::shared_ptr<const detail::DisplayChunk> beneath = fill(Rect{20.0, 20.0, 30.0, 30.0}, opaque);
    const std::shared_ptr<const detail::DisplayChunk> cover = fill(Rect{0.0, 0.0, 100.0, 100.0}, opaque);
    const std::vector<FrameBatchItem> items{chunk_item(beneath), chunk_item(cover)};
    const detail::FrameSweepScratch scratch = sweep(items);
    require(scratch.skipped.size() == 2U && scratch.skipped[0] == 1U && scratch.skipped[1] == 0U,
            "a fill wholly under a later opaque fill is skipped; the cover is not");
    require(scratch.counts.commands_skipped == 1U && scratch.counts.pixels_skipped == 900U,
            "the sweep counts the command and its pixels");
}

void test_nothing_is_trimmed_or_hidden_by_translucency() {
    const std::shared_ptr<const detail::DisplayChunk> beneath = fill(Rect{80.0, 80.0, 40.0, 40.0}, opaque);
    const std::shared_ptr<const detail::DisplayChunk> cover = fill(Rect{0.0, 0.0, 100.0, 100.0}, opaque);
    const std::shared_ptr<const detail::DisplayChunk> glass = fill(Rect{0.0, 0.0, 200.0, 200.0}, translucent);
    const std::vector<FrameBatchItem> partly{chunk_item(beneath), chunk_item(cover)};
    require(sweep(partly).skipped[0] == 0U, "a command only partly covered is drawn whole");
    const std::vector<FrameBatchItem> under_glass{chunk_item(beneath), chunk_item(glass)};
    require(sweep(under_glass).skipped[0] == 0U, "a translucent fill hides nothing");
}

void test_never_across_a_group_scope() {
    const std::shared_ptr<const detail::DisplayChunk> small = fill(Rect{20.0, 20.0, 10.0, 10.0}, opaque);
    const std::shared_ptr<const detail::DisplayChunk> cover = fill(Rect{0.0, 0.0, 100.0, 100.0}, opaque);
    const std::vector<FrameBatchItem> inside_hidden_by_outside{
        group_item(FrameBatchItemKind::group_begin), chunk_item(small), group_item(FrameBatchItemKind::group_end),
        chunk_item(cover)};
    require(sweep(inside_hidden_by_outside).skipped[0] == 0U, "a cover outside a group hides nothing inside it");
    const std::vector<FrameBatchItem> outside_hidden_by_inside{
        chunk_item(small), group_item(FrameBatchItemKind::group_begin), chunk_item(cover),
        group_item(FrameBatchItemKind::group_end)};
    require(sweep(outside_hidden_by_inside).skipped[0] == 0U, "a cover inside a group hides nothing outside it");
    const std::vector<FrameBatchItem> both_inside{group_item(FrameBatchItemKind::group_begin), chunk_item(small),
                                                  chunk_item(cover), group_item(FrameBatchItemKind::group_end)};
    require(sweep(both_inside).skipped[1] == 1U, "within one group a later cover hides");
}

void test_unfolded_chunks_are_never_swept() {
    const std::shared_ptr<const detail::DisplayChunk> beneath = fill(Rect{20.0, 20.0, 30.0, 30.0}, opaque, false);
    const std::shared_ptr<const detail::DisplayChunk> cover = fill(Rect{0.0, 0.0, 100.0, 100.0}, opaque, false);
    const std::vector<FrameBatchItem> items{chunk_item(beneath), chunk_item(cover)};
    const detail::FrameSweepScratch scratch = sweep(items);
    require(scratch.counts.commands_skipped == 0U, "a root that records unfolded keeps its path: nothing skipped");
}

void test_draw_frame_skips_what_the_sweep_marks() {
    const std::shared_ptr<const detail::DisplayChunk> beneath = fill(Rect{20.0, 20.0, 30.0, 30.0}, opaque);
    const std::shared_ptr<const detail::DisplayChunk> cover = fill(Rect{0.0, 0.0, 100.0, 100.0}, opaque);
    const std::vector<FrameBatchItem> items{chunk_item(beneath), chunk_item(cover)};
    std::vector<std::uint8_t> stale(items.size(), 0U);
    detail::FrameSweepScratch scratch{};
    FrameBatch batch{};
    batch.items = std::span<const FrameBatchItem>(items);
    batch.stale = std::span<std::uint8_t>(stale);
    batch.scale = 1.0;
    batch.sweep = &scratch;
    gui_forms::test_support::CommandLogPainter painter{};
    require(painter.draw_frame(batch) == 1U, "only the cover is replayed");
    require(painter.log.find("fill_rect 20.000000") == std::string::npos, "the hidden fill reaches no painter");
}

} // namespace

int main() {
    test_a_later_opaque_fill_hides_a_command_whole();
    test_nothing_is_trimmed_or_hidden_by_translucency();
    test_never_across_a_group_scope();
    test_unfolded_chunks_are_never_swept();
    test_draw_frame_skips_what_the_sweep_marks();
    std::cout << "gui_forms_frame_sweep_tests: all tests passed\n";
    return EXIT_SUCCESS;
}
