// The MCP launch probe (cp37): a GUI.Forms program under Application::run
// with one button, which tools/mcp_launch_check.py starts with --mcp-fcfs.
// The check says initialize and tools/list over the program's standard input
// and output and then ends it with a hard disconnect, so a build whose MCP
// has no transport (an STXlib package without stxlib::mcp) fails a test
// instead of shipping an MCP launch that only reports it has none.
//
// Its window's ready callback registers one program tool, probe_ready: the
// check requires it in the first tools/list, with the built-in set, however
// soon after launch the client asks (serving starts after the first
// window's ready callback; 1.0.3's start race, macos-arm64).
//
// A second tool, probe_reply, fills every part a reply can carry (text,
// structured content, an image, a failure with text): the check follows
// each part into the MCP result (round 3: structuredContent and a
// failure's text never reached it).
//
// A third, probe_register_late, registers probe_late when called: a tool
// bound after the session started, which the program's MCP skill must
// show in its tools.md at the settle that recorded it, with the other
// skills' digests unchanged (skills regenerate on change, never per call).
//
// A fourth, probe_retitle_command, retitles the probe's command
// probe-rename live (set_text "Retitled", as "Undo Draw" would): the
// skill's digests must not move. A fifth, probe_rename_command, changes its
// declaration ("Before" to "After", destructive), adding no command:
// commands.md must follow the declaration.
//
// The frame programs tests (frame_router_tests.cpp) run it as a frame's
// document: probe_stamp answers the monotonic clock when it ran (the order
// the documents ran their calls in), and the Ask... button opens an input
// box (a document's dialog, listed and answered through the frame).
//
//   gui_forms_mcp_launch_probe --mcp-fcfs

#include "gui_forms/application.hpp"
#include "gui_forms/automation/tools/model_tools.hpp"
#include "gui_forms/basic_controls.hpp"
#include "gui_forms/commands/command/command.hpp"
#include "gui_forms/control.hpp"
#include "gui_forms/controls/input_box.hpp"

#include <chrono>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

using namespace gui_forms;

namespace {

void probe_ready_tool(void*, const automation::ModelToolCall&, automation::ModelToolReply& reply) {
    static const char text[] = "ready";
    static_cast<void>(reply.text(text, sizeof(text) - 1U));
}

// probe_reply: {"form":"full"} gives text, structured content and an image;
// "structured" gives structured content alone; "failed" gives text, fails,
// then gives more text.
void probe_reply_tool(void*, const automation::ModelToolCall& call, automation::ModelToolReply& reply) {
    const std::string_view arguments(call.arguments_json, call.arguments_bytes);
    static const char object[] = "{\"probe\":\"structured\",\"count\":2}";
    if (arguments.find("\"failed\"") != std::string_view::npos) {
        static const char before[] = "probe text before";
        static const char after[] = "probe text after";
        static_cast<void>(reply.text(before, sizeof(before) - 1U));
        reply.fail(automation::ModelToolError::not_found, "probe failure", "probe hint");
        static_cast<void>(reply.text(after, sizeof(after) - 1U));
        return;
    }
    if (arguments.find("\"full\"") != std::string_view::npos) {
        static const char text[] = "probe text";
        static const unsigned char png[] = {0x89U, 0x50U, 0x4EU, 0x47U};
        static_cast<void>(reply.text(text, sizeof(text) - 1U));
        static_cast<void>(reply.image(png, sizeof(png), nullptr));
    }
    static_cast<void>(reply.structured(object, sizeof(object) - 1U));
}

// probe_stamp: the system's monotonic clock when the call ran, in
// nanoseconds (one clock for every process on the machine), so a frame's
// tests can see the order its documents ran their calls in.
void probe_stamp_tool(void*, const automation::ModelToolCall&, automation::ModelToolReply& reply) {
    const std::chrono::nanoseconds now =
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch());
    const std::string text = "stamp " + std::to_string(now.count());
    static_cast<void>(reply.text(text.data(), text.size()));
}

void probe_late_tool(void*, const automation::ModelToolCall&, automation::ModelToolReply& reply) {
    static const char text[] = "late";
    static_cast<void>(reply.text(text, sizeof(text) - 1U));
}

// probe_register_late: registers probe_late (once; a second call finds it).
void probe_register_late_tool(void*, const automation::ModelToolCall&, automation::ModelToolReply& reply) {
    automation::ModelToolSpec late{};
    late.name = "probe_late";
    late.description = "Registered after the session started, by probe_register_late.";
    const automation::ModelToolRegistration added = automation::register_model_tool(late, &probe_late_tool, nullptr);
    static const char text[] = "registered";
    static const char known[] = "already registered";
    if (added == automation::ModelToolRegistration::added) {
        static_cast<void>(reply.text(text, sizeof(text) - 1U));
    } else {
        static_cast<void>(reply.text(known, sizeof(known) - 1U));
    }
}

// The command probe_rename_command renames, made with the window.
std::shared_ptr<Command>& renamed_command() {
    static std::shared_ptr<Command> command{};
    return command;
}

void probe_retitle_command_tool(void*, const automation::ModelToolCall&, automation::ModelToolReply& reply) {
    (*renamed_command()).set_text("Retitled");
    static const char text[] = "retitled";
    static_cast<void>(reply.text(text, sizeof(text) - 1U));
}

void probe_rename_command_tool(void*, const automation::ModelToolCall&, automation::ModelToolReply& reply) {
    (*renamed_command()).set_declared_text("After");
    (*renamed_command()).set_declared_destructive(true);
    static const char text[] = "renamed";
    static_cast<void>(reply.text(text, sizeof(text) - 1U));
}

// The window's ready callback: the program's tool is registered here, after
// the automation joined the window and before serving starts.
struct RegisterOnReady final {
    void operator()(Window&, ApplicationWindowHandle) const {
        automation::ModelToolSpec spec{};
        spec.name = "probe_ready";
        spec.description = "Registered in the probe window's ready callback.";
        static_cast<void>(automation::register_model_tool(spec, &probe_ready_tool, nullptr));
        automation::ModelToolSpec parts{};
        parts.name = "probe_reply";
        parts.description = "Fills every part of a reply; form names which.";
        parts.input_schema = "{\"type\":\"object\",\"properties\":{\"form\":{\"type\":\"string\"}}}";
        parts.thread = automation::ModelToolThread::any;
        static_cast<void>(automation::register_model_tool(parts, &probe_reply_tool, nullptr));
        automation::ModelToolSpec stamp{};
        stamp.name = "probe_stamp";
        stamp.description = "Answers the monotonic clock when the call ran.";
        static_cast<void>(automation::register_model_tool(stamp, &probe_stamp_tool, nullptr));
        automation::ModelToolSpec register_late{};
        register_late.name = "probe_register_late";
        register_late.description = "Registers probe_late, a tool bound after the session started.";
        static_cast<void>(automation::register_model_tool(register_late, &probe_register_late_tool, nullptr));
        automation::ModelToolSpec retitle{};
        retitle.name = "probe_retitle_command";
        retitle.description = "Retitles the command probe-rename live (its declaration stays).";
        static_cast<void>(automation::register_model_tool(retitle, &probe_retitle_command_tool, nullptr));
        automation::ModelToolSpec rename{};
        rename.name = "probe_rename_command";
        rename.description = "Changes the declaration of probe-rename: its text, and destructive.";
        static_cast<void>(automation::register_model_tool(rename, &probe_rename_command_tool, nullptr));
    }
};

// The Ask button: opens an input box (a dialog a frame's tests list and
// answer through the frame).
class Asker final : public Component {
public:
    std::shared_ptr<Button> button{};
    void ask() {
        InputBoxRequest request{};
        request.prompt = "Name";
        static_cast<void>(show_input_box(button, request, StableId("probe.ask-box")));
    }
};

Asker& asker() {
    static Asker owner{};
    return owner;
}

} // namespace

int main() {
    ApplicationCreateResult created = Application::create(ApplicationConfig{});
    if (!created) return 1;
    Application& application = *created.application;
    renamed_command() = std::make_shared<Command>("probe-rename", "Before");
    ApplicationWindowOptions options{};
    options.title = "GUI.Forms MCP launch probe";
    options.initial_size = {320.0, 200.0};
    options.ready = RegisterOnReady{};
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("probe.root"));
    const std::shared_ptr<Button> button = make_control<Button>(StableId("probe.button"), "Probe");
    (*button).set_requested_bounds(Rect{20.0, 20.0, 120.0, 32.0});
    (*root).add_child(button);
    asker().button = make_control<Button>(StableId("probe.ask"), "Ask...");
    (*asker().button).set_requested_bounds(Rect{20.0, 60.0, 120.0, 32.0});
    (*root).add_child(asker().button);
    // clicked(), the button's activation: the frame's act presses it by its
    // semantic action, which raises no pointer click().
    on((*asker().button).clicked(), asker(), &Asker::ask);
    const ApplicationResult result =
        application.run(std::make_unique<Window>(root, Size{320.0, 200.0}), std::move(options));
    asker().button.reset();
    renamed_command().reset();
    const int code = result.accepted() ? 0 : 1;
    return code;
}
