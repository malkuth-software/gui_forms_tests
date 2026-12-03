// The public fail-fast stop (gui_forms/diagnostics/fail_fast/fail_fast.hpp,
// STXC wave 2): a program that includes only the installed headers ends the
// process with GUI.Forms' fail-fast report, as the library's own boundaries
// do. Mode "stop" calls gui_forms::fail_fast and prints "survived" only if
// the process was not ended; CTest (cmake/expect_fail_fast.cmake) passes
// when the report line appears and "survived" does not. Mode "compiles"
// returns at once: the header stands alone.

#include "gui_forms/diagnostics/fail_fast/fail_fast.hpp"

#include <cstdio>
#include <cstdlib>
#include <string_view>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: public_fail_fast_tests <stop|compiles>\n");
        return EXIT_FAILURE;
    }
    const std::string_view mode = argv[1];
    if (mode == "compiles") {
        std::printf("public fail-fast header compiles\n");
        return EXIT_SUCCESS;
    }
    if (mode == "stop") gui_forms::fail_fast("test.public_stop", "a public invariant broke");
    std::printf("survived\n");
    return EXIT_SUCCESS;
}
