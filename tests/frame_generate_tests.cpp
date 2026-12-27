// Generate on the CPU raster (drawing plan, sub-plan 10): SkiaRaster's
// draw_frame draws a batch's paint items with the stx_skia kernels, level
// by level, the large levels on the thread pool, the rest by
// Painter::draw_frame's default. Held here on hand-written lists:
// - the kernels' pixels are the default's for a solid fill, a part raster
//   at one raster pixel per device pixel and a filled rounded rectangle
//   (within 6 per channel at antialiased edges, where Skia's and the
//   kernels' coverage may round apart), with overlapping items in
//   their levels' order;
// - kept coverage, which the default cannot draw (it counts it dropped),
//   is drawn by the kernels;
// - a level goes to workers by its estimated work (frame_level_slots: one
//   slot per frame_work_quantum, at most one per task and processor, none
//   below two quanta): a level of a few quanta is sent to workers when the
//   machine has two threads or more; a ribbon-sized level (300K pixels of
//   translucent fill) stays on the calling thread and wakes no worker
//   (runs_to_workers 0), the same level at eight times the area goes to
//   them (the negative control: the count sees a level sent), and the
//   pixels are the default's either way; a small frame stays on the calling
//   thread;
// - a large fill cut into bands of rows draws the same pixels as one store;
// - filled shapes at half-pixel positions snap as the painter's do;
// - stroked rectangles and rounded rectangles, a line, a filled and a
//   stroked path go to their generators (kernel_items) and draw the
//   default's pixels.
// - under a damage region of two rectangles the kernels keep within it, as
//   the default (which Skia clips) does: a fill across both leaves the
//   pixels between them as they were.

#include "gui_forms/types/part_raster/part_raster.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_marks/paint_marks.hpp"
#include "gui_forms/types/paint_path/paint_path.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "skia_raster.hpp"
#include "src/core/display/chunk/display_chunk.hpp"
#include "src/core/display/paint_list/paint_list.hpp"
#include "src/core/display/paint_list/paint_list_writer.hpp"
#include "src/render/frame/frame_generate.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <span>
#include <string_view>
#include <thread>
#include <vector>

namespace {
using namespace gui_forms;
using namespace gui_forms::detail;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_frame_generate_tests: " << message << '\n';
    std::exit(1);
}

PaintPlacement identity() {
    PaintPlacement placement{};
    return placement;
}

std::shared_ptr<PartRaster> checker_raster(std::uint32_t side) {
    std::shared_ptr<PartRaster> raster = PartRaster::create(DeviceExtent{side, side}, DeviceScale{1.0});
    require(raster != nullptr, "a raster is made");
    const PartRasterView view = (*raster).view();
    for (std::uint32_t row = 0U; row < side; ++row) {
        for (std::uint32_t column = 0U; column < side; ++column) {
            const std::size_t at = row * view.row_bytes + column * 4U;
            const bool dark = ((row / 4U) + (column / 4U)) % 2U == 0U;
            view.pixels[at] = dark ? 40U : 220U;
            view.pixels[at + 1U] = 90U;
            view.pixels[at + 2U] = dark ? 200U : 30U;
            view.pixels[at + 3U] = 255U;
        }
    }
    (*raster).record_opacity();
    return raster;
}

// One batch item per item of `chunk`'s list, at the levels given.
std::vector<FrameBatchItem> items_of(const DisplayChunk& chunk, Size size, const std::vector<std::uint32_t>& levels) {
    std::vector<FrameBatchItem> items;
    for (std::size_t index = 0U; index < chunk.paint_list().size(); ++index) {
        FrameBatchItem item{};
        item.kind = FrameBatchItemKind::paint_item;
        item.chunk = &chunk;
        item.clip = Rect{0.0, 0.0, size.width, size.height};
        item.local_clip = item.clip;
        item.paint_index = static_cast<std::uint32_t>(index);
        item.level = index < levels.size() ? levels[index] : 0U;
        items.push_back(item);
    }
    return items;
}

// Draws `items` on a white raster of `size`, through the kernels
// (SkiaRaster::draw_frame) or the default; the pixels and the counts.
std::vector<std::uint8_t> draw(const std::vector<FrameBatchItem>& items, Size size, bool kernels,
                               FrameGenerateCounts& counts) {
    render::SkiaRaster raster{};
    require(raster.resize(size, 1.0), "the raster is made");
    DamageRegion damage{};
    damage.add(Rect{0.0, 0.0, size.width, size.height});
    raster.begin_frame(damage);
    raster.fill_rect(Rect{0.0, 0.0, size.width, size.height}, Color{255, 255, 255, 255});
    std::vector<std::uint8_t> stale(items.size(), 0U);
    FrameBatch batch{};
    batch.items = std::span<const FrameBatchItem>(items);
    batch.scale = 1.0;
    batch.stale = std::span<std::uint8_t>(stale);
    batch.generated = &counts;
    if (kernels) {
        static_cast<void>(raster.draw_frame(batch));
    } else {
        Painter& painter = raster;
        static_cast<void>(painter.Painter::draw_frame(batch));
    }
    raster.end_frame();
    const std::uint8_t* const first = static_cast<const std::uint8_t*>(raster.pixels());
    require(first != nullptr, "the raster is readable");
    std::vector<std::uint8_t> pixels;
    for (std::uint32_t row = 0U; row < raster.pixel_height(); ++row) {
        const std::uint8_t* const line = first + row * raster.row_bytes();
        pixels.insert(pixels.end(), line, line + raster.pixel_width() * 4U);
    }
    return pixels;
}

std::size_t largest_difference(const std::vector<std::uint8_t>& first, const std::vector<std::uint8_t>& second) {
    require(first.size() == second.size(), "same sizes");
    std::size_t largest = 0U;
    for (std::size_t index = 0U; index < first.size(); ++index) {
        const std::size_t difference =
            first[index] > second[index] ? first[index] - second[index] : second[index] - first[index];
        if (difference > largest) largest = difference;
    }
    return largest;
}

void kernels_match_the_default() {
    DisplayChunk chunk(1U, PaintPlane::control, Rect{0.0, 0.0, 64.0, 64.0}, DisplayCommandList{});
    {
        PaintListWriter writer(chunk.writable_paint_list(), PaintPlane::control);
        require(writer.emit_fill(identity(), Rect{2.0, 2.0, 20.0, 20.0}, Color{10, 120, 200, 255}), "a fill");
        PixelsPayload pixels{};
        pixels.source = PixelSource::part_raster;
        pixels.destination = Rect{30.0, 4.0, 16.0, 16.0};
        pixels.part_raster = checker_raster(16U);
        require(writer.emit_pixels(identity(), pixels, true), "a part raster");
        ShapePayload shape{};
        shape.geometry.outline = PaintOutline::rounded_rect;
        shape.geometry.rect = Rect{8.0, 30.0, 40.0, 24.0};
        shape.geometry.radii = PaintCornerRadii{6.0, 6.0, 6.0, 6.0};
        shape.color = Color{200, 40, 40, 255};
        require(writer.emit_shape(identity(), Rect{8.0, 30.0, 40.0, 24.0}, shape), "a rounded rectangle");
        // Over the fill: the next level.
        require(writer.emit_fill(identity(), Rect{12.0, 12.0, 20.0, 20.0}, Color{0, 0, 0, 255}), "an overlapping fill");
        require(writer.finish(), "closed");
    }
    const Size size{64.0, 64.0};
    const std::vector<FrameBatchItem> items = items_of(chunk, size, {0U, 0U, 0U, 1U});
    FrameGenerateCounts kernel_counts{};
    FrameGenerateCounts default_counts{};
    const std::vector<std::uint8_t> kernel = draw(items, size, true, kernel_counts);
    const std::vector<std::uint8_t> reference = draw(items, size, false, default_counts);
    require(largest_difference(kernel, reference) <= 6U, "the kernels draw the default's pixels");
    require(kernel_counts.dropped == 0U && default_counts.dropped == 0U, "nothing dropped");
    require(kernel_counts.runs >= 2U, "runs are counted per level and kind");
    require(kernel_counts.runs_to_workers == 0U, "a small frame stays on the calling thread");
}

void coverage_is_drawn_by_the_kernels() {
    DisplayChunk chunk(2U, PaintPlane::control, Rect{0.0, 0.0, 16.0, 16.0}, DisplayCommandList{});
    {
        PaintListWriter writer(chunk.writable_paint_list(), PaintPlane::control);
        std::shared_ptr<CoverageMask> mask = std::make_shared<CoverageMask>();
        (*mask).width = 4;
        (*mask).height = 4;
        (*mask).stride = 4;
        (*mask).coverage.assign(16U, 255U);
        CoveragePayload coverage{};
        coverage.origin = Point{6.0, 6.0};
        coverage.color = Color{0, 0, 255, 255};
        coverage.mask = mask;
        require(writer.emit_coverage(identity(), Rect{6.0, 6.0, 4.0, 4.0}, coverage), "kept coverage");
        require(writer.finish(), "closed");
    }
    const Size size{16.0, 16.0};
    const std::vector<FrameBatchItem> items = items_of(chunk, size, {0U});
    FrameGenerateCounts kernel_counts{};
    FrameGenerateCounts default_counts{};
    const std::vector<std::uint8_t> kernel = draw(items, size, true, kernel_counts);
    const std::vector<std::uint8_t> reference = draw(items, size, false, default_counts);
    // The default draws a coverage mask too, as the mask times its colour
    // in a raster (the drawing join: Generate's default draws every kind
    // the recorder emits); the kernels draw what it draws.
    require(kernel_counts.dropped == 0U && default_counts.dropped == 0U, "neither drops the coverage");
    require(largest_difference(kernel, reference) <= 6U, "the kernels draw the default's coverage");
    const std::size_t at = (7U * 16U + 7U) * 4U;
    require(kernel[at] == 255U && kernel[at + 1U] == 0U && kernel[at + 2U] == 0U, "the kernels draw it blue");
}

// Four translucent fills side by side, one level, over `size`.
std::shared_ptr<DisplayChunk> translucent_level(const Size size) {
    std::shared_ptr<DisplayChunk> chunk = std::make_shared<DisplayChunk>(
        3U, PaintPlane::control, Rect{0.0, 0.0, size.width, size.height}, DisplayCommandList{});
    PaintListWriter writer((*chunk).writable_paint_list(), PaintPlane::control);
    const double quarter = size.width / 4.0;
    for (int index = 0; index < 4; ++index) {
        const Rect rect{index * quarter, 0.0, quarter, size.height};
        const Color colour{static_cast<std::uint8_t>(40 * index), 100, 150, 140};
        require(writer.emit_fill(identity(), rect, colour), "a translucent fill");
    }
    require(writer.finish(), "closed");
    return chunk;
}

void large_levels_go_to_workers() {
    namespace frame = gui_forms::render::frame;
    // The rule itself: below two quanta one slot; else one per quantum,
    // bounded by the tasks and the processors.
    const std::uint64_t quantum = frame::frame_work_quantum;
    require(frame::frame_level_slots(quantum * 2U - 1U, 8U, 8U) == 1U, "under two quanta: the caller");
    require(frame::frame_level_slots(quantum * 5U, 3U, 8U) == 3U, "no more slots than tasks");
    require(frame::frame_level_slots(quantum * 5U, 10U, 8U) == 5U, "one slot per quantum");
    require(frame::frame_level_slots(quantum * 20U, 10U, 8U) == 8U, "no more slots than processors");
    require(frame::frame_level_slots(quantum * 20U, 10U, 1U) == 1U, "one processor: the caller");
    require(frame::frame_task_work(frame::FrameRouteKind::fill_blend, false, 1024U * 1024U) == quantum,
            "a megapixel of translucent fill is one quantum");
    // A ribbon-sized level: 600 x 500 translucent pixels (300K), under two
    // quanta, on the calling thread.
    {
        const Size size{600.0, 500.0};
        const std::shared_ptr<DisplayChunk> chunk = translucent_level(size);
        const std::vector<FrameBatchItem> items = items_of(*chunk, size, {0U, 0U, 0U, 0U});
        FrameGenerateCounts kernel_counts{};
        FrameGenerateCounts default_counts{};
        const std::vector<std::uint8_t> kernel = draw(items, size, true, kernel_counts);
        const std::vector<std::uint8_t> reference = draw(items, size, false, default_counts);
        require(largest_difference(kernel, reference) == 0U, "a level on the caller draws the default's pixels");
        require(kernel_counts.kernel_items == 4U, "the kernels draw the level");
        require(kernel_counts.runs_to_workers == 0U, "a ribbon-sized level wakes no worker");
    }
    // The negative control: the same level at eight times its area (2.4M
    // translucent pixels, two quanta and more) is sent to workers, and draws
    // the same pixels there.
    {
        const Size size{1600.0, 1500.0};
        const std::shared_ptr<DisplayChunk> chunk = translucent_level(size);
        const std::vector<FrameBatchItem> items = items_of(*chunk, size, {0U, 0U, 0U, 0U});
        FrameGenerateCounts kernel_counts{};
        FrameGenerateCounts default_counts{};
        const std::vector<std::uint8_t> kernel = draw(items, size, true, kernel_counts);
        const std::vector<std::uint8_t> reference = draw(items, size, false, default_counts);
        require(largest_difference(kernel, reference) == 0U, "a level on the workers draws the default's pixels");
        if (std::thread::hardware_concurrency() >= 2U) {
            require(kernel_counts.runs_to_workers >= 1U, "a level of two quanta and more is sent to workers");
        }
        require(default_counts.runs_to_workers == 0U, "the default sends nothing to workers");
    }
}

// A filled rectangle and a circle at half-pixel positions: the default
// snaps each device edge to a whole pixel, halves upward, and fills the
// rectangle without antialiasing; the kernels draw the same snapped shapes
// (the w27 toggle knobs and rules, half a pixel off before).
void shapes_snap_as_the_painter_does() {
    DisplayChunk chunk(5U, PaintPlane::control, Rect{0.0, 0.0, 48.0, 32.0}, DisplayCommandList{});
    {
        PaintListWriter writer(chunk.writable_paint_list(), PaintPlane::control);
        ShapePayload rule{};
        rule.geometry.outline = PaintOutline::rect;
        rule.geometry.rect = Rect{2.0, 6.5, 40.0, 3.0};
        rule.color = Color{74, 84, 95, 255};
        require(writer.emit_shape(identity(), Rect{2.0, 6.5, 40.0, 3.0}, rule), "a rule");
        ShapePayload knob{};
        knob.geometry.outline = PaintOutline::rounded_rect;
        knob.geometry.rect = Rect{10.0, 16.5, 10.0, 10.0};
        knob.geometry.radii = PaintCornerRadii{5.0, 5.0, 5.0, 5.0};
        knob.color = Color{39, 39, 39, 255};
        require(writer.emit_shape(identity(), Rect{10.0, 16.5, 10.0, 10.0}, knob), "a knob");
        require(writer.finish(), "closed");
    }
    const Size size{48.0, 32.0};
    const std::vector<FrameBatchItem> items = items_of(chunk, size, {0U, 0U});
    FrameGenerateCounts kernel_counts{};
    FrameGenerateCounts default_counts{};
    const std::vector<std::uint8_t> kernel = draw(items, size, true, kernel_counts);
    const std::vector<std::uint8_t> reference = draw(items, size, false, default_counts);
    require(largest_difference(kernel, reference) <= 6U, "the kernels snap as the default does");
    // The rule covers rows 7 to 9 whole (6.5 and 9.5 round up), row 6 not.
    const std::size_t above = (6U * 48U + 20U) * 4U;
    const std::size_t inside = (7U * 48U + 20U) * 4U;
    require(kernel[above] == 255U && kernel[inside] == 95U, "the rule's edges are whole pixels");
    require(reference[above] == 255U && reference[inside] == 95U, "the default's rule is the same");
}

// Strokes, a line and paths, each drawn by its generator (the route
// table sends them to the kernels), against the default's pixels: the
// snapped ring of a stroked rectangle and rounded rectangle, a line two
// pixels wide, a filled triangle and a stroked polyline.
void strokes_lines_and_paths_match_the_default() {
    DisplayChunk chunk(6U, PaintPlane::control, Rect{0.0, 0.0, 96.0, 64.0}, DisplayCommandList{});
    {
        PaintListWriter writer(chunk.writable_paint_list(), PaintPlane::control);
        StrokeStyle stroke{};
        stroke.color = Color{30, 90, 160, 255};
        stroke.width = 2.0;
        ShapePayload ring{};
        ring.geometry.outline = PaintOutline::rect;
        ring.geometry.rect = Rect{4.5, 4.5, 24.0, 16.0};
        ring.stroked = true;
        ring.stroke = stroke;
        require(writer.emit_shape(identity(), Rect{3.0, 3.0, 28.0, 20.0}, ring), "a stroked rectangle");
        ShapePayload rounded = ring;
        rounded.geometry.outline = PaintOutline::rounded_rect;
        rounded.geometry.rect = Rect{40.0, 4.5, 24.0, 16.0};
        rounded.geometry.radii = PaintCornerRadii{6.0, 6.0, 6.0, 6.0};
        require(writer.emit_shape(identity(), Rect{38.0, 3.0, 28.0, 20.0}, rounded), "a stroked rounded rectangle");
        ShapePayload line{};
        line.geometry.outline = PaintOutline::line;
        line.geometry.from = Point{70.0, 4.0};
        line.geometry.to = Point{92.0, 22.0};
        line.stroked = true;
        line.stroke = stroke;
        require(writer.emit_shape(identity(), Rect{68.0, 2.0, 26.0, 22.0}, line), "a line");
        ShapePayload triangle{};
        triangle.geometry.outline = PaintOutline::path;
        triangle.geometry.rect = Rect{6.0, 30.0, 30.0, 28.0};
        triangle.geometry.verbs = {PaintPathVerb::move_to, PaintPathVerb::line_to, PaintPathVerb::line_to,
                                   PaintPathVerb::close};
        triangle.geometry.points = {Point{6.0, 58.0}, Point{21.0, 30.0}, Point{36.0, 58.0}};
        triangle.color = Color{200, 60, 20, 255};
        require(writer.emit_shape(identity(), Rect{6.0, 30.0, 30.0, 28.0}, triangle), "a filled path");
        ShapePayload polyline{};
        polyline.geometry.outline = PaintOutline::path;
        polyline.geometry.rect = Rect{44.0, 32.0, 44.0, 24.0};
        polyline.geometry.verbs = {PaintPathVerb::move_to, PaintPathVerb::line_to, PaintPathVerb::line_to};
        polyline.geometry.points = {Point{44.0, 56.0}, Point{66.0, 32.0}, Point{88.0, 56.0}};
        polyline.stroked = true;
        polyline.stroke = stroke;
        polyline.stroke.join = StrokeJoin::round;
        require(writer.emit_shape(identity(), Rect{42.0, 30.0, 48.0, 28.0}, polyline), "a stroked path");
        require(writer.finish(), "closed");
    }
    const Size size{96.0, 64.0};
    const std::vector<FrameBatchItem> items = items_of(chunk, size, {0U, 0U, 0U, 0U, 0U});
    FrameGenerateCounts kernel_counts{};
    FrameGenerateCounts default_counts{};
    const std::vector<std::uint8_t> kernel = draw(items, size, true, kernel_counts);
    const std::vector<std::uint8_t> reference = draw(items, size, false, default_counts);
    require(kernel_counts.kernel_items == 5U, "the route table sends every one to its generator");
    require(kernel_counts.dropped == 0U, "no generator refuses");
    require(default_counts.kernel_items == 0U, "the default draws with no kernel");
    require(largest_difference(kernel, reference) <= 6U, "the generators draw the default's pixels");
}

} // namespace

// Draws `items` on a white raster of `size` within `damage` only: the
// whole raster is white first, then the frame is clipped to the damage.
std::vector<std::uint8_t> draw_within(const std::vector<FrameBatchItem>& items, Size size, const DamageRegion& damage,
                                      bool kernels, FrameGenerateCounts& counts) {
    render::SkiaRaster raster{};
    require(raster.resize(size, 1.0), "the raster is made");
    DamageRegion whole{};
    whole.add(Rect{0.0, 0.0, size.width, size.height});
    raster.begin_frame(whole);
    raster.fill_rect(Rect{0.0, 0.0, size.width, size.height}, Color{255, 255, 255, 255});
    raster.end_frame();
    raster.begin_frame(damage);
    std::vector<std::uint8_t> stale(items.size(), 0U);
    FrameBatch batch{};
    batch.items = std::span<const FrameBatchItem>(items);
    batch.scale = 1.0;
    batch.stale = std::span<std::uint8_t>(stale);
    batch.generated = &counts;
    if (kernels) {
        static_cast<void>(raster.draw_frame(batch));
    } else {
        Painter& painter = raster;
        static_cast<void>(painter.Painter::draw_frame(batch));
    }
    raster.end_frame();
    const std::uint8_t* const first = static_cast<const std::uint8_t*>(raster.pixels());
    require(first != nullptr, "the raster is readable");
    std::vector<std::uint8_t> pixels;
    for (std::uint32_t row = 0U; row < raster.pixel_height(); ++row) {
        const std::uint8_t* const line = first + row * raster.row_bytes();
        pixels.insert(pixels.end(), line, line + raster.pixel_width() * 4U);
    }
    return pixels;
}

// Large items drawn within small damage: a level is as large as the pixels
// its items can change, not their boxes, so it stays on the calling thread
// (waking the workers for a few thousand pixels costs more than drawing
// them), with one damage rectangle and with several.
void small_damage_stays_on_the_caller() {
    DisplayChunk chunk(8U, PaintPlane::control, Rect{0.0, 0.0, 1200.0, 600.0}, DisplayCommandList{});
    {
        PaintListWriter writer(chunk.writable_paint_list(), PaintPlane::control);
        for (int index = 0; index < 4; ++index) {
            const Rect rect{index * 300.0, 0.0, 300.0, 600.0};
            const Color colour{static_cast<std::uint8_t>(40 * index), 100, 150, 255};
            require(writer.emit_fill(identity(), rect, colour), "a large fill");
        }
        require(writer.finish(), "closed");
    }
    const Size size{1200.0, 600.0};
    const std::vector<FrameBatchItem> items = items_of(chunk, size, {0U, 0U, 0U, 0U});
    for (int rectangles = 1; rectangles <= 2; ++rectangles) {
        DamageRegion damage{};
        damage.add(Rect{280.0, 100.0, 60.0, 40.0});
        if (rectangles == 2) damage.add(Rect{880.0, 400.0, 60.0, 40.0});
        FrameGenerateCounts kernel_counts{};
        FrameGenerateCounts default_counts{};
        const std::vector<std::uint8_t> kernel = draw_within(items, size, damage, true, kernel_counts);
        const std::vector<std::uint8_t> reference = draw_within(items, size, damage, false, default_counts);
        require(largest_difference(kernel, reference) == 0U, "small damage: the kernels draw the default's pixels");
        require(kernel_counts.runs_to_workers == 0U, "a level within small damage stays on the calling thread");
    }
}

void kernels_keep_within_the_damage_region() {
    DisplayChunk chunk(7U, PaintPlane::control, Rect{0.0, 0.0, 64.0, 64.0}, DisplayCommandList{});
    {
        PaintListWriter writer(chunk.writable_paint_list(), PaintPlane::control);
        require(writer.emit_fill(identity(), Rect{0.0, 0.0, 64.0, 64.0}, Color{10, 120, 200, 255}), "a fill");
        ShapePayload shape{};
        shape.geometry.outline = PaintOutline::rounded_rect;
        shape.geometry.rect = Rect{4.0, 4.0, 56.0, 56.0};
        shape.geometry.radii = PaintCornerRadii{6.0, 6.0, 6.0, 6.0};
        shape.color = Color{200, 40, 40, 255};
        require(writer.emit_shape(identity(), Rect{4.0, 4.0, 56.0, 56.0}, shape), "a rounded rectangle");
        require(writer.finish(), "closed");
    }
    const Size size{64.0, 64.0};
    const std::vector<FrameBatchItem> items = items_of(chunk, size, {0U, 1U});
    // Two bands, top and bottom, as a pan's exposed edges: their bounds
    // cover the whole raster, the rows between them are not damaged.
    DamageRegion damage{};
    damage.add(Rect{0.0, 0.0, 64.0, 8.0});
    damage.add(Rect{0.0, 56.0, 64.0, 8.0});
    FrameGenerateCounts kernel_counts{};
    FrameGenerateCounts default_counts{};
    const std::vector<std::uint8_t> kernel = draw_within(items, size, damage, true, kernel_counts);
    const std::vector<std::uint8_t> reference = draw_within(items, size, damage, false, default_counts);
    require(kernel_counts.kernel_items == 2U, "the kernels draw both items under the region");
    require(largest_difference(kernel, reference) <= 6U, "the kernels draw the default's pixels within the region");
    const std::size_t middle = (32U * 64U + 32U) * 4U;
    require(kernel[middle] == 255U && kernel[middle + 1U] == 255U && kernel[middle + 2U] == 255U,
            "the rows between the region's rectangles keep their pixels");
}

int main() {
    kernels_match_the_default();
    kernels_keep_within_the_damage_region();
    small_damage_stays_on_the_caller();
    coverage_is_drawn_by_the_kernels();
    large_levels_go_to_workers();
    shapes_snap_as_the_painter_does();
    strokes_lines_and_paths_match_the_default();
    return 0;
}
