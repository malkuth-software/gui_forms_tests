// The light map's legend-free bakes (light_map_primitive.hpp): `bake: key`
// (the OK key's lit acrylic body with no legend), `bake: bezel` (edge-lit
// acrylic alone, brightest at the rim and falling off inward) and `bake:
// candy` (candy's opal acrylic key, its loop lamp round inside its
// sidewalls). A theme sheet naming each compiles to the choice; the bezel's
// and the candy key's light fall off from the rim toward the centre; the
// candy key's light only adds (lit, no pixel is darker than unlit, the room
// alone); and all three are laid in nine slices: at the bake's own size the
// slices are the stores composited whole, byte for byte, and parts of one
// height but different widths share their corner columns exactly, because
// the corners are scaled alike on both axes and only the centre stretches.
//
// The bakes are the shipped stores key_up, key_down, bezel_up, candy_up and
// candy_down (assets/light_planes, made by the baker's `lit` family); the
// build embeds them, so a build without them fails before this test runs.

#include "src/core/theme_language/compiler/theme_compiler.hpp"
#include "gui_forms/anatomy/types/anatomy_types.hpp"
#include "gui_forms/engine/light_planes/light_planes.hpp"
#include "gui_forms/types/part_raster/part_raster.hpp"
#include "gui_forms/engine/primitive_registry/primitive_registry.hpp"
#include "gui_forms/engine/theme_rules/theme_rules.hpp"
#include "gui_forms/types/engine_types/engine_types.hpp"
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
    require(compiles_to_bake(".lit::part(face) { primitive: light-map; bake: candy }", "candy"),
            "bake: candy compiles to the candy bake");
    require(compiles_to_bake(".lit::part(face) { primitive: light-map; bake: bezel; over-material: 1; "
                             "lamp-colour: #48aa32; lamp-power: 0.35 }",
                             "bezel"),
            "over-material compiles with the bezel");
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
    // The pixel's brightest colour channel: its light, as the screen
    // composite lays it over a face (black adds nothing).
    [[nodiscard]] std::uint8_t light(std::uint32_t column, std::uint32_t row) const {
        const std::array<std::uint8_t, 4> stored = pixel(column, row);
        return std::max(stored[0], std::max(stored[1], stored[2]));
    }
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

// The light map's outsets (the material's, for the material it may draw
// under its bake): its raster is the part grown by them on every side, and
// its bake is laid over the box, the outset times the scale in, rounded to
// a whole pixel.
constexpr double light_map_outset = 8.0;

// The light map drawn into a raster of the part grown by its outsets, and
// that raster's box copied into a raster of the part's own size. The
// margin round the box must be transparent (no material is drawn).
TestRaster drawn(const PrimitiveParameterBlock& parameters, Size logical, double scale) {
    const EnginePrimitive& primitive = light_map();
    const Size grown{logical.width + light_map_outset * 2.0, logical.height + light_map_outset * 2.0};
    TestRaster outset = make_raster(grown, scale);
    const PrimitiveTarget target{logical, DeviceScale{scale}, AnatomyStateSet{}};
    PrimitivePreparation preparation{};
    require(primitive.prepare(parameters, target, preparation) == PreparationOutcome::prepared, "the part prepares");
    require(primitive.rasterize(parameters, target, preparation, outset.view()) == RasterOutcome::painted,
            "the part paints");
    TestRaster box = make_raster(logical, scale);
    const std::uint32_t inset = static_cast<std::uint32_t>(std::floor(light_map_outset * scale + 0.5));
    bool margin_clear = true;
    for (std::uint32_t row = 0U; row < outset.extent.height; ++row) {
        for (std::uint32_t column = 0U; column < outset.extent.width; ++column) {
            const bool inside = column >= inset && column < inset + box.extent.width && row >= inset &&
                                row < inset + box.extent.height;
            if (!inside && outset.pixel(column, row) != std::array<std::uint8_t, 4>{0U, 0U, 0U, 0U}) {
                margin_clear = false;
            }
        }
    }
    require(margin_clear, "the light map's margin round the box is transparent");
    for (std::uint32_t row = 0U; row < box.extent.height; ++row) {
        const std::size_t from = static_cast<std::size_t>(inset + row) * outset.row_bytes +
                                 static_cast<std::size_t>(inset) * 4U;
        const std::size_t to = static_cast<std::size_t>(row) * box.row_bytes;
        const std::size_t row_length = static_cast<std::size_t>(box.extent.width) * 4U;
        std::copy_n(outset.bytes.begin() + static_cast<std::ptrdiff_t>(from), row_length,
                    box.bytes.begin() + static_cast<std::ptrdiff_t>(to));
    }
    return box;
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

// The bezel is edge-lit (owner 2026-11-29: "a real edge light, not an
// outline that looks lighter"): its light enters at the rim and falls off
// into the face, so along the middle row the centre is fainter than the
// brightest pixel near each side, and so is a point above the middle; the
// lit bezel differs from the dark one; and a press leaves it as it is.
void test_bezel_light_falls_off() {
    const Size button{120.0, 40.0};
    const TestRaster lit = drawn(bake_parameters("bezel", 1.0, 0.0), button, 1.0);
    const std::uint32_t middle_row = lit.extent.height / 2U;
    const std::uint32_t middle_column = lit.extent.width / 2U;
    std::uint8_t left_cover = 0U;
    std::uint8_t right_cover = 0U;
    for (std::uint32_t column = 0U; column < lit.extent.width / 4U; ++column) {
        left_cover = std::max(left_cover, lit.alpha(column, middle_row));
        right_cover = std::max(right_cover, lit.alpha(lit.extent.width - 1U - column, middle_row));
    }
    require(left_cover > 0U && right_cover > 0U, "the bezel's light covers its border on both sides");
    std::uint8_t left_light = 0U;
    std::uint8_t right_light = 0U;
    for (std::uint32_t column = 0U; column < lit.extent.width / 4U; ++column) {
        left_light = std::max(left_light, lit.light(column, middle_row));
        right_light = std::max(right_light, lit.light(lit.extent.width - 1U - column, middle_row));
    }
    const std::uint8_t rim = std::min(left_light, right_light);
    require(lit.light(middle_column, middle_row) < rim,
            "the bezel's light falls off from the rim to the centre: centre " +
                std::to_string(lit.light(middle_column, middle_row)) + ", rim " + std::to_string(rim));
    require(lit.light(middle_column, middle_row - lit.extent.height / 8U) < rim,
            "and above the middle, fainter than at the rim");
    std::uint8_t top_cover = 0U;
    for (std::uint32_t row = 0U; row < lit.extent.height / 3U; ++row) {
        top_cover = std::max(top_cover, lit.alpha(middle_column, row));
    }
    require(top_cover > 0U, "the bezel's light covers its top edge");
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
    // The corners are the nine slices' margin cells: the bake's left and
    // right margins (key_bake_slices) scaled by the part's height over the
    // bake's, less a pixel for rounding at the cell's inner edge. The bake's
    // frame is a little wider than its lens, so the first columns of a cell
    // are clear; within the whole cell the lens covers.
    const engine_light::LightPlanes key_up = shipped("key_up");
    const double fitted = narrow.height / static_cast<double>(key_up.height);
    const std::uint32_t corner = static_cast<std::uint32_t>(
        std::floor(engine_light::key_bake_slices[engine_light::light_slice_left] * key_up.width * fitted)) - 1U;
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
    require(corner >= 8U, "the key's margin cells span some columns: " + std::to_string(corner));
    require(covered, "the key's margin cells cover something");
    require(same, "keys of one height share their corner columns");
    // The bezel's corners likewise, over as many columns (its margin cells are
    // wider than the key's).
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

// Candy's acrylic key (owner 2026-11-29: lit sidewalls under a glossy top).
// Light only adds: lit at full power, no channel of any pixel is darker than
// the key unlit (the room's light alone). The lamp lights the walls and the
// rim more than the top's centre: along the middle row, the light's gain
// (lit minus unlit) somewhere near each side exceeds its gain at the
// centre. Pressed, the key differs from up. At its own size it is its stores
// composited whole, and keys of one height share their corner columns.
void test_candy_key_light() {
    const Size button{120.0, 40.0};
    const TestRaster unlit = drawn(bake_parameters("candy", 0.0, 0.0), button, 1.0);
    const TestRaster lit = drawn(bake_parameters("candy", 1.0, 0.0), button, 1.0);
    bool never_darker = true;
    for (std::uint32_t row = 0U; row < lit.extent.height; ++row) {
        for (std::uint32_t column = 0U; column < lit.extent.width; ++column) {
            const std::array<std::uint8_t, 4> on = lit.pixel(column, row);
            const std::array<std::uint8_t, 4> off = unlit.pixel(column, row);
            for (std::size_t lane = 0U; lane < 4U; ++lane) {
                if (on[lane] < off[lane]) never_darker = false;
            }
        }
    }
    require(never_darker, "the candy key's light only adds");
    const std::uint32_t middle_row = lit.extent.height / 2U;
    const std::uint32_t middle_column = lit.extent.width / 2U;
    const int centre_gain = static_cast<int>(lit.light(middle_column, middle_row)) -
                            static_cast<int>(unlit.light(middle_column, middle_row));
    int left_gain = 0;
    int right_gain = 0;
    for (std::uint32_t column = 0U; column < lit.extent.width / 4U; ++column) {
        const std::uint32_t right = lit.extent.width - 1U - column;
        left_gain = std::max(left_gain, static_cast<int>(lit.light(column, middle_row)) -
                                            static_cast<int>(unlit.light(column, middle_row)));
        right_gain = std::max(right_gain, static_cast<int>(lit.light(right, middle_row)) -
                                              static_cast<int>(unlit.light(right, middle_row)));
    }
    // Candy's body is the illuminated key at half its height: its coil
    // lights the body, so the lamp reaches its walls and its top alike.
    require(left_gain > 0 && right_gain > 0 && centre_gain > 0,
            "the candy key's lamp lights its walls and its top: left " + std::to_string(left_gain) + ", right " +
                std::to_string(right_gain) + ", centre " + std::to_string(centre_gain));
    const TestRaster pressed = drawn(bake_parameters("candy", 1.0, 1.0), button, 1.0);
    require(!same_pixels(lit, pressed), "the candy key presses");
    const engine_light::LightPlanes candy_up = shipped("candy_up");
    const engine_light::LightPlanes candy_down = shipped("candy_down");
    const Size own{static_cast<double>(candy_up.width), static_cast<double>(candy_up.height)};
    require(same_pixels(drawn(bake_parameters("candy", 1.0, 0.5), own, 1.0),
                        composited_whole(candy_up, candy_down, 1.0, 0.5)),
            "the candy key at its own size is its stores composited whole");
    const TestRaster small = drawn(bake_parameters("candy", 1.0, 0.0), Size{160.0, 40.0}, 1.0);
    const TestRaster large = drawn(bake_parameters("candy", 1.0, 0.0), Size{300.0, 40.0}, 1.0);
    bool same = true;
    for (std::uint32_t row = 0U; row < small.extent.height; ++row) {
        for (std::uint32_t column = 0U; column < 4U; ++column) {
            if (small.pixel(column, row) != large.pixel(column, row)) same = false;
        }
    }
    require(same, "candy keys of one height share their corner columns");
}

// The cap (owner 2026-11-29: candy's surface as the key's top only, its
// sidewalls the bake's with their light): it paints the top in its colour,
// leaves the sidewalls and the corner columns exactly as the bake draws
// them, sinks with the press, and draws nothing on a bake without a top.
PrimitiveParameterBlock capped(std::string_view bake, double power, double press) {
    const PrimitiveDescriptor& descriptor = light_map().descriptor();
    PrimitiveParameterBlock parameters = bake_parameters(bake, power, press);
    require(set_choice_parameter(parameters, descriptor, "cap", "glass_cloud") == ParameterAssignment::assigned,
            "the cap is chosen");
    require(set_colour_parameter(parameters, descriptor, "cap_colour", Color{0x66, 0x41, 0xbf, 255}) ==
                ParameterAssignment::assigned,
            "the cap's colour is assigned");
    return parameters;
}

void test_candy_cap() {
    require(compiles_to_bake(".k::part(face) { primitive: light-map; bake: candy; cap: glass-cloud; "
                             "cap-colour: #6641bf; cap-cloud: 0.5; cap-gloss: 0.4 }",
                             "candy"),
            "the cap's properties compile");
    const Size button{120.0, 40.0};
    const TestRaster bare = drawn(bake_parameters("candy", 1.0, 0.0), button, 1.0);
    const TestRaster top = drawn(capped("candy", 1.0, 0.0), button, 1.0);
    const std::array<std::uint8_t, 4> centre = top.pixel(top.extent.width / 2U, top.extent.height / 2U);
    // Premultiplied BGRA: the dye's blue and red over its green.
    require(centre[3] == 255U && centre[0] > centre[1] && centre[2] > centre[1],
            "the cap paints the top in its colour");
    require(centre != bare.pixel(top.extent.width / 2U, top.extent.height / 2U), "the cap covers the bake's top");
    bool sides_kept = true;
    for (std::uint32_t row = 0U; row < top.extent.height; ++row) {
        for (std::uint32_t column = 0U; column < 4U; ++column) {
            const std::uint32_t right = top.extent.width - 1U - column;
            if (top.pixel(column, row) != bare.pixel(column, row)) sides_kept = false;
            if (top.pixel(right, row) != bare.pixel(right, row)) sides_kept = false;
        }
    }
    for (std::uint32_t row = top.extent.height - 4U; row < top.extent.height; ++row) {
        for (std::uint32_t column = 0U; column < top.extent.width; ++column) {
            if (top.pixel(column, row) != bare.pixel(column, row)) sides_kept = false;
        }
    }
    require(sides_kept, "the cap leaves the sidewalls and the front wall as the bake draws them");
    require(!same_pixels(top, drawn(capped("candy", 1.0, 1.0), button, 1.0)), "the cap sinks with the press");
    require(same_pixels(drawn(capped("bezel", 1.0, 0.0), button, 1.0),
                        drawn(bake_parameters("bezel", 1.0, 0.0), button, 1.0)),
            "a bake without a declared top takes no cap");
    // The illuminated key carries the cap too. By default the cap keeps its
    // own surface (cap_lamp 0): lit or not, its centre is the same, and the
    // walls are the lit bake's. With cap_lamp 1 the lamp shows through: lit,
    // the cap's centre is brighter than unlit, and no pixel is darker.
    {
        const TestRaster own_lit = drawn(capped("key", 1.0, 0.0), button, 1.0);
        const TestRaster own_unlit = drawn(capped("key", 0.0, 0.0), button, 1.0);
        const TestRaster bare_lit = drawn(bake_parameters("key", 1.0, 0.0), button, 1.0);
        require(own_lit.pixel(own_lit.extent.width / 2U, own_lit.extent.height / 2U) ==
                    own_unlit.pixel(own_lit.extent.width / 2U, own_lit.extent.height / 2U),
                "by default the cap keeps its own surface under the lamp");
        require(own_lit.pixel(1U, own_lit.extent.height / 2U) == bare_lit.pixel(1U, own_lit.extent.height / 2U),
                "and the walls are the lit key's");
    }
    PrimitiveParameterBlock through_lit = capped("key", 1.0, 0.0);
    PrimitiveParameterBlock through_unlit = capped("key", 0.0, 0.0);
    require(set_number_parameter(through_lit, light_map().descriptor(), "cap_lamp", 1.0) ==
                    ParameterAssignment::assigned &&
                set_number_parameter(through_unlit, light_map().descriptor(), "cap_lamp", 1.0) ==
                    ParameterAssignment::assigned,
            "cap_lamp is assigned");
    const TestRaster key_lit = drawn(through_lit, button, 1.0);
    const TestRaster key_unlit = drawn(through_unlit, button, 1.0);
    const std::uint32_t middle_column = key_lit.extent.width / 2U;
    const std::uint32_t middle_row = key_lit.extent.height / 2U;
    const std::array<std::uint8_t, 4> key_centre = key_unlit.pixel(middle_column, middle_row);
    require(key_centre[0] > key_centre[1] && key_centre[2] > key_centre[1], "the key's top takes the cap's colour");
    require(key_lit.light(middle_column, middle_row) > key_unlit.light(middle_column, middle_row),
            "the lamp's light shows through the cap");
    bool only_adds = true;
    for (std::uint32_t row = 0U; row < key_lit.extent.height; ++row) {
        for (std::uint32_t column = 0U; column < key_lit.extent.width; ++column) {
            const std::array<std::uint8_t, 4> on = key_lit.pixel(column, row);
            const std::array<std::uint8_t, 4> off = key_unlit.pixel(column, row);
            for (std::size_t lane = 0U; lane < 4U; ++lane) {
                if (on[lane] < off[lane]) only_adds = false;
            }
        }
    }
    require(only_adds, "through the cap the lamp's light only adds");
    // `travel` is the theme's: pressed, the key is laid that much lower in
    // its box, the rows above it clear; unpressed, it changes nothing.
    {
        PrimitiveParameterBlock travelling = capped("candy", 1.0, 1.0);
        PrimitiveParameterBlock resting = capped("candy", 1.0, 0.0);
        require(set_number_parameter(travelling, light_map().descriptor(), "travel", 4.0) ==
                        ParameterAssignment::assigned &&
                    set_number_parameter(resting, light_map().descriptor(), "travel", 4.0) ==
                        ParameterAssignment::assigned,
                "travel is assigned");
        const TestRaster sunk = drawn(travelling, button, 1.0);
        bool cleared = true;
        for (std::uint32_t row = 0U; row < 4U; ++row) {
            for (std::uint32_t column = 0U; column < sunk.extent.width; ++column) {
                if (sunk.alpha(column, row) != 0U) cleared = false;
            }
        }
        require(cleared && sunk.alpha(sunk.extent.width / 2U, sunk.extent.height / 2U) == 255U,
                "pressed, the key travels down by the theme's travel");
        require(same_pixels(drawn(resting, button, 1.0), top), "unpressed, travel changes nothing");
    }
    // The cap's look is the theme's too: without bands, cloud or gloss the
    // cap is one flat colour.
    {
        PrimitiveParameterBlock flat = capped("candy", 0.0, 0.0);
        const PrimitiveDescriptor& descriptor = light_map().descriptor();
        require(set_number_parameter(flat, descriptor, "cap_bands", 0.0) == ParameterAssignment::assigned &&
                    set_number_parameter(flat, descriptor, "cap_cloud", 0.0) == ParameterAssignment::assigned &&
                    set_number_parameter(flat, descriptor, "cap_gloss", 0.0) == ParameterAssignment::assigned,
                "the cap's settings are assigned");
        const TestRaster plain = drawn(flat, button, 1.0);
        const std::uint32_t across = plain.extent.width / 2U;
        require(plain.pixel(across, plain.extent.height / 2U - 3U) == plain.pixel(across, plain.extent.height / 2U + 3U),
                "a cap with no bands, cloud or gloss is one colour");
    }
    for (std::size_t side = 0U; side < 4U; ++side) {
        require(engine_light::candy_top_up[side] < engine_light::candy_bake_slices[side] &&
                    engine_light::candy_top_down[side] < engine_light::candy_bake_slices[side],
                "candy's top lies inside its slice margins");
        require(engine_light::key_top_up[side] < engine_light::key_bake_slices[side] &&
                    engine_light::key_top_down[side] < engine_light::key_bake_slices[side],
                "the key's top lies inside its slice margins");
    }
}

// The slot (the scroll thumb's lit inset): only the well's opening is its
// coverage, so the part's corners stay clear; its lamp lights the recess;
// and turned a quarter it is the same bake with rows and columns exchanged.
void test_slot() {
    require(compiles_to_bake(".lit::part(face) { primitive: light-map; bake: slot; over-material: 1; inset: 1; "
                             "turn: 1; lamp-power: 0.3 }",
                             "slot"),
            "the slot and its laying properties compile");
    const Size thumb{120.0, 16.0};
    const TestRaster dark = drawn(bake_parameters("slot", 0.0, 0.0), thumb, 1.0);
    const TestRaster lit = drawn(bake_parameters("slot", 0.4, 0.0), thumb, 1.0);
    require(dark.alpha(0U, 0U) == 0U && dark.alpha(dark.extent.width - 1U, dark.extent.height - 1U) == 0U,
            "outside the well's opening the slot is clear");
    const std::uint32_t across = dark.extent.width / 2U;
    const std::uint32_t down = dark.extent.height / 2U;
    require(dark.alpha(across, down) == 255U, "the well's opening is covered");
    require(lit.light(across, down) > dark.light(across, down), "the lamp lights the recess");
    PrimitiveParameterBlock upright = bake_parameters("slot", 0.4, 0.0);
    require(set_number_parameter(upright, light_map().descriptor(), "turn", 1.0) == ParameterAssignment::assigned,
            "turn is assigned");
    const TestRaster turned = drawn(upright, Size{16.0, 120.0}, 1.0);
    bool exchanged = turned.extent.width == lit.extent.height && turned.extent.height == lit.extent.width;
    for (std::uint32_t row = 0U; exchanged && row < turned.extent.height; ++row) {
        for (std::uint32_t column = 0U; column < turned.extent.width; ++column) {
            if (turned.pixel(column, row) != lit.pixel(row, column)) exchanged = false;
        }
    }
    require(exchanged, "turned a quarter, the slot is the same bake with rows and columns exchanged");
}

// The margins the primitive cuts by fit their bakes: each axis's two
// margins leave a centre.
void test_declared_margins() {
    require(engine_light::candy_bake_slices[engine_light::light_slice_left] +
                    engine_light::candy_bake_slices[engine_light::light_slice_right] <
                1.0,
            "the candy key's side margins leave a centre column");
    require(engine_light::candy_bake_slices[engine_light::light_slice_top] +
                    engine_light::candy_bake_slices[engine_light::light_slice_bottom] <
                1.0,
            "the candy key's top and bottom margins leave a centre row");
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
    test_bezel_light_falls_off();
    test_candy_key_light();
    test_candy_cap();
    test_slot();
    test_own_size_is_the_whole_bake();
    test_corners_keep_their_shape();
    if (failures != 0) return 1;
    std::cout << "light map bake tests passed\n";
    return 0;
}
