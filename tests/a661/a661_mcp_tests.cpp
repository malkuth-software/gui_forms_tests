// GUI.Forms A661 through MCP: a definition file translated in the flow
// layout as a control tree, mounted in a headless window joined to the
// automation core, and addressed by layer and widget ID through the model
// tools gui_forms.a661 registers. Each check hunts a class:
//
// - every address of the table (each layer and each widget) resolves
//   through a661_address, by stable ID and by numbers, to its own entry
//   with its control attached; a layer lists exactly its widgets;
// - an address no display holds is not found, and an address that is not
//   one is refused as an argument;
// - a661_set_parameter applies as the user application would, raising
//   nothing, for a parameter of every kind (flag, number, text, entry);
// - a crew press through MCP's act is the widget's ARINC 661 event in
//   a661_events; inspect's a661 section names every address.

#include "gui_forms/a661.hpp"
#include "gui_forms/automation/tools/model_tools.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/forms/form_documents/form_documents.hpp"
#include "gui_forms/window.hpp"
#include "src/controls/automation/control/automation_control.hpp"
#include "src/controls/automation/core/automation_core.hpp"
#include "src/controls/automation/tools/automation_tools.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace a661 = gui_forms::a661;
namespace automation = gui_forms::automation;

int failures = 0;

void require(const bool condition, const std::string_view message) {
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}

[[nodiscard]] bool contains(const std::string& text, const std::string_view part) {
    const bool found = text.find(part) != std::string::npos;
    return found;
}

[[nodiscard]] std::string success_text(const automation::ToolReply& reply) {
    const automation::ToolSuccess* const success = reply.success_value();
    if (success == nullptr) {
        return std::string{};
    }
    return (*success).text;
}

[[nodiscard]] bool failed_with(const automation::ToolReply& reply, const automation::ToolError error) {
    const automation::ToolFailure* const failure = reply.failure_value();
    const bool matched = failure != nullptr && (*failure).error == error;
    return matched;
}

// A two-layer DF of application 5: a label, a push button and a check
// button in layer 1; a slider, a combo box and a text edit box in a basic
// container of layer 2.
constexpr std::string_view definition =
    "<a661_df name=\"MCP\" library_version=\"0\" supp_version=\"6\">\n"
    "<model><prop name=\"ApplicationId\" value=\"5\"/></model>\n"
    "<a661_layer name=\"one\"><model><prop name=\"LayerId\" value=\"1\"/><prop name=\"ContextNumber\" value=\"0\"/>"
    "<prop name=\"Width\" value=\"20000\"/><prop name=\"Height\" value=\"6000\"/></model>\n"
    "  <a661_widget name=\"title\" type=\"A661_LABEL\"><model><prop name=\"WidgetIdent\" value=\"10\"/>"
    "<prop name=\"PosX\" value=\"0\"/><prop name=\"PosY\" value=\"0\"/><prop name=\"SizeX\" value=\"3000\"/>"
    "<prop name=\"SizeY\" value=\"800\"/><prop name=\"LabelString\" value=\"TITLE\"/></model></a661_widget>\n"
    "  <a661_widget name=\"press\" type=\"A661_PUSH_BUTTON\"><model><prop name=\"WidgetIdent\" value=\"11\"/>"
    "<prop name=\"Enable\" value=\"A661_TRUE\"/><prop name=\"Visible\" value=\"A661_TRUE\"/>"
    "<prop name=\"PosX\" value=\"0\"/><prop name=\"PosY\" value=\"0\"/><prop name=\"SizeX\" value=\"3000\"/>"
    "<prop name=\"SizeY\" value=\"900\"/><prop name=\"LabelString\" value=\"ENGAGE\"/></model></a661_widget>\n"
    "  <a661_widget name=\"check\" type=\"A661_CHECK_BUTTON\"><model><prop name=\"WidgetIdent\" value=\"12\"/>"
    "<prop name=\"Enable\" value=\"A661_TRUE\"/><prop name=\"PosX\" value=\"0\"/><prop name=\"PosY\" value=\"0\"/>"
    "<prop name=\"SizeX\" value=\"3000\"/><prop name=\"SizeY\" value=\"900\"/>"
    "<prop name=\"CheckButtonState\" value=\"A661_UNSELECTED\"/><prop name=\"LabelString\" value=\"ARM\"/>"
    "</model></a661_widget>\n"
    "</a661_layer>\n"
    "<a661_layer name=\"two\"><model><prop name=\"LayerId\" value=\"2\"/><prop name=\"ContextNumber\" value=\"0\"/>"
    "<prop name=\"Width\" value=\"20000\"/><prop name=\"Height\" value=\"6000\"/></model>\n"
    "  <a661_widget name=\"row\" type=\"A661_BASIC_CONTAINER\"><model><prop name=\"WidgetIdent\" value=\"20\"/>"
    "<prop name=\"PosX\" value=\"0\"/><prop name=\"PosY\" value=\"0\"/></model>\n"
    "    <a661_widget name=\"slider\" type=\"A661_SLIDER\"><model><prop name=\"WidgetIdent\" value=\"21\"/>"
    "<prop name=\"PosX\" value=\"0\"/><prop name=\"PosY\" value=\"0\"/><prop name=\"SizeX\" value=\"6000\"/>"
    "<prop name=\"SizeY\" value=\"900\"/><prop name=\"MinValue\" value=\"0\"/><prop name=\"MaxValue\" value=\"100\"/>"
    "<prop name=\"Value\" value=\"40\"/></model></a661_widget>\n"
    "    <a661_widget name=\"combo\" type=\"A661_COMBO_BOX\"><model><prop name=\"WidgetIdent\" value=\"22\"/>"
    "<prop name=\"PosX\" value=\"0\"/><prop name=\"PosY\" value=\"0\"/><prop name=\"SizeX\" value=\"4000\"/>"
    "<prop name=\"SizeY\" value=\"900\"/><prop name=\"SelectedEntry\" value=\"1\"/>"
    "<arrayprop name=\"EntryList\"><entry value=\"ONE\"/><entry value=\"TWO\"/></arrayprop></model></a661_widget>\n"
    "    <a661_widget name=\"edit\" type=\"A661_EDIT_BOX_TEXT\"><model><prop name=\"WidgetIdent\" value=\"23\"/>"
    "<prop name=\"PosX\" value=\"0\"/><prop name=\"PosY\" value=\"0\"/><prop name=\"SizeX\" value=\"4000\"/>"
    "<prop name=\"SizeY\" value=\"900\"/><prop name=\"LabelString\" value=\"KJFK\"/></model></a661_widget>\n"
    "  </a661_widget>\n"
    "</a661_layer>\n"
    "</a661_df>\n";

// Answers nothing and shows nothing: the tools here only read and act on
// the program's own model, and no question is asked.
class QuietPresenter final : public automation::AutomationPresenter {
public:
    void window_attached(gui_forms::Window&) override {}
    void window_detached(gui_forms::Window&) noexcept override {}
    void client_changed(const automation::ClientIdentity&) override {}
    void activity(gui_forms::Window&, automation::AutomationActivity) override {}
    void calls_finished() noexcept override {}
    void pointer_moved(gui_forms::Window&, gui_forms::Point, bool) noexcept override {}
    void control_changed(automation::ControlState changed, const automation::ClientIdentity&) override {
        state = changed;
    }
    void ask_take(const automation::ClientIdentity&, std::chrono::milliseconds) override { ++takes; }
    void offer_take_back(const automation::ClientIdentity&) override {}
    void ask_consent(const automation::ClientIdentity&) override {}
    void user_step_needed(gui_forms::Window&, const gui_forms::SemanticNode&, std::string_view) override {}
    void disconnected() noexcept override {}
    [[nodiscard]] bool presenter_window(const gui_forms::SurfaceRoot&) const noexcept override { return false; }

    automation::ControlState state{automation::ControlState::user_control};
    std::size_t takes{};
};

// The headless window's clock and pump; a take question is allowed at the
// next run.
class Pump final : public automation::AutomationPump {
public:
    Pump(gui_forms::Window& window, automation::AutomationControl& control, QuietPresenter& presenter)
        : window_(window), control_(control), presenter_(presenter) {}

    [[nodiscard]] gui_forms::FrameTime now() const noexcept override { return now_; }

    void advance(const gui_forms::FrameTime until) override {
        if (until > now_) {
            now_ = until;
        }
        static_cast<void>(window_.poll_frame_schedule(now_));
        static_cast<void>(window_.drain_posted_work());
        window_.perform_layout();
        static_cast<void>(window_.take_damage());
        if (presenter_.takes > takes_answered_) {
            takes_answered_ = presenter_.takes;
            control_.answer_take(true);
        }
    }

private:
    gui_forms::Window& window_;
    automation::AutomationControl& control_;
    QuietPresenter& presenter_;
    gui_forms::FrameTime now_{gui_forms::FrameClock::now()};
    std::size_t takes_answered_{};
};

struct Received final {
    std::vector<a661::WidgetEvent> events{};
};

void receive(void* const context, const a661::WidgetEvent& event) {
    (*static_cast<Received*>(context)).events.push_back(event);
}

// The DF mounted in a window joined to a core. Members end in reverse:
// the display before the tree, the tree before the window.
struct Fixture final {
    std::shared_ptr<gui_forms::Panel> root{gui_forms::make_control<gui_forms::Panel>(gui_forms::StableId("mcp.root"))};
    std::optional<a661::TranslatedForm> form{};
    gui_forms::FormDocumentControls loaded{};
    std::unique_ptr<gui_forms::Window> window{};
    Received received{};
    std::unique_ptr<a661::Display> display{};
    QuietPresenter presenter{};
    automation::AutomationControl control{automation::ControlSettings{}, &presenter};
    automation::AutomationCore core{control};
    std::unique_ptr<Pump> pump{};

    Fixture() {
        const a661::DefinitionRead read = a661::read_definition_xml(definition);
        const a661::Definition* const model = read.definition();
        require(model != nullptr && (*model).refusals.empty(), "the DF reads without refusals");
        if (model == nullptr) {
            return;
        }
        a661::TranslationOptions options{};
        options.layout = a661::TranslationLayout::flow;
        options.root = a661::TranslationRoot::control;
        const a661::Translation translation = a661::translate_definition(*model, options);
        require(translation.form() != nullptr, "the DF translates");
        if (translation.form() == nullptr) {
            return;
        }
        form = *translation.form();
        const std::string& text = (*form).form_text;
        loaded = gui_forms::load_form_document_controls(gui_forms::FormDocumentSchema::registry(), "mcp.form", 8U,
                                                         text.data(), text.size());
        const gui_forms::Control::Ptr tree = loaded.root();
        require(tree != nullptr, "the control tree loads");
        if (tree == nullptr) {
            return;
        }
        (*root).add_child(tree);
        window = std::make_unique<gui_forms::Window>(root, gui_forms::Size{640.0, 480.0});
        (*window).perform_layout();
        display = std::make_unique<a661::Display>(*tree, (*form).table);
        (*display).set_event_sink(&receive, &received);
        require(core.attach_window(*window, "mcp.window"), "the window joins the automation");
        pump = std::make_unique<Pump>(*window, control, presenter);
    }

    [[nodiscard]] bool ready() const { return display != nullptr && pump != nullptr; }

    automation::ToolReply call(const std::string_view tool, std::string arguments) {
        automation::ToolReply reply = core.run(tool, std::move(arguments), *pump);
        return reply;
    }
};

[[nodiscard]] std::string json_quoted(const std::string_view text) {
    std::string out = "\"";
    out.append(text);
    out.push_back('"');
    return out;
}

void every_address_resolves(Fixture& fixture) {
    const a661::AddressTable& table = (*fixture.form).table;
    for (const a661::AddressEntry& entry : table.entries()) {
        const std::string& id = entry.stable_id;
        const std::string by_id = success_text(fixture.call("a661_address", "{\"address\":" + json_quoted(id) + "}"));
        require(contains(by_id, "\"stable_id\":" + json_quoted(id)), "a661_address resolves " + id + " by stable ID");
        require(contains(by_id, "\"attached\":true"), id + "'s control is attached");
        require(contains(by_id, "\"widget_type\":" + json_quoted(entry.widget_type)), id + " names its widget type");
        const std::string numbers = "{\"application\":" + std::to_string(entry.address.application) +
                                    ",\"layer\":" + std::to_string(entry.address.layer) + ",\"widget\":" +
                                    std::to_string(entry.address.widget) + "}";
        const std::string by_numbers = success_text(fixture.call("a661_address", numbers));
        require(by_numbers == by_id, "a661_address resolves " + id + " by numbers to the same entry");
        if (entry.address.widget != 0U) {
            continue;
        }
        // A layer lists exactly its widgets.
        for (const a661::AddressEntry& other : table.entries()) {
            const bool mine = other.address.layer == entry.address.layer && other.address.widget != 0U;
            const bool listed = contains(by_id, "{\"widget\":" + std::to_string(other.address.widget) +
                                                    ",\"stable_id\":" + json_quoted(other.stable_id));
            require(listed == mine, "layer " + id + (mine ? " lists " : " does not list ") + other.stable_id);
        }
    }
    require(failed_with(fixture.call("a661_address", "{\"address\":\"a661.ua5.layer1.w999\"}"),
                        automation::ToolError::not_found),
            "an address no display holds is not found");
    require(failed_with(fixture.call("a661_address", "{\"address\":\"a661.ua6.layer1.w10\"}"),
                        automation::ToolError::not_found),
            "another application's address is not found");
    require(failed_with(fixture.call("a661_address", "{\"address\":\"mcp.root\"}"),
                        automation::ToolError::invalid_arguments),
            "a stable ID that is not an ARINC 661 address is refused");
    require(failed_with(fixture.call("a661_address", "{}"), automation::ToolError::invalid_arguments),
            "no address is refused");
}

void parameters_apply_silently(Fixture& fixture) {
    struct Write final {
        std::string_view address;
        std::string_view parameter;
        std::string_view value;
        std::string_view property;
        std::string_view expected;
    };
    // A text, a flag, a number and an entry (counted from 1).
    const Write writes[] = {
        {"a661.ua5.layer1.w10", "LabelString", "\"WRITTEN\"", "text", "\"WRITTEN\""},
        {"a661.ua5.layer1.w12", "CheckButtonState", "true", "checked", "true"},
        {"a661.ua5.layer2.w21", "Value", "75", "value", "75"},
        {"a661.ua5.layer2.w22", "SelectedEntry", "2", "selected_index", "1"},
    };
    for (const Write& write : writes) {
        const std::size_t before = fixture.received.events.size();
        const std::string arguments = "{\"address\":" + json_quoted(write.address) + ",\"parameter\":" +
                                      json_quoted(write.parameter) + ",\"value\":" + std::string(write.value) + "}";
        const automation::ToolReply reply = fixture.call("a661_set_parameter", arguments);
        require(reply.success_value() != nullptr,
                "a661_set_parameter applies " + std::string(write.address) + " " + std::string(write.parameter));
        require(fixture.received.events.size() == before,
                "a661_set_parameter on " + std::string(write.address) + " raises no event");
        const std::string read =
            success_text(fixture.call("a661_address", "{\"address\":" + json_quoted(write.address) + "}"));
        require(contains(read, "\"property\":" + json_quoted(write.property) + ",\"value\":" + std::string(write.expected)),
                std::string(write.address) + " reads back " + std::string(write.expected));
    }
    require(failed_with(fixture.call("a661_set_parameter",
                                     "{\"address\":\"a661.ua5.layer1.w10\",\"parameter\":\"Frobnication\","
                                     "\"value\":true}"),
                        automation::ToolError::invalid_arguments),
            "an unknown parameter is refused");
    require(failed_with(fixture.call("a661_set_parameter",
                                     "{\"address\":\"a661.ua5.layer1.w999\",\"parameter\":\"Visible\",\"value\":true}"),
                        automation::ToolError::not_found),
            "a parameter of an unknown address is not found");
}

void crew_presses_are_events(Fixture& fixture) {
    const std::size_t before = fixture.received.events.size();
    const automation::ToolReply pressed =
        fixture.call("act", "{\"action\":\"press\",\"target\":\"a661.ua5.layer1.w11\"}");
    require(pressed.success_value() != nullptr, "act presses the push button by its stable ID");
    require(fixture.received.events.size() == before + 1U &&
                fixture.received.events.back().event == a661::EventId::selection,
            "the press is the push button's A661_EVT_SELECTION");
    const std::string events = success_text(fixture.call("a661_events", "{}"));
    require(contains(events, "\"stable_id\":\"a661.ua5.layer1.w11\"") && contains(events, "A661_EVT_SELECTION"),
            "a661_events lists the press");
    const std::string inspected = success_text(fixture.call("inspect", "{\"what\":[\"a661\"]}"));
    for (const a661::AddressEntry& entry : (*fixture.form).table.entries()) {
        require(contains(inspected, entry.stable_id), "inspect's a661 section names " + entry.stable_id);
    }
}

} // namespace

int main() {
    {
        Fixture fixture{};
        if (fixture.ready()) {
            every_address_resolves(fixture);
            parameters_apply_silently(fixture);
            crew_presses_are_events(fixture);
        }
    }
    if (failures != 0) {
        std::cerr << failures << " A661 MCP checks failed\n";
        return 1;
    }
    std::cout << "a661 mcp: addresses, parameters and events through MCP passed\n";
    return 0;
}
