// The host half of tests/support/test_paths.hpp: the directory of the
// running program's file, read from the host, in a source of its own so that
// the test sources never take the host's headers (windows.h's macros) from
// the header.

#include "support/test_paths.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace gui_forms::test_support {

std::filesystem::path test_executable_directory() {
    std::filesystem::path program{};
#if defined(_WIN32)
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
    program = std::filesystem::path(buffer);
#elif defined(__APPLE__)
    char probe[1] = {'\0'};
    std::uint32_t size = 1U;
    // Too small: the call fails and sets size to the bytes needed.
    static_cast<void>(_NSGetExecutablePath(probe, &size));
    std::string buffer(static_cast<std::size_t>(size) + 1U, '\0');
    std::uint32_t capacity = size + 1U;
    if (_NSGetExecutablePath(buffer.data(), &capacity) == 0) program = std::filesystem::path(buffer.c_str());
#elif defined(__linux__)
    std::error_code error{};
    program = std::filesystem::read_symlink("/proc/self/exe", error);
    if (error) program.clear();
#endif
    if (program.empty()) return std::filesystem::path{};
    std::filesystem::path directory = absolute_test_path(program).parent_path();
    return directory;
}

} // namespace gui_forms::test_support
