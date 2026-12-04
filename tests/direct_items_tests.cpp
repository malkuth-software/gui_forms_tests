// Direct emission and list comparison (drawing plan, sub-plan 9): internal
// emitters write their finished products as items, with no painter call and
// no recorded command.
// - Placement: the picture's device space is logical times the recording
//   scale; a clip is scaled with it.
// - Part rasters: a raster is solid when its recorded opacity says every
//   pixel is opaque, whatever it was baked from (a glass raster with the
//   backplane in it included), and replaces only at full opacity; a
//   translucent raster is neither.
// - Extent: a list's items give the picture's logical extent.
// - Payloads: a painter group's payload keeps its effect's reach; a
//   shadow's bounds include its blur.
// - Comparison: two pictures that write the same items draw the same;
//   a changed colour or raster does not.

#include "src/core/display/chunk/display_chunk.hpp"
#include "src/core/display/paint_list/direct_emission.hpp"
#include "src/core/display/paint_list/paint_list.hpp"
#include "src/core/display/paint_list/paint_list_compare.hpp"
#include "src/core/display/paint_list/paint_list_writer.hpp"

#include "gui_forms/engine/part_raster/part_raster.hpp"
#include "gui_forms/surface_material.hpp"

#include <algorithm>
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
    std::cerr << "gui_forms_direct_items_tests: " << message << '\n';
    std::exit(1);
}

// A raster of `width` x `height` device pixels at `scale`, every byte
// `alpha` (premultiplied grey), its opacity recorded.
std::shared_ptr<const PartRaster> raster_of(std::uint32_t width, std::uint32_t height, double scale,
                                            std::uint8_t alpha) {
    std::shared_ptr<PartRaster> raster = PartRaster::create(DeviceExtent{width, height}, DeviceScale{scale});
    require(static_cast<bool>(raster), "a raster is made");
    const PartRasterView view = (*raster).view();
    std::fill(view.pixels.begin(), view.pixels.end(), alpha);
    (*raster).record_opacity();
    std::shared_ptr<const PartRaster> shared = raster;
    return shared;
}

void test_placement() {
    const PaintPlacement placement = picture_placement(2.0, Point{3.0, 4.0}, true, Rect{1.0, 1.0, 10.0, 10.0});
    require(placement.map.a == 2.0 && placement.map.d == 2.0 && placement.map.e == 6.0 && placement.map.f == 8.0,
            "the origin is scaled into the picture's device space");
    require(placement.clip == Rect{2.0, 2.0, 20.0, 20.0}, "the clip is scaled, not moved");
    const PaintPlacement open = picture_placement(2.0, Point{0.0, 0.0}, false, Rect{});
    require(open.clip.width > 1.0e6, "an unclipped placement clips nothing");
    const PaintPlacement bad = picture_placement(0.0, Point{1.0, 1.0}, false, Rect{});
    require(bad.map.a == 1.0 && bad.map.e == 1.0, "a scale that is not positive is taken as 1");
}

void test_part_rasters() {
    PaintList list;
    PaintListWriter writer(list, PaintPlane::control);
    const PaintPlacement placement = picture_placement(2.0, Point{5.0, 5.0}, false, Rect{});
    const std::shared_ptr<const PartRaster> opaque = raster_of(20U, 10U, 2.0, 255U);
    const std::shared_ptr<const PartRaster> glassy = raster_of(20U, 10U, 2.0, 128U);
    require(part_raster_logical_size(*opaque) == Size{10.0, 5.0}, "a raster covers its extent over its scale");
    require(emit_part_raster(writer, placement, PixelSource::part_raster, opaque, Point{0.0, 0.0}, 1.0),
            "an opaque raster is written");
    require(emit_part_raster(writer, placement, PixelSource::part_raster, opaque, Point{0.0, 0.0}, 0.5),
            "at half opacity");
    require(emit_part_raster(writer, placement, PixelSource::part_raster, glassy, Point{0.0, 0.0}, 1.0),
            "a translucent (glass) raster");
    require(emit_part_raster_scaled(writer, placement, PixelSource::part_raster, opaque, Rect{0.0, 0.0, 20.0, 10.0},
                                    1.0),
            "a stretched raster");
    require(!emit_part_raster(writer, placement, PixelSource::part_raster, nullptr, Point{}, 1.0), "no raster");
    require(writer.finish(), "nothing open");
    require(list.size() == 4U && list.count_of(PaintItemKind::pixels) == 4U, "every raster is a pixels item");
    const PaintItem& solid = list.item(0U);
    require(solid.box == Rect{10.0, 10.0, 20.0, 10.0}, "drawn in place in device pixels");
    require(solid.solid() && solid.replaces() && solid.covers == solid.box, "an opaque raster replaces its box");
    require(list.item(1U).solid() && !list.item(1U).replaces(), "at half opacity it is solid but blends");
    require(!list.item(2U).solid() && !list.item(2U).replaces(), "a translucent raster is not solid");
    require(list.item(3U).box == Rect{10.0, 10.0, 40.0, 20.0}, "stretched over its destination");
    require(list.pixels(solid).part_raster == opaque, "the raster is kept with its item");
    // Each raster keeps the call it would have been drawn by, so that the
    // default draws it so: in place (draw_part_raster) or stretched
    // (draw_part_raster_scaled).
    require(list.pixels(solid).in_place && list.pixels(list.item(2U)).in_place &&
                !list.pixels(list.item(3U)).in_place,
            "a raster written in place stays in place; a stretched one is stretched");

    const std::optional<Rect> extent = paint_list_logical_extent(list, 2.0);
    require(extent.has_value() && *extent == Rect{5.0, 5.0, 20.0, 10.0}, "the list's logical extent");
    PaintList empty;
    require(!paint_list_logical_extent(empty, 2.0).has_value(), "an empty list has none");
    require(!paint_list_logical_extent(list, 0.0).has_value(), "nor a list at a bad scale");

    PaintList material_list;
    PaintListWriter material_writer(material_list, PaintPlane::backplane);
    const std::shared_ptr<const SurfaceMaterial> material = std::make_shared<const SurfaceMaterial>();
    require(emit_baked_material(material_writer, picture_placement(1.0, Point{}, false, Rect{}),
                                PixelSource::material, material, raster_of(24U, 24U, 1.0, 255U),
                                Rect{2.0, 2.0, 20.0, 20.0}, 2.0),
            "a baked material is written");
    require(material_writer.finish(), "nothing open");
    const PaintItem& baked = material_list.item(0U);
    require(baked.box == Rect{0.0, 0.0, 24.0, 24.0} && material_list.pixels(baked).material == material,
            "over its bounds grown by its outset, with its material");
    // What draw_baked_surface_material needs to draw it again: the
    // material's box and outset; in place, the raster's own size.
    const PixelsPayload& baked_pixels = material_list.pixels(baked);
    require(baked_pixels.material_box == Rect{2.0, 2.0, 20.0, 20.0} && baked_pixels.material_outset == 2.0 &&
                baked_pixels.in_place,
            "the material's box and outset are kept, the raster in place");
}

void test_payloads() {
    PaintGroup group{};
    group.bounds = Rect{0.0, 0.0, 30.0, 30.0};
    group.opacity = 0.5;
    group.composite = PaintGroupComposite::multiply;
    const GroupPayload plain = paint_group_payload(group);
    require(plain.opacity == 0.5 && plain.composite == PaintGroupComposite::multiply && plain.reach == 0.0 &&
                !plain.effect,
            "a group without an effect reaches nothing");
    PaintGroupEffect effect{};
    effect.blur = 4.0;
    group.effect = std::make_shared<const PaintGroupEffect>(effect);
    const GroupPayload blurred = paint_group_payload(group);
    require(blurred.effect == group.effect && blurred.reach == paint_group_effect_reach(effect),
            "a valid effect keeps its reach");
    effect.blur = maximum_paint_group_effect_blur + 1.0;
    group.effect = std::make_shared<const PaintGroupEffect>(effect);
    require(!paint_group_payload(group).effect, "an invalid effect is ignored, as a painter ignores it");

    ShadowPayload shadow{};
    shadow.rect = Rect{0.0, 0.0, 10.0, 10.0};
    shadow.offset = Point{2.0, 3.0};
    shadow.spread = 1.0;
    shadow.blur = 4.0;
    require(shadow_item_bounds(shadow) == Rect{-5.0, -4.0, 24.0, 24.0},
            "an outer shadow's bounds: moved, grown by spread and one and a half blur radii");
    shadow.inset = true;
    require(shadow_item_bounds(shadow) == shadow.rect, "an inset shadow's bounds are its rectangle");
}

void write_picture(PaintList& list, Color color, const std::shared_ptr<const PartRaster>& raster) {
    PaintListWriter writer(list, PaintPlane::control);
    require(writer.emit_fill(picture_placement(1.0, Point{}, false, Rect{}), Rect{0.0, 0.0, 10.0, 10.0}, color),
            "a fill");
    require(emit_part_raster(writer, picture_placement(1.0, Point{}, false, Rect{}), PixelSource::part_raster, raster,
                             Point{2.0, 2.0}, 1.0),
            "a raster");
    require(writer.finish(), "nothing open");
}

void test_comparison() {
    const std::shared_ptr<const PartRaster> raster = raster_of(4U, 4U, 1.0, 255U);
    const std::shared_ptr<const PartRaster> twin = raster_of(4U, 4U, 1.0, 255U);
    const std::shared_ptr<const PartRaster> other = raster_of(4U, 4U, 1.0, 64U);
    PaintList first;
    PaintList second;
    PaintList recoloured;
    PaintList reraster;
    write_picture(first, Color{1, 2, 3, 255}, raster);
    write_picture(second, Color{1, 2, 3, 255}, twin);
    write_picture(recoloured, Color{9, 2, 3, 255}, raster);
    write_picture(reraster, Color{1, 2, 3, 255}, other);
    require(same_paint_lists(first, second), "the same items with rasters of the same content draw the same");
    require(!same_paint_lists(first, recoloured), "a changed colour does not");
    require(!same_paint_lists(first, reraster), "a changed raster does not");

    DisplayChunk left(1U, PaintPlane::control, Rect{0.0, 0.0, 10.0, 10.0}, DisplayCommandList{});
    DisplayChunk right(2U, PaintPlane::control, Rect{0.0, 0.0, 10.0, 10.0}, DisplayCommandList{});
    write_picture(left.writable_paint_list(), Color{1, 2, 3, 255}, raster);
    write_picture(right.writable_paint_list(), Color{1, 2, 3, 255}, raster);
    require(left.draws_same_as(right), "pictures with no commands and the same items draw the same");
    write_picture(right.writable_paint_list(), Color{9, 2, 3, 255}, raster);
    require(!left.draws_same_as(right), "pictures whose items differ do not, though their commands agree");
}

} // namespace

int main() {
    test_placement();
    test_part_rasters();
    test_payloads();
    test_comparison();
    return 0;
}
