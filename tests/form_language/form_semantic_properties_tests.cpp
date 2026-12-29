// The authored semantic properties in form documents (gui-study items 4, 5
// and 8): `landmark`, `language` and `required` are written in a .form as
// any property is, read back from the control under the same name in C++,
// survive an edit and a reload, and reach the semantic snapshot. Tested as
// classes of defect: a control type of the registry whose form vocabulary
// lacks one of the three; a landmark choice, a holder type or a language
// that is lost between the document, the control and the snapshot; a value
// a document can write that the control does not refuse.
#include "src/controls/form_catalog/form_catalog.hpp"
#include "src/core/form_language/form_editor/form_editor.hpp"
#include "src/core/form_language/form_loader/form_loader.hpp"
#include "src/core/form_language/form_model/form_model.hpp"
#include "src/core/form_language/form_xml/form_xml.hpp"
#include "src/core/theme_language/diagnostics/theme_diagnostics.hpp"
#include "src/core/theme_language/source_text/theme_source_text.hpp"

#include "gui_forms/binding/value/binding_value.hpp"
#include "gui_forms/binding/value/binding_value_kind/binding_value_kind.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/group_box.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/scrollable_control.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/controls/user_control.hpp"
#include "gui_forms/semantics/types/semantic_types.hpp"
#include "gui_forms/window/window.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using gui_forms::Control;
using gui_forms::PropertyDescriptor;
using gui_forms::SemanticLandmark;
using gui_forms::SemanticNode;
using gui_forms::SemanticSnapshot;
using gui_forms::SemanticState;
using gui_forms::form_language::FormDocument;
using gui_forms::form_language::FormEditOutcome;
using gui_forms::form_language::FormLoadOutcome;
using gui_forms::form_language::FormModel;
using gui_forms::form_language::FormModelOutcome;
using gui_forms::form_language::FormSchema;
using gui_forms::form_language::FormSchemaType;
using gui_forms::form_language::FormSources;
using gui_forms::form_language::FormSyntax;
using gui_forms::form_language::LoadedForm;
using gui_forms::form_language::form_control_type;
using gui_forms::form_language::load_form;
using gui_forms::form_language::open_form_document;
using gui_forms::form_language::read_form_model;
using gui_forms::form_language::reset_form_property;
using gui_forms::form_language::set_form_property;
using gui_forms::theme_language::ThemeDiagnostic;
using gui_forms::theme_language::ThemeDiagnosticList;
using gui_forms::theme_language::ThemeSource;
using gui_forms::theme_language::diagnostic_code_name;

int failures = 0;

void require(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

struct LandmarkChoice final {
    std::string_view written{};
    SemanticLandmark landmark{SemanticLandmark::none};
};

constexpr std::array<LandmarkChoice, 6U> landmark_choices{{
    {"none", SemanticLandmark::none},
    {"main", SemanticLandmark::main},
    {"navigation", SemanticLandmark::navigation},
    {"search", SemanticLandmark::search},
    {"form", SemanticLandmark::form},
    {"region", SemanticLandmark::region},
}};

const PropertyDescriptor* find_property(const FormSchemaType& type, std::string_view name) {
    for (const PropertyDescriptor& property : type.properties) {
        if (property.name == name) return &property;
    }
    return nullptr;
}

// recursion-bound: maximum_control_tree_depth + maximum_virtual_semantic_depth; 48 bytes per level
const SemanticNode* find_node(const std::vector<SemanticNode>& nodes, std::string_view stable_id) {
    for (const SemanticNode& node : nodes) {
        if (node.stable_id == stable_id) return &node;
        const SemanticNode* const found = find_node(node.children, stable_id);
        if (found != nullptr) return found;
    }
    return nullptr;
}
const SemanticNode* find_node(std::vector<SemanticNode>&&, std::string_view) = delete;

Control::Ptr find_object(const LoadedForm& loaded, std::string_view stable_id) {
    for (const gui_forms::Component::Ptr& object : loaded.objects) {
        const Control::Ptr control = std::dynamic_pointer_cast<Control>(object);
        if (control != nullptr && (*control).stable_id().value() == stable_id) return control;
    }
    return nullptr;
}

// The caller-owned storage one load fills.
struct Workspace final {
    std::string text{};
    ThemeSource source{};
    FormSyntax syntax{};
    FormModel model{};
    ThemeDiagnosticList diagnostics{};
};

void print_diagnostics(const ThemeDiagnosticList& diagnostics) {
    for (const ThemeDiagnostic& record : diagnostics.records()) {
        std::cerr << "  " << diagnostic_code_name(record.code) << ' ' << record.position.line.value << ':'
                  << record.position.column.value << ' ' << record.rule << ' ' << record.property << ' '
                  << record.detail << '\n';
    }
}

// Reads and loads `text`; refused at the model or at the load.
FormLoadOutcome load(Workspace& workspace, std::string_view text, const FormSchema& schema, LoadedForm& loaded) {
    workspace.text = std::string(text);
    workspace.diagnostics.clear();
    workspace.source.file = "semantic.form";
    workspace.source.text = workspace.text;
    const FormModelOutcome built =
        read_form_model(workspace.source, workspace.syntax, schema, workspace.model, workspace.diagnostics);
    if (built != FormModelOutcome::model_built) return FormLoadOutcome::refused;
    const FormSources no_sources{};
    const FormLoadOutcome outcome =
        load_form(workspace.source, schema, workspace.model, no_sources, loaded, workspace.diagnostics);
    return outcome;
}

FormSchema sample_schema() {
    FormSchema schema{};
    schema.types.push_back(form_control_type<gui_forms::UserControl>("user_control"));
    schema.types.push_back(form_control_type<gui_forms::Panel>("panel"));
    schema.types.push_back(form_control_type<gui_forms::GroupBox>("group_box"));
    schema.types.push_back(form_control_type<gui_forms::ScrollableControl>("scrollable_control"));
    schema.types.push_back(form_control_type<gui_forms::Label>("label"));
    schema.types.push_back(form_control_type<gui_forms::TextBox>("text_box"));
    return schema;
}

// Every control type the registry lets a document name describes the three
// properties alike: a type that drops one, or describes it with another
// kind or other choices, is the defect.
void test_every_control_type_describes_the_properties() {
    const FormSchema schema = gui_forms::form_catalog::registry_form_schema();
    std::size_t controls = 0U;
    for (const FormSchemaType& type : schema.types) {
        if (!type.holds_children || type.name == "form") continue;
        ++controls;
        const PropertyDescriptor* const language = find_property(type, "language");
        const PropertyDescriptor* const required = find_property(type, "required");
        const PropertyDescriptor* const landmark = find_property(type, "landmark");
        require(language != nullptr && (*language).kind == gui_forms::BindingValueKind::text,
                type.name + " describes language as text");
        require(required != nullptr && (*required).kind == gui_forms::BindingValueKind::boolean,
                type.name + " describes required as a boolean");
        require(landmark != nullptr && (*landmark).kind == gui_forms::BindingValueKind::enumeration &&
                    (*landmark).enumeration != nullptr,
                type.name + " describes landmark as an enumeration");
        if (landmark == nullptr || (*landmark).enumeration == nullptr) continue;
        const gui_forms::PropertyEnumDescriptor& choices = *(*landmark).enumeration;
        bool same = choices.choices.size() == landmark_choices.size() && !choices.flags;
        for (std::size_t index = 0U; same && index < landmark_choices.size(); ++index) {
            same = choices.choices[index].name == landmark_choices[index].written &&
                   choices.choices[index].value == static_cast<std::int64_t>(landmark_choices[index].landmark);
        }
        require(same, type.name + "'s landmark choices are SemanticLandmark's");
    }
    require(controls > 50U, "the registry names its control types");
}

std::string document_with(std::string_view holder, std::string_view landmark) {
    std::string text = "<user-control xmlns=\"urn:gui-forms:form:1\" id=\"semantic.root\" language=\"en\">\n";
    text += "  <" + std::string(holder) + " id=\"semantic.holder\" landmark=\"" + std::string(landmark) +
            "\" language=\"fr-CA\" bounds=\"0 0 300 200\">\n";
    text += "    <label id=\"semantic.inherits\" text=\"Nom\" bounds=\"4 20 120 20\"/>\n";
    text += "    <label id=\"semantic.own\" text=\"Grüezi\" language=\"de-CH\" bounds=\"4 44 120 20\"/>\n";
    text += "    <text-box id=\"semantic.field\" required=\"true\" maximum-length=\"20\" bounds=\"4 68 200 24\"/>\n";
    text += "  </" + std::string(holder) + ">\n";
    text += "</user-control>\n";
    return text;
}

// Checks the loaded controls and their snapshot against what the document
// wrote: `landmark` on the holder, `required` on the field, and the
// language of each node by inheritance.
void require_published(const LoadedForm& loaded, SemanticLandmark landmark, bool required,
                       const std::string& context) {
    const Control::Ptr holder = find_object(loaded, "semantic.holder");
    const Control::Ptr field = find_object(loaded, "semantic.field");
    const Control::Ptr own = find_object(loaded, "semantic.own");
    require(loaded.root != nullptr && holder != nullptr && field != nullptr && own != nullptr,
            context + ": the objects load");
    if (loaded.root == nullptr || holder == nullptr || field == nullptr || own == nullptr) return;
    // The C++ face reads under the same names.
    require((*holder).landmark.read() == landmark, context + ": the holder's landmark property");
    require((*holder).language.read() == "fr-CA", context + ": the holder's language property");
    require((*field).required.read() == required, context + ": the field's required property");
    require((*own).language.read() == "de-CH", context + ": the label's own language property");
    const std::shared_ptr<gui_forms::TextBox> box = std::dynamic_pointer_cast<gui_forms::TextBox>(field);
    require(box != nullptr && (*box).maximum_length.read() == 20U, context + ": maximum-length is the field's limit");

    gui_forms::Window window(loaded.root, {320.0, 220.0});
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    const SemanticNode* const holder_node = find_node(snapshot.roots, "semantic.holder");
    const SemanticNode* const field_node = find_node(snapshot.roots, "semantic.field");
    const SemanticNode* const inherits_node = find_node(snapshot.roots, "semantic.inherits");
    const SemanticNode* const own_node = find_node(snapshot.roots, "semantic.own");
    if (landmark != SemanticLandmark::none) {
        require(holder_node != nullptr && (*holder_node).landmark == landmark,
                context + ": the snapshot publishes the holder's landmark");
    } else {
        require(holder_node == nullptr || (*holder_node).landmark == SemanticLandmark::none,
                context + ": no landmark is published for none");
    }
    require(field_node != nullptr &&
                gui_forms::has_semantic_state((*field_node).states, SemanticState::required) == required,
            context + ": the snapshot publishes the field's required state");
    require(field_node != nullptr && (*field_node).language == "fr-CA",
            context + ": the field inherits the holder's language");
    require(inherits_node != nullptr && (*inherits_node).language == "fr-CA",
            context + ": the label inherits the holder's language");
    require(own_node != nullptr && (*own_node).language == "de-CH",
            context + ": the label's own language is published");
}

// Every landmark choice on every holder type: load, check, edit the
// document to the next choice and to required="false", load the edited
// text, check again, then reset both and check the defaults.
void test_documents_round_trip_every_landmark_on_every_holder() {
    const FormSchema schema = sample_schema();
    constexpr std::array<std::string_view, 3U> holders{{"panel", "group-box", "scrollable-control"}};
    for (const std::string_view holder : holders) {
        for (std::size_t index = 0U; index < landmark_choices.size(); ++index) {
            const LandmarkChoice& choice = landmark_choices[index];
            const LandmarkChoice& next = landmark_choices[(index + 1U) % landmark_choices.size()];
            const std::string context = std::string(holder) + " " + std::string(choice.written);
            const std::string text = document_with(holder, choice.written);

            Workspace workspace{};
            LoadedForm loaded{};
            const FormLoadOutcome outcome = load(workspace, text, schema, loaded);
            if (outcome != FormLoadOutcome::loaded) print_diagnostics(workspace.diagnostics);
            require(outcome == FormLoadOutcome::loaded, context + ": the document loads");
            if (outcome != FormLoadOutcome::loaded) continue;
            require_published(loaded, choice.landmark, true, context);

            FormDocument document{};
            ThemeDiagnosticList diagnostics{};
            require(open_form_document(document, "semantic.form", text, schema, diagnostics) == FormEditOutcome::edited,
                    context + ": the document opens for editing");
            require(set_form_property(document, "semantic.holder", "landmark", next.written, schema, diagnostics) ==
                        FormEditOutcome::edited,
                    context + ": the landmark edits");
            require(set_form_property(document, "semantic.field", "required", "false", schema, diagnostics) ==
                        FormEditOutcome::edited,
                    context + ": required edits");
            Workspace edited_workspace{};
            LoadedForm edited{};
            require(load(edited_workspace, document.text, schema, edited) == FormLoadOutcome::loaded,
                    context + ": the edited document loads");
            require_published(edited, next.landmark, false, context + " edited");

            require(reset_form_property(document, "semantic.holder", "landmark", schema, diagnostics) ==
                        FormEditOutcome::edited,
                    context + ": the landmark resets");
            require(reset_form_property(document, "semantic.field", "required", schema, diagnostics) ==
                        FormEditOutcome::edited,
                    context + ": required resets");
            Workspace reset_workspace{};
            LoadedForm reset{};
            require(load(reset_workspace, document.text, schema, reset) == FormLoadOutcome::loaded,
                    context + ": the reset document loads");
            require_published(reset, SemanticLandmark::none, false, context + " reset");
        }
    }
}

// Each value a document can write but the property must refuse: the model
// refuses an unknown landmark, the control refuses a language that is not a
// tag; either way nothing loads.
void test_refused_values_never_load() {
    const FormSchema schema = sample_schema();
    constexpr std::array<std::string_view, 3U> landmarks{{"sidebar", "Main", "main navigation"}};
    for (const std::string_view landmark : landmarks) {
        Workspace workspace{};
        LoadedForm loaded{};
        require(load(workspace, document_with("panel", landmark), schema, loaded) == FormLoadOutcome::refused,
                "the landmark " + std::string(landmark) + " is refused");
    }
    constexpr std::array<std::string_view, 4U> languages{{"not a tag", "-fr", "fr-", "fr_CA"}};
    for (const std::string_view language : languages) {
        const std::string text = "<user-control xmlns=\"urn:gui-forms:form:1\" id=\"semantic.root\" language=\"" +
                                 std::string(language) + "\"/>\n";
        Workspace workspace{};
        LoadedForm loaded{};
        require(load(workspace, text, schema, loaded) == FormLoadOutcome::refused,
                "the language " + std::string(language) + " is refused");
    }
    constexpr std::array<std::string_view, 2U> requireds{{"yes", "1"}};
    for (const std::string_view required : requireds) {
        const std::string text = "<user-control xmlns=\"urn:gui-forms:form:1\" id=\"semantic.root\" required=\"" +
                                 std::string(required) + "\"/>\n";
        Workspace workspace{};
        LoadedForm loaded{};
        require(load(workspace, text, schema, loaded) == FormLoadOutcome::refused,
                "required=" + std::string(required) + " is refused");
    }
}

// The property and the setter are one fact: a write through either reads
// back through both, for every landmark and both required values.
void test_property_and_setter_are_one_fact() {
    const std::shared_ptr<gui_forms::Panel> panel = gui_forms::make_control<gui_forms::Panel>(gui_forms::StableId("one.panel"));
    for (const LandmarkChoice& choice : landmark_choices) {
        (*panel).landmark = choice.landmark;
        const gui_forms::detail::ControlSemanticFacts* const facts = (*panel).semantic_facts();
        require(facts == nullptr ? choice.landmark == SemanticLandmark::none : (*facts).landmark == choice.landmark,
                "the landmark property writes the fact " + std::string(choice.written));
        (*panel).set_semantic_landmark(SemanticLandmark::none);
        (*panel).set_semantic_landmark(choice.landmark);
        require((*panel).landmark.read() == choice.landmark,
                "the landmark setter reads through the property " + std::string(choice.written));
    }
    (*panel).required = true;
    require((*panel).required.read(), "required writes");
    (*panel).set_semantic_required(false);
    require(!(*panel).required.read(), "the required setter reads through the property");
    (*panel).language = "sv";
    require((*panel).language.read() == "sv", "language writes");
    (*panel).set_semantic_language("");
    require((*panel).language.read().empty(), "the language setter reads through the property");
    bool refused = false;
    try {
        (*panel).language = "not a tag";
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused && (*panel).language.read().empty(), "the property refuses what the setter refuses");
}

} // namespace

int main() {
    test_every_control_type_describes_the_properties();
    test_documents_round_trip_every_landmark_on_every_holder();
    test_refused_values_never_load();
    test_property_and_setter_are_one_fact();
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "form semantic properties tests passed\n";
    return 0;
}
