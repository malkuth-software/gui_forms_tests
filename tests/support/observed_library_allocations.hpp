#pragma once

// GUI.Forms' own allocations do not reach the program's operator new
// (gui_forms/allocation/library_memory); this observer passes each one
// through the program's replaced operator new (replaced_operator_new.hpp)
// first, so the program's counts and injected failures cover the library's
// allocations in the same order as its own. Installed before main, from the
// one translation unit that includes replaced_operator_new.hpp, and only
// where the replacement is linked: under a sanitizer that keeps its own
// operator new there is nothing to observe with.

#include "replaced_operator_new.hpp"

#include "gui_forms/allocation/library_memory/library_memory_diagnostics.hpp"

#include <cstddef>
#include <new>

#if GF_TESTS_REPLACES_OPERATOR_NEW
namespace gui_forms_tests::library_allocation_probe {

// Admits the library's allocation of `size` bytes when the program's
// operator new grants one of the same size; never allocates through
// GUI.Forms and never throws.
inline bool observe(const std::size_t size) noexcept {
    try {
        void* const probe = ::operator new(size);
        ::operator delete(probe);
        return true;
    } catch (...) {
        return false;
    }
}

inline bool install() noexcept {
    gui_forms::detail::set_library_allocation_observer(&observe);
    return true;
}

[[maybe_unused]] inline const bool installed = install();

} // namespace gui_forms_tests::library_allocation_probe
#endif
