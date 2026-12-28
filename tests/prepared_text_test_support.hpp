#pragma once

#include "gui_forms/prepared_text.hpp"

#include <stxlib/optional.hpp>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace prepared_test {
using namespace gui_forms;

inline void require(const bool condition, const char* const message) {
    if (!condition) throw std::runtime_error(message);
}

class Wake final : public PreparedTextWakeTarget {
public:
    std::atomic<unsigned> count{0};
    void post_prepared_text_wake() noexcept override { count.fetch_add(1, std::memory_order_release); }
};

inline std::vector<std::byte> read_font(const std::filesystem::path& directory) {
    const std::filesystem::path path = directory / "Carlito-Regular.ttf";
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    require(static_cast<bool>(input), "font opens");
    const std::streamsize length = input.tellg();
    require(length > 0 && length <= 4 * 1024 * 1024, "font size");
    std::vector<std::byte> bytes(static_cast<std::size_t>(length));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(bytes.data()), length);
    require(static_cast<bool>(input), "font read");
    return bytes;
}

} // namespace prepared_test
