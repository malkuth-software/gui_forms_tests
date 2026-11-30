// The hosted client's clean goodbye (docs/user/content-surfaces.md;
// docs/user/reliability-errors.md, "Your code's exceptions"): a hosted
// program whose application goes away, by a crash or any abnormal end,
// sees its channel end and shuts down in order. pump returns false without
// a stop request, sends return false, no signal is raised, the client's
// destructor returns, and the program's own destructors run (a stand-in
// connection records that it closed).
//
// POSIX only: the test plays the application's side of the channel in
// process, with a socket pair and a frames region in a temporary file, as
// the application hands them to a program it starts.

#include "gui_forms/content/hosted/hosted_client.hpp"
#include "gui_forms/content/hosted/hosted_protocol.hpp"

#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using namespace gui_forms;
using namespace std::chrono_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

constexpr std::uint64_t test_slot_bytes = 4096U;

volatile std::sig_atomic_t broken_pipes = 0;

void count_broken_pipe(int) { broken_pipes = broken_pipes + 1; }

// The application's end of one hosted channel, and the descriptors and
// environment a hosted program receives.
class ApplicationEnd final {
public:
    ApplicationEnd() {
        int pair[2] = {-1, -1};
        require(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0, "a socket pair opens");
        application_ = pair[0];
        const int program_channel = pair[1];
        std::string region_name = "/tmp/gui_forms_goodbye_XXXXXX";
        const int region = mkstemp(region_name.data());
        require(region >= 0, "a temporary frames region opens");
        static_cast<void>(unlink(region_name.c_str()));
        require(ftruncate(region, static_cast<off_t>(test_slot_bytes * hosted_slot_count)) == 0,
                "the frames region takes its size");
        set(hosted_environment_channel, std::to_string(program_channel));
        set(hosted_environment_frames, std::to_string(region));
        set(hosted_environment_slot_bytes, std::to_string(test_slot_bytes));
        set(hosted_environment_slot_count, std::to_string(hosted_slot_count));
    }

    ~ApplicationEnd() { go_away(); }

    ApplicationEnd(const ApplicationEnd&) = delete;
    ApplicationEnd& operator=(const ApplicationEnd&) = delete;

    // The application ends abnormally: its end of the channel closes with
    // no stop and no goodbye.
    void go_away() noexcept {
        if (application_ < 0) return;
        static_cast<void>(close(application_));
        application_ = -1;
    }

private:
    static void set(const std::string_view name, const std::string& value) {
        const std::string key(name);
        require(setenv(key.c_str(), value.c_str(), 1) == 0, "the hosted environment is set");
    }

    int application_ = -1;
};

// Stands in for a resource the hosted program holds (a database
// connection, a device): its destructor is the program's orderly close.
class Connection final {
public:
    explicit Connection(bool& closed) noexcept : closed_(closed) {}
    ~Connection() { closed_ = true; }
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

private:
    bool& closed_;
};

// The program notices the end through pump: false, with no stop request,
// and every later send is refused without a signal.
void test_pump_sees_the_channel_end() {
    bool connection_closed = false;
    {
        const Connection connection(connection_closed);
        ApplicationEnd application;
        const std::unique_ptr<HostedClient> client = HostedClient::connect();
        require(client != nullptr && (*client).connected(), "the hosted client connects");
        application.go_away();
        const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
        bool running = true;
        while (running && std::chrono::steady_clock::now() - start < 10s) running = (*client).pump(1000ms);
        require(!running && !(*client).connected() && !(*client).stop_requested(),
                "pump returns false when the application goes away, without a stop request");
        require(!(*client).heartbeat() && !(*client).goodbye(), "sends after the end return false");
        HostedFrameRecord record{};
        require(!(*client).publish(record), "a frame after the end is refused");
    }
    require(connection_closed, "the program's destructors run after the client's");
    require(broken_pipes == 0, "the channel's end raises no signal");
}

// The program is still sending when the application goes away: the sends
// fail without a signal and the destructor returns.
void test_sends_after_the_end_fail_quietly() {
    bool connection_closed = false;
    {
        const Connection connection(connection_closed);
        ApplicationEnd application;
        const std::unique_ptr<HostedClient> client = HostedClient::connect();
        require(client != nullptr, "the hosted client connects");
        application.go_away();
        bool sent = true;
        const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
        while (sent && std::chrono::steady_clock::now() - start < 10s) {
            sent = (*client).heartbeat();
            if (sent) static_cast<void>((*client).pump(10ms));
        }
        require(!sent && !(*client).connected(), "a send fails once the application has gone");
    }
    require(connection_closed && broken_pipes == 0, "the program closes in order with no signal");
}

// The program ends without noticing: its client's destructor returns
// promptly though nobody takes the last bytes.
void test_destructor_returns_after_the_end() {
    ApplicationEnd application;
    std::unique_ptr<HostedClient> client = HostedClient::connect();
    require(client != nullptr, "the hosted client connects");
    application.go_away();
    const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    client.reset();
    require(std::chrono::steady_clock::now() - start < 10s, "the destructor returns after the application has gone");
    require(broken_pipes == 0, "closing after the end raises no signal");
}

} // namespace

int main() {
    // A broken pipe would end the program at its default action; counting
    // it instead lets the test say so.
    static_cast<void>(std::signal(SIGPIPE, count_broken_pipe));
    try {
        test_pump_sees_the_channel_end();
        test_sends_after_the_end_fail_quietly();
        test_destructor_returns_after_the_end();
        std::cout << "hosted client goodbye tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "hosted client goodbye tests failed: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
