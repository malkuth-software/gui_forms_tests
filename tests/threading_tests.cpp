#include "gui_forms/threading.hpp"

#include <atomic>
#include <chrono>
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
