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
//     ends fails without waiting for ever;
//   - cross-process attribution: what each of two clients does in a
//     document is that client's in the frame's record;
//   - one total order: two clients' calls interleaved over two documents
//     are sent and run in the order they were begun (the documents'
//     monotonic stamps agree with the record); the order is the effects',
//     not the blocking's: a parked wait holds no later call;
//   - one program's dialogs: the frame's dialogs list holds each
//     document's open dialogs by dotted path, and dialog_answer with that
//     path answers it in the document.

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
#include <cstdlib>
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

HostedDocumentOptions probe_options() {
    HostedDocumentOptions options{};
    options.executable = GUI_FORMS_MCP_LAUNCH_PROBE;
    options.kind = "probe";
    options.slot_bytes = 2U * 1024U * 1024U;
    options.stop_grace = std::chrono::milliseconds(500);
    return options;
}

// The frame: one window with a document running the probe (two with
// `two`, doc1 and doc2), joined to a core under `window_id`.
struct Frame final {
    std::shared_ptr<Panel> root{make_control<Panel>(StableId("router.root"))};
    std::shared_ptr<HostedDocument> document{make_control<HostedDocument>(StableId("router.doc1"))};
    std::shared_ptr<HostedDocument> second{};
    std::unique_ptr<Window> window{};
    QuietPresenter presenter{};
    AutomationControl control{ai_led(), &presenter};
    AutomationCore core{control, frame_settings()};

    explicit Frame(const std::string& window_id, bool two = false) {
        (*document).set_requested_bounds({0.0, 0.0, 320.0, 200.0});
        (*root).add_child(document);
        if (two) {
            second = make_control<HostedDocument>(StableId("router.doc2"));
            (*second).set_requested_bounds({330.0, 0.0, 320.0, 200.0});
            (*root).add_child(second);
        }
        window = std::make_unique<Window>(root, Size{660.0, 220.0});
        (*window).perform_layout();
        control.begin_ai_led(FrameClock::now());
        require(core.attach_window(*window, window_id), "the frame window joins the core");
        (*(*document).surface()).set_stale_interval(FrameInterval::zero());
        (*document).start(probe_options());
        if (second) {
            (*(*second).surface()).set_stale_interval(FrameInterval::zero());
            (*second).start(probe_options());
        }
    }
    ~Frame() {
        (*document).terminate();
        if (second) (*second).terminate();
    }

    void turn() {
        static_cast<void>((*window).drain_posted_work());
        (*window).perform_layout();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }

    bool settle_live() {
        const FrameTime deadline = FrameClock::now() + std::chrono::seconds(20);
        while (FrameClock::now() < deadline) {
            turn();
            const bool first_live =
                (*document).status() == ContentSurfaceStatus::live && !(*document).layers().empty();
            const bool second_live = !second || ((*second).status() == ContentSurfaceStatus::live &&
                                                 !(*second).layers().empty());
            if (first_live && second_live) return true;
        }
        return false;
    }

    // Runs calls side by side: each begun in order, then all stepped at
    // their times until every one replied.
    // With `clients`, each call is begun as that client's (the run names the
    // client of each connection's command the same way).
    std::vector<ToolReply> run_together(const std::vector<std::pair<std::string, std::string>>& calls,
                                        const std::vector<std::string>& clients = {}) {
        std::vector<CallStart> started{};
        std::vector<ToolReply> replies(calls.size());
        std::vector<bool> done(calls.size(), false);
        for (std::size_t index = 0U; index < calls.size(); ++index) {
            if (index < clients.size()) {
                ClientIdentity client{};
                client.client_name = clients[index];
                core.set_client(client);
            }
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

// presentation is the frame's: a session layer set in a document's
// process would have no part in the session's end, so it is refused with
// a reason, and the frame's own window takes it.
void presentation_stays_with_the_frame() {
    Frame frame("main");
    require(frame.settle_live(), "the document's program runs");
    const ToolReply routed = frame.run("presentation", "{\"window\":\"doc1\",\"reduced_motion\":false}");
    require(failed_with(routed, ToolError::unsupported_action) &&
                reply_text(routed).find("frame window") != std::string::npos,
            "presentation on a document is refused, saying why: " + reply_text(routed));
    const ToolReply own = frame.run("presentation", "{\"window\":\"main\",\"reduced_motion\":false}");
    require(own.succeeded() && !from_document(own), "the frame's window takes it: " + reply_text(own));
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

std::string client_called(const std::string& name) {
    ClientIdentity client{};
    client.client_name = name;
    return client_label(client);
}

// The stamp a probe_stamp reply carries (0 for none).
std::uint64_t stamp_of(const ToolReply& reply) {
    const std::string text = reply_text(reply);
    const std::size_t at = text.find("stamp ");
    if (at == std::string::npos) return 0U;
    return static_cast<std::uint64_t>(std::strtoull(text.c_str() + at + 6U, nullptr, 10));
}

// Cross-process attribution: what a client does in a document is that
// client's in the frame's record, whichever client calls next and
// whichever document it names.
void calls_are_attributed_to_their_clients() {
    Frame frame("main", true);
    require(frame.settle_live(), "both documents run");
    const std::size_t before = frame.core.routed_record().size();
    const std::vector<std::pair<std::string, std::string>> calls{
        {"act", "{\"target\":\"doc1.probe.button\",\"action\":\"press\"}"},
        {"snapshot", "{\"window\":\"doc2\"}"},
        {"act", "{\"target\":\"doc2.probe.button\",\"action\":\"press\"}"},
    };
    const std::vector<ToolReply> replies = frame.run_together(calls, {"client-a", "client-b", "client-b"});
    for (const ToolReply& reply : replies) require(reply.succeeded(), "each call succeeded: " + reply_text(reply));
    const std::vector<AutomationCore::RoutedEntry>& record = frame.core.routed_record();
    require(record.size() == before + 3U, "each routed call is in the frame's record once");
    const AutomationCore::RoutedEntry& write = record[before];
    require(write.client == client_called("client-a") && write.document == "doc1" && write.tool == "act",
            "client A's write to doc1 is client A's");
    require(record[before + 1U].client == client_called("client-b") && record[before + 1U].document == "doc2",
            "client B's read of doc2 is client B's");
    require(record[before + 2U].client == client_called("client-b") && record[before + 2U].document == "doc2" &&
                record[before + 2U].tool == "act",
            "client B's write to doc2 is client B's");
    require(write.generation == (*frame.document).generation(), "the record names the generation");
}

// One total order: two clients' calls interleaved across two documents
// are sent in the order they were begun, each after the one before it
// ran, whichever document either names; the documents' own clocks agree.
void two_clients_keep_one_order() {
    Frame frame("main", true);
    require(frame.settle_live(), "both documents run");
    std::vector<std::pair<std::string, std::string>> calls{};
    std::vector<std::string> clients{};
    std::vector<std::string> documents{};
    for (std::size_t index = 0U; index < 12U; ++index) {
        // A, B, A, B over doc1, doc2, doc2, doc1, ...: every pairing.
        const std::string document = (index / 2U + index) % 2U == 0U ? "doc1" : "doc2";
        calls.push_back({"probe_stamp", "{\"document\":\"" + document + "\"}"});
        clients.push_back(index % 2U == 0U ? "client-a" : "client-b");
        documents.push_back(document);
    }
    const std::size_t before = frame.core.routed_record().size();
    const std::vector<ToolReply> replies = frame.run_together(calls, clients);
    const std::vector<AutomationCore::RoutedEntry>& record = frame.core.routed_record();
    require(record.size() == before + calls.size(), "every call is in the record");
    for (std::size_t index = 0U; index < calls.size(); ++index) {
        const AutomationCore::RoutedEntry& entry = record[before + index];
        if (entry.client != client_called(clients[index]) || entry.document != documents[index]) {
            std::cerr << "frame router: call " << index << " began as " << clients[index] << " on " << documents[index]
                      << ", recorded as " << entry.client << " on " << entry.document << '\n';
        }
    }
    std::uint64_t last = 0U;
    for (std::size_t index = 0U; index < calls.size(); ++index) {
        const AutomationCore::RoutedEntry& entry = record[before + index];
        require(entry.client == client_called(clients[index]) && entry.document == documents[index],
                "the record is the order the calls were begun in");
        const std::uint64_t stamp = stamp_of(replies[index]);
        require(stamp != 0U, "each document answered its stamp: " + reply_text(replies[index]));
        require(stamp > last, "each call ran after the one before it, across documents");
        last = stamp;
    }
}

// One order for effects, not for blocking: client A's long wait on doc1
// takes its place and parks; client B's write to doc2, begun after it,
// runs at once, and the record shows the begin order, then the wait's
// resolution.
void a_parked_wait_holds_no_call() {
    Frame frame("main", true);
    require(frame.settle_live(), "both documents run");
    const std::size_t before = frame.core.routed_record().size();
    ClientIdentity a{};
    a.client_name = "client-a";
    ClientIdentity b{};
    b.client_name = "client-b";
    frame.core.set_client(a);
    const FrameTime started = FrameClock::now();
    const CallStart waiting =
        frame.core.begin("wait", "{\"window\":\"doc1\",\"until\":\"ms\",\"ms\":4000}", FrameClock::now());
    require(!waiting.outcome.done(), "the wait runs");
    frame.core.set_client(b);
    CallStart writing =
        frame.core.begin("act", "{\"target\":\"doc2.probe.button\",\"action\":\"press\"}", FrameClock::now());
    bool wait_done = false;
    bool write_done = writing.outcome.done();
    bool write_first = write_done;
    ToolReply written{};
    if (write_done) written = *writing.outcome.reply();
    FrameTime write_at = FrameClock::now();
    const FrameTime deadline = FrameClock::now() + std::chrono::seconds(20);
    while ((!wait_done || !write_done) && FrameClock::now() < deadline) {
        frame.turn();
        if (!write_done) {
            StepOutcome outcome = frame.core.step(writing.id, FrameClock::now());
            if (outcome.done()) {
                written = *outcome.reply();
                write_done = true;
                write_at = FrameClock::now();
                write_first = !wait_done;
            }
        }
        if (!wait_done) {
            StepOutcome outcome = frame.core.step(waiting.id, FrameClock::now());
            wait_done = outcome.done();
        }
    }
    require(wait_done && write_done, "both calls ended");
    require(written.succeeded(), "the write succeeded: " + reply_text(written));
    require(write_first && write_at - started < std::chrono::milliseconds(2000),
            "client B's write did not wait behind client A's parked wait");
    const std::vector<AutomationCore::RoutedEntry>& record = frame.core.routed_record();
    require(record.size() == before + 3U, "the wait, the write and the wait's resolution are recorded");
    require(record[before].client == client_called("client-a") && record[before].tool == "wait" &&
                !record[before].completion,
            "the wait has its place first, as begun");
    require(record[before + 1U].client == client_called("client-b") && record[before + 1U].tool == "act" &&
                record[before + 1U].document == "doc2",
            "the write comes second, as begun");
    require(record[before + 2U].tool == "wait" && record[before + 2U].completion &&
                record[before + 2U].client == client_called("client-a"),
            "the wait's resolution is recorded when it resolves");
}

// The frame's dialogs list holds the documents' dialogs, by path, and
// dialog_answer takes those paths to the document.
void dialogs_list_every_documents_dialogs() {
    Frame frame("main", true);
    require(frame.settle_live(), "both documents run");
    const ToolReply opened = frame.run("act", "{\"target\":\"doc2.probe.ask\",\"action\":\"press\"}");
    require(opened.succeeded(), "the act opened the document's dialog: " + reply_text(opened));
    const ToolReply listed = frame.run("dialogs", "{}");
    require(listed.succeeded(), "dialogs answers: " + reply_text(listed));
    const std::string& text = (*listed.success_value()).text;
    require(text.find("\"document\":\"doc2\"") != std::string::npos, "the document's dialog is listed: " + text);
    require(text.find("\"unread\"") == std::string::npos, "every document answered: " + text);
    const std::size_t at = text.find("\"id\":\"doc2.");
    require(at != std::string::npos, "its id is a path through the document: " + text);
    const std::size_t start = at + 6U;
    const std::string id = text.substr(start, text.find('"', start) - start);
    require(text.find("\"document\":\"doc1\"") == std::string::npos, "doc1 has no dialog open: " + text);
    const ToolReply answered =
        frame.run("dialog_answer", "{\"dialog\":\"" + id + "\",\"button\":\"cancel\"}");
    require(reply_text(answered).find("doc2") != std::string::npos,
            "dialog_answer by path goes to the document: " + reply_text(answered));
    require(answered.succeeded(), "the document's dialog is answered: " + reply_text(answered));
    const ToolReply after = frame.run("dialogs", "{}");
    require((*after.success_value()).text.find("\"document\":\"doc2\"") == std::string::npos,
            "the answered dialog is gone from the list");
}

} // namespace

int main() {
    try {
        replies_belong_to_their_calls();
        an_address_names_one_thing();
        the_frame_decides_for_its_documents();
        calls_are_attributed_to_their_clients();
        two_clients_keep_one_order();
        a_parked_wait_holds_no_call();
        dialogs_list_every_documents_dialogs();
        presentation_stays_with_the_frame();
    } catch (const std::exception& error) {
        std::cerr << "frame router tests failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "frame router tests passed\n";
    return 0;
}
