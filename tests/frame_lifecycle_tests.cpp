// Frame programs, stage 4: the document lifecycle
// (gui_forms/controls/hosted_document.hpp, docs/user/frame-programs.md).
// Two classes, each over every way a document's life can go:
//
//   - orphans and leaks: open, close agreed, crash, hang and Terminate,
//     reopen, a refused close in a frame's close sequence, and the frame
//     itself going away; each ends in a defined state, its buttons are the
//     state's, and no program process outlives its document;
//   - the document's log: the program's standard output and error and
//     the frame's lifecycle lines land in one file;
//   - lost work: a document that crashed after a change reopens with the
//     change offered and taken in; an agreed close leaves no copy.
//
// The programs are the raw hosted test child (crash and hang on cue) and
// gui_forms_frame_document_probe, a real GUI.Forms program with a document
// and a recovery copy. The frame going away is the `frame_crash` mode, run
// as its own process by tools/frame_crash_check.py, which then looks for
// the orphan and the copy, and runs `frame_reopen` to take the copy in.

#include "gui_forms/content/watchdog/content_watchdog.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/hosted_document.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/window.hpp"
#include "headless_host.hpp"
#include "support/test_paths.hpp"
#include "support/unique_temporary_directory.hpp"

#if defined(_WIN32)
#if !defined(WIN32_LEAN_AND_MEAN)
#define WIN32_LEAN_AND_MEAN
#endif
#if !defined(NOMINMAX)
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <signal.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace gui_forms;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    return text;
}

bool process_alive(std::uint64_t pid) {
#if defined(_WIN32)
    const HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid));
    if (process == nullptr) return false;
    const bool running = WaitForSingleObject(process, 0U) == WAIT_TIMEOUT;
    CloseHandle(process);
    return running;
#else
    return kill(static_cast<pid_t>(pid), 0) == 0 || errno != ESRCH;
#endif
}

std::uint64_t read_pid(const std::filesystem::path& path) {
    const std::string text = read_file(path);
    return text.empty() ? 0U : static_cast<std::uint64_t>(std::strtoull(text.c_str(), nullptr, 10));
}

// Every program the test started is gone within the bound.
void require_no_orphans(const std::vector<std::filesystem::path>& pid_files, const std::string& context) {
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    for (const std::filesystem::path& file : pid_files) {
        const std::uint64_t pid = read_pid(file);
        require(pid != 0U, context + ": the program wrote its ID");
        while (process_alive(pid) && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        require(!process_alive(pid), context + ": no program outlives its document");
    }
}

std::shared_ptr<Button> lifecycle_button(const HostedDocument& document, std::string_view word) {
    const std::string wanted = std::string(document.stable_id().value()) + "." + std::string(word);
    for (std::size_t index = 0U; index < document.child_count(); ++index) {
        std::shared_ptr<Control> child = document.child_at(index);
        if (child && (*child).stable_id().value() == wanted) return std::static_pointer_cast<Button>(child);
    }
    throw std::runtime_error("no lifecycle button " + wanted);
}

// The buttons a state offers: Terminate while hung, Reopen and Close once
// stopped, none while running.
void require_buttons(const HostedDocument& document, bool terminate, bool stopped, const std::string& context) {
    require((*lifecycle_button(document, "terminate")).visible.read() == terminate, context + ": Terminate");
    require((*lifecycle_button(document, "reopen")).visible.read() == stopped, context + ": Reopen");
    require((*lifecycle_button(document, "close")).visible.read() == stopped, context + ": Close");
}

struct Frame final {
    std::filesystem::path folder{};
    std::shared_ptr<Panel> root{make_control<Panel>(StableId("life.root"))};
    std::vector<std::shared_ptr<HostedDocument>> documents{};
    std::unique_ptr<Window> window{};
    std::vector<std::filesystem::path> pid_files{};

    Frame(std::filesystem::path where, std::size_t count) : folder(std::move(where)) {
        for (std::size_t index = 0U; index < count; ++index) {
            std::shared_ptr<HostedDocument> document =
                make_control<HostedDocument>(StableId("life.doc" + std::to_string(index + 1U)));
            (*document).set_requested_bounds({static_cast<double>(index) * 170.0, 0.0, 160.0, 120.0});
            (*root).add_child(document);
            documents.push_back(document);
        }
        window = std::make_unique<Window>(root, Size{360.0, 200.0});
        (*window).perform_layout();
        for (const std::shared_ptr<HostedDocument>& document : documents) {
            (*(*document).surface()).set_stale_interval(FrameInterval::zero());
            (*(*document).surface()).set_termination_grace(std::chrono::milliseconds(2000));
        }
    }

    // A document's options: the raw child in `mode`, or the probe with
    // `probe` arguments; its pid file, report and recovery copy in the
    // frame's folder.
    HostedDocumentOptions options(std::size_t index, const std::string& mode, std::vector<std::string> probe = {}) {
        HostedDocumentOptions chosen{};
        const std::string tag = "doc" + std::to_string(index + 1U) + "." + std::to_string(pid_files.size());
        const std::filesystem::path pid = folder / (tag + ".pid");
        pid_files.push_back(pid);
        if (mode == "probe") {
            chosen.executable = GUI_FORMS_FRAME_DOCUMENT_PROBE;
            chosen.arguments = {"--pid", pid.string(), "--report", report(index).string()};
            chosen.arguments.insert(chosen.arguments.end(), probe.begin(), probe.end());
            chosen.slot_bytes = 2U * 1024U * 1024U;
        } else {
            chosen.executable = GUI_FORMS_HOSTED_PROGRAM_CHILD;
            chosen.arguments = {mode, "--pid", pid.string()};
            chosen.slot_bytes = 1024U * 1024U;
        }
        chosen.kind = mode;
        chosen.recovery_path = copy(index).string();
        chosen.log_path = (folder / "lifecycle.log").string();
        chosen.stop_grace = std::chrono::milliseconds(500);
        return chosen;
    }

    std::filesystem::path report(std::size_t index) const {
        return folder / ("doc" + std::to_string(index + 1U) + ".report");
    }
    std::filesystem::path copy(std::size_t index) const {
        return folder / ("doc" + std::to_string(index + 1U) + ".recovery");
    }

    void start(std::size_t index, const std::string& mode, std::vector<std::string> probe = {}) {
        (*documents[index]).start(options(index, mode, std::move(probe)));
    }

    void turn() {
        static_cast<void>((*window).drain_posted_work());
        for (const std::shared_ptr<HostedDocument>& document : documents) {
            (*(*document).surface()).check_watchdog(FrameClock::now());
        }
        (*window).perform_layout();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }

    bool settle_status(std::size_t index, ContentSurfaceStatus wanted,
                       std::chrono::seconds bound = std::chrono::seconds(15)) {
        const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + bound;
        while (std::chrono::steady_clock::now() < deadline) {
            turn();
            if ((*documents[index]).status() == wanted) return true;
        }
        return false;
    }

    bool settle_report(std::size_t index, std::string_view line) {
        const std::chrono::steady_clock::time_point deadline =
            std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (std::chrono::steady_clock::now() < deadline) {
            turn();
            if (read_file(report(index)).find(std::string(line) + "\n") != std::string::npos) return true;
        }
        return false;
    }

    bool settle_file(const std::filesystem::path& path, bool present) {
        const std::chrono::steady_clock::time_point deadline =
            std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (std::chrono::steady_clock::now() < deadline) {
            turn();
            if (std::filesystem::exists(path) == present) return true;
        }
        return false;
    }
};

bool stopped(ContentSurfaceStatus status) {
    return status == ContentSurfaceStatus::failed || status == ContentSurfaceStatus::ended ||
           status == ContentSurfaceStatus::abandoned;
}

// Counts the recovery offers a document made, and declines when told to.
class OfferCounter final : public Component {
public:
    std::size_t offers{};
    bool decline{};
    void offered(HostedRecoveryOffer& offer) {
        ++offers;
        offer.recover = !decline;
    }
};

class CloseResult final : public Component {
public:
    std::size_t finishes{};
    bool allowed{};
    void finished(bool agreed) {
        ++finishes;
        allowed = agreed;
    }
};

void open_close_crash_hang(const std::filesystem::path& folder) {
    std::vector<std::filesystem::path> pids{};
    {
        Frame frame(folder / "matrix", 3U);
        std::filesystem::create_directories(frame.folder);
        HostedDocument& open = *frame.documents[0];
        HostedDocument& crash = *frame.documents[1];
        HostedDocument& hang = *frame.documents[2];
        frame.start(0U, "program");
        frame.start(1U, "crash_popup");
        frame.start(2U, "hang");
        require(frame.settle_status(0U, ContentSurfaceStatus::live), "open: the document runs");
        require_buttons(open, false, false, "open, live");
        // The program's output and error are in the document's log.
        const std::string log = read_file(frame.folder / "lifecycle.log");
        require(log.find("hosted child output: started") != std::string::npos, "the log holds the program's output");
        require(log.find("hosted child error: started") != std::string::npos, "the log holds the program's errors");
        require(log.find("doc1: started generation 1") != std::string::npos, "the log holds the lifecycle");
        // Close, agreed: the program exits; the document ends.
        require(open.request_close(), "open: the close query is sent");
        const std::chrono::steady_clock::time_point deadline =
            std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (!stopped(open.status()) && std::chrono::steady_clock::now() < deadline) frame.turn();
        require(stopped(open.status()), "open: an agreed close ends the program");
        require_buttons(open, false, true, "open, closed");
        // Crash: failed, with its cause, Reopen and Close.
        require(frame.settle_status(1U, ContentSurfaceStatus::failed), "crash: the document fails");
        require(!crash.failure().empty(), "crash: the cause is kept");
        require_buttons(crash, false, true, "crash");
        require(!crash.lifecycle_log().empty() && crash.lifecycle_log().back().rfind("state failed", 0U) == 0U,
                "crash: the log has the failure");
        // Hang: stale, Terminate; pressing it ends the program. The frame's
        // documents watch with the interval off (a program that publishes
        // only when asked is never stale), so the hung one is given an
        // interval once it shows; with none it could never go stale.
        require(frame.settle_status(2U, ContentSurfaceStatus::live), "hang: the document shows before it hangs");
        (*hang.surface()).set_stale_interval(std::chrono::milliseconds(100));
        require(frame.settle_status(2U, ContentSurfaceStatus::stale), "hang: the document goes stale");
        require_buttons(hang, true, false, "hang");
        require((*lifecycle_button(hang, "terminate")).perform_click(), "hang: Terminate is pressed");
        const std::chrono::steady_clock::time_point ending =
            std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while ((hang.status() == ContentSurfaceStatus::stale || hang.status() == ContentSurfaceStatus::terminating) &&
               std::chrono::steady_clock::now() < ending) {
            frame.turn();
        }
        if ((*lifecycle_button(hang, "terminate")).visible.read()) {
            std::cerr << "hang: after Terminate the status is " << static_cast<int>(hang.status()) << "; the log:";
            for (const std::string& line : hang.lifecycle_log()) {
                std::cerr << "\n  " << line;
            }
            std::cerr << '\n';
        }
        require(!(*lifecycle_button(hang, "terminate")).visible.read(), "hang: Terminate goes with the hang");
        // Reopen the crashed one as a healthy program: the next generation.
        const std::uint64_t before = crash.generation();
        HostedDocumentOptions healthy = frame.options(1U, "program");
        crash.start(std::move(healthy));
        require(crash.generation() == before + 1U, "reopen: the next generation");
        require(frame.settle_status(1U, ContentSurfaceStatus::live), "reopen: the document runs again");
        require_buttons(crash, false, false, "reopen, live");
        pids = frame.pid_files;
    }
    // The frame and its documents are gone: so are their programs.
    require_no_orphans(pids, "the matrix");
}

void recovery_after_a_crash(const std::filesystem::path& folder) {
    std::vector<std::filesystem::path> pids{};
    {
        Frame frame(folder / "recovery", 1U);
        std::filesystem::create_directories(frame.folder);
        HostedDocument& document = *frame.documents[0];
        OfferCounter counter{};
        on(document.recovery_offered(), counter, &OfferCounter::offered);
        frame.start(0U, "probe", {"--edit", "changed once", "--crash-after-copy"});
        require(frame.settle_report(0U, "edited:changed once"), "the probe changed its document");
        require(frame.settle_status(0U, ContentSurfaceStatus::failed), "the probe crashed after its copy");
        require(read_file(frame.copy(0U)) == "changed once", "the copy holds the change");
        require(counter.offers == 0U, "no copy was offered at the first start");
        // Reopen: the copy is offered and taken in.
        require((*lifecycle_button(document, "reopen")).perform_click(), "Reopen is pressed");
        require(document.generation() == 2U, "the reopened document is the next generation");
        require(counter.offers == 1U, "the copy is offered once");
        require(frame.settle_report(0U, "recovered:changed once"), "the change is recovered");
        require(frame.settle_status(0U, ContentSurfaceStatus::live), "the reopened document runs");
        // An agreed close leaves no copy.
        CloseResult result{};
        std::vector<std::shared_ptr<HostedDocument>> documents{frame.documents};
        HostedCloseSequence sequence(documents);
        on(sequence.finished(), result, &CloseResult::finished);
        sequence.begin();
        const std::chrono::steady_clock::time_point deadline =
            std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (result.finishes == 0U && std::chrono::steady_clock::now() < deadline) frame.turn();
        require(result.finishes == 1U && result.allowed, "the close sequence finishes agreed");
        require(frame.settle_file(frame.copy(0U), false), "an agreed close deletes the copy");
        // A declined copy is deleted before the program starts.
        {
            std::ofstream stale(frame.copy(0U), std::ios::binary);
            stale << "old";
        }
        counter.decline = true;
        frame.start(0U, "probe");
        require(!std::filesystem::exists(frame.copy(0U)), "a declined copy is deleted");
        require(frame.settle_report(0U, "fresh"), "the program starts clean");
        pids = frame.pid_files;
    }
    require_no_orphans(pids, "recovery");
}

void a_refused_close_stops_the_sequence(const std::filesystem::path& folder) {
    std::vector<std::filesystem::path> pids{};
    {
        Frame frame(folder / "close", 3U);
        std::filesystem::create_directories(frame.folder);
        frame.start(0U, "probe", {"--edit", "first"});
        frame.start(1U, "probe", {"--edit", "second", "--refuse-close"});
        frame.start(2U, "probe", {"--edit", "third"});
        for (std::size_t index = 0U; index < 3U; ++index) {
            require(frame.settle_status(index, ContentSurfaceStatus::live), "the documents run");
            static const char* const edits[] = {"edited:first", "edited:second", "edited:third"};
            require(frame.settle_report(index, edits[index]), "the documents changed");
        }
        CloseResult result{};
        HostedCloseSequence sequence(frame.documents);
        on(sequence.finished(), result, &CloseResult::finished);
        sequence.begin();
        const std::chrono::steady_clock::time_point deadline =
            std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (result.finishes == 0U && std::chrono::steady_clock::now() < deadline) frame.turn();
        require(result.finishes == 1U && !result.allowed, "a refusal finishes the sequence refused");
        require(frame.settle_report(0U, "close-agreed"), "the first was asked and agreed");
        require(frame.settle_report(1U, "close-refused"), "the second refused");
        require(read_file(frame.report(2U)).find("close-") == std::string::npos, "the third was never asked");
        require((*frame.documents[1]).status() == ContentSurfaceStatus::live, "the refusing document stays");
        pids = frame.pid_files;
    }
    require_no_orphans(pids, "close");
}

// The size lines of a probe's report ("size:<width>x<height>"), in order.
std::vector<std::string> size_lines(const std::string& report) {
    std::vector<std::string> lines{};
    std::size_t at = 0U;
    while (at < report.size()) {
        const std::size_t end = report.find('\n', at);
        const std::string line = report.substr(at, end == std::string::npos ? std::string::npos : end - at);
        if (line.rfind("size:", 0U) == 0U) lines.push_back(line);
        if (end == std::string::npos) break;
        at = end + 1U;
    }
    return lines;
}

// The width and height a size line names.
std::pair<long, long> size_of(const std::string& line) {
    const std::size_t cross = line.find('x');
    const long width = std::strtol(line.c_str() + 5U, nullptr, 10);
    const long height = cross == std::string::npos ? 0L : std::strtol(line.c_str() + cross + 1U, nullptr, 10);
    return {width, height};
}

// The lost or doubled resize class: after the start, a frame's resize of a
// document reaches the document's layout, once per new size. Before, the
// document took the first configure and ignored every later one, so it
// never laid out at a new size; and the frame sent the first configure
// twice. The probe reports each new size its root is laid out at.
void a_resize_reaches_the_document_once(const std::filesystem::path& folder) {
    std::vector<std::filesystem::path> pids{};
    {
        Frame frame(folder / "resize", 1U);
        std::filesystem::create_directories(frame.folder);
        frame.start(0U, "probe");
        require(frame.settle_status(0U, ContentSurfaceStatus::live), "resize: the document runs");
        require(frame.settle_report(0U, "fresh"), "resize: the program is up");
        // Its size once the start has settled: quiet for a while.
        for (int quiet = 0; quiet < 50; ++quiet) frame.turn();
        const std::vector<std::string> before = size_lines(read_file(frame.report(0U)));
        require(!before.empty(), "resize: the document laid out at its first size");
        const std::pair<long, long> first = size_of(before.back());
        // The frame grows the document by 40 by 30 units (scale 1).
        (*frame.documents[0]).set_requested_bounds({0.0, 0.0, 200.0, 150.0});
        const std::string wanted =
            "size:" + std::to_string(first.first + 40L) + "x" + std::to_string(first.second + 30L);
        require(frame.settle_report(0U, wanted), "resize: the new size reaches the document's layout");
        for (int quiet = 0; quiet < 50; ++quiet) frame.turn();
        const std::vector<std::string> after = size_lines(read_file(frame.report(0U)));
        require(after.size() == before.size() + 1U && after.back() == wanted,
                "resize: one layout at the new size, and none after it");
        pids = frame.pid_files;
    }
    require_no_orphans(pids, "resize");
}

// The silent-document class: a GUI.Forms document whose window does not
// change publishes one frame and then nothing. It must still tell the
// frame it responds, or the frame's watchdog marks it stale after the
// interval (b53: two documents that never were live at once). With the
// default stale interval, an idle probe stays live for three intervals and
// its heartbeats reach the frame. A hung program still goes stale
// (open_close_crash_hang, the raw child's `hang`).
void an_idle_document_stays_live(const std::filesystem::path& folder) {
    std::vector<std::filesystem::path> pids{};
    {
        Frame frame(folder / "idle", 1U);
        std::filesystem::create_directories(frame.folder);
        ContentSurface& surface = *(*frame.documents[0]).surface();
        surface.set_stale_interval(default_content_stale_interval);
        frame.start(0U, "probe");
        require(frame.settle_status(0U, ContentSurfaceStatus::live), "idle: the document runs");
        require(frame.settle_report(0U, "fresh"), "idle: the program is up");
        // A stale start under load is not this class: count from here.
        const ContentSurfaceStatistics before = surface.statistics();
        const std::chrono::steady_clock::time_point until =
            std::chrono::steady_clock::now() + 3 * default_content_stale_interval;
        while (std::chrono::steady_clock::now() < until) {
            frame.turn();
            require((*frame.documents[0]).status() == ContentSurfaceStatus::live,
                    "idle: an idle document stays live");
        }
        const ContentSurfaceStatistics after = surface.statistics();
        require(after.stale_transitions == before.stale_transitions, "idle: the watchdog never saw it go silent");
        // The probe publishes nothing on its own, so every heartbeat here
        // is a pong answering the frame's ping.
        require(after.heartbeats > before.heartbeats, "idle: its pongs reach the frame");
        // With the watchdog off the frame never pings, and an idle document
        // does nothing on a timer of its own: neither a heartbeat nor a
        // frame comes. The pong in flight when the watchdog stopped is let
        // through first.
        surface.set_stale_interval(FrameInterval::zero());
        const std::chrono::steady_clock::time_point drained =
            std::chrono::steady_clock::now() + default_content_stale_interval / 2;
        while (std::chrono::steady_clock::now() < drained) {
            frame.turn();
        }
        const ContentSurfaceStatistics unasked = surface.statistics();
        const std::chrono::steady_clock::time_point quiet =
            std::chrono::steady_clock::now() + 3 * default_content_stale_interval;
        while (std::chrono::steady_clock::now() < quiet) {
            frame.turn();
        }
        const ContentSurfaceStatistics later = surface.statistics();
        require(later.heartbeats == unasked.heartbeats && later.frames_published == unasked.frames_published,
                "idle: an unpinged idle document does no periodic work");
        require((*frame.documents[0]).status() == ContentSurfaceStatus::live, "idle: and stays live");
        pids = frame.pid_files;
    }
    require_no_orphans(pids, "idle");
}

// The `frame_crash` process: a frame with one probe document that changed;
// once the copy is written the frame aborts (tools/frame_crash_check.py
// then looks for the probe and the copy).
int frame_crash(const std::filesystem::path& folder) {
    Frame frame(folder, 1U);
    frame.start(0U, "probe", {"--edit", "unsaved at the crash"});
    // Exits 13 or 14 when the crash could not be set up (std::abort exits
    // 3 on Windows).
    if (!frame.settle_report(0U, "edited:unsaved at the crash")) return 13;
    if (!frame.settle_file(frame.copy(0U), true)) return 14;
    // A planned crash by SIGKILL: still a death by signal, which the frame counts as a crash, but
    // macOS writes no crash report for it and opens no crash dialog on the owner's screen.
#if !defined(_WIN32)
    static_cast<void>(::kill(::getpid(), SIGKILL));
#endif
    std::abort();
}

// The `frame_reopen` process: the next launch offers the copy.
int frame_reopen(const std::filesystem::path& folder) {
    Frame frame(folder, 1U);
    OfferCounter counter{};
    on((*frame.documents[0]).recovery_offered(), counter, &OfferCounter::offered);
    frame.start(0U, "probe");
    if (counter.offers != 1U) return 15;
    if (!frame.settle_report(0U, "recovered:unsaved at the crash")) return 16;
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc > 2 && std::string_view(argv[1]) == "frame_crash") return frame_crash(argv[2]);
        if (argc > 2 && std::string_view(argv[1]) == "frame_reopen") return frame_reopen(argv[2]);
        const std::filesystem::path folder =
            gui_forms::test_support::make_unique_temporary_directory("gui_forms_frame_lifecycle");
        open_close_crash_hang(folder);
        recovery_after_a_crash(folder);
        a_refused_close_stops_the_sequence(folder);
        a_resize_reaches_the_document_once(folder);
        an_idle_document_stays_live(folder);
        gui_forms::test_support::remove_temporary_directory(folder);
    } catch (const std::exception& error) {
        std::cerr << "frame lifecycle tests failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "frame lifecycle tests passed\n";
    return 0;
}
