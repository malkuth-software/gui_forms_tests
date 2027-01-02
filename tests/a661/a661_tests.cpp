// GUI.Forms A661 (gui_forms.a661): ARINC 661 definition files read,
// translated to forms, and addressed in process. Each test hunts a class:
//
// - round trip: every widget type the widget map marks translated is read
//   from a DF, written as a form the form compiler accepts, loaded, and
//   found at its address with its geometry and its value; a type marked
//   translated without a sample here fails the test.
// - refusals: each kind of construct the reader or the translation does
//   not take is refused with the line and column it was written at, and a
//   definition with refusals is never translated.
// - addresses: unique, sorted, a function of the address alone, unchanged
//   by reordering, and disjoint between applications.
// - in process: no write by the application through the display raises an
//   event, for every parameter of every translated widget; every crew
//   change on a routed property raises its ARINC 661 event at its address.
// - event contract: every translated widget routes exactly the events
//   ARINC 661 defines for its type (widget_events), and the display
//   observes every route.
// - crew events: every route of every translated widget, driven as the
//   crew would (a press, a choice, a scroll, an edit session opened,
//   validated, aborted), raises its event at its address with its payload
//   kind; inside an edit session nothing else is raised.
// - flow: a DF translated in the flow layout as a control tree compiles,
//   loads as a detached tree, and places only pictures and active areas.
// - flow in a window: a display of several layers, mounted under a container
//   of a program's own, answers at every layer's address, raises a press as
//   its event, and reflows at 100 % to 200 % text scale with nothing in it
//   overflowing unanswered.

#include "engine_room_definition.hpp"

#include "gui_forms/a661.hpp"

#include "gui_forms/binding/value/binding_value.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/controls/button_base.hpp"
#include "gui_forms/controls/flex_panel.hpp"
#include "gui_forms/controls/list_box.hpp"
#include "gui_forms/controls/numeric_up_down.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/events/key_events/key_events.hpp"
#include "gui_forms/forms/form_documents/form_documents.hpp"
#include "gui_forms/layout/viewport_fit/viewport_fit.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace {

namespace a661 = gui_forms::a661;

int failures = 0;

void require(const bool condition, const std::string_view message) {
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}

// ---- the round-trip DF ---------------------------------------------------------

constexpr double pixels_per_unit = 0.048;
constexpr std::int64_t layer_width = 20000;
constexpr std::int64_t layer_height = 10000;
// The basic container's position in the panel, and so its extent.
constexpr std::int64_t container_x = 1000;
constexpr std::int64_t container_y = 1000;
constexpr std::int64_t container_width = layer_width - container_x;
constexpr std::int64_t container_height = layer_height - container_y;
constexpr std::int64_t leaf_width = 2500;
constexpr std::int64_t leaf_height = 1000;

// One leaf widget: its type, its properties besides ident and geometry,
// and one property of the loaded control with the value it must have.
struct Sample final {
    std::string_view type;
    std::string_view model;
    std::string_view property;
    std::string_view expected;
};

constexpr Sample samples[] = {
    {"A661_LABEL",
     "<prop name=\"Anonymous\" value=\"A661_FALSE\"/><prop name=\"Visible\" value=\"A661_TRUE\"/>"
     "<prop name=\"RotationAngle\" value=\"0.0\"/><prop name=\"StyleSet\" value=\"0\"/>"
     "<prop name=\"MaxStringLength\" value=\"20\"/><prop name=\"MotionAllowed\" value=\"A661_FALSE\"/>"
     "<prop name=\"Font\" value=\"1\"/><prop name=\"ColorIndex\" value=\"2\"/>"
     "<prop name=\"Alignment\" value=\"A661_LEFT\"/><prop name=\"LabelString\" value=\"ALT HOLD\"/>",
     "text", "ALT HOLD"},
    {"A661_PUSH_BUTTON",
     "<prop name=\"Enable\" value=\"A661_TRUE\"/><prop name=\"Visible\" value=\"A661_TRUE\"/>"
     "<prop name=\"StyleSet\" value=\"0\"/><prop name=\"NextFocusedWidget\" value=\"12\"/>"
     "<prop name=\"MaxStringLength\" value=\"10\"/><prop name=\"AutomaticFocusMotion\" value=\"A661_FALSE\"/>"
     "<prop name=\"Alignment\" value=\"A661_CENTER\"/><prop name=\"LabelString\" value=\"ENGAGE\"/>",
     "text", "ENGAGE"},
    {"A661_PICTURE_PUSH_BUTTON",
     "<prop name=\"Enable\" value=\"A661_TRUE\"/><prop name=\"StyleSet\" value=\"3\"/>"
     "<prop name=\"PictureReference\" value=\"7\"/><prop name=\"PicturePosition\" value=\"A661_LEFT\"/>"
     "<prop name=\"Alignment\" value=\"A661_RIGHT\"/><prop name=\"LabelString\" value=\"MAP\"/>",
     "text", "MAP"},
    {"A661_CHECK_BUTTON",
     "<prop name=\"Enable\" value=\"A661_TRUE\"/><prop name=\"CheckButtonState\" value=\"A661_SELECTED\"/>"
     "<prop name=\"Alignment\" value=\"A661_CENTER\"/><prop name=\"LabelString\" value=\"TCAS\"/>",
     "checked", "true"},
    {"A661_TOGGLE_BUTTON",
     "<prop name=\"InnerState\" value=\"A661_UNSELECTED\"/><prop name=\"AlternateFlag\" value=\"A661_TRUE\"/>"
     "<prop name=\"String\" value=\"ON\"/><prop name=\"AlternateString\" value=\"OFF\"/>",
     "checked", "false"},
    {"A661_SLIDER",
     "<prop name=\"MinValue\" value=\"0.0\"/><prop name=\"MaxValue\" value=\"1000.0\"/>"
     "<prop name=\"Value\" value=\"500.0\"/><prop name=\"MajorTickInterval\" value=\"100.0\"/>"
     "<prop name=\"Orientation\" value=\"A661_LEFT_TO_RIGHT\"/>",
     "value", "500"},
    {"A661_COMBO_BOX",
     "<prop name=\"SelectedEntry\" value=\"2\"/>"
     "<arrayprop name=\"EntryList\"><entry value=\"ONE\"/><entry value=\"TWO\"/>"
     "<entry value=\"THREE FOUR\"/></arrayprop>",
     "selected_index", "1"},
    {"A661_EDIT_BOX_TEXT",
     "<prop name=\"ReportAllChanges\" value=\"A661_FALSE\"/><prop name=\"LabelString\" value=\"KJFK\"/>", "text",
     "KJFK"},
    {"A661_EDIT_BOX_NUMERIC",
     "<prop name=\"MinValue\" value=\"0.0\"/><prop name=\"MaxValue\" value=\"50000.0\"/>"
     "<prop name=\"Value\" value=\"12000.0\"/><prop name=\"TicsFine\" value=\"100.0\"/>"
     "<prop name=\"Alignment\" value=\"A661_RIGHT\"/><prop name=\"LegendRemoved\" value=\"A661_TRUE\"/>"
     "<prop name=\"FormatString\" value=\"%5d\"/>",
     "value", "12000"},
    {"A661_SCROLL_LIST",
     "<prop name=\"SelectedEntry\" value=\"1\"/>"
     "<arrayprop name=\"EnableArray\"><entry value=\"A661_TRUE\"/><entry value=\"A661_TRUE\"/></arrayprop>"
     "<arrayprop name=\"LabelStringArray\"><entry value=\"KBOS\"/><entry value=\"KJFK\"/></arrayprop>",
     "visible", "true"},
    {"A661_PICTURE", "<prop name=\"Visible\" value=\"A661_TRUE\"/><prop name=\"PictureReference\" value=\"5\"/>",
     "visible", "true"},
    {"A661_ACTIVE_AREA", "<prop name=\"Enable\" value=\"A661_FALSE\"/><prop name=\"StyleSet\" value=\"0\"/>",
     "enabled", "false"},
};

constexpr std::size_t sample_count = sizeof(samples) / sizeof(samples[0]);
constexpr std::uint16_t panel_ident = 1U;
constexpr std::uint16_t container_ident = 2U;
constexpr std::uint16_t first_leaf_ident = 10U;

[[nodiscard]] std::int64_t leaf_x(const std::size_t index) {
    return 200 + 3000 * static_cast<std::int64_t>(index % 6U);
}

[[nodiscard]] std::int64_t leaf_y(const std::size_t index) {
    return 500 + 3000 * static_cast<std::int64_t>(index / 6U);
}

void append_prop(std::string& text, const std::string_view name, const std::string& value) {
    text.append("<prop name=\"");
    text.append(name);
    text.append("\" value=\"");
    text.append(value);
    text.append("\"/>");
}

// One leaf, at `index` among the samples.
void append_leaf(std::string& text, const std::size_t index) {
    const Sample& sample = samples[index];
    text.append("      <a661_widget name=\"leaf\" type=\"");
    text.append(sample.type);
    text.append("\"><model>");
    append_prop(text, "WidgetIdent", std::to_string(first_leaf_ident + index));
    append_prop(text, "PosX", std::to_string(leaf_x(index)));
    append_prop(text, "PosY", std::to_string(leaf_y(index)));
    append_prop(text, "SizeX", std::to_string(leaf_width));
    append_prop(text, "SizeY", std::to_string(leaf_height));
    text.append(sample.model);
    text.append("</model></a661_widget>\n");
}

// A DF of application `application` with one layer: a panel holding a
// basic container holding every sample, in `order` (indices into samples).
[[nodiscard]] std::string round_trip_definition(const std::uint16_t application,
                                                const std::vector<std::size_t>& order) {
    std::string text = "<a661_df name=\"Round trip\" library_version=\"0\" supp_version=\"6\">\n";
    text.append("<model>");
    append_prop(text, "ApplicationId", std::to_string(application));
    text.append("</model>\n<a661_layer name=\"main\"><model>");
    append_prop(text, "LayerId", "1");
    append_prop(text, "ContextNumber", "0");
    append_prop(text, "Width", std::to_string(layer_width));
    append_prop(text, "Height", std::to_string(layer_height));
    text.append("</model>\n");
    text.append("  <a661_widget name=\"frame\" type=\"A661_PANEL\"><model>");
    append_prop(text, "WidgetIdent", std::to_string(panel_ident));
    text.append("<prop name=\"Enable\" value=\"A661_TRUE\"/><prop name=\"Visible\" value=\"A661_TRUE\"/>");
    append_prop(text, "PosX", "0");
    append_prop(text, "PosY", "0");
    append_prop(text, "SizeX", std::to_string(layer_width));
    append_prop(text, "SizeY", std::to_string(layer_height));
    text.append("<prop name=\"StyleSet\" value=\"1\"/></model>\n");
    text.append("    <a661_widget name=\"body\" type=\"A661_BASIC_CONTAINER\"><model>");
    append_prop(text, "WidgetIdent", std::to_string(container_ident));
    append_prop(text, "PosX", std::to_string(container_x));
    append_prop(text, "PosY", std::to_string(container_y));
    text.append("</model>\n");
    for (const std::size_t index : order) {
        append_leaf(text, index);
    }
    text.append("    </a661_widget>\n  </a661_widget>\n</a661_layer>\n</a661_df>\n");
    return text;
}

[[nodiscard]] std::vector<std::size_t> sample_order() {
    std::vector<std::size_t> order(sample_count);
    for (std::size_t index = 0U; index < sample_count; ++index) {
        order[index] = index;
    }
    return order;
}

[[nodiscard]] a661::Address address_of(const std::uint16_t application, const std::uint16_t widget) {
    a661::Address address{};
    address.application = application;
    address.layer = 1U;
    address.widget = widget;
    return address;
}

// The rect the form must give a widget of `width` x `height` units at
// (x, y) units in a parent `parent_height` units high.
[[nodiscard]] gui_forms::Rect expected_rect(const std::int64_t x, const std::int64_t y, const std::int64_t width,
                                            const std::int64_t height, const std::int64_t parent_height) {
    gui_forms::Rect rect{};
    rect.x = static_cast<double>(x) * pixels_per_unit;
    rect.y = static_cast<double>(parent_height - y - height) * pixels_per_unit;
    rect.width = static_cast<double>(width) * pixels_per_unit;
    rect.height = static_cast<double>(height) * pixels_per_unit;
    return rect;
}

[[nodiscard]] bool near(const double left, const double right) {
    const bool close = std::fabs(left - right) < 1e-6;
    return close;
}

[[nodiscard]] bool has_bounds(gui_forms::Control& control, const gui_forms::Rect& expected) {
    const std::optional<gui_forms::BindingValue> value = control.property_value("bounds");
    if (!value.has_value()) {
        return false;
    }
    const gui_forms::Rect* const rect = std::get_if<gui_forms::Rect>(&*value);
    if (rect == nullptr) {
        return false;
    }
    const bool same = near((*rect).x, expected.x) && near((*rect).y, expected.y) &&
                      near((*rect).width, expected.width) && near((*rect).height, expected.height);
    return same;
}

// A property's value as the text the samples expect: booleans as
// true/false, numbers in their shortest integral or decimal form.
[[nodiscard]] std::string value_text(const std::optional<gui_forms::BindingValue>& value) {
    if (!value.has_value()) {
        return "<none>";
    }
    const gui_forms::BindingValue& held = *value;
    const bool* const flag = std::get_if<bool>(&held);
    if (flag != nullptr) {
        return *flag ? "true" : "false";
    }
    const std::int64_t* const signed_number = std::get_if<std::int64_t>(&held);
    if (signed_number != nullptr) {
        return std::to_string(*signed_number);
    }
    const std::uint64_t* const unsigned_number = std::get_if<std::uint64_t>(&held);
    if (unsigned_number != nullptr) {
        return std::to_string(*unsigned_number);
    }
    const double* const number = std::get_if<double>(&held);
    if (number != nullptr) {
        double whole = 0.0;
        const double fraction = std::modf(*number, &whole);
        if (fraction == 0.0 && std::fabs(whole) < 1e15) {
            return std::to_string(static_cast<std::int64_t>(whole));
        }
        return std::to_string(*number);
    }
    const std::string* const text = std::get_if<std::string>(&held);
    if (text != nullptr) {
        return *text;
    }
    return "<other>";
}

struct Loaded final {
    std::optional<a661::TranslatedForm> form{};
    gui_forms::FormDocumentWindow window{};
};

// `text` read, translated and loaded; checks each step.
[[nodiscard]] Loaded load(const std::string& text, const std::string_view what) {
    Loaded loaded{};
    const a661::DefinitionRead read = a661::read_definition_xml(text);
    const a661::Definition* const definition = read.definition();
    require(definition != nullptr, std::string(what) + ": the DF reads");
    if (definition == nullptr) {
        return loaded;
    }
    for (const a661::Refusal& refusal : (*definition).refusals) {
        std::cerr << "  refusal " << a661::refusal_code_name(refusal.code) << " at " << refusal.position.line << ':'
                  << refusal.position.column << ' ' << refusal.construct << ": " << refusal.detail << '\n';
    }
    require((*definition).refusals.empty(), std::string(what) + ": the DF has no refusals");
    a661::TranslationOptions options{};
    options.pixels_per_unit = pixels_per_unit;
    const a661::Translation translation = a661::translate_definition(*definition, options);
    const a661::TranslatedForm* const form = translation.form();
    require(form != nullptr, std::string(what) + ": the DF translates");
    if (form == nullptr) {
        const std::vector<a661::Refusal>* const refusals = translation.refusals();
        for (const a661::Refusal& refusal : *refusals) {
            std::cerr << "  refusal " << a661::refusal_code_name(refusal.code) << " at " << refusal.position.line
                      << ':' << refusal.position.column << ' ' << refusal.construct << ": " << refusal.detail << '\n';
        }
        return loaded;
    }
    loaded.form = *form;
    const std::string& document = (*form).form_text;
    const gui_forms::FormDocumentSchema& schema = gui_forms::FormDocumentSchema::registry();
    const gui_forms::FormDocumentCheck check =
        gui_forms::check_form_document(schema, "a661.form", 9U, document.data(), document.size());
    for (stxlib::usize index = 0U; index < check.count(); ++index) {
        const gui_forms::FormDocumentDiagnostic found = check.diagnostic(index);
        std::cerr << "  form " << std::string_view(found.code_label.data(), found.code_label.count()) << " at "
                  << found.line << ':' << found.column << ' '
                  << std::string_view(found.detail.data(), found.detail.count()) << '\n';
    }
    require(check.compiled() && check.error_count() == 0U,
            std::string(what) + ": the form compiler accepts the translated form");
    loaded.window = gui_forms::load_form_document_window(schema, "a661.form", 9U, document.data(), document.size());
    require(loaded.window.window() != nullptr, std::string(what) + ": the translated form loads");
    return loaded;
}

void test_round_trip() {
    // Every translated type has a sample (the panel and the basic container
    // are the frame).
    for (const a661::WidgetType& type : a661::widget_types()) {
        if (type.status != a661::WidgetStatus::translated) {
            continue;
        }
        bool sampled = type.name == "A661_PANEL" || type.name == "A661_BASIC_CONTAINER";
        for (const Sample& sample : samples) {
            sampled = sampled || sample.type == type.name;
        }
        require(sampled, "round trip: the translated type " + std::string(type.name) + " has a sample");
    }
    for (const Sample& sample : samples) {
        const a661::WidgetType* const type = a661::find_widget_type(sample.type);
        require(type != nullptr && (*type).status == a661::WidgetStatus::translated,
                "round trip: the sample " + std::string(sample.type) + " is a translated type");
    }

    const Loaded loaded = load(round_trip_definition(1U, sample_order()), "round trip");
    if (!loaded.form.has_value() || loaded.window.window() == nullptr) {
        return;
    }
    const a661::AddressTable& table = (*loaded.form).table;
    gui_forms::Window& window = *loaded.window.window();
    // Layer, panel, container and every leaf, each at its address.
    require(table.entries().size() == 3U + sample_count, "round trip: one table entry per layer and widget");
    const gui_forms::ControlLookup panel = window.control(a661::stable_id_for(address_of(1U, panel_ident)));
    require(static_cast<bool>(panel) &&
                has_bounds(*panel.control, expected_rect(0, 0, layer_width, layer_height, layer_height)),
            "round trip: the panel's bounds");
    const gui_forms::ControlLookup container =
        window.control(a661::stable_id_for(address_of(1U, container_ident)));
    require(static_cast<bool>(container) &&
                has_bounds(*container.control, expected_rect(container_x, container_y, container_width,
                                                             container_height, layer_height)),
            "round trip: the basic container extends to its parent's far edges");
    for (std::size_t index = 0U; index < sample_count; ++index) {
        const Sample& sample = samples[index];
        const std::string what = "round trip: " + std::string(sample.type);
        const a661::Address address = address_of(1U, static_cast<std::uint16_t>(first_leaf_ident + index));
        const a661::AddressEntry* const entry = table.find(address);
        require(entry != nullptr && (*entry).widget_type == sample.type, what + " is in the table");
        const gui_forms::ControlLookup found = window.control(a661::stable_id_for(address));
        require(static_cast<bool>(found), what + " is found by its stable ID");
        if (!found) {
            continue;
        }
        gui_forms::Control& control = *found.control;
        require(has_bounds(control, expected_rect(leaf_x(index), leaf_y(index), leaf_width, leaf_height,
                                                  container_height)),
                what + " is placed from the bottom left, y up");
        const std::string value = value_text(control.property_value(sample.property));
        require(value == sample.expected,
                what + ": " + std::string(sample.property) + " is " + value + ", not " + std::string(sample.expected));
    }
}

// ---- refusals ------------------------------------------------------------------

// A DF with `layer_hole` after the layer's model and `definition_hole`
// after the layer, written to `supplement`.
[[nodiscard]] std::string refusal_definition(const std::string_view supplement, const std::string_view layer_hole,
                                             const std::string_view definition_hole) {
    std::string text = "<a661_df name=\"Refusals\" library_version=\"0\" supp_version=\"";
    text.append(supplement);
    text.append("\">\n<model><prop name=\"ApplicationId\" value=\"3\"/></model>\n");
    text.append("<a661_layer name=\"main\">\n<model><prop name=\"LayerId\" value=\"1\"/>"
                "<prop name=\"Width\" value=\"10000\"/><prop name=\"Height\" value=\"10000\"/></model>\n");
    text.append(layer_hole);
    text.append("</a661_layer>\n");
    text.append(definition_hole);
    text.append("</a661_df>\n");
    return text;
}

// A push button with full geometry and `extra` in its model.
[[nodiscard]] std::string button(const std::string_view ident, const std::string_view extra) {
    std::string text = "<a661_widget name=\"b\" type=\"A661_PUSH_BUTTON\">\n<model><prop name=\"WidgetIdent\" value=\"";
    text.append(ident);
    text.append("\"/><prop name=\"PosX\" value=\"0\"/><prop name=\"PosY\" value=\"0\"/>"
                "<prop name=\"SizeX\" value=\"1000\"/><prop name=\"SizeY\" value=\"500\"/>\n");
    text.append(extra);
    text.append("</model>\n</a661_widget>\n");
    return text;
}

// Where the `occurrence`-th `needle` starts in `text`, as the reader counts
// lines and columns (the text is ASCII).
[[nodiscard]] gui_forms::XmlSourcePosition position_of(const std::string& text, const std::string_view needle,
                                                       const std::size_t occurrence) {
    std::size_t offset = text.find(needle);
    for (std::size_t skipped = 1U; skipped < occurrence && offset != std::string::npos; ++skipped) {
        offset = text.find(needle, offset + 1U);
    }
    gui_forms::XmlSourcePosition position{};
    if (offset == std::string::npos) {
        return position;
    }
    std::size_t line_start = 0U;
    std::uint32_t line = 1U;
    for (std::size_t index = 0U; index < offset; ++index) {
        if (text[index] == '\n') {
            ++line;
            line_start = index + 1U;
        }
    }
    position.byte_offset = offset;
    position.line = line;
    position.column = static_cast<std::uint32_t>(offset - line_start + 1U);
    return position;
}

struct RefusalCase final {
    std::string_view name;
    std::string text;
    a661::RefusalCode code{a661::RefusalCode::unsupported_element};
    // The construct's first character, and which occurrence of it.
    std::string_view needle;
    std::size_t occurrence{1U};
    // Whether the reader refuses it (else only the translation does).
    bool read_refusal{true};
};

[[nodiscard]] bool refused_at(const std::vector<a661::Refusal>& refusals, const a661::RefusalCode code,
                              const gui_forms::XmlSourcePosition& position) {
    for (const a661::Refusal& refusal : refusals) {
        if (refusal.code == code && refusal.position.line == position.line &&
            refusal.position.column == position.column) {
            return true;
        }
    }
    return false;
}

void report_refusals(const std::vector<a661::Refusal>& refusals) {
    for (const a661::Refusal& refusal : refusals) {
        std::cerr << "  got " << a661::refusal_code_name(refusal.code) << " at " << refusal.position.line << ':'
                  << refusal.position.column << ' ' << refusal.construct << '\n';
    }
}

[[nodiscard]] std::vector<RefusalCase> refusal_cases() {
    std::vector<RefusalCase> cases{};
    const std::string_view none{};
    RefusalCase entry{};

    entry = RefusalCase{"an extension", refusal_definition("6", button("1", none), "<a661_extension type=\"X\"/>\n"),
                        a661::RefusalCode::unsupported_element, "<a661_extension"};
    cases.push_back(entry);
    entry = RefusalCase{"a symbol table",
                        refusal_definition("6", none, "<symboltable><symboldefn name=\"s\"/></symboltable>\n"),
                        a661::RefusalCode::unsupported_element, "<symboltable"};
    cases.push_back(entry);
    entry = RefusalCase{"a structured property",
                        refusal_definition("6", button("1", "<structprop name=\"S\"><field name=\"a\" value=\"1\"/>"
                                                            "</structprop>\n"),
                                           none),
                        a661::RefusalCode::unsupported_element, "<structprop"};
    cases.push_back(entry);
    entry = RefusalCase{"a coordinate entry",
                        refusal_definition("6", button("1", "<arrayprop name=\"Points\"><xyentry x=\"1\" y=\"2\"/>"
                                                            "</arrayprop>\n"),
                                           none),
                        a661::RefusalCode::unsupported_element, "<xyentry"};
    cases.push_back(entry);
    entry = RefusalCase{"an element of no vocabulary", refusal_definition("6", "<frobnicator/>\n", none),
                        a661::RefusalCode::unsupported_element, "<frobnicator"};
    cases.push_back(entry);
    entry = RefusalCase{"an attribute of no vocabulary",
                        refusal_definition("6", button("1", "<prop name=\"Font\" value=\"1\" unit=\"mm\"/>\n"), none),
                        a661::RefusalCode::unsupported_attribute, "unit="};
    cases.push_back(entry);
    entry = RefusalCase{"an ident out of range", refusal_definition("6", button("70000", none), none),
                        a661::RefusalCode::invalid_value, "<prop name=\"WidgetIdent\""};
    cases.push_back(entry);
    entry = RefusalCase{"a missing ident",
                        refusal_definition("6",
                                           "<a661_widget name=\"x\" type=\"A661_PUSH_BUTTON\"><model>"
                                           "<prop name=\"PosX\" value=\"0\"/></model></a661_widget>\n",
                                           none),
                        a661::RefusalCode::missing_property, "<a661_widget"};
    cases.push_back(entry);
    entry = RefusalCase{"a repeated property",
                        refusal_definition("6", button("1", "<prop name=\"PosX\" value=\"5\"/>\n"), none),
                        a661::RefusalCode::repeated_property, "<prop name=\"PosX\"", 2U};
    cases.push_back(entry);
    entry = RefusalCase{"a repeated ident", refusal_definition("6", button("4", none) + button("4", none), none),
                        a661::RefusalCode::repeated_ident, "<a661_widget", 2U};
    cases.push_back(entry);
    entry = RefusalCase{"a repeated layer",
                        refusal_definition("6", none,
                                           "<a661_layer name=\"again\"><model><prop name=\"LayerId\" value=\"1\"/>"
                                           "<prop name=\"Width\" value=\"10\"/><prop name=\"Height\" value=\"10\"/>"
                                           "</model></a661_layer>\n"),
                        a661::RefusalCode::repeated_ident, "<a661_layer", 2U};
    cases.push_back(entry);
    entry = RefusalCase{"an unknown widget type",
                        refusal_definition("6",
                                           "<a661_widget name=\"x\" type=\"A661_FROBNICATOR\"><model>"
                                           "<prop name=\"WidgetIdent\" value=\"1\"/></model></a661_widget>\n",
                                           none),
                        a661::RefusalCode::unknown_widget_type, "<a661_widget"};
    cases.push_back(entry);
    entry = RefusalCase{"a type outside the supplement",
                        refusal_definition("5",
                                           "<a661_widget name=\"x\" type=\"A661_MULTI_STATE_BUTTON\"><model>"
                                           "<prop name=\"WidgetIdent\" value=\"1\"/></model></a661_widget>\n",
                                           none),
                        a661::RefusalCode::widget_type_not_in_supplement, "<a661_widget"};
    cases.push_back(entry);
    entry = RefusalCase{"a child of a widget that holds none",
                        refusal_definition("6",
                                           "<a661_widget name=\"b\" type=\"A661_PUSH_BUTTON\"><model>"
                                           "<prop name=\"WidgetIdent\" value=\"1\"/></model>\n"
                                           "<a661_widget name=\"c\" type=\"A661_LABEL\"><model>"
                                           "<prop name=\"WidgetIdent\" value=\"2\"/></model></a661_widget>\n"
                                           "</a661_widget>\n",
                                           none),
                        a661::RefusalCode::child_not_admitted, "<a661_widget", 2U};
    cases.push_back(entry);
    entry = RefusalCase{"a supplement outside the data", refusal_definition("9", none, none),
                        a661::RefusalCode::unsupported_supplement, "<a661_df"};
    cases.push_back(entry);
    entry = RefusalCase{"a type not translated",
                        refusal_definition("6",
                                           "<a661_widget name=\"g\" type=\"A661_GP_LINE\"><model>"
                                           "<prop name=\"WidgetIdent\" value=\"1\"/></model></a661_widget>\n",
                                           none),
                        a661::RefusalCode::unsupported_widget_type, "<a661_widget", 1U, false};
    cases.push_back(entry);
    entry = RefusalCase{"a property the type does not have",
                        refusal_definition("6", button("1", "<prop name=\"Frobnication\" value=\"1\"/>\n"), none),
                        a661::RefusalCode::unsupported_property, "<prop name=\"Frobnication\"", 1U, false};
    cases.push_back(entry);
    // A rotated label and a vertical slider are translated (gui_forms
    // b32e62569: Label rotation through the turned-text path, TrackBar
    // orientation): the unsupported values are those no GUI.Forms property
    // spells.
    entry = RefusalCase{"a label alignment outside the three",
                        refusal_definition("6",
                                           "<a661_widget name=\"l\" type=\"A661_LABEL\"><model>"
                                           "<prop name=\"WidgetIdent\" value=\"1\"/><prop name=\"PosX\" value=\"0\"/>"
                                           "<prop name=\"PosY\" value=\"0\"/><prop name=\"SizeX\" value=\"10\"/>"
                                           "<prop name=\"SizeY\" value=\"10\"/>\n"
                                           "<prop name=\"Alignment\" value=\"A661_JUSTIFIED\"/></model></a661_widget>\n",
                                           none),
                        a661::RefusalCode::unsupported_value, "<prop name=\"Alignment\"", 1U, false};
    cases.push_back(entry);
    entry = RefusalCase{"a slider orientation outside the four",
                        refusal_definition("6",
                                           "<a661_widget name=\"s\" type=\"A661_SLIDER\"><model>"
                                           "<prop name=\"WidgetIdent\" value=\"1\"/><prop name=\"PosX\" value=\"0\"/>"
                                           "<prop name=\"PosY\" value=\"0\"/><prop name=\"SizeX\" value=\"10\"/>"
                                           "<prop name=\"SizeY\" value=\"10\"/>\n"
                                           "<prop name=\"Orientation\" value=\"A661_DIAGONAL\"/></model>"
                                           "</a661_widget>\n",
                                           none),
                        a661::RefusalCode::unsupported_value, "<prop name=\"Orientation\"", 1U, false};
    cases.push_back(entry);
    entry = RefusalCase{"a widget without its geometry",
                        refusal_definition("6",
                                           "<a661_widget name=\"b\" type=\"A661_PUSH_BUTTON\"><model>"
                                           "<prop name=\"WidgetIdent\" value=\"1\"/></model></a661_widget>\n",
                                           none),
                        a661::RefusalCode::missing_property, "<a661_widget", 1U, false};
    cases.push_back(entry);
    return cases;
}

void test_refusals() {
    const std::vector<RefusalCase> cases = refusal_cases();
    for (const RefusalCase& refusal_case : cases) {
        const std::string what = "refusals: " + std::string(refusal_case.name);
        const gui_forms::XmlSourcePosition expected =
            position_of(refusal_case.text, refusal_case.needle, refusal_case.occurrence);
        require(expected.line != 0U, what + ": the case names its construct");
        const a661::DefinitionRead read = a661::read_definition_xml(refusal_case.text);
        const a661::Definition* const definition = read.definition();
        require(definition != nullptr, what + ": the DF still reads into a model");
        if (definition == nullptr) {
            continue;
        }
        const a661::Translation translation = a661::translate_definition(*definition);
        const std::vector<a661::Refusal>* const translation_refusals = translation.refusals();
        require(translation.form() == nullptr && translation_refusals != nullptr && !(*translation_refusals).empty(),
                what + ": nothing is translated");
        if (refusal_case.read_refusal) {
            const bool located = refused_at((*definition).refusals, refusal_case.code, expected);
            require(located, what + ": refused by the reader at " + std::to_string(expected.line) + ":" +
                                 std::to_string(expected.column));
            if (!located) {
                report_refusals((*definition).refusals);
            }
        } else {
            require((*definition).refusals.empty(), what + ": the reader takes it");
            const bool located = translation_refusals != nullptr &&
                                 refused_at(*translation_refusals, refusal_case.code, expected);
            require(located, what + ": refused by the translation at " + std::to_string(expected.line) + ":" +
                                 std::to_string(expected.column));
            if (!located && translation_refusals != nullptr) {
                report_refusals(*translation_refusals);
            }
        }
        // Refusals come in document order.
        for (std::size_t index = 1U; index < (*definition).refusals.size(); ++index) {
            require((*definition).refusals[index - 1U].position.byte_offset <=
                        (*definition).refusals[index].position.byte_offset,
                    what + ": refusals are in document order");
        }
    }
    const a661::DefinitionRead broken = a661::read_definition_xml("<a661_df supp_version=\"6\">\n<model>\n");
    require(broken.failure() != nullptr && (*broken.failure()).error == a661::ReadError::xml_invalid &&
                (*broken.failure()).position.line >= 2U,
            "refusals: text that is not XML fails, located");
    const a661::DefinitionRead other = a661::read_definition_xml("<form xmlns=\"urn:gui-forms:form:1\"/>\n");
    require(other.failure() != nullptr && (*other.failure()).error == a661::ReadError::not_a_definition,
            "refusals: a document that is not a DF fails");
}

// ---- addresses ---------------------------------------------------------------

[[nodiscard]] std::optional<a661::TranslatedForm> translated(const std::string& text) {
    const a661::DefinitionRead read = a661::read_definition_xml(text);
    const a661::Definition* const definition = read.definition();
    if (definition == nullptr) {
        return std::nullopt;
    }
    const a661::Translation translation = a661::translate_definition(*definition);
    const a661::TranslatedForm* const form = translation.form();
    if (form == nullptr) {
        return std::nullopt;
    }
    return *form;
}

// The form's element for `stable_id`: its line from `id="` to the line end.
[[nodiscard]] std::string element_line(const std::string& form_text, const std::string& stable_id) {
    const std::string key = "id=\"" + stable_id + "\"";
    const std::size_t start = form_text.find(key);
    if (start == std::string::npos) {
        return std::string();
    }
    const std::size_t end = form_text.find('\n', start);
    const std::string line = form_text.substr(start, end == std::string::npos ? std::string::npos : end - start);
    return line;
}

void test_addresses() {
    const std::optional<a661::TranslatedForm> forward = translated(round_trip_definition(1U, sample_order()));
    std::vector<std::size_t> reversed = sample_order();
    std::reverse(reversed.begin(), reversed.end());
    const std::optional<a661::TranslatedForm> backward = translated(round_trip_definition(1U, reversed));
    const std::optional<a661::TranslatedForm> second = translated(round_trip_definition(2U, sample_order()));
    require(forward.has_value() && backward.has_value() && second.has_value(), "addresses: the DFs translate");
    if (!forward.has_value() || !backward.has_value() || !second.has_value()) {
        return;
    }
    const std::span<const a661::AddressEntry> entries = (*forward).table.entries();
    std::vector<std::string> ids{};
    for (std::size_t index = 0U; index < entries.size(); ++index) {
        const a661::AddressEntry& entry = entries[index];
        require(entry.stable_id == a661::stable_id_for(entry.address),
                "addresses: " + entry.stable_id + " is a function of its address");
        if (index > 0U) {
            require(entries[index - 1U].address < entry.address, "addresses: sorted and unique");
        }
        require((*forward).table.find(entry.address) == &entry, "addresses: found by address");
        ids.push_back(entry.stable_id);
    }
    std::sort(ids.begin(), ids.end());
    require(std::adjacent_find(ids.begin(), ids.end()) == ids.end(), "addresses: stable IDs are unique");

    // Reordering the widgets changes no address, ID or element.
    const std::span<const a661::AddressEntry> reordered = (*backward).table.entries();
    require(reordered.size() == entries.size(), "addresses: reordering keeps every entry");
    for (std::size_t index = 0U; index < entries.size() && index < reordered.size(); ++index) {
        require(reordered[index].address == entries[index].address &&
                    reordered[index].stable_id == entries[index].stable_id &&
                    reordered[index].widget_type == entries[index].widget_type,
                "addresses: " + entries[index].stable_id + " is unchanged by reordering");
        require(element_line((*backward).form_text, entries[index].stable_id) ==
                    element_line((*forward).form_text, entries[index].stable_id),
                "addresses: " + entries[index].stable_id + "'s element is unchanged by reordering");
    }

    // Two applications with the same layers and idents share no ID.
    for (const a661::AddressEntry& entry : (*second).table.entries()) {
        require(!std::binary_search(ids.begin(), ids.end(), entry.stable_id),
                "addresses: " + entry.stable_id + " is not another application's");
    }
    a661::Address layer{};
    layer.application = 7U;
    layer.layer = 3U;
    require(a661::stable_id_for(layer) == "a661.ua7.layer3", "addresses: a layer's stable ID");
    layer.widget = 12U;
    require(a661::stable_id_for(layer) == "a661.ua7.layer3.w12", "addresses: a widget's stable ID");
}

// ---- in process ---------------------------------------------------------------

struct Received final {
    std::vector<a661::WidgetEvent> events{};
};

void receive(void* const context, const a661::WidgetEvent& event) {
    Received& received = *static_cast<Received*>(context);
    received.events.push_back(event);
}

// A value of `route`'s conversion for the application to write.
[[nodiscard]] a661::ParameterValue application_value(const a661::ParameterRoute& route) {
    switch (route.conversion) {
    case a661::ParameterConversion::flag:
    case a661::ParameterConversion::selection_state:
        return a661::ParameterValue::flag(true);
    case a661::ParameterConversion::text:
        return a661::ParameterValue::text("WRITTEN");
    case a661::ParameterConversion::number:
        return a661::ParameterValue::number(7.0);
    case a661::ParameterConversion::entry_index:
        return a661::ParameterValue::integer(1);
    default:
        break;
    }
    return a661::ParameterValue::flag(false);
}

// `value` changed to another value of its kind, as crew input would.
[[nodiscard]] std::optional<gui_forms::BindingValue> changed(const std::optional<gui_forms::BindingValue>& value) {
    if (!value.has_value()) {
        return std::nullopt;
    }
    const gui_forms::BindingValue& held = *value;
    const bool* const flag = std::get_if<bool>(&held);
    if (flag != nullptr) {
        return gui_forms::BindingValue(!*flag);
    }
    const std::int64_t* const signed_number = std::get_if<std::int64_t>(&held);
    if (signed_number != nullptr) {
        return gui_forms::BindingValue(*signed_number + 1);
    }
    const double* const number = std::get_if<double>(&held);
    if (number != nullptr) {
        return gui_forms::BindingValue(*number + 1.0);
    }
    const std::string* const text = std::get_if<std::string>(&held);
    if (text != nullptr) {
        return gui_forms::BindingValue(*text + "X");
    }
    return std::nullopt;
}

[[nodiscard]] bool raised(const Received& received, const std::size_t from, const a661::Address& address,
                          const a661::EventId event) {
    for (std::size_t index = from; index < received.events.size(); ++index) {
        if (received.events[index].address == address && received.events[index].event == event) {
            return true;
        }
    }
    return false;
}

void test_in_process() {
    const Loaded loaded = load(round_trip_definition(1U, sample_order()), "in process");
    if (!loaded.form.has_value() || loaded.window.window() == nullptr) {
        return;
    }
    gui_forms::Window& window = *loaded.window.window();
    const a661::AddressTable& table = (*loaded.form).table;
    const gui_forms::Control::Ptr root = window.root();
    require(root != nullptr, "in process: the form has a root");
    if (root == nullptr) {
        return;
    }
    const std::unique_ptr<a661::Display> display = std::make_unique<a661::Display>(*root, table);
    Received received{};
    (*display).set_event_sink(&receive, &received);
    require((*display).attached_count() == table.entries().size() && (*display).missing_count() == 0U,
            "in process: every addressed widget is attached");

    // Every crew change on a routed property raises its event.
    for (const a661::AddressEntry& entry : table.entries()) {
        for (const a661::EventRoute& route : entry.events) {
            // Choices, scrolls and edit sessions have their own drivers
            // (test_crew_events).
            const std::string_view suffix = "_changed";
            if (!route.interaction.ends_with(suffix) || route.interaction == "selected_index_changed" ||
                route.interaction == "top_index_changed" || route.interaction.starts_with("edit_")) {
                continue;
            }
            const std::string property = route.interaction.substr(0U, route.interaction.size() - suffix.size());
            const gui_forms::ControlLookup found = window.control(entry.stable_id);
            if (!found) {
                continue;
            }
            const std::optional<gui_forms::BindingValue> next = changed((*found.control).property_value(property));
            require(next.has_value(), "in process: " + entry.stable_id + " " + property + " has a value to change");
            if (!next.has_value()) {
                continue;
            }
            const std::size_t before = received.events.size();
            (*found.control).set_property_value(property, *next);
            require(raised(received, before, entry.address, route.event),
                    "in process: a crew change of " + entry.stable_id + " " + property + " raises " +
                        std::string(a661::event_id_name(route.event)));
        }
    }

    // A button's selection, and a combo box's entry counted from 1.
    const a661::Address push = address_of(1U, static_cast<std::uint16_t>(first_leaf_ident + 1U));
    const gui_forms::ControlLookup push_button = window.control(a661::stable_id_for(push));
    gui_forms::ButtonBase* const button =
        push_button ? dynamic_cast<gui_forms::ButtonBase*>(push_button.control.get()) : nullptr;
    require(button != nullptr, "in process: the push button is a button");
    if (button != nullptr) {
        const std::size_t before = received.events.size();
        static_cast<void>((*button).perform_click());
        require(raised(received, before, push, a661::EventId::selection), "in process: a click raises selection");
    }
    const a661::Address combo = address_of(1U, static_cast<std::uint16_t>(first_leaf_ident + 6U));
    const gui_forms::ControlLookup combo_box = window.control(a661::stable_id_for(combo));
    if (combo_box) {
        const std::size_t before = received.events.size();
        (*combo_box.control).set_property_value("selected_index", gui_forms::BindingValue(std::int64_t{2}));
        require(raised(received, before, combo, a661::EventId::selected_entry_change) &&
                    received.events.back().payload.entry() != nullptr &&
                    *received.events.back().payload.entry() == 3U,
                "in process: a selection raises the entry counted from 1");
        const std::size_t quiet = received.events.size();
        const a661::ParameterOutcome outcome =
            (*display).set_parameter(combo, "SelectedEntry", a661::ParameterValue::integer(1));
        const std::optional<gui_forms::BindingValue> index = (*combo_box.control).property_value("selected_index");
        require(outcome == a661::ParameterOutcome::applied && value_text(index) == "0" &&
                    received.events.size() == quiet,
                "in process: the application selects entry 1 silently");
    }

    // The application's writes raise no event, for every parameter (after
    // the crew changes, which need the DF's ranges).
    const std::size_t before_writes = received.events.size();
    const std::uint64_t echoes_before = (*display).suppressed_echoes();
    std::size_t applied = 0U;
    for (const a661::AddressEntry& entry : table.entries()) {
        for (const a661::ParameterRoute& route : entry.parameters) {
            const a661::ParameterOutcome outcome =
                (*display).set_parameter(entry.address, route.parameter, application_value(route));
            require(outcome == a661::ParameterOutcome::applied || outcome == a661::ParameterOutcome::value_refused,
                    "in process: " + entry.stable_id + " " + route.parameter + " is written (" +
                        std::string(a661::parameter_outcome_name(outcome)) + ")");
            applied += outcome == a661::ParameterOutcome::applied ? 1U : 0U;
        }
    }
    require(applied > 0U, "in process: the application's writes apply");
    require(received.events.size() == before_writes, "in process: no application write raises an event");
    require((*display).suppressed_echoes() > echoes_before, "in process: the writes' notifications were suppressed");

    // The outcomes that change nothing.
    require((*display).set_parameter(address_of(1U, 999U), "Visible", a661::ParameterValue::flag(true)) ==
                a661::ParameterOutcome::unknown_address,
            "in process: an unknown address");
    require((*display).set_parameter(push, "Frobnication", a661::ParameterValue::flag(true)) ==
                a661::ParameterOutcome::unknown_parameter,
            "in process: an unknown parameter");
    require((*display).set_parameter(push, "Visible", a661::ParameterValue::text("yes")) ==
                a661::ParameterOutcome::value_refused,
            "in process: a value of the wrong kind");
}

// ---- event contract and crew events ----------------------------------------------

void test_event_contract() {
    const Loaded loaded = load(round_trip_definition(1U, sample_order()), "event contract");
    if (!loaded.form.has_value() || loaded.window.window() == nullptr) {
        return;
    }
    const a661::AddressTable& table = (*loaded.form).table;
    std::size_t checked = 0U;
    for (const a661::AddressEntry& entry : table.entries()) {
        if (entry.address.widget == 0U) {
            continue;
        }
        std::set<std::string_view> routed{};
        for (const a661::EventRoute& route : entry.events) {
            const std::string_view name = a661::event_id_name(route.event);
            require(routed.insert(name).second, "event contract: " + entry.stable_id + " routes " +
                                                    std::string(name) + " once");
        }
        std::set<std::string_view> defined{};
        for (const std::string_view name : a661::widget_events(entry.widget_type)) {
            defined.insert(name);
        }
        require(routed == defined, "event contract: " + entry.stable_id + " (" + entry.widget_type +
                                       ") routes the events ARINC 661 defines for its type");
        ++checked;
    }
    require(checked == sample_count + 2U, "event contract: every widget of the DF is checked");

    const gui_forms::Control::Ptr root = (*loaded.window.window()).root();
    if (root == nullptr) {
        return;
    }
    const a661::Display display(*root, table);
    require(display.unobserved_route_count() == 0U, "event contract: the display observes every route");
}

// Whether the events from `from` on hold exactly one, `event` at `address`,
// with the payload `kind` names.
[[nodiscard]] bool raised_once(const Received& received, const std::size_t from, const a661::Address& address,
                               const a661::EventId event, const a661::PayloadKind kind) {
    if (received.events.size() != from + 1U) {
        return false;
    }
    const a661::WidgetEvent& found = received.events.back();
    if (!(found.address == address) || found.event != event) {
        return false;
    }
    const a661::EventPayload& payload = found.payload;
    switch (kind) {
    case a661::PayloadKind::none:
        return payload.selected() == nullptr && payload.entry() == nullptr && payload.number() == nullptr &&
               payload.string() == nullptr;
    case a661::PayloadKind::state:
        return payload.selected() != nullptr;
    case a661::PayloadKind::entry:
        return payload.entry() != nullptr;
    case a661::PayloadKind::value:
        return payload.number() != nullptr;
    case a661::PayloadKind::text:
        return payload.string() != nullptr;
    }
    return false;
}

[[nodiscard]] const a661::EventRoute* find_route(const a661::AddressEntry& entry, const std::string_view interaction) {
    for (const a661::EventRoute& route : entry.events) {
        if (route.interaction == interaction) {
            return &route;
        }
    }
    return nullptr;
}

// `value` moved to another value of its kind (unsigned and signed
// integers to the next or, at the top, the previous).
[[nodiscard]] std::optional<gui_forms::BindingValue> moved(const std::optional<gui_forms::BindingValue>& value) {
    if (value.has_value()) {
        const std::uint64_t* const unsigned_number = std::get_if<std::uint64_t>(&*value);
        if (unsigned_number != nullptr) {
            return gui_forms::BindingValue(*unsigned_number == 0U ? std::uint64_t{1} : *unsigned_number - 1U);
        }
        const std::int64_t* const signed_number = std::get_if<std::int64_t>(&*value);
        if (signed_number != nullptr) {
            return gui_forms::BindingValue(*signed_number == 0 ? std::int64_t{1} : *signed_number - 1);
        }
    }
    return changed(value);
}

// A crew press of Enter or Escape on an edit box's field.
void press(gui_forms::TextBox& field, const std::uint32_t key) {
    gui_forms::PreviewKeyDownEventArgs arguments{};
    arguments.key_code = key;
    field.preview_key_down().emit(arguments);
}

constexpr std::uint32_t enter_key = 0x0DU;
constexpr std::uint32_t escape_key = 0x1BU;

// Every edit_ route of `entry`, driven through one session after another.
// Returns the routes raised.
[[nodiscard]] std::set<std::string_view> drive_edit_session(gui_forms::Control& control,
                                                            const a661::AddressEntry& entry, Received& received) {
    std::set<std::string_view> raised_routes{};
    gui_forms::NumericUpDown* const number = dynamic_cast<gui_forms::NumericUpDown*>(&control);
    gui_forms::TextBox* const box = dynamic_cast<gui_forms::TextBox*>(&control);
    gui_forms::TextBox* const field = number != nullptr ? (*number).editor().get() : box;
    require(field != nullptr, "crew events: " + entry.stable_id + " has a text field");
    if (field == nullptr) {
        return raised_routes;
    }
    const std::string property = number != nullptr ? "value" : "text";
    const a661::EventRoute* const opened = find_route(entry, "edit_opened");
    const a661::EventRoute* const changed_route = find_route(entry, "edit_changed");
    const a661::EventRoute* const confirmed = find_route(entry, "edit_confirmed");
    const a661::EventRoute* const aborted = find_route(entry, "edit_aborted");
    if (opened == nullptr || changed_route == nullptr || confirmed == nullptr || aborted == nullptr) {
        require(false, "crew events: " + entry.stable_id + " routes the four edit events");
        return raised_routes;
    }
    const std::string& id = entry.stable_id;

    // Opened, edited (nothing raised), validated changed.
    std::size_t before = received.events.size();
    (*field).focus_observed().emit(true);
    require(raised_once(received, before, entry.address, (*opened).event, (*opened).payload),
            "crew events: focusing " + id + " opens a session");
    raised_routes.insert((*opened).interaction);
    before = received.events.size();
    const std::optional<gui_forms::BindingValue> start = control.property_value(property);
    const std::optional<gui_forms::BindingValue> edited = changed(start);
    if (edited.has_value()) {
        control.set_property_value(property, *edited);
    }
    require(received.events.size() == before, "crew events: an edit inside " + id + "'s session raises nothing");
    press(*field, enter_key);
    require(raised_once(received, before, entry.address, (*changed_route).event, (*changed_route).payload),
            "crew events: Enter after an edit of " + id + " raises the change");
    raised_routes.insert((*changed_route).interaction);

    // Opened and validated unchanged.
    (*field).focus_observed().emit(true);
    before = received.events.size();
    press(*field, enter_key);
    require(raised_once(received, before, entry.address, (*confirmed).event, (*confirmed).payload),
            "crew events: Enter with no edit of " + id + " confirms");
    raised_routes.insert((*confirmed).interaction);

    // Opened, edited and abandoned with Escape: the opening value is back.
    (*field).focus_observed().emit(true);
    const std::optional<gui_forms::BindingValue> opening = control.property_value(property);
    const std::optional<gui_forms::BindingValue> abandoned = changed(opening);
    if (abandoned.has_value()) {
        control.set_property_value(property, *abandoned);
    }
    before = received.events.size();
    press(*field, escape_key);
    require(raised_once(received, before, entry.address, (*aborted).event, (*aborted).payload),
            "crew events: Escape in " + id + "'s session aborts it");
    require(value_text(control.property_value(property)) == value_text(opening),
            "crew events: an abort restores " + id + "'s opening value");
    raised_routes.insert((*aborted).interaction);

    // Opened, edited and left: abandoned too.
    (*field).focus_observed().emit(true);
    const std::optional<gui_forms::BindingValue> left = changed(control.property_value(property));
    if (left.has_value()) {
        control.set_property_value(property, *left);
    }
    before = received.events.size();
    (*field).focus_observed().emit(false);
    require(raised_once(received, before, entry.address, (*aborted).event, (*aborted).payload),
            "crew events: leaving " + id + " mid-session aborts it");

    // A change with no session open is a change at once.
    const std::optional<gui_forms::BindingValue> outside = changed(control.property_value(property));
    if (outside.has_value()) {
        before = received.events.size();
        control.set_property_value(property, *outside);
        require(raised_once(received, before, entry.address, (*changed_route).event, (*changed_route).payload),
                "crew events: a change of " + id + " outside a session raises the change");
    }
    return raised_routes;
}

void test_crew_events() {
    const Loaded loaded = load(round_trip_definition(1U, sample_order()), "crew events");
    if (!loaded.form.has_value() || loaded.window.window() == nullptr) {
        return;
    }
    gui_forms::Window& window = *loaded.window.window();
    const a661::AddressTable& table = (*loaded.form).table;
    const gui_forms::Control::Ptr root = window.root();
    if (root == nullptr) {
        return;
    }
    a661::Display display(*root, table);
    Received received{};
    display.set_event_sink(&receive, &received);

    for (const a661::AddressEntry& entry : table.entries()) {
        if (entry.events.empty()) {
            continue;
        }
        const gui_forms::ControlLookup found = window.control(entry.stable_id);
        require(static_cast<bool>(found), "crew events: " + entry.stable_id + " is loaded");
        if (!found) {
            continue;
        }
        gui_forms::Control& control = *found.control;
        std::set<std::string_view> raised_routes{};
        bool edit_driven = false;
        for (const a661::EventRoute& route : entry.events) {
            const std::string& interaction = route.interaction;
            const std::string what = "crew events: " + entry.stable_id + " " + interaction + " raises " +
                                     std::string(a661::event_id_name(route.event));
            if (interaction.starts_with("edit_")) {
                if (!edit_driven) {
                    edit_driven = true;
                    const std::set<std::string_view> edits = drive_edit_session(control, entry, received);
                    raised_routes.insert(edits.begin(), edits.end());
                }
                continue;
            }
            const std::size_t before = received.events.size();
            if (interaction == "clicked") {
                gui_forms::ButtonBase* const button = dynamic_cast<gui_forms::ButtonBase*>(&control);
                require(button != nullptr, what + " (a button)");
                if (button == nullptr) {
                    continue;
                }
                static_cast<void>((*button).perform_click());
            } else if (interaction == "click") {
                control.click().emit();
            } else if ((interaction == "selected_index_changed" || interaction == "top_index_changed") &&
                       (interaction == "top_index_changed" || dynamic_cast<gui_forms::ListBox*>(&control) != nullptr)) {
                // A list box's selection and top row are no table
                // properties: its own calls move them. A combo box's
                // selection is its selected_index property, below.
                gui_forms::ListBox* const list = dynamic_cast<gui_forms::ListBox*>(&control);
                require(list != nullptr, what + " (a list box)");
                if (list == nullptr) {
                    continue;
                }
                if (interaction == "selected_index_changed") {
                    const stxlib::Optional<std::size_t> selected = (*list).selected_index();
                    const bool first = selected.present() && *selected.value() == 0U;
                    (*list).select_index(first ? 1U : 0U);
                } else {
                    (*list).top_index = (*list).top_index.read() == 0U ? 1U : 0U;
                }
            } else if (interaction.ends_with("_changed")) {
                const std::string property = interaction.substr(0U, interaction.size() - 8U);
                const std::optional<gui_forms::BindingValue> next = moved(control.property_value(property));
                require(next.has_value(), what + " (a value to change)");
                if (!next.has_value()) {
                    continue;
                }
                control.set_property_value(property, *next);
            } else {
                require(false, what + " (an interaction this test drives)");
                continue;
            }
            require(raised_once(received, before, entry.address, route.event, route.payload), what);
            raised_routes.insert(route.interaction);
        }
        for (const a661::EventRoute& route : entry.events) {
            require(raised_routes.contains(route.interaction),
                    "crew events: " + entry.stable_id + " " + route.interaction + " was raised");
        }
    }
}

// The control with `id` in the tree under `control`, or null.
[[nodiscard]] gui_forms::Control::Ptr find_in(const gui_forms::Control::Ptr& control, const std::string_view id) {
    if (control == nullptr) {
        return nullptr;
    }
    if ((*control).stable_id().value() == id) {
        return control;
    }
    for (std::size_t index = 0U; index < (*control).child_count(); ++index) {
        gui_forms::Control::Ptr found = find_in((*control).child_at(index), id);
        if (found != nullptr) {
            return found;
        }
    }
    return nullptr;
}

void test_flow() {
    const std::string text = round_trip_definition(1U, sample_order());
    const a661::DefinitionRead read = a661::read_definition_xml(text);
    const a661::Definition* const definition = read.definition();
    require(definition != nullptr, "flow: the DF reads");
    if (definition == nullptr) {
        return;
    }
    a661::TranslationOptions options{};
    options.layout = a661::TranslationLayout::flow;
    options.root = a661::TranslationRoot::control;
    const a661::Translation translation = a661::translate_definition(*definition, options);
    const a661::TranslatedForm* const form = translation.form();
    require(form != nullptr, "flow: the DF translates");
    if (form == nullptr) {
        return;
    }
    const std::string& document = (*form).form_text;
    const gui_forms::FormDocumentSchema& schema = gui_forms::FormDocumentSchema::registry();
    const gui_forms::FormDocumentCheck check =
        gui_forms::check_form_document(schema, "a661.form", 9U, document.data(), document.size());
    require(check.compiled() && check.error_count() == 0U, "flow: the form compiler accepts the control tree");
    const gui_forms::FormDocumentControls controls =
        gui_forms::load_form_document_controls(schema, "a661.form", 9U, document.data(), document.size());
    const gui_forms::Control::Ptr root = controls.root();
    require(root != nullptr, "flow: the control tree loads");
    if (root == nullptr) {
        return;
    }
    require((*root).stable_id().value() == "a661.ua1.display", "flow: the root is the display panel");
    require((*root).parent() == nullptr, "flow: the tree is detached");
    // Only a picture and an active area keep a size of their own, as their
    // item style's width and height; nothing has bounds or a position.
    for (const a661::AddressEntry& entry : (*form).table.entries()) {
        const gui_forms::Control::Ptr control = find_in(root, entry.stable_id);
        require(control != nullptr, "flow: " + entry.stable_id + " is in the tree");
        const bool sized = entry.widget_type == "A661_PICTURE" || entry.widget_type == "A661_ACTIVE_AREA";
        const std::string element = element_line(document, entry.stable_id);
        require(element.find("bounds=") == std::string::npos, "flow: " + entry.stable_id + " has no bounds");
        require((element.find("item-style=\"width: ") != std::string::npos) == sized,
                "flow: " + entry.stable_id + (sized ? " keeps its size" : " has no size of its own"));
    }
    // The same tree is addressable by a display.
    const a661::Display display(*root, (*form).table);
    require(display.attached_count() == (*form).table.entries().size() && display.missing_count() == 0U,
            "flow: every addressed widget of the tree is attached");
    // A form root is refused by the control-tree loader.
    options.root = a661::TranslationRoot::form;
    const a661::Translation windowed = a661::translate_definition(*definition, options);
    if (windowed.form() != nullptr) {
        const std::string& form_text = (*windowed.form()).form_text;
        const gui_forms::FormDocumentControls refused =
            gui_forms::load_form_document_controls(schema, "a661.form", 9U, form_text.data(), form_text.size());
        require(refused.root() == nullptr, "flow: a form root is refused as a control tree");
    }
}

// Whether `control` is `ancestor` or lies below it.
[[nodiscard]] bool within(const gui_forms::Control::Ptr& control, const gui_forms::Control& ancestor) {
    const bool inside = control != nullptr && (control.get() == &ancestor || ancestor.contains(*control));
    return inside;
}

void test_flow_in_a_window() {
    const a661::DefinitionRead read = a661::read_definition_xml(engine_room_definition);
    const a661::Definition* const definition = read.definition();
    require(definition != nullptr, "flow in a window: the DF reads");
    if (definition == nullptr) {
        return;
    }
    a661::TranslationOptions options{};
    options.layout = a661::TranslationLayout::flow;
    options.root = a661::TranslationRoot::control;
    const a661::Translation translation = a661::translate_definition(*definition, options);
    const a661::TranslatedForm* const form = translation.form();
    require(form != nullptr, "flow in a window: no construct is refused");
    if (form == nullptr) {
        return;
    }
    const std::string& document = (*form).form_text;
    const gui_forms::FormDocumentControls controls = gui_forms::load_form_document_controls(
        gui_forms::FormDocumentSchema::registry(), "a661.form", 9U, document.data(), document.size());
    const gui_forms::Control::Ptr root = controls.root();
    require(root != nullptr, "flow in a window: the control tree loads");
    if (root == nullptr) {
        return;
    }
    const std::shared_ptr<gui_forms::FlexPanel> host =
        gui_forms::make_control<gui_forms::FlexPanel>(gui_forms::StableId("a661.host"));
    (*host).flex_wrap = gui_forms::FlexWrap::wrap;
    (*host).auto_scroll = true;
    (*host).add_child(root);
    gui_forms::Window window(host, gui_forms::Size{520.0, 600.0});
    window.perform_layout();
    a661::Display display(*root, (*form).table);
    Received received{};
    display.set_event_sink(&receive, &received);
    require(display.attached_count() == (*form).table.entries().size() && display.missing_count() == 0U,
            "flow in a window: every addressed widget is attached");

    const gui_forms::Control::Ptr shown = window.find("a661.ua4.display");
    require(shown == root, "flow in a window: the display is found at its address");
    for (std::uint16_t layer = 1U; layer <= 3U; ++layer) {
        const std::string id = "a661.ua4.layer" + std::to_string(layer);
        const gui_forms::Control::Ptr found = window.find(id);
        const gui_forms::Control::Ptr frame = window.find(id + ".w1");
        require(within(found, *root) && found != root && frame != nullptr && within(frame, *found),
                "flow in a window: " + id + " and its frame are addressable");
    }

    const gui_forms::Control::Ptr control = window.find("a661.ua4.layer2.w24");
    gui_forms::ButtonBase* const button = dynamic_cast<gui_forms::ButtonBase*>(control.get());
    require(button != nullptr, "flow in a window: the push button is a button");
    if (button != nullptr) {
        a661::Address address{};
        address.application = 4U;
        address.layer = 2U;
        address.widget = 24U;
        const std::size_t before = received.events.size();
        static_cast<void>((*button).perform_click());
        require(received.events.size() == before + 1U &&
                    raised(received, before, address, a661::EventId::selection),
                "flow in a window: a press raises A661_EVT_SELECTION at the button's address");
    }

    for (const double scale : {1.0, 1.25, 1.5, 1.75, 2.0}) {
        window.set_text_scale(scale);
        window.perform_layout();
        const stxlib::View<gui_forms::OverflowRecord> records = window.overflow_records();
        for (std::size_t index = 0U; index < records.count(); ++index) {
            const gui_forms::OverflowRecord& record = records[index];
            const gui_forms::Control::Ptr owner = window.overflow_owner(record);
            require(record.answered || !within(owner, *root),
                    "flow in a window: " +
                        (owner != nullptr ? std::string((*owner).stable_id().value()) : std::string("a control")) +
                        " overflows unanswered at text scale " + std::to_string(scale));
        }
    }
}

} // namespace

int main() {
    test_round_trip();
    test_refusals();
    test_addresses();
    test_in_process();
    test_event_contract();
    test_crew_events();
    test_flow();
    test_flow_in_a_window();
    if (failures != 0) {
        std::cerr << failures << " A661 checks failed\n";
        return 1;
    }
    std::cout << "a661: round trip, refusals, addresses, in-process events, event contract, crew events, flow and flow in a window passed\n";
    return 0;
}
