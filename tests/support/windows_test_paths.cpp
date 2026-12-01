// The host half of tests/support/test_paths.hpp on Windows: the directory of
// the running program's file (GetModuleFileNameW). Host code
// (tools/std_rules.toml's host_paths): Windows names the file in UTF-16
// (wchar_t), which std::filesystem::path takes as it is; nothing wide leaves
// this file. POSIX hosts build tests/support/test_paths.cpp in its place.

#include "support/test_paths.hpp"

#include <cstddef>
#include <filesystem>
#include <string>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace gui_forms::test_support {

std::filesystem::path test_executable_directory() {
    // GetModuleFileNameW truncates a path longer than its buffer and returns
    // the buffer's size then; the buffer doubles up to the longest Windows
    // path (32767 units).
    std::wstring buffer(512U, L'\0');
    for (;;) {
        const DWORD capacity = static_cast<DWORD>(buffer.size());
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), capacity);
        if (length == 0U) return std::filesystem::path{};
        if (length < capacity) {
            buffer.resize(static_cast<std::size_t>(length));
            break;
        }
        if (buffer.size() >= 32768U) return std::filesystem::path{};
        buffer.resize(buffer.size() * 2U);
    }
    const std::filesystem::path program(buffer);
    std::filesystem::path directory = absolute_test_path(program).parent_path();
    return directory;
}

} // namespace gui_forms::test_support
