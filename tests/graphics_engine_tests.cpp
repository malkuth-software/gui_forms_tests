// The graphics engine (gui_forms/graphics) and the chart marks
// (gui_forms/plots/chart_marks), by classes of defect:
//
// - coverage: random polygons and strokes against a 16x16 point-sampled
//   reference raster under both fill rules, and conservation (the pieces of
//   a partition of a square sum to the square at every pixel: no seam, no
//   double cover);
// - damage: random edit sequences presented through the buffer-age repair
//   into the surface's rotating buffers equal a full repaint of the scene;
// - chart geometry: candles and radar polygons rasterized by the engine
//   against references computed from the marks' definitions, and Sankey
//   bands whose thickness and stacking conserve every node's flow.

#include "gui_forms/graphics/graphics_presenter/graphics_presenter.hpp"
#include "gui_forms/graphics/graphics_scene/graphics_scene.hpp"
#include "gui_forms/graphics/graphics_scene3d/graphics_scene3d.hpp"
#include "gui_forms/graphics/graphics_types/graphics_types.hpp"
#include "gui_forms/live_surface.hpp"
#include "gui_forms/plots.hpp"
#include "gui_forms/plots/chart_marks/chart_marks.hpp"
#include "gui_forms/types/paint_path/paint_path.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <span>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}

constexpr double pi = 3.14159265358979323846;

// A fixed generator, so failures reproduce.
class Random final {
public:
    explicit Random(std::uint64_t seed) noexcept : state_(seed) {}
    double unit() noexcept {
        state_ = state_ * 6364136223846793005U + 1442695040888963407U;
        return static_cast<double>(state_ >> 11U) * (1.0 / 9007199254740992.0);
    }
    double between(double low, double high) noexcept { return low + (high - low) * unit(); }

private:
    std::uint64_t state_;
};

// An opaque 4-byte-per-pixel picture the engine draws into.
struct Picture final {
    std::uint32_t width{};
    std::uint32_t height{};
    std::vector<std::byte> pixels{};

    Picture(std::uint32_t w, std::uint32_t h) : width(w), height(h), pixels(static_cast<std::size_t>(w) * h * 4U) {}

    graphics::GraphicsTarget target() noexcept {
        graphics::GraphicsTarget made{};
        made.pixels = std::span<std::byte>(pixels.data(), pixels.size());
        made.width = width;
        made.height = height;
        made.row_bytes = static_cast<std::size_t>(width) * 4U;
        return made;
    }
    // White over black: the green channel is the coverage.
    double coverage(std::uint32_t x, std::uint32_t y) const noexcept {
        const std::size_t at = (static_cast<std::size_t>(y) * width + x) * 4U + 1U;
        return std::to_integer<std::uint32_t>(pixels[at]) / 255.0;
    }
};

Rect whole_of(std::uint32_t width, std::uint32_t height) {
    const Rect whole{0.0, 0.0, static_cast<double>(width), static_cast<double>(height)};
    return whole;
}

// Draws `scene` whole into a new picture.
Picture draw_whole(graphics::GraphicsScene& scene, std::uint32_t width, std::uint32_t height) {
    Picture picture(width, height);
    scene.set_extent(width, height);
    require(scene.settle() == graphics::GraphicsCheck::ok, "a scene settles");
    const std::array<Rect, 1> region{whole_of(width, height)};
    graphics::GraphicsStatistics statistics{};
    require(scene.render(picture.target(), region, statistics) == graphics::GraphicsCheck::ok, "a scene renders");
    scene.take_damage();
    return picture;
}

// Winding number of `point` about the closed polygon `points`.
int winding(std::span<const Point> points, Point point) noexcept {
    int total = 0;
    for (std::size_t index = 0U; index < points.size(); ++index) {
        const Point a = points[index];
        const Point b = points[(index + 1U) % points.size()];
        const double side = (b.x - a.x) * (point.y - a.y) - (point.x - a.x) * (b.y - a.y);
        if (a.y <= point.y) {
            if (b.y > point.y && side > 0.0) ++total;
        } else if (b.y <= point.y && side < 0.0) {
            --total;
        }
    }
    return total;
}

// The 16x16 point-sampled coverage of one pixel.
double reference_coverage(std::span<const Point> points, PolygonFillRule rule, std::uint32_t x, std::uint32_t y) {
    int inside = 0;
    for (int sy = 0; sy < 16; ++sy) {
        for (int sx = 0; sx < 16; ++sx) {
            const Point sample{x + (sx + 0.5) / 16.0, y + (sy + 0.5) / 16.0};
            const int turns = winding(points, sample);
            const bool in = rule == PolygonFillRule::even_odd ? (turns % 2) != 0 : turns != 0;
            inside += in ? 1 : 0;
        }
    }
    return inside / 256.0;
}

PaintPath path_of(std::span<const Point> points) {
    PaintPath path;
    path.move_to(points[0]);
    for (std::size_t index = 1U; index < points.size(); ++index) path.line_to(points[index]);
    path.close();
    return path;
}

graphics::GraphicsScene white_on_black() {
    graphics::GraphicsScene scene;
    scene.set_background(Color::rgba(0, 0, 0));
    return scene;
}

// Compares a picture with the reference; returns the mean error and counts
// pixels past `bound`.
struct Comparison final {
    double mean{};
    std::size_t beyond{};
    std::size_t pixels{};
};

Comparison compare(const Picture& picture, std::span<const Point> points, PolygonFillRule rule, double bound) {
    Comparison result{};
    double sum = 0.0;
    for (std::uint32_t y = 0U; y < picture.height; ++y) {
        for (std::uint32_t x = 0U; x < picture.width; ++x) {
            const double error = std::fabs(picture.coverage(x, y) - reference_coverage(points, rule, x, y));
            sum += error;
            result.beyond += error > bound ? 1U : 0U;
        }
    }
    result.pixels = static_cast<std::size_t>(picture.width) * picture.height;
    result.mean = sum / static_cast<double>(result.pixels);
    return result;
}

// Simple (star-shaped) and self-crossing random polygons, both rules.
void test_coverage_against_reference() {
    constexpr std::uint32_t side = 48U;
    Random random(0x51ed2701U);
    for (int round = 0; round < 24; ++round) {
        const bool crossing = round % 2 == 1;
        const std::size_t count = 3U + static_cast<std::size_t>(random.unit() * 9.0);
        std::vector<Point> points;
        for (std::size_t index = 0U; index < count; ++index) {
            if (crossing) {
                points.push_back(Point{random.between(2.0, side - 2.0), random.between(2.0, side - 2.0)});
            } else {
                const double angle = 2.0 * pi * (index + random.between(0.1, 0.9)) / count;
                const double radius = random.between(6.0, side * 0.45);
                points.push_back(Point{side * 0.5 + radius * std::cos(angle), side * 0.5 + radius * std::sin(angle)});
            }
        }
        const PolygonFillRule rule = round % 4 < 2 ? PolygonFillRule::nonzero : PolygonFillRule::even_odd;
        graphics::GraphicsScene scene = white_on_black();
        const PaintPath path = path_of(points);
        require(scene.add_fill(path.view(), rule, graphics::GraphicsPaint::solid(Color::rgba(255, 255, 255))).check ==
                    graphics::GraphicsCheck::ok,
                "a fill is added");
        const Picture picture = draw_whole(scene, side, side);
        const Comparison result = compare(picture, points, rule, 0.1);
        // Exact area per cell for one contour; edges crossing inside one
        // pixel are approximated (the accumulation method's known limit).
        require(result.mean < 0.01, "coverage must match the reference raster on average");
        const std::size_t allowed = crossing ? result.pixels / 50U : result.pixels / 400U;
        require(result.beyond <= allowed, "coverage must match the reference raster at almost every pixel");
    }
}

// A stroke's outline against the reference of its exact shape: a straight
// butt-capped segment is a rectangle.
void test_stroke_against_reference() {
    constexpr std::uint32_t side = 48U;
    Random random(0x7a11U);
    for (int round = 0; round < 12; ++round) {
        const Point a{random.between(8.0, 40.0), random.between(8.0, 40.0)};
        const Point b{random.between(8.0, 40.0), random.between(8.0, 40.0)};
        const double length = std::hypot(b.x - a.x, b.y - a.y);
        if (length < 4.0) continue;
        const double width = random.between(1.0, 9.0);
        const Point normal{-(b.y - a.y) / length * width * 0.5, (b.x - a.x) / length * width * 0.5};
        const std::array<Point, 4> outline{Point{a.x + normal.x, a.y + normal.y}, Point{b.x + normal.x, b.y + normal.y},
                                           Point{b.x - normal.x, b.y - normal.y}, Point{a.x - normal.x, a.y - normal.y}};
        PaintPath line;
        line.move_to(a);
        line.line_to(b);
        graphics::GraphicsStroke stroke{};
        stroke.width = width;
        stroke.cap = StrokeCap::butt;
        graphics::GraphicsScene scene = white_on_black();
        require(scene.add_stroke(line.view(), stroke, graphics::GraphicsPaint::solid(Color::rgba(255, 255, 255))).check ==
                    graphics::GraphicsCheck::ok,
                "a stroke is added");
        const Picture picture = draw_whole(scene, side, side);
        const Comparison result = compare(picture, outline, PolygonFillRule::nonzero, 0.1);
        require(result.mean < 0.01 && result.beyond <= result.pixels / 400U,
                "a butt-capped segment's stroke must cover its rectangle");
    }
}

// Triangles of a fan partitioning a square, each drawn alone: their sum is
// the square's coverage at every pixel.
void test_partition_conserves_coverage() {
    constexpr std::uint32_t side = 40U;
    Random random(0xc0feU);
    const Point centre{random.between(12.0, 28.0), random.between(12.0, 28.0)};
    const std::array<Point, 4> corners{Point{5.3, 4.7}, Point{35.1, 4.7}, Point{35.1, 34.9}, Point{5.3, 34.9}};
    std::vector<double> sum(static_cast<std::size_t>(side) * side, 0.0);
    std::size_t pieces = 0U;
    for (std::size_t edge = 0U; edge < corners.size(); ++edge) {
        // Each square edge split at a random point: 8 triangles.
        const Point a = corners[edge];
        const Point b = corners[(edge + 1U) % corners.size()];
        const double t = random.between(0.2, 0.8);
        const Point middle{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
        const std::array<std::array<Point, 3>, 2> triangles{std::array<Point, 3>{centre, a, middle},
                                                            std::array<Point, 3>{centre, middle, b}};
        for (const std::array<Point, 3>& triangle : triangles) {
            graphics::GraphicsScene scene = white_on_black();
            const PaintPath path = path_of(triangle);
            static_cast<void>(scene.add_fill(path.view(), PolygonFillRule::nonzero,
                                             graphics::GraphicsPaint::solid(Color::rgba(255, 255, 255))));
            const Picture picture = draw_whole(scene, side, side);
            for (std::uint32_t y = 0U; y < side; ++y) {
                for (std::uint32_t x = 0U; x < side; ++x) sum[y * side + x] += picture.coverage(x, y);
            }
            ++pieces;
        }
    }
    graphics::GraphicsScene square = white_on_black();
    const PaintPath path = path_of(corners);
    static_cast<void>(square.add_fill(path.view(), PolygonFillRule::nonzero,
                                      graphics::GraphicsPaint::solid(Color::rgba(255, 255, 255))));
    const Picture whole = draw_whole(square, side, side);
    // Each piece rounds to a byte: at most half a level each, plus one.
    const double bound = (static_cast<double>(pieces) * 0.5 + 1.0) / 255.0;
    for (std::uint32_t y = 0U; y < side; ++y) {
        for (std::uint32_t x = 0U; x < side; ++x) {
            require(std::fabs(sum[y * side + x] - whole.coverage(x, y)) <= bound,
                    "a partition's pieces must sum to the whole: no seam and no double cover");
        }
    }
}

// Random edits presented through buffer-age repair, the presenter taking a
// frame only now and then: every taken frame equals a full repaint.
void test_buffer_age_repair_equals_full_repaint() {
    constexpr std::uint32_t width = 96U;
    constexpr std::uint32_t height = 64U;
    Random random(0xda3a6eU);
    graphics::GraphicsPresenter presenter;
    require(presenter.resize(width, height), "the presenter makes its surface");
    graphics::GraphicsScene scene;
    scene.set_background(Color::rgba(240, 236, 228));
    std::vector<graphics::GraphicsNodeId> nodes;
    for (std::size_t index = 0U; index < 12U; ++index) {
        std::array<Point, 5> points{};
        for (std::size_t corner = 0U; corner < points.size(); ++corner) {
            const double angle = 2.0 * pi * corner / points.size();
            const double radius = random.between(4.0, 14.0);
            points[corner] = Point{radius * std::cos(angle), radius * std::sin(angle)};
        }
        const PaintPath path = path_of(points);
        const Color colour = Color::rgba(static_cast<std::uint8_t>(random.between(0.0, 255.0)),
                                         static_cast<std::uint8_t>(random.between(0.0, 255.0)),
                                         static_cast<std::uint8_t>(random.between(0.0, 255.0)));
        const graphics::GraphicsAdded added =
            index % 3U == 0U
                ? scene.add_stroke(path.view(), graphics::GraphicsStroke{}, graphics::GraphicsPaint::solid(colour))
                : scene.add_fill(path.view(), PolygonFillRule::nonzero, graphics::GraphicsPaint::solid(colour));
        require(added.check == graphics::GraphicsCheck::ok, "a node is added");
        nodes.push_back(added.id);
        static_cast<void>(scene.set_transform(
            added.id, graphics::GraphicsTransform::translation(random.between(0.0, width), random.between(0.0, height))));
    }
    const int presenter_token = 0;
    std::size_t compared = 0U;
    for (int frame = 0; frame < 80; ++frame) {
        const std::size_t edits = 1U + static_cast<std::size_t>(random.unit() * 3.0);
        for (std::size_t edit = 0U; edit < edits; ++edit) {
            const graphics::GraphicsNodeId node = nodes[static_cast<std::size_t>(random.unit() * nodes.size())];
            const double choice = random.unit();
            if (choice < 0.6) {
                const graphics::GraphicsTransform pose =
                    graphics::GraphicsTransform::rotation(random.between(0.0, 2.0 * pi))
                        .then(graphics::GraphicsTransform::translation(random.between(-8.0, width + 8.0),
                                                                       random.between(-8.0, height + 8.0)));
                static_cast<void>(scene.set_transform(node, pose));
            } else if (choice < 0.8) {
                static_cast<void>(scene.set_visible(node, random.unit() < 0.7));
            } else {
                static_cast<void>(scene.set_paint(node, graphics::GraphicsPaint::solid(Color::rgba(
                                                            static_cast<std::uint8_t>(random.between(0.0, 255.0)), 40, 90))));
            }
        }
        const graphics::GraphicsPresented presented = presenter.present(scene);
        require(presented.outcome != graphics::GraphicsPresentOutcome::failed, "a frame presents");
        // The presenter shows only some frames, so buffers age unevenly. A
        // refused frame (no free buffer) leaves the newest grant behind the
        // scene; the next published frame catches up.
        const bool current = presented.outcome == graphics::GraphicsPresentOutcome::published ||
                             presented.outcome == graphics::GraphicsPresentOutcome::unchanged;
        if (random.unit() < 0.55 || !current) {
            const LiveSurfaceFrame shown = (*presenter.surface()).acquire_for_presentation(&presenter_token);
            if (!shown) continue;
            if (!current) {
                (*presenter.surface()).notify_presented(shown.generation(), LiveDisplayTiming{});
                continue;
            }
            graphics::GraphicsScene& same = scene;
            Picture full(width, height);
            const std::array<Rect, 1> region{whole_of(width, height)};
            graphics::GraphicsStatistics statistics{};
            require(same.render(full.target(), region, statistics) == graphics::GraphicsCheck::ok, "a full repaint");
            const BorrowedSpan<std::byte> bytes = shown.pixels();
            for (std::uint32_t y = 0U; y < height; ++y) {
                for (std::uint32_t x = 0U; x < width * 4U; ++x) {
                    const int got = std::to_integer<int>(bytes[y * shown.row_bytes() + x]);
                    const int want = std::to_integer<int>(full.pixels[y * width * 4U + x]);
                    // Band clipping may round a coverage differently by one level.
                    require(std::abs(got - want) <= 1, "a repaired buffer must equal a full repaint");
                }
            }
            ++compared;
            (*presenter.surface()).notify_presented(shown.generation(), LiveDisplayTiming{});
        }
    }
    require(compared > 20U, "the repair test compares many frames");
}

// The fraction of `picture` covered, summed over a column.
double column_coverage(const Picture& picture, std::uint32_t x) noexcept {
    double sum = 0.0;
    for (std::uint32_t y = 0U; y < picture.height; ++y) sum += picture.coverage(x, y);
    return sum;
}

plots::Axis axis_over(double minimum, double maximum, plots::AxisSide side) {
    plots::Axis axis{};
    axis.range = plots::PlotRange{minimum, maximum};
    axis.side = side;
    return axis;
}

// Candles drawn from their marks against rectangles computed from the
// candle definition (data to device by the same axes, done here by hand).
void test_candle_marks_against_reference() {
    constexpr std::uint32_t width = 120U;
    constexpr std::uint32_t height = 80U;
    const Rect plot{0.0, 0.0, static_cast<double>(width), static_cast<double>(height)};
    const plots::PlotTransformResult made =
        plots::PlotTransform::make(axis_over(0.0, 10.0, plots::AxisSide::bottom), axis_over(0.0, 100.0, plots::AxisSide::left),
                                   plot, 1.0);
    require(made.check == plots::PlotTransformCheck::valid, "the candle plot's transform is valid");
    Random random(0xca2d1eU);
    for (int round = 0; round < 10; ++round) {
        plots::Candle candle{};
        candle.x = random.between(2.0, 8.0);
        candle.open = random.between(20.0, 80.0);
        candle.close = random.between(20.0, 80.0);
        candle.high = std::max(candle.open, candle.close) + random.between(0.0, 15.0);
        candle.low = std::min(candle.open, candle.close) - random.between(0.0, 15.0);
        const double body_width = random.between(0.3, 1.2);
        const plots::CandleMarks marks = plots::candle_marks(candle, body_width, 2.0, made.transform);
        require(marks.drawn && marks.rising == (candle.close >= candle.open), "a valid candle is drawn");
        // Reference, by hand: x maps 0..10 to 0..width, y 0..100 to height..0.
        const double sx = width / 10.0;
        const double sy = height / 100.0;
        const double left = (candle.x - body_width * 0.5) * sx;
        const double right = (candle.x + body_width * 0.5) * sx;
        double top = height - std::max(candle.open, candle.close) * sy;
        double bottom = height - std::min(candle.open, candle.close) * sy;
        if (bottom - top < 1.0) {
            const double middle = (top + bottom) * 0.5;
            top = middle - 0.5;
            bottom = middle + 0.5;
        }
        const std::array<Point, 4> body{Point{left, top}, Point{right, top}, Point{right, bottom}, Point{left, bottom}};
        graphics::GraphicsScene scene = white_on_black();
        PaintPath path;
        path.move_to(Point{marks.body.x, marks.body.y});
        path.line_to(Point{marks.body.x + marks.body.width, marks.body.y});
        path.line_to(Point{marks.body.x + marks.body.width, marks.body.y + marks.body.height});
        path.line_to(Point{marks.body.x, marks.body.y + marks.body.height});
        path.close();
        static_cast<void>(scene.add_fill(path.view(), PolygonFillRule::nonzero,
                                         graphics::GraphicsPaint::solid(Color::rgba(255, 255, 255))));
        const Picture picture = draw_whole(scene, width, height);
        const Comparison result = compare(picture, body, PolygonFillRule::nonzero, 0.1);
        require(result.beyond <= 2U, "a candle body must lie where its open and close put it");
        // The wick spans low to high, centred on x.
        const double wick_top = height - candle.high * sy;
        const double wick_bottom = height - candle.low * sy;
        require(std::fabs(marks.wick.y - wick_top) < 0.01 &&
                    std::fabs(marks.wick.y + marks.wick.height - wick_bottom) < 0.01 &&
                    std::fabs(marks.wick.x + marks.wick.width * 0.5 - candle.x * sx) < 0.01,
                "a candle wick must run from its low to its high on its x");
    }
}

// Radar polygons against the polygon of the definition: the first spoke
// straight up, clockwise, radius linear in the value.
void test_radar_polygon_against_reference() {
    constexpr std::uint32_t side = 64U;
    Random random(0x2ad4U);
    for (int round = 0; round < 8; ++round) {
        const std::size_t axes = 3U + static_cast<std::size_t>(random.unit() * 7.0);
        const plots::RadarFrame frame{axes, 0.0, 10.0};
        std::vector<double> values(axes);
        for (double& value : values) value = random.between(1.0, 10.0);
        std::vector<Point> marks(axes);
        require(plots::radar_polygon(frame, values, marks) == axes, "a radar polygon has one point per axis");
        // Data units (y up, radius 1) to pixels.
        const double scale = side * 0.45;
        std::vector<Point> device(axes);
        std::vector<Point> reference(axes);
        for (std::size_t axis = 0U; axis < axes; ++axis) {
            device[axis] = Point{side * 0.5 + marks[axis].x * scale, side * 0.5 - marks[axis].y * scale};
            const double angle = 2.0 * pi * axis / axes;
            const double radius = values[axis] / 10.0 * scale;
            reference[axis] = Point{side * 0.5 + radius * std::sin(angle), side * 0.5 - radius * std::cos(angle)};
        }
        graphics::GraphicsScene scene = white_on_black();
        const PaintPath path = path_of(device);
        static_cast<void>(scene.add_fill(path.view(), PolygonFillRule::nonzero,
                                         graphics::GraphicsPaint::solid(Color::rgba(255, 255, 255))));
        const Picture picture = draw_whole(scene, side, side);
        const Comparison result = compare(picture, reference, PolygonFillRule::nonzero, 0.1);
        require(result.mean < 0.01 && result.beyond <= result.pixels / 400U,
                "a radar polygon must put each value on its spoke at its radius");
    }
}

// Sankey: each node's flow in and out conserved by the bands' thickness;
// bands stacked without overlap; a band's raster as thick as its value.
void test_sankey_conserves_flow() {
    constexpr std::array<std::size_t, 6> columns{0U, 0U, 1U, 1U, 2U, 2U};
    constexpr std::array<plots::SankeyLink, 7> links{
        plots::SankeyLink{0U, 2U, 30.0}, plots::SankeyLink{0U, 3U, 10.0}, plots::SankeyLink{1U, 3U, 25.0},
        plots::SankeyLink{2U, 4U, 20.0}, plots::SankeyLink{2U, 5U, 10.0}, plots::SankeyLink{3U, 5U, 35.0},
        plots::SankeyLink{1U, 5U, 5.0}};
    constexpr std::uint32_t width = 200U;
    constexpr std::uint32_t height = 120U;
    plots::SankeyLayoutOptions options{};
    options.area = Rect{0.0, 0.0, static_cast<double>(width), static_cast<double>(height)};
    options.node_width = 8.0;
    options.node_gap = 6.0;
    std::array<Rect, columns.size()> nodes{};
    std::array<plots::SankeyBand, links.size()> bands{};
    std::array<std::size_t, links.size()> order{};
    static_assert(links.size() >= columns.size());
    // Negative control: scratch one short is refused before anything is written.
    require(plots::sankey_layout(columns, links, options, nodes, bands,
                                 std::span<std::size_t>(order.data(), order.size() - 1U)) ==
                plots::SankeyCheck::too_small,
            "the Sankey refuses scratch shorter than sankey_order_size");
    require(plots::sankey_layout(columns, links, options, nodes, bands, order) == plots::SankeyCheck::ok,
            "the Sankey lays out");
    // The work follows the nodes and links, not the column numbers: two
    // nodes a trillion columns apart lay out at once, and the last column
    // number, which has no column count after it, is refused.
    {
        const std::array<std::size_t, 2> far_columns{0U, 1000000000000U};
        const std::array<plots::SankeyLink, 1> far_link{plots::SankeyLink{0U, 1U, 1.0}};
        std::array<Rect, 2> far_nodes{};
        std::array<plots::SankeyBand, 1> far_bands{};
        std::array<std::size_t, 2> far_order{};
        require(plots::sankey_layout(far_columns, far_link, options, far_nodes, far_bands, far_order) ==
                    plots::SankeyCheck::ok,
                "far-apart columns lay out by their nodes");
        const std::array<std::size_t, 2> last_columns{0U, std::numeric_limits<std::size_t>::max()};
        require(plots::sankey_layout(last_columns, far_link, options, far_nodes, far_bands, far_order) ==
                    plots::SankeyCheck::invalid_argument,
                "the last column number is refused");
    }
    double scale = 0.0;
    for (const plots::SankeyBand& band : bands) {
        const double value = links[band.link].value;
        const double source = band.source_high - band.source_low;
        const double target = band.target_high - band.target_low;
        require(source > 0.0 && std::fabs(source - target) < 1e-9, "a band keeps its thickness end to end");
        if (scale == 0.0) scale = source / value;
        require(std::fabs(source / value - scale) < 1e-9, "every band has one scale: thickness is flow");
    }
    for (std::size_t node = 0U; node < nodes.size(); ++node) {
        double out = 0.0;
        double in = 0.0;
        std::vector<std::array<double, 2>> leaving;
        std::vector<std::array<double, 2>> arriving;
        for (const plots::SankeyBand& band : bands) {
            if (links[band.link].source == node) {
                out += band.source_high - band.source_low;
                leaving.push_back({band.source_low, band.source_high});
            }
            if (links[band.link].target == node) {
                in += band.target_high - band.target_low;
                arriving.push_back({band.target_low, band.target_high});
            }
        }
        const double tall = nodes[node].height;
        require(std::fabs(tall - std::max(in, out)) < 1e-6, "a node is as tall as its larger flow");
        for (std::vector<std::array<double, 2>>* side : {&leaving, &arriving}) {
            std::sort((*side).begin(), (*side).end());
            for (std::size_t index = 0U; index < (*side).size(); ++index) {
                const std::array<double, 2>& span = (*side)[index];
                require(span[0] >= nodes[node].y - 1e-9 && span[1] <= nodes[node].y + tall + 1e-9,
                        "a band leaves and reaches within its node");
                if (index > 0U) require(span[0] >= (*side)[index - 1U][1] - 1e-9, "bands at a node do not overlap");
            }
        }
    }
    // A band's raster: just right of its source and just left of its target,
    // a column's coverage is the band's thickness.
    for (const plots::SankeyBand& band : bands) {
        std::array<Point, 2U * (32U + 1U)> outline{};
        require(plots::sankey_band_outline(band, 32U, outline) == outline.size(), "a band outline has 2 (steps + 1) points");
        for (Point& point : outline) point.y = height - point.y;
        graphics::GraphicsScene scene = white_on_black();
        const PaintPath path = path_of(outline);
        static_cast<void>(scene.add_fill(path.view(), PolygonFillRule::nonzero,
                                         graphics::GraphicsPaint::solid(Color::rgba(255, 255, 255))));
        const Picture picture = draw_whole(scene, width, height);
        const double thickness = band.source_high - band.source_low;
        const std::uint32_t near_source = static_cast<std::uint32_t>(std::ceil(band.source_x));
        const std::uint32_t near_target = static_cast<std::uint32_t>(std::floor(band.target_x)) - 1U;
        require(std::fabs(column_coverage(picture, near_source) - thickness) < 0.6 &&
                    std::fabs(column_coverage(picture, near_target) - thickness) < 0.6,
                "a band's raster is as thick as its flow at both ends");
    }
}

// A half cell makes the difference between average winding and the
// average of a per-point winding rule visible at once.
void test_repeated_contours() {
    for (const PolygonFillRule rule : {PolygonFillRule::nonzero, PolygonFillRule::even_odd}) {
        PaintPath path{};
        for (std::size_t copies = 1U; copies <= 3U; ++copies) {
            path.move_to({1.5, 1.0});
            path.line_to({6.0, 1.0});
            path.line_to({6.0, 6.0});
            path.line_to({1.5, 6.0});
            path.close();
            graphics::GraphicsScene scene{};
            scene.set_background(Color::rgba(0, 0, 0));
            const graphics::GraphicsPaint white = graphics::GraphicsPaint::solid(Color::rgba(255, 255, 255));
            const graphics::GraphicsAdded added = scene.add_fill(path.view(), rule, white);
            require(added.check == graphics::GraphicsCheck::ok, "repeated contour admitted");
            const Picture frame = draw_whole(scene, 8U, 8U);
            const bool empty = copies == 2U && rule == PolygonFillRule::even_odd;
            require(frame.coverage(3U, 3U) == (empty ? 0.0 : 1.0), "interior winding");
            require(frame.coverage(1U, 3U) == (empty ? 0.0 : 128.0 / 255.0), "coincident boundaries");
        }
    }
}

void test_retained_colours() {
    namespace g = gui_forms::graphics;
    g::GraphicsScene3D scene{};
    g::GraphicsMaterial3D material{};
    material.vertex_colors = true;
    material.light = g::GraphicsLight3D::none;
    material.cull_back_faces = false;
    const std::array<g::GraphicsVertex3D, 3> corners{{{{-2.0, -2.0, 0.0}, {0.0, 0.0, 1.0}, Color::rgba(255, 0, 0)},
                                                      {{2.0, -2.0, 0.0}, {0.0, 0.0, 1.0}, Color::rgba(0, 255, 0)},
                                                      {{0.0, 2.0, 0.0}, {0.0, 0.0, 1.0}, Color::rgba(0, 0, 255)}}};
    const std::array<std::uint32_t, 3> indices{0U, 1U, 2U};
    const g::GraphicsAdded triangle = scene.add_mesh(corners, indices, material);
    require(triangle.check == g::GraphicsCheck::ok, "mesh");
    Picture first(128U, 128U);
    Picture last(128U, 128U);
    g::GraphicsStatistics stats{};
    require(scene.render(first.target(), stats) == g::GraphicsCheck::ok, "vertex colours");
    g::GraphicsMaterial3D uniform = material;
    uniform.vertex_colors = false;
    uniform.color = Color::rgba(240, 240, 240, 128);
    require(scene.set_material(triangle.id, uniform) == g::GraphicsCheck::ok, "select uniform");
    require(scene.render(last.target(), stats) == g::GraphicsCheck::ok, "uniform");
    require(last.pixels != first.pixels, "material change visible");
    for (std::size_t pixel = 3U; pixel < last.pixels.size(); pixel += 4U) {
        require(last.pixels[pixel] == std::byte{255}, "opaque output");
    }
    require(scene.set_material(triangle.id, material) == g::GraphicsCheck::ok, "restore");
    require(scene.render(last.target(), stats) == g::GraphicsCheck::ok, "restored mesh");
    require(first.pixels == last.pixels, "uniform material preserves vertex colours");

    const g::GraphicsAdded ball = scene.add_sphere(1.5, 12U, 24U, uniform);
    require(ball.check == g::GraphicsCheck::ok, "add moving suffix");
    require(scene.render(last.target(), stats) == g::GraphicsCheck::ok, "two objects");
    require(scene.set_visible(ball.id, false) == g::GraphicsCheck::ok, "hide last object");
    require(scene.render(last.target(), stats) == g::GraphicsCheck::ok, "prefix only");
    require(first.pixels == last.pixels, "hiding the suffix restores the prefix");
    require(scene.remove(triangle.id) == g::GraphicsCheck::ok, "retire first slot");
    require(scene.set_visible(ball.id, true) == g::GraphicsCheck::ok, "show remaining object");
    require(scene.render(last.target(), stats) == g::GraphicsCheck::ok, "reordered materials");
    require(!scene.contains(triangle.id), "no revival of the retired mesh");
}

void test_arc_closure() {
    PaintPath path{};
    path.arc_to({30, 20}, {10, 10}, 0, 360);
    path.close();
    std::array<Point, 512> points{};
    std::array<FlattenedContour, 4> contours{};
    const FlattenedPath flat = flatten_paint_path(path.view(), 0.1, points, contours);
    require(!flat.truncated && flat.contour_count == 1U && flat.point_count > 1U, "flat ring");
    require(points.front() == points[flat.point_count - 1U] && points.front().x == 40.0,
            "an initial arc closes to its own start");
}

void test_desktop_brushes() {
    namespace g = gui_forms::graphics;
    g::GraphicsScene scene{};
    const Color black = Color::rgba(0, 0, 0);
    const Color white = Color::rgba(255, 255, 255);
    scene.set_background(black);
    PaintPath path{};
    path.move_to({0, 0});
    path.line_to({7, 0});
    path.line_to({7, 10});
    path.line_to({0, 10});
    path.close();
    const g::GraphicsAdded first =
        scene.add_fill(path.view(), PolygonFillRule::nonzero, g::GraphicsPaint::solid(white));
    require(first.check == g::GraphicsCheck::ok, "add tile");
    constexpr std::array<g::InkSample, 2> dots{{{0, 255}, {1, 255}}};
    const std::array<Color, 2> colors{white, black};
    const stxlib::View<g::InkSample> cell(dots.data(), dots.size());
    const stxlib::View<Color> ink(colors.data(), colors.size());
    require(scene.set_texture(first.id, 2U, 1U, cell, ink) == g::GraphicsCheck::ok, "copy ink cell");
    const g::BrushPlacement origin{g::BrushSpace::drawing, g::GraphicsTransform::translation(-1.0, 0.0)};
    require(scene.set_brush_placement(first.id, origin) == g::GraphicsCheck::ok, "common origin");
    const g::GraphicsAdded other = scene.add_instance(first.id, g::GraphicsTransform::translation(7, 0));
    require(other.check == g::GraphicsCheck::ok, "instance");
    const Picture image = draw_whole(scene, 14U, 10U);
    for (std::uint32_t x = 0U; x < 14U; ++x) {
        require(image.coverage(x, 3U) == static_cast<double>(x % 2U), "same phase across an odd seam");
    }
    const stxlib::Optional<g::GraphicsPick> hit = scene.pick({9.0, 3.0});
    require(hit.present() && (*hit.value()).id == other.id && (*hit.value()).local == Point{2.0, 3.0}, "instance pick");
    require(scene.set_clip(other.id, {7, 0, 1, 10}) == g::GraphicsCheck::ok, "clip");
    const std::array<Color, 2> reversed{black, white};
    require(scene.set_palette(first.id, stxlib::View<Color>(colors.data(), 1U)) == g::GraphicsCheck::invalid_argument,
            "refuse a palette missing the last index");
    require(scene.set_palette(first.id, stxlib::View<Color>(reversed.data(), reversed.size())) == g::GraphicsCheck::ok,
            "recolour independently");
    const Picture changed = draw_whole(scene, 14U, 10U);
    require(changed.coverage(0U, 3U) == 1.0 && changed.coverage(7U, 3U) == 1.0 && changed.coverage(9U, 3U) == 0.0 &&
                scene.pick({9, 3}).absent(),
            "clip and independent inks");
    require(scene.remove(first.id) == g::GraphicsCheck::ok && scene.clear_clip(other.id) == g::GraphicsCheck::ok,
            "retire original");
    require(scene.set_brush_placement(other.id, {}) == g::GraphicsCheck::ok, "local phase");
    const Picture retained = draw_whole(scene, 14U, 10U);
    require(retained.coverage(7U, 3U) == 1.0 && retained.coverage(8U, 3U) == 0.0, "instance outlives original");
    const g::BrushPlacement surface{g::BrushSpace::surface, g::GraphicsTransform::scaling(1.5, 1.5)};
    require(scene.set_brush_placement(other.id, surface) == g::GraphicsCheck::ok, "fractional cell");
    const Picture scaled = draw_whole(scene, 14U, 10U);
    Picture repaired(14U, 10U);
    const std::array<Rect, 2> pieces{{{0, 0, 9, 10}, {9, 0, 5, 10}}};
    g::GraphicsStatistics stats{};
    require(scene.render(repaired.target(), pieces, stats) == g::GraphicsCheck::ok && scaled.pixels == repaired.pixels,
            "shared brush is independent of damage");
}

void test_reusable_pen() {
    namespace g = gui_forms::graphics;
    PaintPath line{};
    line.move_to({1, 4});
    line.line_to({19, 4});
    line.line_to({19, 9});
    const stxlib::Optional<PathLocation> turn = locate_paint_path(line.view(), 18.0);
    require(turn.present() && (*turn.value()).point == Point{19, 4} && (*turn.value()).tangent == Point{0, 1} &&
                (*turn.value()).normal == Point{-1, 0},
            "outgoing tangent");
    g::GraphicsScene scene{};
    scene.set_background(Color::rgba(0, 0, 0));
    const g::GraphicsPaint white = g::GraphicsPaint::solid(Color::rgba(255, 255, 255));
    const g::GraphicsAdded added = scene.add_stroke(line.view(), g::GraphicsStroke{2.0}, white);
    require(added.check == g::GraphicsCheck::ok, "add pen");
    g::PenPattern pen{};
    pen.cosmetic = true;
    pen.dash_count = 2U;
    pen.dashes[0] = 3.0;
    pen.dashes[1] = 2.0;
    require(scene.set_pen_pattern(added.id, pen) == g::GraphicsCheck::ok, "dash");
    require(scene.set_view_transform(g::GraphicsTransform::scaling(2, 2)) == g::GraphicsCheck::ok, "scale");
    const Picture dashed = draw_whole(scene, 44U, 22U);
    require(dashed.coverage(2, 7) == 1.0 && dashed.coverage(2, 6) == 0.0 && dashed.coverage(5, 7) == 0.0 &&
                dashed.coverage(7, 8) == 1.0 && scene.pick({5.5, 7.5}).absent(),
            "cosmetic dash and gap");
    pen.dash_count = 0U;
    pen.cosmetic = false;
    pen.band_count = 2U;
    pen.bands[0] = {0.0, 0.25, Color::rgba(255, 255, 255)};
    pen.bands[1] = {0.75, 1.0, Color::rgba(255, 255, 255)};
    require(scene.set_pen_pattern(added.id, pen) == g::GraphicsCheck::ok, "double rule");
    const Picture ruled = draw_whole(scene, 44U, 22U);
    require(ruled.coverage(6, 6) == 1.0 && ruled.coverage(6, 7) == 0.0 && ruled.coverage(6, 9) == 1.0,
            "two bands keep the middle clear");
    pen.band_count = 0U;
    require(scene.set_pen_pattern(added.id, pen) == g::GraphicsCheck::ok, "single rule");
    constexpr std::array<g::InkSample, 2> repeat{{{0, 255}, {0, 0}}};
    require(scene.set_texture(added.id, 2, 1, stxlib::View<g::InkSample>(repeat.data(), repeat.size()), {}) ==
                g::GraphicsCheck::ok,
            "coverage only");
    require(scene.set_brush_placement(added.id, {g::BrushSpace::stroke, {}}) == g::GraphicsCheck::ok, "follow line");
    const Picture marks = draw_whole(scene, 44U, 22U);
    require(marks.coverage(2, 7) == 1.0 && marks.coverage(4, 7) == 0.0 && marks.coverage(37, 10) == 0.0 &&
                marks.coverage(37, 12) == 1.0,
            "stroke length around corner");
}

void test_edge_light() {
    namespace g = gui_forms::graphics;
    PaintPath rect{};
    rect.move_to({2, 2});
    rect.line_to({30, 2});
    rect.line_to({30, 30});
    rect.line_to({2, 30});
    rect.close();
    g::GraphicsScene scene{};
    const g::GraphicsAdded panel =
        scene.add_fill(rect.view(), PolygonFillRule::nonzero, g::GraphicsPaint::solid(Color::rgba(120, 120, 120)));
    require(panel.check == g::GraphicsCheck::ok, "panel");
    static_cast<void>(draw_whole(scene, 32U, 32U));
    require(scene.set_edge_profile(panel.id, {4, 2, {-1, 0}}) == g::GraphicsCheck::ok, "light left");
    const Picture left = draw_whole(scene, 32U, 32U);
    require(scene.set_edge_profile(panel.id, {4, 2, {1, 0}}) == g::GraphicsCheck::ok &&
                scene.settle() == g::GraphicsCheck::ok,
            "light right");
    Picture right = left;
    g::GraphicsStatistics stats{};
    require(scene.render(right.target(), scene.damage(), stats) == g::GraphicsCheck::ok &&
                stats.outlines_rebuilt == 0U && stats.outlines_moved == 0U,
            "relight without geometry");
    require(left.coverage(3, 14) > right.coverage(3, 14) && left.coverage(15, 14) == right.coverage(15, 14),
            "only the lip changes");
    const Picture full = draw_whole(scene, 32U, 32U);
    require(full.pixels == right.pixels, "relit damage matches full");
}

} // namespace

int main() {
    test_arc_closure();
    test_desktop_brushes();
    test_reusable_pen();
    test_edge_light();
    test_repeated_contours();
    test_retained_colours();
    test_coverage_against_reference();
    test_stroke_against_reference();
    test_partition_conserves_coverage();
    test_buffer_age_repair_equals_full_repaint();
    test_candle_marks_against_reference();
    test_radar_polygon_against_reference();
    test_sankey_conserves_flow();
    std::cout << "graphics engine tests passed\n";
    return 0;
}
