// The LCD pane and the LCD needle gauge (owner, 2026-11-29;
// theme-perception/LCD-PANE.md), without a raster: the dot rule (a dot is
// lit where a glyph covers more than half of it), the dot buffer, the
// lamp's ceiling, the lamp's state machine (each mode, reduced motion, the
// three-flashes-a-second cap), the theme settings' defaults against the
// primitives', and the controls' properties, semantics and parts in a
// window. lcd_pane_raster_tests covers them in pixels; the generated
// property-family tests cover the capability cases.

#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/lcd_gauge.hpp"
#include "gui_forms/controls/lcd_pane.hpp"
#include "gui_forms/controls/lcd_values.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/engine/lcd_film/lcd_film.hpp"
#include "gui_forms/engine/primitive_registry/primitive_registry.hpp"
#include "gui_forms/event/delegate/delegate.hpp"
#include "gui_forms/event/subscription_token/subscription_token.hpp"
#include "gui_forms/semantics/types/semantic_types.hpp"
#include "gui_forms/window/presentation/presentation_types.hpp"
#include "gui_forms/window/window.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace gui_forms;

int failures = 0;

void require(bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << "gui_forms_lcd_pane_tests: " << message << '\n';
    ++failures;
}

bool near(double left, double right, double tolerance = 1e-9) {
    const bool close = std::fabs(left - right) <= tolerance;
    return close;
}

// -- the dot rule -----------------------------------------------------------------------------

void test_dot_rule() {
    require(!engine_lcd::lcd_dot_lit(0.5, 0.5), "a dot exactly half covered stays dark");
    require(engine_lcd::lcd_dot_lit(0.5001, 0.5), "a dot over half covered is lit");
    require(engine_lcd::lcd_dot_lit(1.0, 0.5) && !engine_lcd::lcd_dot_lit(0.0, 0.5), "full is lit, empty is dark");

    // Two dots of 4 x 4 samples: the first has 8 of 16 samples covered (a
    // mean of exactly a half), the second 9.
    constexpr std::uint32_t columns = 8U;
    constexpr std::uint32_t rows = 4U;
    std::vector<float> samples(columns * rows, 0.0F);
    for (std::uint32_t row = 0U; row < 2U; ++row) {
        for (std::uint32_t column = 0U; column < 4U; ++column) samples[row * columns + column] = 1.0F;
    }
    for (std::uint32_t row = 0U; row < 2U; ++row) {
        for (std::uint32_t column = 4U; column < 8U; ++column) samples[row * columns + column] = 1.0F;
    }
    samples[2U * columns + 4U] = 1.0F;
    engine_lcd::DotBuffer dots{};
    engine_lcd::rasterise_lcd_coverage(samples, columns, rows, 4U, 0.5, dots);
    require(dots.columns() == 2U && dots.rows() == 1U, "four samples a dot each way make a 2 x 1 grid");
    require(!dots.lit(0U, 0U), "a dot whose glyph covers exactly half stays dark (over-half rule)");
    require(dots.lit(1U, 0U), "a dot whose glyph covers more than half is lit");

    // Partial coverage averages: a grey of 0.6 over a whole dot lights it.
    std::vector<float> grey(16U, 0.6F);
    engine_lcd::rasterise_lcd_coverage(grey, 4U, 4U, 4U, 0.5, dots);
    require(dots.lit(0U, 0U), "coverage is the mean of the dot's samples");
    engine_lcd::rasterise_lcd_coverage(grey, 4U, 4U, 4U, 0.75, dots);
    require(!dots.lit(0U, 0U), "the theme's threshold decides");

    bool refused = false;
    try {
        engine_lcd::rasterise_lcd_coverage(grey, 4U, 4U, 0U, 0.5, dots);
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "zero samples a dot is refused");
    refused = false;
    try {
        engine_lcd::rasterise_lcd_coverage(grey, 8U, 8U, 4U, 0.5, dots);
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "fewer samples than the sizes say is refused");
}

void test_dot_buffer() {
    engine_lcd::DotBuffer dots(10U, 4U);
    require(dots.lit_count() == 0U, "a new grid is dark");
    dots.fill(8U, 2U, 5U, 5U, true);
    require(dots.lit_count() == 4U && dots.lit(9U, 3U), "a block is clipped to the grid");
    dots.set(40U, 40U, true);
    require(dots.lit_count() == 4U && !dots.lit(40U, 40U), "a dot outside the grid is nothing");
    engine_lcd::DotBuffer icon(3U, 3U);
    icon.set(1U, 1U, true);
    dots.merge(icon);
    require(dots.lit(1U, 1U) && dots.lit_count() == 5U, "merging lights the icon's dots over the grid");
    dots.clear();
    require(dots.lit_count() == 0U && dots.columns() == 10U, "clearing darkens and keeps the size");
    bool refused = false;
    try {
        engine_lcd::DotBuffer too_wide(engine_lcd::maximum_lcd_dot_side + 1U, 1U);
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "a grid past the bound is refused");
}

// -- the lamp ---------------------------------------------------------------------------------

void test_lamp_ceiling() {
    require(near(engine_lcd::lcd_backlight(1.0, 0.5), 0.5), "a full lamp reaches the ceiling");
    require(near(engine_lcd::lcd_backlight(0.5, 0.5), 0.25), "the level scales under the ceiling");
    require(near(engine_lcd::lcd_backlight(1.0, 0.9), engine_lcd::maximum_lcd_lamp_ceiling),
            "a theme's ceiling over half is held at half (never brighter)");
    require(near(engine_lcd::lcd_backlight(4.0, 0.5), 0.5), "a level over full is full");
    require(near(engine_lcd::lcd_backlight(std::nan(""), 0.5), 0.0), "a non-finite level is dark");
    require(near(engine_lcd::maximum_lcd_lamp_ceiling, 0.5), "the ceiling is the half level");
}

void test_lamp_state_machine() {
    const LcdLampTiming timing{};
    require(near(lcd_lamp_level(LcdBacklight::off, 3.0, false, timing), 0.0), "off is dark");
    require(near(lcd_lamp_level(LcdBacklight::on, 3.0, false, timing), 1.0), "on is lit");
    require(!lcd_lamp_changes(LcdBacklight::off, 0.0, false, timing) &&
                !lcd_lamp_changes(LcdBacklight::on, 0.0, false, timing),
            "off and on run no frames");

    // timed: held, then a smoothstep fade, then dark.
    require(near(lcd_lamp_level(LcdBacklight::timed, 0.0, false, timing), 1.0), "timed starts lit");
    require(near(lcd_lamp_level(LcdBacklight::timed, timing.timed_hold - 0.01, false, timing), 1.0),
            "timed holds for its hold");
    require(near(lcd_lamp_level(LcdBacklight::timed, timing.timed_hold + timing.timed_fade * 0.5, false, timing), 0.5),
            "timed is half lit half way through its fade");
    require(near(lcd_lamp_level(LcdBacklight::timed, timing.timed_hold + timing.timed_fade, false, timing), 0.0),
            "timed is dark once faded");
    require(lcd_lamp_changes(LcdBacklight::timed, timing.timed_hold + 0.1, false, timing) &&
                !lcd_lamp_changes(LcdBacklight::timed, timing.timed_hold + timing.timed_fade, false, timing),
            "timed runs frames until dark");
    require(near(lcd_lamp_level(LcdBacklight::timed, timing.timed_hold + 0.01, true, timing), 0.0),
            "under reduced motion timed goes dark without a fade");
    require(!lcd_lamp_changes(LcdBacklight::timed, timing.timed_hold, true, timing),
            "under reduced motion timed stops at its hold");

    // slow blink: lit at the start, dark half a period in; steady under
    // reduced motion.
    require(near(lcd_lamp_level(LcdBacklight::slow_blink, 0.0, false, timing), 1.0), "a blink starts lit");
    require(near(lcd_lamp_level(LcdBacklight::slow_blink, timing.blink_period * 0.5, false, timing), 0.0, 1e-9),
            "a blink is dark half a period in");
    require(near(lcd_lamp_level(LcdBacklight::slow_blink, timing.blink_period * 0.5, true, timing), 1.0) &&
                !lcd_lamp_changes(LcdBacklight::slow_blink, 1.0, true, timing),
            "under reduced motion a blink is steadily lit");
    LcdLampTiming quick = timing;
    quick.blink_period = 0.1;
    require(near(lcd_lamp_level(LcdBacklight::slow_blink, 0.05, false, quick),
                 lcd_lamp_level(LcdBacklight::slow_blink, 0.05, false, LcdLampTiming{1.0, 2.0, 6.0, 1.5})),
            "a blink is never quicker than the minimum period");

    // flash: a square wave, under three flashes a second whatever the
    // theme asks; steady under reduced motion.
    require(near(lcd_lamp_level(LcdBacklight::flash, 0.1, false, timing), 1.0) &&
                near(lcd_lamp_level(LcdBacklight::flash, 0.3, false, timing), 0.0),
            "a flash at 2 Hz is lit for its first quarter second and dark for its second");
    LcdLampTiming frantic = timing;
    frantic.flash_rate = 25.0;
    require(near(lcd_flash_rate(frantic), maximum_lcd_flash_rate) && maximum_lcd_flash_rate < 3.0,
            "the flash rate is held under three a second");
    int onsets = 0;
    double was = lcd_lamp_level(LcdBacklight::flash, 0.0, false, frantic);
    for (int step = 1; step <= 2000; ++step) {
        const double level = lcd_lamp_level(LcdBacklight::flash, static_cast<double>(step) * 0.0005, false, frantic);
        if (level > 0.5 && was <= 0.5) ++onsets;
        was = level;
    }
    require(onsets <= 3, "no more than three flashes start in any second");
    require(near(lcd_lamp_level(LcdBacklight::flash, 0.3, true, timing), 1.0) &&
                !lcd_lamp_changes(LcdBacklight::flash, 0.3, true, timing),
            "under reduced motion a flash is steadily lit");
    require(near(lcd_lamp_level(static_cast<LcdBacklight>(99), 0.0, false, timing), 0.0),
            "a mode outside the enumeration is dark");
    require(near(lcd_lamp_level(LcdBacklight::on, -5.0, false, timing), 1.0) &&
                near(lcd_lamp_level(LcdBacklight::slow_blink, std::nan(""), false, timing), 1.0),
            "negative and non-finite seconds read as the start");
}

// -- the theme's numbers ----------------------------------------------------------------------

void test_settings_defaults_match_the_primitives() {
    const PrimitiveRegistry& registry = builtin_primitive_registry();
    const EnginePrimitive* const film = registry.find("lcd_film");
    const EnginePrimitive* const ink = registry.find("lcd_ink");
    const EnginePrimitive* const glass = registry.find("lcd_glass");
    const EnginePrimitive* const needle = registry.find("lcd_needle");
    require(film != nullptr && ink != nullptr && glass != nullptr && needle != nullptr,
            "the four LCD primitives are registered");
    if (film == nullptr || ink == nullptr || glass == nullptr || needle == nullptr) return;

    engine_lcd::LcdFilmSettings film_settings{};
    film_settings.base = Color::rgba(0, 0, 0);
    require(engine_lcd::read_lcd_film_settings(film, default_parameters((*film).descriptor()), film_settings),
            "the film reads its primitive's block");
    require(film_settings == engine_lcd::LcdFilmSettings{}, "the film's defaults are its primitive's");
    require(film_settings.base == Color::rgba(184, 196, 175) && film_settings.lamp_colour == engine_lcd::aqua_lamp,
            "the backing is study 1's base and the lamp aqua");

    engine_lcd::LcdInkSettings ink_settings{};
    ink_settings.pitch = 9.0;
    require(engine_lcd::read_lcd_ink_settings(ink, default_parameters((*ink).descriptor()), ink_settings) &&
                ink_settings == engine_lcd::LcdInkSettings{},
            "the ink's defaults are its primitive's");
    require(ink_settings.ink == Color::rgba(19, 24, 22) && near(ink_settings.ink_opacity, 0.9) &&
                near(ink_settings.ghost, 0.03) && near(ink_settings.pitch * ink_settings.lit_share, 1.5),
            "the dots are rgb(19, 24, 22) at 90%, the lattice 3%, three lit and one gap at scale 2");

    engine_lcd::LcdGlassSettings glass_settings{};
    glass_settings.style = engine_lcd::LcdGlassStyle::none;
    require(engine_lcd::read_lcd_glass_settings(glass, default_parameters((*glass).descriptor()), glass_settings) &&
                glass_settings == engine_lcd::LcdGlassSettings{},
            "the glass's defaults are its primitive's");

    engine_lcd::LcdNeedleSettings needle_settings{};
    needle_settings.sweep = 10.0;
    require(engine_lcd::read_lcd_needle_settings(needle, default_parameters((*needle).descriptor()),
                                                 needle_settings) &&
                needle_settings == engine_lcd::LcdNeedleSettings{},
            "the needle's defaults are its primitive's");

    engine_lcd::LcdFilmSettings untouched{};
    require(!engine_lcd::read_lcd_film_settings(nullptr, PrimitiveParameterBlock{}, untouched) &&
                untouched == engine_lcd::LcdFilmSettings{},
            "without a primitive the defaults stay");
    require(!engine_lcd::read_lcd_film_settings(ink, default_parameters((*ink).descriptor()), untouched),
            "another primitive's block is not the film's");
}

void test_grid_shape() {
    const engine_lcd::LcdInkSettings ink{};
    const engine_lcd::LcdGridShape shape = engine_lcd::lcd_grid_shape(280.0, 56.0, ink);
    require(shape.columns == 133U && shape.rows == 21U, "a 280 x 56 pane holds 133 x 21 dots at pitch 2");
    require(shape.left >= ink.glass_margin && shape.top >= ink.glass_margin, "the grid sits inside the glass margin");
    const engine_lcd::LcdGridShape tiny = engine_lcd::lcd_grid_shape(10.0, 10.0, ink);
    require(tiny.columns == 0U && tiny.rows == 0U, "a pane smaller than its margins has no grid");
}

// -- the controls in a window -----------------------------------------------------------------

struct TextRecorder final {
    std::vector<std::string> seen{};
    std::vector<SubscriptionToken> tokens{};
    void text(const std::string& value) { seen.push_back(value); }
};

void test_pane_in_window() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("lcd.root"));
    std::shared_ptr<LcdPane> pane = make_control<LcdPane>(StableId("lcd.pane"));
    (*pane).set_requested_bounds(Rect{10.0, 10.0, 280.0, 56.0});
    (*root).add_child(pane);
    Window window(root, Size{320.0, 120.0});
    window.perform_layout();

    TextRecorder recorder{};
    recorder.tokens.push_back(
        (*pane).text_changed().subscribe(Delegate<const std::string&>::bind<TextRecorder, &TextRecorder::text>(recorder)));
    (*pane).text = std::string{"CALL 0412"};
    require(recorder.seen.size() == 1U && recorder.seen.front() == "CALL 0412", "a new text is raised once");
    (*pane).text = std::string{"CALL 0412"};
    require(recorder.seen.size() == 1U, "an equal text raises nothing");
    bool refused = false;
    try {
        (*pane).text = std::string{"\xff"};
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused && (*pane).text.read() == "CALL 0412", "text that is not UTF-8 is refused");
    refused = false;
    try {
        (*pane).backlight = static_cast<LcdBacklight>(9);
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused && (*pane).backlight.read() == LcdBacklight::off, "a lamp mode outside the enumeration is refused");

    SemanticDescriptor semantics = (*pane).semantic_descriptor();
    require(semantics.role == SemanticRole::static_text && semantics.value == "CALL 0412" &&
                semantics.name == "CALL 0412" && has_semantic_state(semantics.states, SemanticState::read_only),
            "assistive technology reads the text as the pane's value (and its name while it has none)");
    (*pane).accessible_name = std::string{"Pager"};
    semantics = (*pane).semantic_descriptor();
    require(semantics.name == "Pager" && semantics.value == "CALL 0412", "the accessible name names it");
    require(!(*pane).hit_test_local(Point{20.0, 20.0}), "the pane takes no pointer");

    const LcdPane::Parts parts = (*pane).parts();
    require(parts.backing.present && parts.dots.present && parts.glass.present, "the pane publishes its parts");
    const engine_lcd::LcdGridShape shape = (*pane).grid();
    require(shape.columns == 133U && shape.rows == 21U, "outside gui.material the grid takes the defaults");
    const Size natural = (*pane).measure(Size{1000.0, 1000.0});
    require(natural.width > 0.0 && natural.height > 0.0, "the pane has a natural size");

    engine_lcd::DotBuffer icon(shape.columns, shape.rows);
    icon.fill(2U, 18U, 20U, 2U, true);
    (*pane).set_icon_dots(icon);
    require((*pane).icon_dots() == icon, "the icon dots are kept");

    // The lamp: off is dark; on is lit, held at the ceiling.
    require(near((*pane).lamp_level(), 0.0) && !(*pane).animating(), "off is dark and still");
    (*pane).backlight = LcdBacklight::on;
    require(near((*pane).lamp_level(), 1.0) && near((*pane).shown_backlight(), 0.5) && !(*pane).animating(),
            "on is lit at the half level, with no frames");
    (*pane).backlight = LcdBacklight::slow_blink;
    require((*pane).animating() && near((*pane).lamp_level(), 1.0), "a blink runs its frames, starting lit");
    (*pane).backlight = LcdBacklight::timed;
    require((*pane).animating() && near((*pane).lamp_level(), 1.0), "a timed lamp lights and runs to its fade");

    PresentationSettings settings = window.presentation_settings();
    settings.reduced_motion = true;
    window.set_presentation_settings(settings);
    (*pane).backlight = LcdBacklight::flash;
    require(!(*pane).animating() && near((*pane).lamp_level(), 1.0),
            "under reduced motion a flash is steadily lit, with no frames");
    (*pane).backlight = LcdBacklight::slow_blink;
    require(!(*pane).animating() && near((*pane).lamp_level(), 1.0),
            "under reduced motion a blink is steadily lit, with no frames");
    settings.reduced_motion = false;
    window.set_presentation_settings(settings);
}

void test_gauge_in_window() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("lcd.gauge.root"));
    std::shared_ptr<LcdGauge> gauge = make_control<LcdGauge>(StableId("lcd.gauge"));
    (*gauge).set_requested_bounds(Rect{10.0, 10.0, 280.0, 165.0});
    (*root).add_child(gauge);
    Window window(root, Size{320.0, 200.0});
    window.perform_layout();
    (*gauge).set_range(0.0, 100.0);
    (*gauge).units = std::string{"kPa"};
    (*gauge).value = 47.0;
    const SemanticDescriptor semantics = (*gauge).semantic_descriptor();
    const double* const reading = semantics.numeric_value.value();
    const double* const lowest = semantics.minimum_value.value();
    const double* const highest = semantics.maximum_value.value();
    require(semantics.role == SemanticRole::meter && reading != nullptr && near(*reading, 47.0) &&
                lowest != nullptr && near(*lowest, 0.0) && highest != nullptr && near(*highest, 100.0),
            "the gauge's value is a range value (a meter from 0 to 100 at 47)");
    require(semantics.value == "47 kPa", "the value is read with its units");
    require(!(*gauge).hit_test_local(Point{50.0, 50.0}), "the gauge takes no pointer");
    const LcdGauge::Parts parts = (*gauge).parts();
    require(parts.face.present && parts.scale.present && parts.needle.present && parts.glass.present,
            "the gauge publishes its parts");
    (*gauge).value = 0.0;
    const double left = (*gauge).needle_angle();
    (*gauge).value = 100.0;
    const double right = (*gauge).needle_angle();
    require(left < 0.0 && right > 0.0 && near(left, -right, 1e-9), "the needle sweeps symmetrically about straight up");

    (*gauge).backlight = LcdBacklight::timed;
    require((*gauge).animating() && near((*gauge).lamp_level(), 1.0), "a timed gauge lights");
    (*gauge).backlight = LcdBacklight::on;
    require(near((*gauge).shown_backlight(), 0.5), "the gauge's lamp is held at the half level");
    bool refused = false;
    try {
        (*gauge).backlight = static_cast<LcdBacklight>(7);
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "the gauge refuses a lamp mode outside the enumeration");
}

} // namespace

// Glass C reads the bundled window light bilinearly, turned left for
// right. At the edge sizes (a single pixel, a single row or column, two by
// two, the bound's long side) every read stays inside the image and every
// light value is a finite share, whether the image is shipped or not
// (lcd_film.cpp add_scatter; the analyser's ArrayBound on its last column).
void test_scatter_glass_at_edge_sizes() {
    engine_lcd::LcdGlassSettings glass{};
    glass.style = engine_lcd::LcdGlassStyle::scatter;
    const std::uint32_t long_side = maximum_part_raster_side;
    const DeviceExtent extents[] = {{1U, 1U}, {1U, 9U}, {9U, 1U}, {2U, 2U}, {3U, 2U}, {long_side, 1U}, {1U, long_side}};
    for (const DeviceExtent extent : extents) {
        engine_lcd::LcdGlassPlanes planes{};
        engine_lcd::bake_lcd_glass(glass, extent, 1.0, 7U, planes);
        const std::size_t pixels = static_cast<std::size_t>(extent.width) * extent.height;
        require(planes.light.size() == pixels, "the scatter glass fills every pixel");
        for (const float value : planes.light) {
            require(std::isfinite(value) && value >= 0.0F && value <= 1.0F, "the scatter light is a finite share");
        }
    }
}

int main() {
    test_dot_rule();
    test_dot_buffer();
    test_lamp_ceiling();
    test_lamp_state_machine();
    test_settings_defaults_match_the_primitives();
    test_grid_shape();
    test_pane_in_window();
    test_gauge_in_window();
    test_scatter_glass_at_edge_sizes();
    if (failures != 0) return EXIT_FAILURE;
    std::cout << "gui_forms_lcd_pane_tests: all tests passed\n";
    return EXIT_SUCCESS;
}
