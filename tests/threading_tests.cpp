#include "gui_forms/threading.hpp"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {
struct Context final {
    std::atomic<bool> entered{false};
    int completed{0}; // Read by owner only after join.
};

void require(const bool condition, const char* const message) {
    if (!condition) throw std::runtime_error(message);
}

void cancellable(const gui_forms::CancellationFlag& cancellation, void* const address) {
    Context& context = *static_cast<Context*>(address);
    context.entered.store(true, std::memory_order_release);
    while (!cancellation.requested()) std::this_thread::yield();
    context.completed = 42;
}

void finish(const gui_forms::CancellationFlag&, void* const address) {
    Context& context = *static_cast<Context*>(address);
    context.completed = 7;
}

void fail(const gui_forms::CancellationFlag&, void*) {
    throw std::runtime_error("entry failure");
}

struct SelfJoin final {
    std::atomic<gui_forms::Worker*> worker{nullptr};
};

void try_self_join(const gui_forms::CancellationFlag&, void* const address) {
    SelfJoin& context = *static_cast<SelfJoin*>(address);
    gui_forms::Worker* worker = context.worker.load(std::memory_order_acquire);
    while (worker == nullptr) {
        std::this_thread::yield();
        worker = context.worker.load(std::memory_order_acquire);
    }
    (*worker).join();
}

void increment(void* const address) noexcept {
    unsigned int& value = *static_cast<unsigned int*>(address);
    ++value;
}

void pool_batches() {
    gui_forms::AtomicThreadPool pool(4);
    require(pool.thread_count() == 4, "pool lost worker count");
    std::vector<unsigned int> values(10000, 0);
    std::vector<gui_forms::AtomicTask> tasks{};
    tasks.reserve(values.size());
    for (std::size_t index = 0; index < values.size(); ++index)
        tasks.push_back({increment, &values[index]});
    for (unsigned int round = 1; round <= 100; ++round) {
        pool.run(tasks);
        for (const unsigned int value : values)
            require(value == round, "atomic pool lost or duplicated a task");
    }
    pool.run({});
    pool.run(std::span<const gui_forms::AtomicTask>(tasks.data(), 3));
    require(values[0] == 101 && values[3] == 100, "small batch changed extent");
    tasks[1].entry = nullptr;
    bool rejected = false;
    try { pool.run(tasks); } catch (const std::invalid_argument&) { rejected = true; }
    require(rejected && values[0] == 101, "invalid batch partially executed");
}

struct Placed final {
    std::thread::id thread{};
    unsigned int runs{0};
};

void note_thread(void* const address) noexcept {
    Placed& placed = *static_cast<Placed*>(address);
    placed.thread = std::this_thread::get_id();
    ++placed.runs;
}

// run_on_workers: a batch of a few tasks, which run keeps on the caller,
// runs every task once and none on the calling thread.
void pool_runs_few_tasks_on_workers() {
    gui_forms::AtomicThreadPool pool(4);
    for (std::size_t count = 1; count <= 9; ++count) {
        std::vector<Placed> placed(count);
        std::vector<gui_forms::AtomicTask> tasks{};
        for (Placed& one : placed) tasks.push_back({note_thread, &one});
        pool.run_on_workers(tasks);
        for (const Placed& one : placed) {
            require(one.runs == 1, "run_on_workers lost or duplicated a task");
            require(one.thread != std::this_thread::get_id(), "run_on_workers ran a task on the caller");
        }
    }
    pool.run_on_workers({});
    std::vector<gui_forms::AtomicTask> invalid(2, gui_forms::AtomicTask{});
    bool rejected = false;
    try { pool.run_on_workers(invalid); } catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "run_on_workers accepted a null entry");
}

// The shared pool (AtomicThreadPool::run_shared): batches from several
// threads at once, each larger than a caller runs alone, and a task that
// calls in from inside a batch. Every task runs exactly once whether the
// pool or its caller ran it, and after shutdown_shared every batch still
// runs, on its caller; after reopen_shared the workers are back (the class:
// a shared pool's claim racing its callers).
constexpr std::size_t shared_tasks = 20000;
constexpr unsigned int shared_rounds = 20;

struct Nested final {
    std::vector<unsigned int> values;
    std::vector<gui_forms::AtomicTask> tasks;
};

void run_nested(void* const address) noexcept {
    Nested& nested = *static_cast<Nested*>(address);
    static_cast<void>(gui_forms::AtomicThreadPool::run_shared(nested.tasks));
}

struct SharedCaller final {
    std::vector<unsigned int> values;
    std::vector<gui_forms::AtomicTask> tasks;
    Nested nested;
    bool intact{true};
};

void prepare_caller(SharedCaller& caller) {
    caller.values.assign(shared_tasks, 0U);
    caller.tasks.reserve(shared_tasks + 1U);
    for (std::size_t index = 0; index < shared_tasks; ++index)
        caller.tasks.push_back({increment, &caller.values[index]});
    caller.nested.values.assign(100U, 0U);
    caller.nested.tasks.reserve(caller.nested.values.size());
    for (std::size_t index = 0; index < caller.nested.values.size(); ++index)
        caller.nested.tasks.push_back({increment, &caller.nested.values[index]});
    caller.tasks.push_back({run_nested, &caller.nested});
}

bool caller_intact(const SharedCaller& caller, const unsigned int rounds) {
    for (const unsigned int value : caller.values) {
        if (value != rounds) return false;
    }
    for (const unsigned int value : caller.nested.values) {
        if (value != rounds) return false;
    }
    return true;
}

void run_shared_rounds(SharedCaller* const caller) {
    for (unsigned int round = 1; round <= shared_rounds; ++round) {
        static_cast<void>(gui_forms::AtomicThreadPool::run_shared((*caller).tasks));
        (*caller).intact = (*caller).intact && caller_intact(*caller, round);
    }
}

// run_shared_in_turn racing run_shared callers: a batch in turn never runs
// on its caller while the pool has workers, however the claims fall; it
// waits for the holding batch and then takes the workers (the class: work
// moved off the workers by timing).
struct InTurnCaller final {
    SharedCaller work;
    bool always_pooled{true};
};

void run_in_turn_rounds(InTurnCaller* const caller) {
    for (unsigned int round = 1; round <= shared_rounds; ++round) {
        const bool pooled = gui_forms::AtomicThreadPool::run_shared_in_turn((*caller).work.tasks);
        (*caller).always_pooled = (*caller).always_pooled && pooled;
        (*caller).work.intact = (*caller).work.intact && caller_intact((*caller).work, round);
    }
}

void in_turn_batches_wait_for_the_workers(const bool pool_has_workers) {
    std::vector<SharedCaller> racers(2);
    for (SharedCaller& racer : racers) prepare_caller(racer);
    std::vector<InTurnCaller> in_turn(2);
    for (InTurnCaller& caller : in_turn) prepare_caller(caller.work);
    std::vector<std::thread> threads{};
    threads.reserve(racers.size() + in_turn.size());
    for (SharedCaller& racer : racers) threads.emplace_back(run_shared_rounds, &racer);
    for (InTurnCaller& caller : in_turn) threads.emplace_back(run_in_turn_rounds, &caller);
    for (std::thread& thread : threads) thread.join();
    for (const SharedCaller& racer : racers) require(racer.intact, "a racing batch lost or repeated a task");
    for (const InTurnCaller& caller : in_turn) {
        require(caller.work.intact, "a batch in turn lost or repeated a task");
        require(!pool_has_workers || caller.always_pooled, "a batch in turn ran on its caller while the pool had workers");
    }
}

// begin_shared: the batch is published and the caller goes on (the class:
// a start that blocks its caller to coordinate work the pool runs). A held
// task does not hold the caller; the owner's next shared call finishes its
// open batch first, so it never waits on its own; every task runs once; a
// batch begun from a shared task, or after shutdown, is not begun.
struct HeldTask final {
    std::atomic<bool> entered{false};
    std::atomic<bool> released{false};
    unsigned int runs{0}; // Read by the owner only after finish.
};

void run_held(void* const address) noexcept {
    HeldTask& held = *static_cast<HeldTask*>(address);
    held.entered.store(true, std::memory_order_release);
    const std::chrono::steady_clock::time_point deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!held.released.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < deadline)
        std::this_thread::yield();
    ++held.runs;
}

struct NestedBegin final {
    bool begun{true};
    std::vector<unsigned int> values;
    std::vector<gui_forms::AtomicTask> tasks;
};

void begin_nested(void* const address) noexcept {
    NestedBegin& nested = *static_cast<NestedBegin*>(address);
    const gui_forms::SharedBatch batch = gui_forms::AtomicThreadPool::begin_shared(nested.tasks);
    nested.begun = batch.begun();
}

// Shared calls made from another thread while a begun batch holds the pool.
struct BesideCalls final {
    const std::vector<gui_forms::AtomicTask>* tasks{};
    bool pooled{true};
    bool in_turn_pooled{true};
};

void call_beside(BesideCalls* const calls) {
    (*calls).pooled = gui_forms::AtomicThreadPool::run_shared(*(*calls).tasks);
    (*calls).in_turn_pooled = gui_forms::AtomicThreadPool::run_shared_in_turn(*(*calls).tasks);
}

void begun_batches_return_at_once() {
    HeldTask held{};
    const std::vector<gui_forms::AtomicTask> one{{run_held, &held}};
    gui_forms::SharedBatch batch = gui_forms::AtomicThreadPool::begin_shared(one);
    require(batch.begun() && batch.open(), "begin_shared did not publish to an idle pool");
    const std::chrono::steady_clock::time_point deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!held.entered.load(std::memory_order_acquire)) {
        require(std::chrono::steady_clock::now() < deadline, "a begun task did not start");
        std::this_thread::yield();
    }
    // The caller is here while its task is still held: begin did not wait.
    require(!held.released.load(std::memory_order_acquire), "begin_shared waited for its task");
    // No thread waits on the open batch's owner: another thread's shared calls, in turn or
    // not, run on that thread while the batch holds the pool.
    std::vector<unsigned int> beside_values(8U, 0U);
    std::vector<gui_forms::AtomicTask> beside{};
    for (unsigned int& value : beside_values) beside.push_back({increment, &value});
    BesideCalls calls{.tasks = &beside};
    std::thread other(&call_beside, &calls);
    other.join();
    require(!held.released.load(std::memory_order_acquire) && !calls.pooled && !calls.in_turn_pooled,
            "a shared call on another thread waited for an open begun batch");
    for (const unsigned int value : beside_values) require(value == 2U, "a call beside an open batch lost a task");
    held.released.store(true, std::memory_order_release);
    batch.finish();
    require(!batch.open() && held.runs == 1U, "a begun task did not run exactly once");

    // The owner's next shared call ends its open batch first.
    std::vector<unsigned int> values(1000U, 0U);
    std::vector<gui_forms::AtomicTask> tasks{};
    tasks.reserve(values.size());
    for (unsigned int& value : values) tasks.push_back({increment, &value});
    gui_forms::SharedBatch open = gui_forms::AtomicThreadPool::begin_shared(tasks);
    std::vector<unsigned int> probe_values(1U, 0U);
    const std::vector<gui_forms::AtomicTask> probe{{increment, probe_values.data()}};
    static_cast<void>(gui_forms::AtomicThreadPool::run_shared(probe));
    require(!open.open(), "the owner's run_shared did not finish its open batch");
    for (const unsigned int value : values) require(value == 1U, "an open batch lost or repeated a task");

    // From a shared task: not begun, and nothing of it runs.
    NestedBegin nested{};
    nested.values.assign(10U, 0U);
    for (unsigned int& value : nested.values) nested.tasks.push_back({increment, &value});
    const std::vector<gui_forms::AtomicTask> outer{{begin_nested, &nested}};
    static_cast<void>(gui_forms::AtomicThreadPool::run_shared(outer));
    require(!nested.begun, "begin_shared from a shared task was begun");
    for (const unsigned int value : nested.values) require(value == 0U, "a batch not begun ran a task");
}

// A module used again after its last user (a guest module's next first
// guest): the pool shuts down and opens while batches run, over several
// rounds, and every open pool has its workers.
void reopened_pool_has_its_workers(const bool pool_has_workers) {
    constexpr unsigned int reopens = 8U;
    std::vector<unsigned int> values(1U, 0U);
    const std::vector<gui_forms::AtomicTask> probe{{increment, values.data()}};
    for (unsigned int round = 0; round < reopens; ++round) {
        gui_forms::AtomicThreadPool::reopen_shared();
        const bool pooled = gui_forms::AtomicThreadPool::run_shared(probe);
        require(pooled == pool_has_workers, "a reopened pool did not run a lone batch on its workers");
        // Open already: nothing changes.
        gui_forms::AtomicThreadPool::reopen_shared();
        std::vector<SharedCaller> callers(2);
        for (SharedCaller& caller : callers) prepare_caller(caller);
        std::vector<std::thread> threads{};
        threads.reserve(callers.size());
        for (SharedCaller& caller : callers) threads.emplace_back(run_shared_rounds, &caller);
        for (unsigned int turn = 0; turn < 20U; ++turn) {
            gui_forms::AtomicThreadPool::shutdown_shared();
            gui_forms::AtomicThreadPool::reopen_shared();
        }
        for (std::thread& thread : threads) thread.join();
        for (const SharedCaller& caller : callers)
            require(caller.intact, "a pool reopened under racing callers lost or repeated a task");
        // An open batch keeps its workers through both, and gives them back.
        gui_forms::SharedBatch open = gui_forms::AtomicThreadPool::begin_shared(probe);
        require(open.begun() == pool_has_workers, "a batch was not begun on a reopened pool");
        gui_forms::AtomicThreadPool::shutdown_shared();
        gui_forms::AtomicThreadPool::reopen_shared();
        open.finish();
        const bool after = gui_forms::AtomicThreadPool::run_shared(probe);
        require(after == pool_has_workers, "a batch open across a reopen kept the pool");
        const unsigned int probes = pool_has_workers ? 3U : 2U;
        require(values[0] == probes * (round + 1U), "a probe batch did not run exactly once");
        gui_forms::AtomicThreadPool::shutdown_shared();
        require(!gui_forms::AtomicThreadPool::run_shared(probe), "a batch after a later shutdown had workers");
        values[0] = values[0] - 1U;
    }
}

void shared_pool_runs_every_task_once() {
    std::vector<SharedCaller> callers(4);
    for (SharedCaller& caller : callers) prepare_caller(caller);
    std::vector<std::thread> threads{};
    threads.reserve(callers.size());
    for (SharedCaller& caller : callers) threads.emplace_back(run_shared_rounds, &caller);
    for (std::thread& thread : threads) thread.join();
    for (const SharedCaller& caller : callers)
        require(caller.intact, "the shared pool lost or repeated a task under racing callers");
    // Whether the process has workers at all (one processor: none): a lone
    // batch then claims the idle pool.
    std::vector<unsigned int> probe_values(1U, 0U);
    const std::vector<gui_forms::AtomicTask> probe{{increment, probe_values.data()}};
    const bool pool_has_workers = gui_forms::AtomicThreadPool::run_shared(probe);
    in_turn_batches_wait_for_the_workers(pool_has_workers);
    if (pool_has_workers) begun_batches_return_at_once();
    gui_forms::AtomicThreadPool::shutdown_shared();
    {
        const gui_forms::SharedBatch after = gui_forms::AtomicThreadPool::begin_shared(callers[0].tasks);
        require(!after.begun(), "a batch begun after shutdown_shared was published");
    }
    const bool pooled = gui_forms::AtomicThreadPool::run_shared(callers[0].tasks);
    require(!pooled && caller_intact(callers[0], shared_rounds + 1U),
            "a batch after shutdown_shared did not run on its caller");
    // In turn, after shutdown: no workers, so the caller runs it.
    const bool in_turn = gui_forms::AtomicThreadPool::run_shared_in_turn(callers[0].tasks);
    require(!in_turn && caller_intact(callers[0], shared_rounds + 2U),
            "a batch in turn after shutdown_shared did not run on its caller");
    gui_forms::AtomicThreadPool::shutdown_shared();
    reopened_pool_has_its_workers(pool_has_workers);
}

void wait_entered(const Context& context) {
    const std::chrono::steady_clock::time_point deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!context.entered.load(std::memory_order_acquire)) {
        require(std::chrono::steady_clock::now() < deadline, "worker did not enter");
        std::this_thread::yield();
    }
}
} // namespace

int main() {
    try {
        pool_batches();
        pool_runs_few_tasks_on_workers();
        shared_pool_runs_every_task_once();
        gui_forms::CancellationFlag flag{};
        require(!flag.requested(), "fresh flag cancelled");
        flag.request();
        flag.request();
        require(flag.requested(), "request was lost");
        Context context{};
        {
            gui_forms::Worker worker(cancellable, &context);
            wait_entered(context);
            worker.request_cancel();
            worker.join();
            worker.join();
            require(context.completed == 42, "join did not publish result");
        }
        context.completed = 0;
        context.entered.store(false, std::memory_order_relaxed);
        {
            gui_forms::Worker worker(cancellable, &context);
            wait_entered(context);
        }
        require(context.completed == 42, "destructor did not cancel and join");
        {
            gui_forms::Worker worker(finish, &context);
            worker.join();
            require(context.completed == 7, "normal completion failed");
        }
        bool caught = false;
        {
            gui_forms::Worker worker(fail, nullptr);
            try { worker.join(); } catch (const std::runtime_error&) { caught = true; }
            worker.join();
        }
        require(caught, "entry exception lost");
        { gui_forms::Worker worker(fail, nullptr); } // Safe cleanup without join.
        caught = false;
        try { gui_forms::Worker worker(nullptr, nullptr); }
        catch (const std::invalid_argument&) { caught = true; }
        require(caught, "null entry accepted");
        SelfJoin self{};
        gui_forms::Worker worker(try_self_join, &self);
        self.worker.store(&worker, std::memory_order_release);
        caught = false;
        try { worker.join(); } catch (const std::logic_error&) { caught = true; }
        require(caught, "self join was not rejected");
        std::cout << "Cancellation, completion, cleanup and failure propagation passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
