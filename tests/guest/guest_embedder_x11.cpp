// The guest embedder's X11 half (guest_embedder_platform.hpp): a top-level
// window on the embedder's own connection as the parent, a poll loop with
// the guest's descriptors and timer (GuestTestLoop), dlopen modules.

#include "guest_embedder_platform.hpp"

#include <X11/Xlib.h>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <unistd.h>

#include <chrono>
#include <clocale>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

extern char** environ;

namespace guest_embedder {
namespace {

Display* display = nullptr;
::Window parent_window = 0;
::Window spare_window = 0;

struct Watched final {
    int descriptor{-1};
    GuestTestCall call{};
    void* context{};
};
std::vector<Watched> watched;
GuestTestCall timer_call = nullptr;
void* timer_context = nullptr;
std::chrono::milliseconds timer_period{};
std::chrono::steady_clock::time_point timer_due{};

int loop_watch(void* const context, const int descriptor, const GuestTestCall call, void* const call_context) {
    static_cast<void>(context);
    watched.push_back(Watched{descriptor, call, call_context});
    return 1;
}

void loop_unwatch(void* const context, const int descriptor) {
    static_cast<void>(context);
    for (std::size_t index = watched.size(); index > 0U; --index) {
        if (watched[index - 1U].descriptor == descriptor) {
            watched.erase(watched.begin() + static_cast<std::ptrdiff_t>(index - 1U));
        }
    }
}

int loop_start_timer(void* const context, const int milliseconds, const GuestTestCall call, void* const call_context) {
    static_cast<void>(context);
    timer_call = call;
    timer_context = call_context;
    timer_period = std::chrono::milliseconds(milliseconds);
    timer_due = std::chrono::steady_clock::now() + timer_period;
    return 1;
}

void loop_stop_timer(void* const context) {
    static_cast<void>(context);
    timer_call = nullptr;
    timer_context = nullptr;
}

const GuestTestLoop embedder_loop{nullptr, &loop_watch, &loop_unwatch, &loop_start_timer, &loop_stop_timer};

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

// The next pthread key the process would get: a key a module created and
// never deleted shows as a higher index.
std::string key_text() {
    pthread_key_t key{};
    if (pthread_key_create(&key, nullptr) != 0) {
        return "key ?";
    }
    pthread_key_delete(key);
    return "key " + std::to_string(static_cast<unsigned long>(key));
}

std::uint64_t count_lines(const char* const path) {
    std::FILE* const file = std::fopen(path, "r");
    if (file == nullptr) {
        return 0U;
    }
    std::uint64_t lines = 0U;
    for (int character = std::fgetc(file); character != EOF; character = std::fgetc(file)) {
        if (character == '\n') {
            lines = lines + 1U;
        }
    }
    std::fclose(file);
    return lines;
}

bool mapped(const std::string& path) {
    std::FILE* const file = std::fopen("/proc/self/maps", "r");
    if (file == nullptr) {
        return false;
    }
    std::vector<char> line(4096);
    bool found = false;
    while (std::fgets(line.data(), static_cast<int>(line.size()), file) != nullptr) {
        if (std::strstr(line.data(), path.c_str()) != nullptr) {
            found = true;
        }
    }
    std::fclose(file);
    return found;
}

} // namespace

bool start() {
    // The embedder's own connection, from the environment (the embedder is
    // the program; the guest never reads it).
    display = XOpenDisplay(nullptr);
    if (display == nullptr) {
        return false;
    }
    const int screen = DefaultScreen(display);
    parent_window = XCreateSimpleWindow(display, RootWindow(display, screen), 40, 40, 400, 300, 0, 0, 0xffffffUL);
    XSelectInput(display, parent_window, KeyPressMask | KeyReleaseMask | SubstructureNotifyMask);
    XMapWindow(display, parent_window);
    XSync(display, False);
    return true;
}

void stop() {
    if (display == nullptr) {
        return;
    }
    XDestroyWindow(display, parent_window);
    XCloseDisplay(display);
    display = nullptr;
}

GuestTestParent parent() {
    GuestTestParent result{};
    result.platform = guest_test_x11;
    result.x11_window = static_cast<std::uint64_t>(parent_window);
    result.x11_display = display;
    return result;
}

GuestTestParent make_spare_parent() {
    const int screen = DefaultScreen(display);
    spare_window = XCreateSimpleWindow(display, RootWindow(display, screen), 60, 60, 400, 300, 0, 0, 0xffffffUL);
    XMapWindow(display, spare_window);
    XSync(display, False);
    GuestTestParent result{};
    result.platform = guest_test_x11;
    result.x11_window = static_cast<std::uint64_t>(spare_window);
    result.x11_display = display;
    return result;
}

void destroy_spare_parent() {
    if (spare_window == 0) {
        return;
    }
    // The guest's window, its child, goes with it.
    XDestroyWindow(display, spare_window);
    XSync(display, False);
    spare_window = 0;
}

const GuestTestLoop* loop() {
    return &embedder_loop;
}

void turn() {
    while (XPending(display) > 0) {
        XEvent event{};
        XNextEvent(display, &event);
    }
    std::vector<pollfd> descriptors;
    for (const Watched& entry : watched) {
        descriptors.push_back(pollfd{entry.descriptor, POLLIN, 0});
    }
    static_cast<void>(poll(descriptors.data(), static_cast<nfds_t>(descriptors.size()), 0));
    // A copy: a call may unwatch.
    const std::vector<Watched> ready = watched;
    for (std::size_t index = 0U; index < descriptors.size() && index < ready.size(); ++index) {
        if ((descriptors[index].revents & POLLIN) != 0) {
            ready[index].call(ready[index].context);
        }
    }
    if (timer_call != nullptr && std::chrono::steady_clock::now() >= timer_due) {
        timer_due = std::chrono::steady_clock::now() + timer_period;
        timer_call(timer_context);
    }
}

int child_count() {
    ::Window root = 0;
    ::Window parent_of = 0;
    ::Window* children = nullptr;
    unsigned count = 0U;
    XSync(display, False);
    if (XQueryTree(display, parent_window, &root, &parent_of, &children, &count) == 0) {
        return -1;
    }
    if (children != nullptr) {
        XFree(children);
    }
    return static_cast<int>(count);
}

bool child_shown() {
    ::Window root = 0;
    ::Window parent_of = 0;
    ::Window* children = nullptr;
    unsigned count = 0U;
    XSync(display, False);
    if (XQueryTree(display, parent_window, &root, &parent_of, &children, &count) == 0 || count == 0U) {
        return false;
    }
    XWindowAttributes attributes{};
    const bool read = XGetWindowAttributes(display, children[0], &attributes) != 0;
    XFree(children);
    return read && attributes.map_state == IsViewable;
}

Citizenship citizenship() {
    Citizenship result{};
    // std-rules: allow(locale-change) reads the locale, to show that a guest leaves its host's unchanged
    const char* const locale = std::setlocale(LC_ALL, nullptr);
    result.text = signal_text() + "; locale " + std::string(locale != nullptr ? locale : "?") + "; " +
                  environment_text();
    result.unloaded = key_text();
    return result;
}

void* load(const std::string& path) {
    void* const module = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (module == nullptr) {
        std::fprintf(stderr, "guest embedder: %s\n", dlerror());
    }
    return module;
}

void* symbol(void* const module, const char* const name) {
    void* const found = dlsym(module, name);
    return found;
}

bool unload(void* const module, const std::string& path) {
    if (dlclose(module) != 0) {
        return false;
    }
    return !mapped(path);
}

std::string foreign_class(void* const module) {
    static_cast<void>(module);
    return {};
}

std::string after_last_guest(void* const module) {
    static_cast<void>(module);
    return {};
}

std::uint64_t mapping_count() {
    return count_lines("/proc/self/maps");
}

std::uint64_t thread_count() {
    DIR* const tasks = opendir("/proc/self/task");
    if (tasks == nullptr) {
        return 0U;
    }
    std::uint64_t count = 0U;
    for (dirent* entry = readdir(tasks); entry != nullptr; entry = readdir(tasks)) {
        if ((*entry).d_name[0] != '.') {
            count = count + 1U;
        }
    }
    closedir(tasks);
    return count;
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
