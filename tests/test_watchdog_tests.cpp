// The in-process test watchdog (tests/support/test_watchdog.hpp; hang
// watchdog layer A, owner 2026-11-29). This program links GUI.Forms' core,
// so cmake/TestWatchdog.cmake links the watchdog into it as into every
// other test program. Each mode is one ctest test (cmake/sections/main.cmake):
// - limits: a test lowers its limit, and nothing raises it; passes;
// - hang: lowers the limit to 300 ms and hangs holding a mutex; the
//   watchdog must end the process through the fail-fast path with its
//   reason, "test watchdog: gui_forms_test_watchdog_tests exceeded 300 ms
//   in phase deliberate hang", and the report's stack;
// - streams_hang: as hang, also holding the standard streams' locks, which
//   the fail-fast path can wait on (it did on macOS); the reason must still
//   appear (the watchdog writes it first, past every lock), and the process
//   must still end, through the report or the reaper 5 s later;
// - exit_hang: returns from main and hangs in a static destructor, while
//   the C runtime runs its exit handlers; the reason names phase "exit".
// A hang mode prints "survived" only if the watchdog failed to end it
// within two minutes; cmake/expect_fail_fast.cmake fails it then.

#include "support/test_watchdog.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>

namespace {

using gui_forms::test_support::lower_test_watchdog_limit;
using gui_forms::test_support::test_watchdog_ceiling;
using gui_forms::test_support::tree_test_watchdog_ceiling;
using gui_forms::test_support::watchdog_phase;

static_assert(test_watchdog_ceiling == std::chrono::seconds(60), "the owner's budget: one minute per test");

// The limit the hang modes lower to: far below the ceiling, so a pass shows
// the lowered deadline fired, and long enough for the program to reach its
// hang first.
constexpr std::chrono::milliseconds hang_limit{300};

// How long a hang mode waits before it gives up and says it survived: past
// the ceiling, so it survives only when the watchdog does nothing at all.
constexpr int hang_seconds = 120;

void require(const bool condition, const char* const message) {
    if (condition) {
        return;
    }
    std::fprintf(stderr, "test watchdog test failed: %s\n", message);
    std::exit(1);
}

int check_limits() {
    watchdog_phase("limits");
    const std::chrono::milliseconds ceiling = tree_test_watchdog_ceiling();
    require(ceiling >= test_watchdog_ceiling && ceiling % test_watchdog_ceiling == std::chrono::milliseconds::zero(),
            "this tree's ceiling is the normal one times a whole slowdown");
    const std::chrono::milliseconds raised = lower_test_watchdog_limit(ceiling + std::chrono::seconds(60));
    require(raised > std::chrono::milliseconds::zero() && raised <= ceiling,
            "a limit past the ceiling leaves at most the ceiling");
    const std::chrono::milliseconds lowered = lower_test_watchdog_limit(std::chrono::seconds(30));
    require(lowered > std::chrono::milliseconds::zero() && lowered <= std::chrono::seconds(30),
            "a test lowers its limit");
    watchdog_phase("raise refused");
    const std::chrono::milliseconds refused = lower_test_watchdog_limit(std::chrono::seconds(50));
    require(refused <= lowered, "a later, longer limit does not raise the deadline");
    std::fputs("test watchdog tests passed\n", stdout);
    return 0;
}

// Sleeps hang_seconds, one second at a time; the watchdog ends the process
// long before.
void hang() {
    for (int second = 0; second < hang_seconds; ++second) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
}

// The hung thread holds a mutex of its own, which nothing of the watchdog
// or the fail-fast report takes.
int hang_holding_mutex() {
    static_cast<void>(lower_test_watchdog_limit(hang_limit));
    watchdog_phase("deliberate hang");
    std::mutex held;
    const std::lock_guard<std::mutex> lock(held);
    hang();
    std::fputs("survived\n", stdout);
    return 1;
}

// The hung thread also holds the standard streams' locks, which the
// fail-fast path may wait on: only the watchdog's own line (written past
// every lock) and its reaper are then sure to work.
int hang_holding_streams() {
    static_cast<void>(lower_test_watchdog_limit(hang_limit));
    watchdog_phase("streams hang");
    std::mutex held;
    const std::lock_guard<std::mutex> lock(held);
#if defined(_WIN32)
    _lock_file(stdout);
    _lock_file(stderr);
#else
    flockfile(stdout);
    flockfile(stderr);
#endif
    hang();
    std::fputs("survived\n", stdout);
#if defined(_WIN32)
    _unlock_file(stderr);
    _unlock_file(stdout);
#else
    funlockfile(stderr);
    funlockfile(stdout);
#endif
    return 1;
}

// Hangs when it is destroyed: at exit, after main has returned.
class HangAtExit final {
public:
    HangAtExit() = default;
    HangAtExit(const HangAtExit&) = delete;
    HangAtExit& operator=(const HangAtExit&) = delete;

    ~HangAtExit() {
        hang();
        std::fputs("survived\n", stdout);
        std::fflush(stdout);
    }
};

int hang_at_exit() {
    static_cast<void>(lower_test_watchdog_limit(hang_limit));
    watchdog_phase("exit");
    // Made here, so it is destroyed first at exit, while the C runtime runs
    // its exit handlers (and before any static made earlier).
    static HangAtExit hung_at_exit;
    static_cast<void>(hung_at_exit);
    return 0;
}

} // namespace

int main(int argument_count, char** arguments) {
    require(argument_count == 2, "usage: gui_forms_test_watchdog_tests limits|hang|streams_hang|exit_hang");
    const char* const mode = arguments[1];
    if (std::strcmp(mode, "limits") == 0) {
        return check_limits();
    }
    if (std::strcmp(mode, "hang") == 0) {
        return hang_holding_mutex();
    }
    if (std::strcmp(mode, "streams_hang") == 0) {
        return hang_holding_streams();
    }
    if (std::strcmp(mode, "exit_hang") == 0) {
        return hang_at_exit();
    }
    require(false, "unknown mode");
    return 2;
}
