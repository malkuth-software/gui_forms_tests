// Geometric growth (include/gui_forms/detail/storage_growth.hpp, STXC wave
// 2): reserve_one_more, reserve_more and reserve_at_least grow a vector's
// capacity by at least doubling, so a run of appends reallocates O(log n)
// times instead of on every append; each is a no-op when the capacity has
// room; reserve_more refuses a size that overflows; and reserve_one_more
// gives an unordered_map buckets for one more element.
#include "gui_forms/detail/storage_growth.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace {

void expect(const bool condition, const std::string_view message) {
    if (condition) return;
    std::cerr << "storage growth failure: " << message << '\n';
    std::exit(EXIT_FAILURE);
}

// Appends `count` elements one at a time, each after reserve_one_more, and
// returns how many times the capacity changed.
std::size_t growths_one_at_a_time(std::size_t count) {
    std::vector<std::uint32_t> values;
    std::size_t growths = 0U;
    for (std::size_t index = 0U; index < count; ++index) {
        const std::size_t before = values.capacity();
        gui_forms::detail::reserve_one_more(values);
        expect(values.capacity() > values.size(), "reserve_one_more leaves room for the append");
        if (values.capacity() != before) ++growths;
        values.push_back(static_cast<std::uint32_t>(index));
    }
    return growths;
}

// The same in batches of `batch` through reserve_more.
std::size_t growths_in_batches(std::size_t batches, std::size_t batch) {
    std::vector<std::uint32_t> values;
    std::size_t growths = 0U;
    for (std::size_t round = 0U; round < batches; ++round) {
        const std::size_t before = values.capacity();
        gui_forms::detail::reserve_more(values, batch);
        expect(values.capacity() >= values.size() + batch, "reserve_more leaves room for the batch");
        if (values.capacity() != before) ++growths;
        for (std::size_t index = 0U; index < batch; ++index) values.push_back(static_cast<std::uint32_t>(index));
    }
    return growths;
}

void test_growth_is_geometric() {
    // 100,000 appends: the exact form grows 100,000 times; doubling from 8
    // grows at most about log2(100,000 / 8) + 1 = 15 times.
    expect(growths_one_at_a_time(100000U) <= 16U, "one at a time grows O(log n) times");
    expect(growths_in_batches(10000U, 7U) <= 16U, "batches grow O(log n) times");
    std::vector<int> big;
    gui_forms::detail::reserve_more(big, 1000U);
    expect(big.capacity() >= 1000U, "a batch larger than double the capacity gets what it needs");
}

void test_room_is_a_no_op() {
    std::vector<int> values;
    values.reserve(32U);
    const std::size_t capacity = values.capacity();
    gui_forms::detail::reserve_one_more(values);
    gui_forms::detail::reserve_more(values, 32U);
    gui_forms::detail::reserve_at_least(values, 32U);
    expect(values.capacity() == capacity, "with room nothing reallocates");
}

void test_overflow_is_refused() {
    std::vector<int> values{1, 2, 3};
    bool refused = false;
    try {
        gui_forms::detail::reserve_more(values, std::numeric_limits<std::size_t>::max());
    } catch (const std::length_error&) {
        refused = true;
    }
    expect(refused, "a size past the address space is refused");
    expect(values.size() == 3U && values[2] == 3, "a refusal leaves the vector as it was");
}

void test_map_buckets() {
    std::unordered_map<int, int> map;
    for (int key = 0; key < 1000; ++key) {
        gui_forms::detail::reserve_one_more(map);
        const std::size_t buckets = map.bucket_count();
        map.emplace(key, key);
        expect(map.bucket_count() == buckets, "the insertion after reserve_one_more does not rehash");
    }
}

} // namespace

int main() {
    test_growth_is_geometric();
    test_room_is_a_no_op();
    test_overflow_is_refused();
    test_map_buckets();
    std::cout << "storage growth tests passed\n";
    return EXIT_SUCCESS;
}
