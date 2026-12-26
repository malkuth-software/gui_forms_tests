// Layout study, stage C: placement in form documents. Each test hunts a
// class over the whole registry, so a new container is covered without a
// change here:
//   - every container that places its children by flow (it provides the
//     child property item_style) refuses `bounds` on a child, written or
//     bound, with E822, and refuses `placement` on itself with E823;
//   - every container that places its children by bounds admits
//     placement="absolute", marks the object, and refuses any other value
//     with E823; the list of them names only registry types;
//   - a form root's client-size admits `content`, and only that word;
//   - a GroupBox in flow (a child docked to fill) measures through its
//     content and keeps it below its caption at every text scale, so a
//     grouped form never draws a field over a group's caption.

#include "src/controls/form_catalog/form_catalog.hpp"
#include "src/core/form_language/form_model/form_model.hpp"
#include "src/core/form_language/form_xml/form_xml.hpp"
#include "src/core/theme_language/diagnostics/theme_diagnostics.hpp"
#include "src/core/theme_language/source_text/theme_source_text.hpp"

#include "gui_forms/basic_controls.hpp"
#include "gui_forms/container_controls.hpp"
#include "gui_forms/controls/group_box.hpp"
#include "gui_forms/window.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;
using form_language::FormModel;
using form_language::FormModelOutcome;
using form_language::FormSchema;
using form_language::FormSchemaType;
using form_language::FormSyntax;
using theme_language::DiagnosticCode;
using theme_language::ThemeDiagnostic;
using theme_language::ThemeDiagnosticList;
using theme_language::ThemeSource;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

struct Workspace final {
    std::string text{};
    FormSyntax syntax{};
    ThemeDiagnosticList diagnostics{};
    FormModel model{};
};

FormModelOutcome build(Workspace& workspace, const std::string& text) {
    workspace.text = text;
    workspace.diagnostics.clear();
    ThemeSource source{};
    source.file = "placement.form";
    source.text = workspace.text;
    const FormModelOutcome outcome = form_language::read_form_model(
        source, workspace.syntax, form_catalog::process_registry_schema(), workspace.model, workspace.diagnostics);
    return outcome;
}

bool reported(const Workspace& workspace, const DiagnosticCode code) {
    const std::span<const ThemeDiagnostic> records = workspace.diagnostics.records();
    for (const ThemeDiagnostic& record : records) {
        if (record.code == code) return true;
    }
    return false;
}

std::string codes_of(const Workspace& workspace) {
    std::string text{};
    const std::span<const ThemeDiagnostic> records = workspace.diagnostics.records();
    for (const ThemeDiagnostic& record : records) {
        text += " " + std::string(theme_language::diagnostic_code_name(record.code));
    }
    return text.empty() ? std::string(" none") : text;
}

// The element name of the registry type `name`: `flex_panel` is written
// `flex-panel`.
std::string element_of(std::string_view name) {
    std::string element(name);
    std::replace(element.begin(), element.end(), '_', '-');
    return element;
}

std::string document(std::string_view root, std::string_view root_attributes, std::string_view children) {
    std::string text = "<" + std::string(root) + " xmlns=\"urn:gui-forms:form:1\" id=\"placement.root\"";
    if (!root_attributes.empty()) text += " " + std::string(root_attributes);
    text += ">\n" + std::string(children) + "</" + std::string(root) + ">\n";
    return text;
}

const FormSchemaType* find_type(const FormSchema& schema, std::string_view name) {
    for (const FormSchemaType& type : schema.types) {
        if (type.name == name) return &type;
    }
    return nullptr;
}

bool bindable_bounds(const FormSchemaType& type) {
    for (const PropertyDescriptor& property : type.properties) {
        if (property.name == "bounds") return property.bindable;
    }
    return false;
}

void test_flowing_containers_refuse_bounds() {
    const FormSchema& schema = form_catalog::process_registry_schema();
    const FormSchemaType* const button = find_type(schema, "button");
    require(button != nullptr, "the registry schema has button");
    std::vector<std::string> failures{};
    std::size_t flowing = 0U;
    Workspace workspace{};
    for (const FormSchemaType& type : schema.types) {
        if (!form_language::form_type_flows_children(type) || type.create == nullptr) continue;
        ++flowing;
        const std::string root = element_of(type.name);
        // Without bounds the child is admitted: the refusal is the bounds.
        if (build(workspace, document(root, "", "  <button id=\"placement.child\" text=\"Go\"/>\n")) !=
            FormModelOutcome::model_built) {
            failures.push_back(type.name + " refuses a plain child:" + codes_of(workspace));
            continue;
        }
        if (build(workspace, document(root, "", "  <button id=\"placement.child\" bounds=\"0 0 90 28\"/>\n")) !=
                FormModelOutcome::refused ||
            !reported(workspace, DiagnosticCode::form_bounds_in_flow)) {
            failures.push_back(type.name + " admits a child's bounds:" + codes_of(workspace));
        }
        if (bindable_bounds(*button)) {
            const std::string bound = "  <button id=\"placement.child\">\n"
                                      "    <bind property=\"bounds\" to=\"place\"/>\n  </button>\n";
            if (build(workspace, document(root, "", bound)) != FormModelOutcome::refused ||
                !reported(workspace, DiagnosticCode::form_bounds_in_flow)) {
                failures.push_back(type.name + " admits a child's bound bounds:" + codes_of(workspace));
            }
        }
        if (build(workspace, document(root, "placement=\"absolute\"", "")) != FormModelOutcome::refused ||
            !reported(workspace, DiagnosticCode::form_placement_invalid)) {
            failures.push_back(type.name + " admits placement on itself:" + codes_of(workspace));
        }
    }
    // FlexPanel, GridPanel and BlockPanel at least.
    require(flowing >= 3U, "the registry yields the flowing containers, got " + std::to_string(flowing));
    // Every child type with bounds, inside one flowing container.
    std::size_t children = 0U;
    for (const FormSchemaType& type : schema.types) {
        if (type.create == nullptr || type.name == "form") continue;
        bool has_bounds = false;
        for (const PropertyDescriptor& property : type.properties) {
            if (property.name == "bounds" && property.writable) has_bounds = true;
        }
        if (!has_bounds) continue;
        // A type a flex panel does not take as a child at all is not this
        // class's concern.
        const std::string plain = "  <" + element_of(type.name) + " id=\"placement.child\"/>\n";
        if (build(workspace, document("flex-panel", "", plain)) != FormModelOutcome::model_built) continue;
        const std::string child = "  <" + element_of(type.name) + " id=\"placement.child\" bounds=\"0 0 90 28\"/>\n";
        const FormModelOutcome outcome = build(workspace, document("flex-panel", "", child));
        if (outcome == FormModelOutcome::model_built || !reported(workspace, DiagnosticCode::form_bounds_in_flow)) {
            failures.push_back("a flex-panel admits the bounds of a " + type.name + ":" + codes_of(workspace));
        }
        ++children;
    }
    require(children > 40U, "the registry yields the child types with bounds, got " + std::to_string(children));
    std::string report{};
    for (const std::string& failure : failures) report += "\n  " + failure;
    require(failures.empty(), "flowing containers:" + report);
}

void test_absolute_containers_take_the_mark() {
    const FormSchema& schema = form_catalog::process_registry_schema();
    std::vector<std::string> failures{};
    std::size_t found = 0U;
    Workspace workspace{};
    for (const std::string_view name : form_catalog::form_absolute_containers) {
        const FormSchemaType* const type = find_type(schema, name);
        if (type == nullptr || (*type).create == nullptr) continue;
        ++found;
        const std::string kind(name);
        if (!(*type).places_by_bounds || form_language::form_type_flows_children(*type)) {
            failures.push_back(kind + " is not described as placing by bounds");
            continue;
        }
        const std::string root = element_of(name);
        const std::string child = "  <button id=\"placement.child\" text=\"Go\" bounds=\"8 8 90 28\"/>\n";
        if (build(workspace, document(root, "placement=\"absolute\"", child)) != FormModelOutcome::model_built ||
            workspace.model.objects.empty() || !workspace.model.objects[0].placement_marked) {
            failures.push_back(kind + " does not take placement=\"absolute\":" + codes_of(workspace));
        }
        // Absolute is the default: the mark is written, not required.
        if (build(workspace, document(root, "", child)) != FormModelOutcome::model_built ||
            workspace.model.objects.empty() || workspace.model.objects[0].placement_marked) {
            failures.push_back(kind + " without the mark:" + codes_of(workspace));
        }
        if (build(workspace, document(root, "placement=\"flow\"", child)) != FormModelOutcome::refused ||
            !reported(workspace, DiagnosticCode::form_placement_invalid)) {
            failures.push_back(kind + " admits placement=\"flow\":" + codes_of(workspace));
        }
    }
    for (const FormSchemaType& type : schema.types) {
        if (!type.places_by_bounds) continue;
        bool listed = false;
        for (const std::string_view name : form_catalog::form_absolute_containers) {
            if (name == type.name) listed = true;
        }
        if (!listed && type.name != "user_control") {
            failures.push_back(type.name + " places by bounds but is not a listed absolute container");
        }
    }
    require(found >= 5U, "the registry yields the absolute containers, got " + std::to_string(found));
    std::string report{};
    for (const std::string& failure : failures) report += "\n  " + failure;
    require(failures.empty(), "absolute containers:" + report);
}

void test_client_size_content() {
    Workspace workspace{};
    const std::string content = "<form xmlns=\"urn:gui-forms:form:1\" id=\"placement.window\" client-size=\"content\">\n"
                                "  <flex-panel id=\"placement.root\"/>\n</form>\n";
    require(build(workspace, content) == FormModelOutcome::model_built,
            "client-size=\"content\" is admitted:" + codes_of(workspace));
    bool marked = false;
    const FormSchema& schema = form_catalog::process_registry_schema();
    for (const form_language::FormProperty& property : workspace.model.properties) {
        if (property.object.value != 0U) continue;
        const FormSchemaType& root = schema.types[workspace.model.objects[0].schema_type];
        if (root.properties[property.schema_property].name == "client_size") {
            marked = form_language::form_client_size_is_content(property.value);
        }
    }
    require(marked, "client-size=\"content\" is held as content");
    const std::string sized = "<form xmlns=\"urn:gui-forms:form:1\" id=\"placement.window\" client-size=\"480 320\">\n"
                              "  <flex-panel id=\"placement.root\"/>\n</form>\n";
    require(build(workspace, sized) == FormModelOutcome::model_built, "two numbers stay admitted");
    const std::string misspelt = "<form xmlns=\"urn:gui-forms:form:1\" id=\"placement.window\" client-size=\"contents\">\n"
                                 "  <flex-panel id=\"placement.root\"/>\n</form>\n";
    require(build(workspace, misspelt) == FormModelOutcome::refused, "another word is refused");
}

void test_group_box_in_flow_keeps_its_caption() {
    constexpr std::array<double, 4> scales{1.0, 1.25, 1.5, 2.0};
    for (const double scale : scales) {
        const std::string at = " at text scale " + std::to_string(scale);
        std::shared_ptr<FlexPanel> root = make_control<FlexPanel>(StableId("group.root"));
        (*root).flex_direction = FlexDirection::column;
        (*root).align_items = LayoutAlignment::start;
        std::shared_ptr<GroupBox> group = make_control<GroupBox>(StableId("group.box"), "Saving");
        std::shared_ptr<FlexPanel> content = make_control<FlexPanel>(StableId("group.content"));
        (*content).dock = DockStyle::fill;
        std::shared_ptr<CheckBox> option = make_control<CheckBox>(StableId("group.option"), "Save automatically");
        (*content).add_child(option);
        (*group).add_child(content);
        (*root).add_child(group);
        Window window(root, Size{640.0, 480.0});
        window.set_text_scale(scale);
        window.perform_layout();
        const Size natural = (*group).measure_for_layout(LayoutConstraint{max_content_extent(), max_content_extent()});
        const Size inner = (*content).measure_for_layout(LayoutConstraint{max_content_extent(), max_content_extent()});
        require(natural.width >= inner.width && natural.height > inner.height,
                "the group box measures through its content" + at);
        const Rect box = (*group).arranged_bounds();
        const Rect placed = (*content).arranged_bounds();
        const Rect caption = (*group).parts().caption.bounds;
        require(box.width > 0.0 && box.height > 0.0, "the group box takes a size in flow" + at);
        require(placed.y >= caption.y + caption.height - 1.0e-6,
                "the content sits below the caption" + at + ": content at " + std::to_string(placed.y) +
                    ", caption ends at " + std::to_string(caption.y + caption.height));
        require(placed.y + placed.height <= box.height + 1.0e-6, "the content stays inside the box" + at);
        require(window.unanswered_overflow_count() == 0U, "nothing overflows" + at);
    }
}

} // namespace

int main() {
    try {
        test_flowing_containers_refuse_bounds();
        test_absolute_containers_take_the_mark();
        test_client_size_content();
        test_group_box_in_flow_keeps_its_caption();
        std::cout << "form-placement-tests: pass\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "form-placement-tests: fail: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
