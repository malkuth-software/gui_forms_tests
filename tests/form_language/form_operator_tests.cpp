// Form operators (gui-study items 18 to 20): `pair`, `run` and
// `lead-scope`. Each test hunts a class:
// - every malformed operator is refused with its own code at its own line
//   (one fixture per refusal kind), and the admitted forms build the
//   model's records (a run of pairs included);
// - over random forms, at 100% to 200% text scale, left to right and right
//   to left, in a GridPanel and in a FlexPanel column, every lead of a
//   container is as wide as its widest lead, the leads share one start
//   edge, and each lead stands on its subject's inline-start side;
// - a run places its members exactly where the flex solver places the same
//   items under the `justify-content` its distribution names, over random
//   member counts, sizes and widths, mirrored right to left;
// - a lead scope over three group boxes gives one lead column;
// - every member carries its facts (:lead, :subject, its run position), and
//   a Label lead's mnemonic focuses its subject;
// - the form export round-trips every operator: a window that applies a
//   document with pairs, runs and lead scopes (on its root and below it)
//   lays out and relates exactly as a fresh load of that document, its
//   export re-reads to the same operator records, and a revert or a second
//   apply leaves no relation behind or doubled.

#include "src/core/form_language/form_export/form_export.hpp"
#include "src/core/form_language/form_loader/form_loader.hpp"
#include "src/core/form_language/form_model/form_model.hpp"
#include "src/core/form_language/form_xml/form_xml.hpp"
#include "src/core/theme_language/diagnostics/theme_diagnostics.hpp"
#include "src/core/theme_language/source_text/theme_source_text.hpp"

#include "gui_forms/basic_controls.hpp"
#include "gui_forms/container_controls.hpp"
#include "gui_forms/controls/flex_panel.hpp"
#include "gui_forms/controls/grid_panel.hpp"
#include "gui_forms/controls/group_box.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/layout_operators.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/layout/geometry/geometry_facts.hpp"
#include "gui_forms/window.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using namespace gui_forms;
using gui_forms::form_language::FormModel;
using gui_forms::form_language::FormModelOutcome;
using gui_forms::form_language::FormSchema;
using gui_forms::form_language::FormSyntax;
using gui_forms::form_language::form_control_type;
using gui_forms::form_language::read_form_model;
using gui_forms::theme_language::DiagnosticCode;
using gui_forms::theme_language::ThemeDiagnostic;
using gui_forms::theme_language::ThemeDiagnosticList;
using gui_forms::theme_language::ThemeSource;
using gui_forms::theme_language::diagnostic_code_name;

namespace {

int failures = 0;

void require(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

bool near(double left, double right) {
    return std::abs(left - right) <= 0.01;
}

// A small deterministic generator: the same forms on every run.
class Draw final {
public:
    explicit Draw(std::uint32_t seed) : state_(seed) {}
    std::uint32_t below(std::uint32_t bound) {
        state_ = state_ * 1664525U + 1013904223U;
        return (state_ >> 8U) % bound;
    }

private:
    std::uint32_t state_{};
};

// -- The model's refusals ------------------------------------------------------

FormSchema operator_schema() {
    FormSchema schema{};
    schema.types.push_back(form_control_type<GridPanel>("grid_panel"));
    schema.types.push_back(form_control_type<FlexPanel>("flex_panel"));
    schema.types.push_back(form_control_type<BlockPanel>("block_panel"));
    schema.types.push_back(form_control_type<GroupBox>("group_box"));
    schema.types.push_back(form_control_type<Label>("label"));
    schema.types.push_back(form_control_type<TextBox>("text_box"));
    schema.types.push_back(form_control_type<Button>("button"));
    return schema;
}

struct Built final {
    std::string text{};
    ThemeSource source{};
    FormSyntax syntax{};
    FormModel model{};
    ThemeDiagnosticList diagnostics{};
    FormModelOutcome outcome{FormModelOutcome::refused};
};

// `body` inside a root `container` element; the body starts on line 2.
void build(Built& built, std::string_view container, std::string_view body, const FormSchema& schema) {
    built.text = "<" + std::string(container) + " xmlns=\"urn:gui-forms:form:1\" id=\"root\">\n" + std::string(body) +
                 "</" + std::string(container) + ">\n";
    built.source.file = "operators.form";
    built.source.text = built.text;
    built.diagnostics.clear();
    built.outcome = read_form_model(built.source, built.syntax, schema, built.model, built.diagnostics);
}

struct Refusal final {
    std::string_view name{};
    std::string_view container{};
    std::string_view body{};
    DiagnosticCode code{};
    // The line the refusal names (the document's line 1 is the root).
    std::uint32_t line{};
};

void test_refusals() {
    const FormSchema schema = operator_schema();
    const std::array<Refusal, 17> refusals{{
        {"a pair of one", "grid-panel", "<pair>\n<label id=\"a\"/>\n</pair>\n", DiagnosticCode::form_pair_invalid, 2U},
        {"a pair of three", "grid-panel",
         "<pair>\n<label id=\"a\"/>\n<text-box id=\"b\"/>\n<text-box id=\"c\"/>\n</pair>\n",
         DiagnosticCode::form_pair_invalid, 2U},
        {"a pair holding a span", "grid-panel",
         "<pair>\n<label id=\"a\"/>\n<span anchor=\"0 0\"/>\n<text-box id=\"b\"/>\n</pair>\n",
         DiagnosticCode::form_pair_invalid, 4U},
        {"a pair with an attribute", "grid-panel", "<pair\n gap=\"4\">\n<label id=\"a\"/>\n<text-box id=\"b\"/>\n</pair>\n",
         DiagnosticCode::form_pair_invalid, 3U},
        {"a run of one", "flex-panel", "<run>\n<button id=\"a\"/>\n</run>\n", DiagnosticCode::form_run_invalid, 2U},
        {"a run along no axis", "flex-panel",
         "<run\n axis=\"diagonal\">\n<button id=\"a\"/>\n<button id=\"b\"/>\n</run>\n",
         DiagnosticCode::form_run_invalid, 3U},
        {"a run with no such distribution", "flex-panel",
         "<run\n distribute=\"spread\">\n<button id=\"a\"/>\n<button id=\"b\"/>\n</run>\n",
         DiagnosticCode::form_run_invalid, 3U},
        {"bounds on a pair member", "grid-panel",
         "<pair>\n<label id=\"a\"\n bounds=\"0 0 40 20\"/>\n<text-box id=\"b\"/>\n</pair>\n",
         DiagnosticCode::form_operator_bounds, 4U},
        {"bounds on a run member", "flex-panel",
         "<run>\n<button id=\"a\"/>\n<button id=\"b\"\n bounds=\"0 0 40 20\"/>\n</run>\n",
         DiagnosticCode::form_operator_bounds, 5U},
        {"a pair in a group box", "group-box", "<pair>\n<label id=\"a\"/>\n<text-box id=\"b\"/>\n</pair>\n",
         DiagnosticCode::form_operator_placement, 2U},
        {"a pair in a block panel", "block-panel", "<pair>\n<label id=\"a\"/>\n<text-box id=\"b\"/>\n</pair>\n",
         DiagnosticCode::form_operator_placement, 2U},
        {"a run in a grid", "grid-panel", "<run>\n<button id=\"a\"/>\n<button id=\"b\"/>\n</run>\n",
         DiagnosticCode::form_operator_placement, 2U},
        {"a pair in a pair", "grid-panel",
         "<pair>\n<label id=\"a\"/>\n<pair>\n<label id=\"b\"/>\n<text-box id=\"c\"/>\n</pair>\n</pair>\n",
         DiagnosticCode::form_operator_nesting, 4U},
        {"a run in a run", "flex-panel",
         "<run>\n<button id=\"a\"/>\n<run>\n<button id=\"b\"/>\n<button id=\"c\"/>\n</run>\n</run>\n",
         DiagnosticCode::form_operator_nesting, 4U},
        {"a run in a pair", "flex-panel",
         "<pair>\n<label id=\"a\"/>\n<run>\n<button id=\"b\"/>\n<button id=\"c\"/>\n</run>\n</pair>\n",
         DiagnosticCode::form_operator_nesting, 4U},
        {"a pair naming a control", "grid-panel",
         "<pair\n for=\"b\">\n<label id=\"a\"/>\n<text-box id=\"b\"/>\n</pair>\n",
         DiagnosticCode::form_operator_reference, 3U},
        {"a run naming a control", "flex-panel",
         "<run\n after=\"root\">\n<button id=\"a\"/>\n<button id=\"b\"/>\n</run>\n",
         DiagnosticCode::form_operator_reference, 3U},
    }};
    for (const Refusal& refusal : refusals) {
        Built built{};
        build(built, refusal.container, refusal.body, schema);
        const std::string where(refusal.name);
        require(built.outcome == FormModelOutcome::refused, where + " is refused");
        bool found = false;
        for (const ThemeDiagnostic& diagnostic : built.diagnostics.records()) {
            if (diagnostic.code != refusal.code) {
                continue;
            }
            found = true;
            require(diagnostic.file == "operators.form" && diagnostic.position.line.value == refusal.line &&
                        diagnostic.position.column.value >= 1U,
                    where + ": " + std::string(diagnostic_code_name(refusal.code)) + " at line " +
                        std::to_string(diagnostic.position.line.value) + ", not " + std::to_string(refusal.line));
        }
        require(found, where + " reports " + std::string(diagnostic_code_name(refusal.code)));
    }
}

void test_admitted() {
    const FormSchema schema = operator_schema();
    Built built{};
    build(built, "flex-panel",
          "<run axis=\"row\" distribute=\"equispaced\">\n"
          "<pair>\n<label id=\"a\"/>\n<text-box id=\"b\"/>\n</pair>\n"
          "<button id=\"c\"/>\n"
          "<pair>\n<label id=\"d\"/>\n<text-box id=\"e\"/>\n</pair>\n"
          "</run>\n",
          schema);
    require(built.outcome == FormModelOutcome::model_built, "a run of pairs builds");
    require(built.model.pairs.size() == 2U && built.model.runs.size() == 1U, "two pairs and one run");
    if (built.model.runs.size() == 1U) {
        const form_language::FormRun& run = built.model.runs.front();
        require(run.distribute == RunDistribution::equispaced && run.members.size() == 3U,
                "the run has three members, equispaced");
        require(run.members.size() == 3U && run.members[0].first.value != run.members[0].last.value &&
                    run.members[1].first.value == run.members[1].last.value,
                "a pair is one member, lead first");
    }
    // Every object is a child of the operator's container.
    for (std::size_t index = 1U; index < built.model.objects.size(); ++index) {
        const form_language::FormObject& object = built.model.objects[index];
        require(object.parent.has_value() && (*object.parent).value == 0U && object.operator_member,
                object.stable_id + " is the container's child and an operator member");
    }
    Built scoped{};
    build(scoped, "flex-panel",
          "<group-box id=\"g\" lead-scope=\"yes\">\n<grid-panel id=\"h\">\n<pair>\n<label id=\"a\"/>\n"
          "<text-box id=\"b\"/>\n</pair>\n</grid-panel>\n</group-box>\n",
          schema);
    require(scoped.outcome == FormModelOutcome::model_built && scoped.model.objects.size() > 1U &&
                scoped.model.objects[1].lead_scope,
            "lead-scope=\"yes\" marks its container");
    Built misspelt{};
    build(misspelt, "grid-panel", "<grid-panel id=\"a\" lead-scope=\"maybe\"/>\n", schema);
    require(misspelt.outcome == FormModelOutcome::refused, "lead-scope is yes or no");
}

// -- Lead columns over random forms ------------------------------------------------

constexpr std::array<double, 5> text_scales{{1.0, 1.25, 1.5, 1.75, 2.0}};

std::string caption(Draw& draw) {
    const std::uint32_t length = 1U + draw.below(28U);
    std::string text{};
    for (std::uint32_t index = 0U; index < length; ++index) {
        text.push_back(index % 6U == 5U ? ' ' : static_cast<char>('a' + draw.below(26U)));
    }
    return text;
}

struct Form final {
    std::shared_ptr<ContainerControl> container{};
    std::vector<std::shared_ptr<Label>> leads{};
    std::vector<std::shared_ptr<TextBox>> subjects{};
};

Form random_form(Draw& draw, bool grid, std::size_t seed) {
    Form form{};
    const std::string base = "form" + std::to_string(seed);
    if (grid) {
        std::shared_ptr<GridPanel> panel = make_control<GridPanel>(StableId(base));
        (*panel).set_property_value("style",
                                    BindingValue{std::string("grid-template-columns: auto 1fr; column-gap: 8px")});
        form.container = panel;
    } else {
        std::shared_ptr<FlexPanel> panel = make_control<FlexPanel>(StableId(base));
        (*panel).set_property_value("style", BindingValue{std::string("flex-direction: column; column-gap: 8px")});
        form.container = panel;
    }
    const std::uint32_t count = 1U + draw.below(7U);
    for (std::uint32_t index = 0U; index < count; ++index) {
        const std::string id = base + ".f" + std::to_string(index);
        std::shared_ptr<Label> lead = make_control<Label>(StableId(id + ".caption"), caption(draw));
        std::shared_ptr<TextBox> subject = make_control<TextBox>(StableId(id));
        // No margins: the lead column is then the leads' border boxes.
        (*lead).margin = {0.0, 0.0, 0.0, 0.0};
        (*subject).margin = {0.0, 0.0, 0.0, 0.0};
        (*form.container).add_child(lead);
        (*form.container).add_child(subject);
        (*form.container).pair_children(lead, subject);
        form.leads.push_back(lead);
        form.subjects.push_back(subject);
    }
    return form;
}

void test_lead_columns() {
    Draw draw(18U);
    std::size_t seed = 0U;
    for (std::size_t round = 0U; round < 24U; ++round) {
        for (const bool grid : {true, false}) {
            for (const bool right_to_left : {false, true}) {
                const Form form = random_form(draw, grid, seed++);
                if (right_to_left) {
                    (*form.container).layout_direction = LayoutDirection::right_to_left;
                }
                Window window(form.container, Size{640.0, 480.0});
                for (const double scale : text_scales) {
                    window.set_text_scale(scale);
                    window.perform_layout();
                    const std::string where = std::string(grid ? "grid" : "flex column") +
                                              (right_to_left ? " rtl" : " ltr") + " form " + std::to_string(seed) +
                                              " at text scale " + std::to_string(scale);
                    double widest = 0.0;
                    for (const std::shared_ptr<Label>& lead : form.leads) {
                        const Size natural =
                            (*lead).measure_for_layout(LayoutConstraint{max_content_extent(), max_content_extent()});
                        widest = std::max(widest, natural.width);
                    }
                    require(near((*form.container).used_lead_width(), widest),
                            where + ": the lead column is the widest lead");
                    const Rect first = (*form.leads.front()).arranged_bounds();
                    for (std::size_t index = 0U; index < form.leads.size(); ++index) {
                        const Rect lead = (*form.leads[index]).arranged_bounds();
                        const Rect subject = (*form.subjects[index]).arranged_bounds();
                        require(near(lead.width, widest), where + ": lead " + std::to_string(index) +
                                                              " is the column's width");
                        const double edge = right_to_left ? lead.x + lead.width : lead.x;
                        const double first_edge = right_to_left ? first.x + first.width : first.x;
                        require(near(edge, first_edge), where + ": the leads share their start edge");
                        const bool before = right_to_left ? lead.x >= subject.x + subject.width - 0.01
                                                          : lead.x + lead.width <= subject.x + 0.01;
                        require(before, where + ": lead " + std::to_string(index) + " stands before its subject");
                    }
                }
            }
        }
    }
}

// -- Runs against justify-content ---------------------------------------------------

constexpr std::array<RunDistribution, 5> distributions{{RunDistribution::left, RunDistribution::center,
                                                         RunDistribution::right, RunDistribution::justify,
                                                         RunDistribution::equispaced}};
constexpr std::array<std::string_view, 5> justified{{"start", "center", "end", "space-between", "space-evenly"}};

struct Row final {
    std::shared_ptr<FlexPanel> panel{};
    std::vector<std::shared_ptr<Control>> members{};
};

Row run_row(const std::string& base, const std::vector<double>& widths, std::string_view justify, bool right_to_left) {
    Row row{};
    row.panel = make_control<FlexPanel>(StableId(base));
    (*row.panel).padding = {0.0, 0.0, 0.0, 0.0};
    (*row.panel).set_property_value("style", BindingValue{"flex-direction: row; justify-content: " +
                                                          std::string(justify)});
    if (right_to_left) {
        (*row.panel).layout_direction = LayoutDirection::right_to_left;
    }
    FlexItemLayout rigid{};
    rigid.flex.shrink = FlexFactor{0.0};
    for (std::size_t index = 0U; index < widths.size(); ++index) {
        std::shared_ptr<Control> member = make_control<Control>(StableId(base + ".m" + std::to_string(index)));
        (*member).set_requested_bounds({0.0, 0.0, widths[index], 20.0});
        (*member).margin = {0.0, 0.0, 0.0, 0.0};
        (*row.panel).add_child(member);
        (*row.panel).set_item_layout(*member, rigid);
        row.members.push_back(member);
    }
    return row;
}

void test_runs() {
    Draw draw(19U);
    for (std::size_t round = 0U; round < 40U; ++round) {
        const std::size_t count = 2U + draw.below(5U);
        std::vector<double> widths{};
        double total = 0.0;
        for (std::size_t index = 0U; index < count; ++index) {
            widths.push_back(10.0 + static_cast<double>(draw.below(60U)));
            total += widths.back();
        }
        const double width = total + static_cast<double>(draw.below(300U));
        for (std::size_t choice = 0U; choice < distributions.size(); ++choice) {
            for (const bool right_to_left : {false, true}) {
                const std::string base = "run" + std::to_string(round) + "." + std::to_string(choice);
                Row operated = run_row(base, widths, "start", right_to_left);
                std::vector<RunMember> members{};
                for (const std::shared_ptr<Control>& member : operated.members) {
                    members.push_back(RunMember{member, member});
                }
                (*operated.panel).run_children(RunAxis::row, distributions[choice], members);
                Row reference = run_row(base + ".reference", widths, justified[choice], right_to_left);
                Window first(operated.panel, Size{width, 40.0});
                Window second(reference.panel, Size{width, 40.0});
                first.perform_layout();
                second.perform_layout();
                for (std::size_t index = 0U; index < count; ++index) {
                    const Rect placed = (*operated.members[index]).arranged_bounds();
                    const Rect expected = (*reference.members[index]).arranged_bounds();
                    require(near(placed.x, expected.x) && near(placed.width, expected.width),
                            base + (right_to_left ? " rtl" : " ltr") + ": member " + std::to_string(index) + " at " +
                                std::to_string(placed.x) + ", justify-content " + std::string(justified[choice]) +
                                " at " + std::to_string(expected.x));
                    const OperatorFacts facts = read_operator_facts(*operated.members[index]);
                    require(facts.run_position == index + 1U && facts.run_size == count,
                            base + ": member " + std::to_string(index) + " publishes its place in the run");
                }
            }
        }
    }
}

// -- A lead scope over three group boxes ---------------------------------------------

void test_lead_scope() {
    std::shared_ptr<FlexPanel> page = make_control<FlexPanel>(StableId("scope"));
    (*page).set_property_value("style", BindingValue{std::string("flex-direction: column; row-gap: 8px")});
    const std::shared_ptr<LeadColumn> column = std::make_shared<LeadColumn>();
    const std::array<std::string_view, 3> captions{{"Tint", "A much longer caption", "Edge"}};
    std::vector<std::shared_ptr<Label>> leads{};
    for (std::size_t index = 0U; index < captions.size(); ++index) {
        const std::string base = "scope.g" + std::to_string(index);
        std::shared_ptr<GroupBox> group = make_control<GroupBox>(StableId(base));
        (*group).set_requested_bounds({0.0, 0.0, 400.0, 80.0});
        std::shared_ptr<GridPanel> fields = make_control<GridPanel>(StableId(base + ".fields"));
        (*fields).set_property_value("style", BindingValue{std::string("grid-template-columns: auto 1fr")});
        (*fields).dock = DockStyle::fill;
        std::shared_ptr<Label> lead = make_control<Label>(StableId(base + ".caption"), std::string(captions[index]));
        std::shared_ptr<TextBox> subject = make_control<TextBox>(StableId(base + ".field"));
        (*lead).margin = {0.0, 0.0, 0.0, 0.0};
        (*fields).add_child(lead);
        (*fields).add_child(subject);
        (*fields).pair_children(lead, subject);
        (*fields).share_lead_column(column);
        (*group).add_child(fields);
        (*page).add_child(group);
        leads.push_back(lead);
    }
    Window window(page, Size{480.0, 360.0});
    window.perform_layout();
    double widest = 0.0;
    for (const std::shared_ptr<Label>& lead : leads) {
        widest = std::max(widest, (*lead).measure_for_layout(LayoutConstraint{max_content_extent(),
                                                                              max_content_extent()}).width);
    }
    require((*column).container_count() == 3U, "three containers share the lead column");
    require(near((*column).width(), widest), "the shared column is the widest lead of the three");
    for (const std::shared_ptr<Label>& lead : leads) {
        require((*lead).arranged_bounds().width >= widest - 0.01, "every lead of the scope is the column's width");
    }
}

// -- Facts, names and keys ----------------------------------------------------------

void test_facts_and_mnemonic() {
    std::shared_ptr<GridPanel> fields = make_control<GridPanel>(StableId("keys"));
    (*fields).set_property_value("style", BindingValue{std::string("grid-template-columns: auto 1fr")});
    std::shared_ptr<TextBox> before = make_control<TextBox>(StableId("keys.before"));
    std::shared_ptr<Label> lead = make_control<Label>(StableId("keys.caption"), "&Tint");
    std::shared_ptr<TextBox> other = make_control<TextBox>(StableId("keys.other"));
    std::shared_ptr<TextBox> subject = make_control<TextBox>(StableId("keys.tint"));
    (*fields).add_child(before);
    (*fields).add_child(lead);
    (*fields).add_child(other);
    (*fields).add_child(subject);
    // The subject is not the next Tab stop after the lead: the pair, not
    // the tab order, decides what the mnemonic focuses.
    (*fields).pair_children(lead, subject);
    Window window(fields, Size{400.0, 200.0});
    window.perform_layout();
    require(read_operator_facts(*lead).pair == PairRole::lead &&
                read_operator_facts(*subject).pair == PairRole::subject &&
                read_operator_facts(*other).pair == PairRole::none,
            "the pair's members carry :lead and :subject, and no other control does");
    require((*lead).labelled_control() == subject, "a Label lead labels its subject");
    KeyEvent mnemonic{};
    mnemonic.action = KeyAction::down;
    mnemonic.physical_key = PhysicalKey::t;
    mnemonic.modifiers = Modifier::alt;
    static_cast<void>(window.dispatch_key(mnemonic));
    require(window.focused_control() == subject, "the lead's mnemonic focuses its subject");
    require((*fields).remove_pair(*lead) && read_operator_facts(*lead).pair == PairRole::none,
            "a dissolved pair's members carry no facts");
    static_cast<void>((*fields).remove_child((*subject).runtime_id()));
    require(read_operator_facts(*subject).pair == PairRole::none, "a removed member carries no facts");
}

// -- The form export's round trip ------------------------------------------------------

constexpr std::string_view round_trip_document =
    "<flex-panel xmlns=\"urn:gui-forms:form:1\" id=\"root\" lead-scope=\"yes\"\n"
    "    style=\"flex-direction: row; column-gap: 8px\">\n"
    "  <pair>\n"
    "    <label id=\"root.caption\" text=\"&amp;Name\"/>\n"
    "    <text-box id=\"root.name\"/>\n"
    "  </pair>\n"
    "  <run axis=\"row\" distribute=\"equispaced\">\n"
    "    <button id=\"root.ok\" text=\"OK\"/>\n"
    "    <button id=\"root.cancel\" text=\"Cancel\"/>\n"
    "  </run>\n"
    "  <group-box id=\"root.group\">\n"
    "    <grid-panel id=\"root.fields\" style=\"grid-template-columns: auto 1fr\">\n"
    "      <pair>\n"
    "        <label id=\"root.long\" text=\"A much longer caption\"/>\n"
    "        <text-box id=\"root.field\"/>\n"
    "      </pair>\n"
    "    </grid-panel>\n"
    "  </group-box>\n"
    "</flex-panel>\n";

// The root's style as the round-trip document's: an apply copies the
// properties a candidate sets and resets none.
constexpr std::string_view registered_document =
    "<flex-panel xmlns=\"urn:gui-forms:form:1\" id=\"root\"\n"
    "    style=\"flex-direction: row; column-gap: 8px\">\n"
    "  <button id=\"root.only\" text=\"Only\"/>\n"
    "</flex-panel>\n";

// What a tree's operators make of it, by stable ID: each control's
// arranged bounds, facts, labelled control and lead column (as the first
// stable ID sharing it), laid out at one size.
struct RelationSignature final {
    std::map<std::string, std::string> controls{};
};

void sign(const Control::Ptr& control, std::map<const LeadColumn*, std::string>& columns, RelationSignature& into) {
    const Rect bounds = (*control).arranged_bounds();
    const OperatorFacts facts = read_operator_facts(*control);
    std::string line = std::to_string(bounds.x) + " " + std::to_string(bounds.y) + " " +
                       std::to_string(bounds.width) + " " + std::to_string(bounds.height) + " pair " +
                       std::to_string(static_cast<int>(facts.pair)) + " run " + std::to_string(facts.run_position) +
                       "/" + std::to_string(facts.run_size);
    const Label* const caption = dynamic_cast<const Label*>(control.get());
    if (caption != nullptr && (*caption).labelled_control()) {
        line += " labels " + std::string((*(*caption).labelled_control()).stable_id().value());
    }
    const ContainerControl* const container = dynamic_cast<const ContainerControl*>(control.get());
    if (container != nullptr && (*container).lead_column()) {
        const LeadColumn* const column = (*container).lead_column().get();
        if (columns.find(column) == columns.end()) {
            columns[column] = std::string((*control).stable_id().value());
        }
        line += " column " + columns[column];
    }
    into.controls[std::string((*control).stable_id().value())] = line;
    for (const Control::Ptr& child : (*control).children()) {
        sign(child, columns, into);
    }
}

RelationSignature signature_of(const Control::Ptr& root) {
    RelationSignature signature{};
    std::map<const LeadColumn*, std::string> columns{};
    sign(root, columns, signature);
    return signature;
}

// Reads and loads `text`; null when either refuses.
Control::Ptr load_document(std::string_view text, const FormSchema& schema, const form_language::FormSources& sources,
                           form_language::LoadedForm& loaded, FormModel& model) {
    ThemeSource source{};
    source.file = "round-trip.form";
    source.text = text;
    FormSyntax syntax{};
    ThemeDiagnosticList diagnostics{};
    if (read_form_model(source, syntax, schema, model, diagnostics) != FormModelOutcome::model_built) {
        return Control::Ptr{};
    }
    if (form_language::load_form(source, schema, model, sources, loaded, diagnostics) !=
        form_language::FormLoadOutcome::loaded) {
        return Control::Ptr{};
    }
    return loaded.root;
}

// The operator records of a model, by stable ID.
std::string operator_records(const FormModel& model) {
    std::string records{};
    for (const form_language::FormPair& pair : model.pairs) {
        records += "pair " + model.objects[pair.container.value].stable_id + " " +
                   model.objects[pair.lead.value].stable_id + " " + model.objects[pair.subject.value].stable_id + "\n";
    }
    for (const form_language::FormRun& run : model.runs) {
        records += "run " + model.objects[run.container.value].stable_id + " " +
                   std::to_string(static_cast<int>(run.axis)) + " " + std::to_string(static_cast<int>(run.distribute));
        for (const form_language::FormRunMember& member : run.members) {
            records += " " + model.objects[member.first.value].stable_id + "-" +
                       model.objects[member.last.value].stable_id;
        }
        records += "\n";
    }
    for (const form_language::FormObject& object : model.objects) {
        if (object.lead_scope) {
            records += "lead-scope " + object.stable_id + "\n";
        }
    }
    return records;
}

void require_same(const RelationSignature& made, const RelationSignature& expected, const std::string& where) {
    require(made.controls.size() == expected.controls.size(), where + ": the same controls");
    for (const std::pair<const std::string, std::string>& entry : expected.controls) {
        const std::map<std::string, std::string>::const_iterator found = made.controls.find(entry.first);
        require(found != made.controls.end() && (*found).second == entry.second,
                where + ": " + entry.first + " is " + entry.second + ", not " +
                    (found == made.controls.end() ? std::string("missing") : (*found).second));
    }
}

void test_export_round_trip() {
    const FormSchema schema = operator_schema();
    const form_language::FormSources sources{};
    const Size size{900.0, 300.0};
    // A fresh load of the document: what every apply must make.
    form_language::LoadedForm fresh{};
    FormModel fresh_model{};
    const Control::Ptr reference = load_document(round_trip_document, schema, sources, fresh, fresh_model);
    require(reference != nullptr, "the round-trip document loads");
    if (reference == nullptr) {
        return;
    }
    Window reference_window(reference, size);
    reference_window.perform_layout();
    const RelationSignature expected = signature_of(reference);
    const std::string expected_records = operator_records(fresh_model);
    require(!fresh_model.pairs.empty() && !fresh_model.runs.empty() && expected_records.find("lead-scope root") !=
                                                                          std::string::npos,
            "the document has pairs, a run and a lead scope");
    // A window registered with another document takes this one by apply.
    form_language::LoadedForm original{};
    FormModel original_model{};
    const Control::Ptr root = load_document(registered_document, schema, sources, original, original_model);
    require(root != nullptr, "the registered document loads");
    if (root == nullptr) {
        return;
    }
    Window window(root, size);
    window.perform_layout();
    const RelationSignature before = signature_of(root);
    form_language::FormExportRegistry registry{};
    require(registry.add(root, "app.form", std::string(registered_document), sources), "the window is registered");
    for (int round = 0; round < 2; ++round) {
        const std::string where = "apply " + std::to_string(round + 1);
        ThemeDiagnosticList diagnostics{};
        require(registry.apply(*root, schema, "candidate.form", round_trip_document, std::string_view(), diagnostics) ==
                    form_language::FormExportOutcome::done,
                where + ": the document applies");
        window.perform_layout();
        require_same(signature_of(root), expected, where);
        // The export re-reads to the same records.
        std::string exported{};
        require(registry.export_document(*root, exported) == form_language::FormExportOutcome::done &&
                    exported == round_trip_document,
                where + ": the export is the applied document");
        Built reread{};
        reread.source.file = "exported.form";
        reread.source.text = exported;
        reread.outcome = read_form_model(reread.source, reread.syntax, schema, reread.model, reread.diagnostics);
        require(reread.outcome == FormModelOutcome::model_built && operator_records(reread.model) == expected_records,
                where + ": the export re-reads to the same pairs, runs and lead scopes");
    }
    // A revert leaves none of them behind.
    ThemeDiagnosticList reverted{};
    require(registry.revert(*root, schema, reverted) == form_language::FormExportOutcome::done, "the window reverts");
    window.perform_layout();
    require_same(signature_of(root), before, "revert");
    // A refused apply puts the relations back as they were.
    ThemeDiagnosticList applied{};
    require(registry.apply(*root, schema, "candidate.form", round_trip_document, std::string_view(), applied) ==
                form_language::FormExportOutcome::done,
            "the document applies again");
    window.perform_layout();
    const std::string renamed =
        std::string(round_trip_document).replace(std::string(round_trip_document).find("root.name"), 9U, "root.ok");
    ThemeDiagnosticList refused{};
    static_cast<void>(registry.apply(*root, schema, "bad.form", renamed, std::string_view(), refused));
    window.perform_layout();
    require_same(signature_of(root), expected, "a refused apply");
}

} // namespace

int main() {
    try {
        test_refusals();
        test_admitted();
        test_lead_columns();
        test_runs();
        test_lead_scope();
        test_facts_and_mnemonic();
        test_export_round_trip();
    } catch (const std::exception& failure) {
        std::cerr << "FAIL: " << failure.what() << '\n';
        return 1;
    }
    if (failures != 0) {
        std::cerr << failures << " form operator checks failed\n";
        return 1;
    }
    std::cout << "form operator tests passed\n";
    return 0;
}
