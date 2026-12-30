// The automation core driven headless (notes:planning/studies/
// MCP_AUTOMATION_STUDY.md, G1): a bare Window, a pump that runs its
// dispatcher, frame schedule and damage on a test clock, and the core's
// tools called as a model would call them. Covers the reads (windows,
// snapshot), acts and their diffs, the protected field, the user step, the
// destructive question (one per launch), the dialog rule, batch, the
// public model-tool registry and the event-propagation trace; and MCP round
// 1: strict arguments, find, per-node actions, rows a list does not show,
// dialogs a model opened (closed as Cancel, never submitted), reset, and
// the appearance-review refusal; and MCP round 2 with the owner's control
// model (2026-11-24): the take question, its countdown, a refusal, the
// grace period, release_control, the take-back dialog a press offers, the
// AI-led launch, AI mode's veil and X cursor, popups without a sign,
// structured batch failures, expectations and waits that name nothing,
// typed pointer arguments, pending state, the program's note, tool names
// without '.', and modal windows read as dialogs; and MCP round 4: still
// stripes that ask for no frames, the band's strips never painted as the
// whole window, idle while the sign moves, program tools that return at
// once, activation that offers no take-back, one question per session,
// tooltips held under control, and a dropped connection that leaves the
// program the user's to close; and the MCP dialogs design (Part B of the
// IPC and MCP dialogs study): every stock dialog read as a form and
// answered through dialogs and dialog_answer, a host dialog under a model's
// call held as a virtual dialog the model answers, the file scope and
// overwrite refusing, and refused tool registrations named.

#include "gui_forms/automation/marks/automation_marks.hpp"
#include "gui_forms/automation/tools/model_tools.hpp"
#include "gui_forms/basic_controls.hpp"
#include "gui_forms/capture/offscreen_raster/offscreen_raster.hpp"
#include "gui_forms/commands/command/command.hpp"
#include "gui_forms/controls/card.hpp"
#include "gui_forms/controls/list_box.hpp"
#include "gui_forms/controls/modal_layer.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/window.hpp"
#include "src/controls/automation/control/automation_control.hpp"
#include "src/controls/automation/core/automation_core.hpp"
#include "src/controls/automation/presenter/stock_presenter.hpp"
#include "src/controls/automation/tools/automation_tools.hpp"
#include "src/core/surface_root/access/surface_automation_access.hpp"
#include "src/core/surface_root/access/surface_frame_access.hpp"
#include "src/core/surface_root/access/surface_request_access.hpp"
#include "src/core/host/session/session_directory.hpp"
#include "src/core/host/session/model_dialogs.hpp"
#include "gui_forms/components/about_dialog/about_dialog.hpp"
#include "gui_forms/components/thread_exception_dialog/thread_exception_dialog.hpp"
#include "gui_forms/controls/font_dialog.hpp"
#include "gui_forms/controls/input_box.hpp"
#include "gui_forms/controls/task_dialog.hpp"
#include "gui_forms/timer/timer/timer.hpp"
#if defined(GUI_FORMS_TEST_AUTOMATION_RUN)
#include "src/runtime/automation/automation_run.hpp"
#include "src/host/headless/application/headless_application.hpp"
#include "src/host/headless/services/headless_host_services.hpp"
#include "src/host/headless/session/headless_host.hpp"
#endif
#include "support/named_callbacks.hpp"
#include "support/test_paths.hpp"
#include "support/unique_temporary_directory.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <iostream>
#include <memory>
#include <string>
#include <span>
#include <string_view>
#include <utility>
#include <vector>
#include <stxlib/threads.hpp>

using namespace gui_forms;
using namespace gui_forms::automation;
namespace callbacks = gui_forms::test_support;

namespace {

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << "automation core test failed: " << message << '\n';
    std::exit(1);
}

bool contains(const std::string& text, std::string_view part) {
    const bool found = text.find(part) != std::string::npos;
    return found;
}

// A JSON string holding `text`: a Windows path carries backslashes, which a
// JSON string escapes.
std::string json_string(const std::string& text) {
    std::string quoted = "\"";
    for (const char character : text) {
        if (character == '\\' || character == '"') quoted.push_back('\\');
        quoted.push_back(character);
    }
    quoted.push_back('"');
    return quoted;
}

// The reply's text when it succeeded; empty otherwise.
std::string success_text(const ToolReply& reply) {
    const ToolSuccess* const success = reply.success_value();
    if (success == nullptr) return std::string{};
    return (*success).text;
}

// Whether the reply succeeded; takes a temporary reply, whose success_value()
// is deleted (it would point into the temporary).
bool succeeded(const ToolReply& reply) {
    const bool success = reply.success_value() != nullptr;
    return success;
}

bool failed_with(const ToolReply& reply, ToolError error) {
    const ToolFailure* const failure = reply.failure_value();
    const bool matched = failure != nullptr && (*failure).error == error;
    return matched;
}

// Records what the core showed the user; answers the destructive question
// with `allow` when the pump next runs.
class TestPresenter final : public AutomationPresenter {
public:
    bool allow{};
    // The take question: answered with take_allow when the pump next runs,
    // or left to its countdown when take_answers is false.
    bool take_allow{true};
    bool take_answers{true};
    std::size_t takes{};
    std::size_t take_back_offers{};
    ControlState state{ControlState::user_control};
    std::size_t questions{};
    std::size_t reads{};
    std::size_t acts{};
    std::size_t user_steps{};
    std::size_t finished{};
    std::size_t pointer_moves{};

    void window_attached(Window&) override {}
    void window_detached(Window&) noexcept override {}
    void client_changed(const ClientIdentity&) override {}
    void activity(Window&, AutomationActivity activity) override {
        if (activity == AutomationActivity::reading) {
            ++reads;
            return;
        }
        ++acts;
    }
    void calls_finished() noexcept override { ++finished; }
    void pointer_moved(Window&, Point, bool) noexcept override { ++pointer_moves; }
    void control_changed(ControlState changed, const ClientIdentity&) override { state = changed; }
    void ask_take(const ClientIdentity&, std::chrono::milliseconds) override { ++takes; }
    void offer_take_back(const ClientIdentity&) override { ++take_back_offers; }
    void ask_consent(const ClientIdentity&) override { ++questions; }
    void user_step_needed(Window&, const SemanticNode&, std::string_view) override { ++user_steps; }
    void disconnected() noexcept override {}
    [[nodiscard]] bool presenter_window(const SurfaceRoot&) const noexcept override { return false; }
};

// The headless window's clock and pump: time moves only when a call waits.
class WindowPump final : public AutomationPump {
public:
    WindowPump(Window& window, AutomationControl& control, TestPresenter& presenter)
        : window_(window), control_(control), presenter_(presenter) {}

    [[nodiscard]] FrameTime now() const noexcept override { return now_; }

    void advance(FrameTime until) override {
        if (until > now_) now_ = until;
        static_cast<void>(window_.poll_frame_schedule(now_));
        static_cast<void>(window_.drain_posted_work());
        window_.perform_layout();
        static_cast<void>(window_.take_damage());
        if (presenter_.questions > answered_) {
            answered_ = presenter_.questions;
            control_.answer_consent(presenter_.allow);
        }
        if (presenter_.take_answers && presenter_.takes > takes_answered_) {
            takes_answered_ = presenter_.takes;
            control_.answer_take(presenter_.take_allow);
        }
    }

private:
    Window& window_;
    AutomationControl& control_;
    TestPresenter& presenter_;
    FrameTime now_{FrameClock::now()};
    std::size_t answered_{};
    std::size_t takes_answered_{};
};

// The fixture: a button, a check box, a destructive button and a password
// field in one bare window, joined to a core.
struct Fixture final {
    std::shared_ptr<Panel> root{make_control<Panel>(StableId("auto.root"))};
    std::shared_ptr<Button> press{make_control<Button>(StableId("auto.press"), "Apply")};
    std::shared_ptr<CheckBox> check{make_control<CheckBox>(StableId("auto.check"), "Wrap lines")};
    std::shared_ptr<Button> erase{make_control<Button>(StableId("auto.erase"), "Delete all")};
    std::shared_ptr<TextBox> secret{make_control<TextBox>(StableId("auto.secret"), "hunter2")};
    std::unique_ptr<Window> window{};
    TestPresenter presenter{};
    AutomationControl control{ControlSettings{}, &presenter};
    AutomationCore core{control};
    std::uint64_t presses{};
    std::uint64_t erases{};
    SubscriptionToken pressed{};
    SubscriptionToken erased{};
    std::unique_ptr<WindowPump> pump{};

    explicit Fixture(bool allow) {
        presenter.allow = allow;
        (*press).set_requested_bounds(Rect{10.0, 10.0, 100.0, 28.0});
        (*check).set_requested_bounds(Rect{10.0, 50.0, 160.0, 24.0});
        (*erase).set_requested_bounds(Rect{10.0, 90.0, 100.0, 28.0});
        (*secret).set_requested_bounds(Rect{10.0, 130.0, 200.0, 28.0});
        (*secret).use_system_password_character = true;
        (*root).add_child(press);
        (*root).add_child(check);
        (*root).add_child(erase);
        (*root).add_child(secret);
        window = std::make_unique<Window>(root, Size{320.0, 200.0});
        (*window).perform_layout();
        pressed = (*press).clicked().subscribe(callbacks::IncrementCounter<std::uint64_t, ButtonBase&>(presses));
        erased = (*erase).clicked().subscribe(callbacks::IncrementCounter<std::uint64_t, ButtonBase&>(erases));
        require(core.attach_window(*window, "auto.window"), "the window joins the automation");
        pump = std::make_unique<WindowPump>(*window, control, presenter);
    }

    ToolReply call(std::string_view tool, std::string arguments) {
        ToolReply reply = core.run(tool, std::move(arguments), *pump);
        return reply;
    }
};

void reads_name_the_window_and_hide_the_password() {
    Fixture fixture(false);
    const std::string windows = success_text(fixture.call("windows", "{}"));
    require(contains(windows, "auto.window"), "windows names the joined window");
    const std::string outline = success_text(fixture.call("snapshot", "{}"));
    require(contains(outline, "auto.press") && contains(outline, "auto.check") && contains(outline, "auto.secret"),
            "the snapshot names every control by stable ID");
    require(!contains(outline, "hunter2"), "the snapshot never shows a password field's text");
    require(failed_with(fixture.call("text", "{\"target\":\"auto.secret\"}"), ToolError::protected_content),
            "text refuses a password field");
    require(fixture.presenter.reads != 0U, "a read glints");
    require(failed_with(fixture.call("no_such_tool", "{}"), ToolError::unknown_tool), "an unknown tool is refused");
    require(failed_with(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.nothing\"}"),
                        ToolError::not_found),
            "an unknown target is not found");
}

void acts_press_and_reply_with_the_diff() {
    Fixture fixture(false);
    const ToolReply pressed = fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}");
    require(pressed.success_value() != nullptr && fixture.presses == 1U, "act press clicks the button once");
    require(fixture.presenter.acts != 0U && fixture.presenter.finished != 0U,
            "an act lights the border and the border rests when the call ends");
    const std::string checked = success_text(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.check\"}"));
    require(contains(checked, "changed"), "pressing the check box replies with what changed");
}

void a_user_step_needs_the_user() {
    Fixture fixture(false);
    require(require_user_step("auto.press", "sign in"), "the user step is marked");
    require(failed_with(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}"), ToolError::needs_user),
            "a pending user step refuses the model");
    require(fixture.presenter.user_steps == 1U && fixture.presses == 0U, "the step is shown and nothing is pressed");
    complete_user_step("auto.press");
    require(succeeded(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}")) &&
                fixture.presses == 1U,
            "once the user did the step the model carries on");
}

void destructive_acts_ask_once_per_launch() {
    require(set_action_destructive("auto.erase", SemanticAction::press, true), "the erase button is destructive");
    {
        Fixture declined(false);
        const std::string arguments = "{\"action\":\"press\",\"target\":\"auto.erase\"}";
        require(failed_with(declined.call("act", arguments), ToolError::declined), "Don't Allow refuses the act");
        require(failed_with(declined.call("act", arguments), ToolError::declined), "the answer holds for the launch");
        require(declined.presenter.questions == 1U && declined.erases == 0U, "the question is asked once");
        require(succeeded(declined.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}")),
                "non-destructive acts still work");
    }
    {
        Fixture allowed(true);
        const std::string arguments = "{\"action\":\"press\",\"target\":\"auto.erase\"}";
        require(succeeded(allowed.call("act", arguments)) && allowed.erases == 1U,
                "Allow performs the act");
        require(succeeded(allowed.call("act", arguments)) && allowed.erases == 2U &&
                    allowed.presenter.questions == 1U,
                "the answer holds without asking again");
    }
    require(set_action_destructive("auto.erase", SemanticAction::press, false), "the mark is cleared");
}

void dialogs_refuse_the_model_until_instrumented() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("auto.modal.root"));
    const std::shared_ptr<Button> behind = make_control<Button>(StableId("auto.modal.behind"), "Behind");
    (*behind).set_requested_bounds(Rect{10.0, 10.0, 80.0, 28.0});
    (*root).add_child(behind);
    Window window(root, Size{500.0, 400.0});
    window.perform_layout();
    const std::shared_ptr<ModalLayer> layer = make_control<ModalLayer>(StableId("auto.modal"));
    const std::shared_ptr<Panel> content = make_control<Panel>(StableId("auto.modal.content"));
    (*content).set_requested_bounds(Rect{0.0, 0.0, 200.0, 120.0});
    const std::shared_ptr<Button> inside = make_control<Button>(StableId("auto.modal.inside"), "OK");
    (*inside).set_requested_bounds(Rect{60.0, 80.0, 80.0, 28.0});
    (*content).add_child(inside);
    require((*layer).show(behind, content), "the modal layer shows");
    window.perform_layout();

    TestPresenter presenter{};
    AutomationControl control(ControlSettings{}, &presenter);
    AutomationCore core(control);
    require(core.attach_window(window, "auto.modal.window"), "the window joins the automation");
    WindowPump pump(window, control, presenter);
    require(failed_with(core.run("act", "{\"action\":\"press\",\"target\":\"auto.modal.inside\"}", pump),
                        ToolError::dialog_open),
            "a dialog the program did not instrument refuses acts");
    require(succeeded(core.run("snapshot", "{}", pump)), "the dialog can still be read");
    set_model_drivable(window, true);
    require(succeeded(core.run("act", "{\"action\":\"press\",\"target\":\"auto.modal.inside\"}", pump)),
            "an instrumented dialog admits the model");
    set_model_drivable(window, false);
}

// Inside a native alert over the main window: the model's act there is
// refused, and the refusal names the dialog it saw.
class NativeAlertAct final {
public:
    NativeAlertAct(AutomationCore& core, AutomationPump& pump, std::string& seen)
        : core_(&core), pump_(&pump), seen_(&seen) {}

    HostDialogResult operator()(const HostDialogRequest& request, host::HeadlessHostServices&) const {
        const ToolReply reply = (*core_).run(
            "act", "{\"window\":\"auto.alert.window\",\"action\":\"press\",\"target\":\"auto.alert.button\"}",
            *pump_);
        const ToolFailure* const failure = reply.failure_value();
        if (failure != nullptr && (*failure).error == ToolError::dialog_open) *seen_ = (*failure).message;
        const HostDialogResult result{
            {}, request.request_id, HostMessageDialogResult{HostDialogOutcome::cancelled, HostDialogChoice::cancel}};
        return result;
    }

private:
    AutomationCore* core_;
    AutomationPump* pump_;
    std::string* seen_;
};

// A native alert blocks the main window while a tooltip's window stays
// free: the dialog is the native one, never the tooltip (Plan Paint's
// recovery alert was reported as [main/tool-tip.1], 2026-11-24).
void a_native_alert_is_named_native_not_the_tooltip() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("auto.alert.root"));
    const std::shared_ptr<Button> button = make_control<Button>(StableId("auto.alert.button"), "Behind");
    (*button).set_requested_bounds(Rect{10.0, 10.0, 80.0, 28.0});
    (*root).add_child(button);
    Window window(root, Size{400.0, 300.0});
    window.perform_layout();
    host::HeadlessHost window_host(window);
    const std::shared_ptr<Panel> tip_root = make_control<Panel>(StableId("tool-tip"));
    Window tip(tip_root, Size{120.0, 24.0});
    host::HeadlessHost tip_host(tip);

    TestPresenter presenter{};
    AutomationControl control(ControlSettings{}, &presenter);
    AutomationCore core(control);
    require(core.attach_window(window, "auto.alert.window"), "the main window joins");
    require(core.attach_window(tip, "auto.alert.window/tool-tip.1", true), "the tooltip's window joins as passive");
    require(core.passive_popup_window(tip) && !core.passive_popup_window(window), "only the tooltip is passive");
    WindowPump pump(window, control, presenter);
    std::string seen{};
    window_host.headless_services().set_dialog_handler(NativeAlertAct(core, pump, seen));
    HostMessageDialogRequest message{};
    message.title = "Recover unfinished artwork";
    message.message = "Recover Untitled?";
    message.buttons = HostMessageButtons::ok_cancel;
    message.icon = HostMessageIcon::information;
    message.default_choice = HostDialogChoice::ok;
    const HostDialogResult shown = window_host.services().show_dialog(
        HostDialogRequest{1, "auto.alert.window", std::move(message)});
    require(shown.status.accepted(), "the native alert ran");
    if (seen.find("native") == std::string::npos || seen.find("tool-tip") != std::string::npos) {
        std::cerr << "refusal: " << seen << '\n';
    }
    require(seen.find("native") != std::string::npos && seen.find("tool-tip") == std::string::npos,
            "the refusal names the native dialog, not the tooltip's window");
}

void batch_runs_its_steps_in_one_call() {
    Fixture fixture(false);
    const ToolReply reply = fixture.call(
        "batch", "{\"steps\":[{\"tool\":\"snapshot\"},{\"tool\":\"act\",\"action\":\"press\",\"target\":\"auto.press\"},"
                 "{\"tool\":\"wait\",\"until\":\"idle\"}]}");
    require(reply.success_value() != nullptr && fixture.presses == 1U, "the batch runs every step");
    const ToolReply stopped = fixture.call(
        "batch", "{\"steps\":[{\"tool\":\"act\",\"action\":\"press\",\"target\":\"auto.nothing\"},"
                 "{\"tool\":\"act\",\"action\":\"press\",\"target\":\"auto.press\"}]}");
    require(stopped.failure_value() != nullptr && fixture.presses == 1U, "the batch stops at the first failure");
}

void echo_tool(void*, const ModelToolCall& call, ModelToolReply& reply) {
    static_cast<void>(reply.text("echoed ", 7U));
    static_cast<void>(reply.text(call.arguments_json, call.arguments_bytes));
}

// Counts its calls; acts as a program's destructive tool would.
void wipe_tool(void* context, const ModelToolCall& call, ModelToolReply& reply) {
    ++*static_cast<std::uint64_t*>(context);
    if (call.window == nullptr) reply.fail(ModelToolError::internal, "a UI tool has its window", nullptr);
}

void note_section(void*, const ModelInspectRequest& request, ModelInspectText& text) {
    static_cast<void>(text.append("note:", 5U));
    if (request.window != nullptr) static_cast<void>(text.append(" window", 7U));
}

void the_public_registry_adds_tools() {
    Fixture fixture(false);
    const std::uint64_t before = fixture.core.tool_generation();
    ModelToolSpec spec{};
    spec.name = "test_echo";
    spec.title = "Echo";
    spec.description = "Replies echoed and its arguments.";
    spec.input_schema = "{\"type\":\"object\",\"properties\":{}}";
    require(register_model_tool(spec, &echo_tool, nullptr) == ModelToolRegistration::added, "a tool is added");
    require(register_model_tool(spec, &echo_tool, nullptr) == ModelToolRegistration::duplicate,
            "a name is added once");
    require(fixture.core.tool_generation() != before, "the tool list changes");
    std::vector<ToolSpec> specs{};
    fixture.core.fill_tool_specs(specs);
    bool listed = false;
    for (const ToolSpec& listed_spec : specs) {
        if (listed_spec.name == "test_echo") listed = true;
    }
    require(listed, "the added tool is listed");
    require(success_text(fixture.call("test_echo", "{}")) == "echoed {}", "the added tool answers");

    ModelToolSpec reserved{};
    reserved.name = "snapshot";
    reserved.description = "Shadows a built-in tool.";
    require(register_model_tool(reserved, &echo_tool, nullptr) == ModelToolRegistration::duplicate,
            "a built-in tool's name is refused");
    ModelToolSpec off_thread{};
    off_thread.name = "test_off_thread";
    off_thread.description = "Acts away from the UI thread.";
    off_thread.access = ModelToolAccess::acting;
    off_thread.thread = ModelToolThread::any;
    require(register_model_tool(off_thread, &echo_tool, nullptr) == ModelToolRegistration::invalid_spec,
            "an acting tool runs on the UI thread");

    std::uint64_t wipes = 0U;
    ModelToolSpec wipe{};
    wipe.name = "test_wipe";
    wipe.description = "Wipes the document.";
    wipe.access = ModelToolAccess::acting;
    wipe.destructive = true;
    require(register_model_tool(wipe, &wipe_tool, &wipes) == ModelToolRegistration::added, "a destructive tool");
    require(failed_with(fixture.call("test_wipe", "{}"), ToolError::declined) && wipes == 0U &&
                fixture.presenter.questions == 1U,
            "a program's destructive tool asks the launch's question, and Don't Allow refuses it");

    ModelInspectSectionRegistration note = register_model_inspect_section("test.note", "A note.", &note_section, nullptr);
    require(note.registration == ModelToolRegistration::added && note.section.registered(),
            "an inspect section is added, with its handle");
    const std::string noted = success_text(fixture.call("inspect", "{\"what\":[\"test.note\"]}"));
    require(contains(noted, "note: window"), "the section answers inspect");

    // Sections are removed by their handle only (state-machine audit G2):
    // the class hunted is a stale owner removing a later owner's section
    // of the same name.
    ModelInspectSection stale = std::move(note.section);
    require(!note.section.registered() && stale.registered(), "the handle moves");
    require(stale.withdraw() && !stale.withdraw(), "withdrawn once");
    ModelInspectSectionRegistration later =
        register_model_inspect_section("test.note", "A later note.", &note_section, nullptr);
    require(later.registration == ModelToolRegistration::added, "the name is free again");
    require(!stale.withdraw(), "a stale handle removes nothing");
    require(contains(success_text(fixture.call("inspect", "{\"what\":[\"test.note\"]}")), "note: window"),
            "the later section is still served");
    {
        const ModelInspectSection dropped = std::move(later.section);
    }
    require(register_model_inspect_section("test.note", "Again.", &note_section, nullptr).registration ==
                ModelToolRegistration::added,
            "a dropped handle withdrew its section (and this one goes with its temporary)");

    require(unregister_model_tool("test_echo") && unregister_model_tool("test_wipe"),
            "the tools are withdrawn");
    require(failed_with(fixture.call("test_echo", "{}"), ToolError::unknown_tool), "a withdrawn tool is unknown");
}

// Gives text, fails, then gives more text: a failure explained at length.
void explained_failure_tool(void*, const ModelToolCall&, ModelToolReply& reply) {
    static_cast<void>(reply.text("checked 3 files", 15U));
    reply.fail(ModelToolError::not_found, "no form in the third", "name a designer file");
    const bool after = reply.text("; the third is a resource file", 30U);
    static const unsigned char pixel[] = {0x89U};
    const bool refused = !reply.structured("{}", 2U) && !reply.image(pixel, sizeof(pixel), nullptr);
    if (!after || !refused) static_cast<void>(reply.text(" (fills misbehaved)", 19U));
}

// Every part a handler can put in its reply reaches the finished reply
// (round 3: structured content and a failure's text were dropped on the
// way out; tools/mcp_launch_check.py follows the same parts to MCP).
void every_reply_part_reaches_the_reply() {
    static const unsigned char png[] = {0x89U, 0x50U, 0x4EU, 0x47U};
    ModelToolReplyState state{};
    {
        ModelToolReply reply(state);
        require(reply.text("seen", 4U) && reply.structured("{\"count\":2}", 11U) &&
                    reply.image(png, sizeof(png), nullptr),
                "a reply takes text, structured content and an image");
        require(!reply.structured("[1]", 3U), "structured content is one object");
        require(!reply.cancelled(), "a call no registry tracks is never cancelled");
    }
    const ToolReply finished = finished_reply(state);
    const ToolSuccess* const success = finished.success_value();
    require(success != nullptr && (*success).text == "seen" && (*success).structured_json == "{\"count\":2}" &&
                (*success).images.size() == 1U,
            "the finished reply keeps the text, the structured content and the image");

    Fixture fixture(false);
    ModelToolSpec spec{};
    spec.name = "test_explained";
    spec.description = "Fails with an explanation.";
    require(register_model_tool(spec, &explained_failure_tool, nullptr) == ModelToolRegistration::added,
            "a tool is added");
    const ToolReply failed = fixture.call("test_explained", "{}");
    const ToolFailure* const failure = failed.failure_value();
    require(failure != nullptr && (*failure).error == ToolError::not_found &&
                (*failure).text == "checked 3 files; the third is a resource file",
            "a failed reply keeps the text given before and after fail, and refuses the rest");
    require(unregister_model_tool("test_explained"), "the tool is withdrawn");
}

// A long tool's handler, run on its own thread: says it started, then runs
// until its tool is withdrawn, as a converter checking between files does.
struct LongCall final {
    stxlib::Mutex mutex{};
    stxlib::ConditionVariable changed{};
    // Under mutex.
    bool started{false};
    bool returned{false};
    std::uint32_t calls{0U};
    // The thread's part.
    ToolEntry entry{};
    ToolReply reply{};
};

bool long_call_started(const void* context) noexcept {
    return (*static_cast<const LongCall*>(context)).started;
}

void long_tool(void* context, const ModelToolCall&, ModelToolReply& reply) {
    LongCall& running = *static_cast<LongCall*>(context);
    {
        const stxlib::ScopedLock lock(running.mutex);
        running.started = true;
        ++running.calls;
        running.changed.notify_all();
    }
    while (!reply.cancelled()) stxlib::sleep_for(stxlib::Duration::milliseconds(1));
    static_cast<void>(reply.text("stopped", 7U));
    const stxlib::ScopedLock lock(running.mutex);
    running.returned = true;
}

void long_call_thread(const stxlib::StopSignal&, void* context) noexcept {
    LongCall& running = *static_cast<LongCall*>(context);
    const ModelToolCall call{};
    running.reply = call_tool_handler(running.entry, call);
}

// A handler that withdraws its own tool: not waited for (it is the
// withdrawing thread's own call), and cancelled from then on.
void self_withdrawing_tool(void* context, const ModelToolCall&, ModelToolReply& reply) {
    ToolRegistry& registry = *static_cast<ToolRegistry*>(context);
    const bool removed = registry.remove("test_self_withdrawing");
    if (removed && reply.cancelled()) static_cast<void>(reply.text("withdrawn", 9U));
}

// Withdrawing a tool cancels its running calls and returns only after those
// on other threads ended (the wait rule: cancel, then join); a call of an
// entry copied before the withdrawal does not run; a handler may withdraw
// its own tool.
void withdrawal_cancels_then_waits_for_running_calls() {
    ToolRegistry registry{};
    LongCall running{};
    ToolSpec spec{};
    spec.name = "test_long";
    spec.description = "Runs until withdrawn.";
    spec.thread = ToolThread::any;
    require(registry.add(spec, &long_tool, &running) == ToolRegistration::added, "the long tool is added");
    require(registry.find("test_long", running.entry), "the entry is copied");
    const ToolEntry copied = running.entry;
    stxlib::OperationResult<stxlib::Thread> started = stxlib::Thread::start(&long_call_thread, &running);
    require(started.succeeded(), "the calling thread starts");
    stxlib::Thread thread = std::move(*started.value());
    {
        stxlib::ScopedLock lock(running.mutex);
        // stxc-wait: peer the call's thread says it started; a hang is the watchdog's and ctest's
        running.changed.wait(lock, &long_call_started, &running);
    }
    require(registry.remove("test_long"), "the running tool is withdrawn");
    {
        const stxlib::ScopedLock lock(running.mutex);
        require(running.returned, "the withdrawal returned after the running call ended");
    }
    // stxc-wait: join the call's thread returned its handler before the withdrawal returned
    static_cast<void>(thread.join());
    require(success_text(running.reply) == "stopped", "the call saw the cancellation and replied");

    const ModelToolCall late{};
    require(failed_with(call_tool_handler(copied, late), ToolError::unknown_tool) && running.calls == 1U,
            "a call of an entry copied before the withdrawal does not run");

    ToolSpec own{};
    own.name = "test_self_withdrawing";
    own.description = "Withdraws itself.";
    own.thread = ToolThread::any;
    require(registry.add(own, &self_withdrawing_tool, &registry) == ToolRegistration::added, "the tool is added");
    ToolEntry self{};
    require(registry.find("test_self_withdrawing", self), "its entry is copied");
    const ModelToolCall call{};
    require(success_text(call_tool_handler(self, call)) == "withdrawn",
            "a handler withdraws its own tool without waiting for itself, and is cancelled");
}

void a_program_tool_meets_the_dialog_rule() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("auto.tool.root"));
    const std::shared_ptr<Button> behind = make_control<Button>(StableId("auto.tool.behind"), "Behind");
    (*behind).set_requested_bounds(Rect{10.0, 10.0, 80.0, 28.0});
    (*root).add_child(behind);
    Window window(root, Size{500.0, 400.0});
    window.perform_layout();
    const std::shared_ptr<ModalLayer> layer = make_control<ModalLayer>(StableId("auto.tool.modal"));
    const std::shared_ptr<Panel> content = make_control<Panel>(StableId("auto.tool.content"));
    (*content).set_requested_bounds(Rect{0.0, 0.0, 200.0, 120.0});
    require((*layer).show(behind, content), "the modal layer shows");
    window.perform_layout();
    TestPresenter presenter{};
    presenter.allow = true;
    AutomationControl control(ControlSettings{}, &presenter);
    AutomationCore core(control);
    require(core.attach_window(window, "auto.tool.window"), "the window joins the automation");
    WindowPump pump(window, control, presenter);
    std::uint64_t wipes = 0U;
    ModelToolSpec wipe{};
    wipe.name = "test_dialog_wipe";
    wipe.description = "Acts on the window.";
    wipe.access = ModelToolAccess::acting;
    require(register_model_tool(wipe, &wipe_tool, &wipes) == ModelToolRegistration::added, "an acting tool");
    require(failed_with(core.run("test_dialog_wipe", "{}", pump), ToolError::dialog_open) && wipes == 0U,
            "a program's acting tool is refused while an uninstrumented dialog is open");
    require(unregister_model_tool("test_dialog_wipe"), "the tool is withdrawn");
}

void inspect_traces_the_routed_events() {
    Fixture fixture(false);
    const ToolReply clicked = fixture.call("pointer", "{\"action\":\"click\",\"target\":\"auto.press\"}");
    require(clicked.success_value() != nullptr && fixture.presses == 1U, "a pointer click clicks the button");
    require(fixture.presenter.pointer_moves != 0U, "the presenter hears where the pointer is (the tag line on hover)");
    const std::string trace =
        success_text(fixture.call("inspect", "{\"target\":\"auto.press\",\"what\":[\"events\"]}"));
    require(contains(trace, "pointer") && contains(trace, "auto.press"),
            "the events section shows the click routed to the button");
}

void the_stock_presenter_shows_the_tag_line_on_hover() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("auto.tag.root"));
    Window window(root, Size{300.0, 200.0});
    window.perform_layout();
    StockPresenter presenter{};
    presenter.window_attached(window);
    require(window.band_snapshot().declared, "the presenter declares the band the glint runs on");
    ClientIdentity client{};
    client.client_name = "Claude Code";
    client.model_name = "Claude Opus 5.5";
    presenter.client_changed(client);
    // Entering the top border, moving along it, leaving it and entering
    // again: each entry asks for the tag line, the moves along it do not.
    presenter.pointer_moved(window, Point{40.0, 1.0}, false);
    presenter.pointer_moved(window, Point{80.0, 1.0}, false);
    presenter.pointer_moved(window, Point{80.0, 100.0}, false);
    presenter.pointer_moved(window, Point{80.0, 1.0}, false);
    presenter.pointer_moved(window, Point{80.0, 1.0}, true);
    presenter.disconnected();
    presenter.window_detached(window);
    require(client_label(client) == "Claude Opus 5.5 via Claude Code", "the tag line names the model and client");
}

// A call's failure detail, empty when it succeeded.
std::string failure_text(const ToolReply& reply) {
    const ToolFailure* const failure = reply.failure_value();
    if (failure == nullptr) return std::string{};
    return (*failure).message + " / " + (*failure).hint;
}

// Every tool schema stays inside the MCP server's JSON Schema subset
// (stxlib/mcp.hpp): a keyword outside it leaves the tool unbound, unseen by
// the model (MCP round 1: batch's first published schema used anyOf).
void tool_schemas_stay_in_the_served_subset() {
    Fixture fixture(false);
    std::vector<ToolSpec> specs{};
    fixture.core.fill_tool_specs(specs);
    const std::string_view refused[] = {"\"anyOf\"", "\"oneOf\"", "\"allOf\"", "\"$ref\"", "\"not\"",
                                        "\"pattern\"", "\"if\"", "\"prefixItems\"", "\"uniqueItems\""};
    bool batch = false;
    bool find = false;
    bool reset = false;
    for (const ToolSpec& spec : specs) {
        for (const std::string_view keyword : refused) {
            if (contains(spec.input_schema, keyword)) {
                std::cerr << spec.name << " uses " << keyword << '\n';
                require(false, "a tool schema uses a keyword the MCP server refuses");
            }
        }
        batch = batch || spec.name == "batch";
        find = find || spec.name == "find";
        reset = reset || spec.name == "reset";
    }
    require(batch && find && reset, "batch, find and reset are served");
}

void arguments_are_strict_and_find_finds() {
    Fixture fixture(false);
    const ToolReply unknown = fixture.call("snapshot", "{\"limt\":5}");
    require(failed_with(unknown, ToolError::invalid_arguments), "an unknown argument is refused");
    require(contains(failure_text(unknown), "takes no limt"), "the refusal names the unknown argument");
    require(failed_with(fixture.call("batch", "{\"steps\":[{\"expect\":\"node\",\"target\":\"auto.press\","
                                              "\"colour\":\"red\"}]}"),
                        ToolError::invalid_arguments),
            "an expect step with an unknown member is refused");

    const std::string found = success_text(fixture.call("find", "{\"role\":\"button\",\"name\":\"apply\"}"));
    require(contains(found, "auto.press") && !contains(found, "auto.erase"),
            "find matches the role and a part of the name, in any case");
    require(failed_with(fixture.call("find", "{\"role\":\"spaceship\"}"), ToolError::invalid_arguments),
            "find refuses a role that does not exist");
    require(failed_with(fixture.call("find", "{}"), ToolError::invalid_arguments), "find names something");
    require(contains(success_text(fixture.call("find", "{\"name\":\"no such name\"}")), "no node matches"),
            "find says when nothing matches");

    const std::string outline = success_text(fixture.call("snapshot", "{}"));
    require(contains(outline, "actions="), "the snapshot lists each node's actions");
    require(contains(success_text(fixture.call("text", "{\"target\":\"auto.press\"}")), "Apply"),
            "text reads a button's whole name");
    require(succeeded(fixture.call("act", "{\"action\":\"scroll_into_view\",\"target\":\"auto.press\"}")),
            "scroll_into_view brings a control into view");
    require(succeeded(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.check\",\"terse\":true}")),
            "a terse act runs");
}

void rows_a_list_does_not_show_are_reached_by_id() {
    const std::shared_ptr<ListBox> list = make_control<ListBox>(StableId("auto.rows"));
    std::vector<std::string> names{};
    for (int index = 0; index < 40; ++index) names.push_back("Row " + std::to_string(index));
    (*list).items = names;
    (*list).set_requested_bounds(Rect{0.0, 0.0, 180.0, 86.0});
    Window window(list, Size{180.0, 86.0});
    window.perform_layout();
    TestPresenter presenter{};
    AutomationControl control(ControlSettings{}, &presenter);
    AutomationCore core(control);
    require(core.attach_window(window, "auto.rows.window"), "the window joins the automation");
    WindowPump pump(window, control, presenter);
    const std::string outline = success_text(core.run("snapshot", "{}", pump));
    require(contains(outline, "more rows not shown"), "the snapshot says the list holds rows it does not show");
    const ToolReply pressed = core.run("act", "{\"action\":\"select\",\"target\":\"auto.rows.item.31\"}", pump);
    require(succeeded(pressed), "a row the list does not show is acted on by its ID");
    require((*list).selected_index() == stxlib::Optional<std::size_t>::of(31U), "the row is selected");
    require(failed_with(core.run("act", "{\"action\":\"select\",\"target\":\"auto.rows.item.99\"}", pump),
                        ToolError::unsupported_action) ||
                failed_with(core.run("act", "{\"action\":\"select\",\"target\":\"auto.rows.item.99\"}", pump),
                            ToolError::not_found),
            "a row the list does not have is refused");
}

// Opens the modal layer over its owner, as a dialog command would.
class ShowLayer final {
public:
    ShowLayer(ModalLayer& layer, Control::Ptr owner, Control::Ptr content) noexcept
        : layer_(layer), owner_(std::move(owner)), content_(std::move(content)) {}

    void operator()(ButtonBase&) const { static_cast<void>(layer_.show(owner_, content_)); }

private:
    ModalLayer& layer_;
    Control::Ptr owner_;
    Control::Ptr content_;
};

// The dialog ID a reply names after "a dialog opened: [".
std::string opened_dialog(const std::string& text) {
    const std::string_view lead = "a dialog opened: [";
    const std::size_t start = text.find(lead);
    if (start == std::string::npos) return std::string{};
    const std::size_t first = start + lead.size();
    const std::size_t end = text.find(']', first);
    if (end == std::string::npos) return std::string{};
    return text.substr(first, end - first);
}

// M1 (b): a dialog the model's act opened is the model's: it may press its
// buttons, answer it, close it as Cancel, and reset closes it.
void a_model_answers_the_dialog_it_opened() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("auto.opener.root"));
    const std::shared_ptr<Button> opener = make_control<Button>(StableId("auto.opener"), "Settings...");
    (*opener).set_requested_bounds(Rect{10.0, 10.0, 100.0, 28.0});
    (*root).add_child(opener);
    Window window(root, Size{500.0, 400.0});
    window.perform_layout();
    const std::shared_ptr<ModalLayer> layer = make_control<ModalLayer>(StableId("auto.opener.modal"));
    const std::shared_ptr<Panel> content = make_control<Panel>(StableId("auto.opener.content"));
    (*content).set_requested_bounds(Rect{0.0, 0.0, 200.0, 120.0});
    const std::shared_ptr<Button> submit = make_control<Button>(StableId("auto.opener.ok"), "OK");
    (*submit).set_requested_bounds(Rect{60.0, 80.0, 80.0, 28.0});
    (*content).add_child(submit);
    std::uint64_t submits = 0U;
    SubscriptionToken submitted =
        (*submit).clicked().subscribe(callbacks::IncrementCounter<std::uint64_t, ButtonBase&>(submits));
    SubscriptionToken opened = (*opener).clicked().subscribe(ShowLayer(*layer, opener, content));
    require(set_opens_dialog("auto.opener", true, nullptr), "the opener is marked");
    require(opens_dialog("auto.opener"), "the mark reads back");

    TestPresenter presenter{};
    AutomationControl control(ControlSettings{}, &presenter);
    AutomationCore core(control);
    require(core.attach_window(window, "auto.opener.window"), "the window joins the automation");
    WindowPump pump(window, control, presenter);
    const std::string outline = success_text(core.run("snapshot", "{}", pump));
    require(contains(outline, "press=opens_dialog") && !contains(outline, "needs_user") &&
                !contains(outline, "instead="),
            "the snapshot marks the opener, and names no program tool for its dialog");

    const std::string first = success_text(core.run("act", "{\"action\":\"press\",\"target\":\"auto.opener\"}", pump));
    const std::string dialog = opened_dialog(first);
    require(!dialog.empty() && contains(first, "dialog_answer"), "the reply says the dialog is the model's to answer");
    require(succeeded(core.run("act", "{\"action\":\"press\",\"target\":\"auto.opener.ok\"}", pump)) &&
                submits == 1U,
            "the model presses a button of the dialog it opened");
    const std::string close = "{\"action\":\"close\",\"target\":\"" + dialog + "\"}";
    const ToolReply closed = core.run("act", close, pump);
    if (!succeeded(closed)) std::cerr << "close [" << dialog << "]: " << failure_text(closed) << '\n';
    require(succeeded(closed), "the model closes the dialog it opened");
    require(!(*layer).is_shown(), "the dialog closed as Cancel");

    require(succeeded(core.run("act", "{\"action\":\"press\",\"target\":\"auto.opener\"}", pump)) &&
                (*layer).is_shown(),
            "the dialog opens again");
    const std::string reset = success_text(core.run("reset", "{}", pump));
    require(contains(reset, "closed the dialog") && !(*layer).is_shown(), "reset closes the model's dialog");
    require(contains(success_text(core.run("reset", "{}", pump)), "nothing needed resetting"),
            "a second reset finds nothing to do");
    // The class: a step that runs handlers inline asks whether its own call
    // still runs, and a step a batch runs is alive while its batch is. Reset
    // as a batch step must do what the top-level reset above did (the
    // control), not answer "cancelled".
    require(succeeded(core.run("act", "{\"action\":\"press\",\"target\":\"auto.opener\"}", pump)) &&
                (*layer).is_shown(),
            "the dialog opens a third time");
    const ToolReply batched = core.run("batch", "{\"steps\":[{\"tool\":\"reset\"}]}", pump);
    if (!succeeded(batched)) std::cerr << "batched reset: " << failure_text(batched) << '\n';
    require(succeeded(batched) && !(*layer).is_shown(), "reset as a batch step closes the model's dialog");
    require(set_opens_dialog("auto.opener", false, nullptr), "the mark is cleared");
}

void the_sign_shows_ai_mode_and_review_mode_shows_none() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("auto.wash.root"));
    const std::shared_ptr<Button> button = make_control<Button>(StableId("auto.wash.button"), "Apply");
    (*button).set_requested_bounds(Rect{10.0, 10.0, 100.0, 28.0});
    (*root).add_child(button);
    Window window(root, Size{300.0, 200.0});
    window.perform_layout();
    require(window.content_wash() == 1.0, "no wash without a model");
    bool refused = false;
    try {
        window.set_content_wash(std::nan(""));
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "a wash that is not a number is refused");
    window.set_content_wash(4.0);
    require(window.content_wash() == 1.0, "the wash is clamped to 0..1");

    ClientIdentity client{};
    client.client_name = "Claude Code";
    client.model_name = "Claude Opus 5.5";
    {
        StockPresenter presenter{};
        presenter.window_attached(window);
        presenter.client_changed(client);
        require(window.content_wash() == 1.0 && !window.model_veil(),
                "a connected model that does not hold control neither washes nor stripes the window");
        require(window.title_note() != nullptr && contains(window.title_note(), "is connected"),
                "a connected model is named in the title");
        presenter.control_changed(ControlState::model_control, client);
        require(window.model_veil() && window.content_wash() == 1.0,
                "AI mode stripes the control surfaces and draws no greyscale wash");
        require(contains(window.title_note(), "is in control"), "AI mode says the model is in control");
        CursorImagesPtr images{};
        CursorKind fallback = CursorKind::arrow;
        require(window.model_cursor(images, fallback) && images && fallback == CursorKind::forbidden,
                "AI mode shows the X cursor, with a host fallback");
        presenter.control_changed(ControlState::user_control, client);
        require(!window.model_veil() && !window.model_cursor(images, fallback),
                "control back with the user ends AI mode");
        presenter.control_changed(ControlState::model_control, client);
        presenter.disconnected();
        require(!window.model_veil() && (window.title_note() == nullptr || window.title_note()[0] == '\0'),
                "every sign ends on disconnect");
        presenter.window_detached(window);
        window.undeclare_band();
    }
    {
        StockPresenter presenter{};
        presenter.set_unsigned(true);
        presenter.window_attached(window);
        presenter.client_changed(client);
        presenter.control_changed(ControlState::model_control, client);
        require(!window.band_snapshot().declared && !window.model_veil(),
                "appearance review shows no band and no veil");
        presenter.disconnected();
        presenter.window_detached(window);
    }
#if defined(GUI_FORMS_TEST_AUTOMATION_RUN)
    AutomationLaunch launch{};
    launch.fcfs = true;
    require(automation_launch_refusal(launch, false) == nullptr, "a plain --mcp-fcfs launch is not refused");
    launch.appearance_review = true;
    require(automation_launch_refusal(launch, false) != nullptr, "a release build refuses appearance review");
    require(automation_launch_refusal(launch, true) == nullptr, "a test build takes appearance review");
#endif
}


// The owner's control model (2026-11-24): a default launch's first act asks
// the user, waits on the answer, and once allowed the model holds control.
void a_first_act_asks_to_take_control() {
    Fixture fixture(false);
    require(success_text(fixture.call("snapshot", "{}")).size() != 0U && fixture.presenter.takes == 0U,
            "a read needs no control and asks nothing");
    const std::string first = success_text(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}"));
    require(fixture.presenter.takes == 1U && fixture.presses == 1U, "the first act asks once and then runs");
    require(fixture.control.state() == ControlState::model_control &&
                fixture.presenter.state == ControlState::model_control,
            "the model holds control and the presenter shows AI mode");
    require(contains(first, "You now hold control") && contains(first, "auto.check"),
            "the first allowed act's reply carries the window's snapshot");
    const std::string second = success_text(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}"));
    require(fixture.presenter.takes == 1U && fixture.presses == 2U && !contains(second, "You now hold control"),
            "later acts run at once without asking");
    require(contains(success_text(fixture.call("windows", "{}")), "control: you hold it"),
            "windows says the model holds control");
}

void the_take_countdown_allows_when_it_ends() {
    Fixture fixture(false);
    fixture.presenter.take_answers = false;
    require(succeeded(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}")) &&
                fixture.presses == 1U && fixture.presenter.takes == 1U,
            "an unanswered take question allows when its countdown ends");
    require(fixture.control.state() == ControlState::model_control, "the countdown's end gives the model control");
}

void a_refused_take_blocks_the_act() {
    Fixture fixture(false);
    fixture.presenter.take_allow = false;
    const ToolReply refused = fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}");
    require(failed_with(refused, ToolError::declined) && contains(failure_text(refused), "declined to let you take"),
            "a refused take refuses the act and says the user declined");
    require(fixture.presses == 0U && fixture.control.state() == ControlState::user_control,
            "nothing ran and the user keeps control");
    require(failed_with(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}"), ToolError::declined) &&
                fixture.presenter.takes == 2U,
            "the next act asks the user again");
}

void control_returns_after_the_grace_period() {
    Fixture fixture(false);
    require(succeeded(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}")),
            "the model takes control");
    fixture.control.tick((*fixture.pump).now() + std::chrono::seconds(29));
    require(fixture.control.state() == ControlState::model_control, "29 s without a call keeps control");
    fixture.control.tick((*fixture.pump).now() + std::chrono::seconds(31));
    require(fixture.control.state() == ControlState::user_control &&
                fixture.presenter.state == ControlState::user_control,
            "30 s without a call returns control and ends AI mode");
    require(contains(success_text(fixture.call("windows", "{}")), "note: control returned to the user after 30 s"),
            "the model's next reply says control returned");
    // The user allowed this session once (round 4: one question per
    // session), so the next act takes control again without asking.
    require(succeeded(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}")) &&
                fixture.presenter.takes == 1U && fixture.control.state() == ControlState::model_control,
            "the next act takes control again without a second question");
}

void release_control_gives_control_back() {
    Fixture fixture(false);
    require(contains(success_text(fixture.call("release_control", "{}")), "did not hold control"),
            "releasing without control says so");
    require(succeeded(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}")),
            "the model takes control");
    require(contains(success_text(fixture.call("release_control", "{}")), "control returned to the user"),
            "release_control gives control back");
    require(fixture.control.state() == ControlState::user_control &&
                fixture.presenter.state == ControlState::user_control,
            "AI mode ends on release");
}

// A user's press while the model holds control goes to the take-back
// dialog, never to the program; taking back interrupts the model.
void a_press_offers_take_back_and_taking_back_interrupts() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("auto.back.root"));
    const std::shared_ptr<Button> button = make_control<Button>(StableId("auto.back.button"), "Apply");
    (*button).set_requested_bounds(Rect{10.0, 10.0, 100.0, 28.0});
    (*root).add_child(button);
    Window window(root, Size{300.0, 200.0});
    window.perform_layout();
    host::HeadlessHost window_host(window);
    require(window_host.dispatch(HostAttachEvent{{300.0, 200.0}, 1.0}, 500U).accepted(), "the host attaches");
    std::uint64_t presses = 0U;
    SubscriptionToken pressed =
        (*button).clicked().subscribe(callbacks::IncrementCounter<std::uint64_t, ButtonBase&>(presses));
    TestPresenter presenter{};
    AutomationControl control(ControlSettings{}, &presenter);
    AutomationCore core(control);
    require(core.attach_window(window, "auto.back.window"), "the window joins the automation");
    WindowPump pump(window, control, presenter);
    require(succeeded(core.run("act", "{\"action\":\"press\",\"target\":\"auto.back.button\"}", pump)) &&
                presses == 1U,
            "the model takes control and presses");
    PointerEvent down{};
    down.action = PointerAction::down;
    down.button = PointerButton::primary;
    down.position = Point{40.0, 20.0};
    down.click_count = 1U;
    PointerEvent up = down;
    up.action = PointerAction::up;
    const std::uint64_t held_before = window_host.session().snapshot().user_input_held;
    static_cast<void>(window_host.dispatch(down, 1000U));
    static_cast<void>(window_host.dispatch(up, 2000U));
    static_cast<void>(window.drain_posted_work());
    require(presses == 1U && window_host.session().snapshot().user_input_held >= held_before + 2U,
            "the user's click never reaches the program while the model holds control");
    require(presenter.take_back_offers == 1U, "the press offers the take-back dialog once");
    control.user_took_back();
    require(control.state() == ControlState::user_control && presenter.state == ControlState::user_control,
            "taking back ends the model's control and AI mode");
    require(contains(success_text(core.run("windows", "{}", pump)), "the user took back control"),
            "the model's next reply says the user took control back");
    static_cast<void>(window_host.dispatch(down, 3000U));
    static_cast<void>(window_host.dispatch(up, 4000U));
    require(presses == 2U, "the user's clicks reach the program again");
}

void an_ai_led_launch_holds_control_without_asking() {
    Fixture fixture(false);
    ControlSettings settings{};
    settings.ai_led = true;
    TestPresenter presenter{};
    AutomationControl control(settings, &presenter);
    AutomationCore core(control);
    require(core.attach_window(*fixture.window, "auto.led.window"), "the window joins the AI-led automation");
    WindowPump pump(*fixture.window, control, presenter);
    control.begin_ai_led(pump.now());
    require(control.state() == ControlState::model_control, "an AI-led launch starts with the model in control");
    require(succeeded(core.run("act", "{\"action\":\"press\",\"target\":\"auto.press\"}", pump)) &&
                presenter.takes == 0U && fixture.presses == 1U,
            "an AI-led act runs with no countdown");
    control.tick(pump.now() + std::chrono::minutes(10));
    require(control.state() == ControlState::model_control, "an AI-led launch never returns control after idle");
    control.user_took_back();
    require(control.state() == ControlState::user_control, "the user can always take back an AI-led launch");
#if defined(GUI_FORMS_TEST_AUTOMATION_RUN)
    AutomationLaunch shared{};
    shared.shared = true;
    require(shared.requested() && automation_launch_refusal(shared, false) == nullptr,
            "--mcp-shared is a launch of its own");
    // No flag, no MCP (owner, MCP 1.0.6): the run is never made, so no
    // folder, socket or discovery entry (tools/attach_socket_check.py looks).
    const AutomationLaunch none{};
    require(!none.requested(), "a launch without a flag asks for no MCP");
#endif
}

// --mcp-fcfs (owner, MCP 1.0.6): first come, first served. The user holds
// the program until a model's first act, which takes control at once with
// no question; idle never returns it; the user gets it back only by
// taking it back, and the model's next act takes it again at once.
void a_first_come_launch_takes_control_at_the_first_act() {
    Fixture fixture(false);
    ControlSettings settings{};
    settings.first_come = true;
    TestPresenter presenter{};
    AutomationControl control(settings, &presenter);
    AutomationCore core(control);
    require(core.attach_window(*fixture.window, "auto.fcfs.window"), "the window joins the first-come automation");
    WindowPump pump(*fixture.window, control, presenter);
    control.begin_ai_led(pump.now());
    require(control.state() == ControlState::user_control, "a first-come launch starts with the user in control");
    require(succeeded(core.run("act", "{\"action\":\"press\",\"target\":\"auto.press\"}", pump)) &&
                presenter.takes == 0U && fixture.presses == 1U,
            "the first act takes control with no countdown");
    require(control.state() == ControlState::model_control, "the first act leaves the model in control");
    control.tick(pump.now() + std::chrono::minutes(10));
    require(control.state() == ControlState::model_control, "idle never returns a first-come launch's control");
    control.user_took_back();
    require(control.state() == ControlState::user_control, "the user takes a first-come launch back by asking");
    require(control.take_notice().find("your next act takes it again") != std::string::npos,
            "the notice says the next act takes control again");
    require(succeeded(core.run("act", "{\"action\":\"press\",\"target\":\"auto.press\"}", pump)) &&
                presenter.takes == 0U && control.state() == ControlState::model_control,
            "after a take-back the next act takes control at once again");
}

// A tooltip's window gets no band and no tag line: the tag line on a
// tooltip window opened another tooltip window, 65 deep (round 2).
// The modal turns of take_back_answers_over_model_modals: the owner's
// round-3 finding, the take-back question dead while the model's Resize
// dialog ran modally.
struct TakeBackTurnState final {
    host::HeadlessApplication* application{};
    AutomationControl* control{};
    // How deep the model's modal windows go before the user takes back.
    std::size_t depth{1U};
    bool blocked{true};
    bool taken{};
    bool dialog_left{};
    std::size_t depth_seen{};
};

struct TakeBackTurn final {
    TakeBackTurnState* state{};
    bool operator()(HostWindowId window) const;
};

ApplicationWindow modal_entry(const char* id, const char* owner) {
    ApplicationWindow entry{};
    entry.stable_id = id;
    entry.owner_id = owner;
    entry.model = std::make_unique<Window>(make_control<Panel>(StableId(std::string(id) + ".root")),
                                           Size{240.0, 160.0});
    entry.options.title = id;
    entry.options.initial_size = Size{240.0, 160.0};
    entry.options.minimum_size = Size{100.0, 80.0};
    return entry;
}

bool TakeBackTurn::operator()(HostWindowId window) const {
    TakeBackTurnState& run = *state;
    host::HeadlessApplication& application = *run.application;
    const std::size_t depth = application.windowing().modal_depth();
    if (depth < run.depth) {
        // The model's dialog opens one of its own (a nested modal).
        static_cast<void>(application.handle("resize").windows().show_modal(modal_entry("resize.inner", "resize")));
        application.windowing().set_modal_turn(*this);
        application.simulate_user_close(window);
        return true;
    }
    if (run.depth_seen == 0U) {
        run.depth_seen = depth;
        const HostWindowId question = application.id("automation.take-back");
        run.blocked = !question.valid() || application.windowing().input_blocked(question);
        Window* const model = question.valid() ? application.model(question) : nullptr;
        const std::shared_ptr<ButtonBase> accept =
            model == nullptr ? nullptr
                             : std::dynamic_pointer_cast<ButtonBase>((*model).find("automation.take-back.accept"));
        if (accept && !run.blocked) static_cast<void>((*accept).perform_click());
        run.taken = (*run.control).state() == ControlState::user_control;
        // Taking back leaves the model's dialog for the user.
        run.dialog_left = application.windowing().modal_depth() == depth && application.model(window) != nullptr;
    }
    // The user closes the dialog.
    application.simulate_user_close(window);
    return true;
}

void take_back_answers_over_model_modals() {
    for (std::size_t depth = 1U; depth <= 2U; ++depth) {
        std::vector<ApplicationWindow> windows{};
        windows.push_back(modal_entry("main", ""));
        host::HeadlessApplication application(std::move(windows));
        StockPresenter presenter{};
        ControlSettings settings{};
        settings.ai_led = true;
        AutomationControl control(settings, &presenter);
        presenter.bind_control(&control);
        presenter.set_windowing(application.handle("main"), "main");
        control.begin_ai_led(FrameClock::now());
        ClientIdentity client{};
        client.model_name = "Claude Opus 5.5";
        presenter.client_changed(client);
        // The user clicked: the question is up before the model's dialog.
        presenter.offer_take_back(client);
        require(application.id("automation.take-back").valid(), "the take-back question opens");
        TakeBackTurnState state{};
        state.application = &application;
        state.control = &control;
        state.depth = depth;
        application.windowing().set_modal_turn(TakeBackTurn{&state});
        const ApplicationModalResult shown =
            application.handle("main").windows().show_modal(modal_entry("resize", "main"));
        require(shown.status.accepted(), "the model's dialog runs modally");
        require(state.depth_seen == depth, "the user answers at the model's deepest modal");
        require(!state.blocked, "no modal of the model's blocks the take-back question");
        require(state.taken, "Take Back Control works while the model's modal dialog is up");
        require(state.dialog_left, "taking back leaves the model's dialog open for the user");
        presenter.disconnected();
        presenter.bind_control(nullptr);
    }
}

// A program's Close: with unsaved work it asks "Save changes?" through its
// window's host services, as Plan Paint's quit does (owner, round 3).
struct UnsavedWork final {
    bool dirty{true};
    bool closed{};
    HostDialogChoice answered{HostDialogChoice::none};
    std::uint64_t next_request{1U};
};

class AskToSave final {
public:
    AskToSave(Window& window, UnsavedWork& work) noexcept : window_(window), work_(work) {}
    void operator()(ButtonBase&) const {
        if (!work_.dirty) {
            work_.closed = true;
            return;
        }
        HostMessageDialogRequest question{};
        question.title = "Save changes?";
        question.message = "Save changes to Untitled?";
        question.buttons = HostMessageButtons::yes_no_cancel;
        question.default_choice = HostDialogChoice::cancel;
        HostDialogRequest request{};
        request.request_id = work_.next_request++;
        request.payload = question;
        const HostDialogResult result = (*window_.host_services()).show_dialog(request);
        const HostMessageDialogResult* const answer = std::get_if<HostMessageDialogResult>(&result.payload);
        work_.answered = answer == nullptr ? HostDialogChoice::none : (*answer).choice;
        if (work_.answered == HostDialogChoice::yes) work_.dirty = false;
        work_.closed = work_.answered == HostDialogChoice::yes || work_.answered == HostDialogChoice::no;
    }

private:
    Window& window_;
    UnsavedWork& work_;
};

class SaveWork final {
public:
    explicit SaveWork(UnsavedWork& work) noexcept : work_(work) {}
    void operator()(ButtonBase&) const { work_.dirty = false; }

private:
    UnsavedWork& work_;
};

// Owner, round 3: a question the program raises during the model's close
// is the model's. It is never shown; with no answer the program stays as
// it was and nothing is left waiting; on_unsaved answers it; save, then
// close, needs no question; the user's own close still shows it.
void a_models_close_answers_the_programs_question() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("auto.unsaved.root"));
    const std::shared_ptr<Button> close = make_control<Button>(StableId("auto.unsaved.close"), "Close");
    (*close).set_requested_bounds(Rect{10.0, 10.0, 80.0, 28.0});
    (*root).add_child(close);
    const std::shared_ptr<Button> save = make_control<Button>(StableId("auto.unsaved.save"), "Save");
    (*save).set_requested_bounds(Rect{100.0, 10.0, 80.0, 28.0});
    (*root).add_child(save);
    Window window(root, Size{300.0, 200.0});
    window.perform_layout();
    host::HeadlessHost window_host(window);
    require(window_host.dispatch(HostAttachEvent{{300.0, 200.0}, 1.0}, 500U).accepted(), "the host attaches");
    UnsavedWork work{};
    SubscriptionToken asking = (*close).clicked().subscribe(AskToSave(window, work));
    SubscriptionToken saving = (*save).clicked().subscribe(SaveWork(work));
    TestPresenter presenter{};
    ControlSettings settings{};
    settings.ai_led = true;
    AutomationControl control(settings, &presenter);
    AutomationCore core(control);
    require(core.attach_window(window, "auto.unsaved.window"), "the window joins");
    WindowPump pump(window, control, presenter);
    control.begin_ai_led(pump.now());
    const std::string press_close = "{\"action\":\"press\",\"target\":\"auto.unsaved.close\"";

    // Under act a question no answer covers waits as a virtual dialog for
    // dialog_answer (the MCP dialogs design, M3 (c)); a headless host runs
    // no nested turns, so it is cancelled at once.
    const std::string unanswered = success_text(core.run("act", press_close + "}", pump));
    require(contains(unanswered, "question: the program asked \"Save changes?: Save changes to Untitled?\" [host:") &&
                contains(unanswered, "cancelled; not shown to the user") &&
                contains(unanswered, "stays as it was") && !work.closed && work.dirty,
            "an unanswered question cancels the close and comes back in the reply");
    require(window_host.headless_services().dialog_trace().empty() && !gui_forms::detail::model_questions_open(),
            "nothing was shown and nothing is left waiting");
    require(succeeded(core.run("snapshot", "{}", pump)), "other tools work at once");

    const std::string discarded =
        success_text(core.run("act", press_close + ",\"on_unsaved\":\"discard\"}", pump));
    require(work.closed && work.answered == HostDialogChoice::no && contains(discarded, "answered No"),
            "on_unsaved discard answers No");
    work = UnsavedWork{};
    const std::string saved = success_text(core.run("act", press_close + ",\"on_unsaved\":\"save\"}", pump));
    require(work.closed && !work.dirty && contains(saved, "answered Yes"), "on_unsaved save answers Yes");
    require(failed_with(core.run("act", press_close + ",\"on_unsaved\":\"maybe\"}", pump),
                        ToolError::invalid_arguments),
            "on_unsaved takes save or discard");

    work = UnsavedWork{};
    require(succeeded(core.run("act", "{\"action\":\"press\",\"target\":\"auto.unsaved.save\"}", pump)),
            "the model saves first");
    const std::string after_save = success_text(core.run("act", press_close + "}", pump));
    require(work.closed && !contains(after_save, "question:"), "save, then close, needs no question");

    // The user's own close shows the question.
    work = UnsavedWork{};
    HostDialogResult users{};
    users.request_id = 1U;
    HostMessageDialogResult cancelled{};
    cancelled.outcome = HostDialogOutcome::cancelled;
    users.payload = cancelled;
    window_host.headless_services().queue_dialog_result(users);
    static_cast<void>((*close).perform_click());
    require(contains(window_host.headless_services().dialog_trace(), "dialog="),
            "a close the user starts shows the program's question");
}

// A program window whose closing handler asks "Save changes?" through the
// window's host services while its work is unsaved, as Plan Paint's does:
// Yes saves, No discards, anything else keeps the window open.
struct ClosingQuestionState final {
    host::HeadlessApplication* application{};
    bool dirty{true};
    std::size_t asked{};
    bool shown{};
};

class AskOnClosing final {
public:
    explicit AskOnClosing(ClosingQuestionState& state) noexcept : state_(&state) {}
    void operator()(HostCloseRequest& request) const {
        ClosingQuestionState& run = *state_;
        if (!run.dirty) return;
        host::HeadlessHost* const window_host = (*run.application).host((*run.application).id("main"));
        HostMessageDialogRequest question{};
        question.title = "Save changes?";
        question.message = "Save changes to Untitled?";
        question.buttons = HostMessageButtons::yes_no_cancel;
        question.default_choice = HostDialogChoice::cancel;
        HostDialogRequest asked{};
        asked.request_id = ++run.asked;
        asked.payload = question;
        const HostDialogResult result = (*window_host).headless_services().show_dialog(asked);
        const HostMessageDialogResult* const answer = std::get_if<HostMessageDialogResult>(&result.payload);
        run.shown = !(*window_host).headless_services().dialog_trace().empty();
        const HostDialogChoice choice = answer == nullptr ? HostDialogChoice::none : (*answer).choice;
        if (choice == HostDialogChoice::yes) run.dirty = false;
        request.cancel = choice != HostDialogChoice::yes && choice != HostDialogChoice::no;
    }

private:
    ClosingQuestionState* state_;
};

// One program window with unsaved work, served AI-led (or with the given
// control settings: --mcp-shared's default, or first_come for --mcp-fcfs).
class DisconnectRig final {
public:
    DisconnectRig() : DisconnectRig(led_settings()) {}
    explicit DisconnectRig(ControlSettings given, bool allow = true) {
        settings = given;
        presenter.take_allow = allow;
        std::vector<ApplicationWindow> windows{};
        windows.push_back(modal_entry("main", ""));
        windows.back().options.closing = AskOnClosing(state);
        application = std::make_unique<host::HeadlessApplication>(std::move(windows));
        state.application = application.get();
        control = std::make_unique<AutomationControl>(settings, &presenter);
        core = std::make_unique<AutomationCore>(*control);
        Window& window = *(*application).model((*application).id("main"));
        require((*core).attach_window(window, "main", false, (*application).handle("main")), "the window joins");
        pump = std::make_unique<WindowPump>(window, *control, presenter);
        (*control).begin_ai_led((*pump).now());
    }
    [[nodiscard]] static ControlSettings led_settings() {
        ControlSettings led{};
        led.ai_led = true;
        return led;
    }
    [[nodiscard]] bool open() const { return (*application).id("main").valid(); }
    [[nodiscard]] ToolReply run(const char* arguments) { return (*core).run("disconnect", arguments, *pump); }
    void user_cancels() {
        HostDialogResult users{};
        users.request_id = state.asked + 1U;
        HostMessageDialogResult cancelled{};
        cancelled.outcome = HostDialogOutcome::cancelled;
        cancelled.choice = HostDialogChoice::cancel;
        users.payload = cancelled;
        (*(*application).host((*application).id("main"))).headless_services().queue_dialog_result(users);
    }

    ClosingQuestionState state{};
    std::unique_ptr<host::HeadlessApplication> application{};
    TestPresenter presenter{};
    ControlSettings settings{};
    std::unique_ptr<AutomationControl> control{};
    std::unique_ptr<AutomationCore> core{};
    std::unique_ptr<WindowPump> pump{};
};

// Owner, round 3: disconnect. Soft (the default) never closes over unsaved
// work and shows nothing: it balks and names the question; save, then soft
// again goes through. Hard ends the session: the program's question goes to
// the user, or discard_unsaved discards with no question. A transport drop
// with no disconnect is a hard disconnect with the default.
void disconnect_soft_balks_and_hard_ends() {
    {
        DisconnectRig rig{};
        const std::string balked = success_text(rig.run("{}"));
        require(contains(balked, "not disconnected: the program has unsaved work") &&
                    contains(balked, "\"Save changes?: Save changes to Untitled?\"") &&
                    contains(balked, "then disconnect again"),
                "a soft disconnect over unsaved work balks and names the question");
        require(rig.state.asked == 1U && !rig.state.shown && rig.open() && !gui_forms::detail::model_questions_open(),
                "nothing closed, nothing was shown, nothing is left waiting");
        require(!(*rig.core).session_ended() && succeeded((*rig.core).run("snapshot", "{}", *rig.pump)),
                "the session goes on");
        require(failed_with(rig.run("{\"discard_unsaved\":true}"), ToolError::invalid_arguments),
                "discard_unsaved goes with mode hard");
        rig.state.dirty = false;
        const std::string done = success_text(rig.run("{\"mode\":\"soft\"}"));
        require(contains(done, "ok: disconnected") && !rig.open() && (*rig.core).session_ended(),
                "save, then a soft disconnect, closes the program");
        require(failed_with((*rig.core).run("windows", "{}", *rig.pump), ToolError::needs_user),
                "a call after the disconnect is refused");
    }
    {
        DisconnectRig rig{};
        rig.user_cancels();
        const std::string hard = success_text(rig.run("{\"mode\":\"hard\"}"));
        require(contains(hard, "ok: disconnected (hard)") && rig.state.asked == 1U && rig.state.shown,
                "a hard disconnect shows the program's question to the user");
        require((*rig.control).state() == ControlState::user_control && rig.open() && (*rig.core).session_ended(),
                "the user holds the program and may keep it open");
    }
    {
        DisconnectRig rig{};
        const std::string discarded = success_text(rig.run("{\"mode\":\"hard\",\"discard_unsaved\":true}"));
        require(contains(discarded, "ok: disconnected (hard); unsaved changes discarded") && rig.state.asked == 1U &&
                    !rig.state.shown && !rig.open(),
                "hard with discard_unsaved discards and asks no one");
    }
    {
        DisconnectRig rig{};
        rig.user_cancels();
        // AutomationRun::close_all, as the transport ends.
        (*rig.core).hard_disconnect();
        require(rig.state.asked == 1U && rig.state.shown && rig.open(),
                "a transport drop shows the program's question to the user");
    }
}

// Owner, MCP 1.0.6: disconnect is an act ("the act of messaging in order
// to tell it to close, paradoxically is an action"). As a first act it takes
// control in the launch's mode, then closes per its mode.
void disconnect_is_a_first_act_in_both_modes() {
    {
        ControlSettings fcfs{};
        fcfs.first_come = true;
        DisconnectRig rig(fcfs);
        require((*rig.control).state() == ControlState::user_control, "a first-come launch starts with the user");
        const std::string reply = success_text(rig.run("{\"mode\":\"hard\",\"discard_unsaved\":true}"));
        require(contains(reply, "unsaved changes discarded") && rig.presenter.takes == 0U && !rig.open() &&
                    !contains(reply, "You now hold control"),
                "under --mcp-fcfs a first disconnect takes control at once and closes per its mode");
    }
    {
        ControlSettings fcfs{};
        fcfs.first_come = true;
        DisconnectRig rig(fcfs);
        const std::string balked = success_text(rig.run("{}"));
        require(contains(balked, "not disconnected: the program has unsaved work") && rig.open() &&
                    (*rig.control).state() == ControlState::model_control,
                "a first soft disconnect takes control and still balks over unsaved work");
    }
    {
        DisconnectRig rig(ControlSettings{});
        const std::string reply = success_text(rig.run("{\"mode\":\"hard\",\"discard_unsaved\":true}"));
        require(rig.presenter.takes == 1U && contains(reply, "unsaved changes discarded") && !rig.open(),
                "under --mcp-shared a first disconnect asks with the countdown, then closes per its mode");
    }
    {
        DisconnectRig rig(ControlSettings{}, false);
        const ToolReply refused = rig.run("{\"mode\":\"hard\",\"discard_unsaved\":true}");
        require(failed_with(refused, ToolError::declined) && contains(failure_text(refused), "stays open") &&
                    rig.presenter.takes == 1U && rig.open() && rig.state.asked == 0U,
                "a refused take leaves the program open, asks nothing, and the reply says so");
    }
    // close (owner: "simply connect and then call program close"): an act
    // that quits the program; the save question follows on_unsaved.
    {
        ControlSettings fcfs{};
        fcfs.first_come = true;
        DisconnectRig rig(fcfs);
        const std::string balked = success_text((*rig.core).run("close", "{}", *rig.pump));
        require(contains(balked, "not closed: the program has unsaved work") && contains(balked, "Save changes?") &&
                    rig.open() && !rig.state.shown && rig.presenter.takes == 0U,
                "under --mcp-fcfs a first close takes control at once and stops at the save question");
        const std::string closed = success_text((*rig.core).run("close", "{\"on_unsaved\":\"discard\"}", *rig.pump));
        require(contains(closed, "ok: closed every program window") && !rig.open() && !rig.state.shown,
                "close with on_unsaved discard quits the program");
    }
    {
        DisconnectRig rig(ControlSettings{});
        rig.state.dirty = false;
        const std::string closed = success_text((*rig.core).run("close", "{}", *rig.pump));
        require(rig.presenter.takes == 1U && contains(closed, "ok: closed every program window") && !rig.open(),
                "under --mcp-shared a first close asks with the countdown, then quits");
    }
    {
        DisconnectRig rig(ControlSettings{}, false);
        const ToolReply refused = (*rig.core).run("close", "{\"on_unsaved\":\"discard\"}", *rig.pump);
        require(failed_with(refused, ToolError::declined) && rig.open() && rig.state.asked == 0U,
                "a refused take leaves the program open and asks nothing");
    }
}

void popup_windows_carry_no_sign() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("auto.popup.root"));
    Window window(root, Size{300.0, 200.0});
    window.perform_layout();
    const std::shared_ptr<Panel> tip_root = make_control<Panel>(StableId("tool-tip"));
    Window tip(tip_root, Size{120.0, 24.0});
    StockPresenter presenter{};
    AutomationControl control(ControlSettings{}, &presenter);
    presenter.bind_control(&control);
    AutomationCore core(control);
    require(core.attach_window(window, "auto.popup.window"), "the main window joins");
    require(core.attach_window(tip, "auto.popup.window/tool-tip.1", true), "the tooltip's window joins as passive");
    ClientIdentity client{};
    client.model_name = "Claude Opus 5.5";
    presenter.client_changed(client);
    require(window.band_snapshot().declared && !tip.band_snapshot().declared,
            "the program's window carries the band, the tooltip's window none");
    require(tip.title_note() == nullptr || tip.title_note()[0] == '\0', "the tooltip's window carries no title note");
    TestPresenter reads{};
    WindowPump pump(window, control, reads);
    const std::string windows = success_text(core.run("windows", "{}", pump));
    require(contains(windows, "auto.popup.window") && !contains(windows, "tool-tip.1") &&
                !contains(windows, "popup window"),
            "windows lists the real windows and neither lists nor counts the popups");
    presenter.disconnected();
    presenter.bind_control(nullptr);
}

// Windows field test: select on an item that also presses moves the
// selection and opens nothing, so the reply says so.
void select_on_a_pressable_item_says_it_only_selects() {
    Fixture fixture(true);
    const std::shared_ptr<Card> card = make_control<Card>(StableId("auto.card"));
    (*card).interactive = true;
    (*card).accessible_name = "Recent file";
    (*card).set_requested_bounds(Rect{200.0, 10.0, 100.0, 40.0});
    (*fixture.root).add_child(card);
    (*fixture.window).perform_layout();
    const std::string selected =
        success_text(fixture.call("act", "{\"action\":\"select\",\"target\":\"auto.card\"}"));
    require(contains(selected, "select only selects; press opens it"),
            "select on an item that also presses says select only selects");
    const std::string pressed =
        success_text(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.card\"}"));
    require(!contains(pressed, "select only selects"), "press carries no select hint");
}

void round_two_replies_are_structured_and_strict() {
    Fixture fixture(false);
    const ToolReply stopped = fixture.call(
        "batch", "{\"steps\":[{\"tool\":\"snapshot\"},{\"tool\":\"act\",\"action\":\"press\",\"target\":"
                 "\"auto.nothing\"},{\"tool\":\"act\",\"action\":\"press\",\"target\":\"auto.press\"}]}");
    const ToolFailure* const failure = stopped.failure_value();
    require(failure != nullptr && contains((*failure).message, "step 2 act failed") &&
                contains((*failure).detail_json, "{\"steps\":[{\"step\":1,\"tool\":\"snapshot\",\"ok\":true") &&
                contains((*failure).detail_json, "\"step\":2,\"tool\":\"act\",\"ok\":false"),
            "a failed batch names the failing step and gives every step as structured JSON");
    require(failed_with(fixture.call("batch", "{\"steps\":[{\"expect\":\"visual\",\"target\":\"auto.press\"}]}"),
                        ToolError::invalid_arguments),
            "expect visual with nothing to check is refused, not passed");
    require(failed_with(fixture.call("batch", "{\"steps\":[{\"expect\":\"node\",\"target\":\"auto.press\"}]}"),
                        ToolError::invalid_arguments),
            "expect node with nothing to check is refused");
    // Windows field test M5: a value that does not match is a mismatch, not
    // a timeout.
    require(failed_with(fixture.call("batch", "{\"steps\":[{\"expect\":\"node\",\"target\":\"auto.press\","
                                              "\"exists\":false}]}"),
                        ToolError::expectation_failed),
            "an unmet expectation fails as expectation_failed");
    require(failed_with(fixture.call("wait", "{\"until\":\"user_step\",\"step\":\"auto.never\"}"),
                        ToolError::not_found),
            "waiting on a user step the program never asked for is refused");
    require(failed_with(fixture.call("pointer", "{\"action\":\"click\",\"target\":\"auto.press\",\"position\":"
                                                "{\"x\":1,\"y\":1}}"),
                        ToolError::invalid_arguments),
            "pointer takes a target or a position, not both");
    require(succeeded(fixture.call("pointer", "{\"action\":\"drag\",\"target\":\"auto.press\",\"offset\":{\"x\":5,"
                                              "\"y\":5},\"path\":[{\"x\":20,\"y\":5},{\"x\":40,\"y\":5}]}")),
            "a drag's path is read in the target's space");
    const std::string typed = success_text(fixture.call("keyboard", "{\"target\":\"auto.check\",\"keys\":\"Space\"}"));
    require(contains(typed, "ok: keyboard into") && contains(typed, "frames:"),
            "keyboard replies with what it did and changed, as act does");

    require(set_model_pending_state("shape", "a rectangle floats at 10,10 to 90,60",
                                    "double-click commits, Escape cancels") &&
                model_pending_state_set(),
            "a pending state is declared");
    require(contains(success_text(fixture.call("snapshot", "{}")),
                     "pending: a rectangle floats at 10,10 to 90,60 (double-click commits, Escape cancels)"),
            "every reply names the pending state and how to settle it");
    clear_model_pending_state("shape");
    require(!model_pending_state_set() && !contains(success_text(fixture.call("snapshot", "{}")), "pending:"),
            "a cleared pending state is no longer named");
    require(set_model_app_note("Shapes float until committed.") &&
                std::string_view(model_app_note()) == "Shapes float until committed.",
            "the program's note is kept");
    const std::string long_note(5000U, 'x');
    require(!set_model_app_note(long_note.c_str()) &&
                std::string_view(model_app_note()) == "Shapes float until committed.",
            "a note over 4096 bytes is refused and the old one kept");
    require(set_model_app_note(nullptr) && model_app_note()[0] == '\0', "the note clears");

    ModelToolSpec dotted{};
    dotted.name = "test.dotted";
    dotted.description = "A dotted name.";
    require(register_model_tool(dotted, &echo_tool, nullptr) == ModelToolRegistration::invalid_name,
            "a tool name with a dot is refused (clients rename it)");
    std::vector<ToolSpec> specs{};
    fixture.core.fill_tool_specs(specs);
    bool release = false;
    for (const ToolSpec& spec : specs) {
        require(spec.name.find('.') == std::string::npos, "no served tool name has a dot");
        release = release || spec.name == "release_control";
        require(spec.name != "control", "the control tool is retired");
    }
    require(release, "release_control is served");
}

// A window run modally is a dialog whatever its root's role: Plan Paint's
// Resize dialog (a plain group in a modal window) was driven and submitted
// (round 2).
// Shows a window modally, as a program's command opens its dialog.
class ShowModally final {
public:
    explicit ShowModally(const Window& dialog) noexcept : dialog_(dialog) {}
    void operator()(ButtonBase&) const { gui_forms::detail::note_shown_modally(dialog_, true); }

private:
    const Window& dialog_;
};

// Ends a window's modal showing, as a dialog closes once its nested loop
// has ended: after the key that cancelled it.
class EndModally final {
public:
    explicit EndModally(const Window& dialog) noexcept : dialog_(dialog) {}
    void operator()() const { gui_forms::detail::note_shown_modally(dialog_, false); }

private:
    const Window& dialog_;
};

void a_modal_window_is_a_dialog() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("auto.owner.root"));
    Window window(root, Size{300.0, 200.0});
    window.perform_layout();
    host::HeadlessHost window_host(window);
    const std::shared_ptr<Panel> dialog_root = make_control<Panel>(StableId("auto.resize"));
    const std::shared_ptr<Button> ok = make_control<Button>(StableId("auto.resize.ok"), "OK");
    (*ok).set_requested_bounds(Rect{10.0, 10.0, 80.0, 28.0});
    (*dialog_root).add_child(ok);
    Window dialog(dialog_root, Size{200.0, 120.0});
    dialog.perform_layout();
    host::HeadlessHost dialog_host(dialog);
    std::uint64_t submits = 0U;
    SubscriptionToken submitted =
        (*ok).clicked().subscribe(callbacks::IncrementCounter<std::uint64_t, ButtonBase&>(submits));
    TestPresenter presenter{};
    AutomationControl control(ControlSettings{}, &presenter);
    AutomationCore core(control);
    require(core.attach_window(window, "auto.owner.window"), "the owner joins");
    require(core.attach_window(dialog, "auto.resize.window"), "the dialog's window joins");
    gui_forms::detail::note_shown_modally(dialog, true);
    WindowPump pump(window, control, presenter);
    const std::string windows = success_text(core.run("windows", "{}", pump));
    require(contains(windows, "dialog (modal window)"), "windows reads the modal window as a dialog");
    require(failed_with(core.run("act", "{\"window\":\"auto.resize.window\",\"action\":\"press\",\"target\":"
                                        "\"auto.resize.ok\"}",
                                 pump),
                        ToolError::dialog_open) &&
                submits == 0U,
            "a modal window the program opened is the user's: the model is refused in it");
    gui_forms::detail::note_shown_modally(dialog, false);
}

// Round 3: a modal window the model opened is closed by its own ID, with no
// window named, and reset waits for it to close after its nested loop.
void a_model_opened_modal_window_closes_by_its_id() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("auto.opener.root"));
    const std::shared_ptr<Button> open = make_control<Button>(StableId("auto.opener.resize"), "Resize");
    (*open).set_requested_bounds(Rect{10.0, 10.0, 80.0, 28.0});
    (*root).add_child(open);
    Window window(root, Size{300.0, 200.0});
    window.perform_layout();
    host::HeadlessHost window_host(window);
    const std::shared_ptr<Panel> dialog_root = make_control<Panel>(StableId("auto.sized"));
    Window dialog(dialog_root, Size{200.0, 120.0});
    dialog.perform_layout();
    host::HeadlessHost dialog_host(dialog);
    require(window_host.dispatch(HostAttachEvent{{300.0, 200.0}, 1.0}, 500U).accepted() &&
                dialog_host.dispatch(HostAttachEvent{{200.0, 120.0}, 1.0}, 500U).accepted(),
            "the hosts attach");
    SubscriptionToken opened = (*open).clicked().subscribe(ShowModally(dialog));
    TestPresenter presenter{};
    ControlSettings settings{};
    settings.ai_led = true;
    AutomationControl control(settings, &presenter);
    AutomationCore core(control);
    require(core.attach_window(window, "auto.opener.window"), "the owner joins");
    require(core.attach_window(dialog, "auto.sized.window"), "the dialog's window joins");
    WindowPump pump(window, control, presenter);
    control.begin_ai_led(pump.now());
    const std::string pressed =
        success_text(core.run("act", "{\"action\":\"press\",\"target\":\"auto.opener.resize\"}", pump));
    require(contains(pressed, "a dialog opened: [auto.sized.window]"), "the press opens the modal window");
    // The act runs on the dialog's own window, whose work its pump drains.
    WindowPump dialog_pump(dialog, control, presenter);
    const ToolReply closed =
        core.run("act", "{\"action\":\"close\",\"target\":\"auto.sized.window\"}", dialog_pump);
    const ToolFailure* const refused = closed.failure_value();
    require(refused == nullptr && contains(success_text(closed), "as Cancel: the dialog you opened"),
            refused == nullptr ? "act close names the dialog by its ID alone"
                               : ("act close names the dialog by its ID alone: " + (*refused).message).c_str());
    // The dialog closes on a later turn, as a modal window does.
    static_cast<void>(window.begin_invoke(EndModally(dialog)));
    const std::string reset = success_text(core.run("reset", "{}", pump));
    require(contains(reset, "closed the dialog [auto.sized.window] as Cancel") && !contains(reset, "did not close"),
            "reset waits for the dialog to close");
}


// Round 2, item 1: the model's drag and the user's pointer share one input
// stream. The user's idle pointer never feeds the model's gesture; the
// user's press ends it, and the rest of it is dropped until its release.
void the_users_pointer_never_feeds_a_model_gesture() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("auto.stream.root"));
    Window window(root, Size{300.0, 200.0});
    window.perform_layout();
    host::HeadlessHost window_host(window);
    require(window_host.dispatch(HostAttachEvent{{300.0, 200.0}, 1.0}, 500U).accepted(), "the host attaches");
    using gui_forms::detail::GestureVerdict;
    require(gui_forms::detail::admit_user_input(window, true, false) == GestureVerdict::deliver,
            "with no model gesture the user's pointer is delivered");
    require(gui_forms::detail::admit_model_pointer(window, true, false, false) == GestureVerdict::deliver,
            "the model's press starts its gesture");
    require(gui_forms::detail::admit_user_input(window, true, false) == GestureVerdict::drop,
            "the user's idle pointer never feeds the model's gesture");
    require(gui_forms::detail::admit_model_pointer(window, false, false, true) == GestureVerdict::deliver,
            "the model's drag goes on");
    require(gui_forms::detail::admit_user_input(window, false, true) == GestureVerdict::cancel_model_gesture,
            "the user's press ends the model's gesture");
    const std::uint64_t dropped = gui_forms::detail::model_events_dropped(window);
    require(gui_forms::detail::admit_model_pointer(window, false, false, true) == GestureVerdict::drop &&
                gui_forms::detail::admit_model_pointer(window, false, true, false) == GestureVerdict::drop &&
                gui_forms::detail::model_events_dropped(window) == dropped + 2U,
            "the rest of the cancelled gesture is dropped and counted");
    require(gui_forms::detail::admit_model_pointer(window, true, false, false) == GestureVerdict::deliver &&
                gui_forms::detail::admit_model_pointer(window, false, true, false) == GestureVerdict::deliver,
            "the model's next gesture is its own again");
    require(gui_forms::detail::model_pointer_id != 0U, "injected pointer events carry their own identity");
}

// Round 2, item 2: the in-use sign's motion (the stripes, the band's march)
// never keeps a window from being idle.
void idle_ignores_the_signs_motion() {
    Fixture fixture(false);
    require(succeeded(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}")),
            "the model takes control");
    (*fixture.window).set_model_veil(true);
    (*fixture.pump).advance((*fixture.pump).now() + std::chrono::milliseconds(20));
    const stxlib::Optional<FrameTime> settling = (*fixture.window).next_settling_wake();
    require(settling.value() == nullptr && !(*fixture.window).needs_settling_frame(),
            "the stripes' motion is no settling work");
    const std::string pressed = success_text(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}"));
    require(contains(pressed, "idle after") && fixture.presses == 2U,
            "an act under moving stripes settles at once");
    (*fixture.window).set_model_veil(false);
}

// Paints nothing: the host's paint pass, for the settling tests.
class QuietPainter final : public Painter {
public:
    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    void fill_rect(Rect, Color) override {}
    void stroke_rect(Rect, Color, double) override {}
    void fill_linear_gradient_spread(Rect, Point, Point, std::span<const GradientStop>, GradientSpreadMode) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    void draw_image(ImageId, Rect, double) override {}
};

// Round 3, item 2: a paint completes the settling work it began with while
// the stripes keep damage coming, so the damage never drains (every generic
// act waited out its 5 s with "a frame is wanted").
void settling_survives_moving_stripes() {
    Fixture fixture(false);
    require(succeeded(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}")),
            "the model takes control");
    (*fixture.window).set_model_veil(true);
    (*fixture.pump).advance((*fixture.pump).now() + std::chrono::milliseconds(20));
    (*fixture.press).invalidate(Dirty::paint);
    require((*fixture.window).needs_settling_frame(), "the program's own paint is settling work");
    QuietPainter painter{};
    static_cast<void>((*fixture.window).paint(painter));
    // The stripes step again before the host takes the damage.
    static_cast<void>((*fixture.window).poll_frame_schedule((*fixture.pump).now() + std::chrono::milliseconds(200)));
    require(!(*fixture.window).needs_settling_frame(),
            "the painted work is settled although the stripes' damage is still waiting");
    (*fixture.press).invalidate(Dirty::paint);
    require((*fixture.window).needs_settling_frame(), "new work after the paint wants a frame again");
    (*fixture.window).set_model_veil(false);
}

// Round 3, item 1: a tooltip's window holding the activation is never the
// default window; the program window reads as active.
void the_default_window_is_a_program_window() {
    Fixture fixture(false);
    const std::shared_ptr<Panel> tip_root = make_control<Panel>(StableId("auto.tip.root"));
    Window tip(tip_root, Size{1.0, 1.0});
    tip.perform_layout();
    host::HeadlessHost tip_host(tip);
    require(tip_host.dispatch(HostAttachEvent{{1.0, 1.0}, 1.0}, 500U).accepted(), "the tooltip window attaches");
    require(tip_host.dispatch(HostActivationEvent{true}, 600U).accepted() && tip.active(),
            "the tooltip window holds the activation");
    require(fixture.core.attach_window(tip, "auto.window/tool-tip.1", true), "the tooltip window joins");
    const std::string outline = success_text(fixture.call("snapshot", "{}"));
    require(contains(outline, "[auto.window] active") && !contains(outline, "tool-tip"),
            "snapshot {} reads the program window, active, and never the tooltip");
    const std::string windows = success_text(fixture.call("windows", "{}"));
    require(contains(windows, "[auto.window] active"), "windows names the program window active");
    // A read by target (text; this fixture's control captures are not drawn
    // headless, so capture would test the painter, not the lookup).
    require(contains(success_text(fixture.call("text", "{\"target\":\"auto.press\"}")), "Apply"),
            "a target in the program window is found without naming the window");
    fixture.core.detach_window(tip);
}

// Round 3, item 3: a dialog's default and cancel buttons are marked.
void dialog_buttons_are_marked() {
    Fixture fixture(false);
    const std::shared_ptr<Button> ok = make_control<Button>(StableId("auto.ok"), "OK");
    const std::shared_ptr<Button> cancel = make_control<Button>(StableId("auto.cancel"), "Cancel");
    (*ok).set_requested_bounds(Rect{10.0, 170.0, 80.0, 24.0});
    (*cancel).set_requested_bounds(Rect{100.0, 170.0, 80.0, 24.0});
    (*ok).default_button = true;
    (*fixture.root).add_child(ok);
    (*fixture.root).add_child(cancel);
    (*fixture.window).set_cancel_button(cancel);
    (*fixture.window).perform_layout();
    const std::string outline = success_text(fixture.call("snapshot", "{}"));
    require(contains(outline, "[auto.ok]") && contains(outline, " default"), "the default button is marked default");
    require(contains(outline, "[auto.cancel]") && contains(outline, " cancel"), "the cancel button is marked cancel");
    require(!contains(outline, "[auto.press] default"), "an ordinary button is not");
}

// Round 3, item 4: an act that changes nothing says so.
void an_act_without_effect_says_so() {
    Fixture fixture(false);
    require(succeeded(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}")),
            "the model takes control");
    const std::string escaped = success_text(fixture.call("keyboard", "{\"target\":\"auto.press\",\"keys\":\"Escape\"}"));
    require(contains(escaped, "effect: none") || contains(escaped, "changed:") || contains(escaped, "focus:"),
            "a key's reply names its effect or that it had none");
    require(!contains(escaped, "still busy"), "the key settles at once");
}

// Round 3, item 5: a batch takes more than 64 steps.
void large_batches_run() {
    Fixture fixture(false);
    std::string steps{};
    for (int index = 0; index < 100; ++index) {
        if (!steps.empty()) steps += ',';
        steps += "{\"tool\":\"find\",\"name\":\"Apply\"}";
    }
    const ToolReply batch = fixture.call("batch", "{\"steps\":[" + steps + "]}");
    require(succeeded(batch) && contains(success_text(batch), "100 steps"), "a 100-step batch runs");
}

// Round 3, item 6: capture points answers colours instead of an image.
void capture_samples_points() {
    Fixture fixture(false);
#if defined(GUI_FORMS_TEST_FONT_DIR)
    // A capture draws through a framebuffer painter: the bundled faces'
    // offscreen raster, attached for this check (offscreen_capture_tests).
    OffscreenRasterOptions options{};
    options.font_directory = GUI_FORMS_TEST_FONT_DIR;
    OffscreenRasterCreateResult made = OffscreenRaster::create(options);
    require(made.succeeded(), "the bundled faces make a raster");
    const std::unique_ptr<OffscreenRaster> raster = made.take_raster();
    OffscreenAttachment attached(*raster, *fixture.window);
#else
    // No raster in this build: a headless window captures nothing.
    require(!succeeded(fixture.call("capture", "{\"points\":[[1,1]]}")), "a capture without a raster is refused");
    return;
#endif
    const ToolReply sampled = fixture.call("capture", "{\"points\":[[1,1],[5000,5000]]}");
    require(succeeded(sampled), "a capture with points succeeds");
    const ToolSuccess* const success = sampled.success_value();
    require(success != nullptr && (*success).images.empty(), "no image comes with the colours");
    require(contains((*success).text, "1,1 #") && contains((*success).text, "5000,5000 outside"),
            "each point has its colour, or outside");
    require(!succeeded(fixture.call("capture", "{\"points\":[[1]]}")), "a malformed point is refused");
    // 1.0.5 review: {x, y} is the canonical point, and pairs still work.
    const ToolReply objects = fixture.call("capture", "{\"points\":[{\"x\":1,\"y\":1},[2,2]]}");
    require(succeeded(objects) && contains(success_text(objects), "1,1 #") && contains(success_text(objects), "2,2 #"),
            "capture takes points as {x, y} and as [x, y]");
}

// The class test for capture's path argument, a model's path like every
// other a model names (model_dialogs.hpp, model_new_file_refusal): every
// path that does not name an absolute .png is refused, and so is every one
// outside the launch's --mcp-files folders and the program's document
// folders, through a symbolic link, at a folder or over an existing file
// (a model's write never replaces a file, so there is no overwrite); none
// leaves a file or changes one. The control is the plain write of a new
// .png inside a root, which must succeed for the refusals to mean anything.
void capture_path_writes_only_where_allowed() {
    Fixture fixture(false);
#if defined(GUI_FORMS_TEST_FONT_DIR)
    OffscreenRasterOptions options{};
    options.font_directory = GUI_FORMS_TEST_FONT_DIR;
    OffscreenRasterCreateResult made = OffscreenRaster::create(options);
    require(made.succeeded(), "the bundled faces make a raster");
    const std::unique_ptr<OffscreenRaster> raster = made.take_raster();
    OffscreenAttachment attached(*raster, *fixture.window);
#else
    require(!succeeded(fixture.call("capture", "{\"path\":\"/tmp/x.png\"}")), "a capture without a raster is refused");
    return;
#endif
    const std::filesystem::path folder = gui_forms::test_support::make_unique_temporary_directory("gf_capture_path");
    const std::filesystem::path outside_folder =
        gui_forms::test_support::make_unique_temporary_directory("gf_capture_outside");
    const std::string inside = folder.generic_string();
    const std::string shot = inside + "/shot.png";
    const auto with_path = [](const std::string& path, const char* rest) {
        return "{\"path\":\"" + path + "\"" + rest + "}";
    };
    gui_forms::detail::clear_model_file_roots();
    // Outside every root: refused, nothing written.
    require(!succeeded(fixture.call("capture", with_path(shot, ""))), "a path outside every root is refused");
    require(!std::filesystem::exists(folder / "shot.png"), "a refused path writes nothing");
    require(gui_forms::detail::add_model_file_root(inside), "the test's folder is a model file root");
    // The refused forms: none of them leaves a file behind.
    const char* const refused[] = {"", "shot.png", "relative/shot.png", "/no-extension", "/a/shot.jpg", "/a/png"};
    for (const char* const path : refused) {
        const ToolReply reply = fixture.call("capture", with_path(path, ""));
        const std::string message = std::string("capture refuses path \"") + path + "\"";
        require(!succeeded(reply), message.c_str());
    }
    require(!succeeded(fixture.call("capture", with_path(inside + "/shot.txt", ""))), "a non-.png name is refused");
    require(!std::filesystem::exists(folder / "shot.txt"), "a refused path writes nothing");
    require(!succeeded(fixture.call("capture", with_path(inside + "/missing/shot.png", ""))),
            "a path in a folder that does not exist is refused");
    require(!succeeded(fixture.call("capture", with_path(outside_folder.generic_string() + "/shot.png", ""))),
            "a .png outside the roots is refused");
    // The control: a new absolute .png inside a root is written and named.
    const ToolReply written = fixture.call("capture", with_path(shot, ""));
    require(succeeded(written), "capture writes a new .png inside a root");
    const ToolSuccess* const success = written.success_value();
    require(success != nullptr && (*success).images.empty(), "a capture saved to a file carries no image");
    require(contains(success_text(written), "saved: " + shot), "the reply names the saved file");
    std::ifstream file(folder / "shot.png", std::ios::binary);
    char signature[8] = {};
    file.read(signature, 8);
    require(file.gcount() == 8 && signature[1] == 'P' && signature[2] == 'N' && signature[3] == 'G',
            "the saved file is a PNG");
    file.close();
    // Upper case ending is the same ending.
    require(succeeded(fixture.call("capture", with_path(inside + "/upper.PNG", ""))), "a .PNG ending is accepted");
    // A file already there is never replaced, and keeps its bytes.
    {
        std::ofstream kept(folder / "kept.png", std::ios::binary);
        kept << "kept";
    }
    require(!succeeded(fixture.call("capture", with_path(inside + "/kept.png", ""))), "an existing file is refused");
    {
        std::ifstream kept(folder / "kept.png", std::ios::binary);
        std::string bytes{};
        kept >> bytes;
        require(bytes == "kept", "a refused write leaves the existing file as it was");
    }
    std::filesystem::create_directory(folder / "folder.png");
    require(!succeeded(fixture.call("capture", with_path(inside + "/folder.png", ""))), "a folder is never written");
    // A symbolic link below the root is refused, not followed (where the
    // host lets this test make one).
    std::error_code linked{};
    std::filesystem::create_directory_symlink(outside_folder, folder / "out", linked);
    if (!linked) {
        require(!succeeded(fixture.call("capture", with_path(inside + "/out/shot.png", ""))),
                "a path through a symbolic link is refused");
        require(!std::filesystem::exists(outside_folder / "shot.png"), "nothing is written through the link");
    }
    gui_forms::detail::clear_model_file_roots();
    gui_forms::test_support::remove_temporary_directory(folder);
    gui_forms::test_support::remove_temporary_directory(outside_folder);
}

// 1.0.5 review: a program tool's own reply says what it did; a drawing
// changes pixels, not nodes, and must not reply "effect: none".
void a_program_tool_reply_is_an_effect() {
    Fixture fixture(false);
    require(succeeded(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}")),
            "the model takes control");
    ModelToolSpec draw{};
    draw.name = "test_draw";
    draw.description = "Draws without changing a node.";
    draw.access = ModelToolAccess::acting;
    require(register_model_tool(draw, &echo_tool, nullptr) == ModelToolRegistration::added, "an acting tool");
    static_cast<void>(fixture.call("test_draw", "{}"));
    const ToolReply again = fixture.call("test_draw", "{}");
    require(succeeded(again) && contains(success_text(again), "echoed {}") &&
                !contains(success_text(again), "effect: none"),
            "a second drawing replies with the tool's text and no effect: none");
    require(unregister_model_tool("test_draw"), "the tool is withdrawn");
}

// Round 2, item 3: the served tool list is the same all launch long, so a
// client is sent no list_changed for state the program goes through.
void the_tool_list_is_stable_for_the_launch() {
    Fixture fixture(false);
    std::vector<ToolSpec> before{};
    fixture.core.fill_tool_specs(before);
    require(succeeded(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}")),
            "the model takes control");
    (*fixture.check).enabled = false;
    (*fixture.pump).advance((*fixture.pump).now() + std::chrono::milliseconds(20));
    std::vector<ToolSpec> after{};
    fixture.core.fill_tool_specs(after);
    require(before.size() == after.size(), "taking control and disabling a control change no tool");
    for (std::size_t index = 0U; index < before.size(); ++index) {
        require(before[index].name == after[index].name && before[index].description == after[index].description &&
                    before[index].input_schema == after[index].input_schema,
                "every served spec stays the same");
        require(!contains(after[index].description, "Disabled now"), "no spec carries the moment's state");
    }
    (*fixture.check).enabled = true;

    // Two live commands with one stable ID (a menu's Save and the Quick
    // Access Toolbar's) are one tool, so the list binds (round 2).
    const std::shared_ptr<Command> menu_save = std::make_shared<Command>("test-save", "Save");
    const std::shared_ptr<Command> toolbar_save = std::make_shared<Command>("test-save", "Save");
    std::vector<ToolSpec> commands{};
    fixture.core.fill_tool_specs(commands);
    std::size_t named = 0U;
    for (const ToolSpec& spec : commands) named += spec.name == "command_test-save" ? 1U : 0U;
    require(named == 1U, "commands sharing a stable ID are served as one tool");
}


// take_mcp_arguments edits argv, and on macOS argv is where the launch is
// read: the taken arguments still make the launch (round 3: Plan Paint
// called it and served nothing). Last, since what it takes stays taken.
void taken_arguments_still_launch() {
    std::string program = "program";
    std::string led = "--mcp-fcfs";
    std::string file = "picture.png";
    std::array<char*, 4> argv{program.data(), led.data(), file.data(), nullptr};
    int argc = 3;
    take_mcp_arguments(argc, argv.data());
    require(argc == 2 && std::string_view(argv[1]) == "picture.png" && argv[2] == nullptr,
            "take_mcp_arguments leaves the program its own arguments");
#if defined(GUI_FORMS_TEST_AUTOMATION_RUN)
    require(read_automation_launch().fcfs, "the taken --mcp-fcfs still launches the automation");
#endif
}

// Round 4, item 1: the stripes stand still, so showing them costs one
// paint and then no frame at all.
void the_stripes_ask_for_no_frames() {
    Fixture fixture(false);
    require(succeeded(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}")),
            "the model takes control");
    (*fixture.window).set_model_veil(true);
    QuietPainter painter{};
    static_cast<void>((*fixture.window).paint(painter));
    const std::uint64_t passes = (*fixture.window).metrics_snapshot().paint_passes;
    for (int step = 1; step <= 60; ++step) {
        const FrameTime later = (*fixture.pump).now() + std::chrono::milliseconds(33 * step);
        static_cast<void>((*fixture.window).poll_frame_schedule(later));
        require(!(*fixture.window).needs_frame(), "no stripe frame wants a paint");
    }
    require((*fixture.window).next_wake().absent(), "the still stripes ask for no wake");
    require((*fixture.window).metrics_snapshot().paint_passes == passes && (*fixture.window).model_veil_frames() == 0U,
            "two seconds of stripes paint the program window no more");
    (*fixture.window).set_model_veil(false);
}

// Round 4, item 1: the band's four strips meet at the corners; their glint
// paints the strips, never the whole window (it was a full-window paint at
// 30 frames a second).
void the_bands_strips_paint_apart() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("auto.strips.root"));
    Window window(root, Size{400.0, 300.0});
    WindowBandOptions options{};
    options.width = 5.0;
    window.declare_band(options);
    window.perform_layout();
    QuietPainter painter{};
    static_cast<void>(window.paint(painter));
    WindowBandAppearance appearance{};
    appearance.state = WindowBandState::sweeping;
    appearance.rest_colour = stxlib::Optional<Color>::of(Color{38U, 114U, 185U, 255U});
    appearance.lit_colour = stxlib::Optional<Color>::of(Color{255U, 255U, 255U, 255U});
    appearance.frequency = 0.6;
    window.set_band_appearance(appearance);
    const MetricsSnapshot before = window.metrics_snapshot();
    FrameTime now = FrameClock::now();
    for (int step = 0; step < 10; ++step) {
        now += std::chrono::milliseconds(34);
        static_cast<void>(window.poll_frame_schedule(now));
        // The hosts' paint: the pending damage, rectangle by rectangle.
        static_cast<void>(window.paint(painter, std::span<const Rect>{}));
    }
    const MetricsSnapshot after = window.metrics_snapshot();
    require(after.paint_passes > before.paint_passes, "the glint repaints the band");
    require(after.full_window_paints == before.full_window_paints, "no glint frame paints the whole window");
}

// Runs `window`'s schedule from `from` for `span` in 34 ms steps, painting
// the pending damage after each poll as the hosts do; returns the time it
// reached.
FrameTime run_band_frames(Window& window, FrameTime from, std::chrono::milliseconds span) {
    QuietPainter painter{};
    FrameTime now = from;
    const FrameTime end = from + span;
    while (now < end) {
        now += std::chrono::milliseconds(34);
        static_cast<void>(window.poll_frame_schedule(now));
        static_cast<void>(window.paint(painter, std::span<const Rect>{}));
    }
    return now;
}

// MCP inspection must not disturb what it measures: a read's glint (the
// band's sweep) ends after its moment and the window then asks for no wake
// and paints nothing; a run of acts moves the band until the calls finish
// and a moment after, then the same; taking control starts no motion.
void the_glint_ends_and_the_window_rests() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("auto.glint.root"));
    Window window(root, Size{300.0, 200.0});
    window.perform_layout();
    QuietPainter painter{};
    static_cast<void>(window.paint(painter));
    StockPresenter presenter{};
    presenter.window_attached(window);
    ClientIdentity client{};
    client.client_name = "Claude Code";
    presenter.client_changed(client);
    static_cast<void>(window.paint(painter, std::span<const Rect>{}));
    require(!window.band_snapshot().moving, "a connected model's band rests until a read");

    // A read: the glint runs its moment, then rests.
    presenter.activity(window, AutomationActivity::reading);
    require(window.band_snapshot().moving, "a read sets the band moving");
    FrameTime now = run_band_frames(window, FrameClock::now(), std::chrono::milliseconds(2500));
    require(!window.band_snapshot().moving, "the read's glint ends after its moment");
    require(window.next_wake().absent(), "a rested band asks for no wake");
    std::uint64_t passes = window.metrics_snapshot().paint_passes;
    now = run_band_frames(window, now, std::chrono::milliseconds(1000));
    require(window.metrics_snapshot().paint_passes == passes, "after the glint the window paints nothing");

    // Acts: steady until the calls finish, then a moment, then rest.
    presenter.activity(window, AutomationActivity::acting);
    presenter.activity(window, AutomationActivity::reading);
    now = run_band_frames(window, FrameClock::now(), std::chrono::milliseconds(2500));
    require(window.band_snapshot().moving, "the band moves while acts run");
    presenter.calls_finished();
    now = run_band_frames(window, FrameClock::now(), std::chrono::milliseconds(2500));
    require(!window.band_snapshot().moving, "the band rests a moment after the calls finish");
    require(window.next_wake().absent(), "no wake once the acts' motion ends");
    passes = window.metrics_snapshot().paint_passes;
    now = run_band_frames(window, now, std::chrono::milliseconds(1000));
    require(window.metrics_snapshot().paint_passes == passes, "after the acts the window paints nothing");

    // Taking control: the sign changes once, then nothing moves.
    presenter.control_changed(ControlState::model_control, client);
    now = run_band_frames(window, now, std::chrono::milliseconds(500));
    require(!window.band_snapshot().moving && window.next_wake().absent(), "taking control moves no band");
    passes = window.metrics_snapshot().paint_passes;
    static_cast<void>(run_band_frames(window, now, std::chrono::milliseconds(1000)));
    require(window.metrics_snapshot().paint_passes == passes, "a window under control paints nothing while idle");
    presenter.control_changed(ControlState::user_control, client);
    presenter.disconnected();
    presenter.window_detached(window);
}

// MCP diagnostics: inspect's versions, frame and parts sections serve
// where the build or the launch allows, name what they read, and only
// read: the window paints nothing more and asks for no frame because of
// them. Where neither allows, each says the diagnostics are off.
void diagnostics_read_without_disturbing() {
    Fixture fixture(false);
    set_automation_diagnostics_opted_in(true);
    require(automation_diagnostics_served(), "an opt-in serves the diagnostics");
    const bool wanted_frame = (*fixture.window).needs_frame();
    const std::uint64_t passes = (*fixture.window).metrics_snapshot().paint_passes;
    const std::string versions = success_text(fixture.call("inspect", "{\"what\":[\"versions\"]}"));
    require(contains(versions, "GUI.Forms ") && contains(versions, "stx ") && contains(versions, "build "),
            "versions names GUI.Forms, the stx commit and the build");
    const std::string frame = success_text(fixture.call("inspect", "{\"what\":[\"frame\"]}"));
    require(contains(frame, "meter: ") && contains(frame, "last frame: route ") && contains(frame, "engines: ") &&
                contains(frame, "raster cache"),
            "frame gives the meter, the last frame's route, the engines and the cache");
    const std::string parts =
        success_text(fixture.call("inspect", "{\"target\":\"auto.press\",\"what\":[\"parts\"]}"));
    require(contains(parts, "[auto.press]") && (contains(parts, "drawn by ") || contains(parts, "no part painted")),
            "parts names the target and what drew each part, or that none is recorded");
    const std::string untargeted = success_text(fixture.call("inspect", "{\"what\":[\"parts\"]}"));
    require(contains(untargeted, "name a target"), "parts without a target asks for one");
    require((*fixture.window).metrics_snapshot().paint_passes == passes, "inspection paints nothing");
    require((*fixture.window).needs_frame() == wanted_frame, "inspection asks for no frame");
    set_automation_diagnostics_opted_in(false);
    const std::string closed = success_text(fixture.call("inspect", "{\"what\":[\"versions\"]}"));
    if (automation_diagnostics_built_in()) {
        require(contains(closed, "GUI.Forms "), "a debug build serves the diagnostics without an opt-in");
    } else {
        require(contains(closed, "diagnostics are off"), "a release build without an opt-in says they are off");
    }
}

// Round 4, item 2: an idle wait returns while the sign moves (the band's
// glint, the stripes).
void an_idle_wait_returns_while_the_sign_moves() {
    Fixture fixture(false);
    WindowBandOptions options{};
    options.width = 5.0;
    (*fixture.window).declare_band(options);
    require(succeeded(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}")),
            "the model takes control");
    WindowBandAppearance appearance{};
    appearance.state = WindowBandState::sweeping;
    appearance.frequency = 0.6;
    (*fixture.window).set_band_appearance(appearance);
    (*fixture.window).set_model_veil(true);
    const FrameTime started = (*fixture.pump).now();
    const ToolReply waited = fixture.call("wait", "{\"until\":\"idle\",\"timeout_ms\":2000}");
    require(succeeded(waited) && (*fixture.pump).now() - started < std::chrono::milliseconds(500),
            "the wait for idle returns at once although the band sweeps");
    (*fixture.window).set_model_veil(false);
}

// A timer that ticks for as long as it is scheduled.
struct Ticks final {
    std::uint64_t* count{};
    void operator()(FrameTime) const { ++*count; }
};

// The context of busy_draw_tool: the window's timer it leaves running.
struct BusyDraw final {
    FrameRequestToken timer{};
    std::uint64_t ticks{};
};

// A drawing tool that leaves its window busy: a timer every 20 ms.
void busy_draw_tool(void* context, const ModelToolCall& call, ModelToolReply& reply) {
    BusyDraw& busy = *static_cast<BusyDraw*>(context);
    if (call.window != nullptr && (*call.window).root()) {
        busy.timer = (*call.window).schedule_ui_timer(*(*call.window).root(), std::chrono::milliseconds(20),
                                                       FrameClock::now() + std::chrono::milliseconds(20),
                                                       Ticks{&busy.ticks});
    }
    static_cast<void>(reply.text("drew", 4U));
}

// Round 4, item 3: a program tool whose reply is complete returns at once,
// whatever the window goes on doing (plan_paint_draw timed out).
void a_program_tool_returns_without_waiting() {
    Fixture fixture(false);
    require(succeeded(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}")),
            "the model takes control");
    BusyDraw busy{};
    ModelToolSpec draw{};
    draw.name = "test_busy_draw";
    draw.description = "Draws and leaves a timer running.";
    draw.access = ModelToolAccess::acting;
    draw.settles = true;
    require(register_model_tool(draw, &busy_draw_tool, &busy) == ModelToolRegistration::added, "a settling tool");
    const FrameTime started = (*fixture.pump).now();
    const ToolReply drawn = fixture.call("test_busy_draw", "{}");
    const std::string text = success_text(drawn);
    require(succeeded(drawn) && contains(text, "drew") && !contains(text, "still busy"),
            "the drawing replies with its text and never as still busy");
    require((*fixture.pump).now() - started <= std::chrono::milliseconds(150),
            "the drawing returns within the program tool's short settle");
    busy.timer.disconnect();
    require(unregister_model_tool("test_busy_draw"), "the tool is withdrawn");
}

// Round 4, item 5: activating the window offers no take-back (Alt-Tab and
// Cmd-Tab did); a click or key aimed at the content does.
void activation_offers_no_take_back() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("auto.activate.root"));
    const std::shared_ptr<Button> button = make_control<Button>(StableId("auto.activate.button"), "Go");
    (*button).set_requested_bounds(Rect{20.0, 20.0, 100.0, 28.0});
    (*root).add_child(button);
    Window window(root, Size{300.0, 200.0});
    WindowBandOptions options{};
    options.width = 5.0;
    window.declare_band(options);
    window.perform_layout();
    host::HeadlessHost window_host(window);
    require(window_host.dispatch(HostAttachEvent{{300.0, 200.0}, 1.0}, 500U).accepted(), "the host attaches");
    TestPresenter presenter{};
    AutomationControl control(ControlSettings{}, &presenter);
    AutomationCore core(control);
    require(core.attach_window(window, "auto.activate.window"), "the window joins the automation");
    WindowPump pump(window, control, presenter);
    require(succeeded(core.run("act", "{\"action\":\"press\",\"target\":\"auto.activate.button\"}", pump)),
            "the model takes control");
    std::uint64_t at = 1000U;
    KeyEvent meta{};
    meta.action = KeyAction::down;
    meta.physical_key = PhysicalKey::left_meta;
    static_cast<void>(window_host.dispatch(meta, at++));
    KeyEvent alt{};
    alt.action = KeyAction::down;
    alt.physical_key = PhysicalKey::left_alt;
    static_cast<void>(window_host.dispatch(alt, at++));
    KeyEvent switcher{};
    switcher.action = KeyAction::down;
    switcher.physical_key = PhysicalKey::tab;
    switcher.modifiers = Modifier::alt;
    static_cast<void>(window_host.dispatch(switcher, at++));
    PointerEvent on_band{};
    on_band.action = PointerAction::down;
    on_band.button = PointerButton::primary;
    on_band.position = Point{150.0, 1.0};
    on_band.click_count = 1U;
    static_cast<void>(window_host.dispatch(on_band, at++));
    PointerEvent released = on_band;
    released.action = PointerAction::up;
    static_cast<void>(window_host.dispatch(released, at++));
    static_cast<void>(window.drain_posted_work());
    require(presenter.take_back_offers == 0U,
            "a modifier alone, a switcher's chord and a press on the band offer no take-back");
    require(control.state() == ControlState::model_control, "the model still holds control");
    KeyEvent letter{};
    letter.action = KeyAction::down;
    letter.physical_key = PhysicalKey::a;
    static_cast<void>(window_host.dispatch(letter, at++));
    static_cast<void>(window.drain_posted_work());
    require(presenter.take_back_offers == 1U, "a key aimed at the content offers it");
}

// Round 4, item 4, under round 5's UCI model: one question for the
// program. An allowed take holds, an idle return included; release_control
// or a take-back asks again; a core session starting over (after a
// disconnect) asks again.
void one_question_for_the_program() {
    Fixture fixture(false);
    fixture.control.grant_session_consent();
    require(succeeded(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}")) &&
                fixture.presenter.takes == 0U && fixture.control.state() == ControlState::model_control,
            "with consent given the first act takes control with no countdown");
    require(succeeded(fixture.call("release_control", "{}")), "the model releases control");
    require(succeeded(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}")) &&
                fixture.presenter.takes == 1U,
            "after release_control a new act asks (the countdown)");
    fixture.control.tick((*fixture.pump).now() + std::chrono::seconds(31));
    require(fixture.control.state() == ControlState::user_control, "control returns after the grace period");
    require(succeeded(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}")) &&
                fixture.presenter.takes == 1U && fixture.control.state() == ControlState::model_control,
            "an idle return asks nothing more");
    fixture.control.user_took_back();
    require(!fixture.control.session_consent(), "the user's take-back ends the consent");
    fixture.control.grant_session_consent();
    fixture.control.begin_session((*fixture.pump).now());
    require(!fixture.control.session_consent(), "starting over after a disconnect asks again");
}

// Round 4, item 7: while a model holds control no tooltip shows; one that
// shows closes at once; they come back on release.
void tooltips_rest_while_a_model_holds_control() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("auto.tips.root"));
    const std::shared_ptr<Button> button = make_control<Button>(StableId("auto.tips.button"), "Go");
    (*button).set_requested_bounds(Rect{20.0, 20.0, 100.0, 28.0});
    (*button).tool_tip_text = "Goes";
    (*root).add_child(button);
    Window window(root, Size{300.0, 200.0});
    window.perform_layout();
    window.show_tool_tip(button);
    const bool shown_before = window.tool_tip_visible();
    StockPresenter presenter{};
    presenter.window_attached(window);
    ClientIdentity client{};
    client.client_name = "Claude Code";
    presenter.client_changed(client);
    require(!window.tool_tip_visible() || shown_before, "connecting shows no tag line");
    presenter.control_changed(ControlState::model_control, client);
    require(!window.tool_tip_visible() && !window.tool_tips_shown(),
            "taking control closes the tooltip and holds them all");
    window.show_tool_tip(button);
    require(!window.tool_tip_visible(), "not even the program's own shows under control");
    require(window.tool_tip_target() == nullptr, "no tooltip waits");
    presenter.control_changed(ControlState::user_control, client);
    require(window.tool_tips_shown(), "the tooltips resume on release");
    presenter.disconnected();
    presenter.window_detached(window);
}

// Round 4, the close bug, under round 5's UCI model: when the last
// connection closes, the model's question scope closes (the save question
// was answered Cancel for a model that was gone), so the program is the
// user's to close; control stays the program's, and the next connection's
// act runs as the last one's would. Stdin's end (the hard disconnect)
// returns control as well.
void the_last_connection_closing_leaves_the_program_closable() {
    Fixture fixture(false);
    require(succeeded(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}")),
            "the model takes control");
    gui_forms::detail::begin_model_questions(77U, gui_forms::detail::ModelQuestionAnswer::none);
    fixture.core.drop_model_work();
    HostDialogRequest question{};
    question.request_id = 9U;
    HostMessageDialogRequest message{};
    message.title = "Save changes?";
    message.buttons = HostMessageButtons::yes_no_cancel;
    question.payload = message;
    HostDialogResult answered{};
    require(!gui_forms::detail::model_questions_open() &&
                !gui_forms::detail::answer_model_question(question, answered),
            "after the last connection closes the program's save question is the user's");
    require(fixture.control.state() == ControlState::model_control && !fixture.core.session_ended(),
            "control stays the program's: nothing ended");
    const std::size_t takes = fixture.presenter.takes;
    require(succeeded(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.press\"}")) &&
                fixture.presenter.takes == takes,
            "the next connection's act runs with no new question");
    gui_forms::detail::begin_model_questions(78U, gui_forms::detail::ModelQuestionAnswer::none);
    fixture.core.hard_disconnect();
    require(!gui_forms::detail::model_questions_open() && fixture.control.state() == ControlState::user_control,
            "stdin's end leaves the questions the user's and control with the user");
}

// ---- the MCP dialogs design (Part B of the IPC and MCP dialogs study) ----------------

// The id of the first field of `kind` in a dialogs reply, empty for none.
std::string first_field_id(const std::string& json, std::string_view kind) {
    const std::string marker = "\"kind\":\"" + std::string(kind) + "\"";
    const std::size_t at = json.find(marker);
    if (at == std::string::npos) return std::string{};
    const std::string_view lead = "{\"id\":\"";
    const std::size_t start = json.rfind(lead, at);
    if (start == std::string::npos) return std::string{};
    const std::size_t first = start + lead.size();
    const std::size_t end = json.find('"', first);
    if (end == std::string::npos) return std::string{};
    return json.substr(first, end - first);
}

// One dialog of the stock set, opened over `owner` by a model's press.
class StockOpener {
public:
    virtual ~StockOpener() = default;
    virtual void open(const Control::Ptr& owner) = 0;
    [[nodiscard]] virtual bool is_open() const = 0;
    [[nodiscard]] virtual const char* name() const noexcept = 0;
    // The button the generic answer presses: cancel, or accept for a
    // dialog whose only way out is its default button.
    [[nodiscard]] virtual const char* answer() const noexcept { return "cancel"; }
};

class OpenStock final {
public:
    OpenStock(StockOpener& opener, Control::Ptr owner) noexcept : opener_(&opener), owner_(std::move(owner)) {}
    void operator()(ButtonBase&) const { (*opener_).open(owner_); }

private:
    StockOpener* opener_;
    Control::Ptr owner_;
};

class CloseLayer final {
public:
    explicit CloseLayer(ModalLayer& layer) noexcept : layer_(&layer) {}
    void operator()(ButtonBase&) const { static_cast<void>((*layer_).close(DialogResult::cancel)); }

private:
    ModalLayer* layer_;
};

// A modal layer whose content is a name field, OK (default) and Cancel.
class LayerOpener final : public StockOpener {
public:
    LayerOpener()
        : layer_(make_control<ModalLayer>(StableId("auto.stock.layer"))),
          content_(make_control<Panel>(StableId("auto.stock.layer.content"))),
          name_(make_control<TextBox>(StableId("auto.stock.layer.name"), "Untitled")),
          ok_(make_control<Button>(StableId("auto.stock.layer.ok"), "OK")),
          cancel_(make_control<Button>(StableId("auto.stock.layer.cancel"), "Cancel")) {
        (*content_).set_requested_bounds(Rect{0.0, 0.0, 240.0, 140.0});
        (*name_).set_requested_bounds(Rect{10.0, 10.0, 200.0, 28.0});
        (*ok_).set_requested_bounds(Rect{40.0, 90.0, 80.0, 28.0});
        (*cancel_).set_requested_bounds(Rect{130.0, 90.0, 80.0, 28.0});
        (*ok_).default_button = true;
        (*cancel_).dialog_result = DialogResult::cancel;
        (*content_).add_child(name_);
        (*content_).add_child(ok_);
        (*content_).add_child(cancel_);
        cancelled_ = (*cancel_).clicked().subscribe(CloseLayer(*layer_));
    }
    void open(const Control::Ptr& owner) override { static_cast<void>((*layer_).show(owner, content_)); }
    [[nodiscard]] bool is_open() const override { return (*layer_).is_shown(); }
    [[nodiscard]] const char* name() const noexcept override { return "a modal layer"; }

private:
    std::shared_ptr<ModalLayer> layer_;
    std::shared_ptr<Panel> content_;
    std::shared_ptr<TextBox> name_;
    std::shared_ptr<Button> ok_;
    std::shared_ptr<Button> cancel_;
    SubscriptionToken cancelled_{};
};

class TaskOpener final : public StockOpener {
public:
    TaskOpener() : dialog_(make_control<TaskDialog>(StableId("auto.stock.task"))) {
        TaskDialogPage page{};
        page.caption = "Export";
        page.text = "Export the evidence?";
        page.buttons.push_back(TaskDialogButton{"ok", "OK", TaskDialogStandardButton::ok});
        page.buttons.push_back(TaskDialogButton{"cancel", "Cancel", TaskDialogStandardButton::cancel});
        page.allow_cancel = true;
        (*dialog_).set_page(std::move(page));
    }
    void open(const Control::Ptr& owner) override { static_cast<void>((*dialog_).show(owner)); }
    [[nodiscard]] bool is_open() const override { return (*dialog_).shown(); }
    [[nodiscard]] const char* name() const noexcept override { return "a task dialog"; }

private:
    std::shared_ptr<TaskDialog> dialog_;
};

class InputOpener final : public StockOpener {
public:
    void open(const Control::Ptr& owner) override {
        InputBoxRequest request{};
        request.title = "New folder";
        request.prompt = "Name the new folder";
        request.default_response = "New folder";
        dialog_ = show_input_box(owner, request, StableId("auto.stock.input"));
    }
    [[nodiscard]] bool is_open() const override { return dialog_ != nullptr && (*dialog_).shown(); }
    [[nodiscard]] const char* name() const noexcept override { return "an input box"; }
    // The answer the closed box gave.
    [[nodiscard]] InputBoxResult result() const {
        if (dialog_ == nullptr) return InputBoxResult{};
        const stxlib::Optional<TaskDialogResult>& closed = (*dialog_).result();
        const TaskDialogResult* const value = closed.value();
        if (value == nullptr) return InputBoxResult{};
        return input_box_result(*value);
    }

private:
    std::shared_ptr<TaskDialog> dialog_{};
};

class FontOpener final : public StockOpener {
public:
    FontOpener() : dialog_(make_control<FontDialog>(StableId("auto.stock.font"))) {}
    void open(const Control::Ptr& owner) override { static_cast<void>((*dialog_).show(owner)); }
    [[nodiscard]] bool is_open() const override { return (*dialog_).is_open(); }
    [[nodiscard]] const char* name() const noexcept override { return "a font dialog"; }

private:
    std::shared_ptr<FontDialog> dialog_;
};

class AboutOpener final : public StockOpener {
public:
    AboutOpener() {
        AboutInfo info{};
        info.caption = "About";
        info.product = "Automation tests";
        info.version = "1";
        dialog_ = std::make_shared<AboutDialog>(StableId("auto.stock.about"), std::move(info));
    }
    void open(const Control::Ptr& owner) override { static_cast<void>((*dialog_).show(owner)); }
    [[nodiscard]] bool is_open() const override { return (*dialog_).shown(); }
    [[nodiscard]] const char* name() const noexcept override { return "an about dialog"; }
    [[nodiscard]] const char* answer() const noexcept override { return "accept"; }

private:
    std::shared_ptr<AboutDialog> dialog_{};
};

class ExceptionOpener final : public StockOpener {
public:
    ExceptionOpener() {
        ThreadExceptionReport report{};
        report.caption = "Automation tests";
        report.message = "A handler failed.";
        report.warning = true;
        dialog_ = std::make_shared<ThreadExceptionDialog>(StableId("auto.stock.exception"), std::move(report));
    }
    void open(const Control::Ptr& owner) override { static_cast<void>((*dialog_).show(owner)); }
    [[nodiscard]] bool is_open() const override { return (*dialog_).shown(); }
    [[nodiscard]] const char* name() const noexcept override { return "a thread exception dialog"; }
    // Continue, its default: the program goes on.
    [[nodiscard]] const char* answer() const noexcept override { return "accept"; }

private:
    std::shared_ptr<ThreadExceptionDialog> dialog_{};
};

// Opens `opener` from a model's press in a fresh fixture; false, saying
// why, when the press did not open it as the model's dialog.
bool open_as_model(Fixture& fixture, StockOpener& opener, std::shared_ptr<Button>& button, SubscriptionToken& token) {
    button = make_control<Button>(StableId("auto.stock.open"), "Open...");
    (*button).set_requested_bounds(Rect{220.0, 10.0, 90.0, 28.0});
    (*fixture.root).add_child(button);
    (*fixture.window).perform_layout();
    token = (*button).clicked().subscribe(OpenStock(opener, button));
    const std::string pressed = success_text(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.stock.open\"}"));
    if (!opener.is_open() || !contains(pressed, "a dialog opened")) {
        std::cerr << opener.name() << ": " << pressed << '\n';
        return false;
    }
    return true;
}

// The class test (owner, 2026-12-05: tests hunt classes): every dialog of
// the stock set, opened by a model's act, is listed by dialogs as the
// model's with its buttons, and answered by dialog_answer.
void every_stock_dialog_is_listed_and_answered() {
    LayerOpener layer{};
    TaskOpener task{};
    InputOpener input{};
    FontOpener font{};
    AboutOpener about{};
    ExceptionOpener exception{};
    StockOpener* const openers[] = {&layer, &task, &input, &font, &about, &exception};
    for (StockOpener* const opener : openers) {
        Fixture fixture(false);
        std::shared_ptr<Button> button{};
        SubscriptionToken token{};
        require(open_as_model(fixture, *opener, button, token), "a model's press opens the stock dialog");
        const std::string listed = success_text(fixture.call("dialogs", "{}"));
        if (!contains(listed, "\"owner\":\"model\"") || !contains(listed, "\"buttons\":[{")) {
            std::cerr << (*opener).name() << ": " << listed << '\n';
        }
        require(contains(listed, "\"owner\":\"model\"") && contains(listed, "\"answerable\":true") &&
                    contains(listed, "\"buttons\":[{") && contains(listed, "\"schema\":{"),
                "dialogs lists the stock dialog as the model's form, with its buttons");
        const ToolReply answered =
            fixture.call("dialog_answer", "{\"button\":\"" + std::string((*opener).answer()) + "\"}");
        if (!succeeded(answered) || (*opener).is_open()) {
            std::cerr << (*opener).name() << ": " << failure_text(answered) << success_text(answered) << '\n';
        }
        require(succeeded(answered) && !(*opener).is_open(), "dialog_answer answers the stock dialog");
        require(contains(success_text(fixture.call("dialogs", "{}")), "\"dialogs\":[]"), "no dialog is left open");
    }
    // A field set and the form accepted in one call.
    Fixture fixture(false);
    InputOpener named{};
    std::shared_ptr<Button> button{};
    SubscriptionToken token{};
    require(open_as_model(fixture, named, button, token), "the input box opens");
    const std::string listed = success_text(fixture.call("dialogs", "{}"));
    const std::string field = first_field_id(listed, "text");
    require(!field.empty(), "the input box's field is a text field of its form");
    const ToolReply accepted =
        fixture.call("dialog_answer", "{\"fields\":{\"" + field + "\":\"Reports\"},\"button\":\"accept\"}");
    require(succeeded(accepted) && !named.is_open(), "the field is set and the form accepted in one call");
    const InputBoxResult result = named.result();
    require(result.accepted && result.text == "Reports", "the program reads the model's answer as the user's");
    require(failed_with(fixture.call("dialog_answer", "{}"), ToolError::not_found), "no dialog is left to answer");
}

// A program window shown modally by the model's press: its form is read
// and answered (M1 (b)), as any dialog the model opened.
void a_modal_window_the_model_opened_is_answered() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("auto.mw.root"));
    const std::shared_ptr<Button> open = make_control<Button>(StableId("auto.mw.open"), "Resize...");
    (*open).set_requested_bounds(Rect{10.0, 10.0, 80.0, 28.0});
    (*root).add_child(open);
    Window window(root, Size{300.0, 200.0});
    window.perform_layout();
    host::HeadlessHost window_host(window);
    const std::shared_ptr<Panel> dialog_root = make_control<Panel>(StableId("auto.mw.dialog"));
    const std::shared_ptr<Button> ok = make_control<Button>(StableId("auto.mw.ok"), "OK");
    (*ok).set_requested_bounds(Rect{10.0, 10.0, 80.0, 28.0});
    (*ok).default_button = true;
    (*dialog_root).add_child(ok);
    Window dialog(dialog_root, Size{200.0, 120.0});
    dialog.perform_layout();
    host::HeadlessHost dialog_host(dialog);
    require(window_host.dispatch(HostAttachEvent{{300.0, 200.0}, 1.0}, 500U).accepted() &&
                dialog_host.dispatch(HostAttachEvent{{200.0, 120.0}, 1.0}, 500U).accepted(),
            "the hosts attach");
    std::uint64_t submits = 0U;
    SubscriptionToken submitted =
        (*ok).clicked().subscribe(callbacks::IncrementCounter<std::uint64_t, ButtonBase&>(submits));
    SubscriptionToken opened = (*open).clicked().subscribe(ShowModally(dialog));
    TestPresenter presenter{};
    ControlSettings settings{};
    settings.ai_led = true;
    AutomationControl control(settings, &presenter);
    AutomationCore core(control);
    require(core.attach_window(window, "auto.mw.window"), "the owner joins");
    require(core.attach_window(dialog, "auto.mw.dialog.window"), "the dialog's window joins");
    WindowPump pump(window, control, presenter);
    control.begin_ai_led(pump.now());
    require(contains(success_text(core.run("act", "{\"action\":\"press\",\"target\":\"auto.mw.open\"}", pump)),
                     "a dialog opened: [auto.mw.dialog.window]"),
            "the press opens the modal window");
    const std::string listed = success_text(core.run("dialogs", "{}", pump));
    require(contains(listed, "\"id\":\"auto.mw.dialog.window\"") && contains(listed, "\"kind\":\"window\"") &&
                contains(listed, "\"owner\":\"model\"") && contains(listed, "\"role\":\"accept\""),
            "dialogs reads the modal window as the model's, its OK as accept");
    WindowPump dialog_pump(dialog, control, presenter);
    require(succeeded(core.run("dialog_answer", "{\"dialog\":\"auto.mw.dialog.window\"}", dialog_pump)) &&
                submits == 1U,
            "dialog_answer presses the modal window's accept button");
    gui_forms::detail::note_shown_modally(dialog, false);
}

// A host dialog result's outcome, whatever its kind.
HostDialogOutcome outcome_of(const HostDialogResult& result) {
    if (const HostMessageDialogResult* const message = std::get_if<HostMessageDialogResult>(&result.payload)) {
        return (*message).outcome;
    }
    if (const HostPathDialogResult* const path = std::get_if<HostPathDialogResult>(&result.payload)) {
        return (*path).outcome;
    }
    if (const HostColorDialogResult* const color = std::get_if<HostColorDialogResult>(&result.payload)) {
        return (*color).outcome;
    }
    return HostDialogOutcome::cancelled;
}

// The program's code under a model's press: shows a host dialog and keeps
// what it answered.
struct HostAsk final {
    HostServices* services{};
    HostDialogRequest request{};
    HostDialogResult* result{};
    std::uint64_t* asked{};
};

class AskHost final {
public:
    explicit AskHost(HostAsk& ask) noexcept : ask_(&ask) {}
    void operator()(ButtonBase&) const {
        ++*(*ask_).asked;
        *(*ask_).result = (*(*ask_).services).show_dialog((*ask_).request);
    }

private:
    HostAsk* ask_;
};

// A model's calls made while the program waits on a virtual dialog: the
// headless host's nested turns, one call a turn.
struct NestedCalls final {
    AutomationCore* core{};
    AutomationPump* pump{};
    std::vector<std::string> tools{};
    std::vector<std::string> arguments{};
    std::vector<std::string> replies{};
    std::vector<bool> succeeded{};
    std::size_t next{};
};

class NestedCall final {
public:
    explicit NestedCall(NestedCalls& calls) noexcept : calls_(&calls) {}
    bool operator()() const {
        NestedCalls& calls = *calls_;
        if (calls.next >= calls.tools.size()) return false;
        const std::size_t index = calls.next;
        ++calls.next;
        const ToolReply reply = (*calls.core).run(calls.tools[index], calls.arguments[index], *calls.pump);
        calls.succeeded.push_back(reply.success_value() != nullptr);
        calls.replies.push_back(success_text(reply) + failure_text(reply));
        return true;
    }

private:
    NestedCalls* calls_;
};

// A window, its headless host and a core, with a button whose press asks
// the host a dialog.
struct HostDialogRig final {
    std::shared_ptr<Panel> root{make_control<Panel>(StableId("auto.host.root"))};
    std::shared_ptr<Button> ask{make_control<Button>(StableId("auto.host.ask"), "Open...")};
    std::unique_ptr<Window> window{};
    std::unique_ptr<host::HeadlessHost> host{};
    TestPresenter presenter{};
    AutomationControl control{ControlSettings{}, &presenter};
    AutomationCore core{control};
    std::unique_ptr<WindowPump> pump{};
    HostDialogResult result{};
    std::uint64_t asked{};
    HostAsk question{};
    SubscriptionToken pressed{};
    NestedCalls nested{};

    HostDialogRig(bool allow, HostDialogRequest request) {
        presenter.allow = allow;
        (*ask).set_requested_bounds(Rect{10.0, 10.0, 100.0, 28.0});
        (*root).add_child(ask);
        window = std::make_unique<Window>(root, Size{320.0, 200.0});
        (*window).perform_layout();
        host = std::make_unique<host::HeadlessHost>(*window);
        require((*host).dispatch(HostAttachEvent{{320.0, 200.0}, 1.0}, 500U).accepted(), "the host attaches");
        require(core.attach_window(*window, "auto.host.window"), "the window joins the automation");
        pump = std::make_unique<WindowPump>(*window, control, presenter);
        question.services = &(*host).services();
        question.request = std::move(request);
        question.result = &result;
        question.asked = &asked;
        pressed = (*ask).clicked().subscribe(AskHost(question));
        nested.core = &core;
        nested.pump = pump.get();
        (*host).headless_services().set_nested_turn(NestedCall(nested));
    }

    void then_call(std::string tool, std::string arguments) {
        nested.tools.push_back(std::move(tool));
        nested.arguments.push_back(std::move(arguments));
    }

    ToolReply press(std::string arguments = "{\"action\":\"press\",\"target\":\"auto.host.ask\"}") {
        ToolReply reply = core.run("act", std::move(arguments), *pump);
        return reply;
    }
};

HostDialogRequest message_request() {
    HostMessageDialogRequest message{};
    message.title = "Replace the layer?";
    message.message = "The layer has changes.";
    message.buttons = HostMessageButtons::yes_no_cancel;
    message.default_choice = HostDialogChoice::yes;
    return HostDialogRequest{21U, "auto.host.window", std::move(message)};
}

HostDialogRequest open_request(const std::string& folder) {
    HostOpenFileDialogRequest open{};
    open.title = "Open";
    open.initial_directory = folder;
    open.check_file_exists = false;
    return HostDialogRequest{22U, "auto.host.window", std::move(open)};
}

HostDialogRequest save_request(const std::string& folder) {
    HostSaveFileDialogRequest save{};
    save.title = "Save As";
    save.initial_directory = folder;
    save.confirm_overwrite = true;
    return HostDialogRequest{23U, "auto.host.window", std::move(save)};
}

HostDialogRequest folder_request(const std::string& folder) {
    HostFolderDialogRequest chooser{};
    chooser.title = "Choose a folder";
    chooser.initial_directory = folder;
    return HostDialogRequest{24U, "auto.host.window", std::move(chooser)};
}

HostDialogRequest color_request() {
    HostColorDialogRequest color{};
    color.title = "Colour";
    color.initial_rgba = 0x336699FFU;
    return HostDialogRequest{25U, "auto.host.window", std::move(color)};
}

// The class test for M3: every host dialog kind raised under a model's act
// is never shown, waits as a virtual dialog the model lists and answers,
// and the program reads the model's answer.
void a_host_dialog_under_a_model_becomes_a_virtual_dialog() {
    const std::filesystem::path folder = gui_forms::test_support::make_unique_temporary_directory("gf_mcp_dialogs");
    const std::string inside = folder.string();
    const std::string file = (folder / "notes.txt").string();
    const std::string nested = (folder / "inner").string();
    std::filesystem::create_directory(folder / "inner");
    struct Case final {
        HostDialogRequest request{};
        const char* kind{};
        std::string answer{};
    };
    std::vector<Case> cases{};
    // Each answer names no dialog: dialog_answer takes the newest of the
    // model's.
    cases.push_back(Case{message_request(), "message", "{\"button\":\"no\"}"});
    cases.push_back(Case{open_request(inside), "open_file", "{\"fields\":{\"paths\":[" + json_string(file) + "]}}"});
    cases.push_back(Case{save_request(inside), "save_file", "{\"fields\":{\"path\":" + json_string(file) + "}}"});
    cases.push_back(Case{folder_request(inside), "folder", "{\"fields\":{\"folder\":" + json_string(nested) + "}}"});
    cases.push_back(Case{color_request(), "color", "{\"fields\":{\"color\":\"#112233\"}}"});
    for (Case& entry : cases) {
        HostDialogRig rig(false, entry.request);
        require(succeeded(rig.core.run("act", "{\"action\":\"focus\",\"target\":\"auto.host.ask\"}", *rig.pump)),
                "the model takes control");
        rig.then_call("dialogs", "{}");
        rig.then_call("dialog_answer", entry.answer);
        const ToolReply pressed = rig.press();
        const std::string text = success_text(pressed);
        require(rig.asked == 1U && (*rig.host).headless_services().nested_loops() == 1U,
                "the program's dialog waits in nested turns, never the native panel");
        require(rig.nested.replies.size() == 2U && contains(rig.nested.replies[0], "\"kind\":\"" +
                                                                                     std::string(entry.kind) + "\"") &&
                    contains(rig.nested.replies[0], "\"owner\":\"model\""),
                "dialogs lists the virtual dialog as the model's, with its kind");
        if (!rig.nested.succeeded[1]) std::cerr << entry.kind << ": " << rig.nested.replies[1] << '\n';
        require(rig.nested.succeeded[1], "dialog_answer answers the virtual dialog");
        require(rig.result.status.accepted() && outcome_of(rig.result) == HostDialogOutcome::accepted,
                "the program reads the model's answer as accepted");
        require(succeeded(pressed) && contains(text, "answered with dialog_answer"),
                "the act's reply names the dialog and how it was answered");
    }
    gui_forms::test_support::remove_temporary_directory(folder);
}

// M5 (b): a path outside the file scope is declined, a file replaced
// without overwrite is refused, and overwrite is a destructive act the
// user may refuse; the dialog stays open through each, and Cancel ends it.
void a_destructive_or_outside_answer_is_refused() {
    const std::filesystem::path folder = gui_forms::test_support::make_unique_temporary_directory("gf_mcp_scope");
    const std::filesystem::path outside = gui_forms::test_support::make_unique_temporary_directory("gf_mcp_outside");
    const std::string existing = (folder / "kept.txt").string();
    {
        std::ofstream stream(folder / "kept.txt");
        stream << "kept";
    }
    HostDialogRig rig(false, save_request(folder.string()));
    require(succeeded(rig.core.run("act", "{\"action\":\"focus\",\"target\":\"auto.host.ask\"}", *rig.pump)),
            "the model takes control");
    rig.then_call("dialog_answer", "{\"fields\":{\"path\":" + json_string((outside / "away.txt").string()) + "}}");
    rig.then_call("dialog_answer", "{\"fields\":{\"path\":" + json_string(existing) + "}}");
    rig.then_call("dialog_answer", "{\"fields\":{\"path\":" + json_string(existing) + ",\"overwrite\":true}}");
    rig.then_call("dialog_answer", "{\"button\":\"cancel\"}");
    const ToolReply pressed = rig.press();
    require(rig.nested.replies.size() == 4U, "each answer is a call while the dialog waits");
    require(!rig.nested.succeeded[0] && contains(rig.nested.replies[0], "stays open"),
            "a path outside the scope is declined and the dialog stays open");
    require(!rig.nested.succeeded[1] && contains(rig.nested.replies[1], "overwrite"),
            "replacing a file without overwrite is refused");
    require(!rig.nested.succeeded[2] && rig.presenter.questions == 1U,
            "overwrite asks the launch's destructive question, and Don't Allow refuses it");
    require(rig.nested.succeeded[3] && outcome_of(rig.result) == HostDialogOutcome::cancelled,
            "Cancel answers the dialog");
    require(succeeded(pressed), "the act replies once the program goes on");
    gui_forms::test_support::remove_temporary_directory(folder);
    gui_forms::test_support::remove_temporary_directory(outside);
}

// The study's bug as a class: a program tool's registration can be refused
// (a dotted name), and no refusal passes unseen: each is recorded and the
// windows tool names it; and every built-in tool's name is reserved.
void refused_registrations_are_named() {
    Fixture fixture(false);
    const std::size_t before = model_tool_refusal_count();
    ModelToolSpec dotted{};
    dotted.name = "auto.dotted_tool";
    dotted.description = "A name with a dot, which clients rename.";
    require(register_model_tool(dotted, &echo_tool, nullptr) == ModelToolRegistration::invalid_name,
            "a dotted name is refused");
    require(model_tool_refusal_count() == before + 1U, "the refusal is recorded");
    ModelToolRefusal refusal{};
    require(model_tool_refusal(before, refusal) && std::string_view(refusal.name.data()) == "auto.dotted_tool" &&
                refusal.reason == ModelToolRegistration::invalid_name,
            "the record names the tool and why");
    require(contains(success_text(fixture.call("windows", "{}")), "\"auto.dotted_tool\" was refused (invalid_name)"),
            "windows tells the model of the refused tool");
    std::vector<ToolSpec> specs{};
    fixture.core.fill_tool_specs(specs);
    for (const ToolSpec& spec : specs) {
        require(valid_tool_name(spec.name), "every served tool's name is a valid tool name");
        ModelToolSpec shadow{};
        shadow.name = spec.name.c_str();
        shadow.description = "Shadows a served tool.";
        const ModelToolRegistration shadowed = register_model_tool(shadow, &echo_tool, nullptr);
        if (shadowed == ModelToolRegistration::added) {
            std::cerr << "not reserved: " << spec.name << '\n';
            static_cast<void>(unregister_model_tool(spec.name.c_str()));
        }
        require(shadowed != ModelToolRegistration::added, "no served tool's name can be registered again");
    }
}


// ---- the model's causal path (M6) ---------------------------------------------------------

// Shows a modal layer now: from the act itself, from a post or from a
// timer's tick.
class ShowLayerNow final {
public:
    ShowLayerNow(ModalLayer& layer, Control::Ptr owner, Control::Ptr content) noexcept
        : layer_(&layer), owner_(std::move(owner)), content_(std::move(content)) {}
    void operator()() const {
        if (!(*layer_).is_shown()) static_cast<void>((*layer_).show(owner_, content_));
    }

private:
    ModalLayer* layer_;
    Control::Ptr owner_;
    Control::Ptr content_;
};

// How a program's code under the model's press comes to open its dialog.
enum class Opening : std::uint8_t {
    // In the press's handler: the model's path.
    directly,
    // In work the handler posted: still the model's path.
    by_post,
    // In a timer's tick that runs while the handler waits on its own
    // nested turn: the program's own work, never the model's.
    by_timer,
};

// The press's handler. For by_timer the handler starts a timer and runs the
// window's frame schedule itself (as a nested loop would), so the tick
// fires inside the model's act.
class OpenOnPress final {
public:
    OpenOnPress(Window& window, Timer& timer, ShowLayerNow show, Opening opening) noexcept
        : window_(&window), timer_(&timer), show_(std::move(show)), opening_(opening) {}
    void operator()(ButtonBase&) const {
        switch (opening_) {
        case Opening::directly:
            show_();
            return;
        case Opening::by_post:
            static_cast<void>((*window_).begin_invoke(show_));
            return;
        case Opening::by_timer: {
            const FrameTime now = FrameClock::now();
            (*timer_).start_at(now);
            static_cast<void>((*window_).poll_frame_schedule(now + std::chrono::seconds(1)));
            (*timer_).stop();
            return;
        }
        }
    }

private:
    Window* window_;
    Timer* timer_;
    ShowLayerNow show_;
    Opening opening_;
};

// A host dialog asked at a timer's tick.
class AskOnTick final {
public:
    explicit AskOnTick(HostAsk& ask) noexcept : ask_(&ask) {}
    void operator()() const {
        ++*(*ask_).asked;
        *(*ask_).result = (*(*ask_).services).show_dialog((*ask_).request);
    }

private:
    HostAsk* ask_;
};

class TickOnPress final {
public:
    TickOnPress(Window& window, Timer& timer) noexcept : window_(&window), timer_(&timer) {}
    void operator()(ButtonBase&) const {
        const FrameTime now = FrameClock::now();
        (*timer_).start_at(now);
        static_cast<void>((*window_).poll_frame_schedule(now + std::chrono::seconds(1)));
        (*timer_).stop();
    }

private:
    Window* window_;
    Timer* timer_;
};

// The class test for M6's causal rule: a dialog is the model's only when
// it opens on the model's own path (its act, or work the act posted); one
// a timer opens while the act runs is the program's, the user's to
// answer; and so is a host dialog a timer asks during the act, which is
// shown, never held as a virtual dialog.
void only_the_models_own_path_opens_its_dialogs() {
    const Opening openings[] = {Opening::directly, Opening::by_post, Opening::by_timer};
    for (const Opening opening : openings) {
        Fixture fixture(false);
        Timer timer(*fixture.window, std::chrono::milliseconds(10));
        const std::shared_ptr<ModalLayer> layer = make_control<ModalLayer>(StableId("auto.cause.layer"));
        const std::shared_ptr<Panel> content = make_control<Panel>(StableId("auto.cause.content"));
        (*content).set_requested_bounds(Rect{0.0, 0.0, 200.0, 120.0});
        const std::shared_ptr<Button> ok = make_control<Button>(StableId("auto.cause.ok"), "OK");
        (*ok).set_requested_bounds(Rect{60.0, 80.0, 80.0, 28.0});
        (*ok).default_button = true;
        (*content).add_child(ok);
        const std::shared_ptr<Button> open = make_control<Button>(StableId("auto.cause.open"), "Open...");
        (*open).set_requested_bounds(Rect{220.0, 10.0, 90.0, 28.0});
        (*fixture.root).add_child(open);
        (*fixture.window).perform_layout();
        SubscriptionToken ticked = timer.tick().subscribe(ShowLayerNow(*layer, open, content));
        SubscriptionToken pressed = (*open).clicked().subscribe(
            OpenOnPress(*fixture.window, timer, ShowLayerNow(*layer, open, content), opening));
        const std::string reply =
            success_text(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.cause.open\"}"));
        require((*layer).is_shown(), "the press leads to the dialog opening during the model's call");
        const std::string listed = success_text(fixture.call("dialogs", "{}"));
        if (opening == Opening::by_timer) {
            require(contains(listed, "\"owner\":\"user\"") && !contains(listed, "\"owner\":\"model\""),
                    "a dialog a timer opened inside the act is the program's, the user's to answer");
            require(contains(reply, "opened it on its own"), "the act's reply says the program opened it");
            require(failed_with(fixture.call("dialog_answer", "{}"), ToolError::not_found) &&
                        failed_with(fixture.call("act", "{\"action\":\"press\",\"target\":\"auto.cause.ok\"}"),
                                    ToolError::dialog_open),
                    "the model can neither answer nor press in the program's dialog");
            static_cast<void>((*layer).close(DialogResult::cancel));
        } else {
            if (!contains(listed, "\"owner\":\"model\"")) std::cerr << "opening " << static_cast<int>(opening)
                                                                       << ": " << listed << '\n';
            require(contains(listed, "\"owner\":\"model\""), "a dialog opened on the model's path is the model's");
            require(succeeded(fixture.call("dialog_answer", "{\"button\":\"accept\"}")),
                    "the model answers the dialog its act opened");
        }
    }

    // A host dialog a timer asks during the act: the program's, so it is
    // shown (the headless host answers it), never a virtual dialog.
    HostDialogRig rig(false, message_request());
    require(succeeded(rig.core.run("act", "{\"action\":\"focus\",\"target\":\"auto.host.ask\"}", *rig.pump)),
            "the model takes control");
    rig.pressed.disconnect();
    Timer timer(*rig.window, std::chrono::milliseconds(10));
    SubscriptionToken ticked = timer.tick().subscribe(AskOnTick(rig.question));
    SubscriptionToken pressed = (*rig.ask).clicked().subscribe(TickOnPress(*rig.window, timer));
    rig.then_call("dialogs", "{}");
    const ToolReply reply = rig.press();
    require(rig.asked == 1U && (*rig.host).headless_services().nested_loops() == 0U && rig.nested.replies.empty() &&
                contains((*rig.host).headless_services().dialog_trace(), "dialog=message"),
            "a timer's host dialog is shown as the program's, never held for the model");
    require(succeeded(reply) && !contains(success_text(reply), "answered with dialog_answer"),
            "the act's reply claims no answer for the program's dialog");
}

} // namespace

// MCP keys are the user's keys. The class hunted: a model's input that
// takes another path than the user's, so focus, its modality or the focus
// ring differ from what the same keys from the keyboard give. Two like
// windows, each with its own host: one gets the user's keys through its
// session (all of them first: a model in control holds the user's input in
// every window), the other the same chords through the keyboard tool; after
// each chord the focused control, the window's focus cue and the ring agree.
// A primary click hides the cue in both; act focus with origin keyboard or
// pointer then gives the cue the user's Tab or click gives.
struct KeyWindow final {
    std::string prefix;
    std::shared_ptr<Panel> root;
    std::unique_ptr<Window> window;
    std::unique_ptr<host::HeadlessHost> host;
};

KeyWindow key_window(const std::string& prefix) {
    KeyWindow made{prefix, make_control<Panel>(StableId(prefix + ".root")), nullptr, nullptr};
    const std::shared_ptr<Button> first = make_control<Button>(StableId(prefix + ".first"), "First");
    (*first).set_requested_bounds(Rect{40.0, 40.0, 100.0, 28.0});
    const std::shared_ptr<TextBox> field = make_control<TextBox>(StableId(prefix + ".field"), "text");
    (*field).set_requested_bounds(Rect{40.0, 90.0, 160.0, 28.0});
    const std::shared_ptr<Button> last = make_control<Button>(StableId(prefix + ".last"), "Last");
    (*last).set_requested_bounds(Rect{40.0, 140.0, 100.0, 28.0});
    (*made.root).add_child(first);
    (*made.root).add_child(field);
    (*made.root).add_child(last);
    made.window = std::make_unique<Window>(made.root, Size{320.0, 220.0});
    (*made.window).perform_layout();
    made.host = std::make_unique<host::HeadlessHost>(*made.window);
    require((*made.host).dispatch(HostAttachEvent{{320.0, 220.0}, 1.0}, 100U).accepted(), "the host attaches");
    (*made.window).set_active(true);
    (*made.window).perform_layout();
    return made;
}

// The window's focus as the user would see it: which control (by its name
// after the window's prefix), whether the cue shows, and the ring's line
// relative to the window.
struct SeenFocus final {
    std::string control;
    bool cue{};
    Rect ring{};
};

SeenFocus seen_focus(KeyWindow& made) {
    Window& window = *made.window;
    static_cast<void>(window.drain_posted_work());
    window.perform_layout();
    gui_forms::detail::SurfaceFrameAccess::refresh_focus_ring(window);
    SeenFocus seen{};
    const Control::Ptr focused = window.focused_control();
    if (focused) {
        const std::string id((*focused).stable_id().value());
        seen.control = id.rfind(made.prefix, 0U) == 0U ? id.substr(made.prefix.size()) : id;
    }
    seen.cue = window.focus_cue_visible();
    seen.ring = gui_forms::detail::SurfaceAutomationAccess::shown_focus_ring(window);
    return seen;
}

// One line of a SeenFocus, for a failure's report.
std::string describe_focus(const SeenFocus& seen) {
    std::string line = "control '" + seen.control + "' cue " + (seen.cue ? "shown" : "hidden") + " ring ";
    line += std::to_string(seen.ring.x) + "," + std::to_string(seen.ring.y) + " " + std::to_string(seen.ring.width) +
            "x" + std::to_string(seen.ring.height);
    return line;
}

bool same_focus(const SeenFocus& left, const SeenFocus& right) {
    const bool same = left.control == right.control && left.cue == right.cue && left.ring.x == right.ring.x &&
                      left.ring.y == right.ring.y && left.ring.width == right.ring.width &&
                      left.ring.height == right.ring.height;
    return same;
}

void user_chord(host::HeadlessHost& host, std::uint32_t key, Modifier modifiers, std::uint64_t& clock) {
    KeyEvent down{};
    down.action = KeyAction::down;
    down.physical_key = key;
    down.modifiers = modifiers;
    KeyEvent up = down;
    up.action = KeyAction::up;
    clock += 1000U;
    require(host.dispatch(down, clock).accepted(), "the user's key down is taken");
    clock += 1000U;
    require(host.dispatch(up, clock).accepted(), "the user's key up is taken");
}

void user_click(host::HeadlessHost& host, Point at, std::uint64_t& clock) {
    PointerEvent down{};
    down.action = PointerAction::down;
    down.button = PointerButton::primary;
    down.position = at;
    down.click_count = 1U;
    PointerEvent up = down;
    up.action = PointerAction::up;
    clock += 1000U;
    static_cast<void>(host.dispatch(down, clock));
    clock += 1000U;
    static_cast<void>(host.dispatch(up, clock));
}

void mcp_keys_are_the_users_keys() {
    KeyWindow user = key_window("keys.user");
    KeyWindow model = key_window("keys.model");
    TestPresenter presenter{};
    AutomationControl control(ControlSettings{}, &presenter);
    AutomationCore core(control);
    require(core.attach_window(*model.window, "keys.model.window"), "the model's window joins the automation");
    WindowPump pump(*model.window, control, presenter);
    std::uint64_t clock = 1000U;
    require(same_focus(seen_focus(user), seen_focus(model)), "keys: both windows start alike");
    struct Step final {
        const char* chord;
        std::uint32_t key;
        Modifier modifiers;
    };
    const std::vector<Step> steps{{"Tab", PhysicalKey::tab, Modifier::none},
                                  {"Tab", PhysicalKey::tab, Modifier::none},
                                  {"Shift+Tab", PhysicalKey::tab, Modifier::shift},
                                  {"Down", PhysicalKey::down, Modifier::none},
                                  {"Tab", PhysicalKey::tab, Modifier::none}};
    // The user's run first: while a model holds control every user input of
    // the program is held (the owner's control model, AutomationControl::
    // holds_user_input), the other window's included, so the user's keys
    // are recorded before the model takes control with its first act.
    std::vector<SeenFocus> users{};
    for (const Step& step : steps) {
        user_chord(*user.host, step.key, step.modifiers, clock);
        users.push_back(seen_focus(user));
    }
    user_click(*user.host, Point{60.0, 50.0}, clock);
    const SeenFocus user_clicked = seen_focus(user);
    for (std::size_t index = 0U; index < steps.size(); ++index) {
        const Step& step = steps[index];
        const ToolReply reply =
            core.run("keyboard", std::string("{\"keys\":\"") + step.chord + "\"}", pump);
        const std::string pressed = std::string("keys: the keyboard tool presses ") + step.chord;
        require(succeeded(reply), pressed.c_str());
        const SeenFocus models = seen_focus(model);
        const std::string alike = std::string("keys: ") + step.chord +
                                  " through MCP gives the user's focus, modality and ring";
        if (!same_focus(users[index], models)) {
            std::cerr << "keys: after " << step.chord << ": user " << describe_focus(users[index]) << ", model "
                      << describe_focus(models) << '\n';
        }
        require(same_focus(users[index], models), alike.c_str());
    }
    const SeenFocus tabbed = seen_focus(model);
    require(!tabbed.control.empty() && tabbed.cue && !tabbed.ring.empty(),
            "keys: after Tab the focus cue and the ring show");
    // A primary click on the first key: the cue goes in both, focus stays.
    require(succeeded(core.run("pointer", "{\"action\":\"click\",\"position\":{\"x\":60,\"y\":50}}", pump)),
            "keys: the pointer tool clicks");
    const SeenFocus clicked = seen_focus(model);
    require(same_focus(user_clicked, clicked) && !clicked.cue && clicked.ring.empty(),
            "keys: a click hides the cue and the ring in both");
    // act focus with an origin: the keyboard's shows the cue as Tab does,
    // the pointer's hides it as a click does.
    require(succeeded(core.run("act", "{\"action\":\"focus\",\"target\":\"keys.model.field\",\"origin\":\"keyboard\"}",
                               pump)),
            "keys: act focus takes the keyboard origin");
    const SeenFocus keyboard_focus = seen_focus(model);
    require(keyboard_focus.control == ".field" && keyboard_focus.cue && !keyboard_focus.ring.empty(),
            "keys: focus as the keyboard's shows the ring");
    require(succeeded(core.run("act", "{\"action\":\"focus\",\"target\":\"keys.model.last\",\"origin\":\"pointer\"}",
                               pump)),
            "keys: act focus takes the pointer origin");
    const SeenFocus pointer_focus = seen_focus(model);
    require(pointer_focus.control == ".last" && !pointer_focus.cue && pointer_focus.ring.empty(),
            "keys: focus as the pointer's shows no ring");
    require(!succeeded(core.run("act", "{\"action\":\"press\",\"target\":\"keys.model.last\",\"origin\":\"keyboard\"}",
                                pump)) &&
                !succeeded(core.run("act", "{\"action\":\"focus\",\"target\":\"keys.model.last\",\"origin\":\"pen\"}",
                                    pump)),
            "keys: origin is for focus, and only keyboard or pointer");
}

// Whether `made`'s ambient motion runs after a settle.
bool motion_runs(KeyWindow& made) {
    static_cast<void>(seen_focus(made));
    const bool runs = !(*made.window).motion_clock().ambient_suppressed();
    return runs;
}

// A session's presentation overrides. The class hunted: a model's override
// that changes the system's (the window's own) settings, outlives the
// session, or never reaches the motion the window runs. The window's own
// settings reduce motion, as a system with Reduce Motion on gives it: its
// ambient motion rests. The session's reduced_motion false runs it while
// the window's own setting stays on; clearing the field rests it again. The program's own overrides, changed while the session holds a
// layer, are never lost: clearing (in a batch too) and the session's end
// drop the session's layer alone. Writes only record; the settle (the
// next layout, or a read of the settings) composes the layers, once.
void a_session_override_reaches_the_motion() {
    KeyWindow made = key_window("motion");
    Window& window = *made.window;
    PresentationSettings system = window.presentation_base();
    system.reduced_motion = true;
    window.set_presentation_settings(system);
    TestPresenter presenter{};
    AutomationControl control(ControlSettings{}, &presenter);
    AutomationCore core(control);
    require(core.attach_window(window, "motion.window"), "motion: the window joins the automation");
    WindowPump pump(window, control, presenter);
    require(succeeded(core.run("keyboard", "{\"keys\":\"Tab\"}", pump)) && !seen_focus(made).ring.empty(),
            "motion: Tab shows the ring");
    require(!motion_runs(made), "motion: with the system reducing motion the window's motion rests");
    require(contains(success_text(core.run("presentation", "{}", pump)), "reduced_motion on"),
            "motion: presentation reads the settings in force");
    const ToolReply set = core.run("presentation", "{\"reduced_motion\":false}", pump);
    require(succeeded(set), "motion: the session overrides reduced_motion");
    require(motion_runs(made), "motion: with the override off the window's motion runs");
    require(window.presentation_base().reduced_motion && !window.presentation_settings().reduced_motion,
            "motion: the window's own setting is untouched; the session's wins");
    require(contains(success_text(core.run("windows", "{}", pump)),
                     "presentation overrides (this session): reduced_motion off"),
            "motion: windows lists the session's overrides");
    require(succeeded(core.run("presentation", "{\"clear\":[\"reduced_motion\"]}", pump)),
            "motion: the session clears its override");
    require(!motion_runs(made) && window.presentation_settings().reduced_motion &&
                window.presentation_overrides() == nullptr,
            "motion: clearing rests the motion and leaves the program's own overrides (none)");
    require(!succeeded(core.run("presentation", "{\"clear\":[\"motion\"]}", pump)),
            "motion: clear names only known fields");
    require(succeeded(core.run("presentation", "{\"reduced_motion\":false}", pump)) && motion_runs(made),
            "motion: the override is set again");
    // The program changes its own overrides while the session holds one:
    // the session's field still wins, and the program's change is its own.
    // Two writes in one turn, to two layers: each only records itself, and
    // the next settle composes them once.
    PresentationOverrides own{};
    own.reduced_motion.set(true);
    own.text_scale.set(1.5);
    const std::uint64_t composed_before =
        gui_forms::detail::SurfaceAutomationAccess::presentation_compositions(window);
    window.set_presentation_overrides(own);
    PresentationSettings quiet = window.presentation_base();
    quiet.sound_enabled = false;
    window.set_presentation_settings(quiet);
    // The written record reads back at once; nothing is composed yet.
    require(window.presentation_overrides() != nullptr && *window.presentation_overrides() == own &&
                !window.presentation_base().sound_enabled &&
                gui_forms::detail::SurfaceAutomationAccess::presentation_compositions(window) == composed_before,
            "motion: a write records its layer and decides nothing");
    // A read settles what is owed, once; the next layout finds nothing owed.
    require(window.presentation_settings().text_scale == 1.5 && !window.presentation_settings().sound_enabled,
            "motion: the read sees both writes composed");
    require(motion_runs(made) && window.presentation_settings().text_scale == 1.5,
            "motion: the session's layer stays over the program's new overrides");
    require(gui_forms::detail::SurfaceAutomationAccess::presentation_compositions(window) == composed_before + 1U,
            "motion: two writes in one turn compose once, at the read's settle");
    const PresentationOverrides* const kept = window.presentation_overrides();
    require(kept != nullptr && *kept == own, "motion: the program reads its own overrides, not the session's");
    // Cleared inside a batch: the layer drops, the program's change is in force.
    require(succeeded(core.run("batch", "{\"steps\":[{\"tool\":\"presentation\",\"clear\":[\"all\"]}]}", pump)),
            "motion: a batch step clears the session's layer");
    require(!motion_runs(made) && window.presentation_settings().reduced_motion &&
                window.presentation_settings().text_scale == 1.5 && window.presentation_overrides() != nullptr &&
                *window.presentation_overrides() == own,
            "motion: after the clear the program's own change is in force");
    require(succeeded(core.run("batch", "{\"steps\":[{\"tool\":\"presentation\",\"reduced_motion\":false}]}",
                               pump)) &&
                motion_runs(made),
            "motion: a batch step sets the session's layer");
    core.end_session();
    require(!motion_runs(made) && window.presentation_overrides() != nullptr &&
                *window.presentation_overrides() == own &&
                window.presentation_base().reduced_motion,
            "motion: the session's end drops its layer alone; the window's and the program's settings stay");
}

int main() {
    reads_name_the_window_and_hide_the_password();
    acts_press_and_reply_with_the_diff();
    a_user_step_needs_the_user();
    destructive_acts_ask_once_per_launch();
    dialogs_refuse_the_model_until_instrumented();
    a_native_alert_is_named_native_not_the_tooltip();
    batch_runs_its_steps_in_one_call();
    the_public_registry_adds_tools();
    every_reply_part_reaches_the_reply();
    withdrawal_cancels_then_waits_for_running_calls();
    a_program_tool_meets_the_dialog_rule();
    inspect_traces_the_routed_events();
    the_stock_presenter_shows_the_tag_line_on_hover();
    tool_schemas_stay_in_the_served_subset();
    arguments_are_strict_and_find_finds();
    rows_a_list_does_not_show_are_reached_by_id();
    a_model_answers_the_dialog_it_opened();
    the_sign_shows_ai_mode_and_review_mode_shows_none();
    a_first_act_asks_to_take_control();
    the_take_countdown_allows_when_it_ends();
    a_refused_take_blocks_the_act();
    control_returns_after_the_grace_period();
    release_control_gives_control_back();
    a_press_offers_take_back_and_taking_back_interrupts();
    an_ai_led_launch_holds_control_without_asking();
    a_first_come_launch_takes_control_at_the_first_act();
    popup_windows_carry_no_sign();
    round_two_replies_are_structured_and_strict();
    select_on_a_pressable_item_says_it_only_selects();
    a_modal_window_is_a_dialog();
    a_model_opened_modal_window_closes_by_its_id();
    take_back_answers_over_model_modals();
    a_models_close_answers_the_programs_question();
    disconnect_soft_balks_and_hard_ends();
    disconnect_is_a_first_act_in_both_modes();
    the_users_pointer_never_feeds_a_model_gesture();
    idle_ignores_the_signs_motion();
    settling_survives_moving_stripes();
    the_default_window_is_a_program_window();
    dialog_buttons_are_marked();
    an_act_without_effect_says_so();
    large_batches_run();
    capture_samples_points();
    capture_path_writes_only_where_allowed();
    a_program_tool_reply_is_an_effect();
    the_tool_list_is_stable_for_the_launch();
    taken_arguments_still_launch();
    the_stripes_ask_for_no_frames();
    the_bands_strips_paint_apart();
    the_glint_ends_and_the_window_rests();
    diagnostics_read_without_disturbing();
    an_idle_wait_returns_while_the_sign_moves();
    a_program_tool_returns_without_waiting();
    activation_offers_no_take_back();
    one_question_for_the_program();
    tooltips_rest_while_a_model_holds_control();
    the_last_connection_closing_leaves_the_program_closable();
    every_stock_dialog_is_listed_and_answered();
    a_modal_window_the_model_opened_is_answered();
    a_host_dialog_under_a_model_becomes_a_virtual_dialog();
    a_destructive_or_outside_answer_is_refused();
    refused_registrations_are_named();
    only_the_models_own_path_opens_its_dialogs();
    mcp_keys_are_the_users_keys();
    a_session_override_reaches_the_motion();
    std::cout << "automation core tests passed\n";
    return 0;
}
