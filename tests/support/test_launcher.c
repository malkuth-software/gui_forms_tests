/* A test program whose code lives in a shared runner (cmake/TestRunners.cmake).
 * It runs `<runner> GF_TEST_PROGRAM <its arguments>` and returns the
 * runner's exit status: it replaces itself with the runner (execv), so ctest
 * sees the runner's status and signals unchanged. POSIX hosts; Windows
 * builds tests/support/windows_test_launcher.c in its place.
 *
 * The runner is the file named GF_TEST_RUNNER_NAME beside this launcher
 * when there is one (a build tree moved or copied, or a test bundle,
 * tools/make_test_bundle.py), else GF_TEST_RUNNER, the runner's path in the
 * build that made this launcher.
 *
 * Inputs (compile definitions): GF_TEST_RUNNER, the runner's path;
 * GF_TEST_RUNNER_NAME, its file name; GF_TEST_PROGRAM, this program's name,
 * the runner's first argument. */

/* C11 strict mode (CMAKE_C_STANDARD 11 without extensions) hides POSIX
 * declarations in glibc, readlink among them; ask for POSIX.1-2008. */
#if !defined(__APPLE__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#include <stdint.h>
#endif

/* The runner beside this launcher, written to `path` (capacity bytes): 1 when
 * there is one, 0 when this launcher's own path cannot be read, the result
 * would not fit, or no executable file is there. */
static int sibling_runner(char* path, size_t capacity) {
    char self[4096];
#if defined(__APPLE__)
    uint32_t size = (uint32_t)sizeof self;
    if (_NSGetExecutablePath(self, &size) != 0) return 0;
#else
    const ssize_t length = readlink("/proc/self/exe", self, sizeof self - 1U);
    if (length <= 0) return 0;
    self[length] = '\0';
#endif
    const char* const slash = strrchr(self, '/');
    if (slash == NULL) return 0;
    const size_t directory = (size_t)(slash - self) + 1U;
    const size_t name_length = strlen(GF_TEST_RUNNER_NAME);
    if (directory + name_length + 1U > capacity) return 0;
    memcpy(path, self, directory);
    memcpy(path + directory, GF_TEST_RUNNER_NAME, name_length + 1U);
    return access(path, X_OK) == 0;
}

int main(int argument_count, char** arguments) {
    static char sibling[4096];
    const char* const runner = sibling_runner(sibling, sizeof sibling) ? sibling : GF_TEST_RUNNER;
    /* The runner, this program's name, its arguments and the terminator. */
    const size_t slots = (size_t)argument_count + 2U;
    char** const forwarded = (char**)calloc(slots, sizeof(char*));
    if (forwarded == NULL) {
        fputs("test launcher: out of memory\n", stderr);
        return 2;
    }
    forwarded[0] = (char*)runner;
    forwarded[1] = (char*)GF_TEST_PROGRAM;
    for (int index = 1; index < argument_count; ++index) {
        forwarded[index + 1] = arguments[index];
    }
    forwarded[slots - 1U] = NULL;
    execv(runner, forwarded);
    fputs("test launcher: ", stderr);
    perror(runner);
    free(forwarded);
    return 2;
}
