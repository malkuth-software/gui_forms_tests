// The attach endpoint and its protocol (MCP 1.0.5, attach_endpoint.hpp; the
// owner's attach design, revision 3):
// - a connection's first line: a JSON object is MCP (its method, id,
//   self-reported client read), anything else the console;
// - the console's commands, a call's arguments as one JSON object or as
//   key=value items;
// - a refused initialize's JSON-RPC error line, the discovery entry's text,
//   with the access line;
// - the peer rule refuses another user (attach_peer_allowed: a test cannot
//   switch users, so the rule the platform files apply to every peer's
//   kernel-reported user is checked directly, and the endpoint's own
//   directory and socket modes are checked below);
// - the endpoint listens on an io loop (stxlib::io; the I/O migration,
//   2026-11-29): a same-user client of the same loop connects, its lines
//   arrive as the stream's messages and the answer comes back; the
//   accepted event names the connecting process; on POSIX the socket is
//   0600 in a 0700 directory of the user's own, on Windows the endpoint is
//   the pipe attach_socket_path names;
// - the discovery entry appears with the endpoint, follows publish, and
//   goes with it; an ended process's entry is removed by the next listing;
// - a silent client is ended by closing its stream (no abort helper), the
//   loop's stop and join end with a client still connected, and every wait
//   is a named phase with a bound, so a host where one never ends fails at
//   once, naming it, instead of holding the suite (Windows held its job 100
//   minutes, gui_forms_tests#11);
// - the command folder (CommandDoor, MCP round 5): its line framing and
//   request IDs, and a round trip through its pipes (POSIX: the FIFOs,
//   their modes, and the folder's removal; Windows: \\.\pipe\<id>\in and
//   \out); on POSIX its replies have no timer: a late reader gets a waiting
//   reply, and closing the door is not held by a reader that never reads.

#include "src/runtime/automation/attach_endpoint.hpp"

#include <stxlib/clocks.hpp>
#include <stxlib/io.hpp>
#include <stxlib/text.hpp>
#include <stxlib/process.hpp>
#include <stxlib/result.hpp>
#include <stxlib/threads.hpp>
#include <stxlib/transcode.hpp>
#include <stxlib/types.hpp>
#include <stxlib/vector.hpp>
#include <stxlib/view.hpp>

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
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace gui_forms::automation;

namespace {

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << "automation attach test failed: " << message << '\n';
    std::exit(1);
}

// Only the POSIX attach tests pass a std::string (Windows builds with
// -Werror,-Wunused-function).
[[maybe_unused]] void require(bool condition, const std::string& message) {
    require(condition, message.c_str());
}

bool contains(std::string_view text, std::string_view part) {
    return text.find(part) != std::string_view::npos;
}

void opening_lines() {
    const AttachOpening initialize = read_attach_opening(
        "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-06-18\","
        "\"clientInfo\":{\"name\":\"claude-code\\tinjected\",\"version\":\"2.1\"},\"capabilities\":{}}}");
    require(initialize.json && initialize.method == "initialize" && initialize.id_json == "7",
            "an initialize is MCP, with its method and id");
    require(initialize.client_name == "claude-code injected" && initialize.client_version == "2.1",
            "the client is read as it named itself, control bytes as spaces");
    const AttachOpening resumed = read_attach_opening(
        "  {\"jsonrpc\":\"2.0\",\"id\":\"a\",\"method\":\"initialize\",\"params\":{\"resume\":\"0123abcd\"}}\r");
    require(resumed.json && resumed.id_json == "\"a\"",
            "1.0.5's params.resume is harmless (there are no sessions); a string id stays a string");
    require(!read_attach_opening("help").json && !read_attach_opening("").json &&
                !read_attach_opening("call windows {}").json,
            "a line that is not a JSON object is the console");
    const AttachOpening broken = read_attach_opening("{not json");
    require(broken.json && broken.method.empty() && broken.id_json == "null",
            "a line that opens an object is MCP's even unparsed (MCP's server answers it)");
}

void console_commands() {
    require(parse_console_command("").verb == ConsoleVerb::none, "a blank line is nothing");
    require(parse_console_command(" help ").verb == ConsoleVerb::help, "help");
    require(parse_console_command("tools").verb == ConsoleVerb::tools, "tools");
    require(parse_console_command("transcript").verb == ConsoleVerb::transcript, "transcript");
    require(parse_console_command("quit").verb == ConsoleVerb::quit, "quit");
    require(parse_console_command("resume 0123abcd").verb == ConsoleVerb::resume &&
                parse_console_command("resume").verb == ConsoleVerb::resume,
            "1.0.5's resume is kept, harmless, its token ignored");
    const ConsoleCommand dotted = parse_console_command("help plan_paint.draw");
    require(dotted.verb == ConsoleVerb::help && dotted.topic == "plan_paint.draw", "help takes a dotted path");
    const ConsoleCommand bare = parse_console_command("call windows");
    require(bare.verb == ConsoleVerb::call && bare.tool == "windows" && bare.arguments_json == "{}",
            "a call without arguments has an empty object");
    const ConsoleCommand object = parse_console_command("call act {\"action\": \"press\", \"target\": \"ok\"}");
    require(object.verb == ConsoleVerb::call && object.tool == "act" &&
                object.arguments_json == "{\"action\":\"press\",\"target\":\"ok\"}",
            "a call's JSON object is taken as it is");
    const ConsoleCommand items = parse_console_command(
        "call act action=press target=auto.ok count=2 wait=true text=\"two words\" points=[[1,2],[3,4]]");
    require(items.verb == ConsoleVerb::call &&
                items.arguments_json == "{\"action\":\"press\",\"target\":\"auto.ok\",\"count\":2,\"wait\":true,"
                                        "\"text\":\"two words\",\"points\":[[1,2],[3,4]]}",
            "key=value items make one object: JSON values as JSON, the rest as strings");
    require(parse_console_command("call act loose").verb == ConsoleVerb::unknown,
            "an item without '=' says what it expected");
    require(parse_console_command("call act {\"open\": 1").verb == ConsoleVerb::unknown,
            "an unclosed object is refused");
    require(parse_console_command("call act text=\"open").verb == ConsoleVerb::unknown,
            "an unclosed quote is refused");
    require(parse_console_command("call").verb == ConsoleVerb::unknown, "a call needs a tool");
    const ConsoleCommand other = parse_console_command("ls -l");
    require(other.verb == ConsoleVerb::unknown && contains(other.error, "help [path], tools, call <tool>"),
            "anything else names the commands");
}

void error_lines() {
    const std::string line = json_rpc_error_line("7", -32001, "the user did not \"allow\" it\nat all");
    require(line == "{\"jsonrpc\":\"2.0\",\"id\":7,\"error\":{\"code\":-32001,\"message\":\"the user did not "
                    "\\\"allow\\\" it at all\"}}\n",
            "a refusal is one JSON-RPC error line on the request's id");
    require(contains(json_rpc_error_line("\"a\"", -1, "x"), "\"id\":\"a\""), "a string id is kept");
    require(contains(json_rpc_error_line("not json", -1, "x"), "\"id\":null"), "an id that does not parse is null");
}

void info_entries() {
    AttachListing written{};
    written.identity = "app.tests.attach";
    written.name = "Attach\nTest";
    written.process = 4242;
    written.executable = "/opt/attach test/bin/app";
    written.address = "/run/gui-forms/4242.sock";
    written.tools = 23U;
    written.note = "Plan Paint: draws plans.";
    written.access = "This program takes commands from your own user account only.";
    const std::string text = attach_info_text(written);
    AttachListing read{};
    require(parse_attach_info(text, read), "an entry reads back");
    require(read.identity == written.identity && read.name == "Attach Test" && read.process == 4242 &&
                read.executable == written.executable && read.address == written.address && read.tools == 23U &&
                read.note == written.note && read.access == written.access,
            "every field survives, a line break in the name as a space");
    AttachListing incomplete{};
    require(!parse_attach_info("name: x\nsocket: /s\n", incomplete), "an entry without a pid is refused");
    require(!parse_attach_info("pid: 12x\nsocket: /s\n", incomplete), "a pid that is not a number is refused");
}

void peer_rule() {
    require(attach_peer_allowed(501U, 501U), "the same user may connect");
    require(!attach_peer_allowed(501U, 502U), "another user is refused");
    require(!attach_peer_allowed(0U, 501U) && !attach_peer_allowed(501U, 0U),
            "root and a user are different users either way");
}

// The test's waits have no bound of their own (the wait rule): each waits
// on progress, says once what it waits on when it has to wait, and leaves a
// hang to the test watchdog and ctest's cap.

// A thread whose end the test waits for.
struct Bounded final {
    stxlib::Thread::Entry entry{};
    void* context{};
    stxlib::Mutex mutex{};
    stxlib::ConditionVariable ended_signal{};
    bool ended{false};
};

void bounded_thread(const stxlib::StopSignal& stop, void* argument) noexcept {
    Bounded& bounded = *static_cast<Bounded*>(argument);
    bounded.entry(stop, bounded.context);
    const stxlib::ScopedLock lock(bounded.mutex);
    bounded.ended = true;
    bounded.ended_signal.notify_all();
}

bool bounded_ended(const void* context) noexcept {
    return (*static_cast<const Bounded*>(context)).ended;
}

stxlib::Thread start_bounded(Bounded& bounded, const char* what) {
    stxlib::OperationResult<stxlib::Thread> started = stxlib::Thread::start(&bounded_thread, &bounded);
    if (!started.succeeded()) {
        std::cerr << "automation attach test failed: " << what << " did not start\n";
        std::exit(1);
    }
    return std::move(*started.value());
}

// Joins the thread once it ended; while it has not, says once by name what
// the test waits for.
void finish_bounded(Bounded& bounded, stxlib::Thread& thread, const char* what) {
    {
        stxlib::ScopedLock lock(bounded.mutex);
        if (!bounded.ended) {
            std::cerr << "automation attach test: waiting for " << what << " to end\n";
            std::cerr.flush();
            // stxc-wait: peer the thread's own work ends it; a hang is the watchdog's and ctest's
            bounded.ended_signal.wait(lock, &bounded_ended, &bounded);
        }
    }
    // stxc-wait: join the thread's ended flag, its last store, is already set
    static_cast<void>(thread.join());
}

namespace io = stxlib::io;

// One side's events, recorded for the test's waits.
struct Side final {
    stxlib::Mutex mutex{};
    stxlib::ConditionVariable changed{};
    // Under mutex.
    std::vector<std::string> lines{};
    std::vector<io::StreamId> accepted{};
    std::int64_t peer{};
    bool ended{};
};

io::Take side_message(void* context, const io::Message& message) noexcept {
    Side& side = *static_cast<Side*>(context);
    {
        const stxlib::ScopedLock lock(side.mutex);
        side.lines.emplace_back(reinterpret_cast<const char*>(message.bytes.data()), message.bytes.count());
    }
    side.changed.notify_all();
    return io::Take::taken;
}

void side_ended(void* context, io::StreamId, const io::StreamEnd&) noexcept {
    Side& side = *static_cast<Side*>(context);
    {
        const stxlib::ScopedLock lock(side.mutex);
        side.ended = true;
    }
    side.changed.notify_all();
}

void side_accepted(void* context, io::ListenerId, io::StreamId stream, stxlib::i64 peer) noexcept {
    Side& side = *static_cast<Side*>(context);
    {
        const stxlib::ScopedLock lock(side.mutex);
        side.accepted.push_back(stream);
        side.peer = static_cast<std::int64_t>(peer);
    }
    side.changed.notify_all();
}

io::StreamEvents side_events(Side& side) noexcept {
    io::StreamEvents events{};
    events.context = &side;
    events.message = &side_message;
    events.ended = &side_ended;
    return events;
}

// A client's stream, as the bridge connects (gui_forms_attach): the
// program's close ends it. The program's side keeps its stream open after
// the client's end for the replies (attach_stream_options, close_on_peer_end
// false), so a client made with those options would never end.
io::StreamOptions client_options() noexcept {
    io::StreamOptions options = attach_stream_options();
    options.close_on_peer_end = true;
    return options;
}

io::ListenerOptions side_listener(Side& side) noexcept {
    io::ListenerOptions options{};
    options.stream = attach_stream_options();
    options.stream_events = side_events(side);
    options.events.context = &side;
    options.events.accepted = &side_accepted;
    return options;
}

// A named phase: waits until `done` holds for `side`, or fails the test by
// name at the bound.
struct SideWait final {
    const Side* side{};
    bool (*done)(const Side&) noexcept {};
};

bool side_wait_over(const void* context) noexcept {
    const SideWait& wait = *static_cast<const SideWait*>(context);
    return wait.done(*wait.side);
}

void wait_phase(Side& side, bool (*done)(const Side&) noexcept, const char* what) {
    const SideWait wait{&side, done};
    stxlib::ScopedLock lock(side.mutex);
    if (side_wait_over(&wait)) return;
    std::cerr << "automation attach test: waiting for " << what << "\n";
    std::cerr.flush();
    // stxc-wait: peer the loop's events end it; a hang is the watchdog's and ctest's
    side.changed.wait(lock, &side_wait_over, &wait);
}

bool one_accepted(const Side& side) noexcept {
    return !side.accepted.empty();
}

bool two_lines(const Side& side) noexcept {
    return side.lines.size() >= 2U;
}

bool one_line(const Side& side) noexcept {
    return !side.lines.empty();
}

bool side_has_ended(const Side& side) noexcept {
    return side.ended;
}

io::StreamId first_accepted(Side& side) {
    const stxlib::ScopedLock lock(side.mutex);
    return side.accepted.front();
}

std::vector<std::string> lines_of(Side& side) {
    const stxlib::ScopedLock lock(side.mutex);
    std::vector<std::string> lines = side.lines;
    return lines;
}

stxlib::View<stxlib::Byte> bytes_of(std::string_view text) noexcept {
    return stxlib::View<stxlib::Byte>(reinterpret_cast<const stxlib::Byte*>(text.data()), text.size());
}

stxlib::TextView text_of(const std::string& text) {
    const stxlib::OperationResult<stxlib::TextView> checked = stxlib::validate_utf8(text.data(), text.size());
    require(checked.succeeded(), "the address is UTF-8");
    return *checked.value();
}

io::LoopThread start_loop() {
    stxlib::OperationResult<io::LoopThread> started = io::LoopThread::start(attach_loop_limits(), io::UiWake{});
    require(started.succeeded(), "the attach loop starts");
    return std::move(*started.value());
}

// The loop's stop and join, a named phase on a thread of its own.
struct StopRun final {
    io::LoopThread* loop{};
};

void stop_thread(const stxlib::StopSignal&, void* argument) noexcept {
    StopRun& run = *static_cast<StopRun*>(argument);
    static_cast<void>((*run.loop).stop().join());
}

void stop_loop_bounded(io::LoopThread& loop, const char* what) {
    StopRun run{&loop};
    Bounded stopping{};
    stopping.entry = &stop_thread;
    stopping.context = &run;
    stxlib::Thread thread = start_bounded(stopping, "the loop's stopper");
    finish_bounded(stopping, thread, what);
}

AttachProgram test_program(const char* identity) {
    AttachProgram program{};
    program.identity = identity;
    program.name = "Attach Test";
    program.executable = "/tests/attach";
    return program;
}

// The entry the listing has for `address`, or one with process 0.
AttachListing listed(const std::string& address) {
    for (const AttachListing& listing : list_attach_endpoints()) {
        if (listing.address == address) return listing;
    }
    return AttachListing{};
}

bool file_exists(const std::string& path) {
    const std::ifstream file(path);
    return file.good();
}

// The discovery entry's path: <run>/<pid>.info.
std::string info_path(std::int64_t process) {
    std::string error{};
    const std::string directory = attach_run_directory(false, error);
#if defined(_WIN32)
    return directory + "\\" + std::to_string(process) + ".info";
#else
    return directory + "/" + std::to_string(process) + ".info";
#endif
}

void same_user_connection() {
    std::string error{};
    std::string address{};
    // The events contexts outlive the loop (~LoopThread raises the ended
    // events of the streams still open).
    Side server{};
    Side client{};
    io::LoopThread loop = start_loop();
    const std::int64_t process = static_cast<std::int64_t>(stxlib::process_id());
    {
        const std::unique_ptr<AttachEndpoint> endpoint =
            AttachEndpoint::listen(loop.loop(), test_program("app.tests.attach"), side_listener(server), error);
        require(endpoint != nullptr, "the endpoint listens");
        address = (*endpoint).address();
        std::string path_error{};
        require(attach_socket_path(process, path_error) == address, "attach_socket_path names the endpoint");
#if defined(_WIN32)
        require(address.rfind("\\\\.\\pipe\\gui-forms-", 0U) == 0U, "the endpoint is a named pipe");
#else
        struct stat socket_status {};
        require(lstat(address.c_str(), &socket_status) == 0 && S_ISSOCK(socket_status.st_mode) &&
                    (socket_status.st_mode & 0777U) == 0600U && socket_status.st_uid == getuid(),
                "the socket is the user's own, mode 0600");
        const std::string directory = address.substr(0U, address.rfind('/'));
        struct stat directory_status {};
        require(lstat(directory.c_str(), &directory_status) == 0 && S_ISDIR(directory_status.st_mode) &&
                    (directory_status.st_mode & 0077U) == 0U && directory_status.st_uid == getuid(),
                "the run directory is the user's own, mode 0700");
#endif
        const AttachListing first = listed(address);
        require(first.identity == "app.tests.attach" && first.name == "Attach Test" &&
                    first.executable == "/tests/attach" && first.tools == 0U,
                "the discovery entry appears with the endpoint");
        (*endpoint).publish(12U, "The test program.\nMore of its note.");
        const AttachListing published = listed(address);
        require(published.tools == 12U && published.note == "The test program.",
                "publish rewrites the entry: the tool count and the note's first line");

        stxlib::OperationResult<io::StreamId> connected =
            loop.loop().connect_local(text_of(address), client_options(), side_events(client));
        require(connected.succeeded(), "a client of the same user connects");
        const io::StreamId to_program = *connected.value();
        wait_phase(server, &one_accepted, "the endpoint's accepted event for a same-user client");
        require(server.peer == process || server.peer == 0, "the accepted event names the connecting process");
#if defined(__APPLE__) || defined(__linux__) || defined(_WIN32)
        require(server.peer == process, "the host names the connecting process, for the console's label");
#endif
        require(loop.loop().send(to_program, bytes_of("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}\nhelp\n")) ==
                    io::SendResult::accepted,
                "the client writes two lines");
        wait_phase(server, &two_lines, "the client's two lines at the program");
        const std::vector<std::string> got = lines_of(server);
        require(got[0] == "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}" && got[1] == "help",
                "each line arrives whole, the first one first");
        const io::StreamId accepted = first_accepted(server);
        require(loop.loop().send(accepted, bytes_of("ok\n")) == io::SendResult::accepted, "the program answers");
        wait_phase(client, &one_line, "the program's answer at the client");
        require(lines_of(client).front() == "ok", "the client reads the answer");
        // Closing the program's side ends the client's too.
        require(loop.loop().close(accepted, io::CloseMode::flush) == io::CloseResult::accepted,
                "the program closes the connection");
        wait_phase(client, &side_has_ended, "the client's end after the program closed");
    }
    require(listed(address).process == 0 && !file_exists(info_path(process)),
            "the discovery entry goes with the endpoint");
    stop_loop_bounded(loop, "the attach loop's stop and join after the endpoint closed");
}

void ended_entries_are_removed() {
    std::string error{};
    const std::string directory = attach_run_directory(true, error);
    require(!directory.empty(), "the run directory can be made");
#if defined(_WIN32)
    const std::string stale = directory + "\\2147483646.info";
#else
    const std::string stale = directory + "/2147483646.info";
#endif
    {
        std::ofstream file(stale);
        file << "name: gone\npid: 2147483646\nsocket: " << directory << "/2147483646.sock\n";
    }
    require(file_exists(stale), "an ended process's entry is written");
    bool shown = false;
    for (const AttachListing& listing : list_attach_endpoints()) shown = shown || listing.process == 2147483646;
    require(!shown && !file_exists(stale), "the listing leaves out and removes an ended process's entry");
}

// A client that says nothing holds nothing: closing its stream ends it at
// once (there is no blocked read to abort), and the loop's stop and join
// end with a second silent client still connected. Each is a named phase.
void silent_client_is_closed() {
    std::string error{};
    // The events contexts outlive the loop (~LoopThread raises the ended
    // events of the streams still open).
    Side server{};
    Side client{};
    Side lingering{};
    io::LoopThread loop = start_loop();
    {
        const std::unique_ptr<AttachEndpoint> endpoint =
            AttachEndpoint::listen(loop.loop(), test_program("app.tests.stall"), side_listener(server), error);
        require(endpoint != nullptr, "a second endpoint listens");
        stxlib::OperationResult<io::StreamId> connected =
            loop.loop().connect_local(text_of((*endpoint).address()), client_options(), side_events(client));
        require(connected.succeeded(), "a client connects and says nothing");
        wait_phase(server, &one_accepted, "the endpoint's accepted event for a silent client");
        const io::StreamId accepted = first_accepted(server);
        require(loop.loop().close(accepted, io::CloseMode::discard) == io::CloseResult::accepted,
                "the program closes the silent connection");
        wait_phase(client, &side_has_ended, "the silent client's end after its stream closed");
        stxlib::OperationResult<io::StreamId> second = loop.loop().connect_local(
            text_of((*endpoint).address()), client_options(), side_events(lingering));
        require(second.succeeded(), "a second silent client connects");
    }
    stop_loop_bounded(loop, "the attach loop's stop and join with a silent client connected");
}


} // namespace

void door_lines() {
    const DoorLine plain = read_door_line("  help plan_paint.draw \r");
    require(plain.request.empty() && plain.command == "help plan_paint.draw", "a line without an ID is the command");
    const DoorLine tagged = read_door_line("#a-7 plan_paint.draw shape=line");
    require(tagged.request == "a-7" && tagged.command == "plan_paint.draw shape=line", "#<id> leads the command");
    require(read_door_line("#?x help").request.empty(), "an ID of other characters is no ID");
    require(read_door_line("#12345678901234567 help").request.empty(), "an ID past 16 characters is no ID");
    require(door_reply_frame("ok: drew\n.hidden", "7", false) == "ok: drew\n..hidden\n. #7 ok\n",
            "a reply's lines, a dot doubled, then the end line with the ID");
    require(door_reply_frame("", "", true) == ". error\n", "an empty failure is its end line");
    require(door_reply_frame("[1] ok", "9", true, 2U) == "[1] ok\n. #9 error at 2\n", "a chain names its failure");
    const std::vector<ChainPart> chain = split_console_chain("help && call windows ; tools");
    require(chain.size() == 3U && chain[0].command == "help" && chain[0].join == ChainJoin::on_success &&
                chain[1].command == "call windows" && chain[1].join == ChainJoin::always &&
                chain[2].command == "tools" && chain[2].join == ChainJoin::end,
            "&& and ; split a line, each part trimmed");
    const std::vector<ChainPart> quoted =
        split_console_chain("call find name=\"a && b; c\" text='x;y' ; call act {\"keys\":\"a;b\",\"l\":[\"&&\"]}");
    require(quoted.size() == 2U && quoted[0].command == "call find name=\"a && b; c\" text='x;y'" &&
                quoted[1].command == "call act {\"keys\":\"a;b\",\"l\":[\"&&\"]}",
            "separators inside quotes and JSON are not separators");
    require(split_console_chain("call find name=\"a\\\"&&\"").size() == 1U, "an escaped quote stays in its string");
    require(split_console_chain("help").size() == 1U, "an unchained line is one part");
    require(door_id_valid("3fa9c21b") && !door_id_valid("3FA9C21B") && !door_id_valid("3fa9c21") &&
                !door_id_valid("../../x1"),
            "an ID is 8 lowercase hexadecimal digits");
    AttachListing written{};
    written.process = 7;
    written.address = "/s";
    written.door = "3fa9c21b";
    AttachListing read{};
    require(parse_attach_info(attach_info_text(written), read) && read.door == "3fa9c21b",
            "the discovery entry names the folder");
    written.door = "../home";
    require(parse_attach_info(attach_info_text(written), read) && read.door.empty(), "a bad ID is not read");
}

#if !defined(_WIN32)
void door_round_trip() {
    std::string error{};
    std::string folder{};
    io::LoopThread loop = start_loop();
    {
        const std::unique_ptr<CommandDoor> door = CommandDoor::open(loop.loop(), error);
        require(door != nullptr, "the command folder opens: " + error);
        folder = (*door).folder();
        require(folder == "/tmp/" + (*door).id() && door_id_valid((*door).id()), "the folder is /tmp/<id>");
        struct stat status {};
        require(lstat(folder.c_str(), &status) == 0 && S_ISDIR(status.st_mode) &&
                    (status.st_mode & 0777U) == 0700U && status.st_uid == getuid(),
                "the folder is the user's own, mode 0700");
        for (const char* const name : {"/in", "/out"}) {
            struct stat fifo {};
            require(lstat((folder + name).c_str(), &fifo) == 0 && S_ISFIFO(fifo.st_mode) &&
                        (fifo.st_mode & 0777U) == 0600U,
                    "its pipes are FIFOs, mode 0600");
        }
        require((*door).send_line("help") == "echo 'help' > " + folder + "/in; cat " + folder + "/out",
                "the printed command");
        const int writer = open((folder + "/in").c_str(), O_WRONLY | O_NONBLOCK);
        require(writer >= 0, "a writer opens `in` at once");
        const std::string_view lines = "#3 help\nsecond";
        require(write(writer, lines.data(), lines.size()) == static_cast<ssize_t>(lines.size()), "two lines written");
        static_cast<void>(close(writer));
        std::string line{};
        require((*door).read_command(line, 5000) == DoorWait::line && line == "#3 help", "the first line is read");
        require((*door).read_command(line, 50) == DoorWait::timed_out, "half a line waits, the writer's close no end");
        (*door).reply(door_reply_frame("hi\n.dot", "3", false));
        const int reader = open((folder + "/out").c_str(), O_RDONLY);
        require(reader >= 0, "a reader opens `out`");
        std::string got{};
        char buffer[256] = {};
        for (;;) {
            const ssize_t count = read(reader, buffer, sizeof(buffer));
            if (count <= 0) break;
            got.append(buffer, static_cast<std::size_t>(count));
        }
        static_cast<void>(close(reader));
        require(got == "hi\n..dot\n. #3 ok\n", "the reply reaches the reader, then its end: " + got);
        (*door).write_info("name: test\n");
        std::ifstream info(folder + "/info");
        std::string first{};
        std::string second{};
        std::getline(info, first);
        std::getline(info, second);
        require(first == "id: " + (*door).id() && second == "pid: " + std::to_string(getpid()),
                "info leads with the ID and the pid");
        (*door).interrupt();
        require((*door).read_command(line, 5000) == DoorWait::interrupted, "interrupt ends a wait");
    }
    struct stat gone {};
    require(lstat(folder.c_str(), &gone) != 0, "the folder goes with the door");
    remove_door_folder("../etc", 1);
    stop_loop_bounded(loop, "the attach loop's stop and join after the folder closed");
}

// The folder's door, closed on a thread (the bounded wait names it).
struct DoorClose final {
    std::unique_ptr<CommandDoor> door{};
};

void door_close_thread(const stxlib::StopSignal&, void* argument) noexcept {
    (*static_cast<DoorClose*>(argument)).door.reset();
}

// No timer on the folder's replies (the owner's ruling, 2026-11-29): a
// reply waits for a reader however late it comes, and the program's exit
// is the escalation that a reader which stops reading cannot hold.
void door_replies_have_no_timer() {
    std::string error{};
    io::LoopThread loop = start_loop();
    DoorClose closing{};
    closing.door = CommandDoor::open(loop.loop(), error);
    require(closing.door != nullptr, "the command folder opens: " + error);
    const std::string out = (*closing.door).folder() + "/out";
    // A reply nobody reads yet is still there for a late reader.
    (*closing.door).reply(door_reply_frame("late", "", false));
    stxlib::sleep_for(stxlib::Duration::milliseconds(200));
    const int late = open(out.c_str(), O_RDONLY);
    require(late >= 0, "a late reader opens `out`");
    std::string got{};
    char buffer[256] = {};
    for (;;) {
        const ssize_t count = read(late, buffer, sizeof(buffer));
        if (count <= 0) break;
        got.append(buffer, static_cast<std::size_t>(count));
    }
    static_cast<void>(close(late));
    require(got == "late\n. ok\n", "the late reader gets the waiting reply: " + got);
    // A reader that never reads, and a reply larger than the pipe: the
    // writer waits for room (no timer), and closing the door (exit's
    // escalation) ends that wait and discards the rest.
    const int stalled = open(out.c_str(), O_RDONLY | O_NONBLOCK);
    require(stalled >= 0, "a reader that never reads opens `out`");
    (*closing.door).reply(door_reply_frame(std::string(1024U * 1024U, 'x'), "", false));
    stxlib::sleep_for(stxlib::Duration::milliseconds(100));
    Bounded bounded{};
    bounded.entry = &door_close_thread;
    bounded.context = &closing;
    stxlib::Thread thread = start_bounded(bounded, "closing the folder");
    finish_bounded(bounded, thread, "closing the folder with a reader that never reads");
    static_cast<void>(close(stalled));
    stop_loop_bounded(loop, "the attach loop's stop and join after the folder closed");
}
#else
// The pipe `name` as the terminated UTF-16 that CreateFileW takes, converted
// by STXlib at the host edge (stxlib/transcode.hpp), not widened by hand.
stxlib::Vector<stxlib::u16> pipe_name_utf16(const std::string& name) {
    stxlib::OperationResult<stxlib::Vector<stxlib::u16>> converted = stxlib::utf16_of(text_of(name));
    require(converted.succeeded(), "the pipe name converts to UTF-16");
    stxlib::Vector<stxlib::u16> units = std::move(converted).take_value();
    require(units.push_copy(stxlib::u16{0}).succeeded(), "the pipe name takes its terminator");
    return units;
}

// Writes `text` to the pipe `name` and closes it.
bool write_pipe(const std::string& name, std::string_view text) {
    const stxlib::Vector<stxlib::u16> wide_name = pipe_name_utf16(name);
    const HANDLE pipe = CreateFileW(reinterpret_cast<LPCWSTR>(wide_name.begin()), GENERIC_WRITE, 0U, nullptr, OPEN_EXISTING, 0U, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) return false;
    DWORD wrote = 0U;
    const bool written = WriteFile(pipe, text.data(), static_cast<DWORD>(text.size()), &wrote, nullptr) != 0 &&
                         wrote == text.size();
    static_cast<void>(CloseHandle(pipe));
    return written;
}

// Everything the pipe `name` gives until its end.
bool read_pipe(const std::string& name, std::string& text) {
    const stxlib::Vector<stxlib::u16> wide_name = pipe_name_utf16(name);
    const HANDLE pipe = CreateFileW(reinterpret_cast<LPCWSTR>(wide_name.begin()), GENERIC_READ, 0U, nullptr, OPEN_EXISTING, 0U, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) return false;
    char buffer[256] = {};
    for (;;) {
        DWORD count = 0U;
        if (!ReadFile(pipe, buffer, sizeof(buffer), &count, nullptr) || count == 0U) break;
        text.append(buffer, count);
    }
    static_cast<void>(CloseHandle(pipe));
    return true;
}

struct PipeRead final {
    std::string name{};
    std::string text{};
    bool opened{};
};

void pipe_read_thread(const stxlib::StopSignal&, void* argument) noexcept {
    PipeRead& run = *static_cast<PipeRead*>(argument);
    run.opened = read_pipe(run.name, run.text);
}

void door_round_trip() {
    std::string error{};
    io::LoopThread loop = start_loop();
    {
        const std::unique_ptr<CommandDoor> door = CommandDoor::open(loop.loop(), error);
        require(door != nullptr, "the command folder opens: " + error);
        const std::string in = "\\\\.\\pipe\\" + (*door).id() + "\\in";
        const std::string out = "\\\\.\\pipe\\" + (*door).id() + "\\out";
        require((*door).send_line("help") == "echo help > " + in + " & type " + out, "the printed command");
        require(write_pipe(in, "#3 help\r\nsecond"), "a writer opens `in` and writes");
        std::string line{};
        require((*door).read_command(line, 5000) == DoorWait::line && line == "#3 help", "the first line is read");
        require((*door).read_command(line, 50) == DoorWait::timed_out, "half a line is no line");
        PipeRead reading{};
        reading.name = out;
        Bounded read_bounded{};
        read_bounded.entry = &pipe_read_thread;
        read_bounded.context = &reading;
        stxlib::Thread reader = start_bounded(read_bounded, "the reader of `out`");
        (*door).reply(door_reply_frame("hi\n.dot", "3", false));
        finish_bounded(read_bounded, reader, "a reader of `out` waiting for a reply");
        require(reading.opened && reading.text == "hi\n..dot\n. #3 ok\n",
                "the reply reaches the reader, then its end: " + reading.text);
        (*door).interrupt();
        require((*door).read_command(line, 5000) == DoorWait::interrupted, "interrupt ends a wait");
    }
    stop_loop_bounded(loop, "the attach loop's stop and join after the folder closed");
}
#endif

int main() {
    opening_lines();
    console_commands();
    error_lines();
    info_entries();
    peer_rule();
    same_user_connection();
    ended_entries_are_removed();
    silent_client_is_closed();
    door_lines();
    door_round_trip();
#if !defined(_WIN32)
    door_replies_have_no_timer();
#endif
    std::cout << "automation attach tests passed\n";
    return 0;
}
