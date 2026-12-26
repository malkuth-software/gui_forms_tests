// The hosted program the hosted-content tests start
// (gui_forms_hosted_content_tests). Its first argument picks how it behaves:
//
//   frames    publishes frames until asked to stop, then says goodbye and
//             exits 0; keeps a log of the input it receives as its
//             semantic text: "kd<code>" and "ku<code>" for keys, "t<text>"
//             and "c<text>" for committed and composing text, "pd", "pu"
//             and "pw" for pointer presses, releases and wheel (moves are
//             not logged), "f1" and "f0" for focus, separated by spaces
//   crash     publishes one frame, then crashes for real (SIGABRT on POSIX,
//             an unhandled illegal instruction, 0xC000001D, on Windows)
//   hang      publishes one frame, then ignores everything forever
//   garbage   writes bytes that are no message, then waits forever
//   oversize  publishes a frame larger than any frame may be, then frames
//   exit3     connects, then exits with status 3
//   standard3 connects, then exits with status 3 when standard input,
//             output and error are all open, 4 when any is closed
//   inherits3 connects, then exits with status 3 when it holds no copy of
//             the object its second argument names (POSIX "dev:ino" of a
//             file, Windows a pipe handle's value), 4 when it does
//   silent    never connects (the parent's start timeout ends it)
//   linger    connects, closes its channel, then waits forever (the parent
//             kills it after the stop grace)
//   arguments publishes its arguments after the mode, joined by '|', as its
//             semantic text, then frames (the command line round trip)

#include "gui_forms/content/hosted/hosted_client.hpp"
#include "gui_forms/events/input_events/input_events.hpp"

#if defined(_WIN32)
#if !defined(WIN32_LEAN_AND_MEAN)
#define WIN32_LEAN_AND_MEAN
#endif
#if !defined(NOMINMAX)
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <signal.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <stxlib/optional.hpp>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

using namespace gui_forms;

[[noreturn]] void wait_forever() {
    for (;;) std::this_thread::sleep_for(std::chrono::seconds(1));
}

// A real crash. On Windows, abort() may end the process with status 3
// through the C runtime instead of crashing it, so the program executes a
// trap instruction: an unhandled STATUS_ILLEGAL_INSTRUCTION (0xC000001D),
// which the hosted job turns into the exit code.
[[noreturn]] void crash_for_real() {
#if defined(_WIN32)
    __builtin_trap();
#else
    // A planned crash by SIGKILL: still a death by signal, which the frame counts as a crash, but
    // macOS writes no crash report for it and opens no crash dialog on the owner's screen.
    static_cast<void>(::kill(::getpid(), SIGKILL));
    std::abort();
#endif
}

// Whether standard input, output and error are all open: on Windows each
// standard handle names an object of a known type, on POSIX each of
// descriptors 0 to 2 is open.
bool standard_streams_open() {
#if defined(_WIN32)
    const std::array<DWORD, 3> which{STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE};
    for (const DWORD standard : which) {
        const HANDLE handle = GetStdHandle(standard);
        if (handle == nullptr || handle == INVALID_HANDLE_VALUE) return false;
        if (GetFileType(handle) == FILE_TYPE_UNKNOWN) return false;
    }
    return true;
#else
    bool all_open = true;
    for (int standard = 0; standard <= 2; ++standard) {
        if (fcntl(standard, F_GETFD) == -1) all_open = false;
    }
    return all_open;
#endif
}

// Whether this process holds the object `token` names: on POSIX a
// descriptor whose device and inode are "dev:ino", on Windows the pipe
// handle whose value it is (inherited handles keep their values).
bool holds_planted_object(const std::string& token) {
#if defined(_WIN32)
    const HANDLE handle = reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(std::stoull(token)));
    const std::array<DWORD, 3> which{STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE};
    for (const DWORD standard : which) {
        if (GetStdHandle(standard) == handle) return false;
    }
    DWORD flags = 0U;
    const bool held = GetHandleInformation(handle, &flags) != FALSE && GetFileType(handle) == FILE_TYPE_PIPE;
    return held;
#else
    const std::size_t colon = token.find(':');
    if (colon == std::string::npos) return true;
    const unsigned long long device = std::stoull(token.substr(0U, colon));
    const unsigned long long inode = std::stoull(token.substr(colon + 1U));
    const long limit = sysconf(_SC_OPEN_MAX);
    const int last = limit > 0 && limit < 65536L ? static_cast<int>(limit) : 65536;
    for (int descriptor = 0; descriptor < last; ++descriptor) {
        struct stat seen{};
        if (fstat(descriptor, &seen) != 0) continue;
        if (static_cast<unsigned long long>(seen.st_dev) == device &&
            static_cast<unsigned long long>(seen.st_ino) == inode) {
            return true;
        }
    }
    return false;
#endif
}

// Writes `bytes` to the channel outside the protocol.
void write_raw(HostedClient& client, std::span<const std::byte> bytes) {
#if defined(_WIN32)
    // The channel is overlapped and served by the client's io loop through
    // its completion port (hosted_client.hpp, channel_handle): the event's
    // low bit keeps this write's completion away from the loop.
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

// Fills `slot` with one opaque colour at the requested size (32 by 32
// before any request), bounded by the slot, and publishes it.
bool publish_frame(HostedClient& client, std::uint32_t slot, std::uint8_t shade) {
    const HostedConfigureRecord request = client.request();
    std::uint32_t width = request.width == 0U ? 32U : request.width;
    std::uint32_t height = request.height == 0U ? 32U : request.height;
    while (static_cast<std::uint64_t>(width) * height * 4U > client.slot_bytes()) {
        width = width / 2U + 1U;
        height = height / 2U + 1U;
    }
    const std::uint64_t row_bytes = static_cast<std::uint64_t>(width) * 4U;
    const std::span<std::byte> pixels = client.slot_pixels(slot);
    const std::size_t used = static_cast<std::size_t>(row_bytes * height);
    for (std::size_t offset = 0U; offset + 4U <= used; offset += 4U) {
        pixels[offset] = static_cast<std::byte>(shade);
        pixels[offset + 1U] = static_cast<std::byte>(96U);
        pixels[offset + 2U] = static_cast<std::byte>(48U);
        pixels[offset + 3U] = static_cast<std::byte>(255U);
    }
    HostedFrameRecord record{};
    record.slot = slot;
    record.width = width;
    record.height = height;
    record.opaque = true;
    record.row_bytes = row_bytes;
    const bool sent = client.publish(record);
    return sent;
}

bool publish_one(HostedClient& client) {
    const stxlib::Optional<std::uint32_t> slot = client.acquire_slot(std::chrono::milliseconds(1000));
    if (slot.absent()) return false;
    const bool sent = publish_frame(client, (*slot.value()), 200U);
    return sent;
}

// The log's token for one input event; empty for one not logged.
std::string input_token(const HostedClientInput& event) {
    switch (event.kind) {
    case HostedMessageKind::key: {
        const char* const prefix = event.key.action == static_cast<std::uint32_t>(KeyAction::up) ? "ku" : "kd";
        return std::string(prefix) + std::to_string(event.key.physical_key);
    }
    case HostedMessageKind::text: return std::string(event.composing ? "c" : "t") + event.text;
    case HostedMessageKind::pointer:
        if (event.pointer.action == static_cast<std::uint32_t>(PointerAction::down)) return "pd";
        if (event.pointer.action == static_cast<std::uint32_t>(PointerAction::up)) return "pu";
        if (event.pointer.action == static_cast<std::uint32_t>(PointerAction::wheel)) return "pw";
        return std::string{};
    case HostedMessageKind::focus: return event.focused ? "f1" : "f0";
    default:
        // The other kinds (the child's own messages, resize, goodbye) are not
        // input the log records.
        return std::string{};
    }
}

// The longest log the child keeps; older tokens are not trimmed, later
// ones are not logged.
constexpr std::size_t input_log_limit = 4096U;

int run_frames(HostedClient& client) {
    std::vector<HostedClientInput> input{};
    std::string log{};
    std::uint8_t shade = 0U;
    while (client.pump(std::chrono::milliseconds(20))) {
        input.clear();
        client.take_input(input);
        bool logged = false;
        for (const HostedClientInput& event : input) {
            const std::string token = input_token(event);
            if (token.empty() || log.size() + token.size() + 1U > input_log_limit) continue;
            if (!log.empty()) log.push_back(' ');
            log += token;
            logged = true;
        }
        if (logged) {
            const ContentSemantics answer{"Hosted child", log, ""};
            static_cast<void>(client.publish_semantics(answer));
        }
        const stxlib::Optional<std::uint32_t> slot = client.acquire_slot(std::chrono::milliseconds(0));
        if (slot.present()) {
            static_cast<void>(publish_frame(client, (*slot.value()), shade));
            shade = static_cast<std::uint8_t>(shade + 8U);
        } else {
            static_cast<void>(client.heartbeat());
        }
    }
    static_cast<void>(client.goodbye());
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    const std::string_view mode = argc > 1 ? std::string_view(argv[1]) : std::string_view("frames");
    if (mode == "silent") wait_forever();
    std::unique_ptr<HostedClient> client = HostedClient::connect();
    if (!client) return 2;
    if (mode == "exit3") return 3;
    if (mode == "linger") {
        // The destructor closes the channel; the process stays.
        client.reset();
        wait_forever();
    }
    if (mode == "inherits3") {
        const int status = argc > 2 && !holds_planted_object(argv[2]) ? 3 : 4;
        return status;
    }
    if (mode == "standard3") {
        const int status = standard_streams_open() ? 3 : 4;
        return status;
    }
    if (mode == "crash") {
        static_cast<void>(publish_one(*client));
        crash_for_real();
    }
    if (mode == "hang") {
        static_cast<void>(publish_one(*client));
        wait_forever();
    }
    if (mode == "garbage") {
        const std::vector<std::byte> nonsense(16U, std::byte{0xFF});
        write_raw(*client, nonsense);
        wait_forever();
    }
    if (mode == "oversize") {
        const stxlib::Optional<std::uint32_t> slot = (*client).acquire_slot(std::chrono::milliseconds(1000));
        if (slot.present()) {
            HostedFrameRecord record{};
            record.slot = (*slot.value());
            record.width = 20000U;
            record.height = 1U;
            record.opaque = true;
            record.row_bytes = 20000U * 4U;
            static_cast<void>((*client).publish(record));
        }
    }
    if (mode == "arguments") {
        std::string joined{};
        for (int index = 2; index < argc; ++index) {
            if (index > 2) joined.push_back('|');
            joined += argv[index];
        }
        const ContentSemantics answer{"Hosted child", joined, ""};
        static_cast<void>((*client).publish_semantics(answer));
    }
    const int status = run_frames(*client);
    return status;
}
