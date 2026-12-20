// The static rim relief (owner, 2026-11-29; MaterialRimRelief): Plan
// Paint's dithered cloth-bulge law laid as a band inside a part's outline.
// `rim-relief`, `rim-shade` and `rim-light` lower onto their material
// fields and assemble into the material; a band or strength out of range is
// E403; a sunk rim drawn by the material primitive darkens the band along
// its upper and left edges and lightens it along its lower and right ones,
// leaving the middle the face's own colour, and a raised rim is the
// reverse; a part assembled from slices has the whole bake's bytes, the
// rim slicing as a nine-patch on both axes; and a large panel with a rim
// stays within the bake budget, so it is drawn, not refused. An image drawn
// once at a corner (candy's well light, `right bottom / <w> no-repeat`)
// widens only the reach of the edges it lies against: the part still
// slices, its reference holding the image in its far band, and assembles
// to the whole bake's bytes; a large panel with one stays within budget.

#include "src/core/theme_language/compiler/theme_compiler.hpp"
#include "src/core/engine/primitives/material/image_variant.hpp"
#include "src/core/engine/primitives/material/material_primitive.hpp"

#include "gui_forms/anatomy/types/anatomy_types.hpp"
#include "gui_forms/engine.hpp"
#include "gui_forms/types/part_raster/part_raster.hpp"
#include "gui_forms/engine/primitive_registry/primitive_registry.hpp"
#include "gui_forms/engine/theme_rules/theme_rules.hpp"
#include "gui_forms/types/engine_types/engine_types.hpp"
#include "gui_forms/resources/image_registry/image_registry.hpp"
#include "gui_forms/surface_material/painting/surface_material_painting.hpp"
#include "gui_forms/surface_material/types/surface_material_types.hpp"
#include "gui_forms/theme/theme/theme.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#if defined(__clang__)
#pragma clang fp contract(off)
#endif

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
        std::cerr << "gui_forms_engine_rim_relief_tests: FAIL: " << message << '\n';
        failures = failures + 1;
    }
}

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
    source.file = "rim.theme.css";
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

void test_lowering() {
    const Compilation sunk = compile("#pad::part(face) { rim-relief: sunk 6px 0.8 }");
    const MaterialDeclaration* const sunk_field = field_in(sunk, MaterialField::rim_relief);
    require(sunk_field != nullptr && (*sunk_field).rim_relief.has_value(), "rim-relief lowers to its field");
    if (sunk_field != nullptr && (*sunk_field).rim_relief.has_value()) {
        const MaterialRimRelief& relief = *(*sunk_field).rim_relief;
        require(relief.mode == MaterialRimReliefMode::sunk && relief.band == 6.0 && relief.strength == 0.8,
                "a sunk rim keeps its band and strength");
    }
    const Compilation raised = compile("#pad::part(face) { rim-relief: raised 4px 50% }");
    const MaterialDeclaration* const raised_field = field_in(raised, MaterialField::rim_relief);
    require(raised_field != nullptr && (*raised_field).rim_relief.has_value() &&
                (*(*raised_field).rim_relief).mode == MaterialRimReliefMode::raised &&
                (*(*raised_field).rim_relief).strength == 0.5,
            "a raised rim's strength may be a percentage");
    const Compilation outside = compile("#pad::part(face) { rim-relief: outer-raised 7px 80% }");
    const MaterialDeclaration* const outer = field_in(outside, MaterialField::rim_relief);
    require(outer != nullptr && (*outer).rim_relief && (*(*outer).rim_relief).outside() &&
                (*(*outer).rim_relief).band == 7.0, "the exterior rim keeps its side and band");
    const Compilation none = compile("#pad::part(face) { rim-relief: none }");
    const MaterialDeclaration* const none_field = field_in(none, MaterialField::rim_relief);
    require(none_field != nullptr && !(*none_field).rim_relief.has_value(), "rim-relief: none clears it");
    const Compilation coloured =
        compile("#pad::part(face) { rim-relief: sunk 6px 1; rim-shade: #102030; rim-light: #f0e0d0 }");
    const MaterialDeclaration* const relief = field_in(coloured, MaterialField::rim_relief);
    const MaterialDeclaration* const shade = field_in(coloured, MaterialField::rim_shade);
    const MaterialDeclaration* const light = field_in(coloured, MaterialField::rim_light);
    require(shade != nullptr && (*shade).colour == Color::rgba(0x10, 0x20, 0x30), "rim-shade lowers to its colour");
    require(light != nullptr && (*light).colour == Color::rgba(0xf0, 0xe0, 0xd0), "rim-light lowers to its colour");
    // The three fields assemble into one relief, its colours written into it.
    if (relief != nullptr && shade != nullptr && light != nullptr) {
        std::array<const MaterialDeclaration*, material_field_count> fields{};
        fields[static_cast<std::size_t>(MaterialField::rim_relief)] = relief;
        fields[static_cast<std::size_t>(MaterialField::rim_shade)] = shade;
        fields[static_cast<std::size_t>(MaterialField::rim_light)] = light;
        SurfaceMaterial assembled{};
        assemble_material(SurfaceMaterial{}, fields, Size{40.0, 24.0}, assembled);
        require(assembled.rim_relief.has_value() && (*assembled.rim_relief).band == 6.0 &&
                    (*assembled.rim_relief).shade == Color::rgba(0x10, 0x20, 0x30) &&
                    (*assembled.rim_relief).light == Color::rgba(0xf0, 0xe0, 0xd0),
                "the relief assembles with its colours");
        require(valid_surface_material(assembled), "the assembled material is valid");
    }
}

struct Refusal final {
    std::string_view sheet{};
    DiagnosticCode code{};
};

void test_refusals() {
    const std::array<Refusal, 9> refusals{{
        {"#a { rim-relief: outer-sunk 9px 1 }", DiagnosticCode::value_out_of_range},
        {"#a { rim-relief: sunk 0px 1 }", DiagnosticCode::value_out_of_range},
        {"#a { rim-relief: sunk 65px 1 }", DiagnosticCode::value_out_of_range},
        {"#a { rim-relief: raised 6px 1.5 }", DiagnosticCode::value_out_of_range},
        {"#a { rim-relief: raised 6px 120% }", DiagnosticCode::value_out_of_range},
        {"#a { rim-relief: sideways 6px 1 }", DiagnosticCode::keyword_unknown},
        {"#a { rim-relief: sunk 6px }", DiagnosticCode::value_syntax},
        {"#a { rim-relief: sunk 6px 1 2 }", DiagnosticCode::value_syntax},
        {"#a { rim-shade: 6px }", DiagnosticCode::value_wrong_kind},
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
    // A material holding a band past the widest is no material.
    SurfaceMaterial wide{};
    wide.rim_relief = MaterialRimRelief{.mode = MaterialRimReliefMode::sunk, .band = 65.0, .strength = 1.0, .shade = {}, .light = {}, .face = {}};
    require(!valid_surface_material(wide), "a band past 64 is refused");
}

// -- the drawing ----------------------------------------------------------------------

const EnginePrimitive& material_primitive() {
    const EnginePrimitive* const primitive = builtin_primitive_registry().find("material");
    if (primitive == nullptr) {
        std::cerr << "gui_forms_engine_rim_relief_tests: the built-in registry has no material primitive\n";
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

std::shared_ptr<PartRaster> whole_bake(const PartRasterRequest& request) {
    std::shared_ptr<PartRaster> raster = PartRaster::create(request.extent, request.target.scale);
    if (raster == nullptr) {
        std::cerr << "gui_forms_engine_rim_relief_tests: the raster could not be made\n";
        std::exit(1);
    }
    engine_primitives::bake_material(*request.target.material, request.target, (*raster).view(),
                                     engine_primitives::material_outset, PartShapeKind::rounded_rectangle);
    return raster;
}

// A grey face with a rim relief of `band` logical units at full strength,
// in a near-black shade and a near-white light so the steps are plain.
SurfaceMaterial rim_material(MaterialRimReliefMode mode, double band, double radius) {
    SurfaceMaterial material{};
    material.fills.clear();
    material.fills.push_back(MaterialFillLayer::solid(Color::rgba(160, 160, 160)));
    material.corner_radius = radius;
    MaterialRimRelief relief{};
    relief.mode = mode;
    relief.band = band;
    relief.strength = 1.0;
    relief.shade = Color::rgba(20, 20, 20);
    relief.light = Color::rgba(250, 250, 250);
    material.rim_relief = relief;
    require(valid_surface_material(material), "the rim material is valid");
    return material;
}

// The mean of the three colour channels over device pixels [x0, x1) x
// [y0, y1) of `raster` (BGRA8, opaque here).
double mean_level(const PartRaster& raster, std::uint32_t x0, std::uint32_t y0, std::uint32_t x1, std::uint32_t y1) {
    const std::span<const std::uint8_t> pixels = gui_forms::unchecked_view(raster.pixels());
    const std::size_t row_bytes = raster.row_bytes();
    double sum = 0.0;
    double count = 0.0;
    for (std::uint32_t y = y0; y < y1; ++y) {
        for (std::uint32_t x = x0; x < x1; ++x) {
            const std::size_t at = static_cast<std::size_t>(y) * row_bytes + static_cast<std::size_t>(x) * 4U;
            sum = sum + static_cast<double>(pixels[at]) + static_cast<double>(pixels[at + 1U]) +
                  static_cast<double>(pixels[at + 2U]);
            count = count + 3.0;
        }
    }
    const double mean = count > 0.0 ? sum / count : 0.0;
    return mean;
}

// The four bands of a 96 x 64 part at `scale` (the box starts at the
// outset), each clear of the corners, and its middle.
struct Bands final {
    double top{};
    double bottom{};
    double left{};
    double right{};
    double middle{};
};

Bands bands_of(const PartRaster& raster, double scale, double band) {
    const double outset = engine_primitives::material_outset;
    const std::uint32_t start = static_cast<std::uint32_t>(outset * scale);
    const std::uint32_t width = static_cast<std::uint32_t>(96.0 * scale);
    const std::uint32_t height = static_cast<std::uint32_t>(64.0 * scale);
    const std::uint32_t deep = static_cast<std::uint32_t>(band * scale);
    const std::uint32_t clear = static_cast<std::uint32_t>(16.0 * scale);
    Bands bands{};
    bands.top = mean_level(raster, start + clear, start, start + width - clear, start + deep);
    bands.bottom = mean_level(raster, start + clear, start + height - deep, start + width - clear, start + height);
    bands.left = mean_level(raster, start, start + clear, start + deep, start + height - clear);
    bands.right = mean_level(raster, start + width - deep, start + clear, start + width, start + height - clear);
    bands.middle = mean_level(raster, start + clear + deep, start + clear + deep, start + width - clear - deep,
                              start + height - clear - deep);
    return bands;
}

void test_drawing() {
    const double scales[] = {1.0, 2.0};
    for (const double scale : scales) {
        const SurfaceMaterial sunk = rim_material(MaterialRimReliefMode::sunk, 8.0, 0.0);
        const PartRasterRequest sunk_request = request_for(sunk, Size{96.0, 64.0}, scale);
        require(material_primitive().accepts(sunk_request.parameters, sunk_request.target), "a sunk rim is accepted");
        const std::shared_ptr<PartRaster> sunk_raster = whole_bake(sunk_request);
        const Bands sunk_bands = bands_of(*sunk_raster, scale, 8.0);
        require(sunk_bands.middle == 160.0, "a rim leaves the middle the face's colour");
        require(sunk_bands.top < 160.0, "a sunk rim darkens its top band");
        require(sunk_bands.left < 160.0, "a sunk rim darkens its left band");
        require(sunk_bands.bottom > 160.0, "a sunk rim lightens its bottom band");
        require(sunk_bands.right > 160.0, "a sunk rim lightens its right band");
        // The edges facing the light take all of it, the far ones 0.7: the
        // top is shaded further than the bottom is lit, before rescaling.
        const SurfaceMaterial raised = rim_material(MaterialRimReliefMode::raised, 8.0, 0.0);
        const PartRasterRequest raised_request = request_for(raised, Size{96.0, 64.0}, scale);
        const std::shared_ptr<PartRaster> raised_raster = whole_bake(raised_request);
        const Bands raised_bands = bands_of(*raised_raster, scale, 8.0);
        require(raised_bands.top > 160.0 && raised_bands.left > 160.0, "a raised rim lightens its top and left");
        require(raised_bands.bottom < 160.0 && raised_bands.right < 160.0, "a raised rim darkens its bottom and right");
    }
    // Without its colours, the relief steps 12% in OKLab lightness from the
    // face either way: still darker above and lighter below.
    SurfaceMaterial plain = rim_material(MaterialRimReliefMode::sunk, 8.0, 0.0);
    (*plain.rim_relief).shade.reset();
    (*plain.rim_relief).light.reset();
    const std::shared_ptr<PartRaster> plain_raster = whole_bake(request_for(plain, Size{96.0, 64.0}, 1.0));
    const Bands plain_bands = bands_of(*plain_raster, 1.0, 8.0);
    require(plain_bands.top < 160.0 && plain_bands.bottom > 160.0, "the default colours keep the relief's sides");
}

// The press changes the light falling on the ground. The face and
// the damage extent stay put, at both integer and fractional scales.
void test_contact() {
    const SurfaceMaterial up = rim_material(MaterialRimReliefMode::outer_raised, 7.0, 4.0);
    const SurfaceMaterial down = rim_material(MaterialRimReliefMode::outer_sunk, 7.0, 4.0);
    const Insets reach{7.0, 7.0, 7.0, 7.0};
    require(surface_material_visual_outsets(up) == reach && surface_material_visual_outsets(down) == reach,
            "the entire contact band is invalidated in either state");
    for (const double scale : {1.0, 1.25, 1.5, 2.0, 3.0}) {
        const Size size{96.0, 64.0};
        const std::shared_ptr<PartRaster> raised = whole_bake(request_for(up, size, scale));
        const std::shared_ptr<PartRaster> pressed = whole_bake(request_for(down, size, scale));
        const std::uint32_t left = static_cast<std::uint32_t>(20.0 * scale);
        const std::uint32_t right = static_cast<std::uint32_t>(80.0 * scale);
        const std::uint32_t top = static_cast<std::uint32_t>(8.0 * scale);
        const std::uint32_t bottom = static_cast<std::uint32_t>(72.0 * scale);
        const double up_top = mean_level(*raised, left, 0U, right, top);
        const double up_bottom = mean_level(*raised, left, bottom, right, bottom + top);
        const double down_top = mean_level(*pressed, left, 0U, right, top);
        const double down_bottom = mean_level(*pressed, left, bottom, right, bottom + top);
        require(up_top > down_top && up_bottom < down_bottom && down_top > 0.0 && up_bottom > 0.0,
                "the outside light reverses and remains visible under pressure");
        require(mean_level(*raised, left, top, right, bottom) == 160.0 &&
                    mean_level(*pressed, left, top, right, bottom) == 160.0,
                "outside light leaves the interior untouched");
    }
}

// -- slicing ----------------------------------------------------------------------------

bool same_pixels(const PartRaster& left, const PartRaster& right) {
    if (!(left.extent() == right.extent())) return false;
    const std::span<const std::uint8_t> a = gui_forms::unchecked_view(left.pixels());
    const std::span<const std::uint8_t> b = gui_forms::unchecked_view(right.pixels());
    const bool same = a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size()) == 0;
    return same;
}

// The part assembled from its slices has the whole bake's bytes, and the
// rim slices on both axes wherever the part is long enough.
void test_slicing(MaterialRimReliefMode mode) {
    const double scales[] = {1.0, 1.5, 2.0, 3.0};
    const Size sizes[] = {Size{120.0, 80.0}, Size{332.0, 64.0}, Size{204.0, 204.0}};
    const MaterialDither dithers[] = {MaterialDither::none, MaterialDither::ordered};
    std::size_t sliced_both = 0U;
    for (const MaterialDither dither : dithers) {
        SurfaceMaterial material = rim_material(mode, 6.0, 4.0);
        material.dither = dither;
        for (const double scale : scales) {
            for (const Size size : sizes) {
                const PartRasterRequest request = request_for(material, size, scale);
                require(material_primitive().accepts(request.parameters, request.target), "the rim part is accepted");
                const PrimitiveSlicePlan plan =
                    material_primitive().slice_plan(request.parameters, request.target, request.extent);
                const bool across = plan.across.outcome == SliceAxisOutcome::sliced;
                const bool down = plan.down.outcome == SliceAxisOutcome::sliced;
                require(plan.across.outcome != SliceAxisOutcome::varies &&
                            plan.down.outcome != SliceAxisOutcome::varies,
                        "a rim relief never varies all along an axis");
                if (across && down) sliced_both = sliced_both + 1U;
                if (across) require(plan.across.period % 8U == 0U, "the slice keeps the lattice's period");
                EnginePartTable table{};
                const PartRasterResult assembled = table.raster_without_record(request, 1U);
                require(assembled.raster != nullptr, "the rim part is drawn");
                if (assembled.raster == nullptr) continue;
                const std::shared_ptr<PartRaster> whole = whole_bake(request);
                if (!same_pixels(*assembled.raster, *whole)) {
                    std::cerr << "  " << size.width << " x " << size.height << " at " << scale << '\n';
                    require(false, "the assembled rim part has the whole bake's bytes");
                }
            }
        }
    }
    require(sliced_both > 0U, "a rim part slices on both axes");
}

// A panel far past the budget baked whole is drawn from its nine-patch
// reference: accepted, sliced on both axes, and its reference within the
// budget.
void test_large_panel() {
    const SurfaceMaterial material = rim_material(MaterialRimReliefMode::sunk, 12.0, 6.0);
    const Size panel{1600.0, 1000.0};
    const double scale = 2.0;
    const PartRasterRequest request = request_for(material, panel, scale);
    const engine_primitives::BakeEffort whole =
        engine_primitives::material_bake_effort(material, request.target, engine_primitives::material_outset);
    require(engine_primitives::maximum_material_bake_effort < whole, "the panel baked whole is past the budget");
    require(material_primitive().accepts(request.parameters, request.target), "the large rim panel is not refused");
    const PrimitiveSlicePlan plan = material_primitive().slice_plan(request.parameters, request.target, request.extent);
    require(plan.across.outcome == SliceAxisOutcome::sliced && plan.down.outcome == SliceAxisOutcome::sliced,
            "the large rim panel slices on both axes");
    PrimitiveTarget reference = request.target;
    reference.logical_size = plan.reference_size;
    const engine_primitives::BakeEffort baked =
        engine_primitives::material_bake_effort(material, reference, engine_primitives::material_outset);
    require(baked <= engine_primitives::maximum_material_bake_effort, "its reference is within the budget");
    EnginePartTable table{};
    const PartRasterResult assembled = table.raster_without_record(request, 1U);
    require(assembled.raster != nullptr, "the large rim panel is drawn");
}

// -- a corner image ---------------------------------------------------------------------

// A `width` x `height` opaque image whose every pixel differs from its
// neighbours (premultiplied BGRA rows), so a slice taken from the wrong
// place of it shows.
std::vector<std::byte> corner_image_pixels(std::uint32_t width, std::uint32_t height) {
    std::vector<std::byte> pixels(static_cast<std::size_t>(width) * height * 4U);
    for (std::uint32_t row = 0U; row < height; ++row) {
        for (std::uint32_t column = 0U; column < width; ++column) {
            const std::size_t at = (static_cast<std::size_t>(row) * width + column) * 4U;
            pixels[at] = static_cast<std::byte>((column * 37U + row * 11U) & 0xffU);
            pixels[at + 1U] = static_cast<std::byte>((row * 53U + column * 5U) & 0xffU);
            pixels[at + 2U] = static_cast<std::byte>(200U);
            pixels[at + 3U] = static_cast<std::byte>(255U);
        }
    }
    return pixels;
}

// The rim material with image `image` (`pixels` its pixel size, one source
// pixel per logical unit) drawn once over its face, anchored at `anchor`
// of the room the box leaves and moved by `offset` logical units.
SurfaceMaterial corner_image_material(double band, double radius, ImageId image, Size pixels, Point anchor,
                                      Point offset) {
    SurfaceMaterial material = rim_material(MaterialRimReliefMode::sunk, band, radius);
    MaterialFillLayer light = MaterialFillLayer::tiled_image(image, pixels, 1.0);
    light.image_mode = MaterialImageMode::single;
    light.image_anchor = anchor;
    light.image_offset = offset;
    material.fills.push_back(light);
    require(valid_surface_material(material), "the corner image material is valid");
    return material;
}

// The whole bake with the image variants the request's fills need made
// and lent, as the engine lends them.
std::shared_ptr<PartRaster> whole_bake_with_images(const PartRasterRequest& request) {
    LentImageVariants lent{};
    std::array<ImageVariantRequest, maximum_image_variants> requests{};
    const std::size_t count = material_primitive().image_variants(request.parameters, request.target, requests);
    for (std::size_t index = 0U; index < count; ++index) {
        const ImageVariantRequest& asked = requests[index];
        lent.layers[asked.layer] = engine_primitives::make_image_variant(*request.target.images, asked);
        require(lent.layers[asked.layer] != nullptr, "the corner image's variant is made");
    }
    PartRasterRequest lending = request;
    lending.target.variants = &lent;
    std::shared_ptr<PartRaster> raster = whole_bake(lending);
    return raster;
}

// One placement of the corner image: its anchor and its offset.
struct CornerPlacement final {
    Point anchor{};
    Point offset{};
};

// A part with a corner image and a rim relief, at scales 1, 1.5, 2 and 3:
// neither axis varies, the image widens only the reach of the edges it is
// anchored to, and the part assembled from its slices has the whole bake's
// bytes, with the image drawn.
void test_corner_image_slicing() {
    ImageRegistry registry{};
    const std::uint32_t image_width = 24U;
    const std::uint32_t image_height = 16U;
    const std::vector<std::byte> pixels = corner_image_pixels(image_width, image_height);
    const ImageLoadResult loaded =
        registry.load_bgra32_premultiplied(image_width, image_height, std::uint64_t{image_width} * 4U, pixels);
    require(static_cast<bool>(loaded), "the corner image loads");
    if (!static_cast<bool>(loaded)) return;
    const Size image_size{static_cast<double>(image_width), static_cast<double>(image_height)};
    const double scales[] = {1.0, 1.5, 2.0, 3.0};
    const Size sizes[] = {Size{120.0, 80.0}, Size{332.0, 64.0}, Size{204.0, 204.0}};
    const MaterialDither dithers[] = {MaterialDither::none, MaterialDither::ordered};
    // Right and bottom, flush and moved 3 and 2 units in; then left and top,
    // moved in likewise.
    const CornerPlacement placements[] = {
        CornerPlacement{Point{1.0, 1.0}, Point{0.0, 0.0}},
        CornerPlacement{Point{1.0, 1.0}, Point{-3.0, -2.0}},
        CornerPlacement{Point{0.0, 0.0}, Point{3.0, 2.0}},
    };
    std::size_t sliced_both = 0U;
    for (const MaterialDither dither : dithers) {
        for (const CornerPlacement& placement : placements) {
            SurfaceMaterial material =
                corner_image_material(6.0, 4.0, loaded.image, image_size, placement.anchor, placement.offset);
            material.dither = dither;
            const bool at_end = placement.anchor.x == 1.0;
            for (const double scale : scales) {
                for (const Size size : sizes) {
                    PartRasterRequest request = request_for(material, size, scale);
                    request.target.images = &registry;
                    require(material_primitive().accepts(request.parameters, request.target),
                            "the corner image part is accepted");
                    const PrimitiveSlicePlan plan =
                        material_primitive().slice_plan(request.parameters, request.target, request.extent);
                    require(plan.across.outcome != SliceAxisOutcome::varies &&
                                plan.down.outcome != SliceAxisOutcome::varies,
                            "a corner image drawn once never varies all along an axis");
                    const bool across = plan.across.outcome == SliceAxisOutcome::sliced;
                    const bool down = plan.down.outcome == SliceAxisOutcome::sliced;
                    if (across && down) sliced_both = sliced_both + 1U;
                    // The image lies against one end: that end's band is the
                    // longer, the rim's alone at the other.
                    if (across) {
                        const bool longer = at_end ? plan.across.end > plan.across.start
                                                   : plan.across.start > plan.across.end;
                        require(longer, "the image widens only the reach of its own edge across");
                    }
                    if (down) {
                        const bool longer = at_end ? plan.down.end > plan.down.start : plan.down.start > plan.down.end;
                        require(longer, "the image widens only the reach of its own edge down");
                    }
                    EnginePartTable table{};
                    const PartRasterResult assembled = table.raster_without_record(request, 1U);
                    require(assembled.raster != nullptr, "the corner image part is drawn");
                    if (assembled.raster == nullptr) continue;
                    const std::shared_ptr<PartRaster> whole = whole_bake_with_images(request);
                    if (!same_pixels(*assembled.raster, *whole)) {
                        std::cerr << "  corner image, " << size.width << " x " << size.height << " at " << scale
                                  << ", anchor " << placement.anchor.x << '\n';
                        require(false, "the assembled corner image part has the whole bake's bytes");
                    }
                    // The image is drawn: at its middle, clear of the rim's
                    // band, the pixel takes the image's red (200, every
                    // pixel's) over the face's grey (160).
                    const double outset = engine_primitives::material_outset;
                    const double middle_x = at_end ? outset + size.width + placement.offset.x - 12.0
                                                   : outset + placement.offset.x + 12.0;
                    const double middle_y = at_end ? outset + size.height + placement.offset.y - 8.0
                                                   : outset + placement.offset.y + 8.0;
                    const std::uint32_t x = static_cast<std::uint32_t>(middle_x * scale);
                    const std::uint32_t y = static_cast<std::uint32_t>(middle_y * scale);
                    const std::size_t at =
                        static_cast<std::size_t>(y) * (*whole).row_bytes() + static_cast<std::size_t>(x) * 4U;
                    const std::uint8_t red = (*whole).pixels()[at + 2U];
                    require(red > 180U, "the corner image is drawn over the face");
                }
            }
        }
    }
    require(sliced_both > 0U, "a corner image part slices on both axes");
}

// A 1600 x 1000 panel at scale 2 with a corner image and a rim relief,
// far past the budget baked whole, is drawn from its nine-patch reference:
// accepted, sliced on both axes with the image in the trailing bands, and
// its reference within the budget.
void test_large_corner_image_panel() {
    ImageRegistry registry{};
    const std::uint32_t image_width = 48U;
    const std::uint32_t image_height = 32U;
    const std::vector<std::byte> pixels = corner_image_pixels(image_width, image_height);
    const ImageLoadResult loaded =
        registry.load_bgra32_premultiplied(image_width, image_height, std::uint64_t{image_width} * 4U, pixels);
    require(static_cast<bool>(loaded), "the large panel's corner image loads");
    if (!static_cast<bool>(loaded)) return;
    const Size image_size{static_cast<double>(image_width), static_cast<double>(image_height)};
    const SurfaceMaterial material =
        corner_image_material(12.0, 6.0, loaded.image, image_size, Point{1.0, 1.0}, Point{0.0, 0.0});
    const Size panel{1600.0, 1000.0};
    const double scale = 2.0;
    PartRasterRequest request = request_for(material, panel, scale);
    request.target.images = &registry;
    const engine_primitives::BakeEffort whole =
        engine_primitives::material_bake_effort(material, request.target, engine_primitives::material_outset);
    require(engine_primitives::maximum_material_bake_effort < whole,
            "the corner image panel baked whole is past the budget");
    require(material_primitive().accepts(request.parameters, request.target),
            "the large corner image panel is not refused");
    const PrimitiveSlicePlan plan = material_primitive().slice_plan(request.parameters, request.target, request.extent);
    require(plan.across.outcome == SliceAxisOutcome::sliced && plan.down.outcome == SliceAxisOutcome::sliced,
            "the large corner image panel slices on both axes");
    require(plan.across.end > plan.across.start && plan.down.end > plan.down.start,
            "its trailing bands hold the image");
    PrimitiveTarget reference = request.target;
    reference.logical_size = plan.reference_size;
    const engine_primitives::BakeEffort baked =
        engine_primitives::material_bake_effort(material, reference, engine_primitives::material_outset);
    require(baked <= engine_primitives::maximum_material_bake_effort, "the corner image panel's reference is within the budget");
    EnginePartTable table{};
    const PartRasterResult assembled = table.raster_without_record(request, 1U);
    require(assembled.raster != nullptr, "the large corner image panel is drawn");
}

} // namespace

int main() {
    test_lowering();
    test_refusals();
    test_drawing();
    test_contact();
    test_slicing(MaterialRimReliefMode::sunk);
    test_slicing(MaterialRimReliefMode::outer_raised);
    test_slicing(MaterialRimReliefMode::outer_sunk);
    test_large_panel();
    test_corner_image_slicing();
    test_large_corner_image_panel();
    if (failures > 0) {
        std::cerr << "gui_forms_engine_rim_relief_tests: " << failures << " failures\n";
        return 1;
    }
    return 0;
}
