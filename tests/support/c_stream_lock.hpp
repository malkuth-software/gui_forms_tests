#pragma once

// Holds a C stream's own lock, the one the C library's stream functions take
// (fputs, fprintf, fflush wait while another thread holds it), so a test can
// prove a path never takes it: the fail-fast report (fail_fast_tests,
// locks_held) and the test watchdog (test_watchdog_tests, streams_hang).
//
// - POSIX hosts: flockfile and funlockfile.
// - Windows: the UCRT's _lock_file and _unlock_file (Microsoft Learn,
//   "_lock_file", "_unlock_file": void (FILE*), the stream's lock, held
//   recursively by one thread). ucrtbase.dll exports both, but STXlib's C
//   library headers do not declare them and its import list (ucrtbase.def,
//   generated from those headers) does not import them, so they are found at
//   run time in the image that holds the C library's stream functions: the
//   module that contains fflush, which is the UCRT the standard streams
//   belong to. A missing entry ends the test with a message and status 2
//   before anything is held, so a test that cannot hold the lock fails
//   rather than passes without it.

#include <cstdio>
#include <cstdlib>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstring>
#endif

namespace gui_forms::test_support {

#if defined(_WIN32)
namespace c_stream_lock_detail {

// _lock_file and _unlock_file: one stream, no result.
using StreamLockCall = void(__cdecl*)(FILE* stream);

[[noreturn]] inline void stream_lock_unavailable(const char* const name) {
    std::fputs("c_stream_lock: the C runtime has no ", stderr);
    std::fputs(name, stderr);
    std::fputs("; the stream's lock cannot be held\n", stderr);
    std::exit(2);
}

// The entry `name` of the C runtime image that holds fflush (ucrtbase.dll).
// The module is found by address with its reference count unchanged: the C
// runtime stays loaded for the life of the process.
inline StreamLockCall c_runtime_stream_call(const char* const name) {
    using FlushCall = int(__cdecl*)(FILE* stream);
    const FlushCall flush = &std::fflush;
    const void* flush_address = nullptr;
    static_assert(sizeof(flush_address) == sizeof(flush));
    std::memcpy(&flush_address, &flush, sizeof(flush_address));
    HMODULE runtime = nullptr;
    const DWORD flags = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
    const BOOL found_module = GetModuleHandleExW(flags, static_cast<LPCWSTR>(flush_address), &runtime);
    if (found_module == 0 || runtime == nullptr) stream_lock_unavailable(name);
    const FARPROC raw = GetProcAddress(runtime, name);
    if (raw == nullptr) stream_lock_unavailable(name);
    StreamLockCall call = nullptr;
    static_assert(sizeof(call) == sizeof(raw));
    std::memcpy(&call, &raw, sizeof(call));
    return call;
}

} // namespace c_stream_lock_detail
#endif

// Takes `stream`'s lock on the calling thread; waits while another thread
// holds it. The thread may take it again (the lock is recursive) and must
// release it as often as it took it.
inline void lock_c_stream(FILE* const stream) {
#if defined(_WIN32)
    const c_stream_lock_detail::StreamLockCall lock = c_stream_lock_detail::c_runtime_stream_call("_lock_file");
    lock(stream);
#else
    flockfile(stream);
#endif
}

// Releases one hold of `stream`'s lock taken by lock_c_stream on this thread.
inline void unlock_c_stream(FILE* const stream) {
#if defined(_WIN32)
    const c_stream_lock_detail::StreamLockCall unlock = c_stream_lock_detail::c_runtime_stream_call("_unlock_file");
    unlock(stream);
#else
    funlockfile(stream);
#endif
}

} // namespace gui_forms::test_support
