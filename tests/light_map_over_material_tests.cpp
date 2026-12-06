// The light map over its part's material (light_map_primitive.hpp, "Over
// the material"; owner, 2026-11-29: candy's keys glossy, with the bezel's
// edge light round their borders). With `over_material` 1 the light map
// draws the part's own material first, as the material primitive draws it,
// then screens its bake over it (light only adds, never darkens):
// - no channel of any pixel is darker than the material alone;
// - where the bezel is dark (no light: all its colour channels 0) or clear
//   (the margin round the box) the raster is the material primitive's, byte
//   for byte;
// - the edge light falls off inward: the bezel is fainter at the box's
//   centre than at its rim, and at the rim the lit bezel changes the face;
// - the lamp's power sets the rim's light, the material drawn under both;
// - the material's outer shadow is drawn in the margin, which the light
//   map's outsets (the material's 8 units) hold;
// - it names the part's family as its theme material and refuses a part
//   that lends none.
// With `over_material` 0 nothing changes: a lent material is not read, the
// margin is clear, and the box is the bake as before (light_map_bake_tests).
//
// The bake is the shipped store bezel_up (assets/light_planes).

#include "gui_forms/anatomy/types/anatomy_types.hpp"
#include "gui_forms/types/part_raster/part_raster.hpp"
#include "gui_forms/engine/primitive_registry/primitive_registry.hpp"
#include "gui_forms/types/engine_types/engine_types.hpp"
#include "gui_forms/surface_material/material_fill_layer/material_fill_layer.hpp"
#include "gui_forms/surface_material/painting/surface_material_painting.hpp"
#include "gui_forms/surface_material/types/surface_material_types.hpp"
#include "gui_forms/theme/types/theme_types.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"

#include <stxlib/optional.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;

int failures = 0;

// A pixel's brightest colour channel: its light, as the screen composite
// lays it over a face (black adds nothing).
std::uint8_t brightest(const std::array<std::uint8_t, 4>& stored) {
    return std::max(stored[0], std::max(stored[1], stored[2]));
}

void require(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

// The light map's and the material's outsets on every side, logical units.
constexpr double outset = 8.0;

// A raster the test owns, its rows padded.
struct TestRaster final {
    std::vector<std::uint8_t> bytes;
    DeviceExtent extent{};
    std::size_t row_bytes{};

    [[nodiscard]] PartRasterView view() {
        const PartRasterView borrowed{std::span<std::uint8_t>(bytes.data(), bytes.size()), extent, row_bytes};
        return borrowed;
    }
    // The pixel's four bytes as stored (premultiplied BGRA).
    [[nodiscard]] std::array<std::uint8_t, 4> pixel(std::uint32_t column, std::uint32_t row) const {
        const std::size_t offset = static_cast<std::size_t>(row) * row_bytes + static_cast<std::size_t>(column) * 4U;
        const std::array<std::uint8_t, 4> value{bytes[offset], bytes[offset + 1U], bytes[offset + 2U],
                                                bytes[offset + 3U]};
        return value;
    }
};

// A raster of a part of `logical` size grown by the outsets, at `scale`.
TestRaster make_raster(Size logical, double scale) {
    const std::uint32_t width = static_cast<std::uint32_t>(std::ceil((logical.width + outset * 2.0) * scale));
    const std::uint32_t height = static_cast<std::uint32_t>(std::ceil((logical.height + outset * 2.0) * scale));
    TestRaster raster{};
    raster.extent = DeviceExtent{width, height};
    raster.row_bytes = static_cast<std::size_t>(width) * 4U + 8U;
    raster.bytes.assign(raster.row_bytes * height, 0xA5U);
    return raster;
}

const EnginePrimitive& builtin(std::string_view name) {
    const EnginePrimitive* const primitive = builtin_primitive_registry().find(name);
    if (primitive == nullptr) {
        std::cerr << "FAIL: the built-in registry has " << name << '\n';
        std::exit(1);
    }
    return *primitive;
}

// Candy's lamp (candy_sheets.cpp, candy_lamp).
constexpr Color lamp{0x48, 0xaa, 0x32, 255};

// The light map's bezel lit at `power` in candy's lamp, over its material
// when `over` is 1.
PrimitiveParameterBlock bezel_parameters(double over, double power) {
    const PrimitiveDescriptor& descriptor = builtin("light_map").descriptor();
    PrimitiveParameterBlock parameters = default_parameters(descriptor);
    require(set_choice_parameter(parameters, descriptor, "bake", "bezel") == ParameterAssignment::assigned,
            "the bezel is chosen");
    require(set_number_parameter(parameters, descriptor, "over_material", over) == ParameterAssignment::assigned,
            "over_material is assigned");
    require(set_number_parameter(parameters, descriptor, "lamp_power", power) == ParameterAssignment::assigned,
            "the power is assigned");
    require(set_colour_parameter(parameters, descriptor, "lamp_colour", lamp) == ParameterAssignment::assigned,
            "the colour is assigned");
    return parameters;
}

// A glossy key's material, as candy's: a pale wash shading to its foot, a
// one-unit frame, rounded corners, the gloss (surface-finish), an inner
// shade along its foot and a soft shadow below it, which reaches into the
// margin.
SurfaceMaterial glossy_key() {
    SurfaceMaterial material{};
    material.fills.clear();
    const std::vector<GradientStop> stops{GradientStop{0.0, Color{0xfb, 0xfa, 0xff, 255}},
                                          GradientStop{1.0, Color{0xe2, 0xdf, 0xef, 255}}};
    material.fills.push_back(MaterialFillLayer::linear_css_angle(180.0, stops));
    material.border.set(MaterialBorder{Color{0x8f, 0x8a, 0xa8, 255}, 1.0});
    material.corner_radius = 4.0;
    material.finish = 0.55;
    material.shadows.push_back(MaterialShadow{Point{0.0, -2.0}, 3.0, 0.0, Color{0x16, 0x1c, 0x24, 0x70}, true});
    material.shadows.push_back(MaterialShadow{Point{0.0, 3.0}, 6.0, 0.0, Color{0x16, 0x1c, 0x24, 0x47}, false});
    return material;
}

// Draws `primitive` with `parameters` for `target` into a fresh raster.
TestRaster drawn(const EnginePrimitive& primitive, const PrimitiveParameterBlock& parameters,
                 const PrimitiveTarget& target) {
    TestRaster raster = make_raster(target.logical_size, target.scale.value);
    PrimitivePreparation preparation{};
    require(primitive.prepare(parameters, target, preparation) == PreparationOutcome::prepared, "the part prepares");
    require(primitive.rasterize(parameters, target, preparation, raster.view()) == RasterOutcome::painted,
            "the part paints");
    return raster;
}

bool clear_pixel(const std::array<std::uint8_t, 4>& pixel) {
    const bool clear = pixel[0] == 0U && pixel[1] == 0U && pixel[2] == 0U && pixel[3] == 0U;
    return clear;
}

void test_over_material_draws_material_then_bezel() {
    const SurfaceMaterial material = glossy_key();
    require(valid_surface_material(material), "the glossy key's material is valid");
    const double scale = 2.0;
    PrimitiveTarget target{};
    target.logical_size = Size{120.0, 32.0};
    target.scale = DeviceScale{scale};
    target.material = &material;

    const EnginePrimitive& light_map = builtin("light_map");
    const EnginePrimitive& material_primitive = builtin("material");
    const PrimitiveParameterBlock over = bezel_parameters(1.0, 1.0);
    const PrimitiveParameterBlock bezel_only = bezel_parameters(0.0, 1.0);

    // The engine lends the family's material for it, as for the material
    // primitive at its default recipe.
    const stxlib::Optional<ControlVisualRole> role = light_map.theme_material(over, ControlVisualRole::button);
    require(role.present() && (*role.value()) == ControlVisualRole::button,
            "over its material the light map names the part's family");
    require(light_map.accepts(over, target), "the glossy key over its material is accepted");
    PrimitiveTarget unlent = target;
    unlent.material = nullptr;
    require(!light_map.accepts(over, unlent), "over its material, a part that lends none is refused");

    const TestRaster face = drawn(material_primitive, default_parameters(material_primitive.descriptor()), target);
    const TestRaster lit = drawn(light_map, over, target);
    const TestRaster bezel = drawn(light_map, bezel_only, target);
    require(face.extent == lit.extent, "the light map's raster is the material's, the box grown by 8 units");

    // The centre of the box: the edge light falls off into the face, so the
    // bezel is fainter there than anywhere along its rim on the middle row.
    const std::uint32_t centre_column = lit.extent.width / 2U;
    const std::uint32_t centre_row = lit.extent.height / 2U;
    std::uint8_t rim_light = 0U;
    for (std::uint32_t column = 0U; column < lit.extent.width / 4U; ++column) {
        rim_light = std::max(rim_light, brightest(bezel.pixel(column, centre_row)));
    }
    require(brightest(bezel.pixel(centre_column, centre_row)) < rim_light,
            "the bezel's centre is fainter than its rim: centre " +
                std::to_string(brightest(bezel.pixel(centre_column, centre_row))) + ", rim " + std::to_string(rim_light));

    // Light only adds: no channel darker than the face alone. Where the
    // bezel gives no light (its colour channels 0, or clear in the margin)
    // the face is unchanged, byte for byte; and some pixel is a dark one, so
    // that check is not vacuous.
    bool never_darker = true;
    bool dark_is_face = true;
    bool some_dark = false;
    for (std::uint32_t row = 0U; row < lit.extent.height; ++row) {
        for (std::uint32_t column = 0U; column < lit.extent.width; ++column) {
            const std::array<std::uint8_t, 4> top = bezel.pixel(column, row);
            const std::array<std::uint8_t, 4> under = face.pixel(column, row);
            const std::array<std::uint8_t, 4> result = lit.pixel(column, row);
            for (std::size_t lane = 0U; lane < 4U; ++lane) {
                if (result[lane] < under[lane]) never_darker = false;
            }
            const bool dark = top[0] == 0U && top[1] == 0U && top[2] == 0U;
            if (dark) {
                some_dark = true;
                // A dark but covering bezel pixel over a face pixel that is
                // not opaque would raise its alpha; the face inside the box
                // is opaque, and outside it the bezel is clear.
                if (result != under) dark_is_face = false;
            }
        }
    }
    require(never_darker, "the bezel's light never darkens the material");
    require(some_dark && dark_is_face, "where the bezel gives no light the key is its material, byte for byte");

    // The rim: along the middle row, within the box's first quarter from
    // its left edge, the lit bezel covers and changes the face.
    const std::uint32_t inset = static_cast<std::uint32_t>(std::floor(outset * scale + 0.5));
    const std::uint32_t box_width = static_cast<std::uint32_t>(std::ceil(target.logical_size.width * scale));
    bool rim_lit = false;
    for (std::uint32_t column = inset; column < inset + box_width / 4U; ++column) {
        if (bezel.pixel(column, centre_row)[3] != 0U && lit.pixel(column, centre_row) != face.pixel(column, centre_row)) {
            rim_lit = true;
        }
    }
    require(rim_lit, "the lit bezel lies over the face at its rim");

    // The material's soft shadow falls in the margin below the box, which
    // the outsets hold.
    bool shadow_shown = false;
    const std::uint32_t box_bottom = inset + static_cast<std::uint32_t>(std::ceil(target.logical_size.height * scale));
    for (std::uint32_t row = box_bottom; row < lit.extent.height; ++row) {
        if (lit.pixel(centre_column, row)[3] != 0U) shadow_shown = true;
    }
    require(shadow_shown, "the material's outer shadow is drawn in the margin");

    // A dimmer lamp dims the rim, the material drawn under both: the rim's
    // brightest pixel on the middle row of the bezel alone is darker at 0.35
    // than at full power, and the key over its material differs there.
    const TestRaster dim = drawn(light_map, bezel_parameters(0.0, 0.35), target);
    const TestRaster dim_over = drawn(light_map, bezel_parameters(1.0, 0.35), target);
    std::uint8_t dim_rim = 0U;
    for (std::uint32_t column = 0U; column < dim.extent.width / 4U; ++column) {
        dim_rim = std::max(dim_rim, brightest(dim.pixel(column, centre_row)));
    }
    require(dim_rim < rim_light, "the lamp's power sets the rim's light: dim " + std::to_string(dim_rim) + ", full " +
                                     std::to_string(rim_light));
    bool rim_differs = false;
    for (std::uint32_t column = inset; column < inset + box_width / 4U; ++column) {
        if (dim_over.pixel(column, centre_row) != lit.pixel(column, centre_row)) rim_differs = true;
    }
    require(rim_differs, "the lamp's power changes the rim");
}

void test_over_material_zero_is_unchanged() {
    const SurfaceMaterial material = glossy_key();
    const EnginePrimitive& light_map = builtin("light_map");
    const PrimitiveParameterBlock bezel_only = bezel_parameters(0.0, 1.0);
    require(light_map.theme_material(bezel_only, ControlVisualRole::button).absent(),
            "without over_material the light map draws no theme material");
    std::array<ImageVariantRequest, maximum_image_variants> requests{};
    PrimitiveTarget lent{};
    lent.logical_size = Size{96.0, 28.0};
    lent.scale = DeviceScale{1.5};
    lent.material = &material;
    PrimitiveTarget bare = lent;
    bare.material = nullptr;
    require(light_map.accepts(bezel_only, bare), "without over_material no material is needed");
    require(light_map.image_variants(bezel_only, lent, requests) == 0U,
            "without over_material no image variant is asked for");
    const TestRaster with_material = drawn(light_map, bezel_only, lent);
    const TestRaster without_material = drawn(light_map, bezel_only, bare);
    require(with_material.bytes == without_material.bytes, "without over_material a lent material is not read");
    // The margin is clear: no material is drawn.
    const std::uint32_t inset = static_cast<std::uint32_t>(std::floor(outset * 1.5 + 0.5));
    bool margin_clear = true;
    for (std::uint32_t column = 0U; column < with_material.extent.width; ++column) {
        for (std::uint32_t row = 0U; row < inset; ++row) {
            if (!clear_pixel(with_material.pixel(column, row))) margin_clear = false;
        }
    }
    require(margin_clear, "without over_material the margin above the box is clear");
}

} // namespace

int main() {
    test_over_material_draws_material_then_bezel();
    test_over_material_zero_is_unchanged();
    if (failures != 0) return 1;
    std::cout << "light map over material tests passed\n";
    return 0;
}
