// The keep policy and the keeper (drawing plan, sub-plan 11): costly
// shapes, gradients and shadows are generated once at the picture's write
// and yielded as coverage or pixels; rectangles and simple rounded
// rectangles never are.
// - Policy: one function of regeneration cost, redraw frequency and the
//   raster budget; every blurred shadow (a blur is a kept product) is kept
//   at its first write, a many-stop gradient or a complex path at its
//   second, an unblurred square shadow and a two-stop gradient never.
// - Keeper: a product is made once and reused; a whole-pixel move reuses
//   it, a subpixel move does not; the budget evicts the least recently
//   written; a product larger than the budget is drawn; no maker keeps
//   nothing; while the tools suspend keeping, nothing is kept or handed
//   out.
// - Order: eviction takes the least recently written, a reuse counting as
//   a write; at the entry bound the oldest goes, freed slots are reused
//   and every live entry is still found; a clear keeps nothing.
// - Writer: a kept write is a coverage or pixels item over the product's
//   device pixels, with the payload's colour.
// The maker here is a fake that fills its products and counts its calls;
// gui_forms_paint_keep_skia_tests checks the Skia maker's pixels.

#include "src/core/display/paint_list/direct_emission.hpp"
#include "src/core/display/paint_list/paint_keep_policy.hpp"
#include "src/core/display/paint_list/paint_keeper.hpp"
#include "src/core/display/paint_list/paint_list.hpp"
#include "src/core/display/paint_list/paint_list_writer.hpp"

#include "gui_forms/engine/part_raster/part_raster.hpp"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string_view>

namespace {
using namespace gui_forms;
using namespace gui_forms::detail;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_paint_keep_tests: " << message << '\n';
    std::exit(1);
}

class FakeScratch final : public PaintProductScratch {};

// Fills every product: coverage 255, gradient pixels opaque grey.
class FakeMaker final : public PaintProductMaker {
public:
    mutable int shapes = 0;
    mutable int shadows = 0;
    mutable int gradients = 0;

    [[nodiscard]] std::unique_ptr<PaintProductScratch> make_scratch() const override {
        std::unique_ptr<PaintProductScratch> made = std::make_unique<FakeScratch>();
        return made;
    }
    [[nodiscard]] bool shape_coverage(const ShapePayload&, const PaintMap&, const PaintDeviceBox&,
                                      PaintProductScratch&, CoverageMask& mask) const override {
        ++shapes;
        std::fill(mask.coverage.begin(), mask.coverage.end(), std::uint8_t{255U});
        return true;
    }
    [[nodiscard]] bool shadow_coverage(const ShadowPayload&, const PaintMap&, const PaintDeviceBox&,
                                       PaintProductScratch&, CoverageMask& mask) const override {
        ++shadows;
        std::fill(mask.coverage.begin(), mask.coverage.end(), std::uint8_t{255U});
        return true;
    }
    [[nodiscard]] bool gradient_pixels(const GradientPayload&, const PaintMap&, const PaintDeviceBox&,
                                       PaintProductScratch&, PartRaster& raster) const override {
        ++gradients;
        const PartRasterView view = raster.view();
        std::fill(view.pixels.begin(), view.pixels.end(), std::uint8_t{255U});
        return true;
    }
};

PaintPlacement at(double x, double y) {
    PaintPlacement placement{};
    placement.map = PaintMap::translation(x, y);
    return placement;
}

ShadowPayload rounded_shadow(double width) {
    ShadowPayload shadow{};
    shadow.rect = Rect{0.0, 0.0, width, 100.0};
    shadow.radii = PaintCornerRadii{8.0, 8.0, 8.0, 8.0};
    shadow.blur = 8.0;
    shadow.color = Color{0, 0, 0, 96};
    return shadow;
}

GradientPayload linear_gradient(std::size_t stops) {
    GradientPayload gradient{};
    gradient.geometry.outline = PaintOutline::rect;
    gradient.geometry.rect = Rect{0.0, 0.0, 100.0, 100.0};
    gradient.start = Point{0.0, 0.0};
    gradient.end = Point{100.0, 0.0};
    for (std::size_t index = 0U; index < stops; ++index) {
        const double offset = stops > 1U ? static_cast<double>(index) / static_cast<double>(stops - 1U) : 0.0;
        const std::uint8_t level = static_cast<std::uint8_t>(index * 20U);
        gradient.stops.push_back(GradientStop{offset, Color{level, 0, 0, 255}});
    }
    return gradient;
}

// A closed path of forty cubic curves in a 100 x 100 box.
ShapePayload complex_path() {
    ShapePayload shape{};
    shape.geometry.outline = PaintOutline::path;
    shape.geometry.verbs.push_back(PaintPathVerb::move_to);
    shape.geometry.points.push_back(Point{0.0, 50.0});
    for (int index = 0; index < 40; ++index) {
        const double x = 2.5 * static_cast<double>(index + 1);
        shape.geometry.verbs.push_back(PaintPathVerb::cubic_to);
        shape.geometry.points.push_back(Point{x - 2.0, 0.0});
        shape.geometry.points.push_back(Point{x - 1.0, 100.0});
        shape.geometry.points.push_back(Point{x, 50.0});
    }
    shape.geometry.verbs.push_back(PaintPathVerb::close);
    shape.color = Color{10, 20, 30, 255};
    return shape;
}

void test_policy() {
    PaintKeepInputs inputs{};
    inputs.kind = PaintItemKind::shape;
    inputs.simple_outline = true;
    inputs.device_pixels = 10000U;
    inputs.regeneration_units = 10000U * 1000U;
    inputs.product_bytes = 10000U;
    inputs.budget_left = 1U << 20U;
    require(decide_paint_keep(inputs) == PaintKeepDecision::draw, "a simple outline is never kept, whatever its cost");
    inputs.simple_outline = false;
    require(decide_paint_keep(inputs) == PaintKeepDecision::keep, "a costly outline is kept at once");
    inputs.axis_aligned = false;
    require(decide_paint_keep(inputs) == PaintKeepDecision::draw, "a rotated write is drawn");
    inputs.axis_aligned = true;
    inputs.product_bytes = inputs.budget_left + 1U;
    require(decide_paint_keep(inputs) == PaintKeepDecision::draw, "a product past the budget is drawn");
    inputs.product_bytes = maximum_kept_product_bytes + 1U;
    inputs.budget_left = maximum_kept_product_bytes * 4U;
    require(decide_paint_keep(inputs) == PaintKeepDecision::draw, "a product past the product bound is drawn");
    inputs.product_bytes = 10000U;
    inputs.regeneration_units = 10000U * 300U;
    require(decide_paint_keep(inputs) == PaintKeepDecision::draw, "a middling cost waits for a second write");
    inputs.times_written = 1U;
    require(decide_paint_keep(inputs) == PaintKeepDecision::keep, "and is kept at its second");
    inputs.regeneration_units = 10000U * 100U;
    require(decide_paint_keep(inputs) == PaintKeepDecision::draw, "a cheap item is never kept");
    inputs.times_written = 0U;
    inputs.kind = PaintItemKind::shadow;
    inputs.blurred = true;
    require(decide_paint_keep(inputs) == PaintKeepDecision::keep, "a blurred shadow is kept at once, however cheap");
    inputs.product_bytes = inputs.budget_left + 1U;
    require(decide_paint_keep(inputs) == PaintKeepDecision::draw, "but not past the budget");
    inputs.product_bytes = 10000U;
    inputs.blurred = false;
    require(decide_paint_keep(inputs) == PaintKeepDecision::draw, "an unblurred one is judged by its cost");
    inputs.kind = PaintItemKind::fill;
    inputs.regeneration_units = 10000U * 1000U;
    require(decide_paint_keep(inputs) == PaintKeepDecision::draw, "only shapes, gradients and shadows are kept");

    const std::uint64_t pixels = 10000U;
    require(gradient_regeneration_units(linear_gradient(2U), pixels, 100U) < pixels * 25U * keep_when_stable_ratio,
            "a two-stop linear gradient costs less than the stable threshold");
    require(gradient_regeneration_units(linear_gradient(10U), pixels, 100U) >= pixels * 25U * keep_when_stable_ratio,
            "a ten-stop gradient reaches it");
    ShadowPayload inset = rounded_shadow(100.0);
    inset.inset = true;
    require(shadow_regeneration_units(inset, pixels) >= pixels * 25U * keep_at_once_ratio,
            "an inset blurred shadow reaches the at-once threshold");
    ShapePayload rect{};
    rect.geometry.outline = PaintOutline::rect;
    require(simple_shape(rect), "a rectangle is simple");
    ShapePayload rounded{};
    rounded.geometry.outline = PaintOutline::rounded_rect;
    rounded.stroked = true;
    require(simple_shape(rounded), "a plain rounded stroke is simple");
    rounded.stroke.dash_count = 2U;
    rounded.stroke.dashes[0] = 2.0;
    rounded.stroke.dashes[1] = 2.0;
    require(!simple_shape(rounded), "a dashed stroke is not");
    require(!simple_shape(complex_path()), "a path is not");
}

void test_keep_at_once_and_reuse() {
    FakeMaker maker;
    PaintKeeper keeper(1U << 22U, &maker);
    const ShadowPayload shadow = rounded_shadow(100.0);
    const Rect bounds = shadow_item_bounds(shadow);
    const KeptPaintProduct first = keeper.keep_shadow(at(10.0, 20.0), bounds, shadow);
    require(first.form == KeptPaintProduct::Form::coverage && first.mask, "a rounded blurred shadow is kept at once");
    require(first.device_bounds == Rect{10.0 + bounds.x, 20.0 + bounds.y, bounds.width, bounds.height},
            "over its device pixels");
    require(keeper.holds_shadow(at(10.0, 20.0), bounds, shadow), "the keeper holds it");
    const KeptPaintProduct again = keeper.keep_shadow(at(10.0, 20.0), bounds, shadow);
    require(again.mask == first.mask && maker.shadows == 1, "a second write reuses it");
    const KeptPaintProduct moved = keeper.keep_shadow(at(30.0, 25.0), bounds, shadow);
    require(moved.mask == first.mask && maker.shadows == 1 && moved.device_bounds.x == first.device_bounds.x + 20.0,
            "a whole-pixel move reuses it, moved");
    const KeptPaintProduct phased = keeper.keep_shadow(at(10.5, 20.0), bounds, shadow);
    require(phased.kept() && phased.mask != first.mask && maker.shadows == 2, "a subpixel move makes another");
    require(keeper.counts().made == 2U && keeper.counts().reused == 2U, "made twice, reused twice");

    ShadowPayload inset = rounded_shadow(100.0);
    inset.inset = true;
    inset.radii = PaintCornerRadii{};
    require(keeper.keep_shadow(at(0.0, 0.0), shadow_item_bounds(inset), inset).kept(),
            "an inset blurred shadow is kept at once");
}

void test_keep_on_second_write() {
    FakeMaker maker;
    PaintKeeper keeper(1U << 22U, &maker);
    const GradientPayload many = linear_gradient(10U);
    const Rect box{0.0, 0.0, 100.0, 100.0};
    require(!keeper.keep_gradient(at(0.0, 0.0), box, many).kept(), "a many-stop gradient is drawn at its first write");
    const KeptPaintProduct second = keeper.keep_gradient(at(0.0, 0.0), box, many);
    require(second.form == KeptPaintProduct::Form::pixels && second.raster && maker.gradients == 1,
            "and kept as pixels at its second");
    require((*second.raster).opaque(), "its raster's opacity is recorded");

    const GradientPayload two = linear_gradient(2U);
    for (int write = 0; write < 4; ++write) {
        require(!keeper.keep_gradient(at(0.0, 0.0), box, two).kept(), "a two-stop gradient is never kept");
    }

    const ShapePayload path = complex_path();
    require(!keeper.keep_shape(at(0.0, 0.0), box, path).kept(), "a complex path is drawn at its first write");
    require(keeper.keep_shape(at(0.0, 0.0), box, path).form == KeptPaintProduct::Form::coverage,
            "and kept as coverage at its second");

    ShadowPayload square = rounded_shadow(100.0);
    square.radii = PaintCornerRadii{};
    const Rect square_bounds = shadow_item_bounds(square);
    require(keeper.keep_shadow(at(0.0, 0.0), square_bounds, square).kept(), "a square blurred shadow is kept at once");
    ShadowPayload sharp = square;
    sharp.blur = 0.0;
    sharp.rect.width = 99.0;
    const Rect sharp_bounds = shadow_item_bounds(sharp);
    require(!keeper.keep_shadow(at(0.0, 0.0), sharp_bounds, sharp).kept(), "an unblurred shadow is drawn");
    require(!keeper.keep_shadow(at(0.0, 0.0), sharp_bounds, sharp).kept(), "and is never kept");

    ShapePayload rect{};
    rect.geometry.outline = PaintOutline::rect;
    rect.geometry.rect = box;
    ShapePayload rounded{};
    rounded.geometry.outline = PaintOutline::rounded_rect;
    rounded.geometry.rect = box;
    rounded.geometry.radii = PaintCornerRadii{6.0, 6.0, 6.0, 6.0};
    for (int write = 0; write < 4; ++write) {
        require(!keeper.keep_shape(at(0.0, 0.0), box, rect).kept(), "a rectangle is never kept");
        require(!keeper.keep_shape(at(0.0, 0.0), box, rounded).kept(), "a simple rounded rectangle is never kept");
    }
    require(maker.shapes == 1, "the maker ran for the path alone");
}

void test_budget() {
    FakeMaker maker;
    const ShadowPayload first = rounded_shadow(100.0);
    const ShadowPayload second = rounded_shadow(101.0);
    const Rect first_bounds = shadow_item_bounds(first);
    const std::size_t one = static_cast<std::size_t>(first_bounds.width) * static_cast<std::size_t>(first_bounds.height);
    PaintKeeper keeper(one + one / 2U, &maker);
    require(keeper.keep_shadow(at(0.0, 0.0), first_bounds, first).kept(), "the first fits");
    require(keeper.keep_shadow(at(0.0, 0.0), shadow_item_bounds(second), second).kept(), "the second fits");
    require(keeper.counts().evicted == 1U && !keeper.holds_shadow(at(0.0, 0.0), first_bounds, first),
            "by evicting the least recently written");
    require(keeper.bytes() <= keeper.budget(), "within the budget");

    PaintKeeper small(one / 2U, &maker);
    require(!small.keep_shadow(at(0.0, 0.0), first_bounds, first).kept() && small.counts().drawn == 1U,
            "a product larger than the budget is drawn");
    keeper.set_budget(0U);
    require(keeper.bytes() == 0U, "a zero budget evicts everything");

    PaintKeeper none(1U << 22U, nullptr);
    require(!none.keep_shadow(at(0.0, 0.0), first_bounds, first).kept(), "no maker keeps nothing");
    require(kept_product_budget_for(Size{10.0, 10.0}, 1.0) >= minimum_kept_product_budget_bytes,
            "a window's budget is at least the minimum");
}

// The order the keeper evicts in (slots linked by last write, found by
// hash): a reuse makes an entry newest, the entry bound drops the oldest,
// freed slots are reused and every live entry is still found.
void test_order() {
    FakeMaker maker;
    const ShadowPayload a = rounded_shadow(100.0);
    const ShadowPayload b = rounded_shadow(101.0);
    const ShadowPayload c = rounded_shadow(102.0);
    const ShadowPayload d = rounded_shadow(103.0);
    const Rect bounds_a = shadow_item_bounds(a);
    const std::size_t one = static_cast<std::size_t>(bounds_a.width + 4.0) * static_cast<std::size_t>(bounds_a.height);
    PaintKeeper keeper(3U * one, &maker);
    require(keeper.keep_shadow(at(0.0, 0.0), bounds_a, a).kept(), "a is kept");
    require(keeper.keep_shadow(at(0.0, 0.0), shadow_item_bounds(b), b).kept(), "b is kept");
    require(keeper.keep_shadow(at(0.0, 0.0), shadow_item_bounds(c), c).kept(), "c is kept");
    require(keeper.keep_shadow(at(0.0, 0.0), bounds_a, a).kept() && maker.shadows == 3, "a is reused");
    require(keeper.keep_shadow(at(0.0, 0.0), shadow_item_bounds(d), d).kept(), "d is kept");
    require(keeper.counts().evicted == 1U, "by one eviction");
    require(!keeper.holds_shadow(at(0.0, 0.0), shadow_item_bounds(b), b), "of b, the least recently written");
    require(keeper.holds_shadow(at(0.0, 0.0), bounds_a, a) && keeper.holds_shadow(at(0.0, 0.0), shadow_item_bounds(c), c) &&
                keeper.holds_shadow(at(0.0, 0.0), shadow_item_bounds(d), d),
            "a, c and d stay");

    FakeMaker many_maker;
    PaintKeeper bounded(1U << 28U, &many_maker);
    const std::size_t limit = PaintKeeper::maximum_keep_entries;
    const std::size_t written = limit + limit / 2U;
    const ShadowPayload kept_long = rounded_shadow(20.0);
    require(bounded.keep_shadow(at(0.0, 0.0), shadow_item_bounds(kept_long), kept_long).kept(), "the first is kept");
    for (std::size_t index = 0U; index < written; ++index) {
        const ShadowPayload shadow = rounded_shadow(30.0 + 0.25 * static_cast<double>(index));
        require(bounded.keep_shadow(at(0.0, 0.0), shadow_item_bounds(shadow), shadow).kept(), "each is kept");
        require(bounded.keep_shadow(at(0.0, 0.0), shadow_item_bounds(kept_long), kept_long).kept(),
                "the first is reused between");
    }
    require(bounded.entries() == limit, "at most the entry bound");
    require(bounded.counts().evicted == written + 1U - limit, "the rest evicted");
    require(bounded.holds_shadow(at(0.0, 0.0), shadow_item_bounds(kept_long), kept_long),
            "the entry written throughout stays");
    for (std::size_t index = 0U; index < written; ++index) {
        const ShadowPayload shadow = rounded_shadow(30.0 + 0.25 * static_cast<double>(index));
        const bool held = bounded.holds_shadow(at(0.0, 0.0), shadow_item_bounds(shadow), shadow);
        require(held == (index + limit >= written + 1U), "the newest are held and the oldest gone");
    }
    bounded.clear();
    require(bounded.entries() == 0U && bounded.bytes() == 0U, "a clear keeps nothing");
    require(!bounded.holds_shadow(at(0.0, 0.0), shadow_item_bounds(kept_long), kept_long), "and finds nothing");
    require(bounded.keep_shadow(at(0.0, 0.0), shadow_item_bounds(kept_long), kept_long).kept() &&
                bounded.entries() == 1U,
            "and keeps again");
}

void test_writer() {
    FakeMaker maker;
    PaintKeeper keeper(1U << 22U, &maker);
    PaintList list;
    PaintListWriter writer(list, PaintPlane::control);
    writer.set_keeper(&keeper);
    const ShadowPayload shadow = rounded_shadow(100.0);
    const Rect bounds = shadow_item_bounds(shadow);
    require(writer.emit_shadow(at(4.0, 4.0), bounds, shadow), "a kept shadow is written");
    const GradientPayload many = linear_gradient(10U);
    const Rect box{0.0, 0.0, 100.0, 100.0};
    require(writer.emit_gradient(at(0.0, 0.0), box, many), "a gradient's first write");
    require(writer.emit_gradient(at(0.0, 0.0), box, many), "a gradient's second write");
    require(writer.finish(), "nothing open");
    require(list.size() == 3U, "three items");
    const PaintItem& coverage = list.item(0U);
    require(coverage.kind == PaintItemKind::coverage && coverage.box == Rect{4.0 + bounds.x, 4.0 + bounds.y,
                                                                              bounds.width, bounds.height},
            "a kept shadow is coverage over its device pixels");
    require(list.coverage(coverage).color == shadow.color && list.coverage(coverage).mask, "with the shadow's colour");
    require(list.item(1U).kind == PaintItemKind::gradient, "a gradient not yet kept stays a gradient");
    const PaintItem& pixels = list.item(2U);
    require(pixels.kind == PaintItemKind::pixels && list.pixels(pixels).part_raster, "a kept gradient is pixels");
    require(pixels.solid() && pixels.replaces(), "solid when its raster is opaque");
}

// The tools' switch (set_paint_keeping_suspended): while set, a keeper
// keeps and hands out nothing, and the writer writes each item as its own
// kind; cleared, keeping resumes and reuses what was kept before.
void test_suspended() {
    FakeMaker maker;
    PaintKeeper keeper(1U << 22U, &maker);
    const ShadowPayload shadow = rounded_shadow(100.0);
    const Rect bounds = shadow_item_bounds(shadow);
    require(keeper.keep_shadow(at(0.0, 0.0), bounds, shadow).kept(), "kept before the suspension");
    set_paint_keeping_suspended(true);
    require(paint_keeping_suspended(), "the switch reads back");
    require(!keeper.keep_shadow(at(0.0, 0.0), bounds, shadow).kept() &&
                !keeper.holds_shadow(at(0.0, 0.0), bounds, shadow),
            "a suspended keeper hands out nothing");
    PaintList list;
    PaintListWriter writer(list, PaintPlane::control);
    writer.set_keeper(&keeper);
    require(writer.emit_shadow(at(0.0, 0.0), bounds, shadow) && writer.finish(), "a shadow is written");
    require(list.size() == 1U && list.item(0U).kind == PaintItemKind::shadow, "as a shadow while suspended");
    set_paint_keeping_suspended(false);
    const KeptPaintProduct again = keeper.keep_shadow(at(0.0, 0.0), bounds, shadow);
    require(again.kept() && maker.shadows == 1, "resumed, the kept product is reused");
}

} // namespace

int main() {
    test_policy();
    test_keep_at_once_and_reuse();
    test_keep_on_second_write();
    test_budget();
    test_order();
    test_writer();
    test_suspended();
    return 0;
}
