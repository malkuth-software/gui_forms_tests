// The light map's legend-free bakes (light_map_primitive.hpp): `bake: key`
// (the OK key's lit acrylic body with no legend) and `bake: bezel` (edge
// lighting alone, its centre open). A theme sheet naming either compiles
// to the choice; the bezel's centre is transparent while its border is
// lit; and both are laid in nine slices: at the bake's own size the slices
// are the stores composited whole, byte for byte, and parts of one height
// but different widths share their corner columns exactly, because the
// corners are scaled alike on both axes and only the centre stretches.
//
// The bakes are the shipped stores key_up, key_down and bezel_up
// (assets/light_planes, made by the baker's `lit` family); the build
// embeds them, so a build without them fails before this test runs.

#include "src/core/theme_language/compiler/theme_compiler.hpp"
#include "gui_forms/anatomy/types/anatomy_types.hpp"
#include "gui_forms/engine/light_planes/light_planes.hpp"
#include "gui_forms/engine/part_raster/part_raster.hpp"
#include "gui_forms/engine/primitive_registry/primitive_registry.hpp"
#include "gui_forms/engine/theme_rules/theme_rules.hpp"
#include "gui_forms/engine/types/engine_types.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"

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
using theme_language::CompileOutcome;
using theme_language::SelectorVocabulary;
using theme_language::ThemeCompileInput;
using theme_language::ThemeCompiler;
using theme_language::ThemeDiagnosticList;
using theme_language::ThemeSource;

int failures = 0;

void require(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

// -- compiling --------------------------------------------------------------------

constexpr std::array<PartDeclaration, 1> button_parts{{
    {.name = "face", .role = PartRole::face, .composed_from = {}, .states = {}},
}};
const std::array<ControlAnatomy, 1> controls{{
    {.control_id = "button", .parts = button_parts, .states = {}, .custom_states = {}, .item_systems = {}},
}};

// Whether `text` compiles to one rule whose `bake` is the choice `bake`,
// and the engine accepts the sheet.
bool compiles_to_bake(std::string_view text, std::string_view bake) {
    const PrimitiveRegistry& registry = builtin_primitive_registry();
    ThemeSource source{};
    source.file = "light-map.theme.css";
    source.text = text;
    ThemeCompileInput input{.source = source,
                            .registry = registry,
                            .vocabulary = SelectorVocabulary{},
                            .published_values = {},
                            .resources = {},
                            .images = {},
                            .requires_engine = current_engine_version};
    input.vocabulary.controls = controls;
    ThemeCompiler compiler{};
    ThemeDiagnosticList diagnostics{};
    ThemeRuleSheet sheet{};
    const CompileOutcome outcome = compiler.compile(input, sheet, diagnostics);
    if (outcome != CompileOutcome::compiled || sheet.rules.size() != 1U) return false;
    const CompiledThemeRules engine = CompiledThemeRules::compile(sheet, registry);
    if (!engine.diagnostics().empty()) return false;
    bool found = false;
    for (const RuleDeclaration& declaration : sheet.rules[0].declarations) {
        if (declaration.property == "bake" && declaration.name == bake) found = true;
    }
    return found;
}

void test_sheets_compile() {
    require(compiles_to_bake(".lit::part(face) { primitive: light-map; bake: key; lamp-colour: #ffb347; "
                             "lamp-power: 1; press: 0.5 }",
                             "key"),
            "bake: key compiles to the key bake");
    require(compiles_to_bake(".lit::part(face) { primitive: light-map; bake: bezel; lamp-colour: #7fd8ff; "
                             "lamp-power: 1 }",
                             "bezel"),
            "bake: bezel compiles to the bezel bake");
    require(compiles_to_bake(".lit::part(face) { primitive: light-map; bake: dialog-ok }", "dialog_ok"),
            "bake: dialog-ok still compiles");
}

// -- drawing ----------------------------------------------------------------------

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
    [[nodiscard]] std::uint8_t alpha(std::uint32_t column, std::uint32_t row) const { return pixel(column, row)[3]; }
};

TestRaster make_raster(Size logical, double scale) {
    const std::uint32_t width = static_cast<std::uint32_t>(std::ceil(logical.width * scale));
    const std::uint32_t height = static_cast<std::uint32_t>(std::ceil(logical.height * scale));
    TestRaster raster{};
    raster.extent = DeviceExtent{width, height};
    raster.row_bytes = static_cast<std::size_t>(width) * 4U + 8U;
    raster.bytes.assign(raster.row_bytes * height, 0xA5U);
    return raster;
}

const EnginePrimitive& light_map() {
    const EnginePrimitive* const primitive = builtin_primitive_registry().find("light_map");
    if (primitive == nullptr) {
        std::cerr << "FAIL: the built-in registry has the light map\n";
        std::exit(1);
    }
    return *primitive;
}

// The light map with `bake`, lit at `power` in a pale blue, pressed `press`.
PrimitiveParameterBlock bake_parameters(std::string_view bake, double power, double press) {
    const PrimitiveDescriptor& descriptor = light_map().descriptor();
    PrimitiveParameterBlock parameters = default_parameters(descriptor);
    require(set_choice_parameter(parameters, descriptor, "bake", bake) == ParameterAssignment::assigned,
            "the bake is chosen");
    require(set_number_parameter(parameters, descriptor, "lamp_power", power) == ParameterAssignment::assigned,
            "the power is assigned");
    require(set_number_parameter(parameters, descriptor, "press", press) == ParameterAssignment::assigned,
            "the press is assigned");
    require(set_colour_parameter(parameters, descriptor, "lamp_colour", Color{127, 216, 255, 255}) ==
                ParameterAssignment::assigned,
            "the colour is assigned");
    return parameters;
}

TestRaster drawn(const PrimitiveParameterBlock& parameters, Size logical, double scale) {
    const EnginePrimitive& primitive = light_map();
    TestRaster raster = make_raster(logical, scale);
    const PrimitiveTarget target{logical, DeviceScale{scale}, AnatomyStateSet{}};
    PrimitivePreparation preparation{};
    require(primitive.prepare(parameters, target, preparation) == PreparationOutcome::prepared, "the part prepares");
    require(primitive.rasterize(parameters, target, preparation, raster.view()) == RasterOutcome::painted,
            "the part paints");
    return raster;
}

bool same_pixels(const TestRaster& left, const TestRaster& right) {
    if (left.extent != right.extent) return false;
    for (std::uint32_t row = 0U; row < left.extent.height; ++row) {
        for (std::uint32_t column = 0U; column < left.extent.width; ++column) {
            if (left.pixel(column, row) != right.pixel(column, row)) return false;
        }
    }
    return true;
}

engine_light::LightPlanes shipped(std::string_view name) {
    engine_light::LightPlanes planes{};
    require(engine_light::read_light_plane_store(engine_light::shipped_light_plane_store(name), planes) ==
                engine_light::LightPlanesDefect::none,
            std::string("the shipped store reads: ") + std::string(name));
    return planes;
}

// The stores composited over the whole of a raster of their own size.
TestRaster composited_whole(const engine_light::LightPlanes& up, const engine_light::LightPlanes& down,
                            double power, double press) {
    TestRaster raster = make_raster(Size{static_cast<double>(up.width), static_cast<double>(up.height)}, 1.0);
    const engine_light::LampDrive drive{engine_light::lamp_colour_from_srgb(Color{127, 216, 255, 255}), power};
    std::array<engine_light::LampDrive, engine_light::maximum_light_plane_lamps> drives{};
    drives.fill(drive);
    engine_light::LightComposite settings{};
    settings.press_mix = press;
    const engine_light::LightPlaneRect whole{0, 0, static_cast<std::int64_t>(up.width),
                                             static_cast<std::int64_t>(up.height)};
    require(engine_light::composite_light_planes(up, down, std::span(drives).first(up.lamp_count), settings, whole,
                                                 raster.view()) > 0U,
            "the stores composite whole");
    return raster;
}

// The bezel's centre is transparent and its border lit: along the middle
// row the centre pixel has alpha 0 and some pixel near each side covers;
// the lit bezel differs from the dark one; and a press leaves it as it is.
void test_bezel_centre_is_open() {
    const Size button{120.0, 40.0};
    const TestRaster lit = drawn(bake_parameters("bezel", 1.0, 0.0), button, 1.0);
    const std::uint32_t middle_row = lit.extent.height / 2U;
    const std::uint32_t middle_column = lit.extent.width / 2U;
    require(lit.alpha(middle_column, middle_row) == 0U, "the bezel's centre is transparent");
    require(lit.alpha(middle_column, middle_row - lit.extent.height / 8U) == 0U,
            "the bezel's centre is open above the middle");
    std::uint8_t left_cover = 0U;
    std::uint8_t right_cover = 0U;
    for (std::uint32_t column = 0U; column < lit.extent.width / 4U; ++column) {
        left_cover = std::max(left_cover, lit.alpha(column, middle_row));
        right_cover = std::max(right_cover, lit.alpha(lit.extent.width - 1U - column, middle_row));
    }
    require(left_cover > 0U && right_cover > 0U, "the bezel's ring covers its border on both sides");
    std::uint8_t top_cover = 0U;
    for (std::uint32_t row = 0U; row < lit.extent.height / 3U; ++row) {
        top_cover = std::max(top_cover, lit.alpha(middle_column, row));
    }
    require(top_cover > 0U, "the bezel's ring covers its top edge");
    const TestRaster dark = drawn(bake_parameters("bezel", 0.0, 0.0), button, 1.0);
    require(!same_pixels(lit, dark), "a lit bezel differs from a dark one");
    const TestRaster pressed = drawn(bake_parameters("bezel", 1.0, 1.0), button, 1.0);
    require(same_pixels(lit, pressed), "the bezel does not press");
}

// At the bake's own size the nine slices map every bake pixel to itself,
// so the key and the bezel are their stores composited whole.
void test_own_size_is_the_whole_bake() {
    const engine_light::LightPlanes key_up = shipped("key_up");
    const engine_light::LightPlanes key_down = shipped("key_down");
    const Size key_size{static_cast<double>(key_up.width), static_cast<double>(key_up.height)};
    require(same_pixels(drawn(bake_parameters("key", 1.0, 0.5), key_size, 1.0),
                        composited_whole(key_up, key_down, 1.0, 0.5)),
            "the key at its own size is its stores composited whole");
    const engine_light::LightPlanes bezel_up = shipped("bezel_up");
    const Size bezel_size{static_cast<double>(bezel_up.width), static_cast<double>(bezel_up.height)};
    require(same_pixels(drawn(bake_parameters("bezel", 1.0, 0.0), bezel_size, 1.0),
                        composited_whole(bezel_up, bezel_up, 1.0, 0.0)),
            "the bezel at its own size is its store composited whole");
}

// Two keys of one height, wider than the bake's proportions, take one
// scale (part height / bake height), so their corner columns are the same
// bytes: the left columns at the left, the right columns at the right.
// Stretched whole, the wider key's corners would be wider.
void test_corners_keep_their_shape() {
    const Size narrow{160.0, 40.0};
    const Size wide{300.0, 40.0};
    const TestRaster small = drawn(bake_parameters("key", 1.0, 0.0), narrow, 1.0);
    const TestRaster large = drawn(bake_parameters("key", 1.0, 0.0), wide, 1.0);
    const std::uint32_t corner = 4U;
    bool same = true;
    bool covered = false;
    for (std::uint32_t row = 0U; row < small.extent.height; ++row) {
        for (std::uint32_t column = 0U; column < corner; ++column) {
            if (small.pixel(column, row) != large.pixel(column, row)) same = false;
            const std::uint32_t small_right = small.extent.width - 1U - column;
            const std::uint32_t large_right = large.extent.width - 1U - column;
            if (small.pixel(small_right, row) != large.pixel(large_right, row)) same = false;
            if (small.alpha(column, row) != 0U) covered = true;
        }
    }
    require(covered, "the key's corner columns cover something");
    require(same, "keys of one height share their corner columns");
    // The bezel's corners likewise.
    const TestRaster small_bezel = drawn(bake_parameters("bezel", 1.0, 0.0), narrow, 1.0);
    const TestRaster large_bezel = drawn(bake_parameters("bezel", 1.0, 0.0), wide, 1.0);
    bool same_bezel = true;
    for (std::uint32_t row = 0U; row < small_bezel.extent.height; ++row) {
        for (std::uint32_t column = 0U; column < corner; ++column) {
            if (small_bezel.pixel(column, row) != large_bezel.pixel(column, row)) same_bezel = false;
        }
    }
    require(same_bezel, "bezels of one height share their corner columns");
}

// The margins the primitive cuts by fit their bakes: each axis's two
// margins leave a centre.
void test_declared_margins() {
    require(engine_light::key_bake_slices[engine_light::light_slice_left] +
                    engine_light::key_bake_slices[engine_light::light_slice_right] <
                1.0,
            "the key's side margins leave a centre column");
    require(engine_light::key_bake_slices[engine_light::light_slice_top] +
                    engine_light::key_bake_slices[engine_light::light_slice_bottom] <
                1.0,
            "the key's top and bottom margins leave a centre row");
    require(engine_light::bezel_bake_slices[engine_light::light_slice_left] +
                    engine_light::bezel_bake_slices[engine_light::light_slice_right] <
                1.0,
            "the bezel's side margins leave a centre column");
    require(engine_light::bezel_bake_slices[engine_light::light_slice_top] +
                    engine_light::bezel_bake_slices[engine_light::light_slice_bottom] <
                1.0,
            "the bezel's top and bottom margins leave a centre row");
}

} // namespace

int main() {
    test_sheets_compile();
    test_declared_margins();
    test_bezel_centre_is_open();
    test_own_size_is_the_whole_bake();
    test_corners_keep_their_shape();
    if (failures != 0) return 1;
    std::cout << "light map bake tests passed\n";
    return 0;
}
