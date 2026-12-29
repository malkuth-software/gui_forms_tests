// A refused ManagedThread start fails one sub-surface, visibly, and nothing
// else (GUI.Forms src/core/content/execution/managed_run.hpp). A program of
// its own: its one case fills the ManagedThread range, so every slot must be
// free by construction, which holds only before any other run of the
// process.

#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/drawing_surface.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/event/subscription_token/subscription_token.hpp"
#include "gui_forms/live_surface/surface/live_surface.hpp"
#include "gui_forms/live_surface/types/live_surface_types.hpp"
#include "gui_forms/surface_root/sub_surface/sub_surface.hpp"
#include "gui_forms/surface_root/sub_surface/sub_surface_host.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/window/window.hpp"
#include "headless_host.hpp"
#include "support/fill_raster.hpp"

#include <stxlib/clocks.hpp>
#include <stxlib/managed_thread.hpp>
#include <stxlib/threads.hpp>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace gui_forms;
using gui_forms::test_support::FillRaster;

// Throws on failure, so the check runs in every build type; main reports it.
void require(const bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

class SolidContent final : public SubSurfaceContent {
public:
    explicit SolidContent(Color color) : color_(color) {}
    Control::Ptr build_root() override {
        std::shared_ptr<DrawingSurface> surface = std::make_shared<DrawingSurface>(StableId("full.solid"));
        (*surface).background = color_;
        return surface;
    }

private:
    Color color_{};
};

struct NoticeLog final {
    std::vector<SubSurfaceStopped> stopped;
};

class RecordStopped final {
public:
    explicit RecordStopped(std::shared_ptr<NoticeLog> log) : log_(std::move(log)) {}
    void operator()(const SubSurfaceStopped& stopped) const { (*log_).stopped.push_back(stopped); }

private:
    std::shared_ptr<NoticeLog> log_;
};

constexpr std::chrono::seconds wait_limit{10};

[[nodiscard]] bool drain_until_stopped(Window& window, const NoticeLog& log, const std::size_t stopped) {
    const std::chrono::steady_clock::time_point limit = std::chrono::steady_clock::now() + wait_limit;
    while (std::chrono::steady_clock::now() < limit) {
        static_cast<void>(window.drain_posted_work());
        if (log.stopped.size() >= stopped) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

[[nodiscard]] bool wait_for_content_tag(const LiveSurface& surface, const std::uint64_t tag) {
    const std::chrono::steady_clock::time_point limit = std::chrono::steady_clock::now() + wait_limit;
    while (std::chrono::steady_clock::now() < limit) {
        const LiveSurfaceSnapshot snapshot = surface.snapshot();
        if (snapshot.has_frame && !snapshot.carries_previous_frame && snapshot.content_tag >= tag) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

// Holds its ManagedThread slot until it is condemned (an STXlib sleep is a
// safe point, so the condemn kills it there).
void holds_its_slot(const stxlib::StopSignal& stop, void* const context) noexcept {
    static_cast<void>(stop);
    static_cast<void>(context);
    for (;;) stxlib::sleep_for(stxlib::Duration::milliseconds(1000));
}

// The class: with every slot held by the test's own runs, a new sub-surface
// ends failed with a sentence that names the slot count, the host tells
// stopped(failed) once, nothing escapes the window's layout (a sibling is
// arranged, a second layout passes), and once the slots are let go new
// content starts and publishes.
void a_full_range_fails_a_sub_surface_visibly() {
    const std::uint32_t count = stxlib::default_managed_thread_configuration().slot_count;
    std::vector<std::unique_ptr<stxlib::ManagedThread>> held;
    for (std::uint32_t index = 0; index < count; ++index) {
        std::unique_ptr<stxlib::ManagedThread> thread = std::make_unique<stxlib::ManagedThread>();
        const bool started = (*thread).start(&holds_its_slot, nullptr, stxlib::ManagedThreadBudget{}).succeeded();
        require(started, "the test holds every ManagedThread slot");
        held.push_back(std::move(thread));
    }

    std::shared_ptr<Panel> root = std::make_shared<Panel>(StableId("full.root"));
    std::shared_ptr<SubSurfaceHost> host = std::make_shared<SubSurfaceHost>(StableId("full.host"));
    (*host).set_requested_bounds(Rect{10.0, 10.0, 40.0, 20.0});
    std::shared_ptr<Panel> sibling = std::make_shared<Panel>(StableId("full.sibling"));
    (*sibling).set_requested_bounds(Rect{60.0, 10.0, 30.0, 20.0});
    std::shared_ptr<NoticeLog> log = std::make_shared<NoticeLog>();
    SubscriptionToken stopped = (*host).stopped().subscribe(RecordStopped(log));
    (*host).set_content(std::make_unique<SolidContent>(Color::rgba(200, 20, 30)), true);
    (*root).add_child(host);
    (*root).add_child(sibling);
    FillRaster raster;
    Window window(root, Size{200.0, 100.0});
    window.set_framebuffer_painter(&raster);
    try {
        window.flush();
    } catch (const std::exception& error) {
        require(false, std::string("a refused start escaped the layout: ") + error.what());
    }
    require((*sibling).committed_arranged_bounds() == Rect{60.0, 10.0, 30.0, 20.0}, "the sibling is arranged");
    require(drain_until_stopped(window, *log, 1U), "the refused sub-surface raises stopped");
    require((*log).stopped[0].state() == SubSurfaceState::failed, "the refused sub-surface is failed");
    const std::string number = "(" + std::to_string(count) + ")";
    require((*log).stopped[0].failure().find("as many ManagedThread runs as it can") != std::string::npos &&
                (*log).stopped[0].failure().find(number) != std::string::npos,
            "the failure says the program runs as many as it can, with the number: " + (*log).stopped[0].failure());
    (*host).invalidate(Dirty::arrange);
    window.flush();
    static_cast<void>(window.drain_posted_work());
    require((*log).stopped.size() == 1U, "the refusal is told once");

    for (const std::unique_ptr<stxlib::ManagedThread>& thread : held) (*thread).condemn();
    for (const std::unique_ptr<stxlib::ManagedThread>& thread : held) (*thread).await_end();
    held.clear();

    // The window goes on: new content starts in the freed range.
    (*host).set_content(std::make_unique<SolidContent>(Color::rgba(10, 180, 40)), true);
    window.flush();
    const std::shared_ptr<LiveSurface> surface = (*host).live_surface();
    require(static_cast<bool>(surface), "new content starts once the slots are free");
    require(wait_for_content_tag(*surface, (*host).content_epoch()), "the new content publishes");
    static_cast<void>((*root).remove_child((*host).runtime_id()));
    require(!(*host).started(), "leaving the window stops the new content");
}

} // namespace

int main() {
    try {
        // The only case: the range is wholly free only before any run.
        a_full_range_fails_a_sub_surface_visibly();
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "gui_forms_sub_surface_full_range_tests: %s\n", error.what());
        return 1;
    }
}
