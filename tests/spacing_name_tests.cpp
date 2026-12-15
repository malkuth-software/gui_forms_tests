// Spacing named by relationship (gui-study item 22). Each test hunts a
// class:
// - the names are the table's, in order, each a fixed multiple of the
//   root font size, strictly growing;
// - in every place the layout language reads a length (gaps, padding,
//   margins, sizes, flex-basis, calc operands), every name reads exactly
//   as its rem equivalent, so it follows the root font size;
// - a form's insets and size attributes take names in logical pixels at
//   the reference root font size, and refuse an unknown word.

#include "src/core/form_language/form_model/form_model.hpp"
#include "src/core/form_language/form_xml/form_xml.hpp"
#include "src/core/layout/style_reader/layout_style_reader.hpp"
#include "src/core/theme_language/diagnostics/theme_diagnostics.hpp"
#include "src/core/theme_language/source_text/theme_source_text.hpp"

#include "gui_forms/controls/grid_panel.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/layout/spacing/spacing.hpp"
#include "gui_forms/layout/style/layout_style.hpp"

#include <array>
#include <cstddef>
#include <exception>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>

using gui_forms::BindingValue;
using gui_forms::Insets;
using gui_forms::LayoutStyle;
using gui_forms::SpacingName;
using gui_forms::form_language::FormModel;
using gui_forms::form_language::FormModelOutcome;
using gui_forms::form_language::FormProperty;
using gui_forms::form_language::FormSchema;
using gui_forms::form_language::FormSyntax;
using gui_forms::form_language::form_control_type;
using gui_forms::form_language::read_form_model;
using gui_forms::layout_style::LayoutStyleReader;
using gui_forms::layout_style::StyleReadOutcome;
using gui_forms::layout_style::describe_layout_style;
using gui_forms::theme_language::ThemeDiagnosticList;
using gui_forms::theme_language::ThemeSource;

namespace {

int failures = 0;

void require(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

void test_table() {
    constexpr std::array<std::string_view, 7U> names{
        {"optical", "part", "related", "group", "groups", "section", "region"}};
    constexpr std::array<double, 7U> rems{{0.125, 0.25, 0.5, 0.75, 1.0, 1.5, 2.0}};
    for (std::size_t index = 0U; index < names.size(); ++index) {
        const SpacingName& entry = gui_forms::spacing_names[index];
        require(entry.name == names[index] && entry.rem == rems[index] &&
                    gui_forms::spacing_named(entry.name) == entry.spacing &&
                    gui_forms::spacing_rem(entry.spacing) == entry.rem &&
                    gui_forms::spacing_name(entry.spacing) == entry.name,
                std::string(names[index]) + " is the table's");
        if (index > 0U) {
            require(entry.rem > gui_forms::spacing_names[index - 1U].rem, "the names grow in order");
        }
    }
    require(!gui_forms::spacing_named("medium").has_value(), "no other word names a spacing");
}

// `templated` with every `@` replaced by `word`.
std::string written(std::string_view templated, std::string_view word) {
    std::string text{};
    for (const char character : templated) {
        if (character == '@') {
            text += word;
        } else {
            text.push_back(character);
        }
    }
    return text;
}

std::string rem_of(double rem) {
    std::ostringstream text{};
    text << rem << "rem";
    return text.str();
}

void test_every_length_place() {
    constexpr std::array<std::string_view, 14U> places{{
        "column-gap: @",
        "row-gap: @",
        "gap: @ @",
        "padding: @",
        "padding: @ 0 @ 0",
        "padding-left: @",
        "margin: @",
        "margin-top: @",
        "width: @",
        "min-height: @",
        "max-width: @",
        "flex-basis: @",
        "width: calc(100% - @)",
        "height: calc(@ * 2 + 1px)",
    }};
    LayoutStyleReader reader;
    ThemeDiagnosticList diagnostics;
    for (const SpacingName& entry : gui_forms::spacing_names) {
        for (const std::string_view place : places) {
            const std::string named = written(place, entry.name);
            const std::string measured = written(place, rem_of(entry.rem));
            LayoutStyle by_name{};
            LayoutStyle by_rem{};
            diagnostics.clear();
            const StyleReadOutcome first = reader.read_inline_style(ThemeSource{"inline:name", named}, by_name,
                                                                    diagnostics);
            const StyleReadOutcome second = reader.read_inline_style(ThemeSource{"inline:rem", measured}, by_rem,
                                                                     diagnostics);
            require(first == StyleReadOutcome::applied && second == StyleReadOutcome::applied,
                    "\"" + named + "\" reads");
            require(describe_layout_style(by_name, LayoutStyle{}) == describe_layout_style(by_rem, LayoutStyle{}),
                    "\"" + named + "\" reads as \"" + measured + "\"");
        }
    }
    LayoutStyle unknown{};
    diagnostics.clear();
    require(reader.read_inline_style(ThemeSource{"inline:unknown", "column-gap: roomy"}, unknown, diagnostics) !=
                StyleReadOutcome::applied,
            "a word that names no spacing is refused where a length is read");
}

FormSchema spacing_schema() {
    FormSchema schema{};
    schema.types.push_back(form_control_type<gui_forms::GridPanel>("grid_panel"));
    schema.types.push_back(form_control_type<gui_forms::Panel>("panel"));
    return schema;
}

struct Built final {
    std::string text{};
    ThemeSource source{};
    FormSyntax syntax{};
    FormModel model{};
    ThemeDiagnosticList diagnostics{};
};

FormModelOutcome build(Built& built, std::string_view attributes, const FormSchema& schema) {
    built.text = "<panel xmlns=\"urn:gui-forms:form:1\" id=\"root\" " + std::string(attributes) + "/>\n";
    built.source.file = "spacing.form";
    built.source.text = built.text;
    built.diagnostics.clear();
    const FormModelOutcome outcome =
        read_form_model(built.source, built.syntax, schema, built.model, built.diagnostics);
    return outcome;
}

void test_form_attributes() {
    const FormSchema schema = spacing_schema();
    const double reference = gui_forms::spacing_reference_root_font_size;
    for (const SpacingName& outer : gui_forms::spacing_names) {
        for (const SpacingName& inner : gui_forms::spacing_names) {
            Built built{};
            const std::string attribute =
                "padding=\"" + std::string(outer.name) + " " + std::string(inner.name) + "\"";
            const FormModelOutcome outcome = build(built, attribute, schema);
            require(outcome == FormModelOutcome::model_built, attribute + " builds");
            const double vertical = outer.rem * reference;
            const double horizontal = inner.rem * reference;
            bool found = false;
            for (const FormProperty& property : built.model.properties) {
                if (property.value == BindingValue{Insets{horizontal, vertical, horizontal, vertical}}) {
                    found = true;
                }
            }
            require(found, attribute + " is the names' pixels at the reference root font size");
        }
    }
    Built mixed{};
    require(build(mixed, "padding=\"related 3 group 4\"", schema) == FormModelOutcome::model_built,
            "names and pixel counts mix in one insets value");
    Built unknown{};
    require(build(unknown, "padding=\"roomy\"", schema) == FormModelOutcome::refused,
            "a word that names no spacing is refused in an insets value");
}

} // namespace

int main() {
    try {
        test_table();
        test_every_length_place();
        test_form_attributes();
    } catch (const std::exception& failure) {
        std::cerr << "FAIL: " << failure.what() << '\n';
        return 1;
    }
    if (failures != 0) {
        std::cerr << failures << " spacing name checks failed\n";
        return 1;
    }
    std::cout << "spacing name tests passed\n";
    return 0;
}
