#pragma once

// A GUI.Forms Windows window joins the accessibility tree once its first
// frame is on screen: the host paints that frame before the show, and the
// accessibility attach is start-up work its first WM_PAINT posts
// (WindowsHostState::finish_start_up; first_frame_show.hpp). A window's
// host_ready and ready callbacks run before the show, so there WM_GETOBJECT
// still answers with the system's proxies: an invisible window client with
// no children, and no GUI.Forms UI Automation provider. A test's client
// reads the tree only after the window's own provider serves it:
// - on the window's UI thread, after_accessibility_attach runs the client
//   from a timer once the provider is there, so that the callback returns
//   and the window is shown and painted first;
// - on a client thread, wait_for_accessibility_attach blocks until then
//   (the UI thread's message loop serves the calls).
// Either way a window that never attaches is reported, never waited for
// without end. Windows only.

#include <windows.h>
#include <uiautomation.h>

#include <chrono>
#include <cstdio>
#include <functional>
#include <thread>
#include <utility>

namespace gui_forms::test_support {

// How long a window may take from its ready callback to its attach: the
// first frame and one posted message, far below it on any runner.
inline constexpr std::chrono::seconds accessibility_attach_limit{10};

// Whether `hwnd` serves its own UI Automation provider (the GUI.Forms
// window's attach), rather than the system's proxies.
inline bool accessibility_attached(HWND hwnd) {
    const bool attached = UiaHasServerSideProvider(hwnd) != FALSE;
    return attached;
}

// The one deferred client of after_accessibility_attach (a test runs one
// fixture window at a time on its UI thread).
struct AttachWait final {
    HWND window{};
    std::function<void()> work{};
    std::chrono::steady_clock::time_point deadline{};
};

inline AttachWait& attach_wait() {
    static AttachWait wait{};
    return wait;
}

inline constexpr UINT_PTR attach_timer_id = 0x6741U;

inline void CALLBACK attach_timer(HWND hwnd, UINT, UINT_PTR id, DWORD) {
    AttachWait& wait = attach_wait();
    const bool attached = accessibility_attached(wait.window);
    if (!attached && std::chrono::steady_clock::now() < wait.deadline) return;
    KillTimer(hwnd, id);
    if (!attached) {
        std::fprintf(stderr, "the window did not join the accessibility tree within %lld seconds of its ready "
                             "callback\n", static_cast<long long>(accessibility_attach_limit.count()));
    }
    std::function<void()> work = std::move(wait.work);
    wait = AttachWait{};
    // The work catches its own failures: none may cross this callback.
    work();
}

// Runs `work` on `hwnd`'s UI thread once the window serves its own
// accessibility provider, or at accessibility_attach_limit with a report on
// standard error. Call it from the window's ready callback and return: the
// window is shown and painted from the message loop. `work` must not throw.
inline bool after_accessibility_attach(HWND hwnd, std::function<void()> work) {
    AttachWait& wait = attach_wait();
    if (wait.work) return false;
    wait.window = hwnd;
    wait.work = std::move(work);
    wait.deadline = std::chrono::steady_clock::now() + accessibility_attach_limit;
    const bool armed = SetTimer(hwnd, attach_timer_id, 10U, attach_timer) != 0U;
    if (!armed) wait = AttachWait{};
    return armed;
}

// On a client thread: waits until `hwnd` serves its own accessibility
// provider. False at accessibility_attach_limit.
inline bool wait_for_accessibility_attach(HWND hwnd) {
    const std::chrono::steady_clock::time_point deadline =
        std::chrono::steady_clock::now() + accessibility_attach_limit;
    while (!accessibility_attached(hwnd)) {
        if (std::chrono::steady_clock::now() >= deadline) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return true;
}

} // namespace gui_forms::test_support
