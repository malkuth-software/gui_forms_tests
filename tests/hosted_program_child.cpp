// The hosted program the frame program tests start
// (gui_forms_hosted_program_tests): a program in the program role
// (hosted_program.hpp) written straight on HostedClient, so each phase of
// its life can be chosen. Its first argument picks how it behaves:
//
//   program        shows its document layer and frames until asked to
//                  stop; keeps a log of what it receives as its semantic
//                  text: "kd<code>"/"ku<code>" for keys, "t<text>" for
//                  text, "pd<layer>"/"pu<layer>" for presses, "f1"/"f0" for
//                  the document's focus, "e<theme>" for the environment,
//                  "x<layer>" for a dismissal. Tab and F5 come back
//                  unhandled (the frame resumes them); every other key is
//                  handled. P opens a popup layer (2), D a modal dialog
//                  layer (3), Escape closes both. A close query is answered
//                  yes, then the program says goodbye and exits 0.
//   crash_hello    crashes before it connects
//   crash_frame    connects, shows its document layer, writes half a frame
//                  into a slot and crashes before sending it
//   crash_popup    shows its document and a popup layer, then crashes
//   crash_dialog   shows its document and a dialog layer, then crashes
//   hang           shows its document and one frame, then ignores
//                  everything forever
//   fuzz <kind> <seed>
//                  shows its document, then sends one message of the
//                  program kind <kind> (a number) whose payload is <seed>'s
//                  bytes, then frames as `program` does
//   stall          shows its document, then never reads again (the frame's
//                  lossless input must end it, not drop what it sends)
//   tree           as `program`, and publishes the document's semantic tree
//                  (hosted_program_trees.hpp, seed 1), the next seed's at
//                  each N, and seed+100's for the popup when P opens it;
//                  logs a semantic action as "s<layer>:<control>:<virtual
//                  child>:<action>" and a menu command as "m<item>"; M sends
//                  its main menu (File: Open, Recent: One; Edit: Undo), U
//                  publishes its state unsaved with the hand cursor
//   requests       as `program`; R raises three requests (open file,
//                  folder, colour) and logs each answer as
//                  "a<request>:<outcome>"
//   requests_crash raises the three requests at once, then crashes
//
// After the mode, `--pid <file>` writes the process's ID to <file> first
// (the lifecycle tests look for orphans with it), and says so on its
// standard output and error (the document's log must hold both).

#include "gui_forms/content/hosted/hosted_client.hpp"
#include "gui_forms/content/hosted/hosted_protocol.hpp"
#include "gui_forms/components/context_menu/context_menu.hpp"
#include "gui_forms/content/hosted/hosted_program_wire.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "hosted_program_trees.hpp"

#if defined(_WIN32)
#if !defined(WIN32_LEAN_AND_MEAN)
#define WIN32_LEAN_AND_MEAN
#endif
#if !defined(NOMINMAX)
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

#include <stxlib/optional.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

using namespace gui_forms;

constexpr std::uint32_t document_layer = 1U;
constexpr std::uint32_t popup_layer = 2U;
constexpr std::uint32_t dialog_layer = 3U;

[[noreturn]] void wait_forever() {
    for (;;) std::this_thread::sleep_for(std::chrono::seconds(1));
}

[[noreturn]] void crash_for_real() {
#if defined(_WIN32)
    __builtin_trap();
#else
    std::abort();
#endif
}

// Writes `bytes` to the channel outside the protocol (as hosted_child.cpp
// does).
void write_raw(HostedClient& client, std::span<const std::byte> bytes) {
#if defined(_WIN32)
    const HANDLE channel = reinterpret_cast<HANDLE>(client.channel_handle());
    const HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (event == nullptr) return;
    OVERLAPPED overlapped{};
    overlapped.hEvent = reinterpret_cast<HANDLE>(reinterpret_cast<std::uintptr_t>(event) | 1U);
    const BOOL written = WriteFile(channel, bytes.data(), static_cast<DWORD>(bytes.size()), nullptr, &overlapped);
    if (written != FALSE || GetLastError() == ERROR_IO_PENDING) {
        DWORD transferred = 0U;
        static_cast<void>(WaitForSingleObject(event, INFINITE));
        static_cast<void>(GetOverlappedResult(channel, &overlapped, &transferred, FALSE));
    }
    static_cast<void>(CloseHandle(event));
#else
    static_cast<void>(write(client.channel_descriptor(), bytes.data(), bytes.size()));
#endif
}

// The document's size: the configured one, or 64 by 48 before any.
void document_size(const HostedClient& client, std::uint32_t& width, std::uint32_t& height) {
    const HostedConfigureRecord request = client.request();
    width = request.width == 0U ? 64U : request.width;
    height = request.height == 0U ? 48U : request.height;
    while (static_cast<std::uint64_t>(width) * height * 4U > client.slot_bytes()) {
        width = width / 2U + 1U;
        height = height / 2U + 1U;
    }
}

bool show_layer(HostedClient& client, std::uint32_t layer, HostedLayerKind kind, double x, double y, double width,
                double height, const char* title) {
    HostedLayerRecord record{};
    record.layer = layer;
    record.owner = layer == document_layer ? 0U : document_layer;
    record.kind = kind;
    record.modality = kind == HostedLayerKind::dialog ? HostedLayerModality::document : HostedLayerModality::none;
    record.x = x;
    record.y = y;
    record.width = width;
    record.height = height;
    record.scale = 1.0;
    record.title = title;
    const bool sent = client.publish_layer(record);
    return sent;
}

// Fills a slot with one opaque colour and sends it for `layer` (the
// document's frames go as plain frames).
bool paint_layer(HostedClient& client, std::uint32_t layer, std::uint32_t width, std::uint32_t height,
                 std::uint8_t shade) {
    const stxlib::Optional<std::uint32_t> slot = client.acquire_slot(std::chrono::milliseconds(1000));
    if (slot.absent()) return false;
    const std::span<std::byte> pixels = client.slot_pixels(*slot.value());
    const std::size_t used = static_cast<std::size_t>(width) * height * 4U;
    for (std::size_t offset = 0U; offset + 4U <= used && offset + 4U <= pixels.size(); offset += 4U) {
        pixels[offset] = static_cast<std::byte>(shade);
        pixels[offset + 1U] = static_cast<std::byte>(64U);
        pixels[offset + 2U] = static_cast<std::byte>(32U);
        pixels[offset + 3U] = static_cast<std::byte>(255U);
    }
    HostedFrameRecord record{};
    record.slot = *slot.value();
    record.width = width;
    record.height = height;
    record.opaque = true;
    record.row_bytes = static_cast<std::uint64_t>(width) * 4U;
    const bool sent = layer == document_layer ? client.publish(record) : client.publish_layer_frame(layer, record);
    return sent;
}

bool show_document(HostedClient& client) {
    std::uint32_t width = 0U;
    std::uint32_t height = 0U;
    document_size(client, width, height);
    const bool shown = show_layer(client, document_layer, HostedLayerKind::document, 0.0, 0.0,
                                  static_cast<double>(width), static_cast<double>(height), "Hosted program") &&
                       paint_layer(client, document_layer, width, height, 120U);
    return shown;
}

bool show_popup(HostedClient& client) {
    const bool shown = show_layer(client, popup_layer, HostedLayerKind::popup, 10.0, 10.0, 40.0, 30.0, "") &&
                       paint_layer(client, popup_layer, 40U, 30U, 200U);
    return shown;
}

bool show_dialog(HostedClient& client) {
    const bool shown = show_layer(client, dialog_layer, HostedLayerKind::dialog, 8.0, 6.0, 48.0, 36.0, "Dialog") &&
                       paint_layer(client, dialog_layer, 48U, 36U, 160U);
    return shown;
}

constexpr std::size_t input_log_limit = 8192U;

void log_token(std::string& log, const std::string& token, bool& logged) {
    if (token.empty() || log.size() + token.size() + 1U > input_log_limit) return;
    if (!log.empty()) log.push_back(' ');
    log += token;
    logged = true;
}

// The three requests the frame must answer or revoke, from request
// `first` on, owned by the document layer.
void raise_requests(HostedClient& client, std::uint64_t first) {
    const HostedRequestKind kinds[] = {HostedRequestKind::open_file, HostedRequestKind::folder,
                                       HostedRequestKind::color};
    for (std::uint64_t index = 0U; index < 3U; ++index) {
        HostedRequestRecord request{};
        request.request = first + index;
        request.layer = document_layer;
        request.kind = kinds[index];
        request.title = "Request " + std::to_string(first + index);
        if (request.kind == HostedRequestKind::open_file) {
            request.filters = {"Text\ttxt;md"};
        }
        static_cast<void>(client.publish_request(request));
    }
}

// The main menu M sends: File (Open, Recent > One), Edit (Undo).
HostedMenuRecord sample_menu() {
    HostedMenuRecord menu{};
    const std::uint32_t command = static_cast<std::uint32_t>(MenuItemKind::command);
    const std::uint32_t submenu = static_cast<std::uint32_t>(MenuItemKind::submenu);
    menu.items.push_back(HostedMenuItemRecord{"file", "", submenu, "File", "", true, false});
    menu.items.push_back(HostedMenuItemRecord{"file.open", "file", command, "Open", "Ctrl+O", true, false});
    menu.items.push_back(HostedMenuItemRecord{"file.recent", "file", submenu, "Recent", "", true, false});
    menu.items.push_back(HostedMenuItemRecord{"file.recent.one", "file.recent", command, "One", "", true, false});
    menu.items.push_back(HostedMenuItemRecord{"edit", "", submenu, "Edit", "", true, false});
    menu.items.push_back(HostedMenuItemRecord{"edit.undo", "edit", command, "Undo", "Ctrl+Z", false, false});
    return menu;
}

// Whether the program leaves `key` to the frame.
bool returned_to_frame(const HostedKeyRecord& key) {
    const bool returned = key.physical_key == PhysicalKey::tab || key.physical_key == PhysicalKey::f5;
    return returned;
}

int run_program(HostedClient& client, std::string_view mode) {
    std::vector<HostedClientInput> input{};
    std::string log{};
    bool popup = false;
    bool dialog = false;
    std::uint8_t shade = 0U;
    const bool trees = mode == "tree";
    std::uint32_t seed = 1U;
    std::uint64_t next_request = 1U;
    if (trees) {
        static_cast<void>(client.publish_semantic_tree(document_layer, hosted_program_trees::published_tree(seed)));
    }
    while (client.pump(std::chrono::milliseconds(20))) {
        input.clear();
        client.take_input(input);
        bool logged = false;
        bool closing = false;
        for (const HostedClientInput& event : input) {
            switch (event.kind) {
            case HostedMessageKind::layer_key: {
                const bool down = event.key.action == static_cast<std::uint32_t>(KeyAction::down);
                log_token(log, std::string(down ? "kd" : "ku") + std::to_string(event.key.physical_key), logged);
                if (returned_to_frame(event.key)) {
                    static_cast<void>(client.return_key(event.sequence, event.key));
                } else if (down && event.key.physical_key == PhysicalKey::p && !popup) {
                    popup = show_popup(client);
                    if (popup && trees) {
                        static_cast<void>(client.publish_semantic_tree(
                            popup_layer, hosted_program_trees::sample_tree(seed + 100U, 40U, 8U)));
                    }
                } else if (down && trees && event.key.physical_key == PhysicalKey::n) {
                    ++seed;
                    static_cast<void>(
                        client.publish_semantic_tree(document_layer, hosted_program_trees::published_tree(seed)));
                } else if (down && trees && event.key.physical_key == PhysicalKey::m) {
                    static_cast<void>(client.publish_menu(sample_menu()));
                } else if (down && trees && event.key.physical_key == PhysicalKey::u) {
                    HostedPublishedRecord state{};
                    state.cursor = static_cast<std::uint32_t>(CursorKind::hand);
                    state.unsaved = true;
                    static_cast<void>(client.publish_state(state));
                } else if (down && mode == "requests" && event.key.physical_key == PhysicalKey::r) {
                    raise_requests(client, next_request);
                    next_request += 3U;
                } else if (down && event.key.physical_key == PhysicalKey::d && !dialog) {
                    dialog = show_dialog(client);
                } else if (down && event.key.physical_key == PhysicalKey::escape) {
                    if (popup) static_cast<void>(client.close_layer(popup_layer));
                    if (dialog) static_cast<void>(client.close_layer(dialog_layer));
                    popup = false;
                    dialog = false;
                }
                break;
            }
            case HostedMessageKind::layer_text:
                log_token(log, "t" + event.text, logged);
                break;
            case HostedMessageKind::layer_pointer:
                if (event.pointer.action == static_cast<std::uint32_t>(PointerAction::down)) {
                    log_token(log, "pd" + std::to_string(event.layer), logged);
                } else if (event.pointer.action == static_cast<std::uint32_t>(PointerAction::up)) {
                    log_token(log, "pu" + std::to_string(event.layer), logged);
                }
                break;
            case HostedMessageKind::layer_focus:
                if (event.layer == document_layer) log_token(log, event.focused ? "f1" : "f0", logged);
                break;
            case HostedMessageKind::layer_dismiss:
                log_token(log, "x" + std::to_string(event.layer), logged);
                static_cast<void>(client.close_layer(event.layer));
                if (event.layer == popup_layer) popup = false;
                if (event.layer == dialog_layer) dialog = false;
                break;
            case HostedMessageKind::environment:
                log_token(log, "e" + event.environment.theme, logged);
                break;
            case HostedMessageKind::answer: {
                HostedAnswerRecord answer{};
                if (decode_hosted_answer(event.payload, answer)) {
                    log_token(log,
                              "a" + std::to_string(answer.request) + ":" +
                                  std::to_string(static_cast<std::uint32_t>(answer.outcome)),
                              logged);
                }
                break;
            }
            case HostedMessageKind::semantic_action: {
                HostedSemanticActionRecord action{};
                if (!decode_hosted_semantic_action(event.payload, action)) {
                    break;
                }
                if (action.layer == 0U) {
                    log_token(log, "m" + action.virtual_child, logged);
                } else {
                    log_token(log,
                              "s" + std::to_string(action.layer) + ":" + std::to_string(action.control) + ":" +
                                  action.virtual_child + ":" +
                                  std::to_string(static_cast<std::uint32_t>(action.action)),
                              logged);
                }
                break;
            }
            case HostedMessageKind::close_query:
                static_cast<void>(client.answer_close(event.query, true));
                closing = true;
                break;
            default:
                break;
            }
        }
        if (logged) {
            const ContentSemantics answer{"Hosted program", log, ""};
            static_cast<void>(client.publish_semantics(answer));
        }
        if (closing) break;
        std::uint32_t width = 0U;
        std::uint32_t height = 0U;
        document_size(client, width, height);
        const stxlib::Optional<std::uint32_t> free_slot = client.acquire_slot(std::chrono::milliseconds(0));
        if (free_slot.present()) {
            static_cast<void>(paint_layer(client, document_layer, width, height, shade));
            shade = static_cast<std::uint8_t>(shade + 8U);
        } else {
            static_cast<void>(client.heartbeat());
        }
    }
    static_cast<void>(client.goodbye());
    return 0;
}

// The seed's payload: a reproducible byte string of 0 to 96 bytes.
std::vector<std::byte> fuzz_payload(std::uint32_t seed) {
    std::uint32_t state = seed * 2654435761U + 1U;
    const std::size_t length = static_cast<std::size_t>(state % 97U);
    std::vector<std::byte> bytes(length);
    for (std::size_t index = 0U; index < length; ++index) {
        state = state * 1664525U + 1013904223U;
        bytes[index] = static_cast<std::byte>(state >> 24U);
    }
    return bytes;
}

void write_pid(int argc, char** argv) {
    for (int index = 2; index + 1 < argc; ++index) {
        if (std::string_view(argv[index]) != "--pid") continue;
        std::ofstream file(argv[index + 1], std::ios::binary | std::ios::trunc);
#if defined(_WIN32)
        file << static_cast<unsigned long>(GetCurrentProcessId());
#else
        file << static_cast<long>(getpid());
#endif
        std::fputs("hosted child output: started\n", stdout);
        std::fflush(stdout);
        std::fputs("hosted child error: started\n", stderr);
        std::fflush(stderr);
    }
}

} // namespace

int main(int argc, char** argv) {
    const std::string_view mode = argc > 1 ? std::string_view(argv[1]) : std::string_view("program");
    write_pid(argc, argv);
    if (mode == "crash_hello") crash_for_real();
    std::unique_ptr<HostedClient> client = HostedClient::connect();
    if (!client || (*client).role() != HostedRole::program) return 2;
    // The configure follows the hello.
    for (int turn = 0; turn < 100 && (*client).request().width == 0U; ++turn) {
        if (!(*client).pump(std::chrono::milliseconds(20))) return 0;
    }
    if (mode == "crash_frame") {
        static_cast<void>(show_layer(*client, document_layer, HostedLayerKind::document, 0.0, 0.0, 64.0, 48.0, "Doc"));
        const stxlib::Optional<std::uint32_t> slot = (*client).acquire_slot(std::chrono::milliseconds(1000));
        if (slot.present()) {
            const std::span<std::byte> pixels = (*client).slot_pixels(*slot.value());
            for (std::size_t offset = 0U; offset < pixels.size() / 2U; ++offset) pixels[offset] = std::byte{0x7F};
        }
        crash_for_real();
    }
    if (!show_document(*client)) return 3;
    if (mode == "crash_popup") {
        static_cast<void>(show_popup(*client));
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        crash_for_real();
    }
    if (mode == "crash_dialog") {
        static_cast<void>(show_dialog(*client));
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        crash_for_real();
    }
    if (mode == "requests_crash") {
        raise_requests(*client, 1U);
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        crash_for_real();
    }
    if (mode == "hang") wait_forever();
    if (mode == "stall") wait_forever();
    if (mode == "fuzz" && argc > 3) {
        const std::uint32_t kind = static_cast<std::uint32_t>(std::strtoul(argv[2], nullptr, 10));
        const std::uint32_t seed = static_cast<std::uint32_t>(std::strtoul(argv[3], nullptr, 10));
        const std::vector<std::byte> payload = fuzz_payload(seed);
        std::vector<std::byte> message{};
        append_hosted_message(message, static_cast<HostedMessageKind>(kind), payload);
        // Written beside the client's own messages, as a broken program
        // would write them.
        write_raw(*client, message);
    }
    const int code = run_program(*client, mode);
    return code;
}
