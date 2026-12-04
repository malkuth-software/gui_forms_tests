// The kernel lab's composite proof (README.md, "Painter kinds"): the kinds
// the painter's own composites draw from kept products, kept coverage (a
// kept shadow's or a producer's mask, blended in one colour) and a kept
// part raster in place, linked with stx_skia's blit_kernels.cpp compiled
// from GUI_FORMS_KERNEL_LAB_STX_SKIA_SOURCE.
//
// A capturing workload suspends keeping, so the corpus holds no coverage
// items (blit_proof's coverage_mask line counts none), and its part
// rasters' clips have no fractional edge over them. The proof makes its
// own: per set, items at scales 1, 1.5 and 2, each one item in a paint
// list as PaintListWriter::emit_kept writes a kept product (an identity
// map, the product on whole device pixels): a coverage item with a random
// mask (runs of none and full coverage, ramps and noise) and colour, or a
// pixels item with a random raster (opaque or not) and opacity, drawn
// - by the old painter: generate_paint_item, the call Generate's painter
//   route makes (draw_coverage, or draw_part_raster_scaled under the
//   item's clip and map);
// - by the kernel route: frame_kernel_input and draw_frame_kernel_input,
//   the code gui_forms' frame route runs, over the same background.
// Sets per kind: whole_clip (the frame's clip) and fractional_clip (a clip
// with fractional edges cutting the product: the composites clip
// antialiased to them, Skia's canvas inside a transform group snaps them).
//
// The declaration is blit_proof's for blend_coverage (the kernel
// draw_mask calls; coverage_mask's lines carry it); see blit_proof.cpp for
// where each principle lies. The part raster's lines print 1-7
// unassessed, as blit_proof's.
// 8 and 9 are measured by the driver.

#include "painter_cases.hpp"
#include "gui_forms/engine/part_raster/part_raster.hpp"
#include "src/core/display/chunk/display_chunk.hpp"
#include "src/core/display/frame_plan/generate_paint_item.hpp"
#include "src/core/display/paint_list/paint_list.hpp"
#include "src/core/display/paint_list/paint_list_writer.hpp"
#include "src/render/frame/frame_kernel_scratch.hpp"

#include <array>
#include <memory>
#include <string>
#include <vector>

namespace {
using gui_forms::render::frame::FrameKernelInput;
using gui_forms::render::frame::FrameRouteKind;
using gui_forms::render::frame::FrameTarget;
using gui_forms_tests::kernel_lab::CaseRandom;
using gui_forms_tests::kernel_lab::Holds;
using gui_forms_tests::kernel_lab::KindBound;
using gui_forms_tests::kernel_lab::KindTally;
using gui_forms_tests::kernel_lab::PainterFrame;

// The generator tests' bound, as blit_proof's.
constexpr std::array<KindBound, 2> kinds{{{FrameRouteKind::coverage_mask, 6U, true},
                                          {FrameRouteKind::pixels_in_place, 6U}}};

constexpr gui_forms_tests::kernel_lab::ProofSpec spec{
    "composite_proof",
    {"blit_kernels.cpp",
     {Holds::met, Holds::met, Holds::met, Holds::unmet, Holds::met, Holds::unmet, Holds::met, Holds::unassessed,
      Holds::unassessed}},
    kinds,
};

enum class Set : std::uint8_t { whole_clip, fractional_clip };
constexpr std::array<const char*, 2> set_names{"whole_clip", "fractional_clip"};
constexpr std::size_t items_per_scale = 40U;
constexpr std::array<double, 3> scales{1.0, 1.5, 2.0};
constexpr std::uint32_t frame_width = 240U;
constexpr std::uint32_t frame_height = 180U;

// A mask of `width` x `height` (stride a few bytes more now and then):
// rows of runs, each none, full, a ramp or noise, as a blurred shadow's
// and a producer's masks mix them.
std::shared_ptr<gui_forms::detail::CoverageMask> make_mask(CaseRandom& random, const int width, const int height) {
    std::shared_ptr<gui_forms::detail::CoverageMask> mask = std::make_shared<gui_forms::detail::CoverageMask>();
    (*mask).width = width;
    (*mask).height = height;
    (*mask).stride = width + (random.below(3U) == 0U ? static_cast<int>(random.below(9U)) : 0);
    (*mask).coverage.assign(static_cast<std::size_t>((*mask).stride) * static_cast<std::size_t>(height), 0U);
    for (int row = 0; row < height; ++row) {
        std::uint8_t* const line = (*mask).coverage.data() + static_cast<std::size_t>(row) * (*mask).stride;
        int column = 0;
        while (column < width) {
            const int run = std::min(width - column, 1 + static_cast<int>(random.below(40U)));
            const std::uint32_t kind = random.below(4U);
            for (int at = 0; at < run; ++at) {
                std::uint8_t value = 0U;
                if (kind == 1U) value = 255U;
                if (kind == 2U) value = static_cast<std::uint8_t>((255 * (at + 1)) / (run + 1));
                if (kind == 3U) value = static_cast<std::uint8_t>(random.below(256U));
                line[column + at] = value;
            }
            column += run;
        }
    }
    return mask;
}

// A raster of `width` x `height` at `scale`: premultiplied pixels, every
// one opaque (copied where the clip covers whole) or a mix.
std::shared_ptr<const gui_forms::PartRaster> make_raster(CaseRandom& random, const std::uint32_t width,
                                                         const std::uint32_t height, const double scale) {
    std::shared_ptr<gui_forms::PartRaster> raster =
        gui_forms::PartRaster::create(gui_forms::DeviceExtent{width, height}, gui_forms::DeviceScale{scale});
    if (!raster) return nullptr;
    const gui_forms::PartRasterView view = (*raster).view();
    const bool opaque = random.below(2U) == 0U;
    for (std::uint32_t row = 0U; row < height; ++row) {
        std::uint8_t* const line = view.pixels.data() + static_cast<std::size_t>(row) * view.row_bytes;
        for (std::uint32_t column = 0U; column < width; ++column) {
            const std::uint32_t alpha = opaque ? 255U : random.below(256U);
            for (std::size_t channel = 0U; channel < 3U; ++channel) {
                line[column * 4U + channel] = static_cast<std::uint8_t>((random.below(256U) * alpha + 127U) / 255U);
            }
            line[column * 4U + 3U] = static_cast<std::uint8_t>(alpha);
        }
    }
    (*raster).record_opacity();
    return raster;
}

// One made item: its chunk (one coverage or pixels item) and its label.
struct MadeItem final {
    std::unique_ptr<gui_forms::detail::DisplayChunk> chunk;
    std::string label;
};

MadeItem make_item(CaseRandom& random, const FrameRouteKind kind, const Set set, const double scale,
                   const std::size_t index) {
    MadeItem made{};
    made.chunk = std::make_unique<gui_forms::detail::DisplayChunk>(
        1U, gui_forms::PaintPlane::control,
        gui_forms::Rect{0.0, 0.0, frame_width / scale, frame_height / scale}, gui_forms::detail::DisplayCommandList{});
    const int width = 1 + static_cast<int>(random.below(120U));
    const int height = 1 + static_cast<int>(random.below(90U));
    const double left = static_cast<double>(static_cast<std::int64_t>(random.below(frame_width + 20U)) - 20);
    const double top = static_cast<double>(static_cast<std::int64_t>(random.below(frame_height + 20U)) - 20);
    gui_forms::detail::PaintPlacement placement{};
    placement.clip = gui_forms::Rect{0.0, 0.0, static_cast<double>(frame_width), static_cast<double>(frame_height)};
    if (set == Set::fractional_clip) {
        placement.clip = gui_forms::Rect{left + random.between(-4.0, width * 0.5), top + random.between(-4.0, height * 0.5),
                                         random.between(1.0, width + 8.0), random.between(1.0, height + 8.0)};
    }
    const gui_forms::Rect placed{left, top, static_cast<double>(width), static_cast<double>(height)};
    {
        gui_forms::detail::PaintListWriter writer((*made.chunk).writable_paint_list(), gui_forms::PaintPlane::control);
        if (kind == FrameRouteKind::coverage_mask) {
            gui_forms::detail::CoveragePayload coverage{};
            coverage.origin = gui_forms::Point{left, top};
            coverage.color = random.colour(random.below(2U) == 0U);
            coverage.mask = make_mask(random, width, height);
            static_cast<void>(writer.emit_coverage(placement, placed, std::move(coverage)));
        } else {
            // As emit_kept writes a kept raster.
            gui_forms::detail::PixelsPayload pixels{};
            pixels.source = gui_forms::detail::PixelSource::part_raster;
            pixels.destination = placed;
            pixels.opacity = random.below(2U) == 0U ? 1.0 : random.between(0.2, 1.0);
            pixels.sampling = gui_forms::ImageSampling::nearest;
            pixels.part_raster =
                make_raster(random, static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), scale);
            const bool solid = pixels.part_raster && (*pixels.part_raster).opaque();
            static_cast<void>(writer.emit_pixels(placement, std::move(pixels), solid));
        }
        static_cast<void>(writer.finish());
    }
    made.label = std::string(gui_forms_tests::kernel_lab::kind_name(kind)) + "/" + set_names[static_cast<std::size_t>(set)] + "#" +
                 std::to_string(index) +
                 " scale=" + std::to_string(scale) + " mask=(" + std::to_string(left) + "," + std::to_string(top) + "," +
                 std::to_string(width) + "," + std::to_string(height) + ") clip=(" + std::to_string(placement.clip.x) +
                 "," + std::to_string(placement.clip.y) + "," + std::to_string(placement.clip.width) + "," +
                 std::to_string(placement.clip.height) + ")";
    return made;
}

// A made item's two draws (prove_made_item): the painter's generate_paint_item,
// and the kernel through the frame route.
struct CompositeCase final {
    const gui_forms::detail::DisplayChunk& chunk;
    double scale{};
    gui_forms::render::frame::FrameKernelScratch& scratch;
    void paint(gui_forms::render::SkiaRaster& painter) const {
        const gui_forms::detail::PaintList& list = chunk.paint_list();
        if (list.size() == 0U) return;
        static_cast<void>(gui_forms::detail::generate_paint_item(painter, list, list.item(0U), scale));
    }
    [[nodiscard]] bool kernel(const FrameTarget& target) const {
        if (chunk.paint_list().size() == 0U) return true;
        gui_forms::FrameBatchItem item{};
        item.kind = gui_forms::FrameBatchItemKind::paint_item;
        item.chunk = &chunk;
        item.clip = gui_forms::Rect{0.0, 0.0, frame_width / scale, frame_height / scale};
        item.local_clip = item.clip;
        item.paint_index = 0U;
        FrameKernelInput input{};
        if (!gui_forms::render::frame::frame_kernel_input(item, scale, input)) return false;
        if (!gui_forms::render::frame::frame_kernel_takes(input)) return false;
        return gui_forms::render::frame::draw_frame_kernel_input(input, target, 0.0, static_cast<double>(target.height),
                                                                 scratch);
    }
};
} // namespace

// Usage: composite_proof. Returns 0 when every set is equivalent, else 1.
int main() {
    using gui_forms_tests::kernel_lab::print_line;
    gui_forms::render::frame::FrameKernelScratch scratch{};
    bool equivalent = true;
    CaseRandom random(0x6D61736BULL);
    for (const KindBound& kind : kinds) {
        for (std::size_t set_index = 0U; set_index < set_names.size(); ++set_index) {
            const Set set = static_cast<Set>(set_index);
            KindTally tally{};
            for (const double scale : scales) {
                PainterFrame frame(frame_width, frame_height, scale);
                if (!frame.ready()) {
                    std::cerr << "composite_proof: the painter's raster was not made\n";
                    return 2;
                }
                for (std::size_t index = 0U; index < items_per_scale; ++index) {
                    const MadeItem made = make_item(random, kind.kind, set, scale, index);
                    CompositeCase item{*made.chunk, scale, scratch};
                    gui_forms_tests::kernel_lab::prove_made_item(frame, made.label, kind.bound, item, tally,
                                                                 static_cast<std::size_t>(frame_width) * 5U);
                }
            }
            print_line(spec, kind, tally, set_names[set_index]);
            if (tally.within != tally.items) equivalent = false;
        }
    }
    return equivalent ? 0 : 1;
}
