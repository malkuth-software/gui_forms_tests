// A killed sub-surface domain leaves nothing registered on live objects
// (HandleRegistry::abandon_domain). A ManagedThread run takes a domain,
// as a sub-surface's thread does, and registers what a client can: a
// subscription on an object of its own, a subscription attempt on the UI
// thread's object, and a callback posted to the UI thread's object. The run
// is killed and its domain abandoned. The class: whatever the dead domain
// registered outside itself must never call into the reclaimed run. Its
// posted callback is dropped from the UI thread's queue, unrun and
// unreleased; a subscription outside the domain was never admitted
// (find_component's domain rule), so none is left to revoke; the UI's
// object lives on and is released as any other.
#include "gui_forms/c/gf_abi.h"

#include "src/abi/stable/registry/abi_registry.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <stxlib/managed_thread.hpp>
#include <stxlib/stop_token.hpp>
#include <thread>

namespace {

using gui_forms::abi1::registry;
using gui_forms::abi1::ThreadDomain;

void require(const bool condition, const char* const message) {
    if (!condition) throw std::runtime_error(message);
}

void require_ok(const gf_status status, const std::string_view call) {
    if (status != GF_STATUS_OK) {
        throw std::runtime_error(std::string(call) + " failed with status " + std::to_string(status));
    }
}

gf_utf8_view text_view(const std::string_view text) {
    gf_utf8_view view{};
    view.data = text.data();
    view.size = text.size();
    return view;
}

struct Tables final {
    gf_objects_table objects{};
    gf_events_table events{};
    gf_dispatch_table dispatch{};
};

// What the dead run's callbacks did: none of it may happen after the kill.
// Process memory (the test's), so the counts stay readable.
struct Calls final {
    std::atomic<int> invoked{0};
    std::atomic<int> released{0};
};

void GF_CALL count_invoke(void* const context, gf_event* const event) {
    static_cast<void>(event);
    Calls& calls = *static_cast<Calls*>(context);
    calls.invoked.fetch_add(1, std::memory_order_acq_rel);
}

void GF_CALL count_release(void* const context) {
    Calls& calls = *static_cast<Calls*>(context);
    calls.released.fetch_add(1, std::memory_order_acq_rel);
}

gf_callback counting(Calls& calls) {
    gf_callback callback{};
    callback.struct_size = sizeof(gf_callback);
    callback.invoke = &count_invoke;
    callback.release = &count_release;
    callback.context = &calls;
    return callback;
}

struct Doomed final {
    const Tables* tables = nullptr;
    gf_object ui_target = 0U;
    Calls posted;
    Calls own_subscription;
    Calls outside_subscription;
    std::uint32_t domain = 0U;
    gf_status own_create = GF_STATUS_INTERNAL;
    gf_status own_subscribe = GF_STATUS_INTERNAL;
    gf_status outside_subscribe = GF_STATUS_INTERNAL;
    gf_status post = GF_STATUS_INTERNAL;
    std::atomic<int> reached{0};
};

// The run: a domain of its own, its registrations, then a wait at a safe
// point until killed.
void registers_then_hangs(const stxlib::StopSignal& stop, void* const context) noexcept {
    static_cast<void>(stop);
    Doomed& doomed = *static_cast<Doomed*>(context);
    const Tables& tables = *doomed.tables;
    try {
        doomed.domain = registry().begin_domain().value;
    } catch (...) {
        return;
    }
    gf_object own = 0U;
    doomed.own_create = tables.objects.create(text_view("Button"), text_view("abandoned.own"), &own);
    gf_subscription own_subscription = 0U;
    const gf_callback own_callback = counting(doomed.own_subscription);
    doomed.own_subscribe = tables.events.subscribe(own, text_view("click"), &own_callback, &own_subscription);
    gf_subscription outside_subscription = 0U;
    const gf_callback outside_callback = counting(doomed.outside_subscription);
    doomed.outside_subscribe =
        tables.events.subscribe(doomed.ui_target, text_view("click"), &outside_callback, &outside_subscription);
    const gf_callback posted_callback = counting(doomed.posted);
    doomed.post = tables.dispatch.begin_invoke(doomed.ui_target, &posted_callback);
    doomed.reached.store(1, std::memory_order_release);
    // At a safe point (Safe points only, stxlib/managed_thread.hpp): a
    // spin outside one is abandoned, never reclaimed, and the reclaim is
    // what this test reads after.
    for (;;) static_cast<void>(stxlib::ManagedThread::stop_point());
}

void a_killed_domain_leaves_nothing_on_live_objects() {
    Tables tables;
    tables.objects.struct_size = sizeof(gf_objects_table);
    tables.events.struct_size = sizeof(gf_events_table);
    tables.dispatch.struct_size = sizeof(gf_dispatch_table);
    require_ok(gf_abi_get_table(GF_TABLE_OBJECTS, GF_ABI_MAJOR, GF_ABI_MINOR, &tables.objects, sizeof(tables.objects)),
               "objects table");
    require_ok(gf_abi_get_table(GF_TABLE_EVENTS, GF_ABI_MAJOR, GF_ABI_MINOR, &tables.events, sizeof(tables.events)),
               "events table");
    require_ok(gf_abi_get_table(GF_TABLE_DISPATCH, GF_ABI_MAJOR, GF_ABI_MINOR, &tables.dispatch,
                                sizeof(tables.dispatch)),
               "dispatch table");
    Doomed doomed;
    doomed.tables = &tables;
    require_ok(tables.objects.create(text_view("Button"), text_view("abandoned.ui"), &doomed.ui_target),
               "create the UI thread's object");
    stxlib::ManagedThread thread;
    require(thread.start(&registers_then_hangs, &doomed, stxlib::ManagedThreadBudget{}).succeeded(),
            "the registering run starts");
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (doomed.reached.load(std::memory_order_acquire) == 0) {
        require(std::chrono::steady_clock::now() < deadline, "the run registers");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    require(doomed.domain != 0U, "the run takes a domain");
    require(doomed.own_create == GF_STATUS_OK, "the run creates an object of its own");
    require(doomed.own_subscribe == GF_STATUS_OK, "the run subscribes to its own object");
    require(doomed.outside_subscribe == GF_STATUS_WRONG_THREAD,
            "a subscription on another domain's object is never admitted");
    require(doomed.post == GF_STATUS_OK, "the run posts a callback to the UI thread's object");
    thread.condemn();
    while (!thread.reclaimed()) {
        require(std::chrono::steady_clock::now() < deadline + std::chrono::seconds(5), "the run is reclaimed");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    registry().abandon_domain(ThreadDomain{doomed.domain});
    std::uint64_t invoked = 0U;
    require_ok(tables.dispatch.run_pending(&invoked), "run the UI thread's posted callbacks");
    require(invoked == 0U, "the UI thread runs nothing the killed domain posted");
    require(doomed.posted.invoked.load() == 0 && doomed.posted.released.load() == 0,
            "the killed domain's posted callback is neither run nor released");
    require(doomed.own_subscription.invoked.load() == 0 && doomed.own_subscription.released.load() == 0,
            "the killed domain's own subscription is neither run nor released");
    require(doomed.outside_subscription.invoked.load() == 0 && doomed.outside_subscription.released.load() == 0,
            "the refused subscription took nothing");
    gf_object_state state = GF_OBJECT_STATE_DISPOSED;
    require_ok(tables.objects.state(doomed.ui_target, &state), "read the UI thread's object");
    require(state == GF_OBJECT_STATE_ALIVE, "the UI thread's object lives on");
    require_ok(tables.objects.release(doomed.ui_target), "release the UI thread's object");
    require_ok(tables.dispatch.run_pending(&invoked), "run the UI thread's posted callbacks again");
    require(invoked == 0U && doomed.posted.invoked.load() == 0, "still nothing of the killed domain runs");
}

} // namespace

int main() {
    try {
        a_killed_domain_leaves_nothing_on_live_objects();
    } catch (const std::exception& failure) {
        std::cerr << "gui_forms_abi_abandoned_domain: " << failure.what() << '\n';
        return 1;
    }
    std::cout << "gui_forms_abi_abandoned_domain passed\n";
    return 0;
}
