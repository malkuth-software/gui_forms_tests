// Perceptual depth (owner, 2026-11-28 and 2026-11-29): the comfort text
// rule meets its targets on light and dark grounds; a seeded palette's
// relations all hold for seeds across the hue circle, neutrals and the
// extremes; the accent is kept apart from the resolved reserved gold; the
// lodestone theme builds with no diagnostics, light and dark, and its
// depth report names every layer.

#include "src/core/theme/contrast/theme_contrast.hpp"
#include "gui_forms/theme.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}

// The seeds the relations are held for: four historical palette colours,
// the default, the primaries and secondaries, golds near the reserved
// one, neutrals and the extremes.
constexpr std::array<Color, 16> seeds{{
    Color::rgba(0x92, 0x61, 0xb3), Color::rgba(0x82, 0xb3, 0x61), Color::rgba(0x35, 0x6b, 0x62),
    Color::rgba(0xff, 0xd2, 0x7a), Color::rgba(0x2f, 0x69, 0xbe), Color::rgba(0xd0, 0x40, 0x40),
    Color::rgba(0xff, 0xc0, 0x40), Color::rgba(0xf0, 0xb0, 0x60), Color::rgba(0x20, 0xa0, 0xa0),
    Color::rgba(0xff, 0x00, 0xff), Color::rgba(0xe0, 0xd0, 0x40), Color::rgba(0xc0, 0x80, 0x20),
    Color::rgba(0x80, 0x80, 0x80), Color::rgba(0x00, 0x00, 0x00), Color::rgba(0xff, 0xff, 0xff),
    Color::rgba(0x30, 0x55, 0xa1),
}};

// Only this pair was calibrated in the reading experiment. Preserve
// the measured input separately from the legacy generator's fit.
void reading_reference() {
    const Color ink = Color::rgba(0x82, 0xb3, 0x61);
    const Color ground = Color::rgba(0x11, 0x11, 0x11);
    const Color black = Color::rgba(0, 0, 0);
    const double ratio = detail::contrast_ratio(ink, ground);
    require(std::abs(ratio - 7.705924) < 0.00001, "Phosphor on the tested chat ground");
    require(std::abs(detail::contrast_ratio(ink, black) - 8.569819) < 0.00001,
            "pure black is a distinct palette comparison");
    const double separation = perceived_lightness(ink) - perceived_lightness(ground);
    require(std::abs(separation - 0.5283) < 0.0001, "the recorded pair in the legacy lightness scale");

    // Two trial red inks at matched relative luminance. Neither the
    // contrast ratio nor near() alone can distinguish the extra chroma.
    const Color vivid = Color::rgba(0xec, 0x8c, 0x76);
    const Color soft = Color::rgba(0xc9, 0x9b, 0x8f);
    require(std::abs(detail::contrast_ratio(vivid, ground) - ratio) < 0.02 &&
                std::abs(detail::contrast_ratio(soft, ground) - ratio) < 0.02,
            "the hue trials isolate chroma within 8-bit rounding");
    require(std::abs(perceived_lightness(vivid) - perceived_lightness(soft)) < 0.001 &&
                oklch_of(vivid).chroma > 1.8 * oklch_of(soft).chroma,
            "similar light output can carry very different colour");
}

void comfort_text_meets_its_targets() {
    const Color white = Color::rgba(255, 255, 255);
    const Color black = Color::rgba(0, 0, 0);
    for (const Color seed : seeds) {
        const Color on_white = comfortable_text_on(white, seed);
        const double light_ratio = detail::contrast_ratio(on_white, white);
        require(light_ratio >= 5.8, "text on white reaches the comfort target (about 6:1)");
        const Color on_black = comfortable_text_on(black, seed);
        require(detail::contrast_ratio(on_black, black) >= text_contrast_floor, "text on black meets the floor");
        require(detail::relative_luminance(on_black) <= dark_ground_text_luminance_limit + 0.02,
                "text on black is no brighter than green on black");
    }
    // Preserve the original pure-black fit for seeded themes.
    const Color green = Color::rgba(0x82, 0xb3, 0x61);
    const double distance = perceived_lightness(green) - perceived_lightness(black);
    require(distance > perceived_text_distance - 0.03 && distance < perceived_text_distance + 0.03,
            "the legacy generator retains its black-ground fit");
}

void every_relation_holds_for_every_seed() {
    std::size_t broken = 0U;
    for (const Color colour : seeds) {
        PerceptualSeed seed{};
        seed.accent = colour;
        for (const bool dark : {false, true}) {
            const PerceptualPalette palette = derive_perceptual_palette(seed, dark);
            std::vector<RelationRow> rows{};
            check_perceptual_relations(palette, rows);
            require(!rows.empty(), "a palette's relations are checked");
            for (const RelationRow& row : rows) {
                if (row.verdict == RelationVerdict::pass) continue;
                ++broken;
                std::cerr << colour_hex(colour) << (dark ? " dark " : " light ") << row.rule << ": " << row.subject
                          << " " << row.measured << " outside [" << row.minimum << ", " << row.maximum << "]\n";
            }
        }
    }
    require(broken == 0U, "every relation holds for every seed");
}

void the_accent_keeps_apart_from_the_gold() {
    PerceptualSeed seed{};
    seed.accent = seed.reserved_gold;
    const PerceptualPalette palette = derive_perceptual_palette(seed, true);
    require(palette.accent_moved_off_gold, "a seed equal to the gold moves off it");
    require(!(palette.accent == palette.gold), "the accent is never the gold");
}

void lodestone_builds_light_and_dark() {
    const PerceptualThemeBuild built = build_perceptual_theme(PerceptualSeed{});
    require(built.build.diagnostics.empty(), "lodestone's sheets compile with no diagnostics");
    require(built.build.theme != nullptr, "lodestone builds a theme");
    require((*built.build.theme).supports(ColourScheme::dark), "lodestone offers the dark scheme");
    for (const char* const layer : {"back", "surface", "raised", "overlay"}) {
        require(built.report.find(layer) != std::string::npos, "the depth report names every layer");
    }
    require(built.report.find("BROKEN") == std::string::npos, "the default seed breaks no relation");
    require(familiar_theme_named("lodestone").present(), "lodestone is a familiar theme");
    std::cout << built.report;
}

} // namespace

int main() {
    reading_reference();
    comfort_text_meets_its_targets();
    every_relation_holds_for_every_seed();
    the_accent_keeps_apart_from_the_gold();
    lodestone_builds_light_and_dark();
    std::cout << "perception: comfort, relations, gold and lodestone passed\n";
    return 0;
}
