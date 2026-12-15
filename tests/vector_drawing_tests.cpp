// VectorDrawing (resources/vector_drawing): SVG files read through stx_svg
// and emitted three ways. The raster emitter (rasterize, bake) on fills,
// strokes, dashes, opacity, isolated groups, clips, gradients and the
// viewBox fit; slots (currentColor and var()) filled by VectorColours; the
// coverage emitter (role_coverage); the painter emitter (paint) by the
// operations it sends; the facts (intrinsic size, slots, skipped content);
// and refusals. Masks hunt their class: luminance and alpha, a region, a
// group's mask, in the raster and as the painter's group vector masks; an
// item under overlapping clip shapes as a group's coverage mask; a mask the
// drawing cannot hold counted as a filter.
#include "gui_forms/types/part_raster/part_raster.hpp"
#include "gui_forms/resources/vector_drawing/vector_drawing.hpp"
#include "gui_forms/surface_material/paint_group_effect/paint_group_effect.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "support/svg_item_corpus.hpp"

#if defined(GUI_FORMS_TESTS_STX_SVG)
#include "stx_svg/pack.hpp"
#include "stx_svg/reader.hpp"
#endif

#include <algorithm>
#include <array>
#include <cstddef>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::shared_ptr<const VectorDrawing> read_svg(std::string_view text) {
    const VectorReadResult read = VectorDrawing::read(std::as_bytes(std::span<const char>(text.data(), text.size())));
    if (read.drawing == nullptr) std::cerr << "  read refused: " << read.error << '\n';
    require(read.drawing != nullptr, "the SVG reads");
    return read.drawing;
}

// An 8 x 8 raster of `drawing` under `colours`.
struct Raster final {
    std::uint32_t width{8U};
    std::uint32_t height{8U};
    std::vector<std::byte> pixels{};

    // Pixel (x, y) as blue, green, red, alpha.
    [[nodiscard]] std::array<std::uint8_t, 4> at(std::uint32_t x, std::uint32_t y) const {
        const std::size_t offset = (static_cast<std::size_t>(y) * width + x) * 4U;
        const std::array<std::uint8_t, 4> result{
            std::to_integer<std::uint8_t>(pixels[offset]), std::to_integer<std::uint8_t>(pixels[offset + 1U]),
            std::to_integer<std::uint8_t>(pixels[offset + 2U]), std::to_integer<std::uint8_t>(pixels[offset + 3U])};
        return result;
    }
    [[nodiscard]] std::uint8_t alpha(std::uint32_t x, std::uint32_t y) const { return at(x, y)[3]; }
};

Raster raster_of(const VectorDrawing& drawing, const VectorColours& colours = VectorColours{}) {
    Raster raster{};
    raster.pixels.assign(static_cast<std::size_t>(raster.width) * raster.height * 4U, std::byte{0x5A});
    require(drawing.rasterize(raster.width, raster.height, colours, raster.pixels), "the drawing rasterizes");
    return raster;
}

constexpr std::array<std::uint8_t, 4> clear{0U, 0U, 0U, 0U};
constexpr std::array<std::uint8_t, 4> opaque_red{0U, 0U, 255U, 255U};

void fills_and_the_view_box() {
    const std::shared_ptr<const VectorDrawing> square = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<rect x=\"2\" y=\"2\" width=\"4\" height=\"4\" fill=\"#ff0000\"/></svg>");
    require((*square).intrinsic_size() == Size{8.0, 8.0} && (*square).draw_count() == 1U,
            "the square is 8 by 8 with one draw");
    const Raster raster = raster_of(*square);
    require(raster.at(3U, 3U) == opaque_red && raster.at(2U, 2U) == opaque_red && raster.at(5U, 5U) == opaque_red,
            "inside the rect is red to its pixel edges");
    require(raster.at(0U, 0U) == clear && raster.at(1U, 3U) == clear && raster.at(6U, 3U) == clear,
            "outside the rect is cleared, whatever the storage held");

    // A 4-unit viewBox stretched over 8 pixels: the 2-unit rect covers 4.
    const std::shared_ptr<const VectorDrawing> fitted = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 4 4\">"
        "<rect width=\"2\" height=\"2\" fill=\"red\"/></svg>");
    const Raster fit = raster_of(*fitted);
    require(fit.at(3U, 3U) == opaque_red && fit.at(4U, 4U) == clear, "the viewBox fits the drawing to the size");

    // Even-odd: a ring's hole is clear; nonzero fills it.
    const std::string_view ring_even =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<path fill-rule=\"evenodd\" d=\"M0 0H8V8H0Z M2 2H6V6H2Z\"/></svg>";
    const std::string_view ring_nonzero =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<path d=\"M0 0H8V8H0Z M2 2H6V6H2Z\"/></svg>";
    require(raster_of(*read_svg(ring_even)).alpha(4U, 4U) == 0U, "an even-odd hole is clear");
    require(raster_of(*read_svg(ring_nonzero)).alpha(4U, 4U) == 255U, "nonzero fills the same-direction hole");
}

void opacity_and_isolated_groups() {
    const std::shared_ptr<const VectorDrawing> half = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<rect width=\"8\" height=\"8\" fill=\"#ffffff\" fill-opacity=\"0.5\"/></svg>");
    const std::array<std::uint8_t, 4> half_white{128U, 128U, 128U, 128U};
    require(raster_of(*half).at(4U, 4U) == half_white, "fill-opacity 0.5 is half alpha, premultiplied");

    // Two opaque overlapping rects in a group at 0.5: the overlap is the
    // group's alpha, not the two draws' (the group is one layer).
    const std::shared_ptr<const VectorDrawing> group = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<g opacity=\"0.5\"><rect width=\"6\" height=\"8\" fill=\"#000\"/>"
        "<rect x=\"2\" width=\"6\" height=\"8\" fill=\"#000\"/></g></svg>");
    const Raster grouped = raster_of(*group);
    require(grouped.alpha(4U, 4U) == 128U && grouped.alpha(0U, 4U) == 128U && grouped.alpha(7U, 4U) == 128U,
            "an opacity group composites once at its opacity");
}

void clips() {
    const std::shared_ptr<const VectorDrawing> clipped = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<defs><clipPath id=\"c\"><rect width=\"4\" height=\"4\"/></clipPath></defs>"
        "<rect width=\"8\" height=\"8\" fill=\"red\" clip-path=\"url(#c)\"/></svg>");
    const Raster raster = raster_of(*clipped);
    require(raster.at(2U, 2U) == opaque_red && raster.at(6U, 6U) == clear && raster.at(5U, 1U) == clear,
            "a clip keeps only what its shape covers");

    // A clip of two shapes is their union.
    const std::shared_ptr<const VectorDrawing> union_clip = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<clipPath id=\"u\"><rect width=\"2\" height=\"8\"/><rect x=\"6\" width=\"2\" height=\"8\"/></clipPath>"
        "<rect width=\"8\" height=\"8\" fill=\"red\" clip-path=\"url(#u)\"/></svg>");
    const Raster joined = raster_of(*union_clip);
    require(joined.alpha(1U, 4U) == 255U && joined.alpha(7U, 4U) == 255U && joined.alpha(4U, 4U) == 0U,
            "a clip's shapes are united");
}

void strokes_and_dashes() {
    const std::shared_ptr<const VectorDrawing> line = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<line x1=\"0\" y1=\"4\" x2=\"8\" y2=\"4\" stroke=\"#000\" stroke-width=\"2\"/></svg>");
    const Raster solid = raster_of(*line);
    require(solid.alpha(4U, 3U) == 255U && solid.alpha(4U, 4U) == 255U && solid.alpha(4U, 2U) == 0U &&
                solid.alpha(4U, 5U) == 0U,
            "a 2-pixel stroke covers the two rows it straddles");
    require(solid.alpha(0U, 3U) == 255U, "a butt cap ends at the end point");

    const std::shared_ptr<const VectorDrawing> dashed = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<line x1=\"0\" y1=\"4\" x2=\"8\" y2=\"4\" stroke=\"#000\" stroke-width=\"2\" "
        "stroke-dasharray=\"2 2\"/></svg>");
    const Raster dashes = raster_of(*dashed);
    require(dashes.alpha(0U, 3U) == 255U && dashes.alpha(1U, 3U) == 255U && dashes.alpha(2U, 3U) == 0U &&
                dashes.alpha(3U, 3U) == 0U && dashes.alpha(4U, 3U) == 255U,
            "dashes 2 on, 2 off");
}

// The stroke shape as a class (SVG 1.1 section 11.4): every join and cap
// draws its own shape, a miter falls back to a bevel past its limit, a dash
// running through a closed contour's start is joined there, and a
// non-scaling stroke keeps its width under a scaling map.
std::shared_ptr<const VectorDrawing> corner(std::string_view join_attributes) {
    std::string text = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
                       "<path d=\"M1 6 L4 2 L7 6\" fill=\"none\" stroke=\"#000\" stroke-width=\"1\" ";
    text += join_attributes;
    text += "/></svg>";
    return read_svg(text);
}

std::shared_ptr<const VectorDrawing> capped(std::string_view cap) {
    std::string text = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
                       "<line x1=\"2\" y1=\"4\" x2=\"6\" y2=\"4\" stroke=\"#000\" stroke-width=\"2\" "
                       "stroke-linecap=\"";
    text += cap;
    text += "\"/></svg>";
    return read_svg(text);
}

void stroke_joins_and_caps() {
    // The corner at (4, 2): a miter's tip reaches y = 1.17 (1 / sin(theta / 2)
    // = 1.67 widths), a round join's arc y = 1.5, a bevel's edge y = 1.7.
    const std::uint8_t miter = raster_of(*corner("stroke-linejoin=\"miter\"")).alpha(4U, 1U);
    const std::uint8_t round = raster_of(*corner("stroke-linejoin=\"round\"")).alpha(4U, 1U);
    const std::uint8_t bevel = raster_of(*corner("stroke-linejoin=\"bevel\"")).alpha(4U, 1U);
    const std::uint8_t limited =
        raster_of(*corner("stroke-linejoin=\"miter\" stroke-miterlimit=\"1.5\"")).alpha(4U, 1U);
    require(miter > round && round > bevel, "a miter reaches past a round join, a round join past a bevel");
    require(limited == bevel, "a miter longer than its limit is bevelled");

    require(raster_of(*capped("butt")).alpha(1U, 3U) == 0U, "a butt cap ends at the end point");
    require(raster_of(*capped("square")).alpha(1U, 3U) == 255U, "a square cap reaches half the width out");
    const std::uint8_t disc = raster_of(*capped("round")).alpha(1U, 3U);
    require(disc > 150U && disc < 235U, "a round cap covers a quarter disc of the corner pixel");

    // Dashes 4 on, 4 off from 2 along a 16-unit square: the last dash runs
    // into the first through the start, so the corner there is joined
    // (mitred), not two butt ends.
    const std::shared_ptr<const VectorDrawing> square = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<path d=\"M2 2 H6 V6 H2 Z\" fill=\"none\" stroke=\"#000\" stroke-width=\"2\" "
        "stroke-dasharray=\"4 4\" stroke-dashoffset=\"2\"/></svg>");
    require(raster_of(*square).alpha(1U, 1U) == 255U, "a dash through a closed start joins there");

    // Scaled by 2: a scaling stroke of width 1 covers two rows, a
    // non-scaling one keeps one unit, half of each row it straddles.
    const std::shared_ptr<const VectorDrawing> scaling = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\"><g transform=\"scale(2)\">"
        "<line x1=\"0\" y1=\"2\" x2=\"4\" y2=\"2\" stroke=\"#000\" stroke-width=\"1\"/></g></svg>");
    const std::shared_ptr<const VectorDrawing> fixed = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\"><g transform=\"scale(2)\">"
        "<line x1=\"0\" y1=\"2\" x2=\"4\" y2=\"2\" stroke=\"#000\" stroke-width=\"1\" "
        "vector-effect=\"non-scaling-stroke\"/></g></svg>");
    require(raster_of(*scaling).alpha(4U, 3U) == 255U, "a scaling stroke scales");
    const std::uint8_t half = raster_of(*fixed).alpha(4U, 3U);
    require(half > 100U && half < 156U, "a non-scaling stroke keeps its width");
}

void gradients() {
    const std::shared_ptr<const VectorDrawing> ramp = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<linearGradient id=\"g\" gradientUnits=\"userSpaceOnUse\" x1=\"0\" y1=\"0\" x2=\"8\" y2=\"0\"><stop offset=\"0\" stop-color=\"#000\"/>"
        "<stop offset=\"1\" stop-color=\"#fff\"/></linearGradient>"
        "<rect width=\"8\" height=\"8\" fill=\"url(#g)\"/></svg>");
    const Raster raster = raster_of(*ramp);
    std::uint8_t previous = 0U;
    for (std::uint32_t x = 0U; x < 8U; ++x) {
        const std::array<std::uint8_t, 4> pixel = raster.at(x, 4U);
        require(pixel[3] == 255U && pixel[0] == pixel[1] && pixel[1] == pixel[2], "the ramp is opaque grey");
        require(x == 0U || pixel[2] > previous, "the ramp rises left to right");
        previous = pixel[2];
    }
    // At pixel 3's centre t = 3.5 / 8: 111.6 of 255.
    const std::uint8_t middle = raster.at(3U, 4U)[2];
    require(middle >= 109U && middle <= 114U, "the ramp is sampled at the pixel's centre");

    // A slot among the stops: the ramp is made with the colour filled in.
    const std::shared_ptr<const VectorDrawing> slotted = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<linearGradient id=\"g\" gradientUnits=\"userSpaceOnUse\" x1=\"0\" y1=\"0\" x2=\"8\" y2=\"0\"><stop offset=\"0\" stop-color=\"currentColor\"/>"
        "<stop offset=\"1\" stop-color=\"currentColor\"/></linearGradient>"
        "<rect width=\"8\" height=\"8\" fill=\"url(#g)\"/></svg>");
    VectorColours green{};
    green.current_color = Color{0U, 200U, 0U, 255U};
    const std::array<std::uint8_t, 4> filled = raster_of(*slotted, green).at(4U, 4U);
    require(filled[1] == 200U && filled[0] == 0U && filled[2] == 0U && filled[3] == 255U,
            "a currentColor stop takes the colour given");
}

void slots() {
    const std::shared_ptr<const VectorDrawing> current = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<path d=\"M0 0H8V8H0Z\" fill=\"currentColor\"/></svg>");
    const std::vector<std::string> names = (*current).slot_names();
    require(names.size() == 1U && names[0] == "currentColor", "currentColor is the drawing's one slot");
    VectorColours green{};
    green.current_color = Color{0U, 128U, 0U, 255U};
    const std::array<std::uint8_t, 4> painted = raster_of(*current, green).at(4U, 4U);
    require(painted == (std::array<std::uint8_t, 4>{0U, 128U, 0U, 255U}), "currentColor takes current_color");

    const std::shared_ptr<const VectorDrawing> variable = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<path d=\"M0 0H8V8H0Z\" fill=\"var(--accent, #0000ff)\"/></svg>");
    require((*variable).slot_names() == std::vector<std::string>{"accent"}, "var(--accent) is a slot named accent");
    const std::array<std::uint8_t, 4> fallback = raster_of(*variable).at(4U, 4U);
    require(fallback == (std::array<std::uint8_t, 4>{255U, 0U, 0U, 255U}), "an unfilled slot takes its fallback");
    VectorColours accent{};
    accent.slots.push_back(VectorSlotColour{"accent", Color{255U, 0U, 0U, 255U}});
    require(raster_of(*variable, accent).at(4U, 4U) == opaque_red, "a named slot takes its colour");
}

void role_coverage_splits_roles_from_fixed_paint() {
    const std::shared_ptr<const VectorDrawing> icon = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<rect width=\"4\" height=\"8\" fill=\"currentColor\"/>"
        "<rect x=\"4\" width=\"4\" height=\"8\" fill=\"#ff0000\"/></svg>");
    std::vector<std::byte> fixed;
    const std::vector<VectorRoleCoverage> roles = (*icon).role_coverage(8U, 8U, fixed);
    require(roles.size() == 1U && roles[0].role == "currentColor" && roles[0].coverage.size() == 64U,
            "one role, 8 by 8");
    require(roles[0].coverage[4U * 8U + 1U] == 255U && roles[0].coverage[4U * 8U + 6U] == 0U,
            "the role's mask covers only what it paints");
    require(fixed.size() == 256U, "the fixed paint is baked");
    const std::size_t red_at = (4U * 8U + 6U) * 4U;
    require(std::to_integer<std::uint8_t>(fixed[red_at + 2U]) == 255U &&
                std::to_integer<std::uint8_t>(fixed[red_at + 3U]) == 255U &&
                std::to_integer<std::uint8_t>(fixed[(4U * 8U + 1U) * 4U + 3U]) == 0U,
            "the fixed layer holds the red rect alone");

    const std::shared_ptr<const VectorDrawing> all_roles = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<rect width=\"8\" height=\"8\" fill=\"currentColor\"/></svg>");
    std::vector<std::byte> none;
    static_cast<void>((*all_roles).role_coverage(8U, 8U, none));
    require(none.empty(), "with every paint a role, the fixed layer is left empty");
}

// A painter counting what the painter emitter sends.
class CountingPainter final : public Painter {
public:
    void save() override { ++saves; }
    void restore() override { ++restores; }
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    void fill_rect(Rect, Color) override {}
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    void draw_image(ImageId, Rect, double) override {}
    void draw_part_raster(const std::shared_ptr<const PartRaster>&, Point, double) override {}
    void draw_part_raster_scaled(const std::shared_ptr<const PartRaster>& raster, Rect destination, double) override {
        ++scaled_rasters;
        last_raster = raster;
        last_raster_destination = destination;
    }
    PaintGroupSupport group_support() const override { return support; }
    void fill_path(PaintPathView path, Color colour, PolygonFillRule) override {
        ++fills;
        last_fill = colour;
        if (!path.points.empty()) first_point = path.points[0];
    }
    void stroke_path(PaintPathView, const StrokeStyle& style) override {
        ++strokes;
        stroke_width = style.width;
    }
    void clip_path(PaintPathView, PolygonFillRule) override { ++clips; }
    void begin_group(const PaintGroup& group) override {
        ++groups;
        group_opacity = group.opacity;
        if (group.effect && (*group.effect).vector_mask) {
            ++masked_groups;
            last_mask = (*group.effect).vector_mask;
        }
    }
    void end_group() override { ++ended; }
    void begin_transform(const PaintTransformGroup& group) override {
        ++transforms;
        transform = group.transform;
    }
    void end_transform() override { ++transforms_ended; }
    void fill_shared_path(const SharedPaintPath& path, Color colour, PolygonFillRule rule) override {
        ++shared_fills;
        shared_owner = path.owner;
        shared_verbs = path.path.verbs.data();
        fill_path(path.path, colour, rule);
    }
    void stroke_shared_path(const SharedPaintPath& path, const StrokeStyle& style) override {
        ++shared_strokes;
        stroke_path(path.path, style);
    }
    void fill_prepared_gradient(const PreparedGradientFill& fill) override {
        ++prepared_gradients;
        ramp_valid = valid_prepared_gradient_ramp(fill.ramp);
        gradient_kind = fill.kind;
        focus_radius = fill.focus_radius;
    }

    std::size_t shared_fills{};
    std::size_t shared_strokes{};
    std::size_t prepared_gradients{};
    std::shared_ptr<const void> shared_owner{};
    const PaintPathVerb* shared_verbs{};
    bool ramp_valid{};
    PreparedGradientKind gradient_kind{PreparedGradientKind::linear};
    double focus_radius{-1.0};
    std::size_t saves{};
    std::size_t restores{};
    std::size_t fills{};
    std::size_t strokes{};
    std::size_t clips{};
    std::size_t groups{};
    std::size_t ended{};
    std::size_t transforms{};
    std::size_t transforms_ended{};
    PaintTransform transform{};
    Color last_fill{};
    Point first_point{};
    double stroke_width{};
    double group_opacity{};
    std::size_t masked_groups{};
    std::shared_ptr<const PaintGroupMask> last_mask{};
    PaintGroupSupport support{};
    std::size_t scaled_rasters{};
    std::shared_ptr<const PartRaster> last_raster{};
    Rect last_raster_destination{};
};

// Pixel (x, y) of `raster` as blue, green, red, alpha.
std::array<std::uint8_t, 4> raster_pixel(const PartRaster& raster, std::uint32_t x, std::uint32_t y) {
    const std::span<const std::uint8_t> pixels = gui_forms::unchecked_view(raster.pixels());
    const std::size_t offset = static_cast<std::size_t>(y) * raster.row_bytes() + static_cast<std::size_t>(x) * 4U;
    const std::array<std::uint8_t, 4> result{pixels[offset], pixels[offset + 1U], pixels[offset + 2U],
                                             pixels[offset + 3U]};
    return result;
}

void the_painter_emitter() {
    const std::shared_ptr<const VectorDrawing> drawing = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 8 8\">"
        "<rect x=\"2\" y=\"2\" width=\"4\" height=\"4\" fill=\"#ff0000\"/>"
        "<line x1=\"0\" y1=\"4\" x2=\"8\" y2=\"4\" stroke=\"#000\" stroke-width=\"1\"/>"
        "<g opacity=\"0.5\"><rect width=\"1\" height=\"1\"/><rect x=\"1\" width=\"1\" height=\"1\"/></g></svg>");
    CountingPainter painter{};
    (*drawing).paint(painter, Rect{10.0, 20.0, 16.0, 16.0}, VectorColours{});
    require(painter.fills == 3U && painter.strokes == 1U, "three fills and one stroke");
    require(painter.groups == 1U && painter.ended == 1U && painter.group_opacity == 0.5,
            "the opacity group is one painter group at its opacity");
    require(painter.saves == painter.restores, "saves and restores pair");
    require(painter.transforms == 1U && painter.transforms_ended == 1U && painter.transform.xx == 2.0 &&
                painter.transform.yy == 2.0 && painter.transform.dx == 10.0 && painter.transform.dy == 20.0,
            "the viewBox fit is one transform group: scale 2, placed at the destination");
    require(painter.stroke_width == 1.0, "the stroke's width is in the drawing's units, under the transform");
}

// The painter emitter's output as a class: geometry goes out as the
// drawing's own shared path, the same storage at every play (no copy per
// draw); gradients go out with the drawing's prepared ramp, a gradient
// stroke as its outline clipped and filled (never a flat colour), a radial
// gradient under a skew inside a transform group of its map; a clip of
// shapes that do not meet draws the item once per shape.
void the_painter_emitter_shares_and_prepares() {
    const std::shared_ptr<const VectorDrawing> shape = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 8 8\">"
        "<rect x=\"2\" y=\"2\" width=\"4\" height=\"4\" fill=\"#ff0000\"/></svg>");
    CountingPainter first{};
    CountingPainter second{};
    (*shape).paint(first, Rect{0.0, 0.0, 8.0, 8.0}, VectorColours{});
    (*shape).paint(second, Rect{0.0, 0.0, 16.0, 16.0}, VectorColours{});
    require(first.shared_fills == 1U && first.shared_owner != nullptr, "a fill goes out as a shared path");
    require(first.shared_verbs == second.shared_verbs, "every play shares the drawing's one path");

    const std::shared_ptr<const VectorDrawing> shaded = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 8 8\"><defs>"
        "<linearGradient id=\"g\" gradientUnits=\"userSpaceOnUse\" x1=\"0\" y1=\"0\" x2=\"8\" y2=\"0\"><stop offset=\"0\" stop-color=\"#f00\"/><stop offset=\"1\" "
        "stop-color=\"#00f\"/></linearGradient>"
        "<radialGradient id=\"r\" gradientTransform=\"skewX(30)\"><stop offset=\"0\" stop-color=\"#fff\"/>"
        "<stop offset=\"1\" stop-color=\"#000\"/></radialGradient></defs>"
        "<line x1=\"0\" y1=\"4\" x2=\"8\" y2=\"4\" stroke=\"url(#g)\" stroke-width=\"2\"/>"
        "<rect width=\"8\" height=\"8\" fill=\"url(#r)\"/></svg>");
    CountingPainter painter{};
    (*shaded).paint(painter, Rect{0.0, 0.0, 8.0, 8.0}, VectorColours{});
    require(painter.strokes == 0U && painter.prepared_gradients == 2U && painter.ramp_valid,
            "a gradient stroke is its outline filled with the prepared ramp, not a flat stroke");
    require(painter.clips == 2U, "each gradient is clipped to its shape");
    require(painter.gradient_kind == PreparedGradientKind::radial && painter.transforms >= 2U,
            "a skewed radial gradient is drawn in its own space inside a transform group");

    const std::shared_ptr<const VectorDrawing> split = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 8 8\"><defs><clipPath id=\"c\">"
        "<rect width=\"2\" height=\"2\"/><path d=\"M4 4 H8 V8 H4 Z M5 5 H7 V7 H5 Z\" clip-rule=\"evenodd\"/>"
        "</clipPath></defs><rect width=\"8\" height=\"8\" fill=\"#0f0\" clip-path=\"url(#c)\"/></svg>");
    CountingPainter clipped{};
    (*split).paint(clipped, Rect{0.0, 0.0, 8.0, 8.0}, VectorColours{});
    require(clipped.fills == 2U && clipped.clips == 2U, "shapes that do not meet clip one at a time");

    // SVG 2's fr goes out as the focal radius, a fraction of r, even with
    // the focus at the centre; one too large for the end circle is held
    // just inside it.
    const std::shared_ptr<const VectorDrawing> focal = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 8 8\"><defs>"
        "<radialGradient id=\"f\" fr=\"0.25\"><stop offset=\"0\" stop-color=\"#fff\"/>"
        "<stop offset=\"1\" stop-color=\"#000\"/></radialGradient>"
        "<radialGradient id=\"w\" fx=\"0.75\" fr=\"0.5\"><stop offset=\"0\" stop-color=\"#fff\"/>"
        "<stop offset=\"1\" stop-color=\"#000\"/></radialGradient></defs>"
        "<rect width=\"8\" height=\"8\" fill=\"url(#f)\"/></svg>");
    CountingPainter circled{};
    (*focal).paint(circled, Rect{0.0, 0.0, 8.0, 8.0}, VectorColours{});
    require(circled.gradient_kind == PreparedGradientKind::focal && circled.focus_radius > 0.49 &&
                circled.focus_radius < 0.51,
            "fr is the focal radius as a fraction of r");
    const std::shared_ptr<const VectorDrawing> wide = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 8 8\"><defs>"
        "<radialGradient id=\"w\" fx=\"0.75\" fr=\"0.5\"><stop offset=\"0\" stop-color=\"#fff\"/>"
        "<stop offset=\"1\" stop-color=\"#000\"/></radialGradient></defs>"
        "<rect width=\"8\" height=\"8\" fill=\"url(#w)\"/></svg>");
    CountingPainter held{};
    (*wide).paint(held, Rect{0.0, 0.0, 8.0, 8.0}, VectorColours{});
    require(held.gradient_kind == PreparedGradientKind::focal && held.focus_radius >= 0.0 &&
                held.focus_radius < 0.5 + 1e-9,
            "a focal circle reaching past the end circle is held inside it");
}

void masks() {
    // Luminance (the default): white content shows, none hides.
    const std::shared_ptr<const VectorDrawing> half = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<mask id=\"k\"><rect width=\"4\" height=\"8\" fill=\"#fff\"/></mask>"
        "<rect width=\"8\" height=\"8\" fill=\"red\" mask=\"url(#k)\"/></svg>");
    const Raster shown = raster_of(*half);
    require(shown.at(2U, 4U) == opaque_red && shown.at(6U, 4U) == clear, "a luminance mask shows where its content is white");
    require(!(*half).has_filters() && (*half).skipped_summary().find("mask") == std::string::npos,
            "a held mask is drawn, not skipped");

    // Half-transparent black: luminance reads 0, alpha reads a half.
    const std::shared_ptr<const VectorDrawing> dark = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<mask id=\"k\"><rect width=\"8\" height=\"8\" fill=\"#000\" fill-opacity=\"0.5\"/></mask>"
        "<rect width=\"8\" height=\"8\" fill=\"red\" mask=\"url(#k)\"/></svg>");
    require(raster_of(*dark).alpha(4U, 4U) == 0U, "a luminance mask hides under black");
    const std::shared_ptr<const VectorDrawing> by_alpha = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<mask id=\"k\" mask-type=\"alpha\"><rect width=\"8\" height=\"8\" fill=\"#000\" "
        "fill-opacity=\"0.5\"/></mask>"
        "<rect width=\"8\" height=\"8\" fill=\"red\" mask=\"url(#k)\"/></svg>");
    const std::uint8_t halved = raster_of(*by_alpha).alpha(4U, 4U);
    require(halved >= 127U && halved <= 129U, "an alpha mask reads its content's alpha");

    // The region: user-space units, the left quarter only.
    const std::shared_ptr<const VectorDrawing> regioned = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<mask id=\"k\" maskUnits=\"userSpaceOnUse\" x=\"0\" y=\"0\" width=\"2\" height=\"8\">"
        "<rect width=\"8\" height=\"8\" fill=\"#fff\"/></mask>"
        "<rect width=\"8\" height=\"8\" fill=\"red\" mask=\"url(#k)\"/></svg>");
    const Raster region = raster_of(*regioned);
    require(region.at(1U, 4U) == opaque_red && region.alpha(4U, 4U) == 0U, "outside the mask region nothing shows");

    // A group's mask weighs the group's one layer.
    const std::shared_ptr<const VectorDrawing> grouped = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<mask id=\"k\"><rect y=\"4\" width=\"8\" height=\"4\" fill=\"#fff\"/></mask>"
        "<g mask=\"url(#k)\"><rect width=\"4\" height=\"8\" fill=\"red\"/>"
        "<rect x=\"4\" width=\"4\" height=\"8\" fill=\"red\"/></g></svg>");
    const Raster group = raster_of(*grouped);
    require(group.at(1U, 6U) == opaque_red && group.at(6U, 6U) == opaque_red && group.alpha(1U, 1U) == 0U &&
                group.alpha(6U, 1U) == 0U,
            "a group's mask weighs everything in the group");

    // Through a painter: the masked element is a group whose vector mask
    // carries the content, read by luminance, with its region.
    CountingPainter painted{};
    painted.support = PaintGroupSupport{true, 1.0};
    (*half).paint(painted, Rect{0.0, 0.0, 8.0, 8.0}, VectorColours{});
    require(painted.masked_groups == 1U && painted.last_mask && (*painted.last_mask).shapes.size() == 1U &&
                (*painted.last_mask).mode == PaintGroupMaskMode::luminance && (*painted.last_mask).has_region &&
                valid_paint_group_mask(*painted.last_mask),
            "a mask goes to the painter as a group's vector mask");
    CountingPainter painted_alpha{};
    painted_alpha.support = PaintGroupSupport{true, 1.0};
    (*by_alpha).paint(painted_alpha, Rect{0.0, 0.0, 8.0, 8.0}, VectorColours{});
    require(painted_alpha.last_mask && (*painted_alpha.last_mask).mode == PaintGroupMaskMode::alpha,
            "mask-type alpha goes to the painter as alpha");

    // Overlapping clip shapes: a group whose coverage mask holds the clip,
    // each shape under its own rule, and no path clip.
    const std::shared_ptr<const VectorDrawing> overlapping = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<clipPath id=\"o\"><rect width=\"6\" height=\"8\"/>"
        "<path clip-rule=\"evenodd\" d=\"M2 0H8V8H2Z M3 3H5V5H3Z\"/></clipPath>"
        "<rect width=\"8\" height=\"8\" fill=\"red\" clip-path=\"url(#o)\"/></svg>");
    CountingPainter clipped{};
    clipped.support = PaintGroupSupport{true, 1.0};
    (*overlapping).paint(clipped, Rect{0.0, 0.0, 8.0, 8.0}, VectorColours{});
    require(clipped.masked_groups == 1U && clipped.clips == 0U && clipped.last_mask &&
                (*clipped.last_mask).mode == PaintGroupMaskMode::coverage &&
                (*clipped.last_mask).clips.size() == 1U && (*clipped.last_mask).clips[0].shapes.size() == 2U &&
                (*clipped.last_mask).clips[0].shapes[1].rule == PolygonFillRule::even_odd,
            "overlapping clip shapes go to the painter as a coverage mask under their own rules");
    const Raster union_raster = raster_of(*overlapping);
    require(union_raster.at(4U, 4U) == opaque_red && union_raster.at(7U, 4U) == opaque_red,
            "the clip's union fills the even-odd hole the other shape covers");

    // A mask used inside its own content cannot be held: drawn unmasked,
    // counted, and refused by importers as a filter.
    const std::shared_ptr<const VectorDrawing> cyclic = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<mask id=\"m\"><rect width=\"8\" height=\"8\" fill=\"#fff\" mask=\"url(#m)\"/></mask>"
        "<rect width=\"8\" height=\"8\" fill=\"red\" mask=\"url(#m)\"/></svg>");
    require((*cyclic).has_filters() && (*cyclic).skipped_summary().find("mask") != std::string::npos,
            "a mask the drawing cannot hold counts as a filter");
}

// Never a wrong picture silently: where the painter would not draw a
// masked group as given, or the mask cannot say the drawing's, the raster
// emitter bakes the group and the painter gets a part raster, kept while
// unchanged; a painter that composites no rasters is counted.
void mask_fallbacks() {
    const std::shared_ptr<const VectorDrawing> half = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<mask id=\"k\"><rect width=\"4\" height=\"8\" fill=\"#fff\"/></mask>"
        "<rect width=\"8\" height=\"8\" fill=\"red\" mask=\"url(#k)\"/></svg>");
    CountingPainter flat{};
    flat.support = PaintGroupSupport{false, 1.0};
    const VectorPaintReport baked = (*half).paint(flat, Rect{0.0, 0.0, 8.0, 8.0}, VectorColours{});
    require(baked.raster_fallbacks == 1U && baked.unexpressed == 0U && flat.scaled_rasters == 1U &&
                flat.masked_groups == 0U && flat.last_raster,
            "a painter that would not isolate the mask gets the group baked");
    require(raster_pixel(*flat.last_raster, 2U, 4U) == opaque_red && raster_pixel(*flat.last_raster, 6U, 4U) == clear,
            "the baked group is the raster emitter's picture, masked");
    const std::shared_ptr<const PartRaster> first = flat.last_raster;
    static_cast<void>((*half).paint(flat, Rect{0.0, 0.0, 8.0, 8.0}, VectorColours{}));
    require(flat.last_raster == first, "an unchanged group keeps its baked raster");

    // A mask whose content is clipped cannot be said as shapes.
    const std::shared_ptr<const VectorDrawing> clipped_content = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<clipPath id=\"c\"><rect width=\"2\" height=\"8\"/></clipPath>"
        "<mask id=\"k\"><rect width=\"8\" height=\"8\" fill=\"#fff\" clip-path=\"url(#c)\"/></mask>"
        "<rect width=\"8\" height=\"8\" fill=\"red\" mask=\"url(#k)\"/></svg>");
    CountingPainter able{};
    able.support = PaintGroupSupport{true, 1.0};
    const VectorPaintReport unsaid = (*clipped_content).paint(able, Rect{0.0, 0.0, 8.0, 8.0}, VectorColours{});
    require(unsaid.raster_fallbacks == 1U && able.masked_groups == 0U && able.last_raster &&
                raster_pixel(*able.last_raster, 1U, 4U) == opaque_red &&
                raster_pixel(*able.last_raster, 4U, 4U) == clear,
            "a mask content's own clip goes to the raster emitter");

    // A painter that isolates gets the vector mask; one that composites no
    // rasters either gets it too, and the report says so.
    CountingPainter isolating{};
    isolating.support = PaintGroupSupport{true, 1.0};
    const VectorPaintReport said = (*half).paint(isolating, Rect{0.0, 0.0, 8.0, 8.0}, VectorColours{});
    require(said.raster_fallbacks == 0U && said.unexpressed == 0U && isolating.masked_groups == 1U,
            "a painter that isolates gets the group's vector mask");
    CountingPainter minimal{};
    const VectorPaintReport unbaked = (*half).paint(minimal, Rect{0.0, 0.0, 8.0, 8.0}, VectorColours{});
    require(unbaked.unexpressed == 1U && unbaked.raster_fallbacks == 0U, "a picture that may be wrong is counted");
}

void facts_and_refusals() {
    const std::string_view texty_svg =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<text x=\"0\" y=\"8\">hi</text><rect width=\"1\" height=\"1\"/></svg>";
    VectorReadOptions skipping{};
    skipping.text = VectorText::skipped;
    const std::shared_ptr<const VectorDrawing> texty =
        VectorDrawing::read(std::as_bytes(std::span<const char>(texty_svg.data(), texty_svg.size())), {}, skipping)
            .drawing;
    require(texty != nullptr, "the text file reads with its text skipped");
    require((*texty).has_text() && (*texty).skipped_content() && !(*texty).has_images() && !(*texty).has_filters(),
            "text is skipped and counted");
    require((*texty).skipped_summary().find("text") != std::string::npos, "the summary names text");
    require((*texty).draw_count() == 1U, "the rect is still drawn");

    const std::string_view html = "<html><body/></html>";
    const VectorReadResult refused = VectorDrawing::read(std::as_bytes(std::span<const char>(html.data(), html.size())));
    require(refused.drawing == nullptr && refused.error == "not_svg", "a file that is not SVG is refused as not_svg");
    const VectorReadResult empty = VectorDrawing::read(std::span<const std::byte>{});
    require(empty.drawing == nullptr && !empty.error.empty(), "empty input is refused with a reason");
    const std::string_view broken = "<svg xmlns=\"http://www.w3.org/2000/svg\"><rect";
    const VectorReadResult unclosed =
        VectorDrawing::read(std::as_bytes(std::span<const char>(broken.data(), broken.size())));
    require(unclosed.drawing == nullptr && unclosed.error.starts_with("xml"), "XML that does not read is refused");

    const std::shared_ptr<const VectorDrawing> square = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\"><rect width=\"8\" height=\"8\"/></svg>");
    std::vector<std::byte> small(16U);
    require(!(*square).rasterize(0U, 8U, VectorColours{}, small) && !(*square).rasterize(8U, 8U, VectorColours{}, small),
            "a zero side or short storage rasterizes nothing");
    require((*square).bake(DeviceExtent{0U, 4U}, DeviceScale{1.0}, VectorColours{}) == nullptr,
            "an empty extent bakes nothing");
}

void bake_gives_a_part_raster() {
    const std::shared_ptr<const VectorDrawing> square = read_svg(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<rect x=\"2\" y=\"2\" width=\"4\" height=\"4\" fill=\"#ff0000\"/></svg>");
    const std::shared_ptr<const PartRaster> baked =
        (*square).bake(DeviceExtent{16U, 16U}, DeviceScale{2.0}, VectorColours{});
    require(baked != nullptr && (*baked).extent() == DeviceExtent{16U, 16U} && (*baked).scale() == DeviceScale{2.0},
            "the bake is 16 pixels at scale 2");
    const BorrowedSpan<std::uint8_t> pixels = (*baked).pixels();
    const std::size_t centre = 8U * (*baked).row_bytes() + 8U * 4U;
    require(pixels[centre] == 0U && pixels[centre + 1U] == 0U && pixels[centre + 2U] == 255U &&
                pixels[centre + 3U] == 255U,
            "the baked centre is red, premultiplied BGRA");
    require(pixels[0] == 0U && pixels[3] == 0U, "the baked corner is clear");
}

void packs() {
    require(VectorPack::open(std::span<const std::byte>{}) == nullptr, "no bytes are no pack");
#if defined(GUI_FORMS_TESTS_STX_SVG)
    // A pack written as the build's pack tool writes one.
    const std::string_view first = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
                                   "<rect width=\"8\" height=\"8\" fill=\"red\"/></svg>";
    const std::string_view second = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"4\" height=\"6\">"
                                    "<rect width=\"4\" height=\"6\"/></svg>";
    const stx_svg::OwnedDrawing one = stx_svg::read_drawing(std::span<const char>(first.data(), first.size()));
    const stx_svg::OwnedDrawing two = stx_svg::read_drawing(std::span<const char>(second.data(), second.size()));
    require(one.succeeded() && two.succeeded(), "the pack's drawings read");
    const std::vector<stx_svg::PackInput> inputs{stx_svg::PackInput{"24/square", one.drawing().bytes()},
                                                 stx_svg::PackInput{"16/tall", two.drawing().bytes()}};
    std::vector<std::byte> bytes;
    require(stx_svg::write_pack(inputs, bytes), "the pack writes");
    const std::shared_ptr<const VectorPack> pack = VectorPack::open(bytes);
    require(pack != nullptr && (*pack).size() == 2U && (*pack).name(0U) == "16/tall" && (*pack).name(1U) == "24/square",
            "the pack opens with its names sorted");
    require((*pack).name(2U).empty(), "a name past the end is empty");
    const std::shared_ptr<const VectorDrawing> square = (*pack).drawing("24/square");
    require(square != nullptr && (*square).intrinsic_size() == Size{8.0, 8.0} &&
                raster_of(*square).at(4U, 4U) == opaque_red,
            "a packed drawing draws as the file does");
    require((*pack).drawing("24/missing") == nullptr, "a missing name has no drawing");
    std::vector<std::byte> broken = bytes;
    broken[0] = std::byte{0};
    require(VectorPack::open(broken) == nullptr && VectorPack::open(std::span<const std::byte>{}) == nullptr,
            "bytes that are not a pack are refused");
#endif
}

} // namespace

// The SVG item class (tests/support/svg_item_corpus.hpp): every item of
// the corpus read alone, by id and by element path, is drawn exactly as the
// same pixels of the whole file (selection keeps the transforms, styles,
// clips and opacity of the elements holding it), paints nothing outside its
// content_bounds, and reaches every edge of that box (the box is the item's
// own geometry, not a loose bound).
void items_match_their_document() {
    const std::string svg = gui_forms_tests::svg_item_corpus(gui_forms_tests::SvgItemCorpusEdit{});
    const std::span<const std::byte> bytes = std::as_bytes(std::span<const char>(svg.data(), svg.size()));
    VectorReadOptions options{};
    options.text = VectorText::skipped;
    const VectorReadResult whole = VectorDrawing::read(bytes, {}, options);
    require(whole.drawing != nullptr && !(*whole.drawing).skipped_content(), "the corpus reads whole");
    constexpr std::uint32_t width = 96U;
    constexpr std::uint32_t height = 48U;
    require((*whole.drawing).intrinsic_size() == Size{96.0, 48.0}, "the corpus is 96 by 48");
    std::vector<std::byte> document(static_cast<std::size_t>(width) * height * 4U);
    require((*whole.drawing).rasterize(width, height, VectorColours{}, document), "the corpus rasterizes");
    std::vector<std::byte> alone(document.size());
    for (const gui_forms_tests::SvgCorpusItem& item : gui_forms_tests::svg_corpus_items) {
        const VectorReadResult read = VectorDrawing::read(bytes, item.id, options);
        if (read.drawing == nullptr) std::cerr << "  item " << item.id << ": " << read.error << '\n';
        require(read.drawing != nullptr, "every corpus item reads alone");
        const VectorReadResult by_path = VectorDrawing::read(bytes, item.path, options);
        require(by_path.drawing != nullptr && (*by_path.drawing).same_picture(*read.drawing),
                "an element path selects the item its id selects");
        const Rect box = (*read.drawing).content_bounds();
        require(!box.empty() && box.x >= 0.0 && box.y >= 0.0 && box.right() <= 96.0 && box.bottom() <= 48.0 &&
                    box.x == std::floor(box.x) && box.width == std::floor(box.width),
                "an item's box is inside the picture, in whole units");
        require((*read.drawing).rasterize(width, height, VectorColours{}, alone), "the item rasterizes alone");
        const std::uint32_t left = static_cast<std::uint32_t>(box.x);
        const std::uint32_t top = static_cast<std::uint32_t>(box.y);
        const std::uint32_t right = static_cast<std::uint32_t>(box.right());
        const std::uint32_t bottom = static_cast<std::uint32_t>(box.bottom());
        bool outside_clear = true;
        bool matches = true;
        std::uint32_t reached_left = width;
        std::uint32_t reached_top = height;
        std::uint32_t reached_right = 0U;
        std::uint32_t reached_bottom = 0U;
        for (std::uint32_t y = 0U; y < height; ++y) {
            for (std::uint32_t x = 0U; x < width; ++x) {
                const std::size_t offset = (static_cast<std::size_t>(y) * width + x) * 4U;
                const bool inside = x >= left && x < right && y >= top && y < bottom;
                const bool covered = alone[offset + 3U] != std::byte{0};
                if (!inside) {
                    outside_clear = outside_clear && !covered;
                    continue;
                }
                for (std::size_t channel = 0U; channel < 4U; ++channel) {
                    const int mine = std::to_integer<int>(alone[offset + channel]);
                    const int theirs = std::to_integer<int>(document[offset + channel]);
                    matches = matches && std::abs(mine - theirs) <= 8;
                }
                if (covered) {
                    reached_left = std::min(reached_left, x);
                    reached_top = std::min(reached_top, y);
                    reached_right = std::max(reached_right, x + 1U);
                    reached_bottom = std::max(reached_bottom, y + 1U);
                }
            }
        }
        if (!outside_clear || !matches) std::cerr << "  item " << item.id << '\n';
        require(outside_clear, "an item paints nothing outside its content bounds");
        require(matches, "an item alone is the same pixels as in its document");
        if (item.tight) {
            const bool tight = reached_left <= left + 1U && reached_top <= top + 1U && reached_right + 1U >= right &&
                               reached_bottom + 1U >= bottom;
            if (!tight) std::cerr << "  item " << item.id << " box is loose\n";
            require(tight, "an item's box is its own geometry");
        }
    }
    // The plain rect, 8 by 6 units at (1, 1), doubled by the viewBox.
    const VectorReadResult plain = VectorDrawing::read(bytes, "plain", options);
    require(plain.drawing != nullptr && (*plain.drawing).content_bounds() == Rect{2.0, 2.0, 16.0, 12.0},
            "a rect's box is the rect");
    require(VectorDrawing::read(bytes, "absent", options).error == "missing_element" &&
                VectorDrawing::read(bytes, "/svg/g[9]", options).error == "missing_element",
            "an element the file lacks is missing_element");
}

int main() {
    try {
        fills_and_the_view_box();
        opacity_and_isolated_groups();
        clips();
        strokes_and_dashes();
        stroke_joins_and_caps();
        gradients();
        slots();
        role_coverage_splits_roles_from_fixed_paint();
        the_painter_emitter();
        the_painter_emitter_shares_and_prepares();
        masks();
        mask_fallbacks();
        facts_and_refusals();
        bake_gives_a_part_raster();
        packs();
        items_match_their_document();
    } catch (const std::exception& error) {
        std::cerr << "vector_drawing_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "vector_drawing_tests: passed\n";
    return EXIT_SUCCESS;
}
