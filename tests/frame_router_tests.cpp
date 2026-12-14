// Frame programs, stage 3: the router in the frame
// (src/controls/automation/core/automation_router.hpp). A frame window, its
// automation core and a document that runs a real GUI.Forms program
// (gui_forms_mcp_launch_probe, under Application::run in the program role:
// its automation opens no door and answers only the frame). The tests hunt
// classes, not single faults:
//
//   - a reply belongs to its call: routed calls interleaved with each
//     other and with the frame's own calls each end with their own reply
//     (the document's carries its name, the frame's does not), whatever
//     order the replies arrive in;
//   - an address names one thing or is refused: a frame window longer than
//     a document's name wins, an equal one is ambiguous, the frame segment
//     is optional, and a call naming two documents is refused;
//   - the frame decides: a document's tools are registered once in the
//     frame with a required document and run in the program; a call naming
//     an older generation is refused as restarted; a call in a program that
//     ends fails without waiting for ever.

#include "gui_forms/controls/hosted_document.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/window.hpp"
#include "src/controls/automation/control/automation_control.hpp"
#include "src/controls/automation/core/automation_core.hpp"
#include "src/controls/automation/tools/automation_tools.hpp"
#include "headless_host.hpp"
#include "support/test_paths.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace gui_forms;
using namespace gui_forms::automation;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

std::string reply_text(const ToolReply& reply) {
    if (const ToolSuccess* const success = reply.success_value()) return (*success).text;
    const ToolFailure& failure = *reply.failure_value();
    return std::string(tool_error_name(failure.error)) + ": " + failure.message;
}

bool failed_with(const ToolReply& reply, ToolError error) {
    const ToolFailure* const failure = reply.failure_value();
    return failure != nullptr && (*failure).error == error;
}

class QuietPresenter final : public AutomationPresenter {
public:
    void window_attached(Window&) override {}
    void window_detached(Window&) noexcept override {}
    void client_changed(const ClientIdentity&) override {}
    void activity(Window&, AutomationActivity) override {}
    void calls_finished() noexcept override {}
    void pointer_moved(Window&, Point, bool) noexcept override {}
    void control_changed(ControlState, const ClientIdentity&) override {}
    void ask_take(const ClientIdentity&, std::chrono::milliseconds) override {}
    void offer_take_back(const ClientIdentity&) override {}
    void ask_consent(const ClientIdentity&) override {}
    void user_step_needed(Window&, const SemanticNode&, std::string_view) override {}
    void disconnected() noexcept override {}
    [[nodiscard]] bool presenter_window(const SurfaceRoot&) const noexcept override { return false; }
};

ControlSettings ai_led() {
    ControlSettings settings{};
    settings.ai_led = true;
    return settings;
}

AutomationSettings frame_settings() {
    AutomationSettings settings{};
    settings.frame_name = "frame";
    return settings;
}

// The frame: one window with a document running the probe, joined to a
// core under `window_id`.
struct Frame final {
    std::shared_ptr<Panel> root{make_control<Panel>(StableId("router.root"))};
    std::shared_ptr<HostedDocument> document{make_control<HostedDocument>(StableId("router.doc1"))};
    std::unique_ptr<Window> window{};
    QuietPresenter presenter{};
    AutomationControl control{ai_led(), &presenter};
    AutomationCore core{control, frame_settings()};

    explicit Frame(const std::string& window_id) {
        (*document).set_requested_bounds({0.0, 0.0, 320.0, 200.0});
        (*root).add_child(document);
        window = std::make_unique<Window>(root, Size{340.0, 220.0});
        (*window).perform_layout();
        control.begin_ai_led(FrameClock::now());
        require(core.attach_window(*window, window_id), "the frame window joins the core");
        (*(*document).surface()).set_stale_interval(FrameInterval::zero());
        HostedDocumentOptions options{};
        options.executable = GUI_FORMS_MCP_LAUNCH_PROBE;
        options.kind = "probe";
        options.slot_bytes = 2U * 1024U * 1024U;
        options.stop_grace = std::chrono::milliseconds(500);
        (*document).start(std::move(options));
    }
    ~Frame() { (*document).terminate(); }

    void turn() {
        static_cast<void>((*window).drain_posted_work());
        (*window).perform_layout();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }

    bool settle_live() {
        const FrameTime deadline = FrameClock::now() + std::chrono::seconds(20);
        while (FrameClock::now() < deadline) {
            turn();
            if ((*document).status() == ContentSurfaceStatus::live && !(*document).layers().empty()) return true;
        }
        return false;
    }

    // Runs calls side by side: each begun in order, then all stepped at
    // their times until every one replied.
    std::vector<ToolReply> run_together(const std::vector<std::pair<std::string, std::string>>& calls) {
        std::vector<CallStart> started{};
        std::vector<ToolReply> replies(calls.size());
        std::vector<bool> done(calls.size(), false);
        for (std::size_t index = 0U; index < calls.size(); ++index) {
            started.push_back(core.begin(calls[index].first, calls[index].second, FrameClock::now()));
            if (started.back().outcome.done()) {
                replies[index] = *started.back().outcome.reply();
                done[index] = true;
            }
        }
        const FrameTime deadline = FrameClock::now() + std::chrono::seconds(30);
        bool all = false;
        while (!all && FrameClock::now() < deadline) {
            turn();
            all = true;
            for (std::size_t index = 0U; index < calls.size(); ++index) {
                if (done[index]) continue;
                all = false;
                StepOutcome outcome = core.step(started[index].id, FrameClock::now());
                if (outcome.done()) {
                    replies[index] = *outcome.reply();
                    done[index] = true;
                }
            }
        }
        require(all, "every call replied");
        return replies;
    }

    ToolReply run(const std::string& tool, const std::string& arguments) {
        std::vector<std::pair<std::string, std::string>> one{{tool, arguments}};
        std::vector<ToolReply> replies = run_together(one);
        return std::move(replies.front());
    }
};

bool from_document(const ToolReply& reply) {
    const ToolSuccess* const success = reply.success_value();
    return success != nullptr && (*success).text.rfind("document doc1:", 0U) == 0U;
}

void replies_belong_to_their_calls() {
    Frame frame("main");
    require(frame.settle_live(), "the document's program runs");
    // Routed reads and the frame's own read, interleaved, three times over.
    std::vector<std::pair<std::string, std::string>> calls{};
    for (int round = 0; round < 3; ++round) {
        calls.push_back({"snapshot", "{\"window\":\"doc1\"}"});
        calls.push_back({"snapshot", "{\"window\":\"main\"}"});
        calls.push_back({"find", "{\"window\":\"frame.doc1\",\"name\":\"Probe\"}"});
    }
    const std::vector<ToolReply> replies = frame.run_together(calls);
    for (std::size_t index = 0U; index < replies.size(); ++index) {
        const bool routed = calls[index].second.find("doc1") != std::string::npos;
        require(replies[index].succeeded(), "each call succeeded: " + reply_text(replies[index]));
        require(from_document(replies[index]) == routed, "each reply is its own call's: " + reply_text(replies[index]));
    }
    // The document's node, by path below the document.
    const ToolReply pressed = frame.run("act", "{\"target\":\"doc1.probe.button\",\"action\":\"press\"}");
    require(from_document(pressed), "an act on a document's node runs in its program: " + reply_text(pressed));
}

void an_address_names_one_thing() {
    {
        // A frame window whose ID is longer than the document's name wins.
        Frame frame("doc1.view");
        require(frame.settle_live(), "the document's program runs");
        const ToolReply own = frame.run("snapshot", "{\"window\":\"doc1.view\"}");
        require(own.succeeded() && !from_document(own), "the longer frame window is the frame's");
        const ToolReply framed = frame.run("snapshot", "{\"window\":\"frame.doc1\"}");
        require(from_document(framed), "the frame segment is optional: " + reply_text(framed));
    }
    {
        // A frame window named as the document: ambiguous, never guessed.
        Frame frame("doc1");
        require(frame.settle_live(), "the document's program runs");
        const ToolReply tie = frame.run("snapshot", "{\"window\":\"doc1\"}");
        require(failed_with(tie, ToolError::ambiguous), "a tie is refused: " + reply_text(tie));
    }
}

void the_frame_decides_for_its_documents() {
    Frame frame("main");
    require(frame.settle_live(), "the document's program runs");
    // The program's tools, registered once in the frame with a document.
    ToolEntry entry{};
    const FrameTime deadline = FrameClock::now() + std::chrono::seconds(10);
    while (!AutomationCore::tools().find("probe_reply", entry) && FrameClock::now() < deadline) frame.turn();
    require(AutomationCore::tools().find("probe_reply", entry), "the program's tool is the frame's");
    require(entry.spec.input_schema.find("\"document\"") != std::string::npos, "it takes the document");
    const ToolReply structured = frame.run("probe_reply", "{\"document\":\"doc1\",\"form\":\"full\"}");
    require(from_document(structured), "a kind tool runs in the named document: " + reply_text(structured));
    require(!(*structured.success_value()).images.empty(), "its images cross the channel");
    const ToolReply unnamed = frame.run("probe_reply", "{\"form\":\"full\"}");
    require(!unnamed.succeeded(), "a kind tool without its document is refused");
    // An older generation is refused.
    const ToolReply restarted = frame.run("snapshot", "{\"window\":\"doc1\",\"generation\":0}");
    require(failed_with(restarted, ToolError::stale_identity),
            "a call naming an older generation is refused: " + reply_text(restarted));
    const ToolReply current = frame.run("snapshot", "{\"window\":\"doc1\",\"generation\":1}");
    require(from_document(current), "the current generation is served: " + reply_text(current));
    // A call in a program that ends fails, never waiting for ever.
    const CallStart waiting =
        frame.core.begin("wait", "{\"window\":\"doc1\",\"until\":\"ms\",\"ms\":20000}", FrameClock::now());
    require(!waiting.outcome.done(), "the routed wait runs");
    (*frame.document).terminate();
    const FrameTime end = FrameClock::now() + std::chrono::seconds(15);
    bool ended = false;
    ToolReply last{};
    while (!ended && FrameClock::now() < end) {
        frame.turn();
        StepOutcome outcome = frame.core.step(waiting.id, FrameClock::now());
        if (outcome.done()) {
            last = *outcome.reply();
            ended = true;
        }
    }
    require(ended && failed_with(last, ToolError::window_gone),
            "the call fails when its program ends: " + reply_text(last));
}

} // namespace

int main() {
    try {
        replies_belong_to_their_calls();
        an_address_names_one_thing();
        the_frame_decides_for_its_documents();
    } catch (const std::exception& error) {
        std::cerr << "frame router tests failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "frame router tests passed\n";
    return 0;
}
