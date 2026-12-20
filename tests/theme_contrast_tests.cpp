// The contrast report (stage T4 phase 1; design language 5.7): the WCAG
// arithmetic, compositing, which pairs are gated for which family and
// state, and the report of the built-in theme. With
// GUI_FORMS_CONTRAST_REPORT=<path> it writes the built-in theme's report as
// tab-separated rows there, for the stage record.

#include "src/core/theme/contrast/theme_contrast.hpp"
#include "support/theme_definition_heap.hpp"
#include "gui_forms/theme.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {
using namespace gui_forms;
using gui_forms::detail::ContrastBlend;
using gui_forms::detail::ContrastCounts;
using gui_forms::detail::ContrastPair;
using gui_forms::detail::ContrastRow;
using gui_forms::detail::ContrastVerdict;

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}

bool near(double value, double expected, double tolerance) {
    return std::abs(value - expected) <= tolerance;
}

void wcag_arithmetic() {
    const Color black = Color::rgba(0, 0, 0);
    const Color white = Color::rgba(255, 255, 255);
    require(near(detail::relative_luminance(white), 1.0, 1e-12), "white has luminance 1");
    require(near(detail::relative_luminance(black), 0.0, 1e-12), "black has luminance 0");
    require(near(detail::contrast_ratio(black, white), 21.0, 1e-9), "black on white is 21:1");
    require(near(detail::contrast_ratio(white, black), 21.0, 1e-9), "the ratio is symmetric");
    require(near(detail::contrast_ratio(white, white), 1.0, 1e-12), "a colour on itself is 1:1");
    // #767676 is the lightest grey that passes 4.5:1 on white; #777777 fails.
    require(detail::contrast_ratio(Color::rgba(0x76, 0x76, 0x76), white) >= 4.5, "#767676 passes 4.5 on white");
    require(detail::contrast_ratio(Color::rgba(0x77, 0x77, 0x77), white) < 4.5, "#777777 fails 4.5 on white");
    // Alpha is ignored by the ratio.
    require(near(detail::contrast_ratio(Color::rgba(0, 0, 0, 10), white), 21.0, 1e-9), "the ratio ignores alpha");
}

// The mean can hide a reflection directly behind a caption. Check
// both polarities and the composited ink on the actual lightest stop.
void material_contrast() {
    const Color charcoal = Color::rgba(36, 37, 38);
    const Color white = Color::rgba(255, 255, 255);
    const Color black = Color::rgba(0, 0, 0);
    const Color pearl = Color::rgba(245, 229, 221);
    const Color thin = Color::rgba(255, 255, 255, 160);
    const std::array<Color, 3> inks{white, black, thin};
    std::array<double, 3> ratios{};
    SurfaceMaterial material{};
    material.fills.push_back(MaterialFillLayer::linear(
        {0.0, 0.0}, {0.0, 1.0}, {{0.0, charcoal}, {0.375, charcoal}, {0.5, pearl},
                                  {0.625, charcoal}, {1.0, charcoal}}));
    Color mean{};
    require(detail::material_face_colour(material, charcoal, mean) &&
                detail::contrast_ratio(white, mean) > 4.5, "average alone misses the reflection");
    require(detail::worst_text_contrast(material, charcoal, inks, ratios), "graded material is sampled");
    require(near(ratios[0], detail::contrast_ratio(white, pearl), 1e-6) &&
                near(ratios[1], detail::contrast_ratio(black, charcoal), 1e-6),
            "each ink has its own limiting part of the gradient");
    const Color shown = detail::composite_over(thin, pearl, ContrastBlend::normal);
    require(near(ratios[2], detail::contrast_ratio(shown, pearl), 1e-6), "translucent ink is measured as drawn");

    // Euclid's slate is a finish. Without a rendered surface a test
    // cannot infer the local contrast from its paint colour.
    FinishFill slate{};
    slate.kind = FinishKind::dusty_matte;
    slate.paint = Color::rgba(22, 56, 47);
    slate.secondary = Color::rgba(77, 107, 96);
    slate.seed = 51;
    slate.grain = 1.4;
    material.fills.front() = MaterialFillLayer::finish_fill(slate);
    ratios.fill(-1.0);
    require(!detail::worst_text_contrast(material, charcoal, inks, ratios) &&
                ratios[0] < 0.0 && ratios[1] < 0.0 && ratios[2] < 0.0,
            "unsampled texture has no inferred pass or failure");
}

void compositing() {
    const Color black = Color::rgba(0, 0, 0);
    const Color white = Color::rgba(255, 255, 255);
    const Color half_white = Color::rgba(255, 255, 255, 128);
    const Color normal = detail::composite_over(half_white, black, ContrastBlend::normal);
    require(normal.red == 128 && normal.green == 128 && normal.blue == 128 && normal.alpha == 255,
            "half white over black is opaque mid grey");
    const Color opaque = detail::composite_over(Color::rgba(10, 20, 30), white, ContrastBlend::normal);
    require(opaque.red == 10 && opaque.green == 20 && opaque.blue == 30, "an opaque colour covers its ground");
    const Color clear = detail::composite_over(Color::rgba(10, 20, 30, 0), white, ContrastBlend::normal);
    require(clear.red == 255 && clear.alpha == 255, "a clear colour leaves its ground");
    const Color multiplied = detail::composite_over(Color::rgba(128, 255, 0), Color::rgba(200, 200, 200),
                                                    ContrastBlend::multiply);
    require(multiplied.red == 100 && multiplied.green == 200 && multiplied.blue == 0, "multiply darkens");
    const Color screened = detail::composite_over(Color::rgba(128, 0, 255), Color::rgba(100, 100, 100),
                                                  ContrastBlend::screen);
    require(screened.red == 178 && screened.green == 100 && screened.blue == 255, "screen lightens");
}

std::size_t count_rows(const std::vector<ContrastRow>& rows, ControlVisualRole family, ControlSurfaceState state,
                       bool selected, bool high_contrast, ContrastPair pair) {
    std::size_t count = 0U;
    for (const ContrastRow& row : rows) {
        if (row.family == family && row.state == state && row.selected == selected &&
            row.high_contrast == high_contrast && !row.dark && row.pair == pair) {
            ++count;
        }
    }
    return count;
}

const ContrastRow* find_row(const std::vector<ContrastRow>& rows, ControlVisualRole family,
                            ControlSurfaceState state, bool high_contrast, ContrastPair pair) {
    for (const ContrastRow& row : rows) {
        if (row.family == family && row.state == state && !row.selected && row.high_contrast == high_contrast &&
            !row.dark && row.pair == pair) {
            return &row;
        }
    }
    return nullptr;
}
// The row is borrowed from `rows`, so `rows` is never a temporary.
const ContrastRow* find_row(std::vector<ContrastRow>&& rows, ControlVisualRole family, ControlSurfaceState state,
                            bool high_contrast, ContrastPair pair) = delete;

// Which pairs each family gates, and the minimum each row carries, in the
// light presentations (a theme with a dark variant repeats every row dark).
void gated_pairs(const std::vector<ContrastRow>& rows) {
    for (const bool high_contrast : std::array<bool, 2>{false, true}) {
        for (const bool selected : std::array<bool, 2>{false, true}) {
            const ControlVisualRole button = ControlVisualRole::button;
            const ControlSurfaceState normal = ControlSurfaceState::normal;
            const ControlSurfaceState disabled = ControlSurfaceState::disabled;
            require(count_rows(rows, button, normal, selected, high_contrast, ContrastPair::text) == 1U,
                    "a button gates its text");
            require(count_rows(rows, button, normal, selected, high_contrast, ContrastPair::boundary) == 1U,
                    "a button gates its boundary");
            require(count_rows(rows, button, normal, selected, high_contrast, ContrastPair::focus_outer) == 1U,
                    "a button gates its focus ring");
            require(count_rows(rows, button, disabled, selected, high_contrast, ContrastPair::text) == 1U,
                    "a disabled button gates its text");
            require(count_rows(rows, button, disabled, selected, high_contrast, ContrastPair::boundary) == 0U,
                    "a disabled button gates no boundary");
            require(count_rows(rows, ControlVisualRole::menu_item, normal, selected, high_contrast,
                               ContrastPair::boundary) == 0U,
                    "a resting menu item is flat");
            require(count_rows(rows, ControlVisualRole::menu_item, ControlSurfaceState::hot, selected,
                               high_contrast, ContrastPair::boundary) == 1U,
                    "a hot menu item gates its boundary");
            require(count_rows(rows, ControlVisualRole::panel, normal, selected, high_contrast,
                               ContrastPair::focus_inner) == 0U,
                    "a panel gates no focus ring");
        }
    }
    for (const ContrastRow& row : rows) {
        double expected = 3.0;
        const bool text = row.pair == ContrastPair::text || row.pair == ContrastPair::muted_text;
        if (text && row.high_contrast) expected = 7.0;
        if (text && !row.high_contrast) expected = 4.5;
        // A disabled control's text is exempt (WCAG 2's inactive
        // components; owner, 2026-11-08): measured, held to nothing.
        const bool disabled_text = text && row.state == ControlSurfaceState::disabled;
        if (disabled_text) expected = 0.0;
        require(row.minimum == expected, "each row carries its pair's minimum");
        require(disabled_text == (row.verdict == ContrastVerdict::exempt), "exactly disabled text is exempt");
        if (row.verdict == ContrastVerdict::not_measured || row.verdict == ContrastVerdict::exempt) continue;
        const bool verdict_agrees = (row.ratio >= row.minimum) == (row.verdict == ContrastVerdict::pass);
        require(verdict_agrees, "a measured row's verdict is its ratio against its minimum");
        require(row.foreground.alpha == 255 && row.background.alpha == 255, "measured pairs are opaque");
    }
}

// A button whose text is its face fails at 1:1; one in black on white
// passes at 21:1.
void synthetic_button() {
    std::unique_ptr<ThemeDefinition> definition = test_support::professional_definition();
    ControlRoleRecipes& button = (*definition).roles[static_cast<std::size_t>(ControlVisualRole::button)];
    ControlVisualRecipe& resting = button.ordinary[static_cast<std::size_t>(ControlSurfaceState::normal)];
    resting.material.fills = {MaterialFillLayer::solid(Color::rgba(90, 90, 90))};
    resting.text = Color::rgba(90, 90, 90);
    ControlVisualRecipe& hot = button.ordinary[static_cast<std::size_t>(ControlSurfaceState::hot)];
    hot.material.fills = {MaterialFillLayer::solid(Color::rgba(255, 255, 255))};
    hot.text = Color::rgba(0, 0, 0);
    const std::shared_ptr<const Theme> theme = Theme::create(*definition);
    std::vector<ContrastRow> rows;
    detail::measure_theme_contrast(*theme, rows);
    const ContrastRow* const same = find_row(rows, ControlVisualRole::button, ControlSurfaceState::normal, false,
                                             ContrastPair::text);
    require(same != nullptr, "the resting button's text row exists");
    require(near((*same).ratio, 1.0, 1e-12) && (*same).verdict == ContrastVerdict::fail,
            "text on its own colour fails at 1:1");
    const ContrastRow* const black = find_row(rows, ControlVisualRole::button, ControlSurfaceState::hot, false,
                                              ContrastPair::text);
    require(black != nullptr, "the hot button's text row exists");
    require(near((*black).ratio, 21.0, 1e-9) && (*black).verdict == ContrastVerdict::pass,
            "black on white passes at 21:1");
}

void write_report(const std::vector<ContrastRow>& rows, const char* path) {
    std::ofstream out(path, std::ios::binary);
    require(static_cast<bool>(out), "the report file opens");
    out << "presentation\tfamily\tstate\tselected\tpair\tforeground\tbackground\tratio\tminimum\tverdict\n";
    for (const ContrastRow& row : rows) {
        char foreground[10]{};
        char background[10]{};
        std::snprintf(foreground, sizeof(foreground), "#%02X%02X%02X", row.foreground.red, row.foreground.green,
                      row.foreground.blue);
        std::snprintf(background, sizeof(background), "#%02X%02X%02X", row.background.red, row.background.green,
                      row.background.blue);
        char ratio[16]{};
        std::snprintf(ratio, sizeof(ratio), "%.2f", row.ratio);
        out << (row.high_contrast ? "high_contrast" : "ordinary") << '\t' << control_visual_role_name(row.family)
            << '\t' << detail::control_surface_state_name(row.state) << '\t' << (row.selected ? "yes" : "no")
            << '\t' << detail::contrast_pair_name(row.pair) << '\t' << foreground << '\t' << background << '\t'
            << ratio << '\t' << row.minimum << '\t' << detail::contrast_verdict_name(row.verdict) << '\n';
    }
    require(static_cast<bool>(out), "the report is written");
}

void built_in_report() {
    const std::shared_ptr<const Theme> theme = default_theme();
    std::vector<ContrastRow> rows;
    detail::measure_theme_contrast(*theme, rows);
    require(!rows.empty(), "the built-in theme has a report");
    gated_pairs(rows);
    const ContrastCounts counts = detail::count_contrast_verdicts(rows);
    require(counts.passed + counts.failed + counts.not_measured + counts.exempt == rows.size(),
            "every row has one verdict");
    std::array<std::size_t, 6> failures_by_pair{};
    for (const ContrastRow& row : rows) {
        if (row.verdict == ContrastVerdict::fail) ++failures_by_pair[static_cast<std::size_t>(row.pair)];
    }
    std::cout << "contrast report of " << (*theme).id() << ": " << rows.size() << " rows, " << counts.passed
              << " pass, " << counts.failed << " fail, " << counts.not_measured << " not measured; failures:";
    for (std::size_t pair = 0U; pair < failures_by_pair.size(); ++pair) {
        std::cout << ' ' << detail::contrast_pair_name(static_cast<ContrastPair>(pair)) << ' '
                  << failures_by_pair[pair];
    }
    std::cout << '\n';
    const char* const path = std::getenv("GUI_FORMS_CONTRAST_REPORT");
    if (path != nullptr && path[0] != '\0') write_report(rows, path);
}

// The WCAG floor as a class gate (accessibility study F5): every familiar
// theme, in both presentations, holds every measured text and fill-text
// pair to its minimum (4.5:1 ordinary, 7:1 high contrast). The rows that
// fail are printed, theme by theme, so a theme fix starts from the list.
bool text_pair(ContrastPair pair) noexcept {
    const bool text =
        pair == ContrastPair::text || pair == ContrastPair::muted_text || pair == ContrastPair::fill_text;
    return text;
}

void familiar_themes_meet_the_text_floor() {
    std::size_t failures = 0U;
    for (const BuiltInTheme& entry : built_in_themes()) {
        const std::shared_ptr<const Theme> theme = built_in_theme(entry.id);
        require(theme != nullptr, "every built-in theme builds");
        std::vector<ContrastRow> rows;
        detail::measure_theme_contrast(*theme, rows);
        for (const ContrastRow& row : rows) {
            if (!text_pair(row.pair) || row.verdict != ContrastVerdict::fail) continue;
            ++failures;
            std::cout << "below the floor: " << entry.id << ' '
                      << (row.high_contrast ? "high_contrast" : "ordinary") << ' '
                      << control_visual_role_name(row.family) << ' '
                      << detail::control_surface_state_name(row.state) << (row.selected ? " selected " : " ")
                      << detail::contrast_pair_name(row.pair) << ' ' << row.ratio << " < " << row.minimum << '\n';
        }
    }
    require(failures == 0U, "every familiar theme's text meets the WCAG floor in both presentations");
}

SurfaceMaterial solid_face(Color colour) {
    SurfaceMaterial material{};
    material.fills = {MaterialFillLayer::solid(colour)};
    return material;
}

// The value bar's two halves (study section 3.6): dark text on a light
// track and white text on a dark fill both pass; white on a light fill
// fails its half only; the high-contrast floor is 7:1.
void fill_text_halves() {
    const std::shared_ptr<const Theme> theme = default_theme();
    const Color dark_text = Color::rgba(27, 39, 51);
    const Color white = Color::rgba(255, 255, 255);
    const SurfaceMaterial track = solid_face(Color::rgba(232, 236, 240));
    const SurfaceMaterial dark_fill = solid_face(Color::rgba(25, 82, 139));
    const SurfaceMaterial pale_fill = solid_face(Color::rgba(170, 200, 230));
    const ControlVisualContext ordinary{};
    const detail::FillTextContrast readable =
        detail::measure_fill_text_contrast(*theme, ordinary, ControlVisualRole::progress, dark_text, track, white,
                                           dark_fill);
    require(readable.over_track.pair == ContrastPair::text && readable.over_fill.pair == ContrastPair::fill_text,
            "the halves are the text and the fill text");
    require(readable.over_track.verdict == ContrastVerdict::pass && readable.over_fill.verdict == ContrastVerdict::pass,
            "dark text on the track and white text on a dark fill pass");
    require(readable.over_track.minimum == 4.5 && readable.over_fill.minimum == 4.5, "text halves hold 4.5:1");
    require(readable.over_fill.background == Color::rgba(25, 82, 139), "the fill face is measured over the track");
    const detail::FillTextContrast unreadable =
        detail::measure_fill_text_contrast(*theme, ordinary, ControlVisualRole::progress, dark_text, track, white,
                                           pale_fill);
    require(unreadable.over_track.verdict == ContrastVerdict::pass &&
                unreadable.over_fill.verdict == ContrastVerdict::fail,
            "white on a pale fill fails its half only");
    ControlVisualContext forced{};
    forced.high_contrast = true;
    const detail::FillTextContrast strict =
        detail::measure_fill_text_contrast(*theme, forced, ControlVisualRole::progress, dark_text, track, white,
                                           dark_fill);
    require(strict.over_track.minimum == 7.0 && strict.over_fill.minimum == 7.0, "high contrast holds 7:1");
    require(detail::contrast_pair_name(ContrastPair::fill_text) == "fill_text", "the pair's name");
}

} // namespace

int main() {
    wcag_arithmetic();
    material_contrast();
    compositing();
    synthetic_button();
    built_in_report();
    fill_text_halves();
    familiar_themes_meet_the_text_floor();
    std::cout << "theme contrast: arithmetic, compositing, gated pairs and the built-in report passed\n";
    return 0;
}
