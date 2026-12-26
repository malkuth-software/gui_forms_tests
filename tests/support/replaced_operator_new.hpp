#pragma once

// A test program's own global operator new and delete, for the programs that
// count or refuse their allocations. The program defines the two hooks
// declared below; this header defines the six ordinary forms over them (the
// plain and array news, and their plain and sized deletes:
// [new.delete.single], [new.delete.array]). A program that replaces more
// forms (aligned, nothrow) defines those itself, under the same
// GF_TESTS_REPLACES_OPERATOR_NEW. Include it in exactly one translation unit
// of the program: replacement functions are not inline
// ([replacement.functions]), so a second inclusion defines them twice.
//
// Under a sanitizer that supplies its own operator new and delete
// (ThreadSanitizer, AddressSanitizer, HWAddressSanitizer, MemorySanitizer)
// the replacement is left out and the runtime's stays. On Linux the runtime
// defines every form in one object of a static archive (libclang_rt.tsan_cxx.a's
// tsan_new_delete.cpp; asan_new_delete.cpp is the same), which the link takes
// as soon as the program uses a form it does not replace (nothrow new, from
// std::stable_sort, for one); every form the program does replace is then
// defined twice and the link fails. On Windows the link fails the same way
// (the event fields test kept the runtime's there before this header). On
// macOS the runtime is a dynamic library, so the link succeeds, but the
// program's forms then bypass the runtime's own checks of new and delete.
// The replacement is left out under each such sanitizer on every system.
// There the hooks are never called: `measured` is false, and a test whose assertions rest on
// the counts or the refusals says so through `unmeasured` and passes, rather
// than failing or passing on a count of 0. Normal builds, UndefinedBehavior-
// Sanitizer alone included, replace and measure.

#include <cstddef>
#include <iostream>
#include <string_view>

#if defined(__SANITIZE_THREAD__)
#define GF_TESTS_ALLOCATION_SANITIZER "ThreadSanitizer"
#elif defined(__SANITIZE_ADDRESS__)
#define GF_TESTS_ALLOCATION_SANITIZER "AddressSanitizer"
#elif defined(__SANITIZE_HWADDRESS__)
#define GF_TESTS_ALLOCATION_SANITIZER "HWAddressSanitizer"
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define GF_TESTS_ALLOCATION_SANITIZER "ThreadSanitizer"
#elif __has_feature(address_sanitizer)
#define GF_TESTS_ALLOCATION_SANITIZER "AddressSanitizer"
#elif __has_feature(hwaddress_sanitizer)
#define GF_TESTS_ALLOCATION_SANITIZER "HWAddressSanitizer"
#elif __has_feature(memory_sanitizer)
#define GF_TESTS_ALLOCATION_SANITIZER "MemorySanitizer"
#endif
#endif

#if defined(GF_TESTS_ALLOCATION_SANITIZER)
#define GF_TESTS_REPLACES_OPERATOR_NEW 0
#else
#define GF_TESTS_ALLOCATION_SANITIZER ""
#define GF_TESTS_REPLACES_OPERATOR_NEW 1
#endif

namespace gui_forms_tests::replaced_new {

// The sanitizer whose runtime keeps operator new and delete in this build;
// empty where this header's replacement is linked.
inline constexpr std::string_view owning_sanitizer = GF_TESTS_ALLOCATION_SANITIZER;

// Whether the program's hooks see its allocations in this build.
inline constexpr bool measured = GF_TESTS_REPLACES_OPERATOR_NEW != 0;

// The program's hooks, called by every form this header replaces and only
// there. allocate returns a block of at least `bytes` bytes, never null: a
// refusal throws std::bad_alloc. release takes a block allocate returned,
// or null.
void* allocate(std::size_t bytes);
void release(void* block) noexcept;

// Whether the hooks are left out of this build. When they are, says
// "<what>: not measured under <sanitizer>" on standard output first; the
// caller then skips the assertions that rest on the counts or refusals.
// Says nothing and returns false where the hooks are called.
inline bool unmeasured(const std::string_view what) {
    if (measured) {
        return false;
    }
    std::cout << what << ": not measured under " << owning_sanitizer << '\n';
    return true;
}

} // namespace gui_forms_tests::replaced_new

#if GF_TESTS_REPLACES_OPERATOR_NEW
void* operator new(const std::size_t bytes) {
    void* const block = gui_forms_tests::replaced_new::allocate(bytes);
    return block;
}
void* operator new[](const std::size_t bytes) {
    void* const block = gui_forms_tests::replaced_new::allocate(bytes);
    return block;
}
void operator delete(void* const block) noexcept {
    gui_forms_tests::replaced_new::release(block);
}
void operator delete[](void* const block) noexcept {
    gui_forms_tests::replaced_new::release(block);
}
void operator delete(void* const block, std::size_t) noexcept {
    gui_forms_tests::replaced_new::release(block);
}
void operator delete[](void* const block, std::size_t) noexcept {
    gui_forms_tests::replaced_new::release(block);
}
#endif
