#pragma once

// The in-process test watchdog (hang watchdog layer A; owner, 2026-11-29:
// "a hang watchdog capability to kill builds early from within"; a run
// should take 30 minutes, and any test over 1 minute is a problem).
//
// cmake/TestWatchdog.cmake links tests/support/test_watchdog.cpp into every
// test program (and every shared runner) that links GUI.Forms' core. It arms
// itself while the program's statics are initialised, before main: the
// program then has test_watchdog_ceiling (60 s) to end, times the tree's
// slowdown in a sanitizer tree (10 for ASan with UBSan, 15 for
// ThreadSanitizer, as ctest's limits there). When the deadline
// passes, a watchdog thread ends the process through GUI.Forms' fail-fast
// path (gui_forms::detail::fail_fast, site "test.watchdog") with the reason
//
//   test watchdog: <program> exceeded <limit> in phase <phase>
//
// (written first straight to the standard error descriptor, past every
// lock, then as the fail-fast report's own line), so ctest's output says
// which program hung and in which step, and the
// fail-fast report adds its stack image (the watchdog thread's stack, whose
// image and offsets name the program; the phase names the hung step). The
// watchdog never joins, signals or waits for the hung thread, and runs no
// destructor: it works through static destruction too, so a hang at exit is
// caught as well. Should the report itself block (the hung thread holding
// the standard streams or the console), a second thread ends the process
// outright 5 s later (TerminateProcess on Windows, SIGKILL elsewhere); the
// reason was written already.
//
// What a test may do:
// - name its steps with watchdog_phase("accept"): one relaxed atomic store
//   of a pointer to the literal, no allocation, from any thread; the last
//   step named is the one the report prints ("start" before any);
// - lower its limit with lower_test_watchdog_limit. Nothing raises it: the
//   deadline only ever moves earlier.
//
// Programs that do not link GUI.Forms' core (and the high-integrity tree)
// have no watchdog; there ctest's TIMEOUT is the only bound. A tree
// configured with GUI_FORMS_TEST_WATCHDOG=OFF links it disarmed: these
// functions record, and nothing ends the process.

#include <chrono>
#include <cstddef>

namespace gui_forms::test_support {

// The longest any test program runs before the watchdog ends it, and the
// limit each one starts with, in the normal suite.
inline constexpr std::chrono::milliseconds test_watchdog_ceiling{60000};

// This tree's ceiling: test_watchdog_ceiling times its slowdown (1 outside
// the sanitizer trees).
[[nodiscard]] std::chrono::milliseconds tree_test_watchdog_ceiling() noexcept;

// The name of a step, made only from a string literal (checked when it is
// compiled), so the watchdog may keep its address for the life of the
// process.
class WatchdogPhase final {
public:
    template <std::size_t Count>
    consteval WatchdogPhase(const char (&name)[Count]) noexcept : name_(name) {}

    [[nodiscard]] constexpr const char* name() const noexcept { return name_; }

private:
    const char* name_;
};

// Records `phase` as the step the program is in. Any thread; the last store
// wins.
void watchdog_phase(WatchdogPhase phase) noexcept;

// Moves the deadline to `limit` from now when that is earlier than the
// deadline in force, and keeps it otherwise: a limit past this tree's
// ceiling, or past the time the program has left, changes nothing. A limit
// of zero or less ends the process at once. Returns the time left before
// the deadline now in force (never negative). Any thread.
std::chrono::milliseconds lower_test_watchdog_limit(std::chrono::milliseconds limit) noexcept;

// Names the program the report prints. The shared runners' registries
// (cmake/TestRunners.cmake) call it with the program they run, before its
// main; a program of its own is named by its executable's file name.
// `program` is copied (up to 127 bytes); a null `program` changes nothing.
void name_test_watchdog(const char* program) noexcept;

} // namespace gui_forms::test_support
