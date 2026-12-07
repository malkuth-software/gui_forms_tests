// The overlay image (owner, 2026-11-29; MaterialOverlay): `overlay-image:
// none | url(...) <position> [/ <size>] [<blend-mode>]` composites one
// image over a part's finished face. It lowers onto its material field
// with the background layer's position and size grammar, assembles into
// SurfaceMaterial::overlay placed for the part's box, and is refused where
// its image, position or blend mode is not one. It is not a fill: the
// material primitive never rasterises it, so a material's bake effort and
// slice plan are the same with it and without it, and candy's large well
// (1600 x 1000 at scale 2, a vertical wash, a rim relief and the window
// light as an overlay) is accepted, not refused.

#include "src/core/theme_language/compiler/theme_compiler.hpp"
#include "src/core/engine/primitives/material/material_primitive.hpp"

#include "gui_forms/anatomy/types/anatomy_types.hpp"
#include "gui_forms/engine.hpp"
#include "gui_forms/types/part_raster/part_raster.hpp"
#include "gui_forms/engine/primitive_registry/primitive_registry.hpp"
#include "gui_forms/engine/theme_rules/theme_rules.hpp"
#include "gui_forms/types/engine_types/engine_types.hpp"
#include "gui_forms/surface_material/types/surface_material_types.hpp"
#include "gui_forms/theme/theme/theme.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;
using theme_language::CompileOutcome;
using theme_language::DiagnosticCode;
using theme_language::SelectorVocabulary;
using theme_language::ThemeCompileInput;
using theme_language::ThemeCompiler;
using theme_language::ThemeDiagnostic;
using theme_language::ThemeDiagnosticList;
using theme_language::ThemeSource;
using theme_language::diagnostic_code_name;

int failures = 0;

void require(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "gui_forms_engine_overlay_image_tests: FAIL: " << message << '\n';
        failures = failures + 1;
    }
}

// The bundled window light (each of its variants): 1040 x 654 pixels at 2
// pixels a logical unit.
constexpr double light_pixel_width = 1040.0;
constexpr double light_pixel_height = 654.0;

// -- the lowering -------------------------------------------------------------------

constexpr std::array<PartDeclaration, 1> pad_parts{{
    {.name = "face", .role = PartRole::face, .composed_from = {}, .states = {}},
}};
const std::array<ControlAnatomy, 1> controls{{
    {.control_id = "button", .parts = pad_parts, .states = {}, .custom_states = {}, .item_systems = {}},
}};

struct Compilation final {
    CompileOutcome outcome{CompileOutcome::refused};
    ThemeRuleSheet sheet{};
    std::vector<ThemeDiagnostic> diagnostics{};
};

Compilation compile(std::string_view text) {
    const PrimitiveRegistry& registry = builtin_primitive_registry();
    ThemeSource source{};
    source.file = "overlay.theme.css";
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
    Compilation result{};
    result.outcome = compiler.compile(input, result.sheet, diagnostics);
    for (const ThemeDiagnostic& diagnostic : diagnostics.records()) result.diagnostics.push_back(diagnostic);
    if (result.outcome == CompileOutcome::compiled) {
        const CompiledThemeRules engine = CompiledThemeRules::compile(result.sheet, registry);
        require(engine.diagnostics().empty(), std::string("the engine accepts the sheet: ") + std::string(text));
    }
    return result;
}

// The declaration of `field` in the sheet's one rule, or null.
const MaterialDeclaration* field_in(const Compilation& compilation, MaterialField field) {
    if (compilation.outcome != CompileOutcome::compiled || compilation.sheet.rules.size() != 1U) return nullptr;
    for (const MaterialDeclaration& declaration : compilation.sheet.rules[0].materials) {
        if (declaration.field == field) return &declaration;
    }
    return nullptr;
}

const MaterialDeclaration* field_in(Compilation&& compilation, MaterialField field) = delete;

// The material `declaration` alone assembles over the default one for
// `box`.
SurfaceMaterial assembled_alone(const MaterialDeclaration& declaration, Size box) {
    std::array<const MaterialDeclaration*, material_field_count> fields{};
    fields[static_cast<std::size_t>(declaration.field)] = &declaration;
    SurfaceMaterial assembled{};
    assemble_material(SurfaceMaterial{}, fields, box, assembled);
    return assembled;
}

bool near(double left, double right) {
    const bool close = std::abs(left - right) <= 1e-9 * std::max(1.0, std::abs(right));
    return close;
}

// The window light at candy's place: the lower-right corner, 520 units
// across, its height in proportion, blended as light.
constexpr std::string_view candy_light =
    "#pad::part(face) { overlay-image: url(\"bundle:window-light\") right bottom / 520px screen }";

void test_lowering() {
    const Compilation lit = compile(candy_light);
    require(lit.outcome == CompileOutcome::compiled, "an overlay image compiles");
    const MaterialDeclaration* const field = field_in(lit, MaterialField::overlay_image);
    require(field != nullptr, "overlay-image lowers to its field");
    if (field == nullptr) return;
    require((*field).fills.size() == 1U && (*field).fills[0].kind == MaterialFillKind::image,
            "the field holds the one image layer");
    require((*field).image_positions.size() == 1U && (*field).image_positions[0].across.fraction == 1.0 &&
                (*field).image_positions[0].down.fraction == 1.0,
            "right bottom is the far corner of the box's room");
    require((*field).image_sizes.size() == 1U && (*field).image_sizes[0].sizing == MaterialImageSizing::width &&
                (*field).image_sizes[0].length.units == 520.0,
            "one length sizes the width");
    require((*field).blend_modes.size() == 1U && (*field).blend_modes[0] == MaterialBlendMode::screen,
            "the blend mode is screen");
    // The field alone does not read the box: its size is a length and its
    // anchor stays a fraction until the overlay is drawn.
    std::array<const MaterialDeclaration*, material_field_count> fields{};
    fields[static_cast<std::size_t>(MaterialField::overlay_image)] = field;
    require(!material_fields_read_box(fields), "a fixed-size overlay does not read the box");
    const SurfaceMaterial assembled = assembled_alone(*field, Size{700.0, 450.0});
    require(assembled.overlay.has_value(), "the overlay assembles into the material");
    if (assembled.overlay.has_value()) {
        const MaterialOverlay& overlay = *assembled.overlay;
        require(overlay.blend == MaterialBlendMode::screen && !overlay.stretch, "the overlay keeps its blend");
        require(overlay.image_anchor == (Point{1.0, 1.0}) && overlay.image_offset == (Point{0.0, 0.0}),
                "the overlay keeps its anchor");
        require(overlay.image_pixel_size == (Size{light_pixel_width, light_pixel_height}),
                "the overlay names the bundled image's pixels");
        require(near(overlay.image_scale, light_pixel_width / 520.0), "the overlay is 520 units wide");
        require(overlay.image.value != 0U, "the overlay names an image");
    }
    require(valid_surface_material(assembled), "the assembled material is valid");
    require(assembled.fills == SurfaceMaterial{}.fills, "the overlay is no fill");

    // Without a blend mode it is normal; `cover` reads the box; `100% 100%`
    // stretches it over the box.
    const Compilation plain = compile("#pad::part(face) { overlay-image: url(\"bundle:window-light\") left top }");
    const MaterialDeclaration* const plain_field = field_in(plain, MaterialField::overlay_image);
    require(plain_field != nullptr && (*plain_field).blend_modes.size() == 1U &&
                (*plain_field).blend_modes[0] == MaterialBlendMode::normal,
            "an overlay without a blend mode is normal");
    if (plain_field != nullptr) {
        const SurfaceMaterial natural = assembled_alone(*plain_field, Size{700.0, 450.0});
        require(natural.overlay.has_value() && near((*natural.overlay).image_scale, 2.0),
                "an unsized overlay is drawn at its natural size");
    }
    const Compilation covered =
        compile("#pad::part(face) { overlay-image: url(\"bundle:window-light\") center / cover multiply }");
    const MaterialDeclaration* const covered_field = field_in(covered, MaterialField::overlay_image);
    require(covered_field != nullptr, "a covering overlay compiles");
    if (covered_field != nullptr) {
        std::array<const MaterialDeclaration*, material_field_count> covering{};
        covering[static_cast<std::size_t>(MaterialField::overlay_image)] = covered_field;
        require(material_fields_read_box(covering), "a covering overlay reads the box");
        const SurfaceMaterial wide = assembled_alone(*covered_field, Size{1040.0, 327.0});
        require(wide.overlay.has_value() && near((*wide.overlay).image_scale, 1.0) &&
                    (*wide.overlay).blend == MaterialBlendMode::multiply,
                "cover sizes the overlay to the box's longer reach");
    }
    const Compilation stretched =
        compile("#pad::part(face) { overlay-image: url(\"bundle:window-light\") left top / 100% 100% }");
    const MaterialDeclaration* const stretched_field = field_in(stretched, MaterialField::overlay_image);
    require(stretched_field != nullptr, "a stretched overlay compiles");
    if (stretched_field != nullptr) {
        const SurfaceMaterial whole = assembled_alone(*stretched_field, Size{300.0, 200.0});
        require(whole.overlay.has_value() && (*whole.overlay).stretch, "100% 100% stretches the overlay");
    }

    // `none` clears it.
    const Compilation none = compile("#pad::part(face) { overlay-image: none }");
    const MaterialDeclaration* const none_field = field_in(none, MaterialField::overlay_image);
    require(none_field != nullptr && (*none_field).fills.empty(), "overlay-image: none lowers to an empty field");
    if (none_field != nullptr) {
        SurfaceMaterial floor{};
        floor.overlay = MaterialOverlay{.image = ImageId{7U},
                                        .image_pixel_size = Size{8.0, 8.0},
                                        .image_scale = 1.0,
                                        .image_anchor = Point{},
                                        .image_offset = Point{},
                                        .stretch = false,
                                        .blend = MaterialBlendMode::normal};
        std::array<const MaterialDeclaration*, material_field_count> cleared{};
        cleared[static_cast<std::size_t>(MaterialField::overlay_image)] = none_field;
        SurfaceMaterial assembled_none{};
        assemble_material(floor, cleared, Size{40.0, 24.0}, assembled_none);
        require(!assembled_none.overlay.has_value(), "none clears the floor's overlay");
    }
}

struct Refusal final {
    std::string_view sheet{};
    DiagnosticCode code{};
};

void test_refusals() {
    const std::array<Refusal, 7> refusals{{
        {"#a { overlay-image: url(\"bundle:window-light\") }", DiagnosticCode::value_syntax},
        {"#a { overlay-image: url(\"bundle:window-light\") right bottom hue }",
         DiagnosticCode::value_form_not_admitted},
        {"#a { overlay-image: url(\"bundle:window-light\") right bottom sparkle }", DiagnosticCode::keyword_unknown},
        {"#a { overlay-image: url(\"bundle:window-light\") right bottom screen screen }",
         DiagnosticCode::value_syntax},
        {"#a { overlay-image: linear-gradient(#000, #fff) right bottom }", DiagnosticCode::value_wrong_kind},
        {"#a { overlay-image: url(\"bundle:window-light\") right bottom / 0px }",
         DiagnosticCode::value_form_not_admitted},
        {"#a { overlay-image: url(\"bundle:no-such-image\") right bottom }", DiagnosticCode::resource_unknown},
    }};
    for (const Refusal& refusal : refusals) {
        const Compilation compiled = compile(refusal.sheet);
        const bool refused = compiled.outcome == CompileOutcome::refused && !compiled.diagnostics.empty() &&
                             compiled.diagnostics.back().code == refusal.code;
        if (!refused && !compiled.diagnostics.empty()) {
            std::cerr << "  got " << diagnostic_code_name(compiled.diagnostics.back().code) << '\n';
        }
        require(refused, std::string("refused: ") + std::string(refusal.sheet));
    }
    // A material whose overlay names no image, or is scaled past 8, or
    // blends by no mode, is no material.
    SurfaceMaterial blank{};
    blank.overlay = MaterialOverlay{};
    (*blank.overlay).image_pixel_size = Size{8.0, 8.0};
    require(!valid_surface_material(blank), "an overlay without an image is refused");
    SurfaceMaterial tiny{};
    tiny.overlay = MaterialOverlay{.image = ImageId{7U},
                                   .image_pixel_size = Size{8.0, 8.0},
                                   .image_scale = 9.0,
                                   .image_anchor = Point{},
                                   .image_offset = Point{},
                                   .stretch = false,
                                   .blend = MaterialBlendMode::normal};
    require(!valid_surface_material(tiny), "an overlay scaled past 8 is refused");
    SurfaceMaterial unknown = tiny;
    (*unknown.overlay).image_scale = 1.0;
    (*unknown.overlay).blend = static_cast<MaterialBlendMode>(200U);
    require(!valid_surface_material(unknown), "an overlay with no blend mode is refused");
}

// -- the bake -------------------------------------------------------------------------

const EnginePrimitive& material_primitive() {
    const EnginePrimitive* const primitive = builtin_primitive_registry().find("material");
    if (primitive == nullptr) {
        std::cerr << "gui_forms_engine_overlay_image_tests: the built-in registry has no material primitive\n";
        std::exit(1);
    }
    return *primitive;
}

// The destination the engine sizes for a material part: the logical size
// grown by the outsets, times the scale, rounded up.
DeviceExtent material_extent(Size logical, double scale) {
    const double outset = engine_primitives::material_outset;
    const DeviceExtent extent{static_cast<std::uint32_t>(std::ceil((logical.width + outset * 2.0) * scale)),
                              static_cast<std::uint32_t>(std::ceil((logical.height + outset * 2.0) * scale))};
    return extent;
}

PartRasterRequest request_for(const SurfaceMaterial& material, Size logical, double scale) {
    PartRasterRequest request{};
    request.primitive = &material_primitive();
    const PrimitiveDescriptor& descriptor = material_primitive().descriptor();
    request.parameters = default_parameters(descriptor);
    require(set_choice_parameter(request.parameters, descriptor, "recipe", "panel") == ParameterAssignment::assigned,
            "panel is a recipe role");
    request.target.logical_size = logical;
    request.target.scale = DeviceScale{scale};
    request.target.material = &material;
    request.extent = material_extent(logical, scale);
    return request;
}

// The window light as candy places it, assembled from the sheet for `box`.
MaterialOverlay candy_overlay(Size box) {
    const Compilation lit = compile(candy_light);
    const MaterialDeclaration* const field = field_in(lit, MaterialField::overlay_image);
    MaterialOverlay overlay{};
    if (field == nullptr) {
        require(false, "candy's light compiles");
        return overlay;
    }
    const SurfaceMaterial assembled = assembled_alone(*field, box);
    if (assembled.overlay.has_value()) overlay = *assembled.overlay;
    require(assembled.overlay.has_value(), "candy's light assembles");
    return overlay;
}

// Candy's well: its lavender wash as a vertical gradient (pale at the top,
// holding there a third of the way, deeper at the bottom), a 6-unit
// radius and a sunk rim relief of 8 units at 0.7 in the dye's steps.
SurfaceMaterial well_material() {
    SurfaceMaterial material{};
    material.fills.clear();
    const Color top = Color::rgba(0xee, 0xe8, 0xf8);
    const Color deep = Color::rgba(0xe2, 0xd8, 0xf4);
    const std::array<GradientStop, 3> stops{{
        GradientStop{.offset = 0.0, .color = top},
        GradientStop{.offset = 0.35, .color = top},
        GradientStop{.offset = 1.0, .color = deep},
    }};
    material.fills.push_back(MaterialFillLayer::linear_css_angle(180.0, stops.data(), stops.size()));
    material.corner_radius = 6.0;
    MaterialRimRelief relief{};
    relief.mode = MaterialRimReliefMode::sunk;
    relief.band = 8.0;
    relief.strength = 0.7;
    relief.shade = Color::rgba(0xb8, 0xac, 0xd4);
    relief.light = Color::rgba(0xff, 0xff, 0xff);
    material.rim_relief = relief;
    require(valid_surface_material(material), "the well material is valid");
    return material;
}

bool same_axis(const SliceAxis& left, const SliceAxis& right) {
    const bool same = left.outcome == right.outcome && left.start == right.start && left.end == right.end &&
                      left.period == right.period;
    return same;
}

// The overlay weighs nothing in the bake: the same effort, acceptance and
// slice plan with it as without it, at a card's size and a panel's.
void test_effort_unchanged() {
    const Size sizes[] = {Size{240.0, 160.0}, Size{700.0, 450.0}, Size{1600.0, 1000.0}};
    const double scales[] = {1.0, 2.0};
    for (const Size size : sizes) {
        const SurfaceMaterial plain = well_material();
        SurfaceMaterial lit = plain;
        lit.overlay = candy_overlay(size);
        require(valid_surface_material(lit), "the lit well is valid");
        for (const double scale : scales) {
            const PartRasterRequest plain_request = request_for(plain, size, scale);
            const PartRasterRequest lit_request = request_for(lit, size, scale);
            const engine_primitives::BakeEffort plain_effort = engine_primitives::material_bake_effort(
                plain, plain_request.target, engine_primitives::material_outset);
            const engine_primitives::BakeEffort lit_effort =
                engine_primitives::material_bake_effort(lit, lit_request.target, engine_primitives::material_outset);
            require(plain_effort == lit_effort, "the overlay leaves the bake effort unchanged");
            require(material_primitive().accepts(plain_request.parameters, plain_request.target) ==
                        material_primitive().accepts(lit_request.parameters, lit_request.target),
                    "the overlay leaves the acceptance unchanged");
            const PrimitiveSlicePlan plain_plan =
                material_primitive().slice_plan(plain_request.parameters, plain_request.target, plain_request.extent);
            const PrimitiveSlicePlan lit_plan =
                material_primitive().slice_plan(lit_request.parameters, lit_request.target, lit_request.extent);
            require(plain_plan.slices == lit_plan.slices && same_axis(plain_plan.across, lit_plan.across) &&
                        same_axis(plain_plan.down, lit_plan.down) &&
                        plain_plan.reference_size == lit_plan.reference_size,
                    "the overlay leaves the slice plan unchanged");
        }
    }
}

// Candy's large well, 1600 x 1000 at scale 2 with its vertical wash, its
// rim relief and the window light as an overlay. Its wash runs along its
// height, so its bake would be the whole height and passes the budget:
// the primitive refuses it as authored. Its wash lifts
// (lift_material_wash): the washless material keeps the rim, its face
// colour the wash's top, and the overlay, has one clear fill, slices both
// ways, is accepted within the budget and drawn; the theme engine paints
// the wash under that raster.
void test_large_well_accepted() {
    const Size panel{1600.0, 1000.0};
    const double scale = 2.0;
    SurfaceMaterial material = well_material();
    material.overlay = candy_overlay(panel);
    const PartRasterRequest request = request_for(material, panel, scale);
    require(!material_primitive().accepts(request.parameters, request.target),
            "the large well as authored passes the budget");
    SurfaceMaterial washless{};
    require(engine_primitives::lift_material_wash(material, washless), "the large well's wash lifts");
    require(washless.fills.size() == 1U && washless.fills[0].kind == MaterialFillKind::solid &&
                washless.fills[0].color.alpha == 0U,
            "the washless well has one clear fill");
    require(washless.rim_relief.has_value() && (*washless.rim_relief).face.has_value() &&
                *(*washless.rim_relief).face == Color::rgba(0xee, 0xe8, 0xf8),
            "the rim mixes from the wash's top");
    require(washless.overlay == material.overlay, "the washless well keeps its overlay");
    PartRasterRequest lifted = request;
    lifted.target.material = &washless;
    require(material_primitive().accepts(lifted.parameters, lifted.target), "the washless well is not refused");
    const PrimitiveSlicePlan plan = material_primitive().slice_plan(lifted.parameters, lifted.target, lifted.extent);
    require(plan.across.outcome == SliceAxisOutcome::sliced && plan.down.outcome == SliceAxisOutcome::sliced,
            "the washless well slices both ways");
    PrimitiveTarget reference = lifted.target;
    reference.logical_size = plan.reference_size;
    const engine_primitives::BakeEffort baked =
        engine_primitives::material_bake_effort(washless, reference, engine_primitives::material_outset);
    require(baked <= engine_primitives::maximum_material_bake_effort, "its reference is within the budget");
    EnginePartTable table{};
    const PartRasterResult assembled = table.raster_without_record(lifted, 1U);
    require(assembled.raster != nullptr, "the washless well is drawn");
    // A wash the painter cannot draw apart does not lift: a fill blended
    // otherwise than normally.
    SurfaceMaterial blended = material;
    blended.fills[0].blend = MaterialBlendMode::multiply;
    SurfaceMaterial unused{};
    require(!engine_primitives::lift_material_wash(blended, unused), "a blended wash does not lift");
    // Nor a material of solids alone, which slices already.
    SurfaceMaterial flat = material;
    flat.fills.assign(1U, MaterialFillLayer::solid(Color::rgba(0xee, 0xe8, 0xf8)));
    require(!engine_primitives::lift_material_wash(flat, unused), "a solid face does not lift");
}

// The lifted wash gives the same face (lift_material_wash's claim): the
// whole material's bake equals the washless material's bake laid
// source-over on a bake of the fills alone, at a size small enough to bake
// whole, within one level per channel (the two paths round separately). A
// diagonal wash (candy's 150 degrees) over a rim relief, a border and an
// inset shadow, at scale 2.
void test_lifted_wash_is_the_same_face() {
    // Small enough that the whole material (wash, rim, border and inset
    // shadow) bakes within the budget: 152 x 112 device pixels.
    const Size panel{60.0, 40.0};
    const double scale = 2.0;
    SurfaceMaterial whole = well_material();
    const std::array<GradientStop, 3> stops{{
        GradientStop{.offset = 0.0, .color = Color::rgba(0xee, 0xe8, 0xf8)},
        GradientStop{.offset = 0.35, .color = Color::rgba(0xee, 0xe8, 0xf8)},
        GradientStop{.offset = 1.0, .color = Color::rgba(0xe2, 0xd8, 0xf4)},
    }};
    whole.fills.assign(1U, MaterialFillLayer::linear_css_angle(150.0, stops.data(), stops.size()));
    whole.border = stxlib::Optional<MaterialBorder>::of(MaterialBorder{Color::rgba(0x8a, 0x7a, 0xb4), 1.0, MaterialBorderStyle::solid});
    whole.shadows.push_back(MaterialShadow{Point{0.0, 1.0}, 3.0, 0.0, Color::rgba(0x20, 0x18, 0x40, 0x40), true});
    SurfaceMaterial washless{};
    require(engine_primitives::lift_material_wash(whole, washless), "the diagonal wash lifts");
    SurfaceMaterial fills_alone{};
    fills_alone.fills = whole.fills;
    fills_alone.corner_radius = whole.corner_radius;
    EnginePartTable table{};
    const PartRasterResult full = table.raster_without_record(request_for(whole, panel, scale), 1U);
    const PartRasterResult under = table.raster_without_record(request_for(fills_alone, panel, scale), 1U);
    const PartRasterResult over = table.raster_without_record(request_for(washless, panel, scale), 1U);
    require(full.raster != nullptr && under.raster != nullptr && over.raster != nullptr, "the three bakes are drawn");
    if (full.raster == nullptr || under.raster == nullptr || over.raster == nullptr) return;
    const DeviceExtent extent = (*full.raster).extent();
    require((*under.raster).extent() == extent && (*over.raster).extent() == extent, "the bakes share an extent");
    std::uint32_t worst = 0U;
    for (std::uint32_t row = 0U; row < extent.height; ++row) {
        for (std::uint32_t column = 0U; column < extent.width; ++column) {
            const std::size_t at_full = static_cast<std::size_t>(row) * (*full.raster).row_bytes() + column * 4U;
            const std::size_t at_under = static_cast<std::size_t>(row) * (*under.raster).row_bytes() + column * 4U;
            const std::size_t at_over = static_cast<std::size_t>(row) * (*over.raster).row_bytes() + column * 4U;
            const std::uint32_t over_alpha = (*over.raster).pixels()[at_over + 3U];
            for (std::size_t lane = 0U; lane < 4U; ++lane) {
                const std::uint32_t top = (*over.raster).pixels()[at_over + lane];
                const std::uint32_t bottom = (*under.raster).pixels()[at_under + lane];
                const std::uint32_t composed = top + (bottom * (255U - over_alpha) + 127U) / 255U;
                const std::uint32_t expected = (*full.raster).pixels()[at_full + lane];
                const std::uint32_t difference = composed > expected ? composed - expected : expected - composed;
                worst = std::max(worst, difference);
            }
        }
    }
    require(worst <= 1U, "the washless bake over the fills is the whole bake: worst " + std::to_string(worst));
}

} // namespace

int main() {
    test_lowering();
    test_refusals();
    test_effort_unchanged();
    test_large_well_accepted();
    test_lifted_wash_is_the_same_face();
    if (failures > 0) {
        std::cerr << "gui_forms_engine_overlay_image_tests: " << failures << " failures\n";
        return 1;
    }
    return 0;
}
