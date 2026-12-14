// The bridge panels' parts (demo/bridge/controls, demo/themes/lodestar and
// the four panel pages). Each test hunts a class of defect across every
// file of its kind, so a composite, page or rule added later is held to it:
//   - every bridge composite loads, its committed lock is what the build
//     writes (its contract has not drifted), and, alone in a flex row that
//     does not stretch it, it answers a natural size (positive and bounded,
//     min-content no wider than max-content) and a first baseline inside
//     its box (layout stage A);
//   - no colour is written outside the palette: the composites, the panel
//     forms and the panel pages' code write no colour literal and set no
//     colour property, and the Lodestar sheet writes colour literals only as
//     the values of its `--lodestar-` palette properties;
//   - the Lodestar sheet sets no lengths (the theme knows no geometry).
// The metrics provider is fixed, with Carlito's proportions, so the sizes
// do not depend on the host's fonts.

#include "src/controls/form_catalog/form_catalog.hpp"
#include "src/core/control_language/control_lock/control_lock.hpp"
#include "src/core/control_language/control_model/control_model.hpp"
#include "src/core/theme_language/diagnostics/theme_diagnostics.hpp"
#include "src/core/theme_language/source_text/theme_source_text.hpp"

#include "gui_forms/composites/composite_control/composite_control.hpp"
#include "gui_forms/controls/badge.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/flex_panel.hpp"
#include "gui_forms/controls/indicator_lamp.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/linear_gauge.hpp"
#include "gui_forms/controls/radial_gauge.hpp"
#include "gui_forms/controls/seven_segment_display.hpp"
#include "gui_forms/controls/toggle_switch.hpp"
#include "gui_forms/controls/track_bar.hpp"
#include "gui_forms/window.hpp"
#include "support/test_paths.hpp"

#include <stxlib/optional.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifndef GUI_FORMS_BRIDGE_CONTROLS_DIR
#error "GUI_FORMS_BRIDGE_CONTROLS_DIR names demo/bridge/controls"
#endif
#ifndef GUI_FORMS_BRIDGE_THEME_SHEET
#error "GUI_FORMS_BRIDGE_THEME_SHEET names demo/themes/lodestar/lodestar.theme.css"
#endif
#ifndef GUI_FORMS_BRIDGE_PAGES_DIR
#error "GUI_FORMS_BRIDGE_PAGES_DIR names demo/pages"
#endif
#ifndef GUI_FORMS_BRIDGE_PAGE_CODE_DIR
#error "GUI_FORMS_BRIDGE_PAGE_CODE_DIR names src/controls/gallery/pages"
#endif

namespace {

using namespace gui_forms;

void require(const bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    std::ostringstream contents{};
    contents << stream.rdbuf();
    return contents.str();
}

// The four panels, by page id (their form and their page code share it),
// and the code the four share.
constexpr std::array<std::string_view, 4> panel_pages{"avionics-panel", "naval-panel", "radio-panel",
                                                      "engine-room-panel"};
constexpr std::string_view shared_page_code = "bridge_panels";

// The bridge composites' documents, in name order.
std::vector<std::filesystem::path> composite_documents() {
    std::vector<std::filesystem::path> documents{};
    for (const std::filesystem::directory_entry& entry :
         std::filesystem::directory_iterator(std::string(GUI_FORMS_BRIDGE_CONTROLS_DIR))) {
        if (entry.path().extension() == ".control") documents.push_back(entry.path());
    }
    std::sort(documents.begin(), documents.end());
    return documents;
}

// The child types the composites name.
constexpr std::array<CompositeChildType, 10> bridge_child_types{
    composite_child_type<FlexPanel>("flex_panel"),
    composite_child_type<Label>("label"),
    composite_child_type<Button>("button"),
    composite_child_type<Badge>("badge"),
    composite_child_type<IndicatorLamp>("indicator_lamp"),
    composite_child_type<LinearGauge>("linear_gauge"),
    composite_child_type<RadialGauge>("radial_gauge"),
    composite_child_type<SevenSegmentDisplay>("seven_segment_display"),
    composite_child_type<ToggleSwitch>("toggle_switch"),
    composite_child_type<TrackBar>("track_bar"),
};

// Seven logical px per byte at 13 px, scaling with the size; Carlito's
// ascender and descender (1950 and 550 of 2048 units) and no line gap.
class CarlitoProportions final : public TextMetricsProvider {
public:
    ResolvedTextLayout resolve_text_layout_utf8(std::string_view utf8, FontSpec font) override {
        ResolvedTextLayout layout{};
        layout.effective_font = font;
        const double advance = 7.0 * font.size / 13.0;
        layout.logical_size = Size{advance * static_cast<double>(utf8.size()), font.size * 1.25};
        FontVerticalMetrics design{};
        design.ascent = 1950.0 / 2048.0 * font.size;
        design.descent = 550.0 / 2048.0 * font.size;
        design.x_height = 0.5 * font.size;
        layout.design_metrics.set(design);
        layout.ascent = std::ceil(design.ascent);
        layout.descent = std::ceil(design.descent);
        layout.status = TextResolutionStatus::exact;
        return layout;
    }
};

constexpr LayoutConstraint natural_query{AvailableExtent{AvailableExtentKind::max_content, LogicalLength{}},
                                         AvailableExtent{AvailableExtentKind::max_content, LogicalLength{}}};
constexpr LayoutConstraint narrowest_query{AvailableExtent{AvailableExtentKind::min_content, LogicalLength{}},
                                           AvailableExtent{AvailableExtentKind::max_content, LogicalLength{}}};

// The contract and the layout of one composite; failures are appended.
void check_composite(const std::filesystem::path& document, std::vector<std::string>& failures) {
    const std::string name = document.stem().string();
    const std::string text = read_file(document);
    const CompositeLoadResult loaded = load_composite_definition(name + ".control", text, bridge_child_types);
    if (!loaded) {
        std::string report = name + " does not load:";
        for (const std::string& line : loaded.diagnostics) report += "\n    " + line;
        failures.push_back(report);
        return;
    }
    control_language::ControlModel model{};
    control_language::ControlSyntax syntax{};
    theme_language::ThemeDiagnosticList diagnostics{};
    const std::string file = name + ".control";
    theme_language::ThemeSource source{};
    source.file = file;
    source.text = text;
    const control_language::ControlModelOutcome outcome = control_language::read_control_model(
        source, syntax, form_catalog::process_registry_schema(), model, diagnostics);
    if (outcome != control_language::ControlModelOutcome::model_built) {
        failures.push_back(name + ": its model does not build");
    } else {
        std::filesystem::path lock = document;
        lock += ".lock";
        if (control_language::write_control_lock(model) != read_file(lock)) {
            failures.push_back(name + ".control.lock is not what the build writes");
        }
    }
    const std::shared_ptr<CompositeControl> composite =
        make_control<CompositeControl>(StableId("bridge." + name), loaded.definition);
    std::shared_ptr<FlexPanel> row = make_control<FlexPanel>(StableId("bridge.row." + name));
    (*row).align_items = LayoutAlignment::flex_start;
    (*row).add_child(composite);
    CarlitoProportions metrics;
    Window window(row, Size{1200.0, 900.0});
    window.set_text_metrics_provider(&metrics);
    window.perform_layout();
    const Size natural = (*composite).measure_for_layout(natural_query);
    const Size narrowest = (*composite).measure_for_layout(narrowest_query);
    const double limit = practical_unbounded_extent * 0.5;
    if (!(natural.width > 0.0 && natural.height > 0.0 && natural.width < limit && natural.height < limit)) {
        failures.push_back(name + " measures " + std::to_string(natural.width) + " x " +
                           std::to_string(natural.height));
        return;
    }
    if (narrowest.width > natural.width + 1.0e-6) {
        failures.push_back(name + ": min-content " + std::to_string(narrowest.width) + " is wider than max-content " +
                           std::to_string(natural.width));
    }
    const stxlib::Optional<double> baseline = (*composite).first_baseline(natural.width);
    if (!baseline.present()) {
        failures.push_back(name + " answers no baseline");
    } else if (*baseline.value() <= 0.0 || *baseline.value() > natural.height + 1.0e-6) {
        failures.push_back(name + ": baseline " + std::to_string(*baseline.value()) + " outside its height " +
                           std::to_string(natural.height));
    }
    const Rect laid = (*composite).arranged_bounds();
    if (laid.width + 1.0e-6 < natural.width || laid.height + 1.0e-6 < natural.height) {
        failures.push_back(name + " is laid out smaller than its natural size");
    }
}

void test_every_composite_has_a_contract_a_natural_size_and_a_baseline() {
    const std::vector<std::filesystem::path> documents = composite_documents();
    require(documents.size() >= 12U, "the bridge composites are found, got " + std::to_string(documents.size()));
    std::vector<std::string> failures{};
    for (const std::filesystem::path& document : documents) {
        try {
            check_composite(document, failures);
        } catch (const std::exception& error) {
            failures.push_back(document.stem().string() + " threw: " + error.what());
        }
    }
    std::string report{};
    for (const std::string& failure : failures) report += "\n  " + failure;
    require(failures.empty(), "bridge composites:" + report);
}

// The text with comments blanked: XML and CSS block comments, and C++ line
// comments, each replaced by spaces so that line numbers keep.
std::string without_comments(const std::string& text) {
    std::string out = text;
    const std::array<std::pair<std::string_view, std::string_view>, 3> blocks{
        std::pair<std::string_view, std::string_view>{"<!--", "-->"},
        std::pair<std::string_view, std::string_view>{"/*", "*/"},
        std::pair<std::string_view, std::string_view>{"//", "\n"}};
    for (const std::pair<std::string_view, std::string_view>& block : blocks) {
        std::size_t at = out.find(block.first);
        while (at != std::string::npos) {
            const std::size_t end = out.find(block.second, at + block.first.size());
            const std::size_t stop = end == std::string::npos ? out.size() : end + block.second.size();
            for (std::size_t index = at; index < stop; ++index) {
                if (out[index] != '\n') out[index] = ' ';
            }
            at = out.find(block.first, stop);
        }
    }
    return out;
}

// Each line of `text` that matches `pattern`, as `file:line: text`.
void find_lines(const std::string& file, const std::string& text, const std::regex& pattern,
                std::vector<std::string>& found) {
    std::istringstream lines(text);
    std::string line{};
    std::size_t number = 0U;
    while (std::getline(lines, line)) {
        ++number;
        if (std::regex_search(line, pattern)) found.push_back(file + ":" + std::to_string(number) + ": " + line);
    }
}

// A colour written as a literal: a hex colour, a CSS colour function, or a
// GUI.Forms Color made from components.
// `text` in ASCII lower case, for comparing hex colours.
std::string lowercase(std::string text) {
    for (char& character : text) {
        if (character >= 'A' && character <= 'Z') character = static_cast<char>(character - 'A' + 'a');
    }
    return text;
}

const std::regex& colour_literal() {
    static const std::regex pattern(
        R"((#[0-9A-Fa-f]{3,8}\b)|(\b(rgb|rgba|hsl|hsla|hwb|lab|lch|oklab|oklch|color)\s*\()|(Color\s*::\s*(rgba|rgb|from)\b)|(Color\s*\{))");
    return pattern;
}

// A form or composite attribute, or a property written in code, that sets
// a control's colour directly.
const std::regex& colour_property() {
    static const std::regex pattern(
        R"(\b(back-color|fore-color|lamp-color|authored-background|authored-foreground|content-color)\s*=|\b(back_color|fore_color|lamp_color|set_back_color|set_fore_color)\b)");
    return pattern;
}

void test_no_colour_outside_the_palette() {
    std::vector<std::string> found{};
    std::vector<std::filesystem::path> files = composite_documents();
    for (const std::string_view page : panel_pages) {
        files.push_back(std::filesystem::path(std::string(GUI_FORMS_BRIDGE_PAGES_DIR)) / (std::string(page) + ".form"));
        files.push_back(std::filesystem::path(std::string(GUI_FORMS_BRIDGE_PAGE_CODE_DIR)) / (std::string(page) + ".cpp"));
    }
    files.push_back(std::filesystem::path(std::string(GUI_FORMS_BRIDGE_PAGE_CODE_DIR)) /
                    (std::string(shared_page_code) + ".cpp"));
    files.push_back(std::filesystem::path(std::string(GUI_FORMS_BRIDGE_PAGE_CODE_DIR)) /
                    (std::string(shared_page_code) + ".hpp"));
    for (const std::filesystem::path& file : files) {
        const std::string text = read_file(file);
        require(!text.empty(), "a bridge panel file is read: " + file.string());
        const std::string code = without_comments(text);
        find_lines(file.filename().string(), code, colour_literal(), found);
        find_lines(file.filename().string(), code, colour_property(), found);
    }
    // The sheet: a colour literal is a palette property's value, or, in the
    // role blocks (a role cannot read a property that varies by scheme), one
    // of those values restated.
    const std::string sheet = without_comments(read_file(std::string(GUI_FORMS_BRIDGE_THEME_SHEET)));
    require(!sheet.empty(), "the Lodestar sheet is read");
    const std::regex palette_line(R"(^\s*--lodestar-[a-z0-9-]+\s*:\s*(#[0-9A-Fa-f]{6})\s*;\s*$)");
    std::set<std::string> palette{};
    {
        std::istringstream lines(sheet);
        std::string line{};
        std::smatch match{};
        while (std::getline(lines, line)) {
            if (std::regex_match(line, match, palette_line)) palette.insert(lowercase(match[1].str()));
        }
    }
    const std::regex hex_literal(R"(#[0-9A-Fa-f]{6}\b)");
    std::istringstream lines(sheet);
    std::string line{};
    std::size_t number = 0U;
    while (std::getline(lines, line)) {
        ++number;
        if (!std::regex_search(line, colour_literal()) || std::regex_match(line, palette_line)) continue;
        bool restated = true;
        std::size_t literals = 0U;
        for (std::sregex_iterator at(line.begin(), line.end(), hex_literal), end; at != end; ++at) {
            ++literals;
            restated = restated && palette.contains(lowercase((*at).str()));
        }
        if (!restated || literals == 0U) {
            found.push_back("lodestar.theme.css:" + std::to_string(number) + ": " + line);
        }
    }
    std::string report{};
    for (const std::string& entry : found) report += "\n  " + entry;
    require(found.empty(), "colours written outside the Lodestar palette:" + report);
}

void test_the_theme_sets_no_lengths() {
    const std::string sheet = without_comments(read_file(std::string(GUI_FORMS_BRIDGE_THEME_SHEET)));
    const std::regex length(
        R"((\b\d+(\.\d+)?|\.\d+)(px|pt|pc|em|rem|ex|ch|vw|vh|vmin|vmax|cm|mm|in|q|%)(?![A-Za-z0-9-]))");
    std::vector<std::string> found{};
    find_lines("lodestar.theme.css", sheet, length, found);
    std::string report{};
    for (const std::string& entry : found) report += "\n  " + entry;
    require(found.empty(), "the Lodestar sheet sets lengths:" + report);
}

} // namespace

int main() {
    try {
        test_every_composite_has_a_contract_a_natural_size_and_a_baseline();
        test_no_colour_outside_the_palette();
        test_the_theme_sets_no_lengths();
        std::cout << "gui_forms_bridge_panels_tests: all tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "gui_forms_bridge_panels_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
