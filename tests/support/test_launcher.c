/* A test program whose code lives in a shared runner (cmake/TestRunners.cmake).
 * It runs `<runner> GF_TEST_PROGRAM <its arguments>` and returns the
 * runner's exit status: on POSIX it replaces itself with the runner (execv),
 * so ctest sees the runner's status and signals unchanged; on Windows it
 * waits for the runner and returns its exit code.
 *
 * The runner is the file named GF_TEST_RUNNER_NAME beside this launcher
 * when there is one (a build tree moved or copied, or a test bundle,
 * tools/make_test_bundle.py), else GF_TEST_RUNNER, the runner's path in the
 * build that made this launcher.
 *
 * Inputs (compile definitions): GF_TEST_RUNNER, the runner's path;
 * GF_TEST_RUNNER_NAME, its file name; GF_TEST_PROGRAM, this program's name,
 * the runner's first argument. */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <process.h>
#include <wchar.h>
#include <windows.h>
#else
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#include <stdint.h>
#endif
#endif

#if defined(_WIN32)

/* This launcher's own path, allocated (the caller frees it), or NULL when
 * GetModuleFileNameW fails, memory runs out or the path exceeds the longest
 * Windows path (32767 units). */
static wchar_t* own_path(void) {
    DWORD capacity = 512U;
    for (;;) {
        wchar_t* const buffer = (wchar_t*)malloc((size_t)capacity * sizeof(wchar_t));
        if (buffer == NULL) return NULL;
        const DWORD length = GetModuleFileNameW(NULL, buffer, capacity);
        if (length != 0U && length < capacity) return buffer;
        free(buffer);
        if (length == 0U || capacity >= 32768U) return NULL;
        capacity *= 2U;
    }
}

/* The runner beside this launcher, allocated (the caller frees it), or NULL
 * when this launcher's path cannot be read or no such file is there. */
static wchar_t* sibling_runner(void) {
    static const wchar_t runner_name[] = L"" GF_TEST_RUNNER_NAME;
    wchar_t* const self = own_path();
    if (self == NULL) return NULL;
    size_t directory = 0U;
    for (size_t index = 0U; self[index] != L'\0'; ++index) {
        if (self[index] == L'\\' || self[index] == L'/') directory = index + 1U;
    }
    const size_t name_length = wcslen(runner_name);
    wchar_t* const path = (wchar_t*)malloc((directory + name_length + 1U) * sizeof(wchar_t));
    if (path == NULL) {
        free(self);
        return NULL;
    }
    wmemcpy(path, self, directory);
    wmemcpy(path + directory, runner_name, name_length + 1U);
    free(self);
    const DWORD attributes = GetFileAttributesW(path);
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0U) {
        free(path);
        return NULL;
    }
    return path;
}

/* The units of `line`, this launcher's command line as Windows gave it, after
 * its program name and the blanks that follow: its arguments exactly as they
 * were written, quotes and all. The program name ends at its closing quote
 * when it starts with one, else at the first blank (the C runtime's rule for
 * argv[0], which takes no escapes). */
static const wchar_t* arguments_after_program(const wchar_t* line) {
    const wchar_t* cursor = line;
    if (*cursor == L'"') {
        ++cursor;
        while (*cursor != L'\0' && *cursor != L'"') ++cursor;
        if (*cursor == L'"') ++cursor;
    } else {
        while (*cursor != L'\0' && *cursor != L' ' && *cursor != L'\t') ++cursor;
    }
    while (*cursor == L' ' || *cursor == L'\t') ++cursor;
    return cursor;
}

/* `path` in quotes, allocated (the caller frees it), or NULL when memory
 * runs out. A Windows path holds no quote, and none ends in a backslash
 * here (it names a file), so quoting needs no escapes. */
static wchar_t* quoted_path(const wchar_t* path) {
    const size_t length = wcslen(path);
    wchar_t* const quoted = (wchar_t*)malloc((length + 3U) * sizeof(wchar_t));
    if (quoted == NULL) return NULL;
    quoted[0] = L'"';
    wmemcpy(quoted + 1, path, length);
    quoted[length + 1U] = L'"';
    quoted[length + 2U] = L'\0';
    return quoted;
}

/* A job that ends its processes when its last handle closes, so that a
 * launcher killed for its timeout takes its runner (and what the runner
 * started) with it; NULL when Windows refuses one, and the runner then runs
 * outside a job as it did before. */
static HANDLE closing_job(void) {
    HANDLE const job = CreateJobObjectW(NULL, NULL);
    if (job == NULL) return NULL;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits;
    memset(&limits, 0, sizeof limits);
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, (DWORD)sizeof limits) == FALSE) {
        CloseHandle(job);
        return NULL;
    }
    return job;
}

int main(void) {
    static const wchar_t compiled_runner[] = L"" GF_TEST_RUNNER;
    static const wchar_t program_name[] = L"" GF_TEST_PROGRAM;
    wchar_t* const sibling = sibling_runner();
    const wchar_t* const runner = sibling != NULL ? sibling : compiled_runner;
    /* _wspawnv joins its arguments with spaces and quotes none: the runner's
     * path goes quoted (a bundle may sit under "C:\Users\me\My tests"), this
     * program's name needs no quotes, and this launcher's own arguments
     * follow exactly as they were written, so the runner parses the same
     * arguments this launcher was given. */
    wchar_t* const quoted_runner = quoted_path(runner);
    const wchar_t* const rest = arguments_after_program(GetCommandLineW());
    const wchar_t* forwarded[4] = {quoted_runner, program_name, rest, NULL};
    if (rest[0] == L'\0') forwarded[2] = NULL;
    int status = 2;
    if (quoted_runner == NULL) {
        fputs("test launcher: out of memory\n", stderr);
    } else {
        HANDLE const job = closing_job();
        const intptr_t process = _wspawnv(_P_NOWAIT, runner, forwarded);
        if (process == -1) {
            const int error = errno;
            fputs("test launcher: cannot start ", stderr);
            fputws(runner, stderr);
            fprintf(stderr, " (errno %d)\n", error);
        } else {
            if (job != NULL) {
                /* Best effort: the runner runs on outside the job when
                 * Windows refuses (a job of ctest's that forbids nesting). */
                (void)AssignProcessToJobObject(job, (HANDLE)process);
            }
            /* _cwait closes the process handle. */
            int exit_code = 2;
            if (_cwait(&exit_code, process, _WAIT_CHILD) == -1) {
                const int error = errno;
                fputs("test launcher: waiting for ", stderr);
                fputws(runner, stderr);
                fprintf(stderr, " failed (errno %d)\n", error);
            } else {
                status = exit_code;
            }
        }
        if (job != NULL) CloseHandle(job);
    }
    free(quoted_runner);
    free(sibling);
    return status;
}

#else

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
    fprintf(stderr, "test launcher: %s: %s\n", runner, strerror(errno));
    free(forwarded);
    return 2;
}

#endif
