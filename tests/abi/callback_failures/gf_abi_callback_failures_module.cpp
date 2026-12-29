// The second client module of gf_abi_callback_failures. Default visibility on
// purpose: if the guard's inline parts were shared between modules, both
// would name one owner and take each other's exceptions.

#include "gf_abi_callback_failures.hpp"

#include "gui_forms/c/gf_callback_guard.hpp"

#include <stdexcept>

namespace {

struct SecondModuleFailure final : std::runtime_error {
    SecondModuleFailure() : std::runtime_error("the second module's callback") {}
};

struct Throwing final {
    void operator()(gf_event*) const { throw SecondModuleFailure(); }
};

gf_status module_guard(gui_forms::abi::CallbackGuard& guard) {
    const gf_status negotiated = gui_forms::abi::CallbackGuard::negotiate(guard);
    return negotiated;
}

} // namespace

gf_status gf_second_module_failing_callback(gf_callback* const callback) {
    gui_forms::abi::CallbackGuard guard;
    const gf_status negotiated = module_guard(guard);
    if (negotiated == GF_STATUS_OK) {
        *callback = gui_forms::abi::GuardedCallback<Throwing>::make(guard, Throwing{});
    }
    return negotiated;
}

gf_status gf_second_module_settle(const gf_status status, std::uint32_t* const caught) {
    gui_forms::abi::CallbackGuard guard;
    const gf_status negotiated = module_guard(guard);
    if (negotiated != GF_STATUS_OK) {
        return negotiated;
    }
    try {
        const gf_status settled = guard.settle(status);
        return settled;
    } catch (const SecondModuleFailure&) {
        *caught = *caught + 1U;
    }
    return GF_STATUS_OK;
}
