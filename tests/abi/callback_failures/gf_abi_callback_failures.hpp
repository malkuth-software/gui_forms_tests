// The two modules of gf_abi_callback_failures: the program and a shared
// library, each a C++ client with its own copy of gf_callback_guard.hpp.
#pragma once

#include "gui_forms/c/gf_abi.h"

#include <cstdint>

#if defined(_WIN32)
#define GF_SECOND_MODULE_EXPORT __declspec(dllexport)
#else
#define GF_SECOND_MODULE_EXPORT __attribute__((visibility("default")))
#endif

extern "C" {
// A callback of the second module, which throws there. The library releases it.
GF_SECOND_MODULE_EXPORT gf_status gf_second_module_failing_callback(gf_callback* callback);
// Settles a status in the second module. `caught` counts the exceptions of
// its own it got back; the result is what settle returned.
GF_SECOND_MODULE_EXPORT gf_status gf_second_module_settle(gf_status status, std::uint32_t* caught);
}
