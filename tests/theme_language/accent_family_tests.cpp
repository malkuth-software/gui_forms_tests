// The sixteen accent families of env(palette-accent): every anchor maps to
// itself; both sides of every cut, the wrap and the neutral chroma floor;
// the moving Air/Cobalt cut; integer neighbourhoods of the anchors and of
// the platform blues against an independent reference read from the review
// aids (tests/theme_language/accent16); and the theme language end to end
// (fallback verbatim, the hint's alpha, system-accent left raw). A class
// test: it hunts any table, cut or conversion drift, not one value.

#include "src/core/theme_language/compiler/theme_compiler.hpp"
#include "src/core/theme_language/value/accent_families.hpp"
#include "support/professional_theme.hpp"
#include "support/test_paths.hpp"
#include "support/theme_definition_heap.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/engine/primitive_registry/primitive_registry.hpp"
#include "gui_forms/theme/perception/perception.hpp"
#include "gui_forms/theme/theme/theme.hpp"
#include "gui_forms/theme/theme_compiler/theme_compiler.hpp"
#include "gui_forms/types/engine_types/engine_types.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/window/window.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace gui_forms;
using namespace gui_forms::theme_language;

int failures = 0;

void require(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

constexpr std::size_t neutral = accent_families.size();

std::size_t family_named(std::string_view name) {
    for (std::size_t index = 0U; index < accent_families.size(); ++index) {
        if (accent_families[index].name == name) return index;
    }
    return neutral;
}

std::uint8_t hex_pair(std::string_view text, std::size_t at) {
    return static_cast<std::uint8_t>(std::stoi(std::string(text.substr(at, 2U)), nullptr, 16));
}

Color hex(std::string_view text) {
    return Color::rgba(hex_pair(text, 1U), hex_pair(text, 3U), hex_pair(text, 5U));
}

double linear_srgb(std::uint8_t channel) {
    const double x = channel / 255.0;
    return x <= 0.04045 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4);
}

std::vector<std::vector<std::string>> csv(const std::string& path) {
    std::vector<std::vector<std::string>> rows{};
    std::ifstream file(path);
    require(static_cast<bool>(file), "the review aid is readable: " + path);
    std::string line{};
    std::getline(file, line);
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        std::vector<std::string> cells{};
        std::stringstream stream(line);
        std::string cell{};
        while (std::getline(stream, cell, ',')) cells.push_back(cell);
        rows.push_back(cells);
    }
    return rows;
}

// The reference, as verify.cjs computes it: its own sRGB to OKLab and its
// own scan of the CSV table, sharing nothing with the product but the data.
struct Reference final {
    std::vector<std::string> names{};
    std::vector<double> ends{};
    std::vector<Color> samples{};

    static double air(double chroma) {
        const double share = std::fmax(0.0, std::fmin(1.0, (chroma - 0.10) / 0.04));
        return 252.5 - 3.5 * share;
    }

    std::string resolve(double hue, double chroma) const {
        if (chroma < 0.025) return "fallback";
        for (std::size_t index = 0U; index < names.size(); ++index) {
            const double end = ends[index] < 0.0 ? air(chroma) : ends[index];
            if (hue < end) return names[index];
        }
        return "Rose";
    }

    static void measure(Color colour, double& hue, double& chroma) {
        const double r = linear_srgb(colour.red);
        const double g = linear_srgb(colour.green);
        const double b = linear_srgb(colour.blue);
        const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
        const double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
        const double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
        const double a = 1.9779984951 * l - 2.428592205 * m + 0.4505937099 * s;
        const double k = 0.0259040371 * l + 0.7827717662 * m - 0.808675766 * s;
        hue = std::fmod(std::atan2(k, a) * 180.0 / 3.14159265358979323846 + 360.0, 360.0);
        chroma = std::hypot(a, k);
    }

    std::string lookup(Color colour) const {
        double hue = 0.0;
        double chroma = 0.0;
        measure(colour, hue, chroma);
        return resolve(hue, chroma);
    }
};

std::string product_name(Color colour) {
    const Color fallback = Color::rgba(1, 2, 3, 4);
    const Color resolved = palette_accent(colour, fallback);
    if (resolved == fallback) return "fallback";
    for (const AccentFamily& family : accent_families) {
        if (family.sample == resolved) return std::string(family.name);
    }
    return "unknown";
}

void test_table(const Reference& reference) {
    require(reference.names.size() == accent_families.size(), "the review table has sixteen families");
    for (std::size_t index = 0U; index < accent_families.size() && index < reference.names.size(); ++index) {
        const AccentFamily& family = accent_families[index];
        require(reference.names[index] == family.name && reference.samples[index] == family.sample,
                "the product table matches the review table: " + reference.names[index]);
        require(index == air_family ? reference.ends[index] < 0.0 : reference.ends[index] == family.end_degrees,
                "and its cut: " + reference.names[index]);
        require(family.sample.alpha == 255U, "each sample is opaque");
        require(palette_accent(family.sample, Color::rgba(1, 2, 3)) == family.sample,
                "an anchor maps to itself: " + std::string(family.name));
    }
}

void test_cuts() {
    constexpr double step = 0.00001;
    for (const double chroma : {0.025, 0.10, 0.12, 0.14, 0.2}) {
        for (std::size_t index = 0U; index < accent_families.size(); ++index) {
            const double end = index == air_family ? air_cobalt_cut(chroma) : accent_families[index].end_degrees;
            const std::size_t next = (index + 1U) % accent_families.size();
            const std::string name(accent_families[index].name);
            require(accent_family_of(end - step, chroma) == index, "just below the cut is " + name);
            require(accent_family_of(end, chroma) == next, "at the cut is the next family after " + name);
            require(accent_family_of(end + step, chroma) == next, "just above the cut after " + name);
        }
        require(accent_family_of(0.0, chroma) == 0U && accent_family_of(360.0 - step, chroma) == 0U,
                "Rose holds both sides of 0 degrees");
        require(accent_family_of(360.0, chroma) == 0U, "360 degrees is 0");
    }
    require(accent_family_of(0.0, 0.024999) == neutral, "chroma just below 0.025 is neutral");
    require(accent_family_of(0.0, 0.025) == 0U, "chroma 0.025 is charted");
    require(air_cobalt_cut(0.0) == 252.50 && air_cobalt_cut(0.10) == 252.50, "the cut is 252.50 to C 0.10");
    require(std::fabs(air_cobalt_cut(0.12) - 250.75) < 1e-12, "the cut is 250.75 at C 0.12");
    require(air_cobalt_cut(0.14) == 249.00 && air_cobalt_cut(0.4) == 249.00, "the cut is 249.00 from C 0.14");
    require(accent_family_of(250.75, 0.12) == family_named("Cobalt") &&
                accent_family_of(250.74, 0.12) == family_named("Air"),
            "at the moving cut the hue is Cobalt's");
}

void test_neighbourhoods(const Reference& reference) {
    std::vector<Color> centres{};
    for (const AccentFamily& family : accent_families) centres.push_back(family.sample);
    for (const char* const blue : {"#0078D4", "#0078D7", "#007AFF", "#0A84FF", "#0000FF", "#FFFF00"}) {
        centres.push_back(hex(blue));
    }
    std::size_t checked = 0U;
    for (const Color centre : centres) {
        const std::string expected = reference.lookup(centre);
        require(product_name(centre) == expected, "the product and the reference agree at each centre");
        for (int dr = -3; dr <= 3; ++dr) {
            for (int dg = -3; dg <= 3; ++dg) {
                for (int db = -3; db <= 3; ++db) {
                    const int r = centre.red + dr;
                    const int g = centre.green + dg;
                    const int b = centre.blue + db;
                    if (r < 0 || r > 255 || g < 0 || g > 255 || b < 0 || b > 255) continue;
                    const Color near = Color::rgba(static_cast<std::uint8_t>(r), static_cast<std::uint8_t>(g),
                                                   static_cast<std::uint8_t>(b));
                    ++checked;
                    if (reference.lookup(near) != expected || product_name(near) != expected) {
                        require(false, "a neighbour leaves its centre's family: " + expected);
                    }
                }
            }
        }
    }
    std::cout << checked << " RGB neighbours\n";
}

void test_fixtures(const std::string& folder) {
    for (const std::vector<std::string>& row : csv(folder + "/fixtures.csv")) {
        if (row.size() != 2U) continue;
        require(product_name(hex(row[0])) == row[1], "fixture " + row[0] + " is " + row[1]);
    }
    const Color translucent = Color::rgba(50, 108, 180, 40);
    require(palette_accent(translucent, Color::rgba(1, 2, 3)) == Color::rgba(50, 108, 180),
            "the hint's alpha chooses nothing, and the sample is opaque");
    const Color fallback = Color::rgba(200, 10, 10, 128);
    require(palette_accent(Color::rgba(128, 128, 128), fallback) == fallback,
            "a neutral hint keeps a nondefault fallback verbatim, alpha included");
}

class Pad final : public Control {
public:
    explicit Pad(StableId stable_id) : Control(std::move(stable_id)) {}
};

// The text colour `sheet` gives control #a, compiled with `hints`.
Color compiled_text(std::string_view sheet, const SystemColourHints& hints) {
    ThemeSource source{};
    source.file = "accent.theme.css";
    source.text = sheet;
    ThemeCompileInput input{.source = source,
                            .registry = builtin_primitive_registry(),
                            .vocabulary = SelectorVocabulary{},
                            .published_values = {},
                            .resources = {},
                            .images = {},
                            .requires_engine = current_engine_version};
    input.system_colours = hints;
    ThemeCompiler compiler{};
    ThemeDiagnosticList diagnostics{};
    ThemeRuleSheet rules{};
    if (compiler.compile(input, rules, diagnostics) != CompileOutcome::compiled) {
        require(false, "the sheet compiles: " + std::string(sheet));
        return Color{};
    }
    const std::unique_ptr<ThemeDefinition> definition = test_support::professional_definition();
    (*definition).id = "accent-families";
    (*definition).rules = rules;
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("root"));
    const std::shared_ptr<Pad> pad = make_control<Pad>(StableId("a"));
    (*root).add_child(pad);
    Window window(root, Size{100.0, 50.0});
    window.set_theme(Theme::create(*definition));
    const ResolvedControlRecipe recipe = window.theme().resolve(*pad, ControlVisualRole::button, ControlVisualContext{});
    return recipe.recipe().text;
}

// The theme language: the hint enters as the host gave it; palette-accent
// reads its family, system-accent and system-highlight read it raw.

void test_language() {
    SystemColourHints hints{};
    hints.accent.set(Color::rgba(0, 120, 212));
    hints.highlight.set(Color::rgba(0, 120, 212));
    require(compiled_text("#a { color: env(palette-accent, #326cb4) }", hints) == Color::rgba(50, 108, 180),
            "palette-accent resolves the host's blue to Cobalt");
    require(compiled_text("#a { color: env(system-accent, #326cb4) }", hints) == Color::rgba(0, 120, 212),
            "system-accent stays raw");
    require(compiled_text("#a { color: env(system-highlight, #326cb4) }", hints) == Color::rgba(0, 120, 212),
            "system-highlight stays raw");
    require(compiled_text("#a { color: env(palette-accent, #10203080) }", SystemColourHints{}) ==
                Color::rgba(16, 32, 48, 128),
            "with no hint the fallback is read, verbatim");
    SystemColourHints grey{};
    grey.accent.set(Color::rgba(128, 128, 128));
    require(compiled_text("#a { color: env(palette-accent, #10203080) }", grey) == Color::rgba(16, 32, 48, 128),
            "a present neutral hint also reads the fallback");
    SystemColourHints olive{};
    olive.accent.set(Color::rgba(130, 179, 97));
    require(compiled_text("#a { color: env(palette-accent, #326cb4) }", olive) == Color::rgba(115, 137, 54),
            "#82B361 as an accent hint is Olive");
    require(compiled_text("#a { color: #82b361 }", olive) == Color::rgba(130, 179, 97),
            "and as a direct colour it is left alone");
}

} // namespace

int main() {
    const std::string folder = std::filesystem::path(GUI_FORMS_ACCENT_FAMILY_DIR).generic_string();
    Reference reference{};
    for (const std::vector<std::string>& row : csv(folder + "/accent16.csv")) {
        if (row.size() != 3U) continue;
        reference.names.push_back(row[0]);
        reference.samples.push_back(hex(row[1]));
        reference.ends.push_back(row[2] == "B(C)" ? -1.0 : std::stod(row[2]));
    }
    test_table(reference);
    test_cuts();
    test_neighbourhoods(reference);
    test_fixtures(folder);
    test_language();
    return failures == 0 ? 0 : 1;
}
