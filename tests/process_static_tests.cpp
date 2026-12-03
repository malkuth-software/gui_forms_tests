// ProcessStatic (include/gui_forms/detail/process_static.hpp, rollup 2): a
// static built once in its own storage and never destroyed, in place of the
// leaked `static T* const x = new T(...)`. It is trivially destructible, so
// leaving a static runs no code; it builds a type that can be neither copied
// nor moved, from a function's result, in place; it value-initializes by
// default; a function-local one builds on the first call only; its own
// end never runs T's destructor; it builds from a function pointer (the
// colormaps' tables); and it is noexcept exactly when the build is, so a
// noexcept accessor (the font tables, the directories) may hold one. It is
// the one helper for this: detail::Immortal (G-EXC-1) folded into it.
#include "gui_forms/detail/process_static.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace {

void expect(const bool condition, const std::string_view message) {
    if (condition) return;
    std::cerr << "process static failure: " << message << '\n';
    std::exit(EXIT_FAILURE);
}

int built_count = 0;
int destroyed_count = 0;

// Neither copyable nor movable, with a destructor that has work to do.
class Pinned final {
public:
    explicit Pinned(const int seed) : values_(3U, seed), name_("pinned") { ++built_count; }
    ~Pinned() { ++destroyed_count; }
    Pinned(const Pinned&) = delete;
    Pinned& operator=(const Pinned&) = delete;
    Pinned(Pinned&&) = delete;
    Pinned& operator=(Pinned&&) = delete;

    [[nodiscard]] int first() const noexcept { return values_.front(); }
    [[nodiscard]] const std::string& name() const& noexcept { return name_; }
    const std::string& name() const&& = delete;

private:
    std::vector<int> values_;
    std::string name_;
};

Pinned make_pinned(const int seed) {
    return Pinned(seed);
}

struct Plain final {
    int count{};
    std::vector<int> values;
};

struct Table final {
    int entries{};
};

Table make_table() noexcept {
    Table table{};
    table.entries = 12;
    return table;
}

using HeldTable = gui_forms::detail::ProcessStatic<const Table>;
static_assert(std::is_nothrow_constructible_v<HeldTable, Table (*)() noexcept>);
static_assert(std::is_nothrow_default_constructible_v<gui_forms::detail::ProcessStatic<Table>>);
static_assert(!std::is_nothrow_constructible_v<gui_forms::detail::ProcessStatic<const Pinned>, Pinned (&)(int), int>);
static_assert(std::is_trivially_destructible_v<HeldTable>);

using HeldPinned = gui_forms::detail::ProcessStatic<const Pinned>;
using HeldPlain = gui_forms::detail::ProcessStatic<Plain>;
static_assert(std::is_trivially_destructible_v<HeldPinned>);
static_assert(std::is_trivially_destructible_v<HeldPlain>);
static_assert(!std::is_copy_constructible_v<HeldPinned>);
static_assert(!std::is_move_constructible_v<HeldPinned>);

const Pinned& shared_pinned() {
    static const HeldPinned held{make_pinned, 7};
    return held.get();
}

void builds_in_place_once() {
    built_count = 0;
    const Pinned& first = shared_pinned();
    const Pinned& second = shared_pinned();
    expect(&first == &second, "every call returns the one object");
    expect(built_count == 1, "the function-local static is built on the first call only");
    expect(first.first() == 7 && first.name() == "pinned", "the build's arguments reach the function");
}

void value_initializes_by_default() {
    static HeldPlain held{};
    Plain& plain = held.get();
    expect(plain.count == 0 && plain.values.empty(), "the default build value-initializes");
    plain.values.push_back(4);
    expect(held.get().values.size() == 1U, "a non-const held object can be changed through get");
}

const Table& shared_table() noexcept {
    static const HeldTable held{&make_table};
    return held.get();
}

void builds_from_a_function_pointer() {
    expect(shared_table().entries == 12, "a function pointer's result is the held value");
    expect(&shared_table() == &shared_table(), "and it is built once");
}

void never_destroys_the_object() {
    built_count = 0;
    destroyed_count = 0;
    {
        const HeldPinned local{make_pinned, 2};
        expect(local.get().first() == 2, "a local one builds too");
    }
    expect(built_count == 1, "one build for one ProcessStatic");
    expect(destroyed_count == 0, "the ProcessStatic's end does not destroy the object");
}

} // namespace

int main() {
    builds_in_place_once();
    value_initializes_by_default();
    never_destroys_the_object();
    builds_from_a_function_pointer();
    std::cout << "process static tests passed\n";
    return EXIT_SUCCESS;
}
