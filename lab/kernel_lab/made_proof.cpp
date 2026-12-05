// The kernel lab's made-case proof (README.md, "Painter kinds"): the cases
// the corpus holds few or none of, each recorded as a control records it and
// drawn twice. Per set, items at scales 1, 1.5 and 2, each one picture
// recorded by RecordingPainter at the frame's scale (so a shaped clip's
// coverage is the one the recorder builds, and a transform group's content
// carries its map). Each picture is first prepared as the window prepares
// a chunk before its frame (Painter::prepare_commands), so both draws read
// the painter's kept products (a raster's reduced copy among them). Drawn
// - by the old painter: the picture as one chunk through Painter's own
//   draw_frame on SkiaRaster (the recorded calls replayed, as the painter
//   route draws an item from its call);
// - by the kernel route: each of its paint items through frame_kernel_input,
//   frame_kernel_takes and draw_frame_kernel_input, the code gui_forms'
//   frame route runs, over the same background. An item the route does not
//   take fails the case.
// Sets:
// - hairline: lines and paths of straight edges no wider than a device
//   pixel (Skia's hairline, its alpha scaled by the width's coverage);
// - turned: shapes inside a transform group that turns (and may scale),
//   each under the group's bounds as a shaped clip;
// - shaped_clip: shapes, a gradient and a part raster under a rounded or a
//   path clip (the coverage clip mask);
// - scaled_raster: a part raster stretched over a destination not its own
//   size (composite_part_scaled's sampling);
// - resampled_raster: a part raster inside a transform group that scales
//   (Skia's linear filter, from the painter's reduced copy where the group
//   shrinks it).
// KERNEL_LAB_SET=<set> runs one set; KERNEL_LAB_INPUT=1 prints each item's
// input. The declaration is blit_proof's for blend_coverage; principles 1-7 print
// unassessed for the sets, 8 and 9 are measured by the driver.

#include "painter_cases.hpp"
#include "gui_forms/engine/part_raster/part_raster.hpp"
#include "src/core/display/chunk/display_chunk.hpp"
#include "src/core/display/recording_painter/recording_painter.hpp"
#include "src/render/frame/frame_kernel_scratch.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <memory>
#include <numbers>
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

enum class Set : std::uint8_t { hairline, turned, shaped_clip, scaled_raster, resampled_raster };
constexpr std::array<const char*, 5> set_names{"hairline", "turned", "shaped_clip", "scaled_raster",
                                               "resampled_raster"};
// The kind each set's line is printed under, and its bound.
constexpr std::array<KindBound, 5> set_kinds{{{FrameRouteKind::line, 6U},
                                              {FrameRouteKind::path_fill, 6U},
                                              {FrameRouteKind::rect_fill, 6U},
                                              {FrameRouteKind::pixels_other, 6U},
                                              {FrameRouteKind::pixels_in_place, 6U}}};

constexpr gui_forms_tests::kernel_lab::ProofSpec spec{
    "made_proof",
    {"blit_kernels.cpp",
     {Holds::unassessed, Holds::unassessed, Holds::unassessed, Holds::unassessed, Holds::unassessed,
      Holds::unassessed, Holds::unassessed, Holds::unassessed, Holds::unassessed}},
    set_kinds,
};

constexpr std::size_t items_per_scale = 40U;
constexpr std::array<double, 3> scales{1.0, 1.5, 2.0};
constexpr std::uint32_t frame_width = 240U;
constexpr std::uint32_t frame_height = 180U;

// A raster of `width` x `height` at `scale`, opaque or a mix of alphas.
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

gui_forms::Point random_point(CaseRandom& random, const double scale) {
    const gui_forms::Point point{random.between(-10.0, frame_width / scale + 10.0),
                                 random.between(-10.0, frame_height / scale + 10.0)};
    return point;
}

// A path of straight edges through 2 to 6 points, closed now and then.
void straight_path(CaseRandom& random, const double scale, std::vector<gui_forms::PaintPathVerb>& verbs,
                   std::vector<gui_forms::Point>& points) {
    verbs.clear();
    points.clear();
    const std::uint32_t count = 2U + random.below(5U);
    const gui_forms::Point start = random_point(random, scale);
    verbs.push_back(gui_forms::PaintPathVerb::move_to);
    points.push_back(start);
    for (std::uint32_t index = 1U; index < count; ++index) {
        verbs.push_back(gui_forms::PaintPathVerb::line_to);
        points.push_back(gui_forms::Point{start.x + random.between(-60.0, 60.0), start.y + random.between(-60.0, 60.0)});
    }
    if (random.below(3U) == 0U) verbs.push_back(gui_forms::PaintPathVerb::close);
}

// A closed outline: a polygon, or one with a quadratic edge.
void closed_path(CaseRandom& random, const gui_forms::Point centre, const double size,
                 std::vector<gui_forms::PaintPathVerb>& verbs, std::vector<gui_forms::Point>& points) {
    verbs.clear();
    points.clear();
    const std::uint32_t corners = 3U + random.below(4U);
    for (std::uint32_t index = 0U; index < corners; ++index) {
        const double angle = (static_cast<double>(index) + random.between(0.0, 0.6)) * 2.0 * std::numbers::pi / corners;
        const double reach = size * random.between(0.5, 1.0);
        const gui_forms::Point point{centre.x + std::cos(angle) * reach, centre.y + std::sin(angle) * reach};
        if (index == 0U) {
            verbs.push_back(gui_forms::PaintPathVerb::move_to);
        } else if (index == 1U && random.below(2U) == 0U) {
            verbs.push_back(gui_forms::PaintPathVerb::quad_to);
            points.push_back(gui_forms::Point{centre.x + std::cos(angle - 0.4) * size * 1.3,
                                              centre.y + std::sin(angle - 0.4) * size * 1.3});
        } else {
            verbs.push_back(gui_forms::PaintPathVerb::line_to);
        }
        points.push_back(point);
    }
    verbs.push_back(gui_forms::PaintPathVerb::close);
}

gui_forms::PaintPathView view_of(const std::vector<gui_forms::PaintPathVerb>& verbs,
                                 const std::vector<gui_forms::Point>& points) {
    const gui_forms::PaintPathView view{std::span<const gui_forms::PaintPathVerb>(verbs.data(), verbs.size()),
                                        std::span<const gui_forms::Point>(points.data(), points.size())};
    return view;
}

// One shape drawn into `painter` about `centre`, `size` across: a fill, a
// rounded fill, a path fill, a stroked rectangle, a line or a stroked path.
void draw_shape(CaseRandom& random, gui_forms::Painter& painter, const gui_forms::Point centre, const double size,
                std::vector<gui_forms::PaintPathVerb>& verbs, std::vector<gui_forms::Point>& points) {
    const gui_forms::Color colour = random.colour(random.below(2U) == 0U);
    const gui_forms::Rect rect{centre.x - size * random.between(0.3, 1.0), centre.y - size * random.between(0.3, 1.0),
                               size * random.between(0.6, 2.0), size * random.between(0.6, 2.0)};
    switch (random.below(6U)) {
    case 0U: painter.fill_rect(rect, colour); break;
    case 1U: painter.fill_rounded_rect(rect, random.between(0.0, size * 0.6), colour); break;
    case 2U:
        closed_path(random, centre, size, verbs, points);
        painter.fill_path(view_of(verbs, points), colour,
                          random.below(2U) == 0U ? gui_forms::PolygonFillRule::nonzero : gui_forms::PolygonFillRule::even_odd);
        break;
    case 3U: painter.stroke_rect(rect, colour, random.between(1.5, 6.0)); break;
    case 4U: {
        const gui_forms::Point to{centre.x + random.between(-size, size), centre.y + random.between(-size, size)};
        painter.draw_line(centre, to, colour, random.between(1.5, 6.0));
        break;
    }
    default: {
        closed_path(random, centre, size, verbs, points);
        if (random.below(2U) == 0U) verbs.pop_back();
        gui_forms::StrokeStyle style{};
        style.color = colour;
        style.width = random.between(1.5, 6.0);
        style.join = static_cast<gui_forms::StrokeJoin>(random.below(3U));
        style.cap = static_cast<gui_forms::StrokeCap>(random.below(3U));
        painter.stroke_path(view_of(verbs, points), style);
        break;
    }
    }
}

// One made case: its picture and its label.
struct MadeItem final {
    std::shared_ptr<const gui_forms::detail::DisplayChunk> chunk;
    std::string label;
};

MadeItem make_item(CaseRandom& random, const Set set, const double scale, const std::size_t index) {
    gui_forms::detail::RecordingPainter recorder(nullptr, gui_forms::DeviceScale{scale});
    std::vector<gui_forms::PaintPathVerb> verbs;
    std::vector<gui_forms::Point> points;
    std::string what;
    const gui_forms::Point centre = random_point(random, scale);
    const double size = random.between(6.0, 50.0);
    switch (set) {
    case Set::hairline: {
        const double width = random.below(3U) == 0U ? 0.0 : random.between(0.1, 1.0) / scale;
        const gui_forms::Color colour = random.colour(random.below(2U) == 0U);
        if (random.below(2U) == 0U) {
            recorder.draw_line(centre, random_point(random, scale), colour, width);
            what = "line";
        } else {
            straight_path(random, scale, verbs, points);
            gui_forms::StrokeStyle style{};
            style.color = colour;
            style.width = width;
            recorder.stroke_path(view_of(verbs, points), style);
            what = "path";
        }
        what += " width=" + std::to_string(width);
        break;
    }
    case Set::turned: {
        const double angle = random.between(0.05, 2.0 * std::numbers::pi - 0.05);
        const double stretch = random.below(3U) == 0U ? random.between(0.6, 1.6) : 1.0;
        const double c = std::cos(angle) * stretch;
        const double s = std::sin(angle) * stretch;
        gui_forms::PaintTransformGroup group{};
        group.bounds = gui_forms::Rect{centre.x - size * 2.5, centre.y - size * 2.5, size * 5.0, size * 5.0};
        // About the centre: x' = c x - s y + dx, y' = s x + c y + dy.
        group.transform = gui_forms::PaintTransform{c, s, -s, c, centre.x - (c * centre.x - s * centre.y),
                                                    centre.y - (s * centre.x + c * centre.y)};
        recorder.begin_transform(group);
        draw_shape(random, recorder, centre, size, verbs, points);
        recorder.end_transform();
        what = "angle=" + std::to_string(angle) + " stretch=" + std::to_string(stretch);
        break;
    }
    case Set::shaped_clip: {
        recorder.save();
        const gui_forms::Rect clip{centre.x - size, centre.y - size * 0.8, size * 2.0, size * 1.6};
        if (random.below(2U) == 0U) {
            const gui_forms::PaintCornerRadii radii{random.between(0.0, size), random.between(0.0, size),
                                                    random.between(0.0, size), random.between(0.0, size)};
            recorder.clip_rounded_rect_corners(clip, radii);
            what = "rounded";
        } else {
            closed_path(random, centre, size, verbs, points);
            recorder.clip_path(view_of(verbs, points), gui_forms::PolygonFillRule::nonzero);
            what = "path";
        }
        const std::uint32_t drawn = random.below(4U);
        if (drawn == 0U) {
            const std::uint32_t width = 4U + random.below(static_cast<std::uint32_t>(size * scale * 2.0));
            const std::uint32_t height = 4U + random.below(static_cast<std::uint32_t>(size * scale * 2.0));
            recorder.draw_part_raster(make_raster(random, width, height, scale),
                                      gui_forms::Point{centre.x - size, centre.y - size},
                                      random.below(2U) == 0U ? 1.0 : random.between(0.2, 1.0));
            what += " raster";
        } else if (drawn == 1U) {
            const std::array<gui_forms::GradientStop, 2> stops{
                gui_forms::GradientStop{0.0, random.colour(false)}, gui_forms::GradientStop{1.0, random.colour(true)}};
            recorder.fill_linear_gradient(clip, gui_forms::Point{clip.x, clip.y}, gui_forms::Point{clip.right(), clip.bottom()},
                                          std::span<const gui_forms::GradientStop>(stops.data(), stops.size()));
            what += " gradient";
        } else {
            std::vector<gui_forms::PaintPathVerb> shape_verbs;
            std::vector<gui_forms::Point> shape_points;
            draw_shape(random, recorder, gui_forms::Point{centre.x + random.between(-size, size), centre.y},
                       size * random.between(0.5, 1.5), shape_verbs, shape_points);
            what += " shape";
        }
        recorder.restore();
        break;
    }
    case Set::scaled_raster: {
        const double raster_scale = random.below(2U) == 0U ? scale : 1.0;
        const std::uint32_t width = 2U + random.below(80U);
        const std::uint32_t height = 2U + random.below(60U);
        const gui_forms::Rect destination{centre.x, centre.y, width / raster_scale * random.between(0.4, 2.5),
                                          height / raster_scale * random.between(0.4, 2.5)};
        recorder.draw_part_raster_scaled(make_raster(random, width, height, raster_scale), destination,
                                         random.below(2U) == 0U ? 1.0 : random.between(0.2, 1.0));
        what = "raster=" + std::to_string(width) + "x" + std::to_string(height) + "@" + std::to_string(raster_scale);
        break;
    }
    case Set::resampled_raster: {
        const std::array<double, 5> factors{0.6, 0.75, 1.25, 1.6, 2.0};
        const double factor = factors[random.below(static_cast<std::uint32_t>(factors.size()))];
        const std::uint32_t width = 2U + random.below(80U);
        const std::uint32_t height = 2U + random.below(60U);
        gui_forms::PaintTransformGroup group{};
        group.bounds = gui_forms::Rect{centre.x, centre.y, width / scale + 4.0, height / scale + 4.0};
        group.transform = gui_forms::PaintTransform{factor, 0.0, 0.0, factor, centre.x * (1.0 - factor),
                                                    centre.y * (1.0 - factor)};
        recorder.begin_transform(group);
        recorder.draw_part_raster(make_raster(random, width, height, scale), centre,
                                  random.below(2U) == 0U ? 1.0 : random.between(0.2, 1.0));
        recorder.end_transform();
        what = "factor=" + std::to_string(factor) + " raster=" + std::to_string(width) + "x" + std::to_string(height);
        break;
    }
    }
    MadeItem made{};
    made.chunk = recorder.finish(1U, gui_forms::PaintPlane::control,
                                 gui_forms::Rect{0.0, 0.0, frame_width / scale, frame_height / scale});
    made.label = std::string(set_names[static_cast<std::size_t>(set)]) + "#" + std::to_string(index) +
                 " scale=" + std::to_string(scale) + " " + what;
    return made;
}

// A made case's two draws (prove_made_item).
struct MadeCase final {
    const gui_forms::detail::DisplayChunk& chunk;
    double scale{};
    gui_forms::render::frame::FrameKernelScratch& scratch;
    std::uint64_t& refused;

    [[nodiscard]] gui_forms::FrameBatchItem batch_item(const gui_forms::FrameBatchItemKind kind,
                                                       const std::uint32_t paint_index) const {
        gui_forms::FrameBatchItem item{};
        item.kind = kind;
        item.chunk = &chunk;
        item.clip = gui_forms::Rect{0.0, 0.0, frame_width / scale, frame_height / scale};
        item.local_clip = item.clip;
        item.paint_index = paint_index;
        return item;
    }
    void paint(gui_forms::render::SkiaRaster& painter) const {
        const gui_forms::FrameBatchItem item = batch_item(gui_forms::FrameBatchItemKind::chunk, 0U);
        gui_forms::FrameBatch batch{};
        batch.items = std::span<const gui_forms::FrameBatchItem>(&item, 1U);
        batch.scale = scale;
        static_cast<void>(painter.gui_forms::Painter::draw_frame(batch));
    }
    [[nodiscard]] bool kernel(const FrameTarget& target) const {
        const gui_forms::detail::PaintList& list = chunk.paint_list();
        for (std::uint32_t index = 0U; index < list.size(); ++index) {
            const gui_forms::FrameBatchItem item = batch_item(gui_forms::FrameBatchItemKind::paint_item, index);
            FrameKernelInput input{};
            // Scope items (a clip's begin and end) are no route kind.
            if (!gui_forms::render::frame::frame_kernel_input(item, scale, input)) continue;
            if (std::getenv("KERNEL_LAB_INPUT") != nullptr) {
                std::printf("input kind=%u rect=(%g,%g,%g,%g) map=(%g,%g,%g,%g,%g,%g) own=(%g,%g) source=%ux%u "
                            "one_to_one=%d transformed=%d opacity=%u left=%lld top=%lld\n",
                            static_cast<unsigned>(input.kind), input.rect.x, input.rect.y, input.rect.width,
                            input.rect.height, input.map_a, input.map_b, input.map_c, input.map_d, input.map_e,
                            input.map_f, input.own_size.width, input.own_size.height, input.source_width,
                            input.source_height, input.one_to_one ? 1 : 0, input.transformed ? 1 : 0,
                            static_cast<unsigned>(input.opacity), static_cast<long long>(input.left),
                            static_cast<long long>(input.top));
            }
            if (!gui_forms::render::frame::frame_kernel_takes(input)) {
                ++refused;
                return false;
            }
            if (!gui_forms::render::frame::draw_frame_kernel_input(input, target, 0.0,
                                                                   static_cast<double>(target.height), scratch)) {
                return false;
            }
        }
        return true;
    }
};
} // namespace

// Usage: made_proof. Returns 0 when every set is equivalent, else 1.
int main() {
    using gui_forms_tests::kernel_lab::print_line;
    gui_forms::render::frame::FrameKernelScratch scratch{};
    bool equivalent = true;
    CaseRandom random(0x6D616465ULL);
    for (std::size_t set_index = 0U; set_index < set_names.size(); ++set_index) {
        const Set set = static_cast<Set>(set_index);
        const char* const only = std::getenv("KERNEL_LAB_SET");
        if (only != nullptr && std::string_view(only) != set_names[set_index]) continue;
        KindTally tally{};
        std::uint64_t refused = 0U;
        for (const double scale : scales) {
            PainterFrame frame(frame_width, frame_height, scale);
            if (!frame.ready()) {
                std::cerr << "made_proof: the painter's raster was not made\n";
                return 2;
            }
            for (std::size_t index = 0U; index < items_per_scale; ++index) {
                const MadeItem made = make_item(random, set, scale, index);
                if (!made.chunk) continue;
                MadeCase item{*made.chunk, scale, scratch, refused};
                // Prepared at the settle, as the window prepares a chunk
                // before its frame (Painter::prepare_commands): the
                // painter's kept products, which both draws read.
                static_cast<void>(frame.painter().prepare_commands(
                    item.batch_item(gui_forms::FrameBatchItemKind::chunk, 0U), scale));
                gui_forms_tests::kernel_lab::prove_made_item(frame, made.label, set_kinds[set_index].bound, item, tally,
                                                             static_cast<std::size_t>(frame_width) * 5U);
            }
        }
        print_line(spec, set_kinds[set_index], tally, set_names[set_index]);
        std::printf("made_proof set=%s refused=%llu\n", set_names[set_index], static_cast<unsigned long long>(refused));
        if (tally.within != tally.items) equivalent = false;
    }
    return equivalent ? 0 : 1;
}
