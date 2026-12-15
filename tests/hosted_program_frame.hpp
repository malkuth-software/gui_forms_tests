#pragma once

// The frame the frame program tests run their documents in
// (tests/hosted_program_tests.cpp, tests/hosted_program_semantics_tests.cpp):
// a window with a document, an optional sibling document and a button
// after them, and the waits and reads over it. The program is
// gui_forms_hosted_program_child (tests/hosted_program_child.cpp).

#include "gui_forms/content/hosted/hosted_content.hpp"
#include "gui_forms/content/hosted/hosted_program.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/hosted_document.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/window/window.hpp"
#include "headless_host.hpp"
#include "support/test_paths.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace hosted_program_frame {

using namespace gui_forms;

inline void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// A reproducible byte string (xorshift), `length` long.
inline std::vector<std::byte> noise(std::uint32_t seed, std::size_t length) {
    std::uint32_t state = seed | 1U;
    std::vector<std::byte> bytes(length);
    for (std::size_t index = 0U; index < length; ++index) {
        state ^= state << 13U;
        state ^= state >> 17U;
        state ^= state << 5U;
        bytes[index] = static_cast<std::byte>(state & 0xFFU);
    }
    return bytes;
}

struct Frame final {
    std::shared_ptr<Panel> root;
    std::shared_ptr<HostedDocument> document;
    std::shared_ptr<HostedDocument> sibling;
    std::shared_ptr<Button> after;
    std::unique_ptr<Window> window;
};

inline HostedDocumentOptions program_options(const std::string& mode, const std::vector<std::string>& extra = {}) {
    HostedDocumentOptions options{};
    options.executable = GUI_FORMS_HOSTED_PROGRAM_CHILD;
    options.arguments = {mode};
    options.arguments.insert(options.arguments.end(), extra.begin(), extra.end());
    options.slot_bytes = 1024U * 1024U;
    options.stop_grace = std::chrono::milliseconds(200);
    return options;
}

// A window with one document, a sibling document that runs `program`, and
// a button after them (the focus's next stop).
inline Frame open_frame(const char* id, const std::string& mode, const std::vector<std::string>& extra = {},
                 bool with_sibling = true) {
    Frame frame;
    const std::string prefix(id);
    frame.root = make_control<Panel>(StableId(prefix + ".root"));
    frame.document = make_control<HostedDocument>(StableId(prefix + ".doc1"));
    (*frame.document).set_requested_bounds({0.0, 0.0, 160.0, 120.0});
    (*frame.root).add_child(frame.document);
    if (with_sibling) {
        frame.sibling = make_control<HostedDocument>(StableId(prefix + ".doc2"));
        (*frame.sibling).set_requested_bounds({170.0, 0.0, 120.0, 90.0});
        (*frame.root).add_child(frame.sibling);
    }
    frame.after = make_control<Button>(StableId(prefix + ".after"), "After");
    (*frame.after).set_requested_bounds({0.0, 130.0, 80.0, 24.0});
    (*frame.root).add_child(frame.after);
    frame.window = std::make_unique<Window>(frame.root, Size{320.0, 200.0});
    (*frame.window).perform_layout();
    (*(*frame.document).surface()).set_stale_interval(FrameInterval::zero());
    (*(*frame.document).surface()).set_termination_grace(std::chrono::milliseconds(2000));
    (*frame.document).start(program_options(mode, extra));
    if (frame.sibling) {
        (*(*frame.sibling).surface()).set_stale_interval(FrameInterval::zero());
        (*(*frame.sibling).surface()).set_termination_grace(std::chrono::milliseconds(2000));
        (*frame.sibling).start(program_options("program"));
    }
    return frame;
}

template <typename Condition>
inline bool settle(Frame& frame, Condition done, std::chrono::milliseconds bound = std::chrono::milliseconds(8000)) {
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + bound;
    while (std::chrono::steady_clock::now() < deadline) {
        static_cast<void>((*frame.window).drain_posted_work());
        (*(*frame.document).surface()).check_watchdog(FrameClock::now());
        if (frame.sibling) (*(*frame.sibling).surface()).check_watchdog(FrameClock::now());
        if (done(frame)) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}

struct DocumentIs final {
    ContentSurfaceStatus wanted{};
    bool operator()(const Frame& frame) const { return (*frame.document).status() == wanted; }
};

struct SiblingIs final {
    ContentSurfaceStatus wanted{};
    bool operator()(const Frame& frame) const { return (*frame.sibling).status() == wanted; }
};

struct LogHas final {
    std::string wanted{};
    bool operator()(const Frame& frame) const {
        const std::string& log = (*(*frame.document).surface()).content_semantics().text;
        return (" " + log + " ").find(" " + wanted + " ") != std::string::npos;
    }
};

struct LayersOpen final {
    std::size_t wanted{};
    bool operator()(const Frame& frame) const { return (*frame.document).layers().size() == wanted; }
};

inline std::size_t count_token(const std::string& log, const std::string& token) {
    const std::string padded = " " + log + " ";
    const std::string needle = " " + token + " ";
    std::size_t count = 0U;
    std::size_t at = padded.find(needle);
    while (at != std::string::npos) {
        ++count;
        at = padded.find(needle, at + 1U);
    }
    return count;
}

// A document that will not run again without a restart: ended, failed or
// abandoned.
inline bool stopped(ContentSurfaceStatus status) {
    return status == ContentSurfaceStatus::ended || status == ContentSurfaceStatus::failed ||
           status == ContentSurfaceStatus::abandoned;
}

// Both documents stopped. A document that failed stays failed, so waiting
// for `ended` alone spent the whole bound on every crashed or broken program.
struct AllStopped final {
    bool operator()(const Frame& frame) const {
        return stopped((*frame.document).status()) && (!frame.sibling || stopped((*frame.sibling).status()));
    }
};

inline void finish(Frame& frame) {
    (*frame.document).terminate();
    if (frame.sibling) (*frame.sibling).terminate();
    static_cast<void>(settle(frame, AllStopped{}, std::chrono::milliseconds(4000)));
}

} // namespace hosted_program_frame
