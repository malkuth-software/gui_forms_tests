// The memory-model gaps (roadmap item 12; the 2026-12-10 sanitizer audit),
// one class each. With no argument the program checks what holds in every
// build and prints "memory gaps: ok":
//
//   - positions: every stx::Vector mutator that can move or reorder an
//     element retires the positions minted before it, and only those;
//   - poisoned slots: across every sequence of Bounded operations up to
//     four long, each live slot is addressable and, in an AddressSanitizer
//     build, each dead one is poisoned;
//   - explicit conversions: with checked borrows and
//     GUI_FORMS_EXPLICIT_BORROW_CONVERSIONS a checked view converts to the
//     plain one only explicitly;
//   - hardening: a sanitized libc++ tree compiles with the extensive mode.
//
// Each other mode makes one deliberate violation and must end the process
// (cmake/expect_fail_fast.cmake): the hardening modes index a plain std
// container, span and string_view past the end (libc++ traps; the line
// printed before the access is the expected report), and bounded_dead_slot
// reads through a pointer kept past take_last (AddressSanitizer reports
// use-after-poison). A mode prints "survived" only if the process went on,
// and "memory gaps: skipped, the mode needs ..." when its build lacks what
// it tests.

#include "gui_forms/borrow/borrowed_view/borrowed_view.hpp"
#include "src/core/collections/bounded.hpp"
#include "src/core/collections/slot_poison.hpp"
#include "src/core/collections/vector.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace {

#if defined(_LIBCPP_HARDENING_MODE) && defined(_LIBCPP_HARDENING_MODE_NONE)
constexpr bool hardened = _LIBCPP_HARDENING_MODE != _LIBCPP_HARDENING_MODE_NONE;
#else
constexpr bool hardened = false;
#endif

#if defined(__has_feature)
#if __has_feature(address_sanitizer) && defined(_LIBCPP_VERSION)
static_assert(hardened, "a sanitized libc++ tree compiles with libc++ hardening (GUI_FORMS_LIBCXX_HARDENING)");
#endif
#endif

#if GUI_FORMS_CHECKED_BORROWS && GUI_FORMS_EXPLICIT_BORROW_CONVERSIONS
static_assert(!std::is_convertible_v<gui_forms::BorrowedSpan<int>, std::span<const int>>,
              "a checked span converts to the plain one only explicitly");
static_assert(std::is_constructible_v<std::span<const int>, gui_forms::BorrowedSpan<int>>);
static_assert(!std::is_convertible_v<gui_forms::BorrowedText, std::string_view>,
              "checked text converts to the plain view only explicitly");
static_assert(std::is_constructible_v<std::string_view, gui_forms::BorrowedText>);
#endif

int failures = 0;

void expect(const bool condition, const char* const what) {
    if (!condition) {
        std::fprintf(stderr, "memory gaps: FAILED: %s\n", what);
        failures = failures + 1;
    }
}

int skipped(const char* const needs) {
    std::printf("memory gaps: skipped, the mode needs %s\n", needs);
    return 0;
}

// A vector of three, its first and last positions minted.
struct Minted final {
    stx::Vector<int> values{};
    std::optional<stx::Vector<int>::Position> first{};
    std::optional<stx::Vector<int>::Position> last{};
};

void fill(Minted& minted) {
    minted.values.reserve_or_throw(8U);
    minted.values.append_or_throw(1);
    minted.values.append_or_throw(2);
    minted.values.append_or_throw(3);
    minted.first = minted.values.first();
    minted.last = minted.values.last();
}

enum class Mutation { push, push_copy, append, grow, shrink, reserve_more, take_last, clear, release, reordered,
                      moved_from, moved_into, reserve_within, resize_same };

constexpr std::array<Mutation, 14> mutations = {Mutation::push, Mutation::push_copy, Mutation::append, Mutation::grow,
                                  Mutation::shrink, Mutation::reserve_more, Mutation::take_last, Mutation::clear,
                                  Mutation::release, Mutation::reordered, Mutation::moved_from, Mutation::moved_into,
                                  Mutation::reserve_within, Mutation::resize_same};

// Applies one mutation; returns whether it may move or reorder an element
// (and so must retire the positions).
bool mutate(Minted& minted, const Mutation mutation) {
    const std::array<int, 2> extra = {4, 5};
    switch (mutation) {
    case Mutation::push:
        expect(minted.values.push(4).succeeded(), "push");
        return true;
    case Mutation::push_copy:
        expect(minted.values.push_copy(4).succeeded(), "push_copy");
        return true;
    case Mutation::append:
        expect(minted.values.append(std::span<const int>(extra)).succeeded(), "append");
        return true;
    case Mutation::grow:
        minted.values.resize_or_throw(5U);
        return true;
    case Mutation::shrink:
        minted.values.resize_or_throw(1U);
        return true;
    case Mutation::reserve_more:
        minted.values.reserve_or_throw(64U);
        return true;
    case Mutation::take_last:
        static_cast<void>(minted.values.take_last());
        return true;
    case Mutation::clear:
        minted.values.clear();
        return true;
    case Mutation::release:
        minted.values.release();
        return true;
    case Mutation::reordered:
        minted.values.note_reordered();
        return true;
    case Mutation::moved_from: {
        stx::Vector<int> taken(std::move(minted.values));
        static_cast<void>(taken);
        return true;
    }
    case Mutation::moved_into: {
        stx::Vector<int> other{};
        other.append_or_throw(9);
        minted.values = std::move(other);
        return true;
    }
    case Mutation::reserve_within:
        minted.values.reserve_or_throw(4U);
        return false;
    case Mutation::resize_same:
        minted.values.resize_or_throw(3U);
        return false;
    }
    return true;
}

// Positions: minted by the container, retired by every structural change.
void positions() {
    for (const Mutation mutation : mutations) {
        Minted minted{};
        fill(minted);
        expect(minted.first.has_value() && minted.last.has_value(), "first and last mint positions");
        expect(minted.values.get(*minted.first) != nullptr && *minted.values.get(*minted.last) == 3,
               "a fresh position reads its element");
        const bool moves = mutate(minted, mutation);
        const bool first_live = minted.values.get(*minted.first) != nullptr;
        const bool last_live = minted.values.get(*minted.last) != nullptr;
        expect(first_live != moves && last_live != moves,
               moves ? "a structural change retires the positions minted before it"
                     : "a change that moves nothing keeps the positions");
    }
    // A walk from the end by minted positions alone.
    Minted minted{};
    fill(minted);
    int sum = 0;
    std::optional<stx::Vector<int>::Position> at = minted.values.last();
    while (at.has_value()) {
        sum = sum + *minted.values.get(*at);
        at = minted.values.prev(*at);
    }
    expect(sum == 6, "prev walks from last() to the first element");
}

enum class Step { append, take_last, clear, write_two };

constexpr std::array<Step, 4> steps = {Step::append, Step::take_last, Step::clear, Step::write_two};
constexpr std::size_t bounded_limit = 4U;

struct Doubled final {
    long long operator()(const long long& value) const noexcept { return value * 2; }
};

void apply(stx::Bounded<long long, bounded_limit>& bounded, const Step step) {
    switch (step) {
    case Step::append:
        static_cast<void>(bounded.try_append(7));
        return;
    case Step::take_last:
        if (!bounded.empty()) {
            static_cast<void>(bounded.take_last());
        }
        return;
    case Step::clear:
        bounded.clear();
        return;
    case Step::write_two: {
        const std::array<long long, 2> source = {1, 2};
        static_cast<void>(bounded.write(std::span<const long long>(source), Doubled{}));
        return;
    }
    }
}

// Every slot past the prefix is poisoned and every one inside it is not,
// after every sequence of up to four steps.
void check_slots(const stx::Bounded<long long, bounded_limit>& bounded, const long long* const storage) {
    for (std::size_t slot = 0U; slot < bounded_limit; ++slot) {
        const bool poisoned = stx::detail::slot_poisoned(storage + slot);
        if (slot < bounded.size()) {
            expect(!poisoned, "a live slot is addressable");
        } else if (stx::detail::slot_poisoning) {
            expect(poisoned, "a dead slot is poisoned");
        }
    }
}

// The inline storage's first slot, read through a view of one element
// before the walk (the storage never moves).
const long long* storage_of(stx::Bounded<long long, bounded_limit>& bounded) {
    expect(bounded.try_append(0), "room for the probe");
    const stx::Bounded<long long, bounded_limit>::Read view = bounded.view();
    const long long* const storage = view.unchecked_span().data();
    bounded.clear();
    return storage;
}

void walk(const std::size_t depth, std::vector<Step>& sequence) {
    stx::Bounded<long long, bounded_limit> bounded{};
    const long long* const storage = storage_of(bounded);
    for (const Step step : sequence) {
        apply(bounded, step);
    }
    check_slots(bounded, storage);
    if (depth == 0U) {
        return;
    }
    for (const Step step : steps) {
        sequence.push_back(step);
        walk(depth - 1U, sequence);
        sequence.pop_back();
    }
}

int hardened_vector_index(const int argc) {
    if (!hardened) {
        return skipped("libc++ hardening");
    }
    const std::vector<int> values(2U, 1);
    std::printf("memory gaps: indexing past the end\n");
    std::fflush(stdout);
    const volatile int read = values[static_cast<std::size_t>(argc) + 1U];
    static_cast<void>(read);
    std::printf("survived\n");
    return 0;
}

int hardened_span_index(const int argc) {
    if (!hardened) {
        return skipped("libc++ hardening");
    }
    const std::array<int, 2> values = {1, 2};
    const std::span<const int> view(values);
    std::printf("memory gaps: indexing past the end\n");
    std::fflush(stdout);
    const volatile int read = view[static_cast<std::size_t>(argc) + 1U];
    static_cast<void>(read);
    std::printf("survived\n");
    return 0;
}

int hardened_string_view_index(const int argc) {
    if (!hardened) {
        return skipped("libc++ hardening");
    }
    const std::string_view text = "ab";
    std::printf("memory gaps: indexing past the end\n");
    std::fflush(stdout);
    const volatile char read = text[static_cast<std::size_t>(argc) + 1U];
    static_cast<void>(read);
    std::printf("survived\n");
    return 0;
}

int bounded_dead_slot() {
    if (!stx::detail::slot_poisoning) {
        return skipped("AddressSanitizer");
    }
    stx::Bounded<long long, bounded_limit> bounded{};
    static_cast<void>(bounded.try_append(1));
    static_cast<void>(bounded.try_append(2));
    // A raw pointer past the checked view: the borrow sanitizer cannot see
    // it, the poisoning does.
    const stx::Bounded<long long, bounded_limit>::Read view = bounded.view();
    const long long* const kept = view.unchecked_span().data() + 1;
    static_cast<void>(bounded.take_last());
    const volatile long long read = *kept;
    static_cast<void>(read);
    std::printf("survived\n");
    return 0;
}

} // namespace

int main(const int argc, char** const argv) {
    if (argc > 1) {
        const std::string_view mode = argv[1];
        if (mode == "hardened_vector_index") {
            return hardened_vector_index(argc);
        }
        if (mode == "hardened_span_index") {
            return hardened_span_index(argc);
        }
        if (mode == "hardened_string_view_index") {
            return hardened_string_view_index(argc);
        }
        if (mode == "bounded_dead_slot") {
            return bounded_dead_slot();
        }
        std::fprintf(stderr, "memory gaps: unknown mode\n");
        return 2;
    }
    positions();
    std::vector<Step> sequence{};
    walk(4U, sequence);
    if (failures != 0) {
        return 1;
    }
    std::printf("memory gaps: ok\n");
    return 0;
}
