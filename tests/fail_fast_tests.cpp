// The fail-fast boundary (owner, 2026-11-11; STXlib's fail-fast gate since
// the A2 swap-in): an exception reaching call_failing_fast prints the site,
// the exception's whole text, the record, the shadow frames and a stack,
// then ends the process. Each mode triggers one boundary and prints "survived" only
// if the process was not ended; CTest passes a mode when its report line
// appears and "survived" does not.

#include "gui_forms/diagnostics/shadow_frames/shadow_frames.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/event.hpp"
#include "gui_forms/engine/motion_value/motion_value.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/host/types/host_types.hpp"
#include "gui_forms/scheduler/frame_request_token/frame_request_token.hpp"
#include "gui_forms/scheduler/types/scheduler_types.hpp"
#include "gui_forms/text/markdown/markdown.hpp"
#include "gui_forms/value/value.hpp"
#include "gui_forms/window/window.hpp"
#include "headless_host.hpp"
#include "src/core/failure/fail_fast.hpp"
#include "src/core/failure/proven_calls.hpp"
#include "support/c_stream_lock.hpp"
#include "support/routed_input_probe.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <variant>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

using namespace gui_forms;
using namespace std::chrono_literals;

// A death test must not open the system's crash dialog, which would hold
// the test until someone dismisses it.
void quiet_crash_reporting() {
#if defined(_WIN32)
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#if defined(_MSC_VER) || defined(_UCRT)
    _set_abort_behavior(0U, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
#endif
}

int throw_injected(int value) {
    if (value != 0) throw std::runtime_error("injected direct failure");
    return value;
}

// Throws under one shadow frame, which unwinding closes before the boundary
// catches; the report must still print it (the failure snapshot).
int throw_in_frame(int value) {
    const ShadowFrameScope frame(ShadowFrameKind::event_callback, "fail-fast.frame", "click", 0U);
    if (value != 0) throw std::runtime_error("injected framed failure");
    return value;
}

// Throws a message longer than an STXlib error record keeps (200 bytes).
int throw_long(int value) {
    if (value != 0) throw std::runtime_error(std::string(300U, 'L') + "END");
    return value;
}

class ThrowingTick final {
public:
    void operator()(FrameTime) const { throw std::runtime_error("injected timer failure"); }
};

class ThrowingMover final : public Control {
public:
    explicit ThrowingMover(StableId stable_id)
        : Control(std::move(stable_id)), value(*this, MotionCurve::timed(100ms, MotionEasing::linear)) {
        value.set_listener(MotionListener::bind<ThrowingMover, &ThrowingMover::on_step>(*this));
    }
    void on_step(const MotionStep&) { throw std::runtime_error("injected listener failure"); }
    MotionValue value;
};

class ThrowingProbe final : public gui_forms::tests::RoutedInputProbe<Control> {
public:
    explicit ThrowingProbe(StableId stable_id) : gui_forms::tests::RoutedInputProbe<Control>(std::move(stable_id)) {}

protected:
    void routed_pointer(PointerEvent&) override { throw std::runtime_error("injected event failure"); }
};

void direct_mode() {
    const int result = gui_forms::detail::call_failing_fast("test.direct", &throw_injected, 1);
    std::printf("returned %d\n", result);
}

void shadow_frames_mode() {
    const int result = gui_forms::detail::call_failing_fast("test.frames", &throw_in_frame, 1);
    std::printf("returned %d\n", result);
}

void long_message_mode() {
    const int result = gui_forms::detail::call_failing_fast("test.long", &throw_long, 1);
    std::printf("returned %d\n", result);
}

void invariant_mode() {
    gui_forms::detail::fail_fast("test.invariant", "an invariant broke");
}

// The report must finish while another thread holds C stderr's lock and a
// SIGABRT handler would block: it writes raw (no stdio, console or iostream
// lock) and ends the process with no handler.
std::atomic<bool> stderr_held{false};

void hold_stderr_forever() {
    gui_forms::test_support::lock_c_stream(stderr);
    stderr_held.store(true, std::memory_order_release);
    for (;;) std::this_thread::sleep_for(1h);
}

void blocking_abort_handler(int) {
    for (;;) {
    }
}

void locks_held_mode() {
    static_cast<void>(std::signal(SIGABRT, blocking_abort_handler));
    std::thread holder(hold_stderr_forever);
    holder.detach();
    while (!stderr_held.load(std::memory_order_acquire)) std::this_thread::yield();
    gui_forms::detail::fail_fast("test.locks_held", "the report finished");
}

// A function object a component holds, called from a noexcept path through
// call_object_failing_fast (STXC A5, class (b)).
class ThrowingObject final {
public:
    int operator()(int value) const {
        if (value != 0) throw std::runtime_error("injected object failure");
        return value;
    }
};

void object_mode() {
    const ThrowingObject target{};
    int value = 1;
    const int result = gui_forms::detail::call_object_failing_fast("test.object", target, value);
    std::printf("returned %d\n", result);
}

// Event handlers and delegate targets are application code behind the
// fail-fast gate (gui_forms/detail/fail_fast_gate.hpp): a callable
// subscription and a member handler at "event.handler", a delegate's target
// at "delegate.callback".
class ThrowingHandler final {
public:
    void operator()(int) const { throw std::runtime_error("injected handler failure"); }
};

class ThrowingOwner final : public Component {
public:
    void fail() { throw std::runtime_error("injected member failure"); }
};

class ThrowingTarget final {
public:
    void fail(int) { throw std::runtime_error("injected delegate failure"); }
};

void event_handler_mode() {
    Event<int> event;
    const SubscriptionToken token = event.subscribe(ThrowingHandler{});
    event.emit(1);
    std::printf("survived %d\n", static_cast<int>(token.connected()));
}

void member_handler_mode() {
    Event<> event;
    ThrowingOwner owner;
    on(event, owner, &ThrowingOwner::fail);
    event.emit();
    std::printf("survived\n");
}

void delegate_callback_mode() {
    ThrowingTarget target;
    const Delegate<int> bound = Delegate<int>::bind<ThrowingTarget, &ThrowingTarget::fail>(target);
    static_cast<void>(bound(1));
    std::printf("survived\n");
}

// A delivering boundary (a Value's validating handler) passes on only a
// std::exception; anything else still reaches the gate and ends the process.
struct NotAStandardError final {};

class NonStandardRefusal final {
public:
    void operator()(int) const { throw NotAStandardError{}; }
};

void delivering_non_standard_mode() {
    Value<int> volume(50);
    const SubscriptionToken token = volume.validating().subscribe(NonStandardRefusal{});
    try {
        volume.set(120);
    } catch (const std::exception&) {
        std::printf("survived as a delivered exception\n");
    }
    std::printf("survived %d\n", static_cast<int>(token.connected()));
}

// The proven-call helpers (STXC A5, class (a)) fail fast at their site when
// the caller's proof is broken.
void text_slice_mode() {
    const std::string_view text = "abc";
    const std::string_view slice = text_slice(text, 4U);
    std::printf("returned %zu\n", slice.size());
}

void push_within_capacity_mode() {
    std::vector<int> list{};
    list.reserve(1U);
    list.resize(list.capacity());
    push_within_capacity(list, 7, "test.push");
    std::printf("returned %zu\n", list.size());
}

void shrink_to_mode() {
    std::vector<int> list{1, 2};
    shrink_to(list, 3U, "test.shrink");
    std::printf("returned %zu\n", list.size());
}

struct CountVisitor final {
    int operator()(int value) const noexcept { return value; }
    int operator()(const std::string& value) const noexcept { return static_cast<int>(value.size()); }
};

// The helpers' kept proofs: each changes what its library call would and
// nothing throws. Prints "proven calls: ok".
int proven_calls_mode() {
    const std::string_view text = "abcdef";
    bool ok = text_slice(text, 2U) == "cdef" && text_slice(text, 2U, 3U) == "cde" && text_slice(text, 6U).empty();
    std::vector<int> list{};
    list.reserve(4U);
    push_within_capacity(list, 1, "test.proven");
    push_within_capacity(list, 3, "test.proven");
    insert_within_capacity(list, 1U, 2, "test.proven");
    insert_within_capacity(list, 3U, 4, "test.proven");
    ok = ok && list == std::vector<int>{1, 2, 3, 4} && list.capacity() == 4U;
    shrink_to(list, 2U, "test.proven");
    ok = ok && list == std::vector<int>{1, 2} && list.capacity() == 4U;
    const std::variant<int, std::string> number = 5;
    const std::variant<int, std::string> word = std::string("four");
    ok = ok && visit_held(CountVisitor{}, number, "test.proven") == 5 &&
         visit_held(CountVisitor{}, word, "test.proven") == 4;
    std::string failure = "earlier";
    keep_failure_message(failure, "the program failed");
    ok = ok && failure == "the program failed";
    std::fputs(ok ? "proven calls: ok\n" : "proven calls: wrong\n", stdout);
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}

void ui_timer_mode() {
    std::shared_ptr<Control> root = make_control<Control>(StableId("fail-fast.root"));
    (*root).set_requested_bounds({0.0, 0.0, 100.0, 60.0});
    Window window(root, {100.0, 60.0});
    const FrameTime due = FrameTime{} + 16ms;
    FrameRequestToken timer = window.schedule_ui_timer(*root, 16ms, due, ThrowingTick{});
    static_cast<void>(window.poll_frame_schedule(due));
    static_cast<void>(timer.connected());
}

// A client's own arrange with bounds that are not finite (THROW_INVENTORY
// S9): arrange_self fails fast rather than storing NaN.
void arrange_not_finite_mode() {
    std::shared_ptr<Control> root = make_control<Control>(StableId("fail-fast.arrange"));
    (*root).arrange(Rect{0.0, 0.0, std::numeric_limits<double>::quiet_NaN(), 10.0});
    std::puts("survived");
}

void motion_listener_mode() {
    std::shared_ptr<ThrowingMover> root = make_control<ThrowingMover>(StableId("fail-fast.mover"));
    (*root).set_requested_bounds({0.0, 0.0, 100.0, 60.0});
    Window window(root, {100.0, 60.0});
    static_cast<void>((*root).value.animate_to(1.0));
    static_cast<void>(window.poll_frame_schedule(FrameClock::now() + 1s));
}

void host_dispatch_mode() {
    std::shared_ptr<ThrowingProbe> probe = make_control<ThrowingProbe>(StableId("fail-fast.probe"));
    (*probe).set_requested_bounds({0.0, 0.0, 100.0, 80.0});
    Window window(probe, {100.0, 80.0});
    host::HeadlessHost host(window);
    static_cast<void>(host.dispatch(HostAttachEvent{{100.0, 80.0}, 1.0}, 1));
    PointerEvent pointer;
    pointer.action = PointerAction::down;
    pointer.button = PointerButton::primary;
    pointer.position = {10.0, 10.0};
    pointer.pointer_id = 7U;
    static_cast<void>(host.dispatch(pointer, 2));
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: gui_forms_fail_fast_tests direct|ui_timer|motion_listener|host_dispatch|shadow_frames|long_message|invariant|object|event_handler|member_handler|delegate_callback|text_slice|push_within_capacity|shrink_to|proven_calls|locks_held\n");
        return EXIT_FAILURE;
    }
    quiet_crash_reporting();
    const std::string_view mode = argv[1];
    if (mode == "direct") direct_mode();
    else if (mode == "ui_timer") ui_timer_mode();
    else if (mode == "motion_listener") motion_listener_mode();
    else if (mode == "host_dispatch") host_dispatch_mode();
    else if (mode == "shadow_frames") shadow_frames_mode();
    else if (mode == "long_message") long_message_mode();
    else if (mode == "invariant") invariant_mode();
    else if (mode == "arrange_not_finite") arrange_not_finite_mode();
    else if (mode == "object") object_mode();
    else if (mode == "event_handler") event_handler_mode();
    else if (mode == "member_handler") member_handler_mode();
    else if (mode == "delegate_callback") delegate_callback_mode();
    else if (mode == "delivering_non_standard") delivering_non_standard_mode();
    else if (mode == "text_slice") text_slice_mode();
    else if (mode == "push_within_capacity") push_within_capacity_mode();
    else if (mode == "shrink_to") shrink_to_mode();
    else if (mode == "proven_calls") return proven_calls_mode();
    else if (mode == "locks_held") locks_held_mode();
    else {
        std::fprintf(stderr, "unknown mode\n");
        return EXIT_FAILURE;
    }
    std::printf("survived\n");
    return EXIT_SUCCESS;
}
