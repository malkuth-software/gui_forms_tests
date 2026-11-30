#pragma once

// Holds a C stream's own lock, the one the C library's stream functions take
// (fputs, fprintf, fflush wait while another thread holds it), so a test can
// prove a path never takes it: the fail-fast report (fail_fast_tests,
// locks_held) and the test watchdog (test_watchdog_tests, streams_hang).
//
// - POSIX hosts: flockfile and funlockfile.
// - Windows: the UCRT's _lock_file and _unlock_file (Microsoft Learn,
//   "_lock_file", "_unlock_file": void (FILE*), the stream's lock, held
//   recursively by one thread), which <stdio.h> declares and ucrtbase.def
//   imports (STXlib 2f5dba1).

#include <cstdio>

namespace gui_forms::test_support {

// Takes `stream`'s lock on the calling thread; waits while another thread
// holds it. The thread may take it again (the lock is recursive) and must
// release it as often as it took it.
inline void lock_c_stream(FILE* const stream) {
#if defined(_WIN32)
    _lock_file(stream);
#else
    flockfile(stream);
#endif
}

// Releases one hold of `stream`'s lock taken by lock_c_stream on this thread.
inline void unlock_c_stream(FILE* const stream) {
#if defined(_WIN32)
    _unlock_file(stream);
#else
    funlockfile(stream);
#endif
}

} // namespace gui_forms::test_support
