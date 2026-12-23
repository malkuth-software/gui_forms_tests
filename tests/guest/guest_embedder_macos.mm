// The guest embedder's macOS half (guest_embedder_platform.hpp): an NSWindow
// whose content view is the parent, run-loop turns, dlopen modules.

#include "guest_embedder_platform.hpp"

#import <AppKit/AppKit.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <mach/mach.h>
#include <objc/runtime.h>
#include <signal.h>
#include <unistd.h>

#include <clocale>
#include <cstdlib>
#include <string>

extern char** environ;

namespace guest_embedder {
namespace {

NSWindow* parent_window = nil;
NSView* parent_view = nil;
NSWindow* spare_window = nil;

std::string signal_text() {
    std::string text = "signals";
    const int numbers[] = {SIGTERM, SIGHUP, SIGINT, SIGPIPE, SIGSEGV, SIGBUS, SIGABRT, SIGCHLD};
    for (const int number : numbers) {
        struct sigaction current {};
        sigaction(number, nullptr, &current);
        text += " " + std::to_string(number) + "=" +
                std::to_string(reinterpret_cast<std::uintptr_t>(current.sa_handler)) + "/" +
                std::to_string(current.sa_flags);
    }
    return text;
}

std::string environment_text() {
    std::size_t entries = 0U;
    for (char** entry = environ; entry != nullptr && *entry != nullptr; ++entry) {
        entries = entries + 1U;
    }
    return "environment " + std::to_string(entries);
}

std::string application_text() {
    NSApplication* const application = NSApp;
    if (application == nil) {
        return "application none";
    }
    const std::uintptr_t delegate = reinterpret_cast<std::uintptr_t>((__bridge void*)application.delegate);
    const std::uintptr_t menu = reinterpret_cast<std::uintptr_t>((__bridge void*)application.mainMenu);
    return "application policy=" + std::to_string(static_cast<long>(application.activationPolicy)) +
           " delegate=" + std::to_string(delegate) + " menu=" + std::to_string(menu) +
           " colour-space=" + std::string(parent_window != nil ? parent_window.colorSpace.localizedName.UTF8String : "-");
}

} // namespace

bool start() {
    NSApplication* const application = [NSApplication sharedApplication];
    [application setActivationPolicy:NSApplicationActivationPolicyAccessory];
    [application finishLaunching];
    parent_window = [[NSWindow alloc] initWithContentRect:NSMakeRect(40.0, 40.0, 400.0, 300.0)
                                                styleMask:NSWindowStyleMaskTitled
                                                  backing:NSBackingStoreBuffered
                                                    defer:NO];
    if (parent_window == nil) {
        return false;
    }
    [parent_window setReleasedWhenClosed:NO];
    parent_view = [[NSView alloc] initWithFrame:NSMakeRect(0.0, 0.0, 400.0, 300.0)];
    [parent_window setContentView:parent_view];
    [parent_window orderFrontRegardless];
    return true;
}

void stop() {
    [parent_window orderOut:nil];
    [parent_window setContentView:nil];
    parent_view = nil;
    parent_window = nil;
    turn();
}

GuestTestParent parent() {
    GuestTestParent result{};
    result.platform = guest_test_macos;
    result.native = (__bridge void*)parent_view;
    return result;
}

GuestTestParent make_spare_parent() {
    spare_window = [[NSWindow alloc] initWithContentRect:NSMakeRect(60.0, 60.0, 400.0, 300.0)
                                               styleMask:NSWindowStyleMaskTitled
                                                 backing:NSBackingStoreBuffered
                                                   defer:NO];
    [spare_window setReleasedWhenClosed:NO];
    NSView* const view = [[NSView alloc] initWithFrame:NSMakeRect(0.0, 0.0, 400.0, 300.0)];
    [spare_window setContentView:view];
    [spare_window orderFrontRegardless];
    GuestTestParent result{};
    result.platform = guest_test_macos;
    result.native = (__bridge void*)view;
    return result;
}

void destroy_spare_parent() {
    if (spare_window == nil) {
        return;
    }
    // The window closes and its views go with it, the guest's parent among
    // them, before any detach.
    [spare_window close];
    [spare_window setContentView:nil];
    spare_window = nil;
}

const GuestTestLoop* loop() {
    return nullptr;
}

void turn() {
    @autoreleasepool {
        // The embedder's own loop: one pass over its sources and timers in
        // the default mode, and the events waiting, never a wait.
        for (;;) {
            NSEvent* const event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                                      untilDate:[NSDate distantPast]
                                                         inMode:NSDefaultRunLoopMode
                                                        dequeue:YES];
            if (event == nil) {
                break;
            }
            [NSApp sendEvent:event];
        }
        [[NSRunLoop mainRunLoop] runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.001]];
    }
}

int child_count() {
    const int count = static_cast<int>(parent_view.subviews.count);
    return count;
}

bool child_shown() {
    if (parent_view.subviews.count == 0U) {
        return false;
    }
    NSView* const child = parent_view.subviews[0];
    const bool shown = !child.hidden && child.alphaValue > 0.5;
    return shown;
}

Citizenship citizenship() {
    Citizenship result{};
    // std-rules: allow(locale-change) reads the locale, to show that a guest leaves its host's unchanged
    const char* const locale = std::setlocale(LC_ALL, nullptr);
    result.text = signal_text() + "; " + application_text() + "; locale " +
                  std::string(locale != nullptr ? locale : "?") + "; " + environment_text();
    return result;
}

void* load(const std::string& path) {
    void* const module = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    return module;
}

void* symbol(void* const module, const char* const name) {
    void* const found = dlsym(module, name);
    return found;
}

bool unload(void* const module, const std::string& path) {
    static_cast<void>(path);
    // dyld keeps an image that registered Objective-C classes mapped; the
    // close itself must succeed.
    const bool closed = dlclose(module) == 0;
    return closed;
}

std::string foreign_class(void* const module) {
    Dl_info module_image{};
    if (dladdr(dlsym(module, "guest_test_open"), &module_image) == 0) {
        return "its image was not found";
    }
    const std::string image = module_image.dli_fname;
    unsigned int count = 0U;
    const char** const names = objc_copyClassNamesForImage(image.c_str(), &count);
    std::string foreign = count == 0U ? "it defines no Objective-C class, so none was compared" : "";
    for (unsigned int index = 0U; index < count && foreign.empty(); ++index) {
        const char* const owner = class_getImageName(objc_getClass(names[index]));
        if (owner == nullptr || image != owner) {
            foreign = std::string(names[index]) + " is the class of " + (owner != nullptr ? owner : "no image");
        }
    }
    std::free(names);
    return foreign;
}

std::string after_last_guest(void* const module) {
    static_cast<void>(module);
    return {};
}

std::uint64_t mapping_count() {
    // dyld keeps the images: no mapping count to compare.
    return 0U;
}

std::uint64_t thread_count() {
    // AppKit and libdispatch keep worker threads of their own: no stable count.
    return 0U;
}

std::uint64_t native_count() {
    std::uint64_t count = 0U;
    const int limit = getdtablesize();
    for (int descriptor = 0; descriptor < limit; ++descriptor) {
        if (fcntl(descriptor, F_GETFD) != -1) {
            count = count + 1U;
        }
    }
    return count;
}

} // namespace guest_embedder
