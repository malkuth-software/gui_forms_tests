// The guest embedder test (docs/user/guest-ui.md): a minimal embedder that
// loads two separately built guest modules into one process, attaches a guest
// from each under its own parent view, and checks the classes of defect a
// guest can bring into another program:
// - process citizenship: nothing process-wide changes (signal dispositions,
//   DPI awareness, COM apartment, NSApp, locale, environment), read before
//   the first load and after every phase;
// - several copies: each module's STXlib state is private, ManagedThread
//   refuses in each, and two guests live side by side;
// - repeatable attach and detach: 1,000 cycles per guest leave the parent
//   holding exactly the guest's child while attached and nothing while
//   detached;
// - paint first and the loop: the child becomes shown through the
//   embedder's own loop turns alone;
// - unload: the last guest releases what its module registered, the
//   modules unload, and three rounds of load, use and unload do not grow
//   the process's mappings or threads.
// Leaks are LeakSanitizer's (the sanitize cache runs this program).
//
// Usage: gui_forms_guest_embedder_tests <first module> <second module>
// Exit: 0 pass, 1 fail, 77 skipped (no window server or display).

#include "guest_embedder_platform.hpp"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>

namespace {

constexpr int attached_status = 0;
constexpr int cycles = 1000;
constexpr int rounds = 3;

struct Module final {
    std::string path;
    void* handle{};
    GuestTestOpen open{};
    GuestTestAttach attach{};
    GuestTestDetach detach{};
    GuestTestClose close{};
    GuestTestLive live{};
    GuestTestCitizen citizen{};
};

int failures = 0;

void fail(const std::string& what) {
    std::fprintf(stderr, "guest embedder: %s\n", what.c_str());
    failures = failures + 1;
}

template <typename Function>
bool bind(Module& module, Function& slot, const char* const name) {
    slot = reinterpret_cast<Function>(guest_embedder::symbol(module.handle, name));
    if (slot == nullptr) {
        fail(module.path + ": no " + name);
        return false;
    }
    return true;
}

bool load(Module& module) {
    module.handle = guest_embedder::load(module.path);
    if (module.handle == nullptr) {
        fail(module.path + ": did not load");
        return false;
    }
    const bool bound = bind(module, module.open, "guest_test_open") &&
                       bind(module, module.attach, "guest_test_attach") &&
                       bind(module, module.detach, "guest_test_detach") &&
                       bind(module, module.close, "guest_test_close") &&
                       bind(module, module.live, "guest_test_live") &&
                       bind(module, module.citizen, "guest_test_citizen");
    return bound;
}

void check_citizenship(const guest_embedder::Citizenship& before, const char* const phase) {
    const guest_embedder::Citizenship now = guest_embedder::citizenship();
    if (now.text != before.text) {
        fail(std::string("process state changed ") + phase + ":\n  before: " + before.text + "\n  now:    " + now.text);
    }
}

// Turns the embedder's loop until the parent's child is shown, for at most
// two seconds: the guest's paint-first show runs on those turns alone.
bool turn_until_shown() {
    const std::chrono::steady_clock::time_point deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(2000);
    while (std::chrono::steady_clock::now() < deadline) {
        guest_embedder::turn();
        if (guest_embedder::child_shown()) {
            return true;
        }
    }
    return false;
}

void turn_a_little() {
    for (int index = 0; index < 4; ++index) {
        guest_embedder::turn();
    }
}

// One round: load both, open a guest in each, cycle, close, unload.
void run_round(Module& first, Module& second, const guest_embedder::Citizenship& before, const int round) {
    if (!load(first) || !load(second)) {
        return;
    }
    if (first.citizen() != 1 || second.citizen() != 1) {
        fail("a module's STXlib state is not private, or ManagedThread did not refuse");
    }
    const GuestTestParent parent = guest_embedder::parent();
    int status = -1;
    void* const first_guest = first.open(&parent, guest_embedder::loop(), &status);
    if (first_guest == nullptr) {
        fail("the first module's guest did not attach (status " + std::to_string(status) + ")");
        return;
    }
    void* const second_guest = second.open(&parent, guest_embedder::loop(), &status);
    if (second_guest == nullptr) {
        fail("the second module's guest did not attach (status " + std::to_string(status) + ")");
        first.close(first_guest);
        return;
    }
    if (first.live() != 1U || second.live() != 1U) {
        fail("each module should count its own one guest");
    }
    if (round == 0 && !turn_until_shown()) {
        fail("no guest was shown through the embedder's loop within 2 s");
    }
    check_citizenship(before, "with two guests attached");
    for (int cycle = 0; cycle < cycles; ++cycle) {
        first.detach(first_guest);
        second.detach(second_guest);
        if (guest_embedder::child_count() != 0) {
            fail("cycle " + std::to_string(cycle) + ": the parent keeps a child after both detached");
            break;
        }
        if (first.attach(first_guest, &parent) != attached_status ||
            second.attach(second_guest, &parent) != attached_status) {
            fail("cycle " + std::to_string(cycle) + ": a reattach was refused");
            break;
        }
        if (guest_embedder::child_count() != 2) {
            fail("cycle " + std::to_string(cycle) + ": the parent should hold the two guests' children");
            break;
        }
        if (cycle % 100 == 0) {
            turn_a_little();
        }
    }
    turn_a_little();
    first.close(first_guest);
    second.close(second_guest);
    if (first.live() != 0U || second.live() != 0U) {
        fail("a module counts a guest after its last was closed");
    }
    if (guest_embedder::child_count() != 0) {
        fail("the parent keeps a child after both guests were destroyed");
    }
    const std::string first_left = guest_embedder::after_last_guest(first.handle);
    const std::string second_left = guest_embedder::after_last_guest(second.handle);
    if (!first_left.empty()) {
        fail("first module after its last guest: " + first_left);
    }
    if (!second_left.empty()) {
        fail("second module after its last guest: " + second_left);
    }
    turn_a_little();
    check_citizenship(before, "after the guests were destroyed");
    if (!guest_embedder::unload(first.handle, first.path) || !guest_embedder::unload(second.handle, second.path)) {
        fail("a module is still mapped after its unload");
    }
    first.handle = nullptr;
    second.handle = nullptr;
    check_citizenship(before, "after the modules were unloaded");
}

} // namespace

int main(const int argc, char** const argv) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: %s <first module> <second module>\n", argv[0]);
        return 2;
    }
    const guest_embedder::Citizenship before = guest_embedder::citizenship();
    if (!guest_embedder::start()) {
        std::fprintf(stderr, "guest embedder: no window server or display; skipped\n");
        return 77;
    }
    const guest_embedder::Citizenship started = guest_embedder::citizenship();
    if (started.text != before.text) {
        // The embedder's own start may change what it owns (it is the
        // program); the guest is compared against the started state.
        std::fprintf(stderr, "guest embedder: compared from the embedder's started state\n");
    }
    Module first{};
    first.path = argv[1];
    Module second{};
    second.path = argv[2];
    std::uint64_t mappings_after_first = 0U;
    std::uint64_t threads_after_first = 0U;
    for (int round = 0; round < rounds && failures == 0; ++round) {
        run_round(first, second, started, round);
        turn_a_little();
        if (round == 0) {
            mappings_after_first = guest_embedder::mapping_count();
            threads_after_first = guest_embedder::thread_count();
        } else {
            if (guest_embedder::mapping_count() > mappings_after_first) {
                fail("round " + std::to_string(round) + ": the process's mappings grew (" +
                     std::to_string(mappings_after_first) + " to " + std::to_string(guest_embedder::mapping_count()) +
                     ")");
            }
            if (guest_embedder::thread_count() > threads_after_first) {
                fail("round " + std::to_string(round) + ": the process's threads grew (" +
                     std::to_string(threads_after_first) + " to " + std::to_string(guest_embedder::thread_count()) +
                     ")");
            }
        }
    }
    guest_embedder::stop();
    if (failures != 0) {
        return 1;
    }
    std::printf("guest embedder: %d rounds of two modules, %d cycles each: passed\n", rounds, cycles);
    return 0;
}
