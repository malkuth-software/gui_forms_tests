// The guest test module: an embedder's plug-in in miniature, built twice
// (gui_forms_guest_test_module_first and _second, cmake/sections/guest.cmake)
// with gui_forms_guest_module, and loaded by the embedder test
// (guest_embedder_tests.cpp) through the C interface in guest_test_abi.h.

#include "guest_test_abi.h"

#include "gui_forms/allocation.hpp"
#include "gui_forms/basic_controls.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/guest/guest_surface.hpp"
// The module's live count (detail::live_guests), from the cache's source tree.
#include "src/host/guest/guest_host.hpp"

#include <stxlib/managed_thread.hpp>
#include <stxlib/module_release.hpp>

#include <chrono>
#include <cstdint>
#include <exception>
#include <memory>
#include <new>
#include <string>
#include <utility>

#if defined(_WIN32)
#define GUEST_TEST_EXPORT extern "C" __declspec(dllexport)
#else
#define GUEST_TEST_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace {

// The embedder's C loop as a GuestLoop (the adapter an embedder writes).
class EmbedderLoop final : public gui_forms::GuestLoop {
public:
    explicit EmbedderLoop(const GuestTestLoop& loop) noexcept : loop_(loop) {}

    bool watch(const int descriptor, const gui_forms::GuestLoopCall call) override {
        const bool watched = loop_.watch(loop_.context, descriptor, call.function, call.context) != 0;
        return watched;
    }
    void unwatch(const int descriptor) noexcept override {
        loop_.unwatch(loop_.context, descriptor);
    }
    bool start_timer(const std::chrono::milliseconds period, const gui_forms::GuestLoopCall call) override {
        const bool started =
            loop_.start_timer(loop_.context, static_cast<int>(period.count()), call.function, call.context) != 0;
        return started;
    }
    void stop_timer() noexcept override {
        loop_.stop_timer(loop_.context);
    }

private:
    GuestTestLoop loop_;
};

gui_forms::GuestParent guest_parent(const GuestTestParent& parent) noexcept {
    if (parent.platform == guest_test_windows) {
        return gui_forms::GuestParent{gui_forms::GuestWindowsParent{parent.native}};
    }
    if (parent.platform == guest_test_macos) {
        return gui_forms::GuestParent{gui_forms::GuestMacParent{parent.native}};
    }
    return gui_forms::GuestParent{gui_forms::GuestX11Parent{parent.x11_window, parent.x11_display}};
}

// One guest: the loop outlives the surface (declared first, destroyed last).
struct Guest final {
    std::unique_ptr<EmbedderLoop> loop{};
    std::unique_ptr<gui_forms::GuestSurface> surface{};
    std::uint32_t losses{};
};

// GuestOptions::parent_lost: counted, never attached in the call.
void count_loss(void* const context) noexcept {
    Guest& guest = *static_cast<Guest*>(context);
    guest.losses = guest.losses + 1U;
}

constexpr std::uint32_t not_closed = UINT32_MAX;
std::uint32_t live_when_closed = not_closed;

// GuestOptions::parent_lost of a guest that destroys itself there, inside
// the native dispatch that reported the loss; the live count read after it
// says whether the module let it go under that dispatch.
void close_in_loss(void* const context) noexcept {
    std::unique_ptr<Guest> guest(static_cast<Guest*>(context));
    guest.reset();
    live_when_closed = gui_forms::detail::live_guests();
}

// A small form: two tab stops, so that Tab past the last leaves the guest.
std::shared_ptr<gui_forms::Control> make_form() {
    const std::shared_ptr<gui_forms::Panel> root = gui_forms::make_control<gui_forms::Panel>(gui_forms::StableId("guest.root"));
    const std::shared_ptr<gui_forms::TextBox> name = gui_forms::make_control<gui_forms::TextBox>(gui_forms::StableId("guest.name"));
    (*name).set_bounds({16, 16, 200, 32});
    (*root).add_child(name);
    const std::shared_ptr<gui_forms::Button> apply =
        gui_forms::make_control<gui_forms::Button>(gui_forms::StableId("guest.apply"), "Apply");
    (*apply).set_bounds({16, 64, 120, 32});
    (*root).add_child(apply);
    return root;
}

// A built form on its way to its guest.
struct Form final {
    std::shared_ptr<gui_forms::Control> root{};
};

void* open_guest(std::shared_ptr<gui_forms::Control> root, const GuestTestParent* const parent, const GuestTestLoop* const loop, int* const status,
                 void (*const lost)(void*) noexcept = &count_loss) {
    std::unique_ptr<Guest> guest = std::make_unique<Guest>();
    gui_forms::GuestOptions options{};
    options.parent_lost = gui_forms::GuestLoopCall{lost, guest.get()};
    if (loop != nullptr) {
        (*guest).loop = std::make_unique<EmbedderLoop>(*loop);
        options.loop = (*guest).loop.get();
    }
    (*guest).surface = std::make_unique<gui_forms::GuestSurface>(std::move(root), gui_forms::Size{320.0, 200.0});
    const gui_forms::GuestAttachStatus attached = (*(*guest).surface).attach(guest_parent(*parent), std::move(options));
    *status = static_cast<int>(attached);
    if (attached != gui_forms::GuestAttachStatus::attached) {
        return nullptr;
    }
    return guest.release();
}

} // namespace

GUEST_TEST_EXPORT void* guest_test_open(const GuestTestParent* const parent, const GuestTestLoop* const loop,
                                        int* const status) {
    *status = -1;
    try {
        void* const guest = open_guest(make_form(), parent, loop, status);
        return guest;
    } catch (const std::exception&) {
        return nullptr;
    }
}

GUEST_TEST_EXPORT void* guest_test_open_closing(const GuestTestParent* const parent, const GuestTestLoop* const loop,
                                                int* const status) {
    *status = -1;
    try {
        void* const guest = open_guest(make_form(), parent, loop, status, &close_in_loss);
        return guest;
    } catch (const std::exception&) {
        return nullptr;
    }
}

GUEST_TEST_EXPORT uint32_t guest_test_closed_live(void) {
    const std::uint32_t live = live_when_closed;
    live_when_closed = not_closed;
    return live;
}

GUEST_TEST_EXPORT void* guest_test_build(void) {
    try {
        std::unique_ptr<Form> form = std::make_unique<Form>();
        (*form).root = make_form();
        return form.release();
    } catch (const std::exception&) {
        return nullptr;
    }
}

GUEST_TEST_EXPORT void* guest_test_open_form(void* const form, const GuestTestParent* const parent,
                                             const GuestTestLoop* const loop, int* const status) {
    *status = -1;
    try {
        const std::unique_ptr<Form> built(static_cast<Form*>(form));
        void* const guest = open_guest(std::move((*built).root), parent, loop, status);
        return guest;
    } catch (const std::exception&) {
        return nullptr;
    }
}

GUEST_TEST_EXPORT uint64_t guest_test_held(const uint32_t subsystem) {
    const gui_forms::AllocationCounts counts =
        gui_forms::allocation_statistics().of(static_cast<gui_forms::AllocationSubsystem>(subsystem));
    return counts.allocated_bytes - counts.released_bytes;
}

GUEST_TEST_EXPORT const char* guest_test_held_name(const uint32_t subsystem) {
    if (subsystem >= gui_forms::allocation_subsystem_count) {
        return nullptr;
    }
    // A name is a string literal's view, so it ends with a null.
    return gui_forms::allocation_subsystem_name(static_cast<gui_forms::AllocationSubsystem>(subsystem)).data();
}

GUEST_TEST_EXPORT int guest_test_attach(void* const guest, const GuestTestParent* const parent) {
    Guest& held = *static_cast<Guest*>(guest);
    const gui_forms::GuestAttachStatus status = (*held.surface).attach(guest_parent(*parent));
    return static_cast<int>(status);
}

GUEST_TEST_EXPORT void guest_test_detach(void* const guest) {
    Guest& held = *static_cast<Guest*>(guest);
    (*held.surface).detach();
}

GUEST_TEST_EXPORT void guest_test_close(void* const guest) {
    std::unique_ptr<Guest> held(static_cast<Guest*>(guest));
    held.reset();
}

GUEST_TEST_EXPORT uint32_t guest_test_losses(void* const guest) {
    const Guest& held = *static_cast<const Guest*>(guest);
    return held.losses;
}

GUEST_TEST_EXPORT int guest_test_attached(void* const guest) {
    const Guest& held = *static_cast<const Guest*>(guest);
    const bool attached = (*held.surface).attached();
    return attached ? 1 : 0;
}

GUEST_TEST_EXPORT uint32_t guest_test_live(void) {
    return gui_forms::detail::live_guests();
}

GUEST_TEST_EXPORT int guest_test_citizen(void) {
    if (!stxlib::module_state_private()) {
        return 0;
    }
    // A valid shape: only the guest build's refusal can stop it.
    stxlib::ManagedThreadConfiguration configuration{};
    configuration.slot_count = 1U;
    configuration.slot_bytes = stxlib::minimum_managed_thread_slot_bytes;
    const stxlib::OperationStatus made = stxlib::instantiate_managed_threads(configuration);
    if (!made.failed()) {
        return 0;
    }
    const stxlib::ErrorRecord& record = *made.error();
    const bool refused = record.kind() == stxlib::ErrorKind::unsupported &&
                         record.code() == static_cast<stxlib::u32>(stxlib::ManagedThreadFailure::refused_in_guest);
    return refused ? 1 : 0;
}
