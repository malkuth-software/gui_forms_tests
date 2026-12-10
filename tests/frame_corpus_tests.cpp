// The kernel lab's corpus (gui_forms src/render/frame/frame_corpus.hpp):
// while a capture is set, SkiaRaster's draw_frame writes each paint item of
// a route kind with its old route's pixels; the frame keeps its routes'
// pixels. Held here on a hand-written list:
// - the corpus reads back: its version, one frame with its label, one record
//   per drawing item with its kind, route and level;
// - the frame drawn under the capture is the frame drawn without it;
// - each record's `after` is the default's pixels over its area, and the
//   kernel drawn over its `before` (draw_frame_kernel_input, as the lab's
//   proofs draw it) lands within the bound the generator tests hold, a
//   gradient (its ramp sampled again on reading) and a shadow among them;
// - kept text, prepared by the raster that draws it, is a glyph item the
//   glyph kernel takes, its kept coverage recorded, and the kernel lands
//   on the old route's bytes exactly, under a clip with fractional edges
//   too (the painter's composite clips antialiased to them); inside a
//   transform group that scales the item is marked transformed and the
//   kernel lands within 1 of Skia's blend;
// - kept coverage and a kept part raster under a clip with fractional
//   edges: the kernels land within the bound on the composites' bytes;
// - what frame_kernel_takes once declined, now taken and landing within
//   the bound on the old route's bytes: a raster in place on a fractional
//   origin, one stretched over exactly its own size, a baked material, a
//   trimmed stroked path and an outer shadow of no blur;
// - version 5's cases: a hairline, a turned rectangle, a stretched raster,
//   a rectangle under a rounded clip (its outline and coverage recorded)
//   and a blank run, each taken and landing within the bound;
// - a corpus cut short, or of another version, reads as malformed; a
//   version 2 corpus's kinds are read and split as numbered now; a
//   version 3 corpus's items read their transform flag from the map
//   against the frame's scale;
// - the kernel lab's split (lab/kernel_lab/corpus_split.hpp) keeps, per
//   kind, only the items routed to the kernel that takes them, each after
//   its own frame, and drops frames with none.

#include "corpus_split.hpp"
#include "gui_forms/types/part_raster/part_raster.hpp"
#include "gui_forms/resources/image_registry/image_registry.hpp"
#include "gui_forms/surface_material/types/surface_material_types.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "skia_raster.hpp"
#include "src/core/display/chunk/display_chunk.hpp"
#include "src/core/display/paint_list/direct_emission.hpp"
#include "src/core/display/paint_list/paint_list.hpp"
#include "src/core/display/paint_list/paint_list_writer.hpp"
#include "src/core/display/recording_painter/recording_painter.hpp"
#include "src/render/frame/frame_corpus.hpp"
#include "src/render/frame/frame_image_painter.hpp"
#include "src/render/frame/frame_kernel_scratch.hpp"
#include "src/core/resources/fonts/bundled_font_set.hpp"
#include "src/render/skia/executor/sealed_pages.hpp"
#include "support/test_paths.hpp"

#include <algorithm>
#include <cmath>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;
using namespace gui_forms::detail;
using namespace gui_forms::render::frame;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_frame_corpus_tests: " << message << '\n';
    std::exit(1);
}

// A corpus kept in memory: the sink appends, the source reads from `at`.
struct MemoryCorpus final {
    std::vector<std::uint8_t> bytes;
    std::size_t at{};
};

bool append_bytes(void* const context, const std::span<const std::uint8_t> bytes) noexcept {
    MemoryCorpus& corpus = *static_cast<MemoryCorpus*>(context);
    corpus.bytes.insert(corpus.bytes.end(), bytes.begin(), bytes.end());
    return true;
}

std::size_t read_bytes(void* const context, const std::span<std::uint8_t> into) noexcept {
    MemoryCorpus& corpus = *static_cast<MemoryCorpus*>(context);
    const std::size_t left = corpus.bytes.size() - corpus.at;
    const std::size_t given = std::min(left, into.size());
    if (given > 0U) std::memcpy(into.data(), corpus.bytes.data() + corpus.at, given);
    corpus.at += given;
    return given;
}

PaintPlacement identity() {
    PaintPlacement placement{};
    return placement;
}

std::vector<FrameBatchItem> items_of(const DisplayChunk& chunk, Size size) {
    std::vector<FrameBatchItem> items;
    for (std::size_t index = 0U; index < chunk.paint_list().size(); ++index) {
        FrameBatchItem item{};
        item.kind = FrameBatchItemKind::paint_item;
        item.chunk = &chunk;
        item.clip = Rect{0.0, 0.0, size.width, size.height};
        item.local_clip = item.clip;
        item.paint_index = static_cast<std::uint32_t>(index);
        item.level = static_cast<std::uint32_t>(index);
        items.push_back(item);
    }
    return items;
}

// The bundled faces, so that text draws glyphs.
std::shared_ptr<BundledFontSet> bundled_fonts() {
#if defined(_WIN32)
    const SealedPageFunctions pages = host::windows_sealed_pages();
#else
    const SealedPageFunctions pages = host::posix_sealed_pages();
#endif
    std::shared_ptr<BundledFontSet> set = shared_bundled_font_set(GUI_FORMS_TEST_FONT_DIRECTORY, pages);
    return set;
}

// `items` drawn on a white raster of `size` through SkiaRaster's draw_frame;
// `prepared`, when given, is prepared first (Painter::prepare_commands, as
// the window prepares a recorded chunk before drawing it).
std::vector<std::uint8_t> draw(const std::vector<FrameBatchItem>& items, Size size,
                               const DisplayChunk* const prepared = nullptr,
                               const ImageRegistry* const registry = nullptr) {
    render::SkiaRaster raster{};
    require(raster.resize(size, 1.0), "the raster is made");
    require(raster.register_bundled_fonts(bundled_fonts()), "the raster holds the bundled faces");
    if (registry != nullptr) require(raster.synchronize_images(*registry), "the raster holds the images");
    if (prepared != nullptr) {
        FrameBatchItem whole{};
        whole.kind = FrameBatchItemKind::chunk;
        whole.chunk = prepared;
        whole.clip = Rect{0.0, 0.0, size.width, size.height};
        whole.local_clip = whole.clip;
        require(raster.prepare_commands(whole, 1.0), "the raster keeps the chunk's products");
    }
    DamageRegion damage{};
    damage.add(Rect{0.0, 0.0, size.width, size.height});
    raster.begin_frame(damage);
    raster.fill_rect(Rect{0.0, 0.0, size.width, size.height}, Color{255, 255, 255, 255});
    std::vector<std::uint8_t> stale(items.size(), 0U);
    FrameBatch batch{};
    batch.items = std::span<const FrameBatchItem>(items);
    batch.scale = 1.0;
    batch.stale = std::span<std::uint8_t>(stale);
    static_cast<void>(raster.draw_frame(batch));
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
        largest = std::max(largest, difference);
    }
    return largest;
}

// The kernel over a record's `before`, on a transparent target of the
// frame's size: its area's pixels after.
std::vector<std::uint8_t> kernel_over_before(const FrameCorpusRecord& record, std::uint32_t width,
                                             std::uint32_t height) {
    std::vector<std::uint8_t> frame(static_cast<std::size_t>(width) * height * 4U, 0U);
    const FramePixelRect area = record.area;
    const std::size_t row_bytes = static_cast<std::size_t>(area.right - area.left) * 4U;
    for (std::int64_t row = area.top; row < area.bottom; ++row) {
        std::memcpy(frame.data() + static_cast<std::size_t>(row) * width * 4U + static_cast<std::size_t>(area.left) * 4U,
                    record.before.data() + static_cast<std::size_t>(row - area.top) * row_bytes, row_bytes);
    }
    FrameTarget target{};
    target.pixels = frame.data();
    target.row_bytes = static_cast<std::size_t>(width) * 4U;
    target.width = width;
    target.height = height;
    FrameKernelScratch scratch{};
    require(draw_frame_kernel_input(record.input, target, 0.0, static_cast<double>(height), scratch),
            "the kernel draws the record");
    std::vector<std::uint8_t> after;
    for (std::int64_t row = area.top; row < area.bottom; ++row) {
        const std::uint8_t* const line =
            frame.data() + static_cast<std::size_t>(row) * width * 4U + static_cast<std::size_t>(area.left) * 4U;
        after.insert(after.end(), line, line + row_bytes);
    }
    return after;
}

void corpus_round_trip() {
    DisplayChunk chunk(1U, PaintPlane::control, Rect{0.0, 0.0, 64.0, 48.0}, DisplayCommandList{});
    {
        PaintListWriter writer(chunk.writable_paint_list(), PaintPlane::control);
        require(writer.emit_fill(identity(), Rect{2.0, 2.0, 20.0, 20.0}, Color{10, 120, 200, 255}), "a fill");
        ShapePayload knob{};
        knob.geometry.outline = PaintOutline::rounded_rect;
        knob.geometry.rect = Rect{30.0, 6.5, 12.0, 12.0};
        knob.geometry.radii = PaintCornerRadii{6.0, 6.0, 6.0, 6.0};
        knob.color = Color{39, 39, 39, 255};
        require(writer.emit_shape(identity(), Rect{30.0, 6.5, 12.0, 12.0}, knob), "a knob");
        ShapePayload ring{};
        ring.geometry.outline = PaintOutline::rect;
        ring.geometry.rect = Rect{8.0, 28.0, 40.0, 14.0};
        ring.stroked = true;
        ring.stroke.color = Color{200, 40, 40, 255};
        ring.stroke.width = 2.0;
        require(writer.emit_shape(identity(), Rect{7.0, 27.0, 42.0, 16.0}, ring), "a ring");
        GradientPayload ramp{};
        ramp.geometry.rect = Rect{44.0, 24.0, 16.0, 20.0};
        ramp.start = Point{44.0, 24.0};
        ramp.end = Point{60.0, 24.0};
        ramp.stops = {GradientStop{0.0, Color{20, 40, 200, 255}}, GradientStop{0.5, Color{240, 240, 20, 255}},
                      GradientStop{1.0, Color{200, 20, 40, 160}}};
        require(writer.emit_gradient(identity(), Rect{44.0, 24.0, 16.0, 20.0}, ramp), "a gradient");
        ShadowPayload shadow{};
        shadow.rect = Rect{48.0, 4.0, 10.0, 10.0};
        shadow.radii = PaintCornerRadii{3.0, 3.0, 3.0, 3.0};
        shadow.offset = Point{1.0, 2.0};
        shadow.blur = 4.0;
        shadow.color = Color{0, 0, 0, 120};
        require(writer.emit_shadow(identity(), Rect{40.0, 0.0, 24.0, 22.0}, shadow), "a shadow");
        require(writer.finish(), "closed");
    }
    const Size size{64.0, 48.0};
    const std::vector<FrameBatchItem> items = items_of(chunk, size);
    const std::vector<std::uint8_t> plain = draw(items, size);

    MemoryCorpus corpus{};
    FrameCorpusWriter writer(FrameCorpusSink{&append_bytes, &corpus});
    writer.set_label("round trip");
    set_frame_corpus_capture(&writer);
    const std::vector<std::uint8_t> captured = draw(items, size);
    set_frame_corpus_capture(nullptr);
    require(writer.good() && writer.frames() == 1U && writer.items() == 5U, "one frame and five items written");
    require(captured == plain, "the frame drawn under the capture is the frame drawn without it");

    FrameCorpusReader reader(FrameCorpusSource{&read_bytes, &corpus});
    require(reader.next() == FrameCorpusRead::frame, "a frame first");
    require(reader.version() == frame_corpus_version, "the version written");
    require(reader.frame().label == "round trip" && reader.frame().width == 64U && reader.frame().height == 48U,
            "the frame's label and size");
    const FrameRouteKind kinds[5] = {FrameRouteKind::fill_store, FrameRouteKind::rounded_rect_fill,
                                     FrameRouteKind::rect_stroke, FrameRouteKind::gradient, FrameRouteKind::shadow};
    for (std::size_t index = 0U; index < 5U; ++index) {
        require(reader.next() == FrameCorpusRead::item, "an item");
        const FrameCorpusRecord& record = reader.record();
        require(record.input.kind == kinds[index], "the items' kinds in batch order");
        require(record.route == FrameRoute::kernel && record.kernel_takes, "each routed to its kernel");
        require(record.level == index, "the level kept");
        require(!record.area.empty() && record.after.size() == record.before.size(), "the area's two copies");
        if (record.input.kind == FrameRouteKind::gradient) {
            // The corpus records the stops; the reader samples the ramp as
            // the writer does.
            require(record.input.ramp_offsets.size() == 3U && record.input.ramp_samples.size() == 2U * 65U,
                    "a gradient read back carries its sampled ramp");
        }
        const std::vector<std::uint8_t> kernel = kernel_over_before(record, 64U, 48U);
        require(largest_difference(kernel, record.after) <= 6U, "the kernel over before lands on the old route's after");
    }
    require(reader.next() == FrameCorpusRead::end, "then the end");
}

// How kept_text_round_trip records its run.
enum class TextPlacement : std::uint8_t { plain, fractional_clip, scaled_group };

// Kept text: a recorded run carries its command's cache; prepared by the
// raster that draws it, it is a glyph item the glyph kernel takes, and the
// kernel over before is the old route's after exactly (both blend the run
// coverage the painter kept), under a clip whose edges cut the run between
// pixels too (both clip antialiased to them). Inside a transform group that
// scales, the painter's composite gives way to Skia's mask blend (coverage
// c taken as (c + 1) / 256, the kernel's c / 255) under its snapped clip:
// the item is marked transformed, and the kernel lands within 1.
void kept_text_round_trip(const TextPlacement placement) {
    RecordingPainter recorder;
    FontSpec font{};
    font.size = 14.0;
    if (placement == TextPlacement::fractional_clip) {
        recorder.save();
        recorder.clip_rect(Rect{6.4, 9.3, 41.55, 12.45});
    }
    if (placement == TextPlacement::scaled_group) {
        PaintTransformGroup group{};
        group.bounds = Rect{0.0, 0.0, 64.0, 21.0};
        group.transform = PaintTransform{1.5, 0.0, 0.0, 1.5, 0.0, 0.0};
        recorder.begin_transform(group);
        recorder.save();
        recorder.clip_rect(Rect{3.3, 4.7, 40.3, 12.9});
    }
    recorder.draw_text_utf8(Point{4.25, 20.0}, "Kept text", font, Color{20, 30, 160, 255});
    if (placement == TextPlacement::fractional_clip) recorder.restore();
    if (placement == TextPlacement::scaled_group) {
        recorder.restore();
        recorder.end_transform();
    }
    const std::shared_ptr<const DisplayChunk> chunk =
        recorder.finish(1U, PaintPlane::control, Rect{0.0, 0.0, 96.0, 32.0});
    require(chunk && (*chunk).paint_list().size() == 1U &&
                (*chunk).paint_list().item(0U).kind == PaintItemKind::glyphs &&
                (*chunk).paint_list().glyphs((*chunk).paint_list().item(0U)).retained,
            "kept text is a glyph item with its cache");
    const Size size{96.0, 32.0};
    const std::vector<FrameBatchItem> items = items_of(*chunk, size);
    MemoryCorpus corpus{};
    FrameCorpusWriter writer(FrameCorpusSink{&append_bytes, &corpus});
    set_frame_corpus_capture(&writer);
    static_cast<void>(draw(items, size, chunk.get()));
    set_frame_corpus_capture(nullptr);
    require(writer.good() && writer.items() == 1U, "the glyph item captured");
    FrameCorpusReader reader(FrameCorpusSource{&read_bytes, &corpus});
    require(reader.next() == FrameCorpusRead::frame && reader.next() == FrameCorpusRead::item, "a frame, an item");
    const FrameCorpusRecord& record = reader.record();
    require(record.input.kind == FrameRouteKind::glyphs && record.route == FrameRoute::kernel, "routed to its kernel");
    if (!(record.kernel_takes && !record.input.source.empty())) {
        // The evidence for the next run: why the coverage was not current.
        std::cerr << "gui_forms_frame_corpus_tests: placement " << static_cast<unsigned>(placement)
                  << ", text state " << static_cast<unsigned>(record.input.text_state) << ", takes "
                  << record.kernel_takes << ", source bytes " << record.input.source.size() << '\n';
    }
    require(record.kernel_takes && !record.input.source.empty(), "which takes the kept coverage, recorded with it");
    require(record.input.text_state == FrameTextState::current && record.input.text == "Kept text" &&
                record.input.font.size == 14.0,
            "its state and its run recorded (version 5)");
    const bool scaled = placement == TextPlacement::scaled_group;
    require(record.input.transformed == scaled, "marked transformed inside a scaling group only");
    if (placement == TextPlacement::fractional_clip) {
        const Rect clip = record.input.clip;
        require(clip.x != std::floor(clip.x) && clip.bottom() != std::floor(clip.bottom()),
                "the recorded clip keeps its fractional edges");
    }
    const std::vector<std::uint8_t> kernel = kernel_over_before(record, 96U, 32U);
    require(largest_difference(kernel, record.after) <= (scaled ? 1U : 0U),
            "the glyph kernel lands on the painter's bytes");
}

// Kept products (PaintListWriter::emit_kept's items: an identity map, the
// product on whole device pixels) under a clip whose edges fall between
// pixels: the painter's composites (draw_coverage's, composite_part_raster)
// clip antialiased to them, and so do the kernels.
void composite_clips_round_trip() {
    DisplayChunk chunk(1U, PaintPlane::control, Rect{0.0, 0.0, 64.0, 48.0}, DisplayCommandList{});
    std::shared_ptr<CoverageMask> mask = std::make_shared<CoverageMask>();
    (*mask).width = 30;
    (*mask).height = 20;
    (*mask).stride = 32;
    (*mask).coverage.assign(32U * 20U, 0U);
    for (std::size_t at = 0U; at < (*mask).coverage.size(); ++at) {
        (*mask).coverage[at] = static_cast<std::uint8_t>(at % 32U < 16U ? 255U : (at * 37U) % 256U);
    }
    const std::shared_ptr<PartRaster> raster = PartRaster::create(DeviceExtent{24U, 18U}, DeviceScale{1.0});
    require(raster != nullptr, "the raster is made");
    {
        const PartRasterView view = (*raster).view();
        for (std::uint32_t row = 0U; row < 18U; ++row) {
            for (std::uint32_t column = 0U; column < 24U; ++column) {
                std::uint8_t* const pixel = view.pixels.data() + row * view.row_bytes + column * 4U;
                const std::uint8_t alpha = static_cast<std::uint8_t>(column % 2U == 0U ? 255U : 140U);
                pixel[0] = static_cast<std::uint8_t>((alpha * 200U) / 255U);
                pixel[1] = static_cast<std::uint8_t>((alpha * (row * 13U)) / 255U);
                pixel[2] = static_cast<std::uint8_t>((alpha * 60U) / 255U);
                pixel[3] = alpha;
            }
        }
        (*raster).record_opacity();
    }
    {
        PaintListWriter writer(chunk.writable_paint_list(), PaintPlane::control);
        PaintPlacement clipped{};
        clipped.clip = Rect{3.4, 2.6, 22.3, 15.7};
        CoveragePayload coverage{};
        coverage.origin = Point{1.0, 1.0};
        coverage.color = Color{180, 30, 60, 220};
        coverage.mask = mask;
        require(writer.emit_coverage(clipped, Rect{1.0, 1.0, 30.0, 20.0}, std::move(coverage)), "kept coverage");
        clipped.clip = Rect{36.7, 24.2, 19.6, 13.35};
        PixelsPayload pixels{};
        pixels.source = PixelSource::part_raster;
        pixels.destination = Rect{34.0, 22.0, 24.0, 18.0};
        pixels.opacity = 1.0;
        pixels.sampling = ImageSampling::nearest;
        pixels.part_raster = raster;
        require(writer.emit_pixels(clipped, std::move(pixels), false), "a kept raster");
        require(writer.finish(), "closed");
    }
    const Size size{64.0, 48.0};
    const std::vector<FrameBatchItem> items = items_of(chunk, size);
    MemoryCorpus corpus{};
    FrameCorpusWriter writer(FrameCorpusSink{&append_bytes, &corpus});
    set_frame_corpus_capture(&writer);
    static_cast<void>(draw(items, size));
    set_frame_corpus_capture(nullptr);
    require(writer.good() && writer.items() == 2U, "both items captured");
    FrameCorpusReader reader(FrameCorpusSource{&read_bytes, &corpus});
    require(reader.next() == FrameCorpusRead::frame, "a frame first");
    const FrameRouteKind kinds[2] = {FrameRouteKind::coverage_mask, FrameRouteKind::pixels_in_place};
    for (const FrameRouteKind kind : kinds) {
        require(reader.next() == FrameCorpusRead::item, "an item");
        const FrameCorpusRecord& record = reader.record();
        require(record.input.kind == kind && record.route == FrameRoute::kernel && record.kernel_takes,
                "each routed to its kernel");
        require(!record.input.transformed, "a kept product is drawn in no transform group");
        const std::vector<std::uint8_t> kernel = kernel_over_before(record, 64U, 48U);
        require(largest_difference(kernel, record.after) <= 6U, "the kernel clips as the composite does");
    }
}

// The items the kernels took over from the painter (README "Findings,
// declines"): each captured, routed to its kernel and taken, and the kernel
// over before lands on the old route's after: a part raster in place on a
// fractional origin, one stretched over exactly its own size and a baked
// material's raster (composite puts each on the device pixel nearest its
// origin, the stretched one's corners likewise: exact), a stroked path
// trimmed in the core, and an
// outer shadow of no blur (Skia's unblurred rounded rectangle).
void declined_cases_round_trip() {
    DisplayChunk chunk(1U, PaintPlane::control, Rect{0.0, 0.0, 96.0, 64.0}, DisplayCommandList{});
    const std::shared_ptr<PartRaster> raster = PartRaster::create(DeviceExtent{20U, 14U}, DeviceScale{1.0});
    require(raster != nullptr, "the raster is made");
    {
        const PartRasterView view = (*raster).view();
        for (std::uint32_t row = 0U; row < 14U; ++row) {
            for (std::uint32_t column = 0U; column < 20U; ++column) {
                std::uint8_t* const pixel = view.pixels.data() + row * view.row_bytes + column * 4U;
                const std::uint8_t alpha = static_cast<std::uint8_t>(row % 3U == 0U ? 255U : 100U + column * 5U);
                pixel[0] = static_cast<std::uint8_t>((alpha * (column * 12U)) / 255U);
                pixel[1] = static_cast<std::uint8_t>((alpha * 90U) / 255U);
                pixel[2] = static_cast<std::uint8_t>((alpha * (row * 18U)) / 255U);
                pixel[3] = alpha;
            }
        }
        (*raster).record_opacity();
    }
    {
        PaintListWriter writer(chunk.writable_paint_list(), PaintPlane::control);
        PixelsPayload in_place{};
        in_place.source = PixelSource::part_raster;
        in_place.destination = Rect{3.4, 2.6, 20.0, 14.0};
        in_place.part_raster = raster;
        in_place.in_place = true;
        require(writer.emit_pixels(identity(), std::move(in_place), false), "a raster in place, fractional");
        PixelsPayload stretched{};
        stretched.source = PixelSource::part_raster;
        stretched.destination = Rect{30.2, 3.0, 20.0, 14.0};
        stretched.sampling = ImageSampling::nearest;
        stretched.part_raster = raster;
        require(writer.emit_pixels(identity(), std::move(stretched), false), "a raster over its own size");
        require(emit_baked_material(writer, identity(), PixelSource::material, std::make_shared<SurfaceMaterial>(),
                                    raster, Rect{70.3, 4.0, 16.0, 10.0}, 2.0),
                "a baked material");
        ShapePayload trimmed{};
        trimmed.geometry.outline = PaintOutline::path;
        trimmed.geometry.rect = Rect{6.0, 30.0, 44.0, 24.0};
        trimmed.geometry.verbs = {PaintPathVerb::move_to, PaintPathVerb::line_to, PaintPathVerb::line_to};
        trimmed.geometry.points = {Point{6.0, 54.0}, Point{28.0, 30.0}, Point{50.0, 54.0}};
        trimmed.stroked = true;
        trimmed.stroke.color = Color{30, 90, 200, 255};
        trimmed.stroke.width = 3.0;
        trimmed.stroke.trim = StrokeTrim{0.2, 0.75, 0.0};
        require(writer.emit_shape(identity(), Rect{3.0, 27.0, 50.0, 30.0}, trimmed), "a trimmed stroke");
        ShadowPayload sharp{};
        sharp.rect = Rect{60.0, 30.0, 16.0, 24.5};
        sharp.radii = PaintCornerRadii{3.0, 3.0, 3.0, 3.0};
        sharp.offset = Point{0.0, 1.0};
        sharp.blur = 0.0;
        sharp.color = Color{41, 75, 119, 85};
        require(writer.emit_shadow(identity(), Rect{58.0, 28.0, 20.0, 30.0}, sharp), "a shadow of no blur");
        require(writer.finish(), "closed");
    }
    const Size size{96.0, 64.0};
    const std::vector<FrameBatchItem> items = items_of(chunk, size);
    MemoryCorpus corpus{};
    FrameCorpusWriter writer(FrameCorpusSink{&append_bytes, &corpus});
    set_frame_corpus_capture(&writer);
    static_cast<void>(draw(items, size));
    set_frame_corpus_capture(nullptr);
    require(writer.good() && writer.items() == 5U, "five items captured");
    FrameCorpusReader reader(FrameCorpusSource{&read_bytes, &corpus});
    require(reader.next() == FrameCorpusRead::frame, "a frame first");
    const FrameRouteKind kinds[5] = {FrameRouteKind::pixels_in_place, FrameRouteKind::pixels_in_place,
                                     FrameRouteKind::pixels_other, FrameRouteKind::path_stroke,
                                     FrameRouteKind::shadow};
    const std::size_t bounds[5] = {0U, 0U, 0U, 6U, 6U};
    for (std::size_t index = 0U; index < 5U; ++index) {
        require(reader.next() == FrameCorpusRead::item, "an item");
        const FrameCorpusRecord& record = reader.record();
        require(record.input.kind == kinds[index], "the items' kinds in order");
        require(record.route == FrameRoute::kernel && record.kernel_takes, "each routed to its kernel and taken");
        const std::vector<std::uint8_t> kernel = kernel_over_before(record, 96U, 64U);
        require(largest_difference(kernel, record.after) <= bounds[index], "the kernel lands on the old route's bytes");
    }
}

// Version 5's cases, recorded as a control records them and drawn under the
// capture: a hairline (Skia's, the line kernel's), a rectangle under a
// transform group that turns (filled as Skia fills its path), a raster
// stretched over a destination not its own size (composite_part_scaled's
// sampling), a rectangle under a rounded clip (Skia's antialiased clip of
// the outline, which the record carries) and a prepared run of spaces
// (blank: drawn as nothing). Each is recorded with its version 5 fields,
// routed to its kernel and taken, and the kernel lands within the bound on
// the old route's bytes.
void version_5_round_trip() {
    const std::shared_ptr<PartRaster> raster = PartRaster::create(DeviceExtent{20U, 14U}, DeviceScale{1.0});
    require(raster != nullptr, "the raster is made");
    {
        const PartRasterView view = (*raster).view();
        for (std::uint32_t row = 0U; row < 14U; ++row) {
            for (std::uint32_t column = 0U; column < 20U; ++column) {
                std::uint8_t* const pixel = view.pixels.data() + row * view.row_bytes + column * 4U;
                const std::uint8_t alpha = static_cast<std::uint8_t>(column % 3U == 0U ? 255U : 120U + row * 7U);
                pixel[0] = static_cast<std::uint8_t>((alpha * (row * 17U)) / 255U);
                pixel[1] = static_cast<std::uint8_t>((alpha * (column * 11U)) / 255U);
                pixel[2] = static_cast<std::uint8_t>((alpha * 70U) / 255U);
                pixel[3] = alpha;
            }
        }
        (*raster).record_opacity();
    }
    RecordingPainter recorder;
    recorder.draw_line(Point{4.0, 4.0}, Point{40.0, 21.0}, Color{30, 60, 150, 255}, 0.0);
    PaintTransformGroup turn{};
    turn.bounds = Rect{50.0, 0.0, 44.0, 40.0};
    const double c = std::cos(0.5);
    const double s = std::sin(0.5);
    turn.transform = PaintTransform{c, s, -s, c, 72.0 - (c * 72.0 - s * 20.0), 20.0 - (s * 72.0 + c * 20.0)};
    recorder.begin_transform(turn);
    recorder.fill_rect(Rect{62.0, 12.0, 20.0, 16.0}, Color{200, 40, 70, 255});
    recorder.end_transform();
    recorder.draw_part_raster_scaled(raster, Rect{6.0, 30.0, 33.0, 21.0}, 1.0);
    recorder.save();
    recorder.clip_rounded_rect_corners(Rect{50.4, 40.2, 36.0, 20.5}, PaintCornerRadii{8.0, 2.0, 10.0, 4.0});
    recorder.fill_rect(Rect{46.0, 38.0, 44.0, 25.0}, Color{20, 140, 90, 255});
    recorder.restore();
    FontSpec font{};
    font.size = 12.0;
    recorder.draw_text_utf8(Point{4.0, 60.0}, "   ", font, Color{0, 0, 0, 255});
    const std::shared_ptr<const DisplayChunk> chunk = recorder.finish(1U, PaintPlane::control, Rect{0.0, 0.0, 96.0, 64.0});
    require(chunk != nullptr, "the picture is recorded");
    const Size size{96.0, 64.0};
    const std::vector<FrameBatchItem> items = items_of(*chunk, size);
    MemoryCorpus corpus{};
    FrameCorpusWriter writer(FrameCorpusSink{&append_bytes, &corpus});
    set_frame_corpus_capture(&writer);
    static_cast<void>(draw(items, size, chunk.get()));
    set_frame_corpus_capture(nullptr);
    require(writer.good() && writer.items() == 5U, "five items captured, the clipped one among them");
    FrameCorpusReader reader(FrameCorpusSource{&read_bytes, &corpus});
    require(reader.next() == FrameCorpusRead::frame, "a frame first");
    const FrameRouteKind kinds[5] = {FrameRouteKind::line, FrameRouteKind::rect_fill, FrameRouteKind::pixels_in_place,
                                     FrameRouteKind::fill_blend, FrameRouteKind::glyphs};
    const std::size_t bounds[5] = {6U, 6U, 0U, 6U, 0U};
    for (std::size_t index = 0U; index < 5U; ++index) {
        require(reader.next() == FrameCorpusRead::item, "an item");
        const FrameCorpusRecord& record = reader.record();
        const FrameKernelInput& input = record.input;
        require(input.kind == kinds[index], "the items' kinds in order");
        require(record.route == FrameRoute::kernel && record.kernel_takes, "each routed to its kernel and taken");
        if (index == 1U) require(!input.axis_aligned && input.map_b != 0.0 && input.map_c != 0.0, "a turned map, whole");
        if (index == 2U) {
            require(!input.one_to_one && input.own_size.width == 33.0 && input.shown_width == 33U &&
                        input.shown_height == 21U,
                    "a stretched raster, its sizes recorded");
        }
        if (index == 3U) {
            require(input.shaped_clip && input.clip_geometry && !input.clip_nested &&
                        input.clip_outline == PaintOutline::rounded_rect && input.clip_radii.bottom_right == 10.0 &&
                        !input.clip_coverage.empty(),
                    "a shaped clip, its outline and coverage recorded");
        }
        if (index == 4U) require(input.text_state == FrameTextState::blank && input.text == "   ", "a blank run");
        const std::vector<std::uint8_t> kernel = kernel_over_before(record, 96U, 64U);
        require(largest_difference(kernel, record.after) <= bounds[index], "the kernel lands on the old route's bytes");
    }
}


void malformed_corpora() {
    MemoryCorpus corpus{};
    FrameCorpusWriter writer(FrameCorpusSink{&append_bytes, &corpus});
    writer.begin_frame(8U, 8U, 1.0, false);
    MemoryCorpus cut{};
    cut.bytes.assign(corpus.bytes.begin(), corpus.bytes.end() - 3);
    FrameCorpusReader cut_reader(FrameCorpusSource{&read_bytes, &cut});
    require(cut_reader.next() == FrameCorpusRead::malformed, "a record cut short is malformed");
    MemoryCorpus other = corpus;
    other.bytes[8] = static_cast<std::uint8_t>(frame_corpus_version + 1U);
    FrameCorpusReader other_reader(FrameCorpusSource{&read_bytes, &other});
    require(other_reader.next() == FrameCorpusRead::malformed, "another version is malformed");
    FrameCorpusReader whole(FrameCorpusSource{&read_bytes, &corpus});
    require(whole.next() == FrameCorpusRead::frame && whole.next() == FrameCorpusRead::end, "the whole one reads");
}

// Each kind's split bytes, kept in memory.
struct MemorySplit final {
    std::array<MemoryCorpus, frame_route_kind_count> kinds{};
};

bool append_split(void* const context, const FrameRouteKind kind, const std::span<const std::uint8_t> bytes) noexcept {
    MemorySplit& split = *static_cast<MemorySplit*>(context);
    return append_bytes(&split.kinds[static_cast<std::size_t>(kind)], bytes);
}

void write_marker(FrameCorpusWriter& writer, const FrameRouteKind kind, const FrameRoute route, const bool takes,
                  const std::uint32_t level) {
    FrameKernelInput input{};
    input.kind = kind;
    FrameCorpusItem item{};
    item.input = &input;
    item.route = route;
    item.kernel_takes = takes;
    item.level = level;
    writer.write_item(item);
}

// The version 5 fields of an item with no shaped clip coverage, text, or
// clip outline points (write_marker's and version_three_transform's
// items): the bytes encode_item appends after the old route's time.
constexpr std::size_t version_5_marker_bytes = 247U;
// Version 6's field (the image plan): planned, eight numbers, wrap, edges.
constexpr std::size_t version_6_plan_bytes = 67U;

// `corpus` (written now) as `version` wrote it: its items without their
// version 6 field, below version 5 without their version 5 fields, and
// below version 4 without the transform flag (body byte 10).
MemoryCorpus as_older(const MemoryCorpus& corpus, const std::uint32_t version) {
    MemoryCorpus older{};
    older.bytes.assign(corpus.bytes.begin(), corpus.bytes.begin() + 16);
    older.bytes[8] = static_cast<std::uint8_t>(version);
    std::size_t at = 16U;
    while (at + 5U <= corpus.bytes.size()) {
        const std::size_t length = static_cast<std::size_t>(corpus.bytes[at + 1U]) |
                                   static_cast<std::size_t>(corpus.bytes[at + 2U]) << 8U |
                                   static_cast<std::size_t>(corpus.bytes[at + 3U]) << 16U |
                                   static_cast<std::size_t>(corpus.bytes[at + 4U]) << 24U;
        const std::size_t body = at + 5U;
        if (corpus.bytes[at] == 2U) {
            const std::size_t flag = version < 4U ? 1U : 0U;
            const std::size_t later = version_6_plan_bytes + (version < 5U ? version_5_marker_bytes : 0U);
            const std::size_t shorter = length - later - flag;
            older.bytes.push_back(2U);
            for (std::size_t shift = 0U; shift < 32U; shift += 8U) {
                older.bytes.push_back(static_cast<std::uint8_t>((shorter >> shift) & 0xFFU));
            }
            older.bytes.insert(older.bytes.end(), corpus.bytes.begin() + static_cast<std::ptrdiff_t>(body),
                               corpus.bytes.begin() + static_cast<std::ptrdiff_t>(body + 10U));
            older.bytes.insert(older.bytes.end(), corpus.bytes.begin() + static_cast<std::ptrdiff_t>(body + 10U + flag),
                               corpus.bytes.begin() +
                                   static_cast<std::ptrdiff_t>(body + length - later));
        } else {
            older.bytes.insert(older.bytes.end(), corpus.bytes.begin() + static_cast<std::ptrdiff_t>(at),
                               corpus.bytes.begin() + static_cast<std::ptrdiff_t>(body + length));
        }
        at = body + length;
    }
    return older;
}

// The image painter's own cases (paint_frame_image), drawn into a clear
// target of 8 x 4: a raster one to one at a whole offset (its bytes), a
// two-pixel raster stretched twice (Skia's linear filter between them), a
// tile and a mirror pattern (the source repeated, whole), and an
// antialiased edge half a pixel in (coverage 128 of 255).
struct PainterTarget final {
    std::vector<std::uint8_t> pixels = std::vector<std::uint8_t>(8U * 4U * 4U, 0U);
    [[nodiscard]] stx_skia::blit::BlitTarget target() {
        stx_skia::blit::BlitTarget made{};
        made.pixels = pixels.data();
        made.row_bytes = 8U * 4U;
        made.width = 8U;
        made.height = 4U;
        return made;
    }
    [[nodiscard]] const std::uint8_t* at(const std::size_t x, const std::size_t y) const {
        return pixels.data() + y * 32U + x * 4U;
    }
};

bool same_pixel(const std::uint8_t* const pixel, const std::array<std::uint8_t, 4> expected, const std::uint8_t slack) {
    for (std::size_t channel = 0U; channel < 4U; ++channel) {
        const int difference = static_cast<int>(pixel[channel]) - static_cast<int>(expected[channel]);
        if (difference > slack || difference < -static_cast<int>(slack)) return false;
    }
    return true;
}

void image_painter_cases() {
    const stx_skia::blit::BlitClip clip = stx_skia::blit::clip_of_pixels(stx_skia::blit::PixelRect{0, 0, 8, 4});
    FrameImageScratch scratch{};
    // A 2 x 2 source, opaque: red, green / blue, white (BGRA).
    const std::array<std::uint8_t, 16> quad{0U, 0U, 255U, 255U, 0U, 255U, 0U, 255U,
                                            255U, 0U, 0U, 255U, 255U, 255U, 255U, 255U};
    FrameImageView source{};
    source.pixels = std::span<const std::uint8_t>(quad.data(), quad.size());
    source.width = 2U;
    source.height = 2U;
    source.row_bytes = 8U;
    source.solid = true;
    {
        PainterTarget drawn{};
        FrameImagePlan plan{};
        plan.planned = true;
        plan.origin_x = 3.0;
        plan.origin_y = 1.0;
        plan.left = 3.0;
        plan.top = 1.0;
        plan.right = 5.0;
        plan.bottom = 3.0;
        require(paint_frame_image(source, plan, 255U, false, drawn.target(), clip, scratch), "one to one drawn");
        require(same_pixel(drawn.at(3U, 1U), {0U, 0U, 255U, 255U}, 0U) &&
                    same_pixel(drawn.at(4U, 2U), {255U, 255U, 255U, 255U}, 0U) &&
                    same_pixel(drawn.at(2U, 1U), {0U, 0U, 0U, 0U}, 0U),
                "one to one: the source's bytes at its offset, nothing beside");
    }
    {
        // Black then (40, 100, 200) across, stretched twice: device pixel 1's
        // centre samples a quarter of the way from the first to the second.
        const std::array<std::uint8_t, 8> pair{0U, 0U, 0U, 255U, 40U, 100U, 200U, 255U};
        FrameImageView two{};
        two.pixels = std::span<const std::uint8_t>(pair.data(), pair.size());
        two.width = 2U;
        two.height = 1U;
        two.row_bytes = 8U;
        two.solid = true;
        PainterTarget drawn{};
        FrameImagePlan plan{};
        plan.planned = true;
        plan.scale_x = 2.0;
        plan.scale_y = 2.0;
        plan.right = 4.0;
        plan.bottom = 2.0;
        plan.edges = FrameImageEdges::rounded;
        require(paint_frame_image(two, plan, 255U, false, drawn.target(), clip, scratch), "stretched drawn");
        require(same_pixel(drawn.at(1U, 0U), {10U, 25U, 50U, 255U}, 1U) &&
                    same_pixel(drawn.at(2U, 1U), {30U, 75U, 150U, 255U}, 1U) &&
                    same_pixel(drawn.at(0U, 0U), {0U, 0U, 0U, 255U}, 0U),
                "stretched: Skia's linear filter between the pixels, the edge clamped");
    }
    {
        PainterTarget drawn{};
        FrameImagePlan plan{};
        plan.planned = true;
        plan.right = 7.0;
        plan.bottom = 4.0;
        plan.wrap = FrameImageWrap::tile;
        plan.edges = FrameImageEdges::rounded;
        require(paint_frame_image(source, plan, 255U, false, drawn.target(), clip, scratch), "tiled drawn");
        bool tiled = true;
        for (std::size_t y = 0U; y < 4U; ++y) {
            for (std::size_t x = 0U; x < 7U; ++x) {
                const std::size_t at = ((y % 2U) * 2U + (x % 2U)) * 4U;
                tiled = tiled && same_pixel(drawn.at(x, y), {quad[at], quad[at + 1U], quad[at + 2U], quad[at + 3U]}, 0U);
            }
        }
        require(tiled && same_pixel(drawn.at(7U, 0U), {0U, 0U, 0U, 0U}, 0U), "tiled: the source repeated, whole");
        PainterTarget mirrored{};
        plan.wrap = FrameImageWrap::mirror;
        require(paint_frame_image(source, plan, 255U, false, mirrored.target(), clip, scratch), "mirrored drawn");
        // Columns 0 1 1 0 0 1 1: the second pair reversed.
        require(same_pixel(mirrored.at(2U, 0U), {0U, 255U, 0U, 255U}, 0U) &&
                    same_pixel(mirrored.at(3U, 0U), {0U, 0U, 255U, 255U}, 0U) &&
                    same_pixel(mirrored.at(3U, 2U), {255U, 0U, 0U, 255U}, 0U),
                "mirrored: the source reflected at its edges");
    }
    {
        // White over [0.5, 4.5) x [0, 1), antialiased: the end columns half
        // covered.
        const std::array<std::uint8_t, 4> white{255U, 255U, 255U, 255U};
        FrameImageView one{};
        one.pixels = std::span<const std::uint8_t>(white.data(), white.size());
        one.width = 1U;
        one.height = 1U;
        one.row_bytes = 4U;
        one.solid = true;
        PainterTarget drawn{};
        FrameImagePlan plan{};
        plan.planned = true;
        plan.scale_x = 4.0;
        plan.origin_x = 0.5;
        plan.left = 0.5;
        plan.right = 4.5;
        plan.bottom = 1.0;
        plan.edges = FrameImageEdges::antialiased;
        require(paint_frame_image(one, plan, 255U, false, drawn.target(), clip, scratch), "antialiased drawn");
        require(same_pixel(drawn.at(0U, 0U), {128U, 128U, 128U, 128U}, 1U) &&
                    same_pixel(drawn.at(2U, 0U), {255U, 255U, 255U, 255U}, 0U) &&
                    same_pixel(drawn.at(4U, 0U), {128U, 128U, 128U, 128U}, 1U) &&
                    same_pixel(drawn.at(5U, 0U), {0U, 0U, 0U, 0U}, 0U),
                "antialiased: the end columns covered by their fraction");
    }
}

// Version 6: images drawn through the image painter, recorded with their
// plans. A registered image stretched over a fractional destination
// (antialiased, linear), the same image drawn at half its size (from the
// reduced copy the settle made), and an image pattern (tiled, rounded
// edges). Each is routed to its kernel and taken, planned as the painter
// draws it, survives the round trip, and lands within the bound on the old
// route's bytes.
void version_6_round_trip() {
    std::vector<std::byte> bytes(16U * 12U * 4U);
    for (std::uint32_t row = 0U; row < 12U; ++row) {
        for (std::uint32_t column = 0U; column < 16U; ++column) {
            std::byte* const pixel = bytes.data() + (row * 16U + column) * 4U;
            const std::uint32_t alpha = (row + column) % 4U == 0U ? 160U : 255U;
            pixel[0] = static_cast<std::byte>((column * 15U * alpha) / 255U);
            pixel[1] = static_cast<std::byte>((row * 20U * alpha) / 255U);
            pixel[2] = static_cast<std::byte>((90U * alpha) / 255U);
            pixel[3] = static_cast<std::byte>(alpha);
        }
    }
    ImageRegistry registry;
    const ImageLoadResult loaded = registry.load_bgra32_premultiplied(16U, 12U, 64U, bytes);
    require(static_cast<bool>(loaded), "the image loads");
    RecordingPainter recorder;
    recorder.draw_image(loaded.image, Rect{3.3, 2.6, 25.0, 17.5}, 0.8);
    recorder.draw_image(loaded.image, Rect{40.0, 4.0, 8.0, 6.0}, 1.0);
    recorder.fill_image_pattern(loaded.image, Size{16.0, 12.0}, Rect{52.0, 20.0, 40.0, 30.0}, Size{8.0, 6.0},
                                ImagePatternWrap::tile, 1.0);
    const std::shared_ptr<const DisplayChunk> chunk = recorder.finish(1U, PaintPlane::control, Rect{0.0, 0.0, 96.0, 64.0});
    require(chunk != nullptr, "the picture is recorded");
    const Size size{96.0, 64.0};
    const std::vector<FrameBatchItem> items = items_of(*chunk, size);
    MemoryCorpus corpus{};
    FrameCorpusWriter writer(FrameCorpusSink{&append_bytes, &corpus});
    set_frame_corpus_capture(&writer);
    static_cast<void>(draw(items, size, chunk.get(), &registry));
    set_frame_corpus_capture(nullptr);
    require(writer.good() && writer.items() == 3U, "three items captured");
    FrameCorpusReader reader(FrameCorpusSource{&read_bytes, &corpus});
    require(reader.next() == FrameCorpusRead::frame, "a frame first");
    const FrameImageEdges edges[3] = {FrameImageEdges::antialiased, FrameImageEdges::antialiased,
                                      FrameImageEdges::rounded};
    const FrameImageWrap wraps[3] = {FrameImageWrap::clamp, FrameImageWrap::clamp, FrameImageWrap::tile};
    const std::uint32_t widths[3] = {16U, 8U, 16U};
    for (std::size_t index = 0U; index < 3U; ++index) {
        require(reader.next() == FrameCorpusRead::item, "an item");
        const FrameCorpusRecord& record = reader.record();
        const FrameKernelInput& input = record.input;
        require(record.route == FrameRoute::kernel && record.kernel_takes, "each routed to its kernel and taken");
        require(input.image_plan.planned && input.image_plan.edges == edges[index] &&
                    input.image_plan.wrap == wraps[index],
                "planned as the painter draws it");
        require(input.source_width == widths[index], "read from the image, or its reduced copy");
        const std::vector<std::uint8_t> kernel = kernel_over_before(record, 96U, 64U);
        require(largest_difference(kernel, record.after) <= 6U, "the kernel lands on the old route's bytes");
    }
    // As version 5 wrote it: planned on reading as the route plans it.
    MemoryCorpus older = as_older(corpus, 5U);
    older.at = 0U;
    FrameCorpusReader old_reader(FrameCorpusSource{&read_bytes, &older});
    require(old_reader.next() == FrameCorpusRead::frame, "the older frame first");
    require(old_reader.next() == FrameCorpusRead::item, "an older item");
    require(!old_reader.record().input.image_plan.planned || !old_reader.record().input.source.empty(),
            "an older record planned only from its source");
}

// A version 2 corpus numbers coverage_kept (5) after coverage_mask: read as
// coverage_mask, the later kinds one lower, in the reader and the split.
void older_kinds_renumbered() {
    MemoryCorpus corpus{};
    FrameCorpusWriter writer(FrameCorpusSink{&append_bytes, &corpus});
    writer.begin_frame(8U, 8U, 1.0, false);
    write_marker(writer, FrameRouteKind::coverage_mask, FrameRoute::painter, false, 1U);
    write_marker(writer, FrameRouteKind::rect_fill, FrameRoute::kernel, true, 2U);
    write_marker(writer, FrameRouteKind::glyphs, FrameRoute::kernel, true, 3U);
    require(writer.good() && writer.items() == 3U, "three items written");
    // As version 2 wrote them: coverage_kept 5, rect_fill 6, glyphs 15.
    corpus = as_older(corpus, 2U);
    const std::array<std::uint8_t, 3> old_kinds{5U, 6U, 15U};
    std::size_t at = 16U;
    std::size_t item = 0U;
    while (at + 5U <= corpus.bytes.size()) {
        const std::size_t length = static_cast<std::size_t>(corpus.bytes[at + 1U]) |
                                   static_cast<std::size_t>(corpus.bytes[at + 2U]) << 8U |
                                   static_cast<std::size_t>(corpus.bytes[at + 3U]) << 16U |
                                   static_cast<std::size_t>(corpus.bytes[at + 4U]) << 24U;
        if (corpus.bytes[at] == 2U && item < old_kinds.size()) corpus.bytes[at + 5U] = old_kinds[item++];
        at += 5U + length;
    }
    require(item == 3U, "the three kind bytes rewritten");
    FrameCorpusReader reader(FrameCorpusSource{&read_bytes, &corpus});
    require(reader.next() == FrameCorpusRead::frame && reader.version() == 2U, "a version 2 corpus reads");
    const std::array<FrameRouteKind, 3> kinds{FrameRouteKind::coverage_mask, FrameRouteKind::rect_fill,
                                              FrameRouteKind::glyphs};
    for (const FrameRouteKind kind : kinds) {
        require(reader.next() == FrameCorpusRead::item && reader.record().input.kind == kind,
                "its kinds numbered as now");
    }
    corpus.at = 0U;
    MemorySplit split{};
    gui_forms_tests::kernel_lab::SplitCounts counts{};
    const gui_forms_tests::kernel_lab::SplitResult result = gui_forms_tests::kernel_lab::split_corpus(
        FrameCorpusSource{&read_bytes, &corpus}, gui_forms_tests::kernel_lab::SplitSink{&append_split, &split}, counts);
    require(result == gui_forms_tests::kernel_lab::SplitResult::split &&
                counts.items[static_cast<std::size_t>(FrameRouteKind::rect_fill)] == 1U &&
                counts.items[static_cast<std::size_t>(FrameRouteKind::glyphs)] == 1U && counts.items_dropped == 1U,
            "the split files them under their kinds as now");
}

// A version 3 corpus has no transform flag: an item reads it from its map
// against its frame's device scale (more than a translation over it), a
// coverage item never.
void version_three_transform() {
    MemoryCorpus corpus{};
    FrameCorpusWriter writer(FrameCorpusSink{&append_bytes, &corpus});
    writer.begin_frame(8U, 8U, 2.0, false);
    const double maps[3] = {2.0, 3.0, 1.0};
    const FrameRouteKind kinds[3] = {FrameRouteKind::glyphs, FrameRouteKind::glyphs, FrameRouteKind::coverage_mask};
    for (std::size_t index = 0U; index < 3U; ++index) {
        FrameKernelInput input{};
        input.kind = kinds[index];
        input.map_a = maps[index];
        input.map_d = maps[index];
        input.transformed = true;
        FrameCorpusItem item{};
        item.input = &input;
        writer.write_item(item);
    }
    require(writer.good() && writer.items() == 3U, "three items written");
    // As version 3 wrote them: no flag byte after shaped_clip (body byte 10).
    MemoryCorpus older = as_older(corpus, 3U);
    FrameCorpusReader reader(FrameCorpusSource{&read_bytes, &older});
    require(reader.next() == FrameCorpusRead::frame && reader.version() == 3U, "a version 3 corpus reads");
    const bool expected[3] = {false, true, false};
    for (std::size_t index = 0U; index < 3U; ++index) {
        require(reader.next() == FrameCorpusRead::item && reader.record().input.map_a == maps[index],
                "its items read whole");
        require(reader.record().input.transformed == expected[index], "the flag found from the map and the frame");
    }
    require(reader.next() == FrameCorpusRead::end, "then the end");
}

void split_by_kind() {
    MemoryCorpus corpus{};
    FrameCorpusWriter writer(FrameCorpusSink{&append_bytes, &corpus});
    writer.set_label("first");
    writer.begin_frame(16U, 8U, 1.0, true);
    write_marker(writer, FrameRouteKind::rect_fill, FrameRoute::kernel, true, 1U);
    write_marker(writer, FrameRouteKind::glyphs, FrameRoute::painter, false, 2U);
    writer.set_label("second");
    writer.begin_frame(16U, 8U, 1.0, true);
    write_marker(writer, FrameRouteKind::glyphs, FrameRoute::painter, false, 3U);
    writer.set_label("third");
    writer.begin_frame(32U, 8U, 2.0, false);
    write_marker(writer, FrameRouteKind::rect_fill, FrameRoute::kernel, true, 4U);
    write_marker(writer, FrameRouteKind::line, FrameRoute::kernel, false, 5U);
    write_marker(writer, FrameRouteKind::rect_fill, FrameRoute::kernel, true, 6U);
    require(writer.good() && writer.frames() == 3U && writer.items() == 6U, "the corpus to split is written");

    MemorySplit split{};
    gui_forms_tests::kernel_lab::SplitCounts counts{};
    const gui_forms_tests::kernel_lab::SplitResult result = gui_forms_tests::kernel_lab::split_corpus(
        FrameCorpusSource{&read_bytes, &corpus}, gui_forms_tests::kernel_lab::SplitSink{&append_split, &split}, counts);
    require(result == gui_forms_tests::kernel_lab::SplitResult::split, "the corpus splits");
    require(counts.frames == 3U && counts.items_dropped == 3U, "three frames read, the painter's and untaken items dropped");
    const std::size_t rect_fill = static_cast<std::size_t>(FrameRouteKind::rect_fill);
    require(counts.items[rect_fill] == 3U && counts.bytes[rect_fill] == split.kinds[rect_fill].bytes.size(),
            "rect_fill keeps its three items, and its bytes are counted");
    for (std::size_t index = 0U; index < frame_route_kind_count; ++index) {
        if (index == rect_fill) continue;
        require(split.kinds[index].bytes.empty(), "no other kind has a file");
    }

    FrameCorpusReader reader(FrameCorpusSource{&read_bytes, &split.kinds[rect_fill]});
    require(reader.next() == FrameCorpusRead::frame && reader.frame().label == "first", "the first frame first");
    require(reader.next() == FrameCorpusRead::item && reader.record().level == 1U, "then its item");
    require(reader.next() == FrameCorpusRead::frame && reader.frame().label == "third" && reader.frame().width == 32U &&
                reader.frame().scale > 1.5,
            "the second frame, with no rect_fill, is left out; the third follows whole");
    require(reader.next() == FrameCorpusRead::item && reader.record().level == 4U &&
                reader.record().input.kind == FrameRouteKind::rect_fill && reader.record().kernel_takes,
            "its first item");
    require(reader.next() == FrameCorpusRead::item && reader.record().level == 6U, "its second item, under one frame");
    require(reader.next() == FrameCorpusRead::end, "then the end");

    MemoryCorpus cut{};
    cut.bytes.assign(corpus.bytes.begin(), corpus.bytes.end() - 3);
    MemorySplit cut_split{};
    gui_forms_tests::kernel_lab::SplitCounts cut_counts{};
    require(gui_forms_tests::kernel_lab::split_corpus(FrameCorpusSource{&read_bytes, &cut},
                                                      gui_forms_tests::kernel_lab::SplitSink{&append_split, &cut_split},
                                                      cut_counts) == gui_forms_tests::kernel_lab::SplitResult::malformed,
            "a corpus cut short does not split");
}

} // namespace

int main() {
    corpus_round_trip();
    kept_text_round_trip(TextPlacement::plain);
    kept_text_round_trip(TextPlacement::fractional_clip);
    kept_text_round_trip(TextPlacement::scaled_group);
    composite_clips_round_trip();
    declined_cases_round_trip();
    version_5_round_trip();
    image_painter_cases();
    version_6_round_trip();
    malformed_corpora();
    split_by_kind();
    older_kinds_renumbered();
    version_three_transform();
    return 0;
}
