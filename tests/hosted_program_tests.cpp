// Frame programs, stage 1 (docs/user/frame-programs.md): a GUI.Forms
// program as a document of a frame program, in a process of its own. The
// tests hunt classes, not single faults:
//
//   - the protocol's program kinds: every record round-trips, every
//     truncation and extension is refused, random bytes never decode into a
//     record out of range, and a content session refuses every program kind;
//   - a broken program fails only its own document: random payloads of every
//     program kind, sent by a real process, end that document as failed (or
//     leave it running) while a sibling document in the same window stays
//     live;
//   - a crash in every phase (before the hello, mid-frame, with a popup open,
//     inside a dialog) fails the document, closes every layer it had, and
//     leaves the frame and its other document running;
//   - keys are neither lost nor doubled: each key reaches the program once,
//     a key the program returns continues in the frame once (Tab moves the
//     focus past the document), and a frame-level handler that takes a key
//     first keeps it from the program;
//   - the hang watchdog: a program that stops answering goes stale and is
//     ended on request;
//   - lossless input: a program that stops reading is ended, never fed by
//     dropping what the frame sends;
//   - the frame's theme reaches the program by name, and a popup outside the
//     document is dismissed by a press outside it.
//
// gui_forms_hosted_program_child (tests/hosted_program_child.cpp) is the
// program in its modes.

#include "gui_forms/content/hosted/hosted_content.hpp"
#include "gui_forms/content/hosted/hosted_program.hpp"
#include "gui_forms/content/hosted/hosted_protocol.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/hosted_document.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/event/subscription_token/subscription_token.hpp"
#include "gui_forms/theme/theme/theme.hpp"
#include "gui_forms/window/window.hpp"
#include "headless_host.hpp"
#include "support/test_paths.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace gui_forms;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// -- the protocol's program kinds ------------------------------------------------

// A reproducible byte string (xorshift), `length` long.
std::vector<std::byte> noise(std::uint32_t seed, std::size_t length) {
    std::uint32_t state = seed | 1U;
    std::vector<std::byte> bytes(length);
    for (std::size_t index = 0U; index < length; ++index) {
        state ^= state << 13U;
        state ^= state >> 17U;
        state ^= state << 5U;
        bytes[index] = static_cast<std::byte>(state & 0xFFU);
    }
    return bytes;
}

// Every decoder of a program record, as one call over a payload: whether it
// decoded, and whether what it decoded is in range.
struct DecodeOutcome final {
    bool decoded{};
    bool in_range{true};
};

DecodeOutcome decode_layer(std::span<const std::byte> payload) {
    HostedLayerRecord record{};
    DecodeOutcome outcome{};
    outcome.decoded = decode_hosted_layer(payload, record);
    if (outcome.decoded) {
        outcome.in_range = record.layer != 0U && record.owner != record.layer &&
                           static_cast<std::uint32_t>(record.kind) < hosted_layer_kind_count &&
                           record.width >= 0.0 && record.height >= 0.0 &&
                           record.width <= maximum_content_frame_extent && record.height <= maximum_content_frame_extent &&
                           record.scale > 0.0 && record.title.size() <= maximum_hosted_layer_title_bytes;
    }
    return outcome;
}

DecodeOutcome decode_layer_id(std::span<const std::byte> payload) {
    std::uint32_t layer = 0U;
    DecodeOutcome outcome{};
    outcome.decoded = decode_hosted_layer_id(payload, layer);
    outcome.in_range = !outcome.decoded || layer != 0U;
    return outcome;
}

DecodeOutcome decode_layer_frame(std::span<const std::byte> payload) {
    std::uint32_t layer = 0U;
    HostedFrameRecord record{};
    DecodeOutcome outcome{};
    outcome.decoded = decode_hosted_layer_frame(payload, layer, record);
    outcome.in_range = !outcome.decoded || layer != 0U;
    return outcome;
}

DecodeOutcome decode_sequenced_key(std::span<const std::byte> payload) {
    std::uint64_t sequence = 0U;
    HostedKeyRecord record{};
    DecodeOutcome outcome{};
    outcome.decoded = decode_hosted_sequenced_key(payload, sequence, record);
    return outcome;
}

DecodeOutcome decode_layer_pointer(std::span<const std::byte> payload) {
    std::uint32_t layer = 0U;
    HostedPointerRecord record{};
    DecodeOutcome outcome{};
    outcome.decoded = decode_hosted_layer_pointer(payload, layer, record);
    outcome.in_range = !outcome.decoded || layer != 0U;
    return outcome;
}

DecodeOutcome decode_layer_focus(std::span<const std::byte> payload) {
    std::uint32_t layer = 0U;
    bool focused = false;
    DecodeOutcome outcome{};
    outcome.decoded = decode_hosted_layer_focus(payload, layer, focused);
    outcome.in_range = !outcome.decoded || layer != 0U;
    return outcome;
}

DecodeOutcome decode_close_answer(std::span<const std::byte> payload) {
    std::uint64_t query = 0U;
    bool allowed = false;
    DecodeOutcome outcome{};
    outcome.decoded = decode_hosted_close_answer(payload, query, allowed);
    outcome.in_range = !outcome.decoded || query != 0U;
    return outcome;
}

DecodeOutcome decode_environment(std::span<const std::byte> payload) {
    HostedEnvironmentRecord record{};
    DecodeOutcome outcome{};
    outcome.decoded = decode_hosted_environment(payload, record);
    outcome.in_range = !outcome.decoded || record.file_roots.size() <= maximum_hosted_file_roots;
    return outcome;
}

using Decoder = DecodeOutcome (*)(std::span<const std::byte>);

struct ValidPayload final {
    const char* name{};
    Decoder decode{};
    std::vector<std::byte> payload{};
};

std::vector<ValidPayload> valid_payloads() {
    std::vector<ValidPayload> cases{};
    std::vector<std::byte> payload{};
    HostedLayerRecord layer{};
    layer.layer = 2U;
    layer.owner = 1U;
    layer.kind = HostedLayerKind::popup;
    layer.x = -12.5;
    layer.y = 40.0;
    layer.width = 120.0;
    layer.height = 80.0;
    layer.scale = 2.0;
    layer.title = "Popup \xE2\x9C\x93";
    encode_hosted_layer(payload, layer);
    cases.push_back(ValidPayload{"layer", &decode_layer, payload});
    encode_hosted_layer_id(payload, 7U);
    cases.push_back(ValidPayload{"layer id", &decode_layer_id, payload});
    HostedFrameRecord frame{};
    frame.slot = 1U;
    frame.width = 10U;
    frame.height = 10U;
    frame.row_bytes = 40U;
    encode_hosted_layer_frame(payload, 3U, frame);
    cases.push_back(ValidPayload{"layer frame", &decode_layer_frame, payload});
    HostedKeyRecord key{};
    key.physical_key = PhysicalKey::tab;
    encode_hosted_sequenced_key(payload, 99U, key);
    cases.push_back(ValidPayload{"sequenced key", &decode_sequenced_key, payload});
    HostedPointerRecord pointer{};
    pointer.x = 3.0;
    encode_hosted_layer_pointer(payload, 4U, pointer);
    cases.push_back(ValidPayload{"layer pointer", &decode_layer_pointer, payload});
    encode_hosted_layer_focus(payload, 5U, true);
    cases.push_back(ValidPayload{"layer focus", &decode_layer_focus, payload});
    encode_hosted_close_answer(payload, 6U, true);
    cases.push_back(ValidPayload{"close answer", &decode_close_answer, payload});
    HostedEnvironmentRecord environment{};
    environment.generation = 3U;
    environment.theme = "lodestone";
    environment.document = "doc2";
    environment.file_roots = {"/tmp/a", "/tmp/b"};
    environment.recovery_path = "/tmp/recovery";
    encode_hosted_environment(payload, environment);
    cases.push_back(ValidPayload{"environment", &decode_environment, payload});
    return cases;
}

void program_records_round_trip() {
    std::vector<std::byte> payload{};
    HostedLayerRecord layer{};
    layer.layer = 2U;
    layer.owner = 1U;
    layer.kind = HostedLayerKind::dialog;
    layer.modality = HostedLayerModality::document;
    layer.x = 8.0;
    layer.y = -4.0;
    layer.width = 300.0;
    layer.height = 200.0;
    layer.scale = 1.5;
    layer.title = "Save changes?";
    encode_hosted_layer(payload, layer);
    HostedLayerRecord back{};
    require(decode_hosted_layer(payload, back) && back.layer == 2U && back.owner == 1U &&
                back.kind == HostedLayerKind::dialog && back.modality == HostedLayerModality::document &&
                back.x == 8.0 && back.y == -4.0 && back.width == 300.0 && back.scale == 1.5 &&
                back.title == "Save changes?",
            "a layer record survives the wire");
    HostedKeyRecord key{};
    key.action = static_cast<std::uint32_t>(KeyAction::up);
    key.physical_key = PhysicalKey::f5;
    key.repeat = true;
    encode_hosted_sequenced_key(payload, 0x1234567890ULL, key);
    std::uint64_t sequence = 0U;
    HostedKeyRecord key_back{};
    require(decode_hosted_sequenced_key(payload, sequence, key_back) && sequence == 0x1234567890ULL &&
                key_back.physical_key == PhysicalKey::f5 && key_back.repeat,
            "a sequenced key survives the wire");
    HostedEnvironmentRecord environment{};
    environment.theme = "nacre";
    environment.file_roots = {"/data"};
    encode_hosted_environment(payload, environment);
    HostedEnvironmentRecord environment_back{};
    require(decode_hosted_environment(payload, environment_back) && environment_back.theme == "nacre" &&
                environment_back.file_roots.size() == 1U && environment_back.file_roots[0] == "/data",
            "an environment survives the wire");

    // A record the decoder would refuse is refused by the encoder too.
    bool threw = false;
    layer.owner = layer.layer;
    try {
        encode_hosted_layer(payload, layer);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    require(threw, "a layer that owns itself cannot be encoded");
}

void every_program_record_refuses_truncation_and_noise() {
    const std::vector<ValidPayload> cases = valid_payloads();
    for (const ValidPayload& entry : cases) {
        require((*entry.decode)(entry.payload).decoded, entry.name);
        // Every shorter prefix and one byte more are refused: the records
        // are exact.
        for (std::size_t length = 0U; length < entry.payload.size(); ++length) {
            const DecodeOutcome cut = (*entry.decode)(std::span<const std::byte>(entry.payload.data(), length));
            require(!cut.decoded, "a truncated program record is refused");
        }
        std::vector<std::byte> longer = entry.payload;
        longer.push_back(std::byte{0});
        require(!(*entry.decode)(longer).decoded, "a program record with a byte over is refused");
        // Noise: whatever decodes is in range.
        for (std::uint32_t seed = 1U; seed <= 2000U; ++seed) {
            const std::vector<std::byte> random = noise(seed, entry.payload.size());
            const DecodeOutcome outcome = (*entry.decode)(random);
            require(outcome.in_range, "noise never decodes into a record out of range");
        }
        // One flipped byte at a time: decoded or refused, never out of range.
        for (std::size_t index = 0U; index < entry.payload.size(); ++index) {
            std::vector<std::byte> flipped = entry.payload;
            flipped[index] = static_cast<std::byte>(static_cast<unsigned>(flipped[index]) ^ 0xA5U);
            require((*entry.decode)(flipped).in_range, "a flipped byte never decodes out of range");
        }
    }
}

void program_kinds_belong_to_program_sessions() {
    const std::vector<HostedMessageKind> child_kinds{
        HostedMessageKind::layer,         HostedMessageKind::layer_closed, HostedMessageKind::layer_frame,
        HostedMessageKind::key_unhandled, HostedMessageKind::request,      HostedMessageKind::published,
        HostedMessageKind::semantic_tree, HostedMessageKind::commands,     HostedMessageKind::close_answer,
        HostedMessageKind::automation_reply};
    const std::vector<HostedMessageKind> parent_kinds{
        HostedMessageKind::environment,   HostedMessageKind::layer_key,       HostedMessageKind::layer_text,
        HostedMessageKind::layer_pointer, HostedMessageKind::layer_focus,     HostedMessageKind::layer_dismiss,
        HostedMessageKind::answer,        HostedMessageKind::semantic_action, HostedMessageKind::close_query,
        HostedMessageKind::automation_call};
    for (const HostedMessageKind kind : child_kinds) {
        const std::uint32_t value = static_cast<std::uint32_t>(kind);
        require(!hosted_message_kind_valid(value, true, HostedRole::content),
                "a content session refuses every program kind");
        require(hosted_message_kind_valid(value, true, HostedRole::program), "a program session admits its kinds");
        require(!hosted_message_kind_valid(value, false, HostedRole::program), "a child kind never comes from a parent");
        std::vector<std::byte> stream{};
        append_hosted_message(stream, kind, std::vector<std::byte>{});
        HostedMessageReader content_reader(true, HostedRole::content);
        HostedMessage message{};
        content_reader.feed(stream);
        require(content_reader.next(message) == HostedReadResult::refused_kind,
                "the content reader refuses a program kind unread");
        HostedMessageReader program_reader(true, HostedRole::program);
        program_reader.feed(stream);
        require(program_reader.next(message) == HostedReadResult::message && message.kind == kind,
                "the program reader takes it");
    }
    for (const HostedMessageKind kind : parent_kinds) {
        const std::uint32_t value = static_cast<std::uint32_t>(kind);
        require(!hosted_message_kind_valid(value, false, HostedRole::content), "a content child refuses program kinds");
        require(hosted_message_kind_valid(value, false, HostedRole::program), "a program child admits them");
    }
    // The bulk kinds carry more than a semantics payload; the others do not.
    require(hosted_payload_limit(HostedMessageKind::semantic_tree) == hosted_bulk_maximum_payload_bytes &&
                hosted_payload_limit(HostedMessageKind::layer) == hosted_maximum_payload_bytes,
            "each kind has its own payload limit");
    std::vector<std::byte> oversized{};
    append_hosted_message(oversized, HostedMessageKind::layer, std::vector<std::byte>{});
    const std::uint32_t claimed = static_cast<std::uint32_t>(hosted_maximum_payload_bytes + 1U);
    oversized[8] = static_cast<std::byte>(claimed & 0xFFU);
    oversized[9] = static_cast<std::byte>((claimed >> 8U) & 0xFFU);
    oversized[10] = static_cast<std::byte>((claimed >> 16U) & 0xFFU);
    oversized[11] = static_cast<std::byte>((claimed >> 24U) & 0xFFU);
    HostedMessageReader reader(true, HostedRole::program);
    HostedMessage message{};
    reader.feed(oversized);
    require(reader.next(message) == HostedReadResult::refused_size,
            "a layer claiming a bulk kind's size is refused unread");
}

// -- the documents ---------------------------------------------------------------

struct Frame final {
    std::shared_ptr<Panel> root;
    std::shared_ptr<HostedDocument> document;
    std::shared_ptr<HostedDocument> sibling;
    std::shared_ptr<Button> after;
    std::unique_ptr<Window> window;
};

HostedDocumentOptions program_options(const std::string& mode, const std::vector<std::string>& extra = {}) {
    HostedDocumentOptions options{};
    options.executable = GUI_FORMS_HOSTED_PROGRAM_CHILD;
    options.arguments = {mode};
    options.arguments.insert(options.arguments.end(), extra.begin(), extra.end());
    options.slot_bytes = 1024U * 1024U;
    options.stop_grace = std::chrono::milliseconds(200);
    return options;
}

// A window with one document, a sibling document that runs `program`, and
// a button after them (the focus's next stop).
Frame open_frame(const char* id, const std::string& mode, const std::vector<std::string>& extra = {},
                 bool with_sibling = true) {
    Frame frame;
    const std::string prefix(id);
    frame.root = make_control<Panel>(StableId(prefix + ".root"));
    frame.document = make_control<HostedDocument>(StableId(prefix + ".doc1"));
    (*frame.document).set_requested_bounds({0.0, 0.0, 160.0, 120.0});
    (*frame.root).add_child(frame.document);
    if (with_sibling) {
        frame.sibling = make_control<HostedDocument>(StableId(prefix + ".doc2"));
        (*frame.sibling).set_requested_bounds({170.0, 0.0, 120.0, 90.0});
        (*frame.root).add_child(frame.sibling);
    }
    frame.after = make_control<Button>(StableId(prefix + ".after"), "After");
    (*frame.after).set_requested_bounds({0.0, 130.0, 80.0, 24.0});
    (*frame.root).add_child(frame.after);
    frame.window = std::make_unique<Window>(frame.root, Size{320.0, 200.0});
    (*frame.window).perform_layout();
    (*(*frame.document).surface()).set_stale_interval(FrameInterval::zero());
    (*(*frame.document).surface()).set_termination_grace(std::chrono::milliseconds(2000));
    (*frame.document).start(program_options(mode, extra));
    if (frame.sibling) {
        (*(*frame.sibling).surface()).set_stale_interval(FrameInterval::zero());
        (*(*frame.sibling).surface()).set_termination_grace(std::chrono::milliseconds(2000));
        (*frame.sibling).start(program_options("program"));
    }
    return frame;
}

template <typename Condition>
bool settle(Frame& frame, Condition done, std::chrono::milliseconds bound = std::chrono::milliseconds(8000)) {
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + bound;
    while (std::chrono::steady_clock::now() < deadline) {
        static_cast<void>((*frame.window).drain_posted_work());
        (*(*frame.document).surface()).check_watchdog(FrameClock::now());
        if (frame.sibling) (*(*frame.sibling).surface()).check_watchdog(FrameClock::now());
        if (done(frame)) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}

struct DocumentIs final {
    ContentSurfaceStatus wanted{};
    bool operator()(const Frame& frame) const { return (*frame.document).status() == wanted; }
};

struct SiblingIs final {
    ContentSurfaceStatus wanted{};
    bool operator()(const Frame& frame) const { return (*frame.sibling).status() == wanted; }
};

struct LogHas final {
    std::string wanted{};
    bool operator()(const Frame& frame) const {
        const std::string& log = (*(*frame.document).surface()).content_semantics().text;
        return (" " + log + " ").find(" " + wanted + " ") != std::string::npos;
    }
};

struct LayersOpen final {
    std::size_t wanted{};
    bool operator()(const Frame& frame) const { return (*frame.document).layers().size() == wanted; }
};

std::size_t count_token(const std::string& log, const std::string& token) {
    const std::string padded = " " + log + " ";
    const std::string needle = " " + token + " ";
    std::size_t count = 0U;
    std::size_t at = padded.find(needle);
    while (at != std::string::npos) {
        ++count;
        at = padded.find(needle, at + 1U);
    }
    return count;
}

void finish(Frame& frame) {
    (*frame.document).terminate();
    if (frame.sibling) (*frame.sibling).terminate();
    static_cast<void>(settle(frame, DocumentIs{ContentSurfaceStatus::ended}, std::chrono::milliseconds(4000)));
}

void a_program_document_shows_its_window_and_theme() {
    Frame frame = open_frame("program.live", "program", {}, false);
    require(settle(frame, DocumentIs{ContentSurfaceStatus::live}), "the program's document frame makes it live");
    require(settle(frame, LayersOpen{1U}), "the document layer is open");
    const std::string theme((*frame.window).theme().id());
    require(settle(frame, LogHas{"e" + theme}), "the frame's theme reached the program by name");
    require((*frame.document).title() == "Hosted program", "the document layer's title is the document's");
    finish(frame);
}

// The lost or doubled key class: every key reaches the program once, each
// returned key continues in the frame once, and a frame handler that takes
// a key first keeps it from the program.
struct TakeF6 final {
    void operator()(KeyEventArgs& arguments) const {
        if (arguments.physical_key == PhysicalKey::f6) arguments.handled = true;
    }
};

void keys_cross_once_and_unhandled_keys_come_back() {
    Frame frame = open_frame("program.keys", "program", {}, false);
    require(settle(frame, LayersOpen{1U}), "the program runs");
    Window& window = *frame.window;
    SubscriptionToken take = window.key_down().subscribe(TakeF6{});
    require(window.request_focus(frame.document), "the document takes the focus");
    require(settle(frame, LogHas{"f1"}), "the program heard the focus arrive");
    const std::vector<std::uint32_t> typed{PhysicalKey::a, PhysicalKey::b, PhysicalKey::f6, PhysicalKey::c};
    for (const std::uint32_t key : typed) {
        static_cast<void>(window.dispatch_key(KeyEvent{.action = KeyAction::down, .physical_key = key}));
        static_cast<void>(window.dispatch_key(KeyEvent{.action = KeyAction::up, .physical_key = key}));
    }
    require(settle(frame, LogHas{"ku" + std::to_string(PhysicalKey::c)}), "the keys reached the program");
    const std::string& log = (*(*frame.document).surface()).content_semantics().text;
    require(count_token(log, "kd" + std::to_string(PhysicalKey::a)) == 1U &&
                count_token(log, "kd" + std::to_string(PhysicalKey::b)) == 1U &&
                count_token(log, "kd" + std::to_string(PhysicalKey::c)) == 1U,
            "each key reached the program exactly once");
    require(count_token(log, "kd" + std::to_string(PhysicalKey::f6)) == 0U,
            "a key the frame took first never reaches the program");
    // Tab comes back unhandled and moves the focus past the document.
    static_cast<void>(window.dispatch_key(KeyEvent{.action = KeyAction::down, .physical_key = PhysicalKey::tab}));
    struct FocusOnAfter final {
        bool operator()(const Frame& candidate) const {
            return (*candidate.window).control_focused(candidate.after);
        }
    };
    require(settle(frame, FocusOnAfter{}), "a Tab the program returned moved the focus past the document");
    static_cast<void>(window.dispatch_key(KeyEvent{.action = KeyAction::up, .physical_key = PhysicalKey::tab}));
    require(settle(frame, LogHas{"f0"}), "the program heard the focus leave");
    const HostedDocumentStatistics statistics = (*frame.document).statistics();
    require(statistics.keys_returned >= 1U && statistics.returned_keys_resumed == 1U,
            "the returned Tab continued in the frame once");
    require(statistics.keys_returned <= statistics.keys_sent, "no key comes back that was not sent");
    require(count_token((*(*frame.document).surface()).content_semantics().text,
                        "kd" + std::to_string(PhysicalKey::tab)) == 1U,
            "the Tab reached the program once");
    finish(frame);
}

// A crash in every phase ends only its document.
void a_crash_in_any_phase_fails_only_its_document() {
    const std::vector<std::string> phases{"crash_hello", "crash_frame", "crash_popup", "crash_dialog"};
    for (const std::string& phase : phases) {
        Frame frame = open_frame(("program." + phase).c_str(), phase);
        require(settle(frame, SiblingIs{ContentSurfaceStatus::live}), "the sibling document runs");
        require(settle(frame, DocumentIs{ContentSurfaceStatus::failed}), "the crashed program fails its document");
        require(settle(frame, LayersOpen{0U}), "every layer of the crashed program is closed");
        const HostedDocumentStatistics statistics = (*frame.document).statistics();
        require(statistics.layers_closed == statistics.layers_opened, "no popup or sheet outlives its program");
        (*frame.window).perform_layout();
        require((*frame.sibling).status() == ContentSurfaceStatus::live, "the frame's other document goes on");
        finish(frame);
    }
}

void a_hung_program_goes_stale_and_is_ended() {
    Frame frame = open_frame("program.hang", "hang", {}, false);
    require(settle(frame, DocumentIs{ContentSurfaceStatus::live}), "the program shows its document before it hangs");
    (*(*frame.document).surface()).set_stale_interval(std::chrono::milliseconds(100));
    require(settle(frame, DocumentIs{ContentSurfaceStatus::stale}), "the watchdog marks the hung program stale");
    (*frame.document).terminate();
    require(settle(frame, DocumentIs{ContentSurfaceStatus::ended}, std::chrono::milliseconds(30000)),
            "terminate ends the hung process");
}

// Random payloads of every program kind, from a real process: the document
// ends failed (naming the protocol) or goes on; the sibling always goes on.
void broken_programs_fail_only_their_document() {
    const std::vector<std::uint32_t> kinds{6U, 7U, 8U, 9U, 10U, 11U, 12U, 13U, 14U, 15U};
    for (const std::uint32_t kind : kinds) {
        for (std::uint32_t seed = 1U; seed <= 3U; ++seed) {
            const std::string id = "program.fuzz." + std::to_string(kind) + "." + std::to_string(seed);
            Frame frame = open_frame(id.c_str(), "fuzz", {std::to_string(kind), std::to_string(seed)});
            require(settle(frame, SiblingIs{ContentSurfaceStatus::live}), "the sibling document runs");
            struct Decided final {
                bool operator()(const Frame& candidate) const {
                    const ContentSurfaceStatus status = (*candidate.document).status();
                    return status == ContentSurfaceStatus::failed || status == ContentSurfaceStatus::live;
                }
            };
            require(settle(frame, Decided{}), "the broken program's document is decided");
            if ((*frame.document).status() == ContentSurfaceStatus::failed) {
                require((*frame.document).failure().find("protocol") != std::string::npos,
                        "a breach names the protocol");
                require(settle(frame, LayersOpen{0U}), "the broken program's layers close");
            }
            require((*frame.sibling).status() == ContentSurfaceStatus::live, "the sibling is untouched");
            finish(frame);
        }
    }
}

// Lossless input: text the program never reads ends it, not the frame.
void a_program_that_stops_reading_is_ended() {
    Frame frame = open_frame("program.stall", "stall", {}, false);
    require(settle(frame, DocumentIs{ContentSurfaceStatus::live}), "the program shows its document");
    const std::string block(hosted_maximum_payload_bytes - 8U, 'x');
    HostedProgramLink link = (*frame.document).link();
    bool refused_while_connected = false;
    for (int index = 0; index < 32 && link.connected(); ++index) {
        const HostedSendResult result = link.send_text(block, false);
        refused_while_connected = refused_while_connected || result == HostedSendResult::refused;
    }
    require(!refused_while_connected, "lossless text is never refused for being much");
    require(settle(frame, DocumentIs{ContentSurfaceStatus::failed}), "a program that stopped reading is ended");
    require((*frame.document).failure().find("stopped reading") != std::string::npos,
            "the failure says the program stopped reading");
}

void a_press_outside_the_document_dismisses_its_popup() {
    Frame frame = open_frame("program.dismiss", "program", {}, false);
    require(settle(frame, LayersOpen{1U}), "the program runs");
    Window& window = *frame.window;
    require(window.request_focus(frame.document), "the document takes the focus");
    static_cast<void>(window.dispatch_key(KeyEvent{.action = KeyAction::down, .physical_key = PhysicalKey::p}));
    static_cast<void>(window.dispatch_key(KeyEvent{.action = KeyAction::up, .physical_key = PhysicalKey::p}));
    require(settle(frame, LayersOpen{2U}), "the popup opened as a frame overlay");
    // On the button, outside the document.
    const Point outside{40.0, 140.0};
    static_cast<void>(window.dispatch_pointer(PointerEvent{PointerAction::down, PointerButton::primary, outside}));
    static_cast<void>(window.dispatch_pointer(PointerEvent{PointerAction::up, PointerButton::primary, outside}));
    require(settle(frame, LogHas{"x2"}), "the program heard its popup dismissed");
    require(settle(frame, LayersOpen{1U}), "the popup closed");
    finish(frame);
}

void a_close_query_is_answered_and_the_program_ends() {
    Frame frame = open_frame("program.close", "program", {}, false);
    require(settle(frame, LayersOpen{1U}), "the program runs");
    struct Answer final {
        bool* answered;
        bool* allowed;
        void operator()(bool value) const {
            *answered = true;
            *allowed = value;
        }
    };
    bool answered = false;
    bool allowed = false;
    SubscriptionToken token = (*frame.document).close_answered().subscribe(Answer{&answered, &allowed});
    require((*frame.document).request_close(), "the close query is sent");
    struct Answered final {
        const bool* answered;
        bool operator()(const Frame&) const { return *answered; }
    };
    require(settle(frame, Answered{&answered}), "the program answered");
    require(allowed, "the program allowed the close");
    require(settle(frame, DocumentIs{ContentSurfaceStatus::ended}), "the program ended in order");
}

} // namespace

int main() {
    try {
        program_records_round_trip();
        every_program_record_refuses_truncation_and_noise();
        program_kinds_belong_to_program_sessions();
        a_program_document_shows_its_window_and_theme();
        keys_cross_once_and_unhandled_keys_come_back();
        a_crash_in_any_phase_fails_only_its_document();
        a_hung_program_goes_stale_and_is_ended();
        broken_programs_fail_only_their_document();
        a_program_that_stops_reading_is_ended();
        a_press_outside_the_document_dismisses_its_popup();
        a_close_query_is_answered_and_the_program_ends();
    } catch (const std::exception& error) {
        std::cerr << "hosted program tests failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "hosted program tests passed\n";
    return 0;
}
