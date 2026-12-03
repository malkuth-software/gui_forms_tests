#pragma once

// Where a test program finds its fixtures, assets and the programs it starts
// (cmake/TestPaths.cmake defines each such name as a call of test_path). One
// rule for every path the build used to compile in, so that the same program
// runs in its build tree, in a test bundle copied to another machine
// (tools/make_test_bundle.py) and under an environment override.
//
// A test path is a root, a path relative to it (forward slashes; empty for
// the root itself) and the path the build had. The first of these that
// applies gives the answer:
//   1. the root's environment variable, when set and not empty:
//      GUI_FORMS_TESTS_ROOT (tests_source), GUI_FORMS_SOURCE_DIR
//      (gui_forms_source), GUI_FORMS_TEST_BUILD_DIR (build);
//   2. a test bundle: the directory GUI_FORMS_TEST_ROOT names, else the
//      parent of this program's directory when it holds the bundle's
//      manifest (gui_forms_test_bundle.json); the roots are its source/,
//      gui_forms/ and bin/ directories;
//   3. for the build root, this program's directory, when the path exists
//      there (a build tree moved or copied whole);
//   4. the path the build had.
// The answer is absolute (made so against the current directory) and
// lexically normal, in the host's separators, so a program path on Windows
// carries its drive letter as hosted content requires.
//
// A program that includes this header links gui_forms_test_path_support
// (cmake/TestPaths.cmake's functions link it).

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <system_error>
#include <utility>

namespace gui_forms::test_support {

enum class TestRoot : std::uint8_t {
    tests_source = 0,
    gui_forms_source = 1,
    build = 2,
};

// The file whose presence beside bin/ marks a test bundle.
inline constexpr const char* test_bundle_manifest = "gui_forms_test_bundle.json";

// The environment variable that overrides root `root`.
inline const char* test_root_variable(TestRoot root) noexcept {
    switch (root) {
    case TestRoot::tests_source: return "GUI_FORMS_TESTS_ROOT";
    case TestRoot::gui_forms_source: return "GUI_FORMS_SOURCE_DIR";
    case TestRoot::build: return "GUI_FORMS_TEST_BUILD_DIR";
    default: break;
    }
    return "GUI_FORMS_TEST_BUILD_DIR";
}

// Root `root`'s directory inside a test bundle.
inline const char* test_bundle_directory(TestRoot root) noexcept {
    switch (root) {
    case TestRoot::tests_source: return "source";
    case TestRoot::gui_forms_source: return "gui_forms";
    case TestRoot::build: return "bin";
    default: break;
    }
    return "bin";
}

// Environment variable `name`'s value, or empty when it is not set.
inline std::string test_environment_text(const char* name) {
    const char* const value = std::getenv(name);
    std::string text = value != nullptr ? std::string(value) : std::string{};
    return text;
}

// The absolute, lexically normal form of `path`; `path` itself, normalized,
// when the current directory cannot be read.
inline std::filesystem::path absolute_test_path(const std::filesystem::path& path) {
    std::error_code error{};
    const std::filesystem::path absolute = std::filesystem::absolute(path, error);
    std::filesystem::path normal = error ? path.lexically_normal() : absolute.lexically_normal();
    return normal;
}

// The directory of this program's file, or empty when the host cannot say:
// GetModuleFileNameW on Windows, _NSGetExecutablePath on macOS,
// /proc/self/exe on Linux (tests/support/test_paths.cpp, so that no test
// source takes the host's headers from here). In a shared runner
// (cmake/TestRunners.cmake) it is the runner's, which sits beside the
// programs.
std::filesystem::path test_executable_directory();

// The test bundle this program runs in (rule 2 above), or empty.
inline std::filesystem::path test_bundle_root(const std::filesystem::path& executable_directory) {
    const std::string named = test_environment_text("GUI_FORMS_TEST_ROOT");
    if (!named.empty()) return absolute_test_path(std::filesystem::path(named));
    if (executable_directory.empty()) return std::filesystem::path{};
    const std::filesystem::path parent = executable_directory.parent_path();
    std::error_code error{};
    if (!std::filesystem::is_regular_file(parent / test_bundle_manifest, error)) return std::filesystem::path{};
    return parent;
}

// `relative` under `base`; `base` when `relative` is empty.
inline std::filesystem::path under_test_root(const std::filesystem::path& base, const char* relative) {
    if (relative == nullptr || relative[0] == '\0') return base;
    std::filesystem::path joined = base / std::filesystem::path(relative);
    return joined;
}

// Resolves a test path by the rules at the top of this file, reading the
// environment and the file system each time.
inline std::filesystem::path resolve_test_path(TestRoot root, const char* relative, const char* compiled) {
    const std::string overridden = test_environment_text(test_root_variable(root));
    if (!overridden.empty()) return absolute_test_path(under_test_root(std::filesystem::path(overridden), relative));
    const std::filesystem::path executable_directory = test_executable_directory();
    const std::filesystem::path bundle = test_bundle_root(executable_directory);
    if (!bundle.empty()) {
        return absolute_test_path(under_test_root(bundle / test_bundle_directory(root), relative));
    }
    if (root == TestRoot::build && !executable_directory.empty()) {
        const std::filesystem::path beside = under_test_root(executable_directory, relative);
        std::error_code error{};
        if (std::filesystem::exists(beside, error)) return absolute_test_path(beside);
    }
    return absolute_test_path(std::filesystem::path(compiled != nullptr ? compiled : ""));
}

// `path` as UTF-8 text.
inline std::string test_path_text(const std::filesystem::path& path) {
    const std::u8string units = path.u8string();
    std::string text(units.begin(), units.end());
    return text;
}

// The resolved test path as UTF-8 text that lives until the program ends:
// the first call for a root and relative path resolves it, later calls
// return the same text. Safe to call from any thread.
inline const char* test_path(TestRoot root, const char* relative, const char* compiled) {
    struct ResolvedPaths final {
        std::mutex lock{};
        // Keyed by root and relative path; a map node's text never moves.
        std::map<std::pair<TestRoot, std::string>, std::string> texts{};
    };
    static ResolvedPaths resolved{};
    const std::lock_guard<std::mutex> guard(resolved.lock);
    std::pair<TestRoot, std::string> key(root, std::string(relative != nullptr ? relative : ""));
    using Texts = std::map<std::pair<TestRoot, std::string>, std::string>;
    const Texts::const_iterator found = resolved.texts.find(key);
    if (found != resolved.texts.end()) return (*found).second.c_str();
    std::string text = test_path_text(resolve_test_path(root, relative, compiled));
    const Texts::const_iterator placed = resolved.texts.emplace(std::move(key), std::move(text)).first;
    return (*placed).second.c_str();
}

} // namespace gui_forms::test_support
