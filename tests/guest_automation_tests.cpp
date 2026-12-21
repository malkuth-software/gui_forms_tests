// Guest automation (notes: work/embedded/PLAN.md, section 8, G1 to G6 and
// its acceptance case), driven headless. Each test hunts a class of
// failure, not one defect:
// - isolation: guests of one form, with the same form, control and command
//   IDs, inside one module, where anything module-wide (the command list,
//   the registry, the marks, a fallback window lookup) would leak one into
//   the other; instance IDs from the host keep them apart;
// - revocation: any call in flight across a detach or a replacement root,
//   which must neither act on the new root nor report its data, nor touch
//   a destroyed one, and an act already posted to the old root, which must
//   drop unrun there;
// - dialog ownership: a question a guest's act raises is that guest's
//   virtual dialog alone, unseen by another guest and by the embedder's
//   own automation, and ends with the guest's attachment;
// - authority: every path to an act (act, a batch step, a command, a
//   destructive or user-only mark) under the embedder's operations;
// - inertness: a guest beside the embedder's own automation changes none of
//   the embedder's hooks, registry or session;
// - the host's side: providers of one module and of a second module at
//   another version, listed and operated through their namespaces, consent
//   at the host, and a detach or removal mid-call answered cleanly.
// Every clock here is a test clock: time moves only when a call waits, and
// the guest record takes the host's time (now_ns), reading none of its own.

#include "gui_forms/automation/guests/guest_automation.hpp"
#include "gui_forms/automation/guests/guest_providers.hpp"
#include "gui_forms/automation/tools/model_tools.hpp"
#include "gui_forms/basic_controls.hpp"
#include "gui_forms/c/gf_abi.h"
#include "gui_forms/commands/command/command.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/window.hpp"
#include "src/controls/automation/control/automation_control.hpp"
#include "src/controls/automation/core/automation_core.hpp"
#include "src/controls/automation/tools/automation_tools.hpp"
#include "src/core/host/session/model_dialogs.hpp"
#include "support/named_callbacks.hpp"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace gui_forms;
using namespace gui_forms::automation;
namespace callbacks = gui_forms::test_support;

namespace {

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << "guest automation test failed: " << message << '\n';
    std::exit(1);
}

bool contains(const std::string& text, std::string_view part) {
    const bool found = text.find(part) != std::string::npos;
    return found;
}

GuestOperations reads_only() {
    GuestOperations operations{};
    return operations;
}

GuestOperations reads_and_acts() {
    GuestOperations operations{};
    operations.act = true;
    return operations;
}

GuestOperations everything() {
    GuestOperations operations{};
    operations.act = true;
    operations.destructive = true;
    operations.images = true;
    operations.host_wide = true;
    return operations;
}

// One guest's editor, the same form for every guest: a gain button, a
// destructive wipe button, a reset command, each with the same IDs.
struct Editor final {
    std::shared_ptr<Panel> root{make_control<Panel>(StableId("plugin.root"))};
    std::shared_ptr<Button> gain{make_control<Button>(StableId("plugin.gain"), "Gain")};
    std::shared_ptr<Button> wipe{make_control<Button>(StableId("plugin.wipe"), "Wipe")};
    std::shared_ptr<Command> reset{std::make_shared<Command>("plugin.reset", "Reset")};
    std::unique_ptr<Window> window{};
    std::uint64_t gains{};
    std::uint64_t wipes{};
    std::uint64_t resets{};
    SubscriptionToken gained{};
    SubscriptionToken wiped{};
    SubscriptionToken reset_run{};

    Editor() {
        (*gain).set_requested_bounds(Rect{10.0, 10.0, 100.0, 28.0});
        (*wipe).set_requested_bounds(Rect{10.0, 50.0, 100.0, 28.0});
        (*root).add_child(gain);
        (*root).add_child(wipe);
        window = std::make_unique<Window>(root, Size{240.0, 120.0});
        (*window).perform_layout();
        gained = (*gain).clicked().subscribe(callbacks::IncrementCounter<std::uint64_t, ButtonBase&>(gains));
        wiped = (*wipe).clicked().subscribe(callbacks::IncrementCounter<std::uint64_t, ButtonBase&>(wipes));
        reset_run = (*reset).invoked().subscribe(
            callbacks::IncrementCounter<std::uint64_t, const CommandInvocation&>(resets));
    }

    void pump(FrameTime now) {
        static_cast<void>((*window).poll_frame_schedule(now));
        static_cast<void>((*window).drain_posted_work());
        (*window).perform_layout();
        static_cast<void>((*window).take_damage());
    }
};

// A guest: its editor and its automation, attached and holding its
// command, with the wipe button marked destructive in its own scope.
struct Guest final {
    Editor editor{};
    GuestAutomation automation{everything()};

    Guest() {
        require(automation.attach(*editor.window, "editor"), "the guest's root attaches");
        require(automation.add_command(*editor.reset), "the guest holds its command");
        require(automation.set_action_destructive("plugin.wipe", SemanticAction::press, true),
                "the guest marks its wipe button destructive");
    }
};

// The test clock: time moves only when a call waits.
struct Clock final {
    FrameTime now{FrameClock::now()};
};

// Runs one guest call to its end: begin, then a step at each resume time,
// pumping `editors` in between. The finished reply, or the refusal.
GuestCallStep drive(GuestAutomation& automation, std::uint64_t request, std::string_view tool,
                    std::string_view arguments, const GuestOperations& operations, Clock& clock,
                    std::vector<Editor*> editors) {
    GuestCallStep step = automation.begin(request, tool, arguments, operations, clock.now);
    std::size_t turns = 0U;
    while (step.state == GuestCallState::pending && turns < 10000U) {
        clock.now += step.resume_after + std::chrono::milliseconds(1);
        for (Editor* const editor : editors) (*editor).pump(clock.now);
        step = automation.step(request, clock.now);
        ++turns;
    }
    return step;
}

bool replied_ok(const GuestCallStep& step) {
    const bool ok = step.state == GuestCallState::finished && contains(step.reply_json, "\"ok\":true");
    return ok;
}

bool replied_error(const GuestCallStep& step, std::string_view error) {
    const std::string named = "\"error\":\"" + std::string(error) + "\"";
    const bool failed = step.state == GuestCallState::finished && contains(step.reply_json, named);
    return failed;
}

bool catalog_lists(const GuestAutomation& automation, std::string_view tool) {
    std::string json{};
    automation.catalog(json);
    const bool listed = contains(json, "\"name\":\"" + std::string(tool) + "\"");
    return listed;
}

bool specs_list(const std::vector<ToolSpec>& specs, std::string_view name) {
    for (const ToolSpec& spec : specs) {
        if (spec.name == name) return true;
    }
    return false;
}

// ---- isolation (G1) and instance identity --------------------------------------------------

void guests_of_one_form_stay_apart() {
    Clock clock{};
    Guest a{};
    Guest b{};
    const GuestProviderAdded added_a = add_guest_automation_provider(a.automation.c_record(), "Synth A");
    const GuestProviderAdded added_b = add_guest_automation_provider(b.automation.c_record(), "Synth B");
    require(added_a.instance_id != 0U && added_b.instance_id > added_a.instance_id,
            "the host dispenses rising instance IDs");
    require(a.automation.instance_id() == added_a.instance_id && b.automation.instance_id() == added_b.instance_id,
            "each guest is told its instance ID through its record");
    std::vector<Editor*> both{&a.editor, &b.editor};

    const GuestCallStep pressed = drive(a.automation, 1U, "act", "{\"action\":\"press\",\"target\":\"plugin.gain\"}",
                                        reads_and_acts(), clock, both);
    require(replied_ok(pressed), "operating A succeeds");
    require(a.editor.gains == 1U && b.editor.gains == 0U, "operating A leaves B unchanged");
    require(contains(pressed.reply_json, "\"instance\":" + std::to_string(added_a.instance_id)),
            "A's reply carries A's instance ID");

    const GuestCallStep command = drive(b.automation, 2U, "command_plugin_reset", "{}", reads_and_acts(), clock, both);
    require(replied_ok(command), "B's own command runs");
    require(b.editor.resets == 1U && a.editor.resets == 0U, "a command of one ID runs in its own guest only");

    const GuestCallStep read = drive(b.automation, 3U, "windows", "{}", reads_only(), clock, both);
    const std::string path_b = "g" + std::to_string(added_b.instance_id) + ".editor";
    const std::string path_a = "g" + std::to_string(added_a.instance_id) + ".editor";
    require(replied_ok(read) && contains(read.reply_json, path_b) && !contains(read.reply_json, path_a),
            "B's windows name B's root path, never A's");
    require(catalog_lists(a.automation, "command_plugin_reset") && catalog_lists(b.automation, "command_plugin_reset"),
            "each guest lists its own command");
    require(remove_guest_automation_provider(added_a.instance_id), "A's provider is removed");
    require(remove_guest_automation_provider(added_b.instance_id), "B's provider is removed");
}

void lookup_never_falls_back() {
    Clock clock{};
    Guest a{};
    Editor outside{};
    // The embedder's own window and automation in the same module.
    AutomationControl host_control(ControlSettings{}, nullptr);
    AutomationCore host(host_control);
    require(host.attach_window(*outside.window, "host.main"), "the embedder's window joins its own automation");
    std::vector<Editor*> all{&a.editor, &outside};
    require(replied_error(drive(a.automation, 1U, "snapshot", "{\"window\":\"host.main\"}", reads_only(), clock, all),
                          "window_gone"),
            "a guest never reaches the embedder's window by name");
    const GuestCallStep windows = drive(a.automation, 2U, "windows", "{}", reads_only(), clock, all);
    require(replied_ok(windows) && !contains(windows.reply_json, "host.main"),
            "a guest's windows are its own roots only");
    a.automation.detach();
    require(a.automation.begin(3U, "snapshot", "{}", reads_only(), clock.now).refusal == GuestRefusal::not_attached,
            "with no root a guest takes no work, never falling back to another window");
}

// ---- revocation (G2) -----------------------------------------------------------------------

void a_detach_revokes_every_call_in_flight() {
    Clock clock{};
    Guest a{};
    std::unique_ptr<Editor> c = std::make_unique<Editor>();
    const GuestCallStep started =
        a.automation.begin(7U, "act", "{\"action\":\"press\",\"target\":\"plugin.gain\"}", reads_and_acts(),
                           clock.now);
    require(started.state == GuestCallState::pending, "the act waits to settle");
    require(!a.automation.drained(), "a call in flight is outstanding");
    const std::uint64_t generation = a.automation.generation();
    // A replaced by C in its place: the old call must reach neither.
    a.automation.detach();
    require(a.automation.attach(*(*c).window, "editor"), "C attaches in A's place");
    require(a.automation.generation() > generation, "the attachment generation moves");
    // The act was posted to A's window before the detach: turning A runs
    // its posted work, and the act must drop there unrun.
    a.editor.pump(clock.now + std::chrono::milliseconds(1));
    require(a.editor.gains == 0U, "an act posted before the detach never runs, on the old root either");
    a.editor.window.reset();
    clock.now += std::chrono::seconds(1);
    (*c).pump(clock.now);
    const GuestCallStep late = a.automation.step(7U, clock.now);
    require(late.state == GuestCallState::refused && late.refusal == GuestRefusal::revoked && late.reply_json.empty(),
            "the old call is revoked and reports nothing");
    require(a.automation.step(7U, clock.now).refusal == GuestRefusal::unknown_request, "a revocation is said once");
    require((*c).gains == 0U, "the old call never acts on the new root");
    require(a.automation.drained(), "nothing is outstanding after the revocation");
    const GuestCallStep fresh = drive(a.automation, 7U, "snapshot", "{}", reads_only(), clock, {c.get()});
    require(replied_ok(fresh), "the request number serves a new call on the new root");
    c.reset();
    require(a.automation.begin(8U, "snapshot", "{}", reads_only(), clock.now).refusal == GuestRefusal::not_attached,
            "a destroyed root takes no work");
}

void a_destroyed_guest_is_never_called_back() {
    Clock clock{};
    std::unique_ptr<Guest> a = std::make_unique<Guest>();
    const GuestCallStep started = (*a).automation.begin(
        1U, "wait", "{\"until\":\"ms\",\"ms\":5000}", reads_only(), clock.now);
    require(started.state == GuestCallState::pending, "the wait is in flight");
    // The guest goes with its call in flight: its core, scope and record go
    // with it, and nothing it owned is reached afterwards (the sanitizer
    // runs of this test catch a late touch).
    a.reset();
}

// ---- authority (G4) ------------------------------------------------------------------------

void operations_bound_every_path() {
    Clock clock{};
    Guest a{};
    std::vector<Editor*> one{&a.editor};
    const std::string press = "{\"action\":\"press\",\"target\":\"plugin.gain\"}";
    require(replied_error(drive(a.automation, 1U, "act", press, reads_only(), clock, one), "declined"),
            "reads only refuses an act");
    require(replied_error(drive(a.automation, 2U, "batch",
                                "{\"steps\":[{\"tool\":\"act\",\"action\":\"press\",\"target\":\"plugin.gain\"}]}",
                                reads_only(), clock, one),
                          "declined"),
            "reads only refuses an act reached through a batch");
    require(replied_error(drive(a.automation, 3U, "command_plugin_reset", "{}", reads_only(), clock, one), "declined"),
            "reads only refuses a command");
    require(a.editor.gains == 0U && a.editor.resets == 0U, "nothing acted");
    const std::string wipe = "{\"action\":\"press\",\"target\":\"plugin.wipe\"}";
    require(replied_error(drive(a.automation, 4U, "act", wipe, reads_and_acts(), clock, one), "declined"),
            "a destructive mark of the guest refuses an act the embedder did not allow");
    require(a.editor.wipes == 0U, "the destructive act did not run");
    require(replied_ok(drive(a.automation, 5U, "act", wipe, everything(), clock, one)) && a.editor.wipes == 1U,
            "the embedder's destructive allowance runs it");
    require(a.automation.require_user_step("plugin.gain", "sign in"), "the guest marks a user-only step");
    require(replied_error(drive(a.automation, 6U, "act", press, everything(), clock, one), "needs_user"),
            "a user-only step stays the user's whatever the embedder allows");
    a.automation.complete_user_step("plugin.gain");
    require(replied_error(drive(a.automation, 7U, "disconnect", "{}", reads_and_acts(), clock, one), "declined"),
            "a host-wide operation is out by default");
    require(!catalog_lists(a.automation, "disconnect") && !catalog_lists(a.automation, "release_control"),
            "host-wide tools are not listed");

    // The guest's policy narrows what the embedder allows.
    Editor narrow_editor{};
    GuestOperations policy{};
    policy.act = true;
    GuestAutomation narrowed(policy);
    require(narrowed.attach(*narrow_editor.window, "editor"), "the narrowed guest attaches");
    require(narrowed.set_action_destructive("plugin.wipe", SemanticAction::press, true), "its wipe is destructive");
    std::vector<Editor*> narrow{&narrow_editor};
    require(replied_error(drive(narrowed, 1U, "act", wipe, everything(), clock, narrow), "declined") &&
                narrow_editor.wipes == 0U,
            "a guest's policy refuses what its embedder allows");
}

// ---- inertness (G5) ------------------------------------------------------------------------

void a_guest_leaves_the_embedders_automation_alone() {
    Editor outside{};
    AutomationControl host_control(ControlSettings{}, nullptr);
    AutomationCore host(host_control);
    require(host.attach_window(*outside.window, "host.main"), "the embedder's window joins its own automation");
    std::vector<ToolSpec> before{};
    host.fill_tool_specs(before);
    InspectSectionEntry events{};
    require(AutomationCore::module_tools().find_inspect_section("events", events) && events.context == &host,
            "the embedder's core holds the module's events section");
    const std::size_t providers = guest_automation_provider_count();
    {
        Guest a{};
        GuestAutomation idle{};
        require(idle.begin(1U, "snapshot", "{}", reads_only(), FrameClock::now()).refusal == GuestRefusal::not_attached,
                "an unattached guest serves nothing");
        std::string json{};
        idle.catalog(json);
        require(contains(json, "\"attached\":false") && contains(json, "\"tools\":[]"),
                "an unattached guest lists nothing");
    }
    require(AutomationCore::module_tools().find_inspect_section("events", events) && events.context == &host,
            "guests made and destroyed leave the embedder's events section");
    std::vector<ToolSpec> after{};
    host.fill_tool_specs(after);
    require(after.size() == before.size(), "guests add nothing to the embedder's tool list");
    require(guest_automation_provider_count() == providers, "a guest registers itself nowhere");
    require(!host.session_ended() && host_control.state() == ControlState::user_control,
            "the embedder's session and control are unaffected");
}

// ---- the host's side (G6) ------------------------------------------------------------------

// A guest of a second module at another GUI.Forms version: its own record
// and state, written as a foreign copy would, larger than this copy's
// record (a newer minor) with a slot this copy does not know.
struct ForeignGuest final {
    std::uint64_t instance{};
    std::uint64_t pending_steps{};
    std::uint64_t cancels{};
    std::uint64_t unknown_slot_calls{};
};

struct NewerRecord final {
    gf_guest_automation_callbacks record{};
    gf_status (GF_CALL* later_slot)(void* instance){};
};

gf_status GF_CALL foreign_bind(void* instance, std::uint64_t id) {
    ForeignGuest& guest = *static_cast<ForeignGuest*>(instance);
    if (guest.instance != 0U && guest.instance != id) return GF_STATUS_INVALID_STATE;
    guest.instance = id;
    return GF_STATUS_OK;
}

gf_status GF_CALL foreign_revision(void*, std::uint64_t* revision) {
    *revision = 1U;
    return GF_STATUS_OK;
}

gf_status foreign_text(const std::string& text, char* buffer, std::uint64_t capacity, std::uint64_t* required) {
    *required = text.size();
    if (buffer == nullptr || capacity < text.size()) return GF_STATUS_BUFFER_TOO_SMALL;
    std::memcpy(buffer, text.data(), text.size());
    return GF_STATUS_OK;
}

gf_status GF_CALL foreign_catalog(void* instance, char* buffer, std::uint64_t capacity, std::uint64_t* required) {
    const ForeignGuest& guest = *static_cast<ForeignGuest*>(instance);
    const std::string text = "{\"instance\":" + std::to_string(guest.instance) +
                             ",\"revision\":1,\"attached\":true,\"future_member\":[1,2],\"tools\":[{\"name\":\"ping\","
                             "\"title\":\"Ping\",\"description\":\"Answers pong.\","
                             "\"input_schema\":{\"type\":\"object\"},"
                             "\"access\":\"read_only\",\"destructive\":false,\"settles\":false}]}";
    return foreign_text(text, buffer, capacity, required);
}

gf_status GF_CALL foreign_inspect(void*, gf_utf8_view, const gf_guest_operations*, std::uint64_t, char*,
                                  std::uint64_t, std::uint64_t* required) {
    *required = 0U;
    return GF_STATUS_UNSUPPORTED_CAPABILITY;
}

gf_status foreign_reply(const ForeignGuest& guest, gf_guest_call_result* result, char* buffer, std::uint64_t capacity) {
    const std::string reply = "{\"instance\":" + std::to_string(guest.instance) +
                              ",\"generation\":1,\"request\":0,\"ok\":true,\"text\":\"pong from module two\","
                              "\"structured\":null,\"images\":[]}";
    (*result).state = GF_GUEST_CALL_FINISHED;
    (*result).required = reply.size();
    std::uint64_t required = 0U;
    return foreign_text(reply, buffer, capacity, &required);
}

gf_status GF_CALL foreign_begin(void* instance, std::uint64_t, gf_utf8_view, gf_utf8_view, const gf_guest_operations*,
                                std::uint64_t, gf_guest_call_result* result, char*, std::uint64_t) {
    ForeignGuest& guest = *static_cast<ForeignGuest*>(instance);
    ++guest.pending_steps;
    (*result).state = GF_GUEST_CALL_PENDING;
    (*result).resume_after_ns = 1000000U;
    (*result).required = 0U;
    return GF_STATUS_OK;
}

gf_status GF_CALL foreign_step(void* instance, std::uint64_t, std::uint64_t, gf_guest_call_result* result,
                               char* buffer, std::uint64_t capacity) {
    const ForeignGuest& guest = *static_cast<ForeignGuest*>(instance);
    return foreign_reply(guest, result, buffer, capacity);
}

gf_status GF_CALL foreign_cancel(void* instance, std::uint64_t) {
    ++(*static_cast<ForeignGuest*>(instance)).cancels;
    return GF_STATUS_OK;
}

gf_status GF_CALL foreign_drained(void*, std::uint32_t* drained) {
    *drained = 1U;
    return GF_STATUS_OK;
}

gf_status GF_CALL foreign_later(void* instance) {
    ++(*static_cast<ForeignGuest*>(instance)).unknown_slot_calls;
    return GF_STATUS_OK;
}

NewerRecord foreign_record(ForeignGuest& guest) {
    NewerRecord newer{};
    newer.record.struct_size = sizeof(NewerRecord);
    newer.record.abi_major = GF_ABI_MAJOR;
    newer.record.abi_minor = GF_ABI_MINOR + 7U;
    newer.record.context = &guest;
    newer.record.bind_instance = &foreign_bind;
    newer.record.revision = &foreign_revision;
    newer.record.catalog = &foreign_catalog;
    newer.record.inspect = &foreign_inspect;
    newer.record.begin = &foreign_begin;
    newer.record.step = &foreign_step;
    newer.record.cancel = &foreign_cancel;
    newer.record.drained = &foreign_drained;
    newer.later_slot = &foreign_later;
    return newer;
}

// The host's pump: the guests' windows run between the host's steps, and
// the host's destructive question is answered Allow. Its clock is a test
// clock that jumps to each time a call waits for: a routed call hands that
// time to its guest through the record (now_ns), so a five-second wait
// takes no real time.
class HostPump final : public AutomationPump {
public:
    HostPump(std::vector<Editor*> editors, AutomationControl& control)
        : editors_(std::move(editors)), control_(control) {}

    [[nodiscard]] FrameTime now() const noexcept override { return now_; }

    void advance(FrameTime until) override {
        if (until > now_) now_ = until;
        for (Editor* const editor : editors_) (*editor).pump(now_);
        if (control_.consent() == ConsentState::asking) control_.answer_consent(true);
    }

private:
    std::vector<Editor*> editors_;
    AutomationControl& control_;
    FrameTime now_{FrameClock::now()};
};

// Asks nothing it cannot answer: the consent question is answered by the
// pump.
class QuietPresenter final : public AutomationPresenter {
public:
    std::size_t questions{};
    void window_attached(Window&) override {}
    void window_detached(Window&) noexcept override {}
    void client_changed(const ClientIdentity&) override {}
    void activity(Window&, AutomationActivity) override {}
    void calls_finished() noexcept override {}
    void pointer_moved(Window&, Point, bool) noexcept override {}
    void control_changed(ControlState, const ClientIdentity&) override {}
    void ask_take(const ClientIdentity&, std::chrono::milliseconds) override {}
    void offer_take_back(const ClientIdentity&) override {}
    void ask_consent(const ClientIdentity&) override { ++questions; }
    void user_step_needed(Window&, const SemanticNode&, std::string_view) override {}
    void disconnected() noexcept override {}
    [[nodiscard]] bool presenter_window(const SurfaceRoot&) const noexcept override { return false; }
};

bool reply_ok(const ToolReply& reply) {
    const bool ok = reply.success_value() != nullptr;
    return ok;
}

bool reply_failed_with(const ToolReply& reply, ToolError error) {
    const ToolFailure* const failure = reply.failure_value();
    const bool matched = failure != nullptr && (*failure).error == error;
    return matched;
}

std::string reply_text(const ToolReply& reply) {
    const ToolSuccess* const success = reply.success_value();
    return success == nullptr ? std::string{} : (*success).text;
}

void the_host_lists_and_operates_each_instance() {
    Guest a{};
    Guest b{};
    ForeignGuest foreign{};
    NewerRecord newer = foreign_record(foreign);
    QuietPresenter presenter{};
    ControlSettings settings{};
    settings.appearance_review = true;
    AutomationControl control(settings, &presenter);
    AutomationCore host(control);
    HostPump pump({&a.editor, &b.editor}, control);

    const std::uint64_t generation = host.tool_generation();
    const GuestProviderAdded added_a = add_guest_automation_provider(a.automation.c_record(), "Synth");
    const GuestProviderAdded added_b = add_guest_automation_provider(b.automation.c_record(), "Synth");
    const GuestProviderAdded added_c = add_guest_automation_provider(newer.record, "Reverb (module two)");
    require(added_a.instance_id != 0U && added_b.instance_id != 0U && added_c.instance_id != 0U,
            "two instances of one module and a guest of another version register");
    require(foreign.instance == added_c.instance_id, "the foreign guest is told its instance ID");
    require(host.tool_generation() != generation, "registering moves the host's tool list");
    const std::string a_ns = "g" + std::to_string(added_a.instance_id) + "__";
    const std::string b_ns = "g" + std::to_string(added_b.instance_id) + "__";
    const std::string c_ns = "g" + std::to_string(added_c.instance_id) + "__";
    std::vector<ToolSpec> specs{};
    host.fill_tool_specs(specs);
    require(specs_list(specs, a_ns + "act") && specs_list(specs, b_ns + "act") && specs_list(specs, c_ns + "ping"),
            "each instance's tools are listed under its namespace");
    require(specs_list(specs, a_ns + "command_plugin_reset") && !specs_list(specs, "command_plugin_reset"),
            "a guest's command is listed under its instance only");

    require(reply_ok(host.run(a_ns + "act", "{\"action\":\"press\",\"target\":\"plugin.gain\"}", pump)),
            "the host operates A through its namespace");
    require(a.editor.gains == 1U && b.editor.gains == 0U, "operating A through the host leaves B unchanged");
    const ToolReply read_b = host.run(b_ns + "windows", "{}", pump);
    require(reply_ok(read_b) && contains(reply_text(read_b), "g" + std::to_string(added_b.instance_id) + ".editor"),
            "B's reply names B's instance in its path");
    require(reply_text(host.run(c_ns + "ping", "{}", pump)) == "pong from module two",
            "the guest of another version answers through its record");
    require(foreign.unknown_slot_calls == 0U, "a slot past this copy's record is never called");
    const std::size_t questions = presenter.questions;
    require(reply_ok(host.run(a_ns + "act", "{\"action\":\"press\",\"target\":\"plugin.wipe\"}", pump)) &&
                a.editor.wipes == 1U && presenter.questions == questions + 1U,
            "a destructive act in a guest asks the host's user, once");

    // A detach mid-call is revoked cleanly.
    CallStart started = host.begin(a_ns + "act", "{\"action\":\"press\",\"target\":\"plugin.gain\"}", pump.now());
    require(!started.outcome.done(), "the routed act is in flight");
    a.automation.detach();
    pump.advance(pump.now() + std::chrono::milliseconds(100));
    const StepOutcome revoked = host.step(started.id, pump.now());
    require(revoked.done() && reply_failed_with(*revoked.reply(), ToolError::cancelled),
            "a mid-call detach answers the host's call as cancelled");
    require(a.editor.gains == 1U, "the act posted before the detach never ran");

    // A removal mid-call withdraws the tools and ends the call at the guest.
    started = host.begin(b_ns + "wait", "{\"until\":\"ms\",\"ms\":5000}", pump.now());
    require(!started.outcome.done(), "the routed wait is in flight");
    const std::uint64_t listed = host.tool_generation();
    require(remove_guest_automation_provider(added_b.instance_id), "B's provider is removed");
    require(b.automation.drained(), "the removal cancelled B's call at the guest");
    require(host.tool_generation() != listed, "the removal moves the tool list (tools/list_changed)");
    const StepOutcome removed = host.step(started.id, pump.now());
    require(removed.done() && reply_failed_with(*removed.reply(), ToolError::cancelled),
            "a call of a removed provider answers cancelled");
    host.fill_tool_specs(specs);
    require(!specs_list(specs, b_ns + "snapshot"), "a removed provider's tools are withdrawn");

    // A cancelled host call ends its request at the guest.
    started = host.begin(c_ns + "ping", "{}", pump.now());
    require(!started.outcome.done(), "the foreign call is in flight");
    const std::uint64_t cancels = foreign.cancels;
    host.cancel(started.id);
    require(foreign.cancels == cancels + 1U, "a host cancel cancels the guest's request");

    require(remove_guest_automation_provider(added_a.instance_id), "A's provider is removed");
    require(remove_guest_automation_provider(added_c.instance_id), "the foreign provider is removed");
}

// ---- dialog ownership (G1) -----------------------------------------------------------------

// The program's save question, raised from the gain button's click, the
// act's own code and so on the act's call path: show_dialog's first turn,
// which leaves it a virtual dialog for the model whose call raised it.
struct AskSaveQuestion final {
    std::uint64_t* dialog{};

    void operator()(ButtonBase&) const {
        HostMessageDialogRequest message{};
        message.title = "Save changes?";
        message.buttons = HostMessageButtons::yes_no_cancel;
        HostDialogRequest question{};
        question.request_id = 41U;
        question.payload = message;
        HostDialogResult result{};
        std::uint64_t opened = 0U;
        if (gui_forms::detail::take_model_question(question, result, opened) ==
            gui_forms::detail::ModelQuestionTurn::virtual_dialog) {
            *dialog = opened;
        }
    }
};

void a_guest_dialog_is_seen_only_through_its_guest() {
    Clock clock{};
    Guest a{};
    Guest b{};
    std::uint64_t dialog = 0U;
    const SubscriptionToken asks = (*a.editor.gain).clicked().subscribe(AskSaveQuestion{&dialog});
    const std::string press = "{\"action\":\"press\",\"target\":\"plugin.gain\"}";
    const GuestCallStep pressed =
        drive(a.automation, 1U, "act", press, reads_and_acts(), clock, {&a.editor, &b.editor});
    require(pressed.state == GuestCallState::finished && dialog != 0U,
            "A's act raises the program's question as a virtual dialog");
    const std::string named = "host:" + std::to_string(dialog);
    const GuestCallStep listed_a = drive(a.automation, 2U, "dialogs", "{}", reads_only(), clock, {&a.editor});
    require(replied_ok(listed_a) && contains(listed_a.reply_json, named), "A's scope lists its dialog");
    const GuestCallStep listed_b = drive(b.automation, 2U, "dialogs", "{}", reads_only(), clock, {&b.editor});
    require(replied_ok(listed_b) && !contains(listed_b.reply_json, "host:"),
            "another guest of the same form never sees it");

    QuietPresenter presenter{};
    ControlSettings settings{};
    settings.appearance_review = true;
    AutomationControl control(settings, &presenter);
    AutomationCore embedder(control);
    HostPump pump({&a.editor, &b.editor}, control);
    const ToolReply listed_host = embedder.run("dialogs", "{}", pump);
    require(reply_ok(listed_host) && !contains(reply_text(listed_host), "host:"),
            "the embedder's own automation never sees a guest's dialog");
    // The embedder's connection ending ends its own questions only.
    embedder.drop_model_work();
    const GuestCallStep kept = drive(a.automation, 3U, "dialogs", "{}", reads_only(), clock, {&a.editor});
    require(replied_ok(kept) && contains(kept.reply_json, named), "the embedder's ending leaves A's dialog open");

    // A's detach ends its questions: its dialog is cancelled, not left
    // answerable on the next root.
    a.automation.detach();
    require(gui_forms::detail::virtual_dialog_state(dialog) == gui_forms::detail::VirtualDialogState::cancelled,
            "a detach cancels the guest's dialog");
    // show_dialog's last turn, which forgets the record.
    HostDialogRequest question{};
    question.request_id = 41U;
    question.payload = HostMessageDialogRequest{};
    HostDialogResult result{};
    gui_forms::detail::finish_virtual_dialog(dialog, question, result);
}

void instance_ids_are_never_reused_and_records_are_checked() {
    Guest a{};
    const GuestProviderAdded first = add_guest_automation_provider(a.automation.c_record(), "Synth");
    require(first.instance_id != 0U, "the guest registers");
    const GuestProviderAdded twice = add_guest_automation_provider(a.automation.c_record(), "Synth again");
    require(twice.refusal == GuestProviderRefusal::bind_refused, "a guest bound to one instance refuses another");
    require(remove_guest_automation_provider(first.instance_id), "it is removed");
    Guest b{};
    const GuestProviderAdded next = add_guest_automation_provider(b.automation.c_record(), "Synth");
    require(next.instance_id > first.instance_id + 1U, "an instance ID, refused ones included, is never reused");
    require(remove_guest_automation_provider(next.instance_id), "it is removed");
    require(!remove_guest_automation_provider(next.instance_id), "a removed ID is gone");

    ForeignGuest foreign{};
    NewerRecord other = foreign_record(foreign);
    other.record.abi_major = GF_ABI_MAJOR + 1U;
    require(add_guest_automation_provider(other.record, "Future").refusal == GuestProviderRefusal::other_major,
            "a guest of another ABI major is refused");
    NewerRecord small = foreign_record(foreign);
    small.record.struct_size = 8U;
    require(add_guest_automation_provider(small.record, "Torn").refusal == GuestProviderRefusal::invalid_record,
            "a record smaller than its first version is refused");
    NewerRecord unnamed = foreign_record(foreign);
    require(add_guest_automation_provider(unnamed.record, "").refusal == GuestProviderRefusal::invalid_name,
            "a provider needs a name");
    require(foreign.instance == 0U, "a refused record is never bound");
}

} // namespace

int main() {
    guests_of_one_form_stay_apart();
    lookup_never_falls_back();
    a_detach_revokes_every_call_in_flight();
    a_destroyed_guest_is_never_called_back();
    operations_bound_every_path();
    a_guest_leaves_the_embedders_automation_alone();
    the_host_lists_and_operates_each_instance();
    a_guest_dialog_is_seen_only_through_its_guest();
    instance_ids_are_never_reused_and_records_are_checked();
    return 0;
}
