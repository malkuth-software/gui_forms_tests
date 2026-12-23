// The bridge composites and their theme (demo/bridge/controls and
// demo/themes/lodestar). Each test hunts a class of defect across every file
// of its kind, so a composite or rule added later is held to it:
//   - every bridge composite loads, its committed lock is what the build
//     writes (its contract has not drifted), and, alone in a flex row that
//     does not stretch it, it answers a natural size (positive and bounded,
//     min-content no wider than max-content) and a first baseline inside
//     its box (layout stage A);
//   - no colour is written outside the palette: the composites write no
//     colour literal and set no colour property, and the Lodestar sheet
//     writes colour literals only as the values of its `--lodestar-` palette
//     properties;
//   - the Lodestar sheet sets no lengths (the theme knows no geometry), and
//     it compiles and applies to the control it is set on: a sheet the
//     compiler refuses leaves the control in its window's theme, unnoticed;
//   - in a wrapping flex row, at 100 % to 200 % text scale, nothing inside a
//     composite overflows: an overflow there is a fixed size or a missing
//     natural size.
// The metrics provider is fixed, with Carlito's proportions, so the sizes
// do not depend on the host's fonts.

#include "src/controls/form_catalog/form_catalog.hpp"
#include "src/core/control_language/control_lock/control_lock.hpp"
#include "src/core/control_language/control_model/control_model.hpp"
#include "src/core/theme_language/diagnostics/theme_diagnostics.hpp"
#include "src/core/theme_language/source_text/theme_source_text.hpp"

#include "gui_forms/composites/composite_control/composite_control.hpp"
#include "gui_forms/controls/flex_panel.hpp"
#include "gui_forms/layout/viewport_fit/viewport_fit.hpp"
#include "gui_forms/window.hpp"
#include "support/bridge_composites.hpp"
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

namespace {

using namespace gui_forms;

void require(const bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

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
    const std::string text = test_support::read_text_file(document);
    const CompositeLoadResult loaded = load_composite_definition(name + ".control", text, test_support::bridge_child_types);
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
        if (control_language::write_control_lock(model) != test_support::read_text_file(lock)) {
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

// A line test: whether a line holds what the test hunts for.
using LineTest = bool (*)(std::string_view line);

// Each line of `text` that `holds` accepts, as `file:line: text`.
void find_lines(const std::string& file, const std::string& text, LineTest holds, std::vector<std::string>& found) {
    std::istringstream lines(text);
    std::string line{};
    std::size_t number = 0U;
    while (std::getline(lines, line)) {
        ++number;
        if (holds(line)) found.push_back(file + ":" + std::to_string(number) + ": " + line);
    }
}

// `text` in ASCII lower case, for comparing hex colours.
std::string lowercase(std::string text) {
    for (char& character : text) {
        if (character >= 'A' && character <= 'Z') character = static_cast<char>(character - 'A' + 'a');
    }
    return text;
}

// The scanners below read ASCII: a word character is a letter, a digit or
// an underscore, as in an identifier.
bool is_word(char character) {
    const bool letter = (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z');
    const bool word = letter || (character >= '0' && character <= '9') || character == '_';
    return word;
}

bool is_digit(char character) {
    const bool digit = character >= '0' && character <= '9';
    return digit;
}

bool is_hex(char character) {
    const bool hex = (character >= '0' && character <= '9') || (character >= 'a' && character <= 'f') ||
                     (character >= 'A' && character <= 'F');
    return hex;
}

bool is_space(char character) {
    const bool space = character == ' ' || character == '\t' || character == '\r' || character == '\f' ||
                       character == '\v';
    return space;
}

std::size_t skip_spaces(std::string_view line, std::size_t at) {
    while (at < line.size() && is_space(line[at])) ++at;
    return at;
}

// Whether no word character comes right before `at` (the start of a word).
bool starts_word(std::string_view line, std::size_t at) {
    const bool starts = at == 0U || !is_word(line[at - 1U]);
    return starts;
}

// Whether no word character is at `at` (the end of a word).
bool ends_word(std::string_view line, std::size_t at) {
    const bool ends = at >= line.size() || !is_word(line[at]);
    return ends;
}

// The hex colours in `line`: a '#', then between `fewest` and `most` hex
// digits that end the word. Each is the '#' and its digits.
std::vector<std::string_view> hex_colours(std::string_view line, std::size_t fewest, std::size_t most) {
    std::vector<std::string_view> colours{};
    for (std::size_t at = line.find('#'); at != std::string_view::npos; at = line.find('#', at + 1U)) {
        std::size_t end = at + 1U;
        while (end < line.size() && is_hex(line[end])) ++end;
        const std::size_t digits = end - at - 1U;
        if (digits >= fewest && digits <= most && ends_word(line, end)) colours.push_back(line.substr(at, end - at));
    }
    return colours;
}

// Whether `word` starts a word at some place in `line` and `after` accepts
// what follows it there.
bool word_then(std::string_view line, std::string_view word, bool (*after)(std::string_view rest)) {
    for (std::size_t at = line.find(word); at != std::string_view::npos; at = line.find(word, at + 1U)) {
        if (starts_word(line, at) && after(line.substr(at + word.size()))) return true;
    }
    return false;
}

bool opens_call(std::string_view rest) {
    const std::size_t at = skip_spaces(rest, 0U);
    const bool opens = at < rest.size() && rest[at] == '(';
    return opens;
}

bool assigns(std::string_view rest) {
    const std::size_t at = skip_spaces(rest, 0U);
    const bool assigned = at < rest.size() && rest[at] == '=';
    return assigned;
}

bool ends_here(std::string_view rest) {
    const bool ends = ends_word(rest, 0U);
    return ends;
}

// A colour written as a literal: a hex colour, a CSS colour function, or a
// GUI.Forms Color made from components (Color::rgba, Color::rgb,
// Color::from, or a Color braced initialiser).
bool has_colour_literal(std::string_view line) {
    if (!hex_colours(line, 3U, 8U).empty()) return true;
    constexpr std::array<std::string_view, 10> functions{"rgb", "rgba", "hsl", "hsla", "hwb",
                                                         "lab", "lch", "oklab", "oklch", "color"};
    for (const std::string_view function : functions) {
        if (word_then(line, function, opens_call)) return true;
    }
    constexpr std::string_view type = "Color";
    for (std::size_t at = line.find(type); at != std::string_view::npos; at = line.find(type, at + 1U)) {
        std::size_t next = skip_spaces(line, at + type.size());
        if (next < line.size() && line[next] == '{') return true;
        if (line.substr(next, 2U) != "::") continue;
        next = skip_spaces(line, next + 2U);
        constexpr std::array<std::string_view, 3> makers{"rgba", "rgb", "from"};
        for (const std::string_view maker : makers) {
            if (line.substr(next, maker.size()) == maker && ends_word(line, next + maker.size())) return true;
        }
    }
    return false;
}

// A form or composite attribute, or a property written in code, that sets
// a control's colour directly.
bool has_colour_property(std::string_view line) {
    constexpr std::array<std::string_view, 6> attributes{"back-color",           "fore-color",
                                                         "lamp-color",           "authored-background",
                                                         "authored-foreground",  "content-color"};
    for (const std::string_view attribute : attributes) {
        if (word_then(line, attribute, assigns)) return true;
    }
    constexpr std::array<std::string_view, 5> properties{"back_color", "fore_color", "lamp_color", "set_back_color",
                                                         "set_fore_color"};
    for (const std::string_view property : properties) {
        if (word_then(line, property, ends_here)) return true;
    }
    return false;
}

// A palette property's line, `--lodestar-<name>: #rrggbb;` and nothing else:
// its hex colour, or empty.
std::string_view palette_colour(std::string_view line) {
    constexpr std::string_view prefix = "--lodestar-";
    std::size_t at = skip_spaces(line, 0U);
    if (line.substr(at, prefix.size()) != prefix) return {};
    at += prefix.size();
    const std::size_t name = at;
    while (at < line.size() &&
           ((line[at] >= 'a' && line[at] <= 'z') || (line[at] >= '0' && line[at] <= '9') || line[at] == '-')) {
        ++at;
    }
    if (at == name) return {};
    at = skip_spaces(line, at);
    if (at >= line.size() || line[at] != ':') return {};
    at = skip_spaces(line, at + 1U);
    const std::size_t colour = at;
    if (at >= line.size() || line[at] != '#') return {};
    ++at;
    while (at < line.size() && is_hex(line[at])) ++at;
    if (at - colour != 7U) return {};
    const std::size_t colour_end = at;
    at = skip_spaces(line, at);
    if (at >= line.size() || line[at] != ';') return {};
    if (skip_spaces(line, at + 1U) != line.size()) return {};
    return line.substr(colour, colour_end - colour);
}

// A CSS length: a number (digits, a fraction, or both) with a unit that no
// letter, digit or hyphen continues.
bool has_length(std::string_view line) {
    constexpr std::array<std::string_view, 16> units{"px", "pt", "pc", "em", "rem", "ex", "ch", "vw",
                                                     "vh", "vmin", "vmax", "cm", "mm", "in", "q", "%"};
    for (std::size_t at = 0U; at < line.size(); ++at) {
        std::size_t end = at;
        if (is_digit(line[at]) && starts_word(line, at)) {
            while (end < line.size() && is_digit(line[end])) ++end;
            if (end + 1U < line.size() && line[end] == '.' && is_digit(line[end + 1U])) {
                end += 1U;
                while (end < line.size() && is_digit(line[end])) ++end;
            }
        } else if (line[at] == '.' && at + 1U < line.size() && is_digit(line[at + 1U])) {
            end = at + 1U;
            while (end < line.size() && is_digit(line[end])) ++end;
        } else {
            continue;
        }
        for (const std::string_view unit : units) {
            if (line.substr(end, unit.size()) != unit) continue;
            // Not continued by a letter, a digit or a hyphen.
            const std::size_t after = end + unit.size();
            const bool continued =
                after < line.size() && line[after] != '_' && (is_word(line[after]) || line[after] == '-');
            if (!continued) return true;
        }
    }
    return false;
}

void test_no_colour_outside_the_palette() {
    std::vector<std::string> found{};
    const std::vector<std::filesystem::path> files = composite_documents();
    for (const std::filesystem::path& file : files) {
        const std::string text = test_support::read_text_file(file);
        require(!text.empty(), "a bridge composite is read: " + file.string());
        const std::string code = without_comments(text);
        find_lines(file.filename().string(), code, has_colour_literal, found);
        find_lines(file.filename().string(), code, has_colour_property, found);
    }
    // The sheet: a colour literal is a palette property's value, or, in the
    // role blocks (a role cannot read a property that varies by scheme), one
    // of those values restated.
    const std::string sheet = without_comments(test_support::read_text_file(std::string(GUI_FORMS_BRIDGE_THEME_SHEET)));
    require(!sheet.empty(), "the Lodestar sheet is read");
    std::set<std::string> palette{};
    {
        std::istringstream lines(sheet);
        std::string line{};
        while (std::getline(lines, line)) {
            const std::string_view colour = palette_colour(line);
            if (!colour.empty()) palette.insert(lowercase(std::string(colour)));
        }
    }
    std::istringstream lines(sheet);
    std::string line{};
    std::size_t number = 0U;
    while (std::getline(lines, line)) {
        ++number;
        if (!has_colour_literal(line) || !palette_colour(line).empty()) continue;
        bool restated = true;
        std::size_t literals = 0U;
        for (const std::string_view literal : hex_colours(line, 6U, 6U)) {
            ++literals;
            restated = restated && palette.contains(lowercase(std::string(literal)));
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
    const std::string sheet = without_comments(test_support::read_text_file(std::string(GUI_FORMS_BRIDGE_THEME_SHEET)));
    std::vector<std::string> found{};
    find_lines("lodestar.theme.css", sheet, has_length, found);
    std::string report{};
    for (const std::string& entry : found) report += "\n  " + entry;
    require(found.empty(), "the Lodestar sheet sets lengths:" + report);
}

// Whether `control` is `ancestor` or lies below it.
bool within(const Control::Ptr& control, const Control& ancestor) {
    Control::Ptr walk = control;
    while (walk != nullptr) {
        if (walk.get() == &ancestor) return true;
        walk = (*walk).parent();
    }
    return false;
}

void test_the_composites_reflow_under_the_theme() {
    const std::string sheet = test_support::read_text_file(std::string(GUI_FORMS_BRIDGE_THEME_SHEET));
    require(!sheet.empty(), "the Lodestar sheet is read");
    const std::shared_ptr<FlexPanel> row = make_control<FlexPanel>(StableId("bridge.set"));
    (*row).flex_wrap = FlexWrap::wrap;
    (*row).align_items = LayoutAlignment::flex_start;
    (*row).auto_scroll = true;
    const std::vector<std::shared_ptr<CompositeControl>> composites = test_support::make_bridge_composites();
    for (const std::shared_ptr<CompositeControl>& composite : composites) (*row).add_child(composite);
    static_cast<void>((*row).set_theme_sheet(sheet, "lodestar"));
    CarlitoProportions metrics;
    Window window(row, Size{1000.0, 800.0});
    window.set_text_metrics_provider(&metrics);
    window.perform_layout();
    require(!(*row).theme_sheet_pending() && (*row).theme_override() != nullptr,
            "the Lodestar sheet compiles and applies to the control it is set on");
    std::string report{};
    for (const double scale : {1.0, 1.25, 1.5, 1.75, 2.0}) {
        window.set_text_scale(scale);
        window.perform_layout();
        const stxlib::View<OverflowRecord> records = window.overflow_records();
        for (std::size_t index = 0U; index < records.count(); ++index) {
            const OverflowRecord& record = records[index];
            const Control::Ptr owner = window.overflow_owner(record);
            for (const std::shared_ptr<CompositeControl>& composite : composites) {
                if (owner == nullptr || !within(owner, *composite)) continue;
                report += "\n  " + std::string((*composite).stable_id().value()) + " at text scale " +
                          std::to_string(scale) + ": " + std::string((*owner).stable_id().value()) + " (content " +
                          std::to_string(record.content_extent.width) + " x " +
                          std::to_string(record.content_extent.height) + ", viewport " +
                          std::to_string(record.viewport_extent.width) + " x " +
                          std::to_string(record.viewport_extent.height) + ")";
            }
        }
    }
    window.set_text_metrics_provider(nullptr);
    require(report.empty(), "a bridge composite overflows:" + report);
}

} // namespace

int main() {
    try {
        test_every_composite_has_a_contract_a_natural_size_and_a_baseline();
        test_no_colour_outside_the_palette();
        test_the_theme_sets_no_lengths();
        test_the_composites_reflow_under_the_theme();
        std::cout << "gui_forms_bridge_panels_tests: all tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "gui_forms_bridge_panels_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
