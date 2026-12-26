#pragma once

// The embedder's platform half (guest_embedder_windows.cpp,
// guest_embedder_macos.mm, guest_embedder_x11.cpp): a parent view, a loop
// turn, module loading, and the process-wide state a guest must leave as it
// found it. The embedder links no GUI.Forms.

#include "guest_test_abi.h"

#include <cstdint>
#include <string>

namespace guest_embedder {

// What a guest must never change (docs/user/guest-ui.md, "What a guest
// never does"), read whole so that two readings compare equal when
// nothing changed: the signal dispositions, the thread's DPI awareness and
// COM apartment (Windows), NSApp's delegate, policy and activity (macOS),
// the C locale and the environment's entries.
struct Citizenship final {
    std::string text;
    // What a loaded module may hold and must give back at its unload: the
    // next pthread key (X11); empty elsewhere.
    std::string unloaded;
};

// The platform's start: false when it cannot run here (no window server,
// no X display), and the test is skipped.
[[nodiscard]] bool start();
void stop();
[[nodiscard]] GuestTestParent parent();
// A second parent, made anew by each call, which the test destroys while a
// guest is attached to it (a parent lost before detach): a top-level window
// (Windows, X11), or a window's content view (macOS, whose window is then
// closed).
[[nodiscard]] GuestTestParent make_spare_parent();
void destroy_spare_parent();
// The embedder's loop for the guest (X11), or null.
[[nodiscard]] const GuestTestLoop* loop();
// One turn of the embedder's native loop that never waits.
void turn();
// How many native children the parent holds, and whether the first is shown.
[[nodiscard]] int child_count();
[[nodiscard]] bool child_shown();
[[nodiscard]] Citizenship citizenship();
[[nodiscard]] void* load(const std::string& path);
[[nodiscard]] void* symbol(void* module, const char* name);
// Unloads the module; true when the platform no longer maps it (macOS:
// dyld keeps an image that registered Objective-C classes, so true).
[[nodiscard]] bool unload(void* module, const std::string& path);
// macOS: a class `module` defines that this process resolves to another
// image's, or a module that defines none, as text; empty when each class of
// the module is its own. The Objective-C runtime has one class namespace per
// process, so two modules under one prefix would share the first one's
// classes. Empty elsewhere: Windows' window class carries the module's address
// (after_last_guest), and X11 has no such name.
[[nodiscard]] std::string foreign_class(void* module);
// The checks only this platform can make with `module` still loaded and its
// guests destroyed (Windows: its window class is unregistered); empty when
// they pass, else what failed.
[[nodiscard]] std::string after_last_guest(void* module);
// The process's mappings and threads, for growth across rounds; zero where
// the platform has no cheap count.
[[nodiscard]] std::uint64_t mapping_count();
[[nodiscard]] std::uint64_t thread_count();
// The native objects this process holds (Windows: USER and GDI objects;
// elsewhere: open file descriptors, which X connections and wake pipes are).
[[nodiscard]] std::uint64_t native_count();

} // namespace guest_embedder
