// The frame lifecycle tests' document program
// (gui_forms_frame_lifecycle_tests, tools/frame_crash_check.py): a real
// GUI.Forms program under Application::run, run by a frame as a document.
// Its document is one line of text; its recovery copy is that text
// (hosted_document_state.hpp). Arguments, in any order:
//
//   --pid <file>        writes the process's ID to <file> first
//   --report <file>     appends what happened to <file>, one word a line:
//                       "fresh", "recovered:<text>", "edited:<text>",
//                       "close-refused", "close-agreed", and
//                       "size:<width>x<height>" each time its root is laid
//                       out at a new size (logical units, rounded)
//   --edit <text>       once its window is up (and no copy was offered),
//                       sets the document to <text>, unsaved
//   --crash-after-copy  with --edit: crashes once its recovery copy is on
//                       disk (so a reopen finds it)
//   --refuse-close      refuses to close while unsaved (its save question,
//                       answered Cancel)

#include "gui_forms/application.hpp"
#include "gui_forms/basic_controls.hpp"
#include "gui_forms/content/hosted/hosted_document_state.hpp"
#include "gui_forms/control.hpp"
#include "gui_forms/timer/timer/timer.hpp"

#if defined(_WIN32)
#if !defined(WIN32_LEAN_AND_MEAN)
#define WIN32_LEAN_AND_MEAN
#endif
#if !defined(NOMINMAX)
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <signal.h>
#include <unistd.h>
#endif

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

using namespace gui_forms;

namespace {

struct Settings final {
    std::string pid_file{};
    std::string report_file{};
    std::string edit{};
    bool crash_after_copy{};
    bool refuse_close{};
};

Settings& settings() {
    static Settings values{};
    return values;
}

void report(const std::string& line) {
    if (settings().report_file.empty()) return;
    std::ofstream file(settings().report_file, std::ios::binary | std::ios::app);
    file << line << '\n';
}

// The root: reports each new size it is laid out at, so a frame's resize
// is seen reaching the document's layout, and how often.
class SizeReport final : public Panel {
public:
    explicit SizeReport(StableId stable_id) : Panel(std::move(stable_id)) {}

    void arrange(Rect final_bounds) override {
        Panel::arrange(final_bounds);
        const long width = std::lround(final_bounds.width);
        const long height = std::lround(final_bounds.height);
        if (width == width_ && height == height_) return;
        width_ = width;
        height_ = height;
        report("size:" + std::to_string(width) + "x" + std::to_string(height));
    }

private:
    long width_{-1};
    long height_{-1};
};

// The document: its text, its recovery copy and the crash timer.
class Probe final : public Component {
public:
    std::string text{};
    bool recovered{};
    std::unique_ptr<Timer> timer{};

    void tick() {
        if (!settings().crash_after_copy || recovered) return;
        const std::string path = hosted_document_recovery_path();
        std::error_code error{};
        if (!path.empty() && std::filesystem::exists(path, error)) {
            report("crashing");
            // A planned crash by SIGKILL: still a death by signal, which the frame counts as a crash, but
            // macOS writes no crash report for it and opens no crash dialog on the owner's screen.
#if !defined(_WIN32)
            static_cast<void>(::kill(::getpid(), SIGKILL));
#endif
            std::abort();
        }
    }
};

Probe& probe() {
    static Probe document{};
    return document;
}

void write_copy(void* context, std::string& contents) {
    contents = (*static_cast<Probe*>(context)).text;
}

struct OnReady final {
    void operator()(Window& window, ApplicationWindowHandle) const {
        Probe& document = probe();
        set_hosted_recovery_writer(&write_copy, &document);
        std::string copy{};
        if (read_hosted_recovery(copy)) {
            document.text = copy;
            document.recovered = true;
            report("recovered:" + copy);
            // Taken in: unsaved until saved, so the copy stays current.
            note_hosted_document_change();
        } else if (!settings().edit.empty()) {
            document.text = settings().edit;
            report("edited:" + document.text);
            note_hosted_document_change();
        } else {
            report("fresh");
        }
        document.timer = std::make_unique<Timer>(window, std::chrono::milliseconds(20));
        on((*document.timer).tick(), document, &Probe::tick);
        (*document.timer).start();
    }
};

struct OnClosing final {
    void operator()(HostCloseRequest& request) const {
        if (settings().refuse_close && hosted_document_unsaved()) {
            request.cancel = true;
            report("close-refused");
            return;
        }
        report("close-agreed");
    }
};

// The timer goes with the window.
struct OnClosed final {
    void operator()() const { probe().timer.reset(); }
};

void write_pid(const std::string& path) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
#if defined(_WIN32)
    file << static_cast<unsigned long>(GetCurrentProcessId());
#else
    file << static_cast<long>(getpid());
#endif
}

} // namespace

int main(int argc, char** argv) {
    Settings& chosen = settings();
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument(argv[index]);
        const bool valued = index + 1 < argc;
        if (argument == "--pid" && valued) chosen.pid_file = argv[++index];
        else if (argument == "--report" && valued) chosen.report_file = argv[++index];
        else if (argument == "--edit" && valued) chosen.edit = argv[++index];
        else if (argument == "--crash-after-copy") chosen.crash_after_copy = true;
        else if (argument == "--refuse-close") chosen.refuse_close = true;
    }
    if (!chosen.pid_file.empty()) write_pid(chosen.pid_file);
    ApplicationCreateResult created = Application::create(ApplicationConfig{});
    if (!created) return 1;
    Application& application = *created.application;
    ApplicationWindowOptions options{};
    options.title = "Frame document probe";
    options.initial_size = {240.0, 160.0};
    options.ready = OnReady{};
    options.closing = OnClosing{};
    options.closed = OnClosed{};
    const std::shared_ptr<SizeReport> root = make_control<SizeReport>(StableId("probe.root"));
    const std::shared_ptr<Button> button = make_control<Button>(StableId("probe.button"), "Probe");
    (*button).set_requested_bounds(Rect{20.0, 20.0, 120.0, 32.0});
    (*root).add_child(button);
    const ApplicationResult result =
        application.run(std::make_unique<Window>(root, Size{240.0, 160.0}), std::move(options));
    const int code = result.accepted() ? 0 : 1;
    return code;
}
