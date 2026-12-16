// Hosted content (owner decisions 2026-11-13, "The two topologies"): a
// sub-surface program in its own process, frames through shared memory,
// input through a channel, behind ContentSurface. The protocol checks and
// the process cases run on macOS, Linux and Windows, starting
// gui_forms_hosted_child (tests/hosted_child.cpp) in its modes: a program
// that publishes and answers input, one that crashes for real, one that
// hangs, one that writes garbage, one whose frame is too large, one that
// exits with a status, one that never connects, and one that reports the
// arguments it was given. The channel itself (hosted_channel.hpp, the io
// layer) is checked directly: bytes both ways, pushback when the receiver
// does not take, wake, and a flushing close; and the worker's wake on a new
// request, the stop and nothing else (HostedRequestWake: the worker has no
// look of its own; on Windows the program's exit is its job's message, see
// STXlib's io_tests watch_job_events; on POSIX the parent's end stays open
// after the program's end and hears its exit from the loop's process
// watch, then reaps it once, see watch_process_events there). A program that
// closes its channel and lingers is killed after the stop grace.

#include "gui_forms/content/hosted/hosted_content.hpp"
#include "gui_forms/content/hosted/hosted_protocol.hpp"
#include "gui_forms/content/types/content_types.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/content_surface.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/event/subscription_token/subscription_token.hpp"
#include "gui_forms/window/window.hpp"
#include "headless_host.hpp"
#include "src/core/content/channel/content_channel.hpp"
#include "src/core/content/hosted/hosted_channel.hpp"
#include "support/test_paths.hpp"

#include <stxlib/result.hpp>
#include <stxlib/text.hpp>
#include <stxlib/threads.hpp>
#include <stxlib/transcode.hpp>
#include <stxlib/types.hpp>
#include <stxlib/vector.hpp>

#if defined(_WIN32)
#if !defined(WIN32_LEAN_AND_MEAN)
#define WIN32_LEAN_AND_MEAN
#endif
#if !defined(NOMINMAX)
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace gui_forms;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// -- the channel on the io layer (hosted_channel.hpp) ----------------------------

// Two connected channel ends as the platform makes them: a socket pair, or
// an overlapped byte-mode named pipe and its client end.
bool channel_handles(std::int64_t& first, std::int64_t& second, stxlib::io::HandleKind& kind) {
#if defined(_WIN32)
    // One pipe per call: each is made as the first and only instance.
    static std::atomic<int> made{0};
    const int index = ++made;
    // The name is UTF-8 converted by STXlib at the host edge
    // (stxlib/transcode.hpp), then terminated for the wide calls.
    const std::string name_text = "\\\\.\\pipe\\gui_forms_hosted_channel_test." +
                                  std::to_string(GetCurrentProcessId()) + "." + std::to_string(index);
    const stxlib::OperationResult<stxlib::TextView> checked =
        stxlib::validate_utf8(name_text.data(), name_text.size());
    if (!checked.succeeded()) return false;
    stxlib::OperationResult<stxlib::Vector<stxlib::u16>> converted = stxlib::utf16_of(*checked.value());
    if (!converted.succeeded()) return false;
    stxlib::Vector<stxlib::u16> name_units = std::move(converted).take_value();
    if (!name_units.push_copy(stxlib::u16{0}).succeeded()) return false;
    const LPCWSTR name = reinterpret_cast<LPCWSTR>(name_units.begin());
    const HANDLE server = CreateNamedPipeW(name, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED |
                                                             FILE_FLAG_FIRST_PIPE_INSTANCE,
                                           PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                                           1U, 64U * 1024U, 64U * 1024U, 0U, nullptr);
    if (server == INVALID_HANDLE_VALUE) return false;
    const HANDLE client = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0U, nullptr, OPEN_EXISTING,
                                      FILE_FLAG_OVERLAPPED, nullptr);
    if (client == INVALID_HANDLE_VALUE) {
        static_cast<void>(CloseHandle(server));
        return false;
    }
    first = static_cast<std::int64_t>(reinterpret_cast<std::uintptr_t>(server));
    second = static_cast<std::int64_t>(reinterpret_cast<std::uintptr_t>(client));
    kind = stxlib::io::HandleKind::pipe;
#else
    int pair[2] = {-1, -1};
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair) != 0) return false;
    first = pair[0];
    second = pair[1];
    kind = stxlib::io::HandleKind::socket;
#endif
    return true;
}

// The byte at `index` of the test's stream: a pattern a lost, repeated or
// reordered piece breaks.
std::byte pattern_byte(std::size_t index) {
    return static_cast<std::byte>(index % 251U);
}

// Waits on the channel's own progress (bytes, its end, a wake) with no
// bound of the test's: a hang is the watchdog's and the ctest cap's, and a
// wait that does not return at once says what it waits for, once.
void wait_ready(gui_forms::detail::HostedChannel& channel, const char* what) {
    if (channel.wait(std::chrono::milliseconds(0)) == gui_forms::detail::HostedWait::ready) return;
    std::cerr << "hosted content tests: waiting for " << what << '\n';
    require(channel.wait(gui_forms::detail::hosted_no_bound) == gui_forms::detail::HostedWait::ready, what);
}

// Bytes cross both ways; the receiver pushes back once its inbox is full,
// so the sender's lanes fill, and every byte arrives in order once it
// takes; wake ends a wait; a flushing close ends the peer after the last
// byte, and a closed channel refuses sends.
void the_channel_crosses_pushes_back_and_ends() {
    std::string error{};
    const std::shared_ptr<stxlib::io::LoopThread> loop = gui_forms::detail::acquire_hosted_loop(error);
    require(loop != nullptr, "the hosted loop starts");
    require(gui_forms::detail::acquire_hosted_loop(error) == loop, "one hosted loop per process");
    std::int64_t first_handle = -1;
    std::int64_t second_handle = -1;
    stxlib::io::HandleKind kind = stxlib::io::HandleKind::socket;
    require(channel_handles(first_handle, second_handle, kind), "a connected pair of handles");
    const std::shared_ptr<gui_forms::detail::HostedChannel> sender =
        gui_forms::detail::HostedChannel::adopt((*loop).loop(), first_handle, kind, error);
    const std::shared_ptr<gui_forms::detail::HostedChannel> receiver =
        gui_forms::detail::HostedChannel::adopt((*loop).loop(), second_handle, kind, error);
    require(sender != nullptr && receiver != nullptr, "both ends join the loop");

    const std::vector<std::byte> hello{std::byte{'h'}, std::byte{'i'}};
    require((*receiver).send_all(hello), "a small send");
    std::vector<std::byte> got{};
    while (got.size() < hello.size()) {
        wait_ready(*sender, "bytes arrive");
        static_cast<void>((*sender).take(got));
    }
    require(got == hello, "the bytes cross the other way intact");

    // Pushback: nothing is taken, so the receiver holds and the lanes fill.
    const std::size_t total = gui_forms::detail::hosted_channel_inbox_bytes * 3U;
    std::vector<std::byte> stream(total);
    for (std::size_t index = 0U; index < total; ++index) stream[index] = pattern_byte(index);
    // The sender sends until the pushback holds for good, seen in the
    // loop's states, not sampled after a pause: the receiver's window is
    // full (it answered would_block and reads are paused), the sender's
    // lanes refused the next piece, and its write waits on the full kernel
    // buffer. Nothing reads any more, so that state holds. (A lane or so may
    // stay free: a piece takes two, so free_lanes is not the test.) The stream is
    // larger than the inbox, the window, the lanes and any host's socket
    // buffers together, so it cannot all go before that.
    std::size_t sent = 0U;
    bool told = false;
    for (;;) {
        const std::ptrdiff_t taken = (*sender).send_some(std::span<const std::byte>(stream).subspan(sent));
        require(taken >= 0, "the open channel takes bytes");
        sent += static_cast<std::size_t>(taken);
        require(sent < total, "an inbox that is not taken pushes back to the sender");
        if (taken != 0) continue;
        const stxlib::io::StreamProgress held = (*receiver).progress();
        const stxlib::io::StreamProgress refused = (*sender).progress();
        const bool write_waits =
            refused.send == stxlib::io::SendState::blocked || refused.send == stxlib::io::SendState::write_lent;
        if (held.receive == stxlib::io::ReceiveState::full && write_waits) break;
        if (!told) {
            std::cerr << "hosted content tests: waiting for the pushback to reach the sender\n";
            told = true;
        }
        // Progress, not a pause: the loop's thread moves the bytes on.
        std::this_thread::yield();
    }
    std::vector<std::byte> received{};
    while (received.size() < total) {
        if (sent < total) {
            const std::ptrdiff_t taken = (*sender).send_some(std::span<const std::byte>(stream).subspan(sent));
            require(taken >= 0, "the channel stays open");
            sent += static_cast<std::size_t>(taken);
        }
        wait_ready(*receiver, "the held bytes come");
        static_cast<void>((*receiver).take(received));
    }
    require(received == stream, "every byte arrives once, in order");

    // wake ends the owner's wait at once, and only that one.
    (*receiver).wake();
    require((*receiver).wait(std::chrono::milliseconds(0)) == gui_forms::detail::HostedWait::ready,
            "a woken wait returns at once");
    require((*receiver).wait(std::chrono::milliseconds(0)) == gui_forms::detail::HostedWait::timed_out,
            "the wake is taken by one wait");

    // A flushing close: the peer gets the last bytes, then its end.
    require((*sender).send_all(hello), "the last bytes");
    (*sender).close(stxlib::io::CloseMode::flush);
    (*sender).wait_ended();
    require((*sender).send_some(hello) < 0, "a closed channel refuses sends");
    std::vector<std::byte> last{};
    while (!(*receiver).finished()) {
        wait_ready(*receiver, "the end comes");
        static_cast<void>((*receiver).take(last));
    }
    require(last == hello, "the last bytes come before the end");
    (*receiver).close(stxlib::io::CloseMode::discard);
    (*receiver).wait_ended();
}

// The receiving end of the backlog test: takes every byte until `total`
// came, waiting on its own channel's progress.
struct BacklogReader final {
    gui_forms::detail::HostedChannel* channel{};
    std::size_t total{};
    std::vector<std::byte> received{};
};

void read_backlog(const stxlib::StopSignal&, void* context) noexcept {
    BacklogReader& reader = *static_cast<BacklogReader*>(context);
    while (reader.received.size() < reader.total) {
        // stxc-wait: peer the sender's backlog drains to this end; a hang is the watchdog's and ctest's
        if ((*reader.channel).wait(gui_forms::detail::hosted_no_bound) != gui_forms::detail::HostedWait::ready) return;
        static_cast<void>((*reader.channel).take(reader.received));
        if ((*reader.channel).finished()) return;
    }
}

// The class of b42's stall: an owner that looks at what it has to send,
// then waits, misses work another thread starts between the two. Here the
// owner of the parent's end looks (a wait that finds nothing), then input
// is queued as the UI thread queues it (hosted_queue_message) until the
// lanes refuse and a backlog starts, which the owner never saw. Its waits
// alone, each followed by the flush, must carry the whole backlog to the
// peer: the lanes freeing after the refusal ends a wait, whatever the
// owner knew when it began.
void a_backlog_started_after_the_owners_look_ends_its_wait() {
    std::string error{};
    const std::shared_ptr<stxlib::io::LoopThread> loop = gui_forms::detail::acquire_hosted_loop(error);
    require(loop != nullptr, "the hosted loop starts");
    std::int64_t first_handle = -1;
    std::int64_t second_handle = -1;
    stxlib::io::HandleKind kind = stxlib::io::HandleKind::socket;
    require(channel_handles(first_handle, second_handle, kind), "a connected pair of handles");
    const std::shared_ptr<gui_forms::detail::HostedChannel> parent =
        gui_forms::detail::HostedChannel::adopt((*loop).loop(), first_handle, kind, error);
    const std::shared_ptr<gui_forms::detail::HostedChannel> program =
        gui_forms::detail::HostedChannel::adopt((*loop).loop(), second_handle, kind, error);
    require(parent != nullptr && program != nullptr, "both ends join the loop");
    gui_forms::detail::HostedInputState input{};
    gui_forms::detail::hosted_connect_input(input, parent);
    input.connected.store(true, std::memory_order_release);

    // The owner's look: nothing to send, nothing arrived.
    require((*parent).wait(std::chrono::milliseconds(0)) == gui_forms::detail::HostedWait::timed_out,
            "the owner finds nothing before the input");

    // Then the input, as the UI thread sends it, while the program does not
    // read: its inbox fills and holds, the parent's lanes refuse, and the
    // rest goes to the backlog. The pattern numbers every byte.
    constexpr std::size_t piece = 16U * 1024U;
    std::vector<std::byte> stream{};
    bool backlogged = false;
    while (!backlogged) {
        require(stream.size() < gui_forms::detail::hosted_input_backlog_hard_limit,
                "the program's held inbox pushes back to the parent");
        const std::size_t start = stream.size();
        for (std::size_t index = 0U; index < piece; ++index) stream.push_back(pattern_byte(start + index));
        const std::span<const std::byte> message = std::span<const std::byte>(stream).subspan(start);
        require(gui_forms::detail::hosted_queue_message(input, message, false) == gui_forms::detail::HostedQueued::queued,
                "the input is sent or queued");
        const stxlib::ScopedLock lock(input.mutex);
        backlogged = !input.backlog.empty();
    }

    // The program reads from here on; the owner only waits and flushes.
    BacklogReader reader{};
    reader.channel = program.get();
    reader.total = stream.size();
    stxlib::OperationResult<stxlib::Thread> started = stxlib::Thread::start(&read_backlog, &reader);
    require(started.succeeded(), "the program's reader starts");
    stxlib::Thread thread = std::move(*started.value());
    bool told = false;
    for (;;) {
        {
            const stxlib::ScopedLock lock(input.mutex);
            if (input.backlog.empty()) break;
        }
        if (!told) {
            std::cerr << "hosted content tests: waiting for the lanes after a backlog the owner did not see\n";
            told = true;
        }
        require((*parent).wait(gui_forms::detail::hosted_no_bound) == gui_forms::detail::HostedWait::ready,
                "the freed lanes end the owner's wait");
        require(gui_forms::detail::hosted_flush_backlog(input), "the backlog goes on");
    }
    // stxc-wait: join the reader returns once every byte the backlog held came
    static_cast<void>(thread.join());
    require(reader.received == stream, "the whole backlog arrives once, in order");

    gui_forms::detail::hosted_connect_input(input, nullptr);
    (*parent).close(stxlib::io::CloseMode::discard);
    (*program).close(stxlib::io::CloseMode::discard);
    (*parent).wait_ended();
    (*program).wait_ended();
}

// The POSIX parent's end (HostedPeerEnd::stays_open): the peer's end makes
// it finished and wakes its wait, refuses sends, and leaves the stream open
// until close(); the exit of a watched child ends wait_exited, with no
// look of its own, and one waitpid then reaps it.
void the_parent_end_stays_open_and_hears_the_exit() {
    std::string error{};
    const std::shared_ptr<stxlib::io::LoopThread> loop = gui_forms::detail::acquire_hosted_loop(error);
    require(loop != nullptr, "the hosted loop starts");
    std::int64_t first_handle = -1;
    std::int64_t second_handle = -1;
    stxlib::io::HandleKind kind = stxlib::io::HandleKind::socket;
    require(channel_handles(first_handle, second_handle, kind), "a connected pair of handles");
    const std::shared_ptr<gui_forms::detail::HostedChannel> program =
        gui_forms::detail::HostedChannel::adopt((*loop).loop(), first_handle, kind, error);
    const std::shared_ptr<gui_forms::detail::HostedChannel> parent = gui_forms::detail::HostedChannel::adopt(
        (*loop).loop(), second_handle, kind, error, gui_forms::detail::HostedPeerEnd::stays_open);
    require(program != nullptr && parent != nullptr, "both ends join the loop");
    const std::vector<std::byte> hello{std::byte{'h'}, std::byte{'i'}};

#if !defined(_WIN32)
    int gate[2] = {-1, -1};
    require(pipe(gate) == 0, "a pipe for the child's release");
    const pid_t child = fork();
    require(child >= 0, "a child starts");
    if (child == 0) {
        // The child shares the parent's descriptors: it lets go of both ends
        // of the channel, or its copy of the program's end would keep that
        // socket open and the program's close would never reach the parent
        // (its end waits for the child, released only after the end).
        static_cast<void>(close(static_cast<int>(first_handle)));
        static_cast<void>(close(static_cast<int>(second_handle)));
        static_cast<void>(close(gate[1]));
        char byte = 0;
        static_cast<void>(read(gate[0], &byte, 1));
        _exit(0);
    }
    static_cast<void>(close(gate[0]));
    const bool watched = (*parent).watch_process(static_cast<std::int64_t>(child));
    if (watched) {
        require((*parent).wait_exited(std::chrono::milliseconds(0)) == gui_forms::detail::HostedWait::timed_out,
                "a running child's exit has not come");
    }
#else
    require(!(*parent).watch_process(1), "Windows watches a job instead");
#endif

    // The program's end: its last bytes, then the end, which wakes the wait.
    require((*program).send_all(hello), "the last bytes");
    (*program).close(stxlib::io::CloseMode::flush);
    (*program).wait_ended();
    std::vector<std::byte> last{};
    while (!(*parent).finished()) {
        wait_ready(*parent, "the end comes");
        static_cast<void>((*parent).take(last));
    }
    require(last == hello, "the last bytes come before the end");
    require((*parent).wait(std::chrono::milliseconds(0)) == gui_forms::detail::HostedWait::ready,
            "the peer's end keeps the wait ready");
    require((*parent).send_some(hello) < 0, "nothing is sent after the peer's end");

#if !defined(_WIN32)
    // The stream is still open, so the watch still hears the exit.
    static_cast<void>(close(gate[1]));
    int status = 0;
    if (watched) {
        require((*parent).wait_exited(gui_forms::detail::hosted_no_bound) == gui_forms::detail::HostedWait::ready,
                "the child's exit comes");
        require(waitpid(child, &status, WNOHANG) == child, "one waitpid reaps the exited child");
    } else {
        // A host without a process watch (the poll backend without a pidfd).
        require(waitpid(child, &status, 0) == child, "the child is reaped");
    }
    require(WIFEXITED(status) && WEXITSTATUS(status) == 0, "the child's status is read");
#endif
    (*parent).close(stxlib::io::CloseMode::discard);
    (*parent).wait_ended();
}

// The worker's wait is woken by a new request and by the stop, through the
// content channel's request waker, and by nothing else: an unchanged
// request wakes no one, and a removed wake is never called. The wait has
// no bound of its own (hosted_no_bound). The wake is synchronous, so a
// zero-time wait sees whether it came; the test has no bounds of its own.
void requests_wake_the_worker() {
    std::string error{};
    const std::shared_ptr<stxlib::io::LoopThread> loop = gui_forms::detail::acquire_hosted_loop(error);
    require(loop != nullptr, "the hosted loop starts");
    std::int64_t first_handle = -1;
    std::int64_t second_handle = -1;
    stxlib::io::HandleKind kind = stxlib::io::HandleKind::socket;
    require(channel_handles(first_handle, second_handle, kind), "a connected pair of handles");
    const std::shared_ptr<gui_forms::detail::HostedChannel> worker =
        gui_forms::detail::HostedChannel::adopt((*loop).loop(), first_handle, kind, error);
    const std::shared_ptr<gui_forms::detail::HostedChannel> program =
        gui_forms::detail::HostedChannel::adopt((*loop).loop(), second_handle, kind, error);
    require(worker != nullptr && program != nullptr, "both ends join the loop");
    const std::shared_ptr<gui_forms::detail::ContentChannel> content =
        gui_forms::detail::make_content_channel(ContentPixelSize{8U, 8U}, true);
    require(content != nullptr, "a content channel");
    const ContentFrameSink sink = gui_forms::detail::ContentSinkAccess::make(content);
    {
        const gui_forms::detail::HostedRequestWake wake(sink, *worker);
        require((*worker).wait(std::chrono::milliseconds(0)) == gui_forms::detail::HostedWait::timed_out, "nothing wakes it at first");
        require(gui_forms::detail::set_content_request(*content, ContentPixelSize{16U, 9U}, 1.0), "a new request");
        wait_ready(*worker, "a new request wakes it");
        require(sink.request().size == (ContentPixelSize{16U, 9U}), "the request reads after the wake");
        require(!gui_forms::detail::set_content_request(*content, ContentPixelSize{16U, 9U}, 1.0),
                "the same request again");
        require((*worker).wait(std::chrono::milliseconds(0)) == gui_forms::detail::HostedWait::timed_out,
                "an unchanged request wakes no one");
        gui_forms::detail::request_content_stop(*content);
        wait_ready(*worker, "the stop wakes it");
    }
    require(gui_forms::detail::set_content_request(*content, ContentPixelSize{32U, 18U}, 2.0), "a later request");
    require((*worker).wait(std::chrono::milliseconds(0)) == gui_forms::detail::HostedWait::timed_out, "a removed wake is not called");

    // The owner's deadlines are the only bounds: none, or the time left.
    const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
    require(gui_forms::detail::hosted_wait_bound(now - std::chrono::seconds(1)).count() == 0, "a passed deadline");
    require(gui_forms::detail::hosted_wait_bound(now + std::chrono::seconds(2)) > std::chrono::milliseconds(1000),
            "a deadline ahead");
    require(gui_forms::detail::hosted_no_bound.count() < 0, "no bound waits until an event");
#if !defined(_WIN32)
    require(!(*worker).watch_job(-1), "only Windows watches a job");
#endif
    (*worker).close(stxlib::io::CloseMode::discard);
    (*program).close(stxlib::io::CloseMode::discard);
    (*worker).wait_ended();
    (*program).wait_ended();
}

// -- the protocol --------------------------------------------------------------

void messages_round_trip_and_split_feeds() {
    std::vector<std::byte> stream{};
    std::vector<std::byte> payload{};
    encode_hosted_hello(payload);
    append_hosted_message(stream, HostedMessageKind::hello, payload);
    HostedFrameRecord frame{};
    frame.slot = 1U;
    frame.width = 64U;
    frame.height = 32U;
    frame.opaque = true;
    frame.row_bytes = 256U;
    frame.damage = ContentPixelRect{1U, 2U, 3U, 4U};
    encode_hosted_frame(payload, frame);
    require(payload.size() == hosted_frame_record_bytes, "a frame record is 40 bytes");
    append_hosted_message(stream, HostedMessageKind::frame, payload);
    const ContentSemantics semantics{"Scene", "Three cubes", ""};
    encode_hosted_semantics(payload, semantics);
    append_hosted_message(stream, HostedMessageKind::semantics, payload);

    HostedMessageReader reader(true);
    HostedMessage message{};
    // Fed one byte at a time, the reader still yields whole messages.
    std::vector<HostedMessageKind> kinds{};
    for (const std::byte value : stream) {
        reader.feed(std::span<const std::byte>(&value, 1U));
        while (reader.next(message) == HostedReadResult::message) {
            kinds.push_back(message.kind);
            if (message.kind == HostedMessageKind::frame) {
                HostedFrameRecord decoded{};
                require(decode_hosted_frame(message.payload, decoded) && decoded.slot == 1U && decoded.width == 64U &&
                            decoded.row_bytes == 256U && decoded.damage == frame.damage && decoded.opaque,
                        "a frame record survives the wire");
            }
            if (message.kind == HostedMessageKind::semantics) {
                ContentSemantics decoded{};
                require(decode_hosted_semantics(message.payload, decoded) && decoded == semantics,
                        "semantic text survives the wire");
            }
        }
    }
    require(kinds.size() == 3U && kinds[0] == HostedMessageKind::hello && kinds[2] == HostedMessageKind::semantics,
            "every message arrives once, in order");
    require(reader.pending_bytes() == 0U, "nothing is left over");

    HostedKeyRecord key{};
    key.physical_key = PhysicalKey::enter;
    key.modifiers = 1U;
    encode_hosted_key(payload, key);
    HostedKeyRecord key_back{};
    require(decode_hosted_key(payload, key_back) && key_back.physical_key == PhysicalKey::enter, "a key round-trips");
    encode_hosted_text(payload, "\xE3\x81\x8B", true);
    std::string text{};
    bool composing = false;
    require(decode_hosted_text(payload, text, composing) && text == "\xE3\x81\x8B" && composing, "text round-trips");
    encode_hosted_focus(payload, true);
    bool focused = false;
    require(decode_hosted_focus(payload, focused) && focused, "a focus change round-trips");
    payload[0] = std::byte{2};
    require(!decode_hosted_focus(payload, focused), "a focus flag other than 0 or 1 is refused");
    require(hosted_message_kind_valid(static_cast<std::uint32_t>(HostedMessageKind::focus), false) &&
                !hosted_message_kind_valid(static_cast<std::uint32_t>(HostedMessageKind::focus), true),
            "only the parent sends focus");
    // Liveness belongs to both roles: the frame pings, the child pongs.
    const std::vector<HostedRole> roles{HostedRole::content, HostedRole::program};
    for (const HostedRole role : roles) {
        const std::uint32_t ping = static_cast<std::uint32_t>(HostedMessageKind::ping);
        const std::uint32_t pong = static_cast<std::uint32_t>(HostedMessageKind::pong);
        require(hosted_message_kind_valid(ping, false, role) && !hosted_message_kind_valid(ping, true, role) &&
                    hosted_message_kind_valid(pong, true, role) && !hosted_message_kind_valid(pong, false, role),
                "only the parent pings and only the child pongs, in either role");
    }
}

void the_reader_refuses_broken_streams() {
    std::vector<std::byte> payload{};
    std::vector<std::byte> stream{};
    append_hosted_message(stream, HostedMessageKind::configure, payload);
    HostedMessageReader child_side(true);
    HostedMessage message{};
    child_side.feed(stream);
    require(child_side.next(message) == HostedReadResult::refused_kind,
            "the parent's reader refuses a kind only a parent sends");
    require(child_side.next(message) == HostedReadResult::refused_kind, "a refusal repeats");

    std::vector<std::byte> garbage(16U, std::byte{0xFF});
    HostedMessageReader magic(true);
    magic.feed(garbage);
    require(magic.next(message) == HostedReadResult::refused_magic, "a wrong magic is refused");

    std::vector<std::byte> oversized{};
    append_hosted_message(oversized, HostedMessageKind::heartbeat, payload);
    // The payload length field (bytes 8..11) claims more than the limit.
    oversized[8] = std::byte{0xFF};
    oversized[9] = std::byte{0xFF};
    oversized[10] = std::byte{0xFF};
    oversized[11] = std::byte{0x7F};
    HostedMessageReader size(true);
    size.feed(oversized);
    require(size.next(message) == HostedReadResult::refused_size, "a payload over the limit is refused unread");

    bool threw = false;
    try {
        const std::vector<std::byte> huge(hosted_maximum_payload_bytes + 1U);
        append_hosted_message(stream, HostedMessageKind::heartbeat, huge);
    } catch (const std::length_error&) {
        threw = true;
    }
    require(threw, "a sender cannot build an oversized message");

    std::vector<std::byte> bad_semantics{};
    const ContentSemantics invalid{"\xFF", "", ""};
    encode_hosted_semantics(bad_semantics, invalid);
    ContentSemantics decoded{};
    require(!decode_hosted_semantics(bad_semantics, decoded), "semantic text that is not UTF-8 is refused");
    HostedFrameRecord record{};
    require(!decode_hosted_frame(std::span<const std::byte>(bad_semantics.data(), 7U), record),
            "a short frame record is refused");
}

void frame_records_are_checked_against_their_slot() {
    constexpr std::uint64_t slot_bytes = 64U * 64U * 4U;
    const std::vector<std::byte> region(static_cast<std::size_t>(slot_bytes * hosted_slot_count));
    HostedFrameRecord record{};
    record.slot = 1U;
    record.width = 64U;
    record.height = 64U;
    record.row_bytes = 256U;
    record.opaque = true;
    HostedFrameView view = view_hosted_frame(record, region, hosted_slot_count, slot_bytes);
    require(view.check == HostedFrameCheck::accepted && view.frame.pixels.data() == region.data() + slot_bytes &&
                view.frame.pixels.size() == slot_bytes,
            "a frame that fills its slot is accepted and views that slot");
    record.slot = 2U;
    view = view_hosted_frame(record, region, hosted_slot_count, slot_bytes);
    require(view.check == HostedFrameCheck::refused_slot, "a slot past the region is refused");
    record.slot = 0U;
    record.height = 65U;
    view = view_hosted_frame(record, region, hosted_slot_count, slot_bytes);
    require(view.check == HostedFrameCheck::refused_frame && view.frame_result == ContentPublishResult::refused_extent,
            "a frame larger than its slot is refused before a pixel is read");
    record.height = 64U;
    record.row_bytes = 100U;
    view = view_hosted_frame(record, region, hosted_slot_count, slot_bytes);
    require(view.check == HostedFrameCheck::refused_frame && view.frame_result == ContentPublishResult::refused_row_bytes,
            "short rows are refused");
    const std::vector<std::byte> short_region(static_cast<std::size_t>(slot_bytes));
    record.row_bytes = 256U;
    record.slot = 1U;
    view = view_hosted_frame(record, short_region, hosted_slot_count, slot_bytes);
    require(view.check == HostedFrameCheck::refused_slot, "a region shorter than its slots is not trusted");
}

void options_are_checked() {
    HostedContentOptions relative{};
    relative.executable = "hosted_child";
    bool threw = false;
    try {
        static_cast<void>(make_hosted_content(relative));
    } catch (const std::invalid_argument&) {
        threw = true;
    } catch (const std::runtime_error&) {
        // A platform without hosted content refuses every program before
        // looking at it.
        threw = hosted_content_support() == HostedContentSupport::not_reported;
    }
    require(threw, "a program not named by an absolute path is refused");
    const bool reported = host::headless_capabilities().supports(HostCapability::hosted_content);
    const bool available = hosted_content_support() == HostedContentSupport::available;
    require(reported == available, "the capability is reported exactly where hosted content exists");
}

// -- the process ---------------------------------------------------------------

struct Fixture final {
    std::shared_ptr<Panel> root;
    std::shared_ptr<ContentSurface> surface;
    std::unique_ptr<Window> window;
    HostedInput input{};
};

Fixture start_child(const char* id, const char* mode,
                    std::chrono::milliseconds start_timeout = default_hosted_start_timeout,
                    const std::vector<std::string>& extra = {}) {
    Fixture fixture;
    fixture.root = make_control<Panel>(StableId(std::string(id) + ".root"));
    fixture.surface = make_control<ContentSurface>(StableId(std::string(id) + ".surface"));
    (*fixture.surface).set_requested_bounds({0.0, 0.0, 120.0, 80.0});
    (*fixture.root).add_child(fixture.surface);
    fixture.window = std::make_unique<Window>(fixture.root, Size{200.0, 120.0});
    (*fixture.window).perform_layout();
    // The watchdog is off unless a case turns it on; the termination grace
    // covers the stop grace and the reap.
    (*fixture.surface).set_stale_interval(FrameInterval::zero());
    (*fixture.surface).set_termination_grace(std::chrono::milliseconds(2000));
    HostedContentOptions options{};
    options.executable = GUI_FORMS_HOSTED_CHILD;
    options.arguments = {mode};
    options.arguments.insert(options.arguments.end(), extra.begin(), extra.end());
    options.slot_bytes = 1024U * 1024U;
    options.start_timeout = start_timeout;
    options.stop_grace = std::chrono::milliseconds(200);
    HostedContent hosted = make_hosted_content(options);
    fixture.input = hosted.input;
    (*fixture.surface).start_program(std::move(hosted.program), true);
    return fixture;
}

// Drains posted work and checks the surface until `done` holds or `bound`
// passes.
template <typename Condition>
bool settle(Fixture& fixture, Condition done, std::chrono::milliseconds bound = std::chrono::milliseconds(5000)) {
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + bound;
    while (std::chrono::steady_clock::now() < deadline) {
        static_cast<void>((*fixture.window).drain_posted_work());
        (*fixture.surface).check_watchdog(FrameClock::now());
        if (done(*fixture.surface)) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}

struct StatusIs final {
    ContentSurfaceStatus wanted{};
    bool operator()(const ContentSurface& surface) const { return surface.status() == wanted; }
};

struct HasFrames final {
    bool operator()(const ContentSurface& surface) const { return surface.statistics().frames_published >= 2U; }
};

struct SemanticTextHas final {
    std::string wanted{};
    bool operator()(const ContentSurface& surface) const {
        return surface.content_semantics().text.find(wanted) != std::string::npos;
    }
};

struct HasRefusal final {
    bool operator()(const ContentSurface& surface) const { return surface.statistics().frames_refused >= 1U; }
};

void frames_and_input_cross_the_process_boundary() {
    Fixture fixture = start_child("hosted.frames", "frames");
    require(settle(fixture, StatusIs{ContentSurfaceStatus::live}), "the hosted program's first frame makes it live");
    require(settle(fixture, HasFrames{}), "frames keep arriving through shared memory");
    require(fixture.input.connected(), "the input channel is connected");
    const KeyEvent key{.action = KeyAction::down, .physical_key = PhysicalKey::enter};
    require(fixture.input.send_key(key), "a key is sent without waiting");
    require(settle(fixture, SemanticTextHas{"kd" + std::to_string(PhysicalKey::enter)}),
            "the program received the key and answered through its semantic text");
    (*fixture.surface).terminate();
    require(settle(fixture, StatusIs{ContentSurfaceStatus::ended}), "a stopped program exits and the surface ends");
    require(!fixture.input.connected() && !fixture.input.send_key(key), "input to an ended program is dropped");
}

// A-gf-host-02-F17: text over the payload limit is dropped and counted,
// never thrown, as every other send that cannot go.
void oversized_text_is_dropped_and_counted() {
    Fixture fixture = start_child("hosted.text-limit", "frames");
    require(settle(fixture, StatusIs{ContentSurfaceStatus::live}), "the program is live");
    const std::uint64_t before = fixture.input.dropped();
    const std::string oversized(hosted_maximum_payload_bytes, 'x');
    require(!fixture.input.send_text(oversized, false), "text over the payload limit is not sent");
    require(fixture.input.dropped() == before + 1U, "the dropped text is counted");
    (*fixture.surface).terminate();
    require(settle(fixture, StatusIs{ContentSurfaceStatus::ended}), "the program ends on request");
}

// Keeps every key_down for `withheld` from the program, as any subscriber
// may.
struct WithholdKey final {
    std::uint32_t withheld{};
    void operator()(KeyEventArgs& arguments) const {
        if (arguments.physical_key == withheld) arguments.handled = true;
    }
};

// Where `token` stands in a space-separated log, or npos.
std::size_t token_at(const std::string& log, const std::string& token) {
    const std::string padded = " " + log + " ";
    const std::size_t found = padded.find(" " + token + " ");
    return found;
}

void the_surface_forwards_its_input_in_order() {
    Fixture fixture;
    fixture.root = make_control<Panel>(StableId("hosted.forward.root"));
    fixture.surface = make_control<ContentSurface>(StableId("hosted.forward.surface"));
    std::shared_ptr<Button> other = make_control<Button>(StableId("hosted.forward.other"), "Other");
    (*fixture.surface).set_requested_bounds({0.0, 0.0, 120.0, 80.0});
    (*other).set_requested_bounds({0.0, 90.0, 80.0, 24.0});
    (*fixture.root).add_child(fixture.surface);
    (*fixture.root).add_child(other);
    fixture.window = std::make_unique<Window>(fixture.root, Size{200.0, 120.0});
    (*fixture.window).perform_layout();
    (*fixture.surface).set_stale_interval(FrameInterval::zero());
    (*fixture.surface).set_termination_grace(std::chrono::milliseconds(2000));
    HostedContentOptions options{};
    options.executable = GUI_FORMS_HOSTED_CHILD;
    options.arguments = {"frames"};
    options.slot_bytes = 1024U * 1024U;
    options.stop_grace = std::chrono::milliseconds(200);
    fixture.input = (*fixture.surface).start_hosted_content(options, true);
    require(settle(fixture, StatusIs{ContentSurfaceStatus::live}), "the program runs");
    // A subscriber that handles a key keeps it from the program.
    SubscriptionToken withhold = (*fixture.surface).key_down().subscribe(WithholdKey{PhysicalKey::b});

    Window& window = *fixture.window;
    const Point inside{40.0, 30.0};
    PointerEvent down{PointerAction::down, PointerButton::primary, inside};
    PointerEvent up{PointerAction::up, PointerButton::primary, inside};
    static_cast<void>(window.dispatch_pointer(down));
    static_cast<void>(window.dispatch_pointer(up));
    // The press may have focused it already; either way it has the focus.
    static_cast<void>(window.request_focus(fixture.surface));
    require(window.control_focused(fixture.surface), "the surface has the focus");
    static_cast<void>(window.dispatch_key(KeyEvent{.action = KeyAction::down, .physical_key = PhysicalKey::b}));
    static_cast<void>(window.dispatch_key(KeyEvent{.action = KeyAction::up, .physical_key = PhysicalKey::b}));
    static_cast<void>(window.dispatch_key(KeyEvent{.action = KeyAction::down, .physical_key = PhysicalKey::a}));
    TextInputEvent committed{};
    committed.text_utf8 = "a";
    static_cast<void>(window.dispatch_text(committed));
    static_cast<void>(window.dispatch_key(KeyEvent{.action = KeyAction::up, .physical_key = PhysicalKey::a}));
    require(window.request_focus(other), "the focus moves away");
    require(settle(fixture, SemanticTextHas{"f0"}), "the program heard the focus leave");

    const std::string log = (*fixture.surface).content_semantics().text;
    const std::string key_a = std::to_string(PhysicalKey::a);
    const std::string key_b = std::to_string(PhysicalKey::b);
    const std::size_t pressed = token_at(log, "pd");
    const std::size_t released = token_at(log, "pu");
    const std::size_t focused = token_at(log, "f1");
    const std::size_t key_down = token_at(log, "kd" + key_a);
    const std::size_t text = token_at(log, "ta");
    const std::size_t key_up = token_at(log, "ku" + key_a);
    const std::size_t unfocused = token_at(log, "f0");
    require(pressed != std::string::npos && released != std::string::npos && pressed < released,
            "the press reaches the program before the release");
    require(focused != std::string::npos && focused < key_down, "the focus arrives before the keys");
    require(key_down < text && text < key_up && key_up < unfocused,
            "key down, its text, key up and the focus leaving arrive in the window's order");
    require(token_at(log, "kd" + key_b) == std::string::npos, "a key a subscriber handled is withheld");
    require(token_at(log, "ku" + key_b) != std::string::npos, "its release, which nobody handled, is forwarded");
    (*fixture.surface).close_content();
    require(!(*fixture.surface).hosted_input().connected(), "closing the content ends the forwarding");
}

void a_crash_ends_only_the_program() {
    Fixture fixture = start_child("hosted.crash", "crash");
    require(settle(fixture, StatusIs{ContentSurfaceStatus::failed}), "a crashed program fails the surface");
    require((*fixture.surface).failure().find("crashed") != std::string::npos, "the failure says it crashed");
#if defined(_WIN32)
    // The trap's exception code, STATUS_ILLEGAL_INSTRUCTION.
    require((*fixture.surface).failure().find("NTSTATUS 0xC000001D") != std::string::npos,
            "the failure names the NTSTATUS the program crashed with");
#endif
    // The application goes on: the window lays out and the surface takes a
    // new program.
    (*fixture.window).perform_layout();
    require(settle(fixture, StatusIs{ContentSurfaceStatus::failed}), "the failed status stays");
}

// The example's Restart (cp32 fold C return): a crashed program's surface
// takes a new program on the same surface, with a new channel, region and
// process; the failure is cleared and the new frames show. The watchdog is
// on, as in an application.
//
// The new channel's empty count is read from a program that never connects
// ("silent"): a publishing program may have published by the time the
// statistics are read (its worker counts on its own thread), which a
// loaded host showed (gui_forms_tests#12, linux-arm64). The publishing
// program then replaces it on the same surface.
void a_crashed_surface_takes_a_new_program() {
    Fixture fixture = start_child("hosted.restart", "crash");
    require(settle(fixture, StatusIs{ContentSurfaceStatus::failed}), "the first program crashes");
    (*fixture.surface).set_stale_interval(std::chrono::milliseconds(2000));
    HostedContentOptions options{};
    options.executable = GUI_FORMS_HOSTED_CHILD;
    options.arguments = {"silent"};
    options.slot_bytes = 1024U * 1024U;
    options.stop_grace = std::chrono::milliseconds(200);
    fixture.input = (*fixture.surface).start_hosted_content(options, true);
    require((*fixture.surface).status() == ContentSurfaceStatus::waiting && (*fixture.surface).failure().empty(),
            "a new program clears the failure and waits");
    require((*fixture.surface).statistics().frames_published == 0U, "the new channel starts with no frames");
    options.arguments = {"frames"};
    fixture.input = (*fixture.surface).start_hosted_content(options, true);
    require((*fixture.surface).failure().empty(), "replacing a waiting program leaves no failure");
    require(settle(fixture, HasFrames{}), "the new program's frames arrive on the same surface");
    require(settle(fixture, StatusIs{ContentSurfaceStatus::live}), "the surface is live again");
    (*fixture.surface).terminate();
    require(settle(fixture, StatusIs{ContentSurfaceStatus::ended}), "the new program ends on request");
}

void a_hung_program_goes_stale_and_is_ended() {
    Fixture fixture = start_child("hosted.hang", "hang");
    require(settle(fixture, StatusIs{ContentSurfaceStatus::live}), "the program publishes before it hangs");
    (*fixture.surface).set_stale_interval(std::chrono::milliseconds(100));
    require(settle(fixture, StatusIs{ContentSurfaceStatus::stale}), "the watchdog marks the hung program stale");
    const std::chrono::steady_clock::time_point asked = std::chrono::steady_clock::now();
    (*fixture.surface).terminate();
    // Waiting on the hung program would never end; the bounds guard against
    // that, far past any scheduling delay (B-gf-tests-06-F3).
    require(settle(fixture, StatusIs{ContentSurfaceStatus::ended}, std::chrono::milliseconds(30000)),
            "terminate ends the hung process");
    require(std::chrono::steady_clock::now() - asked < std::chrono::seconds(30),
            "the process was killed after the stop grace, not waited on");
}

void garbage_breaks_the_protocol() {
    Fixture fixture = start_child("hosted.garbage", "garbage");
    require(settle(fixture, StatusIs{ContentSurfaceStatus::failed}), "a program writing garbage is ended as failed");
    require((*fixture.surface).failure().find("protocol") != std::string::npos, "the failure names the protocol");
}

void an_oversized_frame_is_refused_and_counted() {
    Fixture fixture = start_child("hosted.oversize", "oversize");
    require(settle(fixture, HasRefusal{}), "the oversized frame is refused");
    require(settle(fixture, StatusIs{ContentSurfaceStatus::live}), "a refused frame is not fatal; later frames show");
    (*fixture.surface).terminate();
    require(settle(fixture, StatusIs{ContentSurfaceStatus::ended}), "the program ends on request");
}

void exit_status_and_start_timeout() {
    Fixture exited = start_child("hosted.exit", "exit3");
    require(settle(exited, StatusIs{ContentSurfaceStatus::failed}), "a nonzero exit fails the surface");
    require((*exited.surface).failure().find("status 3") != std::string::npos, "the failure carries the status");

    // A-gf-host-02-F4: the program starts with standard input, output and
    // error open (macOS once closed them all).
    Fixture standard = start_child("hosted.standard", "standard3");
    require(settle(standard, StatusIs{ContentSurfaceStatus::failed}), "the standard descriptor probe exits");
    require((*standard.surface).failure().find("status 3") != std::string::npos,
            "the hosted program has standard input, output and error");

    Fixture silent = start_child("hosted.silent", "silent", std::chrono::milliseconds(300));
    require(settle(silent, StatusIs{ContentSurfaceStatus::failed}), "a program that never connects is ended");
    require((*silent.surface).failure().find("hello") != std::string::npos, "the failure names the missing hello");

    // A program that closes its channel and lingers: the wait for its exit
    // runs to the stop grace (plus 100 ms), then it is killed and reaped
    // (on POSIX by the exit's event after the kill, never a waitpid poll).
    Fixture lingering = start_child("hosted.linger", "linger");
    require(settle(lingering, StatusIs{ContentSurfaceStatus::failed}), "a lingering program is ended");
    require((*lingering.surface).failure().find("did not exit") != std::string::npos,
            "the failure says it closed its channel without exiting");
}

// A hosted program inherits its channel, its frames and its standard
// streams, and nothing else: a descriptor this process holds, even one made
// without close-on-exec (an inheritable handle, on Windows), never reaches
// it. The planted object is a file on POSIX, whose device and inode are
// unique on every host (a socket's are not on all), and a pipe on Windows;
// inheritance is decided per descriptor, so it stands for any channel. So no
// child can keep another program's channel open after that program ended
// (the lost end the parent-end test once met through its own fork). Another
// program runs meanwhile, so its channel is open here too.
void a_child_cannot_hold_the_parents_channel() {
    Fixture other = start_child("hosted.other", "hang");
    require(settle(other, StatusIs{ContentSurfaceStatus::live}), "another program runs");
#if defined(_WIN32)
    SECURITY_ATTRIBUTES inheritable{};
    inheritable.nLength = sizeof(inheritable);
    inheritable.bInheritHandle = TRUE;
    HANDLE read_end = nullptr;
    HANDLE write_end = nullptr;
    require(CreatePipe(&read_end, &write_end, &inheritable, 0U) != FALSE, "an inheritable pipe");
    const std::string token = std::to_string(reinterpret_cast<std::uintptr_t>(read_end));
#else
    // mkstemp leaves close-on-exec off.
    std::string pattern = (std::filesystem::temp_directory_path() / "gui_forms_hosted_inherit.XXXXXX").string();
    const int planted = mkstemp(pattern.data());
    require(planted >= 0, "a descriptor without close-on-exec");
    static_cast<void>(unlink(pattern.c_str()));
#if defined(__linux__) && !(defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 34)))
    // Without closefrom the launcher relies on FD_CLOEXEC, so the descriptor
    // has it here, as every channel of the library has.
    static_cast<void>(fcntl(planted, F_SETFD, FD_CLOEXEC));
#endif
    struct stat seen{};
    require(fstat(planted, &seen) == 0, "the planted descriptor is open");
    const std::string token = std::to_string(static_cast<unsigned long long>(seen.st_dev)) + ":" +
                              std::to_string(static_cast<unsigned long long>(seen.st_ino));
#endif
    Fixture probe = start_child("hosted.inherit", "inherits3", default_hosted_start_timeout, {token});
    require(settle(probe, StatusIs{ContentSurfaceStatus::failed}), "the inheritance probe exits");
    require((*probe.surface).failure().find("status 3") != std::string::npos,
            "the hosted program holds none of this process's other channels");
#if defined(_WIN32)
    static_cast<void>(CloseHandle(read_end));
    static_cast<void>(CloseHandle(write_end));
#else
    static_cast<void>(close(planted));
#endif
    (*other.surface).terminate();
    require(settle(other, StatusIs{ContentSurfaceStatus::ended}), "the other program ends on request");
}

void closing_the_window_ends_the_process() {
    Fixture fixture = start_child("hosted.close", "hang");
    require(settle(fixture, StatusIs{ContentSurfaceStatus::live}), "the program runs");
    const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
    fixture.window.reset();
    fixture.root.reset();
    fixture.surface.reset();
    // The grace is 2 s and the program never ends by itself, so an unbounded
    // wait never returns; the bound is far past the grace plus any
    // scheduling delay (B-gf-tests-06-F3).
    require(std::chrono::steady_clock::now() - started < std::chrono::seconds(30),
            "closing the window waited only the bounded grace");
}

struct SemanticTextIs final {
    std::string wanted{};
    bool operator()(const ContentSurface& surface) const { return surface.content_semantics().text == wanted; }
};

// The arguments reach the program unchanged: on Windows through the
// command line's quoting rules (spaces, quotes, trailing backslashes,
// backslashes before a quote, an empty argument), on POSIX as argv.
void arguments_arrive_intact() {
    Fixture fixture;
    fixture.root = make_control<Panel>(StableId("hosted.arguments.root"));
    fixture.surface = make_control<ContentSurface>(StableId("hosted.arguments.surface"));
    (*fixture.surface).set_requested_bounds({0.0, 0.0, 120.0, 80.0});
    (*fixture.root).add_child(fixture.surface);
    fixture.window = std::make_unique<Window>(fixture.root, Size{200.0, 120.0});
    (*fixture.window).perform_layout();
    (*fixture.surface).set_stale_interval(FrameInterval::zero());
    (*fixture.surface).set_termination_grace(std::chrono::milliseconds(2000));
    HostedContentOptions options{};
    options.executable = GUI_FORMS_HOSTED_CHILD;
    options.arguments = {"arguments", "two words", "a\"b", "c\\", "d\\\"e", "", "f\\g", "tab\there"};
    options.slot_bytes = 1024U * 1024U;
    options.stop_grace = std::chrono::milliseconds(200);
    fixture.input = (*fixture.surface).start_hosted_content(options, true);
    const std::string expected = "two words|a\"b|c\\|d\\\"e||f\\g|tab\there";
    require(settle(fixture, SemanticTextIs{expected}), "every argument arrives as it was given");
    (*fixture.surface).terminate();
    require(settle(fixture, StatusIs{ContentSurfaceStatus::ended}), "the program ends on request");
}

// Arguments the platform cannot pass are refused before anything starts.
void unpassable_arguments_are_refused() {
    HostedContentOptions options{};
    options.executable = GUI_FORMS_HOSTED_CHILD;
    options.arguments = {"frames", std::string("nul\0inside", 10U)};
    bool threw = false;
    try {
        static_cast<void>(make_hosted_content(options));
    } catch (const std::invalid_argument&) {
        threw = true;
    }
#if defined(_WIN32)
    require(threw, "an argument holding a NUL is refused on Windows");
    options.arguments = {"frames", "\xFF"};
    threw = false;
    try {
        static_cast<void>(make_hosted_content(options));
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    require(threw, "an argument that is not UTF-8 is refused on Windows");
    options.arguments = {"frames", std::string(40000U, 'x')};
    threw = false;
    try {
        static_cast<void>(make_hosted_content(options));
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    require(threw, "a command line over 32767 characters is refused");
#else
    // POSIX passes argv as C strings; the NUL ends the argument there.
    static_cast<void>(threw);
#endif
}

} // namespace

int main() {
    try {
        messages_round_trip_and_split_feeds();
        the_channel_crosses_pushes_back_and_ends();
        the_parent_end_stays_open_and_hears_the_exit();
        a_backlog_started_after_the_owners_look_ends_its_wait();
        requests_wake_the_worker();
        the_reader_refuses_broken_streams();
        frame_records_are_checked_against_their_slot();
        options_are_checked();
        unpassable_arguments_are_refused();
        frames_and_input_cross_the_process_boundary();
        oversized_text_is_dropped_and_counted();
        the_surface_forwards_its_input_in_order();
        a_crash_ends_only_the_program();
        a_crashed_surface_takes_a_new_program();
        a_hung_program_goes_stale_and_is_ended();
        garbage_breaks_the_protocol();
        an_oversized_frame_is_refused_and_counted();
        exit_status_and_start_timeout();
        a_child_cannot_hold_the_parents_channel();
        closing_the_window_ends_the_process();
        arguments_arrive_intact();
    } catch (const std::exception& error) {
        std::cerr << "hosted content tests failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "hosted content tests passed\n";
    return 0;
}
