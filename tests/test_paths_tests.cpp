// The test path rule (tests/support/test_paths.hpp, cmake/TestPaths.cmake):
// an environment override per root, then a test bundle (named by
// GUI_FORMS_TEST_ROOT or found beside the program's directory), then the
// program's directory for the build root, then the path the build had; every
// answer absolute. The two definitions this program is built with (its own
// source under the checkout, and the hosted child program in the build's
// program directory) resolve to existing files wherever the program runs: in
// its build tree, under ctest's environment, or in a test bundle.
//
// Arguments: none. Exit status 0 when every check passes.

#include "support/test_paths.hpp"
#include "support/unique_temporary_directory.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <system_error>

#if !defined(_WIN32)
#include <unistd.h>
#endif

namespace {

namespace support = gui_forms::test_support;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

// Sets environment variable `name` to `value`; an empty value removes it.
void set_variable(const char* name, const std::string& value) {
#if defined(_WIN32)
    require(_putenv_s(name, value.c_str()) == 0, std::string("the variable is set: ") + name);
#else
    const int status = value.empty() ? unsetenv(name) : setenv(name, value.c_str(), 1);
    require(status == 0, std::string("the variable is set: ") + name);
#endif
}

// The variables the rule reads, cleared so a case sees only what it sets.
// ctest sets GUI_FORMS_TESTS_ROOT and GUI_FORMS_SOURCE_DIR for every test.
void clear_variables() {
    for (const char* name : {"GUI_FORMS_TESTS_ROOT", "GUI_FORMS_SOURCE_DIR", "GUI_FORMS_TEST_BUILD_DIR",
                             "GUI_FORMS_TEST_ROOT"}) {
        set_variable(name, std::string{});
    }
}

std::string text(const std::filesystem::path& path) {
    return support::test_path_text(path);
}

void write_file(const std::filesystem::path& path) {
    std::ofstream file(path, std::ios::binary);
    file << "test";
    require(file.good(), "a file is written: " + text(path));
}

// Rule 1: a root's variable wins, and a relative value becomes absolute.
void overrides_win(const std::filesystem::path& scratch) {
    clear_variables();
    set_variable("GUI_FORMS_TESTS_ROOT", text(scratch));
    const std::filesystem::path found =
        support::resolve_test_path(support::TestRoot::tests_source, "tests/fixture.txt", "/nowhere/tests/fixture.txt");
    require(found == (scratch / "tests" / "fixture.txt").lexically_normal(),
            "the checkout's variable names the root: " + text(found));
    set_variable("GUI_FORMS_SOURCE_DIR", ".");
    const std::filesystem::path relative =
        support::resolve_test_path(support::TestRoot::gui_forms_source, "assets/fonts", "/nowhere/assets/fonts");
    require(relative.is_absolute(), "a relative override comes out absolute: " + text(relative));
    std::error_code error{};
    const std::filesystem::path current = std::filesystem::current_path(error);
    require(!error && relative == (current / "assets" / "fonts").lexically_normal(),
            "a relative override is taken from the current directory: " + text(relative));
    set_variable("GUI_FORMS_TEST_BUILD_DIR", text(scratch));
    const std::filesystem::path root = support::resolve_test_path(support::TestRoot::build, "", "/nowhere");
    require(root == scratch.lexically_normal(), "an empty relative path names the root: " + text(root));
    clear_variables();
}

// Rule 2: a bundle named by GUI_FORMS_TEST_ROOT maps each root to its
// directory; one beside a program is recognised by its manifest only.
void bundles_map_roots(const std::filesystem::path& scratch) {
    clear_variables();
    set_variable("GUI_FORMS_TEST_ROOT", text(scratch));
    const std::filesystem::path font =
        support::resolve_test_path(support::TestRoot::gui_forms_source, "assets/fonts/A.ttf", "/nowhere/A.ttf");
    require(font == (scratch / "gui_forms" / "assets" / "fonts" / "A.ttf").lexically_normal(),
            "the gui_forms tree is the bundle's gui_forms/: " + text(font));
    const std::filesystem::path corpus =
        support::resolve_test_path(support::TestRoot::tests_source, "tests/corpus", "/nowhere/tests/corpus");
    require(corpus == (scratch / "source" / "tests" / "corpus").lexically_normal(),
            "the checkout is the bundle's source/: " + text(corpus));
    const std::filesystem::path child =
        support::resolve_test_path(support::TestRoot::build, "child.exe", "/nowhere/child.exe");
    require(child == (scratch / "bin" / "child.exe").lexically_normal(), "programs are in the bundle's bin/: " +
                                                                              text(child));
    set_variable("GUI_FORMS_TESTS_ROOT", text(scratch / "elsewhere"));
    const std::filesystem::path overridden =
        support::resolve_test_path(support::TestRoot::tests_source, "tests/corpus", "/nowhere/tests/corpus");
    require(overridden == (scratch / "elsewhere" / "tests" / "corpus").lexically_normal(),
            "a root's variable wins over the bundle: " + text(overridden));
    clear_variables();

    const std::filesystem::path bundle = scratch / "bundle";
    const std::filesystem::path bin = bundle / "bin";
    std::error_code error{};
    std::filesystem::create_directories(bin, error);
    require(!error, "the bundle's bin/ is made");
    require(support::test_bundle_root(bin).empty(), "no manifest, no bundle");
    write_file(bundle / support::test_bundle_manifest);
    require(support::test_bundle_root(bin) == bundle, "the manifest beside bin/ marks the bundle");
    require(support::test_bundle_root(std::filesystem::path{}).empty(), "an unknown program directory has no bundle");
}

// Rules 3 and 4: without overrides or a bundle, a file beside the program
// is found there, and anything else takes the build's path.
void program_directory_and_build_path() {
    clear_variables();
    const std::filesystem::path directory = support::test_executable_directory();
    require(!directory.empty(), "the program's directory is known on this host");
    require(directory.is_absolute(), "the program's directory is absolute: " + text(directory));
    std::error_code error{};
    require(std::filesystem::is_directory(directory, error), "the program's directory exists: " + text(directory));
    const bool in_bundle = !support::test_bundle_root(directory).empty();

    std::filesystem::path neighbour{};
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(directory, error)) {
        if (entry.is_regular_file(error)) {
            neighbour = entry.path().filename();
            break;
        }
    }
    require(!neighbour.empty(), "the program's directory holds a file");
    const std::string name = text(neighbour);
    const std::filesystem::path beside = support::resolve_test_path(support::TestRoot::build, name.c_str(),
                                                                    "/nowhere/beside");
    require(beside == (directory / neighbour).lexically_normal(),
            "a program beside this one is found there: " + text(beside));

    const std::filesystem::path compiled = support::absolute_test_path("compiled/only.txt");
    const std::filesystem::path fallback = support::resolve_test_path(support::TestRoot::gui_forms_source,
                                                                      "assets/only.txt", "compiled/only.txt");
    if (in_bundle) {
        require(fallback == (directory.parent_path() / "gui_forms" / "assets" / "only.txt").lexically_normal(),
                "in a bundle the bundle's tree answers: " + text(fallback));
    } else {
        require(fallback == compiled, "outside a bundle the build's path answers: " + text(fallback));
    }
}

// test_path keeps one text per root and relative path.
void texts_are_kept() {
    clear_variables();
    const char* const first = support::test_path(support::TestRoot::build, "kept.txt", "/nowhere/kept.txt");
    const char* const second = support::test_path(support::TestRoot::build, "kept.txt", "/elsewhere/kept.txt");
    require(first == second, "the same root and path give the same text");
    const char* const other = support::test_path(support::TestRoot::tests_source, "kept.txt", "/nowhere/kept.txt");
    require(first != other, "another root gives its own text");
    require(std::filesystem::path(first).is_absolute(), std::string("the text is absolute: ") + first);
}

// The definitions cmake/TestPaths.cmake made for this program resolve to
// files that exist, under whatever environment the program was started with.
void definitions_resolve() {
    std::error_code error{};
    const std::filesystem::path self(GUI_FORMS_TEST_PATHS_SELF);
    require(self.is_absolute() && std::filesystem::is_regular_file(self, error),
            std::string("this program's source is found: ") + GUI_FORMS_TEST_PATHS_SELF);
    const std::filesystem::path child(GUI_FORMS_TEST_PATHS_CHILD);
    require(child.is_absolute() && std::filesystem::is_regular_file(child, error),
            std::string("the hosted child program is found: ") + GUI_FORMS_TEST_PATHS_CHILD);
}

} // namespace

int main() {
    std::filesystem::path scratch{};
    try {
        // Resolved first, before any case changes the environment.
        definitions_resolve();
        scratch = support::make_unique_temporary_directory("gui_forms_test_paths");
        overrides_win(scratch);
        bundles_map_roots(scratch);
        program_directory_and_build_path();
        texts_are_kept();
        support::remove_temporary_directory(scratch);
        std::cout << "test paths tests passed\n";
        return 0;
    } catch (const std::exception& failure) {
        if (!scratch.empty()) support::remove_temporary_directory(scratch);
        std::cerr << "test paths tests failed: " << failure.what() << '\n';
        return 1;
    }
}
