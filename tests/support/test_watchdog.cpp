// The in-process test watchdog: see test_watchdog.hpp. Linked as objects
// (not from an archive) into each test program and shared runner that links
// GUI.Forms' core (cmake/TestWatchdog.cmake), so its arming object below is
// always part of the image.
//
// Two threads, started while the statics are initialised and detached:
// - the watcher sleeps on a condition variable until the deadline (woken
//   early when a test lowers it), then marks the state tripped, wakes the
//   reaper, writes the reason straight to the standard error descriptor
//   and fails fast with it;
// - the reaper sleeps until the state is tripped, gives the fail-fast report
//   report_grace to end the process, and then ends it outright.
// Both are started at arming because starting a thread later may itself
// block (on Windows a new thread takes the loader lock). Neither ever takes
// a lock the test can hold: the state's mutex is the watchdog's own, held
// only to read or move the deadline. The state is never destroyed, so the
// threads may read it through static destruction and until the process
// ends.

#include "test_watchdog.hpp"

#include "src/core/failure/fail_fast.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string_view>
#include <thread>
#include <type_traits>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <signal.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <stdlib.h>
#endif
#endif

namespace gui_forms::test_support {
namespace {

using WatchdogClock = std::chrono::steady_clock;

// How much slower this tree runs the same programs (cmake/TestWatchdog.cmake
// defines it: 10 in the sanitize tree, 15 in the ThreadSanitizer tree, 1
// otherwise), and so the ceiling here.
#if defined(GUI_FORMS_TEST_WATCHDOG_SLOWDOWN)
constexpr int watchdog_slowdown = GUI_FORMS_TEST_WATCHDOG_SLOWDOWN;
#else
constexpr int watchdog_slowdown = 1;
#endif
static_assert(watchdog_slowdown >= 1, "a slowdown never shortens the ceiling");
constexpr std::chrono::milliseconds tree_ceiling = test_watchdog_ceiling * watchdog_slowdown;

// How long the fail-fast report may take before the reaper ends the process
// itself: the report writes a few dozen lines and allocates nothing, so it
// ends in milliseconds unless the hung thread holds what it writes through.
constexpr std::chrono::seconds report_grace{5};

// Bytes kept of the program's name (a longer one is cut), and of the reason
// passed to fail_fast (it fits GUI.Forms' whole-message copy; the record's
// own 200 bytes keep its start).
constexpr std::size_t program_name_capacity = 128U;
constexpr std::size_t reason_capacity = 320U;

// Bytes of an executable's path read from the host before its file name is
// taken.
constexpr std::size_t executable_path_capacity = 1024U;

// The step the program is in (watchdog_phase). Constant-initialised and
// trivially destructible, so a store needs no guard and works at any time
// in the process's life.
constinit std::atomic<const char*> current_phase{"start"};

// The watchdog's state: one per process, made by watchdog_state and never
// destroyed. Every member but `phase` (above) is read and written under
// `mutex`.
struct WatchdogState final {
    std::mutex mutex{};
    // The watcher waits on it; notified when the deadline moves earlier.
    std::condition_variable deadline_moved{};
    // The reaper waits on it; notified once, when the watcher trips.
    std::condition_variable tripped_signal{};
    // The deadline in force, and the limit that set it (for the reason).
    // time_point::max until the arming or a test sets one.
    WatchdogClock::time_point deadline{WatchdogClock::time_point::max()};
    std::chrono::milliseconds limit{tree_ceiling};
    bool armed{false};
    bool tripped{false};
    // The program's name, not terminated: program_size bytes of it.
    std::array<char, program_name_capacity> program{};
    std::size_t program_size{0U};
};

// The process's watchdog state, made on first use and never destroyed (the
// threads read it until the process ends; no destructor may end its life
// or wait for them).
WatchdogState& watchdog_state() noexcept {
    static WatchdogState* const state = new WatchdogState();
    return *state;
}

// A text of fixed capacity, built without allocating (the watcher composes
// its reason while the hung thread may hold the heap's lock). Text past the
// capacity is dropped.
template <std::size_t Capacity>
class FixedText final {
public:
    void append(const std::string_view text) noexcept {
        const std::size_t room = Capacity - size_;
        const std::size_t taken = text.size() < room ? text.size() : room;
        if (taken != 0U) {
            std::memcpy(text_.data() + size_, text.data(), taken);
        }
        size_ += taken;
    }

    void append_number(const long long value) noexcept {
        std::array<char, 24U> digits{};
        const int written = std::snprintf(digits.data(), digits.size(), "%lld", value);
        if (written > 0) {
            append(std::string_view(digits.data(), static_cast<std::size_t>(written)));
        }
    }

    // Borrows this text, so a temporary has none to lend.
    [[nodiscard]] std::string_view view() const& noexcept {
        const std::string_view text(text_.data(), size_);
        return text;
    }
    std::string_view view() const&& = delete;

private:
    std::array<char, Capacity> text_{};
    std::size_t size_ = 0U;
};

// The last path segment of `path` (after the last '/' or '\'), without a
// trailing ".exe".
std::string_view file_name_of(const std::string_view path) noexcept {
    const std::size_t separator = path.find_last_of("/\\");
    std::string_view name = path;
    if (separator != std::string_view::npos) {
        name = path.substr(separator + 1U);
    }
    const std::string_view windows_suffix = ".exe";
    if (name.size() > windows_suffix.size() && name.substr(name.size() - windows_suffix.size()) == windows_suffix) {
        name = name.substr(0U, name.size() - windows_suffix.size());
    }
    return name;
}

// Copies `name` into the state's program name, cut to its capacity.
// Called with the state's mutex held.
void keep_program_name(WatchdogState& state, const std::string_view name) noexcept {
    const std::size_t size = name.size() < state.program.size() ? name.size() : state.program.size();
    if (size != 0U) {
        std::memcpy(state.program.data(), name.data(), size);
    }
    state.program_size = size;
}

// The file name of this process's executable, read from the host into
// `path_room` (which the result borrows); "test program" where the host
// does not say. Called once, at arming.
std::string_view read_executable_name(std::array<char, executable_path_capacity>& path_room) noexcept {
    const std::string_view unknown = "test program";
#if defined(_WIN32)
    const DWORD length = GetModuleFileNameA(nullptr, path_room.data(), static_cast<DWORD>(path_room.size()));
    if (length == 0U || length >= path_room.size()) {
        return unknown;
    }
    const std::string_view path(path_room.data(), static_cast<std::size_t>(length));
#elif defined(__APPLE__)
    const char* const program = getprogname();
    if (program == nullptr) {
        return unknown;
    }
    const std::size_t length = std::strlen(program);
    const std::size_t kept = length < path_room.size() ? length : path_room.size();
    std::memcpy(path_room.data(), program, kept);
    const std::string_view path(path_room.data(), kept);
#elif defined(__linux__)
    const ssize_t length = readlink("/proc/self/exe", path_room.data(), path_room.size());
    if (length <= 0 || static_cast<std::size_t>(length) >= path_room.size()) {
        return unknown;
    }
    const std::string_view path(path_room.data(), static_cast<std::size_t>(length));
#else
    static_cast<void>(path_room);
    const std::string_view path = unknown;
#endif
    const std::string_view name = file_name_of(path);
    return name.empty() ? unknown : name;
}

// A crash dialog or Windows Error Reporting would hold the ending process
// until someone dismissed it; the watchdog's end must be immediate.
void quiet_crash_reporting() noexcept {
#if defined(_WIN32)
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#if defined(_MSC_VER) || defined(_UCRT)
    _set_abort_behavior(0U, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
#endif
}

// Writes `text` straight to the standard error handle, past every library
// lock (the watcher's reason and the reaper's one line; its result is
// ignored, since the process is ending and has nowhere else to say it).
void write_last_words(const std::string_view text) noexcept {
#if defined(_WIN32)
    const HANDLE error = GetStdHandle(STD_ERROR_HANDLE);
    DWORD written = 0U;
    const BOOL wrote = WriteFile(error, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
    static_cast<void>(wrote);
#else
    const ssize_t written = write(STDERR_FILENO, text.data(), text.size());
    static_cast<void>(written);
#endif
}

// Ends the process at once, running nothing of its own: no atexit handler,
// no destructor, no C runtime lock (the C runtime's abort and _exit may
// wait for its exit lock, which a main thread that is running the exit
// handlers holds).
[[noreturn]] void end_process_now() noexcept {
#if defined(_WIN32)
    const BOOL ended = TerminateProcess(GetCurrentProcess(), 3U);
    static_cast<void>(ended);
#else
    const int sent = kill(getpid(), SIGKILL);
    static_cast<void>(sent);
    // The signal ends the process when the kernel next schedules it; give
    // it that moment before the fallback below (macOS ran the fallback
    // first, ending with status 3).
    std::this_thread::sleep_for(std::chrono::seconds(1));
#endif
    // Not reached once the host has ended the process; status 3 as
    // Windows' abort.
    std::_Exit(3);
}

// The reason the report prints:
// "test watchdog: <program> exceeded <limit> in phase <phase>". Called with
// the state's mutex held.
FixedText<reason_capacity> compose_reason(const WatchdogState& state) noexcept {
    FixedText<reason_capacity> reason;
    reason.append("test watchdog: ");
    reason.append(std::string_view(state.program.data(), state.program_size));
    reason.append(" exceeded ");
    const long long milliseconds = static_cast<long long>(state.limit.count());
    if (milliseconds % 1000 == 0) {
        reason.append_number(milliseconds / 1000);
        reason.append(" s");
    } else {
        reason.append_number(milliseconds);
        reason.append(" ms");
    }
    reason.append(" in phase ");
    const char* const phase = current_phase.load(std::memory_order_relaxed);
    reason.append(std::string_view(phase));
    return reason;
}

// The watcher thread: see the top of this file.
void watch(WatchdogState* const watched) noexcept {
    WatchdogState& state = *watched;
    std::unique_lock<std::mutex> lock(state.mutex);
    // Each wake rereads the deadline: a test may have moved it earlier, and
    // a wake may be spurious.
    while (WatchdogClock::now() < state.deadline) {
        const WatchdogClock::time_point deadline = state.deadline;
        static_cast<void>(state.deadline_moved.wait_until(lock, deadline));
    }
    const FixedText<reason_capacity> reason = compose_reason(state);
    state.tripped = true;
    lock.unlock();
    state.tripped_signal.notify_all();
    quiet_crash_reporting();
    // The reason first, past every lock: the fail-fast path below can wait
    // on locks the hung thread holds (on macOS it blocked while the hung
    // thread held the standard streams' locks), and then only this line and
    // the reaper's say what happened.
    FixedText<reason_capacity + 1U> line;
    line.append(reason.view());
    line.append("\n");
    write_last_words(line.view());
    gui_forms::detail::fail_fast("test.watchdog", reason.view());
}

// The reaper thread: see the top of this file.
void reap(WatchdogState* const watched) noexcept {
    WatchdogState& state = *watched;
    {
        std::unique_lock<std::mutex> lock(state.mutex);
        while (!state.tripped) {
            state.tripped_signal.wait(lock);
        }
    }
    std::this_thread::sleep_for(report_grace);
    write_last_words("test watchdog: the fail-fast report did not end the process within 5 s; ending it now\n");
    end_process_now();
}

// Arms the watchdog once: the ceiling from now (unless a test already set
// an earlier deadline), the program's name, and the two threads. A thread
// that cannot start ends the process (std::terminate, through noexcept): a
// test program that cannot start one cannot be trusted to end either.
void arm() noexcept {
    std::array<char, executable_path_capacity> path_room{};
    const std::string_view executable = read_executable_name(path_room);
    WatchdogState& state = watchdog_state();
    {
        const std::lock_guard<std::mutex> lock(state.mutex);
        if (state.armed) {
            return;
        }
        state.armed = true;
        const WatchdogClock::time_point ceiling = WatchdogClock::now() + tree_ceiling;
        if (ceiling < state.deadline) {
            state.deadline = ceiling;
            state.limit = tree_ceiling;
        }
        if (state.program_size == 0U) {
            keep_program_name(state, executable);
        }
    }
    std::thread watcher(&watch, &state);
    watcher.detach();
    std::thread reaper(&reap, &state);
    reaper.detach();
}

// Whether the watchdog arms itself: not in a tree configured with
// GUI_FORMS_TEST_WATCHDOG=OFF (cmake/TestWatchdog.cmake), where the
// functions below still link and only record.
#if defined(GUI_FORMS_TEST_WATCHDOG_DISARMED)
constexpr bool watchdog_arms = false;
#else
constexpr bool watchdog_arms = true;
#endif

// Arms the watchdog while the program's statics are initialised. It owns
// nothing, so nothing of it runs at exit.
class WatchdogArming final {
public:
    WatchdogArming() noexcept {
        if (watchdog_arms) {
            arm();
        }
    }
};
static_assert(std::is_trivially_destructible_v<WatchdogArming>);

const WatchdogArming arming{};

} // namespace

std::chrono::milliseconds tree_test_watchdog_ceiling() noexcept {
    return tree_ceiling;
}

void watchdog_phase(const WatchdogPhase phase) noexcept {
    current_phase.store(phase.name(), std::memory_order_relaxed);
}

std::chrono::milliseconds lower_test_watchdog_limit(const std::chrono::milliseconds limit) noexcept {
    std::chrono::milliseconds bounded = limit;
    if (bounded > tree_ceiling) {
        bounded = tree_ceiling;
    }
    if (bounded < std::chrono::milliseconds::zero()) {
        bounded = std::chrono::milliseconds::zero();
    }
    WatchdogState& state = watchdog_state();
    const WatchdogClock::time_point now = WatchdogClock::now();
    const WatchdogClock::time_point asked = now + bounded;
    bool moved = false;
    std::chrono::milliseconds left = std::chrono::milliseconds::zero();
    {
        const std::lock_guard<std::mutex> lock(state.mutex);
        if (asked < state.deadline) {
            state.deadline = asked;
            state.limit = bounded;
            moved = true;
        }
        if (state.deadline > now) {
            left = std::chrono::duration_cast<std::chrono::milliseconds>(state.deadline - now);
        }
    }
    if (moved) {
        state.deadline_moved.notify_all();
    }
    return left;
}

void name_test_watchdog(const char* const program) noexcept {
    if (program == nullptr) {
        return;
    }
    const std::string_view name(program, std::strlen(program));
    WatchdogState& state = watchdog_state();
    const std::lock_guard<std::mutex> lock(state.mutex);
    keep_program_name(state, name);
}

} // namespace gui_forms::test_support
