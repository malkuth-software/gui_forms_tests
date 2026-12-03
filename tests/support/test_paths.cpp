// The host half of tests/support/test_paths.hpp on POSIX hosts: the
// directory of the running program's file, read from the host, in a source
// of its own so that the test sources never take the host's headers from the
// header. Windows builds tests/support/windows_test_paths.cpp in its place.

#include "support/test_paths.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace gui_forms::test_support {

std::filesystem::path test_executable_directory() {
    std::filesystem::path program{};
#if defined(__APPLE__)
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
