// Texture generators (owner, 2026-11-30: "lightweight, directly blitting
// ... compositionally no different than generating shadows"; avoid the
// "perceptual sabotage" of a wrong grain size and of periodicity;
// engine/part_generator/part_generator.hpp).
//
// The proof: the LCD film's grain is rendered over a large area at display
// scales 1, 1.5, 2 and 3, and
// - its autocorrelation shows no peak beyond the grain's own reach (a tiled
//   bitmap would show one near 1 at its period: a control case builds such
//   a tile and the same detector finds it);
// - its measured size (the correlation length, 1 + 2 Σ ρ(k)) is its logical
//   grain_size times the scale, or one pixel where that is finer, so the
//   grain keeps its physical size on every display.
// Then the capability in the part table: a generator's raster is kept per
// parameters, scale, size and the control's inputs; a new number, colour,
// content or scale draws it again and nothing else does; `moving` is not
// compared; while a control moves a number the part keeps a memo, whose
// raster is byte for byte the one drawn without it, compact (a few bytes a
// pixel), and the memo is let go once the part is painted at rest; and a
// shareable part at rest shares one raster with every identical request.
// Then the LCD controls' one raster (owner, 2026-11-30: "should be a lot
// more efficient than that"): a face drawn in one raster with its ink and
// glass, and a gauge's needle as a sprite over its box, match the four
// layers composited one by one within a few steps of a byte.

#include "gui_forms/engine.hpp"
#include "gui_forms/engine/lcd_film/lcd_film.hpp"
#include "gui_forms/engine/part_generator/part_generator.hpp"
#include "gui_forms/engine/part_table/engine_part_table.hpp"
#include "gui_forms/engine/primitive_registry/primitive_registry.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace gui_forms;

int failures = 0;

void require(bool condition, const std::string& message) {
    if (condition) return;
    ++failures;
    std::cerr << "FAIL: " << message << '\n';
}

// -- the proof --------------------------------------------------------------------------------

constexpr std::uint32_t proof_side = 512U;
constexpr std::array<double, 4> proof_scales{1.0, 1.5, 2.0, 3.0};
constexpr std::uint32_t proof_seed = 0x5eed1cdU;

// The film with its grain alone: no sheen, streak, mottle or pearl.
engine_lcd::LcdFilmSettings grain_only(double grain_size) {
    engine_lcd::LcdFilmSettings film{};
    film.sheen = 0.0;
    film.streak = 0.0;
    film.mottle = 0.0;
    film.pearl = 0.0;
    film.grain = 0.2;
    film.grain_size = grain_size;
    return film;
}

// The film's green plane over proof_side squared device pixels at `scale`,
// its mean taken away.
std::vector<double> centred_plane(const engine_lcd::LcdFilmSettings& film, double scale) {
    engine_lcd::LcdFilmPlanes planes{};
    engine_lcd::bake_lcd_film(film, DeviceExtent{proof_side, proof_side}, scale, proof_seed, planes);
    std::vector<double> values(planes.green.begin(), planes.green.end());
    double sum = 0.0;
    for (const double value : values) sum += value;
    const double mean = sum / static_cast<double>(values.size());
    for (double& value : values) value -= mean;
    return values;
}

double at(const std::vector<double>& plane, std::uint32_t line, std::uint32_t position, bool across) {
    const std::size_t index = across ? static_cast<std::size_t>(line) * proof_side + position
                                     : static_cast<std::size_t>(position) * proof_side + line;
    return plane[index];
}

// The normalised autocorrelation at `lag` along rows (`across`) or columns,
// over every `stride`th line.
double autocorrelation(const std::vector<double>& plane, std::uint32_t lag, bool across, std::uint32_t stride) {
    double product = 0.0;
    double energy = 0.0;
    std::size_t pairs = 0U;
    std::size_t samples = 0U;
    for (std::uint32_t line = 0U; line < proof_side; line += stride) {
        for (std::uint32_t position = 0U; position < proof_side; ++position) {
            const double here = at(plane, line, position, across);
            energy += here * here;
            ++samples;
            if (position + lag >= proof_side) continue;
            product += here * at(plane, line, position + lag, across);
            ++pairs;
        }
    }
    if (energy <= 0.0 || pairs == 0U) return 0.0;
    const double rho = (product / static_cast<double>(pairs)) / (energy / static_cast<double>(samples));
    return rho;
}

// The correlation length: 1 + 2 Σ ρ(k) over the grain's reach, in pixels.
double correlation_length(const std::vector<double>& plane, std::uint32_t reach, bool across) {
    double length = 1.0;
    for (std::uint32_t lag = 1U; lag <= reach; ++lag) length += 2.0 * autocorrelation(plane, lag, across, 1U);
    return length;
}

// The largest |ρ| at lags from `beyond` to `last`, either way.
double largest_beyond(const std::vector<double>& plane, std::uint32_t beyond, std::uint32_t last,
                      std::uint32_t stride, std::uint32_t& where) {
    double largest = 0.0;
    where = 0U;
    for (std::uint32_t lag = beyond; lag <= last; ++lag) {
        for (const bool across : {true, false}) {
            const double rho = std::abs(autocorrelation(plane, lag, across, stride));
            if (rho > largest) {
                largest = rho;
                where = lag;
            }
        }
    }
    return largest;
}

std::string describe(const char* what, double scale, double value, double expected) {
    std::ostringstream text;
    text << what << " at scale " << scale << ": " << value << " (expected " << expected << ")";
    return text.str();
}

void test_grain_size_per_scale() {
    for (const double grain_size : {0.5, 2.0}) {
        const engine_lcd::LcdFilmSettings film = grain_only(grain_size);
        for (const double scale : proof_scales) {
            const std::vector<double> plane = centred_plane(film, scale);
            const double expected = std::max(1.0, grain_size * scale);
            const std::uint32_t reach = static_cast<std::uint32_t>(std::ceil(3.0 * expected)) + 2U;
            const double across = correlation_length(plane, reach, true);
            const double down = correlation_length(plane, reach, false);
            // A cell a whole number of pixels measures its own size; a
            // fractional one (1.5) a little more, as a pixel straddling
            // two cells is part of both.
            require(across / expected > 0.8 && across / expected < 1.3,
                    describe("the grain's measured size across, in pixels,", scale, across, expected));
            require(down / expected > 0.8 && down / expected < 1.3,
                    describe("the grain's measured size down, in pixels,", scale, down, expected));
        }
    }
    // The grain's logical size holds across scales: two units are two
    // units at 1, 1.5, 2 and 3.
    const engine_lcd::LcdFilmSettings coarse = grain_only(2.0);
    const double at_one = correlation_length(centred_plane(coarse, 1.0), 8U, true);
    const double at_three = correlation_length(centred_plane(coarse, 3.0), 20U, true);
    require(std::abs(at_three / at_one - 3.0) < 0.6, describe("the grain's size at 3 over its size at 1", 3.0,
                                                              at_three / at_one, 3.0));
}

void test_no_repeat() {
    for (const double scale : proof_scales) {
        // The grain alone: nothing past three cells.
        const engine_lcd::LcdFilmSettings grain = grain_only(2.0);
        const std::vector<double> grain_plane = centred_plane(grain, scale);
        const std::uint32_t grain_reach = static_cast<std::uint32_t>(std::ceil(3.0 * 2.0 * scale)) + 4U;
        std::uint32_t where = 0U;
        const double grain_peak = largest_beyond(grain_plane, grain_reach, 255U, 8U, where);
        require(grain_peak < 0.08, describe("the grain's largest correlation past its reach", scale, grain_peak, 0.0));
        // The study's film as drawn (its sheen aside, a slope over the
        // whole pane): grain, streak and mottle. Its mottle's cells are
        // large, so its noise floor is higher; a repeat would stand near 1.
        engine_lcd::LcdFilmSettings film{};
        film.sheen = 0.0;
        const std::vector<double> film_plane = centred_plane(film, scale);
        const double mottle_reach = 4.0 * film.mottle_cell * scale + film.streak_run * scale;
        const std::uint32_t film_reach = static_cast<std::uint32_t>(std::ceil(mottle_reach)) + 4U;
        const double film_peak = largest_beyond(film_plane, film_reach, 255U, 4U, where);
        require(film_peak < 0.3, describe("the film's largest correlation past its mottle", scale, film_peak, 0.0));
    }
    // The detector finds a tile: the same grain copied from a 64-pixel
    // square shows its period.
    const std::vector<double> source = centred_plane(grain_only(0.5), 2.0);
    std::vector<double> tiled(source.size(), 0.0);
    for (std::uint32_t y = 0U; y < proof_side; ++y) {
        for (std::uint32_t x = 0U; x < proof_side; ++x) {
            tiled[static_cast<std::size_t>(y) * proof_side + x] =
                source[static_cast<std::size_t>(y % 64U) * proof_side + (x % 64U)];
        }
    }
    std::uint32_t where = 0U;
    const double tile_peak = largest_beyond(tiled, 8U, 255U, 8U, where);
    require(tile_peak > 0.9 && where % 64U == 0U, "the detector finds a tiled bitmap's period");
}

// -- the capability in the part table ---------------------------------------------------------

const EnginePrimitive& builtin(const char* name) {
    const EnginePrimitive* const primitive = builtin_primitive_registry().find(name);
    if (primitive == nullptr) {
        std::cerr << "FAIL: " << name << " is registered\n";
        std::exit(1);
    }
    return *primitive;
}

PartRasterRequest film_request(const PartGeneratorInputs& inputs, Size logical, double scale) {
    const EnginePrimitive& film = builtin("lcd_film");
    PartRasterRequest request{};
    request.primitive = &film;
    request.parameters = default_parameters(film.descriptor());
    request.target = PrimitiveTarget{logical, DeviceScale{scale}, {}};
    request.target.generator = &inputs;
    request.extent = DeviceExtent{static_cast<std::uint32_t>(logical.width * scale),
                                  static_cast<std::uint32_t>(logical.height * scale)};
    return request;
}

PartGeneratorInputs lamp_at(double backlight) {
    PartGeneratorInputs inputs{};
    inputs.numbers[engine_lcd::lcd_backlight_input] = backlight;
    inputs.numbers[engine_lcd::lcd_ceiling_input] = engine_lcd::maximum_lcd_lamp_ceiling;
    inputs.numbers[engine_lcd::lcd_seed_input] = 77.0;
    inputs.number_count = 4U;
    inputs.colour.set(engine_lcd::aqua_lamp);
    return inputs;
}

std::vector<std::uint8_t> bytes_of(const PartRasterResult& result) {
    if (!result.raster) return {};
    std::vector<std::uint8_t> bytes((*result.raster).pixels().begin(), (*result.raster).pixels().end());
    return bytes;
}

void test_same_generator_inputs() {
    const PartGeneratorInputs dark = lamp_at(0.0);
    PartGeneratorInputs moving = dark;
    moving.moving = true;
    require(same_generator_inputs(dark, moving), "moving is not compared");
    require(!same_generator_inputs(dark, lamp_at(0.25)), "a new number is another raster");
    PartGeneratorInputs green = dark;
    green.colour.set(engine_lcd::green_lamp);
    require(!same_generator_inputs(dark, green), "a new colour is another raster");
    engine_lcd::DotBuffer dots(8U, 4U);
    dots.set(1U, 1U, true);
    PartGeneratorInputs first = dark;
    first.content = std::make_shared<const engine_lcd::LcdDotContent>(dots);
    PartGeneratorInputs equal = dark;
    equal.content = std::make_shared<const engine_lcd::LcdDotContent>(dots);
    require(same_generator_inputs(first, equal), "equal contents are one raster, whatever their objects");
    dots.set(2U, 1U, true);
    PartGeneratorInputs other = dark;
    other.content = std::make_shared<const engine_lcd::LcdDotContent>(dots);
    require(!same_generator_inputs(first, other), "a new content is another raster");
    require(!same_generator_inputs(first, dark), "content and none differ");
    // A gauge's scale ink: its mask must be its extent's size, and a mask
    // is never a pane's dots.
    bool refused = false;
    try {
        static_cast<void>(engine_lcd::LcdInkMaskContent(DeviceExtent{4U, 2U}, std::vector<float>(7U, 0.0F)));
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "a scale mask of the wrong size is refused");
    PartGeneratorInputs scale_ink = dark;
    scale_ink.content =
        std::make_shared<const engine_lcd::LcdInkMaskContent>(DeviceExtent{4U, 2U}, std::vector<float>(8U, 0.5F));
    require(!same_generator_inputs(first, scale_ink), "contents of two kinds differ");
    require(dark.number_or(engine_lcd::lcd_value_input, 0.5) == 0.0 &&
                PartGeneratorInputs{}.number_or(engine_lcd::lcd_value_input, 0.5) == 0.5,
            "a number past number_count reads the generator's default");
}

void test_retained_per_inputs() {
    EnginePartTable table{};
    const PartRecordHandle backing = table.acquire("lcd_pane", PartKey{"backing", {}, {}}).handle;
    constexpr Size pane{60.0, 24.0};
    const PartGeneratorInputs dark = lamp_at(0.0);
    const PartRasterResult first = table.raster_for(backing, film_request(dark, pane, 2.0), 1U);
    require(first.raster != nullptr && first.status == PartRasterStatus::new_storage, "the film is drawn once");
    const std::vector<std::uint8_t> drawn = bytes_of(first);
    const PartGeneratorInputs same = lamp_at(0.0);
    require(table.raster_for(backing, film_request(same, pane, 2.0), 2U).status == PartRasterStatus::cached,
            "the same inputs, in another object, keep the raster: nothing bakes per frame");
    const std::uint64_t bakes = table.cache_statistics().bakes;
    for (std::uint64_t frame = 3U; frame < 13U; ++frame) {
        static_cast<void>(table.raster_for(backing, film_request(same, pane, 2.0), frame));
    }
    require(table.cache_statistics().bakes == bakes, "ten unchanged frames bake nothing");

    const PartGeneratorInputs lit = lamp_at(0.5);
    const PartRasterResult lit_result = table.raster_for(backing, film_request(lit, pane, 2.0), 20U);
    require(lit_result.status != PartRasterStatus::cached && table.cache_statistics().bakes == bakes + 1U,
            "a new backlight draws the film again");
    const std::vector<std::uint8_t> lit_bytes = bytes_of(lit_result);
    require(lit_bytes.size() == drawn.size() && lit_bytes != drawn, "the lamp changes the film");
    // The lamp adds light: the lit film is brighter on the whole.
    std::uint64_t dark_sum = 0U;
    std::uint64_t lit_sum = 0U;
    for (std::size_t index = 0U; index < drawn.size() && index < lit_bytes.size(); ++index) {
        dark_sum += drawn[index];
        lit_sum += lit_bytes[index];
    }
    require(lit_sum > dark_sum, "the lamp adds light on the film");

    const PartRasterResult scaled = table.raster_for(backing, film_request(lit, pane, 3.0), 21U);
    require(scaled.status != PartRasterStatus::cached && scaled.raster != nullptr &&
                (*scaled.raster).extent().width == 180U,
            "a new display scale draws the film again at that scale's device pixels");

    // Returning to the first inputs draws exactly the first bytes: the
    // generator is a function of its inputs alone.
    const PartRasterResult again = table.raster_for(backing, film_request(dark, pane, 2.0), 22U);
    require(bytes_of(again) == drawn, "the same inputs draw the same bytes");
}

void test_memo_while_moving() {
    EnginePartTable table{};
    const PartRecordHandle backing = table.acquire("lcd_pane", PartKey{"backing", {}, {}}).handle;
    const PartRecordHandle reference = table.acquire("lcd_pane", PartKey{"reference", {}, {}}).handle;
    constexpr Size pane{48.0, 20.0};
    // At rest: no memo.
    const PartGeneratorInputs rest = lamp_at(0.1);
    static_cast<void>(table.raster_for(backing, film_request(rest, pane, 1.5), 1U));
    const EnginePartRecord* record = table.record(backing);
    require(record != nullptr && !(*record).generator_memo, "a part at rest keeps no memo");
    // A fade: each step combines the kept planes, byte for byte the raster
    // drawn at rest for the same level.
    for (std::uint64_t step = 1U; step <= 4U; ++step) {
        PartGeneratorInputs fading = lamp_at(0.1 * static_cast<double>(step + 1U));
        fading.moving = true;
        const PartRasterResult moved = table.raster_for(backing, film_request(fading, pane, 1.5), step + 1U);
        record = table.record(backing);
        require(record != nullptr && (*record).generator_memo != nullptr, "a moving part keeps a memo");
        const PartGeneratorInputs still = lamp_at(0.1 * static_cast<double>(step + 1U));
        const PartRasterResult drawn = table.raster_for(reference, film_request(still, pane, 1.5), step + 1U);
        require(bytes_of(moved) == bytes_of(drawn), "a step from the memo draws what a bake at rest draws");
    }
    // The fade ends: painted at rest, the memo is let go.
    const PartGeneratorInputs ended = lamp_at(0.5);
    static_cast<void>(table.raster_for(backing, film_request(ended, pane, 1.5), 10U));
    record = table.record(backing);
    require(record != nullptr && !(*record).generator_memo, "painted at rest, the part lets its memo go");
}

void test_ink_content() {
    EnginePartTable table{};
    const PartRecordHandle dots = table.acquire("lcd_pane", PartKey{"dots", {}, {}}).handle;
    const EnginePrimitive& ink = builtin("lcd_ink");
    constexpr Size pane{60.0, 30.0};
    const engine_lcd::LcdGridShape shape = engine_lcd::lcd_grid_shape(pane.width, pane.height, engine_lcd::LcdInkSettings{});
    engine_lcd::DotBuffer lit(shape.columns, shape.rows);
    PartGeneratorInputs empty = lamp_at(0.0);
    empty.content = std::make_shared<const engine_lcd::LcdDotContent>(lit);
    PartRasterRequest request{};
    request.primitive = &ink;
    request.parameters = default_parameters(ink.descriptor());
    request.target = PrimitiveTarget{pane, DeviceScale{2.0}, {}};
    request.extent = DeviceExtent{120U, 60U};
    request.target.generator = &empty;
    const std::vector<std::uint8_t> lattice = bytes_of(table.raster_for(dots, request, 1U));
    lit.fill(0U, 0U, 4U, 4U, true);
    PartGeneratorInputs shown = lamp_at(0.0);
    shown.content = std::make_shared<const engine_lcd::LcdDotContent>(lit);
    request.target.generator = &shown;
    const PartRasterResult with_dots = table.raster_for(dots, request, 2U);
    require(with_dots.status != PartRasterStatus::cached, "new dots draw the ink again");
    const std::vector<std::uint8_t> inked = bytes_of(with_dots);
    require(inked.size() == lattice.size() && inked != lattice, "the dots are drawn through the content");
    // The lit dots are nearly opaque; the lattice alone barely darkens.
    const engine_lcd::LcdInkSettings settings{};
    const std::size_t dot_x = static_cast<std::size_t>(std::lround((shape.left + 0.5) * 2.0));
    const std::size_t dot_y = static_cast<std::size_t>(std::lround((shape.top + 0.5) * 2.0));
    const std::size_t alpha_at = (dot_y * 120U + dot_x) * 4U + 3U;
    require(inked[alpha_at] > 200U && lattice[alpha_at] < 40U && settings.ink_opacity > 0.8,
            "a lit dot covers the film; the ghost lattice only darkens it");
}

// -- compact memos and shared rasters ---------------------------------------------------------

void test_memo_is_compact() {
    EnginePartTable table{};
    const PartRecordHandle backing = table.acquire("lcd_pane", PartKey{"backing", {}, {}}).handle;
    constexpr Size pane{60.0, 24.0};
    PartGeneratorInputs fading = lamp_at(0.2);
    fading.moving = true;
    static_cast<void>(table.raster_for(backing, film_request(fading, pane, 2.0), 1U));
    const EnginePartRecord* const record = table.record(backing);
    require(record != nullptr && (*record).generator_memo != nullptr, "a moving film keeps a memo");
    if (record == nullptr || !(*record).generator_memo) return;
    // 120 x 48 device pixels: the film's colour three bytes, the lamp's
    // field two, a row of zeros and the bezel's few entries; never a float
    // plane per term (16 bytes a pixel and more).
    const std::size_t pixels = 120U * 48U;
    const std::size_t held = (*(*record).generator_memo).held_bytes();
    require(held >= pixels * 5U && held <= pixels * 6U + 1024U, "the film's memo keeps five bytes a pixel");
}

void test_shared_at_rest() {
    EnginePartTable table{};
    const PartRecordHandle first = table.acquire("lcd_pane", PartKey{"backing", {}, {}}).handle;
    const PartRecordHandle second = table.acquire("lcd_pane_2", PartKey{"backing", {}, {}}).handle;
    constexpr Size pane{40.0, 20.0};
    // Moving, a part draws into its own raster and keeps a memo.
    PartGeneratorInputs moving = lamp_at(0.3);
    moving.shareable = true;
    moving.moving = true;
    static_cast<void>(table.raster_for(first, film_request(moving, pane, 2.0), 1U));
    const EnginePartRecord* record = table.record(first);
    require(record != nullptr && (*record).generator_memo != nullptr, "a moving shareable part keeps its memo");
    // At rest, shareable: one raster for both parts, and the memo let go.
    PartGeneratorInputs rest = lamp_at(0.3);
    rest.shareable = true;
    PartRasterRequest shared = film_request(rest, pane, 2.0);
    shared.shared = true;
    const PartRasterResult one = table.raster_for(first, shared, 2U);
    const PartRasterResult other = table.raster_for(second, shared, 2U);
    record = table.record(first);
    require(one.raster != nullptr && one.raster == other.raster, "two identical parts at rest share one raster");
    require(table.cache_statistics().shared_rasters == 1U, "the shared raster is held once");
    require(record != nullptr && !(*record).generator_memo, "at rest the shared part lets its memo go");
    require(!same_generator_inputs(rest, lamp_at(0.3)), "sharing is compared");
}

// -- the LCD controls' one raster ------------------------------------------------------------

PartRasterRequest generator_request(const char* name, const PartGeneratorInputs& inputs, Size logical, double scale,
                                    DeviceExtent extent) {
    const EnginePrimitive& primitive = builtin(name);
    PartRasterRequest request{};
    request.primitive = &primitive;
    request.parameters = default_parameters(primitive.descriptor());
    request.target = PrimitiveTarget{logical, DeviceScale{scale}, {}};
    request.target.generator = &inputs;
    request.extent = extent;
    return request;
}

std::vector<std::uint8_t> drawn(EnginePartTable& table, const PartRasterRequest& request) {
    const PartRasterResult result = table.raster_without_record(request, 1U);
    require(result.raster != nullptr, std::string("the generator draws: ") + std::string((*request.primitive).descriptor().name));
    return bytes_of(result);
}

// `over` (premultiplied, `over_width` x `over_height`) composited
// source-over onto `under` (`under_width` wide) with its corner at
// (left, top), in place.
void composite_over(std::vector<std::uint8_t>& under, std::size_t under_width, const std::vector<std::uint8_t>& over,
                    std::size_t over_width, std::size_t over_height, std::size_t left, std::size_t top) {
    for (std::size_t y = 0U; y < over_height; ++y) {
        for (std::size_t x = 0U; x < over_width; ++x) {
            const std::size_t from = (y * over_width + x) * 4U;
            const std::size_t to = ((y + top) * under_width + x + left) * 4U;
            if (from + 3U >= over.size() || to + 3U >= under.size()) continue;
            const double keep = 1.0 - static_cast<double>(over[from + 3U]) / 255.0;
            for (std::size_t channel = 0U; channel < 4U; ++channel) {
                const double value = static_cast<double>(over[from + channel]) +
                                     static_cast<double>(under[to + channel]) * keep;
                under[to + channel] = static_cast<std::uint8_t>(std::clamp(std::lround(value), 0L, 255L));
            }
        }
    }
}

// The largest difference of any channel, and the mean.
struct Difference final {
    int largest{};
    double mean{};
};

Difference difference(const std::vector<std::uint8_t>& left, const std::vector<std::uint8_t>& right) {
    Difference found{};
    if (left.size() != right.size() || left.empty()) {
        found.largest = 255;
        return found;
    }
    double total = 0.0;
    for (std::size_t index = 0U; index < left.size(); ++index) {
        const int step = std::abs(static_cast<int>(left[index]) - static_cast<int>(right[index]));
        found.largest = std::max(found.largest, step);
        total += static_cast<double>(step);
    }
    found.mean = total / static_cast<double>(left.size());
    return found;
}

std::string described(const char* what, const Difference& found) {
    std::ostringstream text;
    text << what << ": largest step " << found.largest << ", mean " << found.mean;
    return text.str();
}

void test_pane_face_matches_layers() {
    EnginePartTable table{};
    constexpr Size pane{60.0, 30.0};
    constexpr double scale = 2.0;
    const DeviceExtent extent{120U, 60U};
    const engine_lcd::LcdInkSettings ink{};
    const engine_lcd::LcdGlassSettings glass{};
    const engine_lcd::LcdGridShape shape = engine_lcd::lcd_grid_shape(pane.width, pane.height, ink);
    engine_lcd::DotBuffer lit(shape.columns, shape.rows);
    lit.fill(1U, 1U, 5U, 7U, true);
    lit.fill(9U, 2U, 3U, 3U, true);
    const std::shared_ptr<const engine_lcd::LcdDotContent> dots = std::make_shared<const engine_lcd::LcdDotContent>(lit);
    const PartGeneratorInputs lamp = lamp_at(0.3);
    PartGeneratorInputs dot_inputs = lamp;
    dot_inputs.content = dots;
    // The four layers (three for a pane), one by one.
    std::vector<std::uint8_t> layered = drawn(table, generator_request("lcd_film", lamp, pane, scale, extent));
    composite_over(layered, extent.width, drawn(table, generator_request("lcd_ink", dot_inputs, pane, scale, extent)),
                   extent.width, extent.height, 0U, 0U);
    composite_over(layered, extent.width, drawn(table, generator_request("lcd_glass", lamp, pane, scale, extent)),
                   extent.width, extent.height, 0U, 0U);
    // The one raster.
    PartGeneratorInputs face_inputs = lamp;
    face_inputs.content = std::make_shared<const engine_lcd::LcdStackContent>(ink, glass, dots);
    const std::vector<std::uint8_t> face = drawn(table, generator_request("lcd_film", face_inputs, pane, scale, extent));
    const Difference found = difference(face, layered);
    require(found.largest <= 4 && found.mean < 0.75, described("the pane's one raster matches its layers", found));
}

void test_gauge_face_and_sprite_match_layers() {
    EnginePartTable table{};
    constexpr Size gauge{140.0, 83.0};
    constexpr double scale = 2.0;
    const DeviceExtent extent{280U, 166U};
    const engine_lcd::LcdInkSettings ink{};
    const engine_lcd::LcdGlassSettings glass{};
    const engine_lcd::LcdNeedleSettings needle{};
    // A scale: a band of ink round the pivot, its edges half covered.
    const engine_lcd::LcdGaugeGeometry geometry = engine_lcd::lcd_gauge_geometry(extent, needle.sweep);
    std::vector<float> mask(static_cast<std::size_t>(extent.width) * extent.height, 0.0F);
    for (std::uint32_t y = 0U; y < extent.height; ++y) {
        for (std::uint32_t x = 0U; x < extent.width; ++x) {
            const double reach = std::hypot(static_cast<double>(x) + 0.5 - geometry.pivot_x,
                                            static_cast<double>(y) + 0.5 - geometry.pivot_y);
            const double inside = geometry.radius - reach;
            // Coverage a byte holds exactly (the ink keeps a byte a pixel,
            // as fill_mask reads it back): full, and 128 of 255 for the half.
            const float full = 255.0F * (1.0F / 255.0F);
            const float half = 128.0F * (1.0F / 255.0F);
            const float coverage = inside >= 0.0 && inside < 3.0 ? full : (inside >= 3.0 && inside < 4.0 ? half : 0.0F);
            mask[static_cast<std::size_t>(y) * extent.width + x] = coverage;
        }
    }
    const std::shared_ptr<const engine_lcd::LcdInkMaskContent> scale_ink =
        std::make_shared<const engine_lcd::LcdInkMaskContent>(extent, mask);
    const engine_lcd::LcdPixelBox ink_box = (*scale_ink).box();
    require(ink_box.width > 0U && ink_box.width < extent.width && ink_box.height < extent.height &&
                (*scale_ink).held_bytes() < mask.size(),
            "the scale's ink is kept as bytes inside its box");
    std::vector<float> round_trip{};
    (*scale_ink).fill_mask(round_trip);
    require(round_trip == mask, "the scale's ink keeps its bytes exactly");
    constexpr double ratio = 0.3;
    PartGeneratorInputs lamp = lamp_at(0.2);
    lamp.numbers[engine_lcd::lcd_value_input] = ratio;
    PartGeneratorInputs ink_inputs = lamp;
    ink_inputs.content = scale_ink;
    // The four layers, one by one.
    std::vector<std::uint8_t> layered = drawn(table, generator_request("lcd_film", lamp, gauge, scale, extent));
    composite_over(layered, extent.width, drawn(table, generator_request("lcd_ink", ink_inputs, gauge, scale, extent)),
                   extent.width, extent.height, 0U, 0U);
    composite_over(layered, extent.width, drawn(table, generator_request("lcd_needle", lamp, gauge, scale, extent)),
                   extent.width, extent.height, 0U, 0U);
    composite_over(layered, extent.width, drawn(table, generator_request("lcd_glass", lamp, gauge, scale, extent)),
                   extent.width, extent.height, 0U, 0U);
    // The face in one raster, and the needle's sprite over its box.
    PartGeneratorInputs face_inputs = lamp;
    face_inputs.content = std::make_shared<const engine_lcd::LcdStackContent>(ink, glass, scale_ink);
    std::vector<std::uint8_t> face = drawn(table, generator_request("lcd_film", face_inputs, gauge, scale, extent));
    const engine_lcd::LcdPixelBox box = engine_lcd::lcd_needle_box(needle, geometry, ratio, extent);
    const std::size_t box_pixels = static_cast<std::size_t>(box.width) * box.height;
    require(box.width > 0U && box_pixels * 4U < static_cast<std::size_t>(extent.width) * extent.height,
            "the needle's box is a small part of the face");
    PartGeneratorInputs sprite_inputs = lamp;
    sprite_inputs.content = std::make_shared<const engine_lcd::LcdNeedlePlacement>(extent, box.left, box.top, glass);
    const Size sprite_size{static_cast<double>(box.width) / scale, static_cast<double>(box.height) / scale};
    const std::vector<std::uint8_t> sprite = drawn(
        table, generator_request("lcd_needle", sprite_inputs, sprite_size, scale, DeviceExtent{box.width, box.height}));
    composite_over(face, extent.width, sprite, box.width, box.height, box.left, box.top);
    const Difference found = difference(face, layered);
    require(found.largest <= 4 && found.mean < 0.75,
            described("the gauge's face and needle sprite match its four layers", found));
}

} // namespace

int main() {
    test_grain_size_per_scale();
    test_no_repeat();
    test_same_generator_inputs();
    test_retained_per_inputs();
    test_memo_while_moving();
    test_ink_content();
    test_memo_is_compact();
    test_shared_at_rest();
    test_pane_face_matches_layers();
    test_gauge_face_and_sprite_match_layers();
    if (failures != 0) {
        std::cerr << failures << " texture generator check(s) failed\n";
        return 1;
    }
    std::cout << "texture generator tests passed\n";
    return 0;
}
