// The guest embedder test (docs/user/guest-ui.md): a minimal embedder that
// loads two separately built guest modules into one process, attaches a guest
// from each under its own parent view, and checks the classes of defect a
// guest can bring into another program:
// - process citizenship: nothing process-wide changes (signal dispositions,
//   DPI awareness, COM apartment, NSApp, locale, environment), read before
//   the first load and after every phase;
// - several copies: each module's STXlib state is private, ManagedThread
//   refuses in each, no Objective-C class of one is another image's
//   (macOS), and two guests live side by side;
// - repeatable attach and detach: 1,000 cycles per guest leave the parent
//   holding exactly the guest's child while attached and nothing while
//   detached;
// - paint first and the loop: the child becomes shown through the
//   embedder's own loop turns alone;
// - a parent lost before detach: a spare parent destroyed while a guest is
//   attached to it, repeatedly and for both modules, leaves the guest
//   detached by itself with the loss reported once (never found later as
//   surface_lost), and attachable again under the main parent;
// - a guest destroyed inside its own dispatch: a module's only guest frees
//   itself in parent_lost, inside the native dispatch that reported the
//   loss (Windows: the parent's WM_DESTROY under comctl32's subclassing;
//   X11: the loop's turn; macOS: the main queue's check); it is let go when
//   that dispatch has returned, and its module's releases with it. Control:
//   a guest closed from outside any dispatch goes at once;
// - a module's life after its last guest, kept loaded: a guest opened again
//   after the last one closed, its form built before that close and after,
//   and two modules' guests closed and opened in turn, each time shown
//   (so painted) through the embedder's loop; the module's memory, native
//   objects and threads stay what the first turn left;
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
#include <vector>

namespace {

constexpr int attached_status = 0;
constexpr int cycles = 1000;
constexpr int rounds = 3;
constexpr int losses_per_round = 20;
constexpr int reopens = 6;

struct Module final {
    std::string path;
    void* handle{};
    GuestTestOpen open{};
    GuestTestAttach attach{};
    GuestTestDetach detach{};
    GuestTestClose close{};
    GuestTestLive live{};
    GuestTestCitizen citizen{};
    GuestTestLosses losses{};
    GuestTestAttached attached{};
    GuestTestBuild build{};
    GuestTestOpenForm open_form{};
    GuestTestHeld held{};
    GuestTestHeldName held_name{};
    GuestTestOpenClosing open_closing{};
    GuestTestClosedLive closed_live{};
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
                       bind(module, module.citizen, "guest_test_citizen") &&
                       bind(module, module.losses, "guest_test_losses") &&
                       bind(module, module.attached, "guest_test_attached") &&
                       bind(module, module.build, "guest_test_build") &&
                       bind(module, module.open_form, "guest_test_open_form") &&
                       bind(module, module.held, "guest_test_held") &&
                       bind(module, module.held_name, "guest_test_held_name") &&
                       bind(module, module.open_closing, "guest_test_open_closing") &&
                       bind(module, module.closed_live, "guest_test_closed_live");
    return bound;
}

void check_citizenship(const guest_embedder::Citizenship& before, const char* const phase) {
    const guest_embedder::Citizenship now = guest_embedder::citizenship();
    if (now.text != before.text) {
        fail(std::string("process state changed ") + phase + ":\n  before: " + before.text + "\n  now:    " + now.text);
    }
}

// As check_citizenship, with what the modules held while they were loaded.
void check_unloaded(const guest_embedder::Citizenship& before) {
    check_citizenship(before, "after the modules were unloaded");
    const guest_embedder::Citizenship now = guest_embedder::citizenship();
    if (now.unloaded != before.unloaded) {
        fail("the unloaded modules left something of theirs:\n  before: " + before.unloaded +
             "\n  now:    " + now.unloaded);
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

// Turns the embedder's loop until `guest` reports `expected` losses, for at
// most two seconds: the report comes from the platform's teardown or the
// guest's next turn, never from the embedder's next call.
bool turn_until_lost(const Module& module, void* const guest, const std::uint32_t expected) {
    const std::chrono::steady_clock::time_point deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(2000);
    while (std::chrono::steady_clock::now() < deadline) {
        if (module.losses(guest) >= expected) {
            return true;
        }
        guest_embedder::turn();
    }
    return module.losses(guest) >= expected;
}

// One module's guest, moved to a spare parent which is then destroyed, each
// time: the guest detaches itself, reports the loss once, and attaches again
// under the main parent.
void lose_parents(const Module& module, void* const guest, const GuestTestParent& parent, const char* const name) {
    const std::uint32_t before = module.losses(guest);
    for (int loss = 0; loss < losses_per_round; ++loss) {
        module.detach(guest);
        const GuestTestParent spare = guest_embedder::make_spare_parent();
        if (module.attach(guest, &spare) != attached_status) {
            fail(std::string(name) + ": the guest did not attach to a spare parent");
            guest_embedder::destroy_spare_parent();
            return;
        }
        turn_a_little();
        guest_embedder::destroy_spare_parent();
        const std::uint32_t expected = before + static_cast<std::uint32_t>(loss) + 1U;
        if (!turn_until_lost(module, guest, expected)) {
            fail(std::string(name) + ": loss " + std::to_string(loss) + " was not reported within 2 s");
            return;
        }
        if (module.losses(guest) != expected) {
            fail(std::string(name) + ": loss " + std::to_string(loss) + " was reported more than once");
            return;
        }
        if (module.attached(guest) != 0) {
            fail(std::string(name) + ": the guest still says attached after its parent went");
            return;
        }
        const int status = module.attach(guest, &parent);
        if (status != attached_status) {
            fail(std::string(name) + ": after loss " + std::to_string(loss) + " the guest did not attach again (status " +
                 std::to_string(status) + ")");
            return;
        }
    }
}

// Opens `form` in `module` and turns the loop until it is shown; null when
// it was refused.
void* reopen(const Module& module, void* const form, const GuestTestParent& parent, const std::string& when) {
    int status = -1;
    void* const guest = module.open_form(form, &parent, guest_embedder::loop(), &status);
    if (guest == nullptr) {
        fail(module.path + ": no guest attached " + when + " (status " + std::to_string(status) + ")");
    }
    return guest;
}

void show(const Module& module, const std::string& when) {
    if (!turn_until_shown()) {
        fail(module.path + ": no guest was shown " + when + " within 2 s");
    }
}

// What a closed module leaves in the process.
struct Left final {
    std::vector<std::uint64_t> first_held{};
    std::vector<std::uint64_t> second_held{};
    std::uint64_t native{};
    std::uint64_t threads{};
};

std::vector<std::uint64_t> held_by(const Module& module) {
    std::vector<std::uint64_t> held{};
    for (std::uint32_t subsystem = 0U; module.held_name(subsystem) != nullptr; ++subsystem) {
        held.push_back(module.held(subsystem));
    }
    return held;
}

Left left_by(const Module& first, const Module& second) {
    return Left{held_by(first), held_by(second), guest_embedder::native_count(), guest_embedder::thread_count()};
}

void check_no_growth(const std::string& what, const std::uint64_t was, const std::uint64_t now, const int turn) {
    if (now > was) {
        fail("reopen " + std::to_string(turn) + ": " + what + " grew from " + std::to_string(was) + " to " +
             std::to_string(now));
    }
}

void check_held(const Module& module, const std::vector<std::uint64_t>& was, const std::vector<std::uint64_t>& now,
                const int turn) {
    for (std::size_t subsystem = 0U; subsystem < was.size(); ++subsystem) {
        check_no_growth(module.path + "'s held bytes, " + module.held_name(static_cast<std::uint32_t>(subsystem)),
                        was[subsystem], now[subsystem], turn);
    }
}

// One turn of a module used on after its last guest: every close but the
// interleaved ones is a last guest's.
void reopen_turn(const Module& first, const Module& second, const GuestTestParent& parent) {
    for (const Module* const each : {&first, &second}) {
        const Module& module = *each;
        void* guest = reopen(module, module.build(), parent, "after the last one closed");
        if (guest == nullptr) return;
        show(module, "after the last one closed");
        // Built while the last guest is open, shown after it is gone.
        void* const form = module.build();
        module.close(guest);
        if (module.live() != 0U) fail(module.path + ": counts a guest after its last closed");
        guest = reopen(module, form, parent, "from a form older than the last close");
        if (guest == nullptr) return;
        show(module, "from a form older than the last close");
        module.close(guest);
    }
    // One module's last guest closes, and another opens, beside the other's.
    void* first_guest = reopen(first, first.build(), parent, "interleaved");
    if (first_guest == nullptr) return;
    void* const second_guest = reopen(second, second.build(), parent, "interleaved");
    if (second_guest == nullptr) {
        first.close(first_guest);
        return;
    }
    turn_a_little();
    first.close(first_guest);
    show(second, "beside the first module's closed one");
    first_guest = reopen(first, first.build(), parent, "beside the second module's");
    second.close(second_guest);
    if (first_guest == nullptr) return;
    show(first, "beside the second module's closed one");
    first.close(first_guest);
}

// Each module's only guest, on a spare parent that is then destroyed: its
// parent_lost destroys it inside the native dispatch. While that dispatch
// runs the module still counts it (the guest is detached, and freed when the
// dispatch returns); after it, nothing of the module's guests is left.
void close_in_dispatch(const Module& module, const char* const name) {
    // The control: a guest closed from no dispatch goes at once.
    const GuestTestParent parent = guest_embedder::parent();
    int status = -1;
    void* const plain = module.open(&parent, guest_embedder::loop(), &status);
    if (plain == nullptr) {
        fail(std::string(name) + ": no guest attached for the control (status " + std::to_string(status) + ")");
        return;
    }
    turn_a_little();
    module.close(plain);
    if (module.live() != 0U) {
        fail(std::string(name) + ": a guest closed from no dispatch is still counted");
    }
    static_cast<void>(module.closed_live());
    const GuestTestParent spare = guest_embedder::make_spare_parent();
    void* const guest = module.open_closing(&spare, guest_embedder::loop(), &status);
    if (guest == nullptr) {
        fail(std::string(name) + ": the self-closing guest did not attach (status " + std::to_string(status) + ")");
        guest_embedder::destroy_spare_parent();
        return;
    }
    turn_a_little();
    guest_embedder::destroy_spare_parent();
    const std::chrono::steady_clock::time_point deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(2000);
    std::uint32_t live_inside = UINT32_MAX;
    while (live_inside == UINT32_MAX && std::chrono::steady_clock::now() < deadline) {
        guest_embedder::turn();
        live_inside = module.closed_live();
    }
    if (live_inside == UINT32_MAX) {
        fail(std::string(name) + ": the self-closing guest heard no loss within 2 s");
        return;
    }
    if (live_inside != 1U) {
        fail(std::string(name) + ": a guest destroyed inside its dispatch was freed under it (live " +
             std::to_string(live_inside) + ")");
    }
    turn_a_little();
    if (module.live() != 0U) {
        fail(std::string(name) + ": a guest destroyed inside its dispatch is still counted after it");
    }
    const std::string left = guest_embedder::after_last_guest(module.handle);
    if (!left.empty()) {
        fail(std::string(name) + " after its last guest went in a dispatch: " + left);
    }
}

void run_closes_in_dispatch(Module& first, Module& second, const guest_embedder::Citizenship& before) {
    if (!load(first) || !load(second)) {
        return;
    }
    close_in_dispatch(first, "first module");
    close_in_dispatch(second, "second module");
    if (guest_embedder::child_count() != 0) fail("the parent keeps a child after the guests closed in dispatch");
    check_citizenship(before, "after the guests closed in dispatch");
    if (!guest_embedder::unload(first.handle, first.path) || !guest_embedder::unload(second.handle, second.path)) {
        fail("a module is still mapped after its guest closed in dispatch and its unload");
    }
    first.handle = nullptr;
    second.handle = nullptr;
}

void run_reopens(Module& first, Module& second, const guest_embedder::Citizenship& before) {
    if (!load(first) || !load(second)) {
        return;
    }
    const GuestTestParent parent = guest_embedder::parent();
    Left warm{};
    for (int turn = 0; turn < reopens && failures == 0; ++turn) {
        reopen_turn(first, second, parent);
        turn_a_little();
        if (guest_embedder::child_count() != 0) fail("the parent keeps a child after the reopened guests closed");
        const Left now = left_by(first, second);
        if (turn == 0) {
            warm = now;
            continue;
        }
        check_held(first, warm.first_held, now.first_held, turn);
        check_held(second, warm.second_held, now.second_held, turn);
        check_no_growth("the process's native objects", warm.native, now.native, turn);
        check_no_growth("the process's threads", warm.threads, now.threads, turn);
    }
    std::printf("guest embedder: %d reopens leave %llu native objects, %llu threads\n", reopens,
                static_cast<unsigned long long>(guest_embedder::native_count()),
                static_cast<unsigned long long>(guest_embedder::thread_count()));
    check_citizenship(before, "after the reopened guests");
    if (!guest_embedder::unload(first.handle, first.path) || !guest_embedder::unload(second.handle, second.path)) {
        fail("a module is still mapped after its reopened guests and its unload");
    }
    check_unloaded(before);
    first.handle = nullptr;
    second.handle = nullptr;
}

// One round: load both, open a guest in each, cycle, close, unload.
void run_round(Module& first, Module& second, const guest_embedder::Citizenship& before, const int round) {
    if (!load(first) || !load(second)) {
        return;
    }
    if (first.citizen() != 1 || second.citizen() != 1) {
        fail("a module's STXlib state is not private, or ManagedThread did not refuse");
    }
    for (const Module* const module : {&first, &second}) {
        const std::string foreign = guest_embedder::foreign_class((*module).handle);
        if (!foreign.empty()) {
            fail((*module).path + ": " + foreign);
        }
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
    lose_parents(first, first_guest, parent, "first module");
    lose_parents(second, second_guest, parent, "second module");
    if (guest_embedder::child_count() != 2) {
        fail("after the lost parents, the main parent should hold the two guests' children again");
    }
    check_citizenship(before, "after the lost parents");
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
    check_unloaded(before);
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
    if (failures == 0) {
        run_closes_in_dispatch(first, second, started);
    }
    if (failures == 0) {
        run_reopens(first, second, started);
    }
    guest_embedder::stop();
    if (failures != 0) {
        return 1;
    }
    std::printf("guest embedder: %d rounds of two modules, %d cycles each: passed\n", rounds, cycles);
    return 0;
}
