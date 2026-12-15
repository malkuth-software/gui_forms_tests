// Spacing named by relationship (gui-study item 22; owner, 2026-12-14:
// the font size controls text only). Each test hunts a class:
// - the names are the table's, in order, each a fixed length in logical
//   pixels, strictly growing;
// - in every place the layout language reads a length (gaps, padding,
//   margins, sizes, flex-basis, calc operands), every name reads exactly
//   as its pixel length;
// - a form's insets and size attributes take names as the same lengths,
//   and refuse an unknown word;
// - laid out, every name stays put when the root font moves (the text
//   scale): text re-measures and rem lengths grow, named gaps and padding
//   do not.

#include "src/core/form_language/form_model/form_model.hpp"
#include "src/core/form_language/form_xml/form_xml.hpp"
#include "src/core/layout/style_reader/layout_style_reader.hpp"
#include "src/core/theme_language/diagnostics/theme_diagnostics.hpp"
#include "src/core/theme_language/source_text/theme_source_text.hpp"

#include "gui_forms/controls/flex_panel.hpp"
#include "gui_forms/controls/grid_panel.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/layout/spacing/spacing.hpp"
#include "gui_forms/layout/style/layout_style.hpp"
#include "gui_forms/window.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <exception>
#include <iostream>
#include <memory>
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
    constexpr std::array<double, 7U> lengths{{2.0, 4.0, 8.0, 12.0, 16.0, 24.0, 32.0}};
    for (std::size_t index = 0U; index < names.size(); ++index) {
        const SpacingName& entry = gui_forms::spacing_names[index];
        require(entry.name == names[index] && entry.length == lengths[index] &&
                    gui_forms::spacing_named(entry.name) == entry.spacing &&
                    gui_forms::spacing_length(entry.spacing) == entry.length &&
                    gui_forms::spacing_name(entry.spacing) == entry.name,
                std::string(names[index]) + " is the table's");
        if (index > 0U) {
            require(entry.length > gui_forms::spacing_names[index - 1U].length, "the names grow in order");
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

std::string pixels_of(double length) {
    std::ostringstream text{};
    text << length << "px";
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
            const std::string measured = written(place, pixels_of(entry.length));
            LayoutStyle by_name{};
            LayoutStyle by_pixels{};
            diagnostics.clear();
            const StyleReadOutcome first = reader.read_inline_style(ThemeSource{"inline:name", named}, by_name,
                                                                    diagnostics);
            const StyleReadOutcome second = reader.read_inline_style(ThemeSource{"inline:px", measured}, by_pixels,
                                                                     diagnostics);
            require(first == StyleReadOutcome::applied && second == StyleReadOutcome::applied,
                    "\"" + named + "\" reads");
            require(describe_layout_style(by_name, LayoutStyle{}) == describe_layout_style(by_pixels, LayoutStyle{}),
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
    for (const SpacingName& outer : gui_forms::spacing_names) {
        for (const SpacingName& inner : gui_forms::spacing_names) {
            Built built{};
            const std::string attribute =
                "padding=\"" + std::string(outer.name) + " " + std::string(inner.name) + "\"";
            const FormModelOutcome outcome = build(built, attribute, schema);
            require(outcome == FormModelOutcome::model_built, attribute + " builds");
            const double vertical = outer.length;
            const double horizontal = inner.length;
            bool found = false;
            for (const FormProperty& property : built.model.properties) {
                if (property.value == BindingValue{Insets{horizontal, vertical, horizontal, vertical}}) {
                    found = true;
                }
            }
            require(found, attribute + " is the names' fixed lengths");
        }
    }
    Built mixed{};
    require(build(mixed, "padding=\"related 3 group 4\"", schema) == FormModelOutcome::model_built,
            "names and pixel counts mix in one insets value");
    Built unknown{};
    require(build(unknown, "padding=\"roomy\"", schema) == FormModelOutcome::refused,
            "a word that names no spacing is refused in an insets value");
}

// A row with `name`'s length as its padding and `name` as its gap: a
// caption, then a box one rem wide, the root font's size.
struct Row final {
    std::shared_ptr<gui_forms::FlexPanel> panel{};
    std::shared_ptr<gui_forms::Label> caption{};
    std::shared_ptr<gui_forms::Control> box{};
};

Row named_row(const SpacingName& entry) {
    Row row{};
    const std::string id = "spacing." + std::string(entry.name);
    row.panel = gui_forms::make_control<gui_forms::FlexPanel>(gui_forms::StableId(id));
    (*row.panel).auto_scroll = false;
    // A panel's padding is its own padding property, not its style (the
    // style refuses padding lengths); a form writes it by name
    // (padding="related"), which the form checks above cover.
    (*row.panel).padding = Insets{entry.length, entry.length, entry.length, entry.length};
    (*row.panel).set_property_value(
        "style", BindingValue{"flex-direction: row; align-items: start; column-gap: " + std::string(entry.name)});
    row.caption = gui_forms::make_control<gui_forms::Label>(gui_forms::StableId(id + ".caption"), "Spacing");
    row.box = gui_forms::make_control<gui_forms::Control>(gui_forms::StableId(id + ".box"));
    (*row.caption).margin = Insets{0.0, 0.0, 0.0, 0.0};
    (*row.box).margin = Insets{0.0, 0.0, 0.0, 0.0};
    (*row.panel).add_child(row.caption);
    (*row.panel).add_child(row.box);
    (*row.panel).set_child_property_value(*row.box, "item_style",
                                          BindingValue{std::string("width: 1rem; height: 4px")});
    return row;
}

bool near(double left, double right) {
    return std::abs(left - right) <= 0.01;
}

void test_names_follow_no_font() {
    constexpr std::array<double, 3U> text_scales{{1.5, 2.0, 1.0}};
    for (const SpacingName& entry : gui_forms::spacing_names) {
        const Row row = named_row(entry);
        gui_forms::Window window(row.panel, gui_forms::Size{1200.0, 300.0});
        window.perform_layout();
        double root_font = (*row.panel).layout_font().size;
        double caption_width = (*row.caption).arranged_bounds().width;
        for (const double scale : text_scales) {
            window.set_text_scale(scale);
            window.perform_layout();
            const std::string where = std::string(entry.name) + " at text scale " + std::to_string(scale);
            const double moved_font = (*row.panel).layout_font().size;
            require(!near(moved_font, root_font), where + ": the root font moved");
            require(!near((*row.caption).arranged_bounds().width, caption_width), where + ": the text re-measured");
            require(near((*row.box).arranged_bounds().width, moved_font),
                    where + ": a rem length follows the root font");
            const gui_forms::Rect first = (*row.caption).arranged_bounds();
            const gui_forms::Rect second = (*row.box).arranged_bounds();
            require(near(first.x, entry.length) && near(first.y, entry.length),
                    where + ": the named padding is its fixed length");
            require(near(second.x - (first.x + first.width), entry.length),
                    where + ": the named gap is its fixed length");
            root_font = moved_font;
            caption_width = first.width;
        }
    }
}

} // namespace

int main() {
    try {
        test_table();
        test_every_length_place();
        test_form_attributes();
        test_names_follow_no_font();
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
