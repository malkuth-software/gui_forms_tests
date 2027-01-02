// The window manager's turn against its host (docs/user/the-window-loop.md,
// "Draw and present"; src/host/surface/manager/surface_manager.cpp,
// Runtime::step). The class these tests hunt: a window manager that paints
// frames its host cannot take, or acknowledges a frame before its host
// takes it. Each test drives the manager over a test host whose present
// returns presented, failed, or pending until the test posts the presented
// record, and each has a negative control that shows the test can see the
// fault it looks for:
//   1. one paint per frame taken (control: a host that reports itself free
//      while it still holds the frame);
//   2. the receipt follows the take (control: a failed present);
//   3. animation timers advance once per frame taken (control: a host that
//      takes every frame at once);
//   4. no stall while a frame is in flight, and recovery after the surface
//      is given up and back (control: a window with no wake, which only
//      the watchdog ends);
//   5. scroll moves reach the host instead of the moved area as rectangles
//      (control: host scroll off).
//   6. a present carries as many rectangles as the program's present
//      limit allows (control: the default limit unites them at 32).
//   7. a host that shows the window's raster (presents_from_raster) ends
//      with the same screen as one that is handed the composed surface,
//      through paints and a scroll with moves, and is never handed the
//      surface meanwhile (control: a cursor the manager draws over the
//      window makes it compose, and the screen holds the cursor).
// The page half's starting visibility is web_host_rules_tests'.

#include "src/host/surface/manager/surface_manager_internal.hpp"
#include "gui_forms/animation/animation_timer/animation_timer.hpp"
#include "gui_forms/canvas.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "support/test_paths.hpp"
#include "src/render/skia/executor/sealed_pages.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace gui_forms;
using namespace gui_forms::host;
using namespace gui_forms::host::surface_detail;
using namespace std::chrono_literals;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

// What the test host's present does.
enum class PresentMode : std::uint8_t {
    // The host takes the surface at once (a framebuffer, Haiku).
    presented,
    // The host reads it later and the test posts the presented record (the
    // browser).
    pending,
    // The present fails; nothing is shown.
    failed,
    // The negative control of test 1: the host still holds the frame until
    // the test posts presented, but reports it taken at once.
    free_while_pending,
};

// The surface in memory: each present is recorded with its moves.
class TestHost final : public SurfaceHost {
public:
    [[nodiscard]] HostCapabilities capabilities() const override {
        return {HostCapabilities::current_protocol_version, "test-surface",
                HostCapability::lifecycle | HostCapability::scale_notifications | HostCapability::monitor_geometry |
                    HostCapability::occlusion | HostCapability::scheduled_wake | HostCapability::pointer_input |
                    HostCapability::keyboard_input | HostCapability::text_composition |
                    HostCapability::pointer_capture | HostCapability::cursor | HostCapability::clipboard |
                    HostCapability::dialogs | HostCapability::runtime_windows | HostCapability::window_frames |
                    HostCapability::screen_pointer | HostCapability::window_at_point |
                    HostCapability::window_ordering | HostCapability::transparent_windows |
                    HostCapability::compositor_notifications | HostCapability::transient_surfaces,
                pc_key_map()};
    }
    [[nodiscard]] bool draws_cursor() const noexcept override { return host_cursor; }
    [[nodiscard]] bool presents_from_raster() const noexcept override { return from_raster; }
    SurfacePresentResult present_from(const SurfaceView& source, std::span<const SurfaceDeviceRect> damage,
                                      std::span<const SurfaceMove> moves) override {
        ++raster_presents;
        show(source.pixels, source.row_bytes, source.width, source.height, damage, moves);
        const SurfacePresentResult result = record(damage, moves);
        return result;
    }
    [[nodiscard]] std::string_view monitor_id() const noexcept override { return "test-surface"; }
    [[nodiscard]] std::filesystem::path fonts_directory() const override {
        return std::filesystem::path(GUI_FORMS_TEST_FONT_DIR);
    }
    [[nodiscard]] gui_forms::detail::SealedPageFunctions sealed_pages() const noexcept override {
#if defined(_WIN32)
        const gui_forms::detail::SealedPageFunctions pages = windows_sealed_pages();
#else
        const gui_forms::detail::SealedPageFunctions pages = posix_sealed_pages();
#endif
        return pages;
    }
    SurfaceHostStart start() override {
        SurfaceHostStart start{};
        start.extent = Size{400.0, 300.0};
        start.scale = 1.0;
        return start;
    }
    [[nodiscard]] SurfaceInputQueue& input() noexcept override { return queue; }
    SurfaceView acquire_surface(std::uint32_t width, std::uint32_t height) override {
        ++acquires;
        this->width = width;
        this->height = height;
        pixels.assign(static_cast<std::size_t>(width) * height * 4U, 0U);
        SurfaceView view{};
        view.pixels = pixels.data();
        view.row_bytes = static_cast<std::size_t>(width) * 4U;
        view.width = width;
        view.height = height;
        return view;
    }
    SurfacePresentResult present(std::span<const SurfaceDeviceRect> damage,
                                 std::span<const SurfaceMove> moves) override {
        ++surface_presents;
        show(pixels.data(), static_cast<std::size_t>(width) * 4U, width, height, damage, moves);
        const SurfacePresentResult result = record(damage, moves);
        return result;
    }
    // What a screen shows: the moves applied to what it showed, then the
    // damaged rectangles copied from what the present names.
    void show(const std::uint8_t* from, std::size_t row_bytes, std::uint32_t source_width, std::uint32_t source_height,
              std::span<const SurfaceDeviceRect> damage, std::span<const SurfaceMove> moves) {
        const std::size_t screen_row = static_cast<std::size_t>(source_width) * 4U;
        if (screen.size() != screen_row * source_height) {
            screen.assign(screen_row * source_height, 0U);
            screen_width = source_width;
        }
        for (const SurfaceMove& move : moves) {
            const std::int32_t rows = move.source.bottom - move.source.top;
            const std::size_t bytes = static_cast<std::size_t>(move.source.right - move.source.left) * 4U;
            std::vector<std::uint8_t> held(bytes * static_cast<std::size_t>(rows));
            for (std::int32_t row = 0; row < rows; ++row) {
                std::memcpy(held.data() + static_cast<std::size_t>(row) * bytes,
                            screen.data() + static_cast<std::size_t>(move.source.top + row) * screen_row +
                                static_cast<std::size_t>(move.source.left) * 4U,
                            bytes);
            }
            for (std::int32_t row = 0; row < rows; ++row) {
                std::memcpy(screen.data() + static_cast<std::size_t>(move.source.top + move.dy + row) * screen_row +
                                static_cast<std::size_t>(move.source.left + move.dx) * 4U,
                            held.data() + static_cast<std::size_t>(row) * bytes, bytes);
            }
        }
        for (const SurfaceDeviceRect& rect : damage) {
            for (std::int32_t row = rect.top; row < rect.bottom; ++row) {
                std::memcpy(screen.data() + static_cast<std::size_t>(row) * screen_row + static_cast<std::size_t>(rect.left) * 4U,
                            from + static_cast<std::size_t>(row) * row_bytes + static_cast<std::size_t>(rect.left) * 4U,
                            static_cast<std::size_t>(rect.right - rect.left) * 4U);
            }
        }
    }
    SurfacePresentResult record(std::span<const SurfaceDeviceRect> damage, std::span<const SurfaceMove> moves) {
        ++presents;
        last_damage.assign(damage.begin(), damage.end());
        last_moves.assign(moves.begin(), moves.end());
        if (!moves.empty()) {
            moved_damage.assign(damage.begin(), damage.end());
            moved_moves.assign(moves.begin(), moves.end());
        }
        SurfacePresentResult result = SurfacePresentResult::presented;
        switch (mode) {
        case PresentMode::presented:
            ++taken;
            break;
        case PresentMode::pending:
            result = SurfacePresentResult::pending;
            break;
        case PresentMode::failed:
            result = SurfacePresentResult::failed;
            break;
        case PresentMode::free_while_pending:
        default:
            break;
        }
        return result;
    }
    void want_frames(bool) override {}
    [[nodiscard]] presentation::PresentPolicy presentation_policy() const override { return policy; }
    void set_title(std::string_view) override {}
    void set_cursor(CursorKind) override {}
    void pointer_capture(bool) override {}
    void write_clipboard(std::string_view) override {}
    void place_text_input(Rect, bool) override {}
    void toggle_full_screen() override {}
    HostServiceStatus start_dialog(const HostDialogRequest&, std::uint64_t) override {
        return {HostServiceError::unsupported};
    }

    SurfaceInputQueue queue;
    std::vector<std::uint8_t> pixels;
    std::uint32_t width{};
    std::uint32_t height{};
    // What the screen shows after each present (show), and how presents
    // reached it.
    std::vector<std::uint8_t> screen;
    std::uint32_t screen_width{};
    bool from_raster{false};
    bool host_cursor{true};
    std::uint64_t raster_presents{};
    std::uint64_t surface_presents{};
    std::uint64_t acquires{};
    std::vector<SurfaceDeviceRect> last_damage;
    std::vector<SurfaceMove> last_moves;
    // The last present that carried moves: its rectangles and moves.
    std::vector<SurfaceDeviceRect> moved_damage;
    std::vector<SurfaceMove> moved_moves;
    PresentMode mode{PresentMode::presented};
    presentation::PresentPolicy policy{};
    std::uint64_t presents{};
    // Frames the host took: at once (presented) or by a posted record.
    std::uint64_t taken{};
};

// A control that counts its paints and can carry a paint-gated timer.
// Counts its paints. Each paint draws its count, so a mark is a change:
// a retained window records a marked control and damages it only where the
// recording draws differently, and a probe that drew nothing would damage
// nothing, leaving nothing to present.
class PaintProbe final : public Control {
public:
    explicit PaintProbe(StableId id) : Control(std::move(id)) {}

    void on_paint(Painter& painter, Rect) override {
        ++paints;
        timer.note_painted();
        const std::uint8_t shade = static_cast<std::uint8_t>((paints * 53) % 256);
        painter.fill_rect(client_rectangle(), Color::rgba(shade, 90, 160));
    }

    AnimationTimer timer;
    int paints{};
    int ticks{};
};

// The probe's timer tick: counts and damages the probe.
struct ProbeTick final {
    PaintProbe* probe;
    AnimationTickResult operator()(FrameTime) const {
        ++(*probe).ticks;
        (*probe).invalidate(Dirty::paint);
        return AnimationTickResult::damaged;
    }
};

// A UI timer's callback: counts and damages the probe.
struct UiTimerFired final {
    PaintProbe* probe;
    int* fired;
    void operator()(FrameTime) const {
        ++(*fired);
        (*probe).invalidate(Dirty::paint);
    }
};

// Wakes the queue once after `delay`, unless cancelled first: a stalled
// turn ends at the latest then.
struct Watchdog final {
    SurfaceInputQueue* queue;
    std::chrono::milliseconds delay;
    std::atomic<bool>* cancelled;
    void operator()() const {
        const std::chrono::steady_clock::time_point until = std::chrono::steady_clock::now() + delay;
        while (std::chrono::steady_clock::now() < until) {
            if ((*cancelled).load()) return;
            std::this_thread::sleep_for(1ms);
        }
        (*queue).wake();
    }
};

// One run on the test host whose primary window is `root`: four probes in
// a row, an optional canvas for scroll copies, and `cells` small probes in
// two rows near the bottom, far enough apart that their damage stays
// separate rectangles.
struct Harness final {
    std::shared_ptr<Panel> root;
    std::vector<std::shared_ptr<PaintProbe>> probes;
    std::vector<std::shared_ptr<PaintProbe>> cells;
    std::shared_ptr<RasterCanvas> canvas;
    TestHost host;
    std::shared_ptr<gui_forms::detail::BundledFontSet> fonts;
    std::unique_ptr<Runtime> runtime;

    Harness(PresentMode mode, bool with_canvas = false, bool host_scroll = false, std::size_t cell_count = 0U,
            bool from_raster = false, bool host_cursor = true) {
        host.policy.host_scroll = host_scroll;
        host.from_raster = from_raster;
        host.host_cursor = host_cursor;
        root = make_control<Panel>(StableId("loop.root"));
        (*root).set_background(Color::rgba(240, 240, 240));
        for (int index = 0; index < 4; ++index) {
            const std::shared_ptr<PaintProbe> probe =
                make_control<PaintProbe>(StableId("loop.probe." + std::to_string(index)));
            (*probe).set_bounds({10.0 + 60.0 * index, 10.0, 40.0, 20.0});
            (*root).add_child(probe);
            probes.push_back(probe);
        }
        if (with_canvas) {
            canvas = make_control<RasterCanvas>(StableId("loop.canvas"));
            (*canvas).bitmap = pattern_bitmap();
            (*canvas).canvas_background = Color::rgba(23, 37, 51);
            (*canvas).transparency_grid = false;
            (*canvas).set_requested_bounds(Rect{10.0, 50.0, 280.0, 180.0});
            (*root).add_child(canvas);
        }
        for (std::size_t index = 0U; index < cell_count; ++index) {
            const std::shared_ptr<PaintProbe> cell =
                make_control<PaintProbe>(StableId("loop.cell." + std::to_string(index)));
            const double column = static_cast<double>(index % 24U);
            const double row = static_cast<double>(index / 24U);
            (*cell).set_bounds({10.0 + 14.0 * column, 240.0 + 20.0 * row, 4.0, 4.0});
            (*root).add_child(cell);
            cells.push_back(cell);
        }
        fonts = gui_forms::detail::shared_bundled_font_set(host.fonts_directory(), host.sealed_pages());
        runtime = std::make_unique<Runtime>(host, fonts);
        (*runtime).windowing = std::make_unique<SurfaceWindowing>(*runtime);
        SurfaceApplicationWindow entry;
        entry.stable_id = "loop";
        entry.options.title = "loop";
        entry.options.initial_size = Size{400.0, 300.0};
        entry.options.minimum_size = Size{120.0, 80.0};
        entry.options.print_metrics_on_close = false;
        entry.model = std::make_unique<Window>(root, Size{400.0, 300.0});
        const HostWindowAdmission admission = (*(*runtime).windowing).open(std::move(entry), false);
        require(admission.status.accepted(), "the primary window opens");
        (*(*runtime).windowing).mark_started();
        for (std::size_t index = 0U; index < (*runtime).windows.size(); ++index) (*(*runtime).windows[index]).ready();
        // The first frame goes out with the host taking everything, so each
        // test starts from a shown window and an idle surface.
        settle();
        host.mode = mode;
    }
    ~Harness() {
        if (runtime) (*(*runtime).windowing).shutdown();
        runtime.reset();
    }
    Harness(const Harness&) = delete;
    Harness& operator=(const Harness&) = delete;

    static std::shared_ptr<gui_drawing::Bitmap> pattern_bitmap() {
        constexpr int width = 640;
        constexpr int height = 480;
        const std::shared_ptr<gui_drawing::Bitmap> bitmap = std::make_shared<gui_drawing::Bitmap>(width, height);
        gui_drawing::BitmapEditView edit = (*bitmap).begin_edit({0, 0, width, height});
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                std::byte* pixel = edit.writable_data + y * edit.row_bytes + x * 4;
                pixel[0] = std::byte(static_cast<unsigned>(x % 251));
                pixel[1] = std::byte(static_cast<unsigned>(y % 241));
                pixel[2] = std::byte(static_cast<unsigned>((x + 2 * y) % 239));
                pixel[3] = std::byte{255};
            }
        }
        static_cast<void>((*bitmap).commit_edit(edit.token));
        return bitmap;
    }

    // One woken turn.
    void turn() {
        host.queue.wake();
        (*runtime).step();
        (*runtime).reclaim();
    }
    void settle() {
        for (int index = 0; index < 4; ++index) turn();
    }
    // The host takes the frame it holds: the presented record, and a turn.
    void take() {
        SurfaceInputRecord record;
        record.kind = SurfaceInputKind::presented;
        static_cast<void>(host.queue.post(record));
        ++host.taken;
        turn();
    }
    void post_activation(bool active) {
        SurfaceInputRecord record;
        record.kind = SurfaceInputKind::activation;
        record.down = active;
        static_cast<void>(host.queue.post(record));
        turn();
    }
    [[nodiscard]] Window& model() const { return *(*(*runtime).windows[0]).entry.model; }
    [[nodiscard]] PaintProbe& probe(std::size_t index) const { return *probes[index]; }
};

// 1. One paint per frame taken: while the host holds a frame, three changes
//    paint nothing; the frame's take paints once, over all three.
void test_one_paint_per_frame_taken() {
    Harness harness(PresentMode::pending);
    harness.probe(0).invalidate(Dirty::paint);
    harness.turn();
    require(harness.probe(0).paints >= 1, "a change paints while the surface is free");
    const std::uint64_t presents = harness.host.presents;
    const std::array<int, 3> before{harness.probe(1).paints, harness.probe(2).paints, harness.probe(3).paints};
    for (std::size_t index = 1U; index <= 3U; ++index) {
        harness.probe(index).invalidate(Dirty::paint);
        harness.turn();
        harness.turn();
    }
    for (std::size_t index = 1U; index <= 3U; ++index)
        require(harness.probe(index).paints == before[index - 1U], "nothing paints while the host holds a frame");
    require(harness.host.presents == presents, "nothing is presented while the host holds a frame");
    harness.take();
    for (std::size_t index = 1U; index <= 3U; ++index)
        require(harness.probe(index).paints == before[index - 1U] + 1,
                "the take paints once, over every change made while the frame was held");
    require(harness.host.presents == presents + 1U, "one present follows the take");

    // Negative control: a host that reports itself free while it still
    // holds the frame lets every change paint, so paints outrun the frames
    // it took.
    Harness control(PresentMode::free_while_pending);
    const std::uint64_t taken = control.host.taken;
    int painted = 0;
    for (std::size_t index = 1U; index <= 3U; ++index) {
        const int was = control.probe(index).paints;
        control.probe(index).invalidate(Dirty::paint);
        control.turn();
        painted += control.probe(index).paints - was;
    }
    require(painted == 3 && control.host.taken == taken,
            "the control paints frames its host has not taken, which the test sees");
}

// 2. The receipt follows the take: the presented revision reaches the
//    rendered one only when the host has the frame.
void test_receipt_follows_the_take() {
    {
        Harness harness(PresentMode::pending);
        harness.probe(0).invalidate(Dirty::paint);
        harness.turn();
        const PaintLeaseSnapshot held = harness.model().paint_lease_snapshot();
        require(held.presented_revision < held.rendered_revision,
                "a frame the host still reads is not acknowledged");
        harness.take();
        const PaintLeaseSnapshot taken = harness.model().paint_lease_snapshot();
        require(taken.presented_revision == taken.rendered_revision, "the take acknowledges it");
    }
    {
        Harness harness(PresentMode::presented);
        harness.probe(0).invalidate(Dirty::paint);
        harness.turn();
        const PaintLeaseSnapshot shown = harness.model().paint_lease_snapshot();
        require(shown.presented_revision == shown.rendered_revision,
                "a host that takes the surface at once acknowledges in the same turn");
    }
    // Negative control: a failed present shows nothing, and the revision
    // stays unpresented.
    Harness control(PresentMode::failed);
    control.probe(0).invalidate(Dirty::paint);
    control.turn();
    const PaintLeaseSnapshot failed = control.model().paint_lease_snapshot();
    require(failed.presented_revision < failed.rendered_revision, "a failed present acknowledges nothing");
}

// 3. Animation timers advance once per frame taken, however many turns run
//    between the takes.
void test_timers_advance_per_frame_taken() {
    constexpr int frames = 10;
    Harness harness(PresentMode::pending);
    PaintProbe& probe = harness.probe(0);
    probe.timer.start(probe, minimum_ui_timer_interval, ProbeTick{&probe});
    harness.turn();
    const int start = probe.ticks;
    for (int frame = 0; frame < frames; ++frame) {
        const int before = probe.ticks;
        for (int turn = 0; turn < 10; ++turn) {
            std::this_thread::sleep_for(2ms);
            harness.turn();
        }
        // From the second frame on a frame is always held between takes
        // (the first may start with the surface free).
        if (frame > 0) require(probe.ticks - before <= 1, "a timer ticks at most once while its frame is held");
        harness.take();
    }
    const int advanced = probe.ticks - start;
    require(advanced >= frames - 1 && advanced <= frames + 2, "a timer advances once per frame taken");

    // Negative control: a host that takes every frame at once advances the
    // same timer once per turn, so the count above is the takes', not the
    // host's.
    Harness control(PresentMode::presented);
    PaintProbe& timed = control.probe(0);
    timed.timer.start(timed, minimum_ui_timer_interval, ProbeTick{&timed});
    control.turn();
    const int first = timed.ticks;
    for (int turn = 0; turn < frames; ++turn) {
        std::this_thread::sleep_for(2ms);
        control.turn();
    }
    const int ticked = timed.ticks - first;
    require(ticked >= frames - 1 && ticked <= frames + 1, "the control ticks once per turn");
}

// How long one unwoken turn takes, with a watchdog that wakes the queue
// after `limit`.
std::chrono::milliseconds timed_turn(Harness& harness, std::chrono::milliseconds limit) {
    std::atomic<bool> cancelled{false};
    std::thread watchdog(Watchdog{&harness.host.queue, limit, &cancelled});
    const std::chrono::steady_clock::time_point began = std::chrono::steady_clock::now();
    (*harness.runtime).step();
    const std::chrono::steady_clock::time_point ended = std::chrono::steady_clock::now();
    cancelled.store(true);
    watchdog.join();
    (*harness.runtime).reclaim();
    return std::chrono::duration_cast<std::chrono::milliseconds>(ended - began);
}

// 4. No stall: a host that never takes its frame does not stop the
//    windows' timers, and giving the surface up and back draws what they
//    damaged.
void test_no_stall_and_recovery() {
    Harness harness(PresentMode::pending);
    harness.probe(0).invalidate(Dirty::paint);
    harness.turn();
    int fired = 0;
    PaintProbe& probe = harness.probe(1);
    const int painted = probe.paints;
    const FrameRequestToken token = harness.model().schedule_ui_timer(
        probe, 5ms, FrameClock::now() + 5ms, UiTimerFired{&probe, &fired});
    static_cast<void>(token);
    for (int turn = 0; turn < 4 && fired == 0; ++turn) {
        const std::chrono::milliseconds took = timed_turn(harness, 400ms);
        require(took < 300ms, "a turn wakes at the timer's deadline while a frame is held");
    }
    require(fired >= 1, "the timer fires while the host holds a frame");
    require(probe.paints == painted, "its damage waits for the next draw");
    harness.post_activation(false);
    harness.post_activation(true);
    harness.turn();
    require(probe.paints > painted, "after the surface comes back, the kept damage is drawn");

    // Negative control: a window with no wake while its frame is held turns
    // only when the watchdog wakes it, which the measure above would see.
    Harness control(PresentMode::pending);
    control.probe(0).invalidate(Dirty::paint);
    control.turn();
    control.turn();
    // A wake left over from the woken turns ends one turn early; the
    // longest of three is the stall.
    std::chrono::milliseconds stalled{0};
    for (int turn = 0; turn < 3; ++turn) {
        const std::chrono::milliseconds took = timed_turn(control, 300ms);
        if (took > stalled) stalled = took;
    }
    require(stalled >= 250ms, "a turn with nothing due waits for the watchdog, so a stall is visible");
}

// 5. Scroll moves reach the host: a pan under host scroll hands the host
//    the move and the exposed band, not the moved area.
void test_moves_reach_the_host() {
    std::uint64_t moved_area = 0U;
    {
        Harness harness(PresentMode::presented, true, true);
        (*harness.canvas).set_view(1.0, gui_drawing::PointF{0.0F, 0.0F});
        harness.settle();
        (*harness.canvas).set_view(1.0, gui_drawing::PointF{0.0F, 12.0F});
        harness.settle();
        require(!harness.host.moved_moves.empty(), "the host receives the pan's move");
        std::uint64_t area = 0U;
        for (const SurfaceDeviceRect& rect : harness.host.moved_damage)
            area += static_cast<std::uint64_t>(rect.right - rect.left) * static_cast<std::uint64_t>(rect.bottom - rect.top);
        const SurfaceMove move = harness.host.moved_moves[0];
        moved_area = static_cast<std::uint64_t>(move.source.right - move.source.left) *
                     static_cast<std::uint64_t>(move.source.bottom - move.source.top);
        require(move.dx == 0 && (move.dy == -12 || move.dy == 12), "the move is the pan's");
        require(area < moved_area, "only the exposed band is a rectangle, not the moved area");
    }
    // Negative control: host scroll off sends the canvas's clip as
    // rectangles and no move.
    Harness control(PresentMode::presented, true, false);
    (*control.canvas).set_view(1.0, gui_drawing::PointF{0.0F, 0.0F});
    control.settle();
    (*control.canvas).set_view(1.0, gui_drawing::PointF{0.0F, 12.0F});
    control.settle();
    require(control.host.moved_moves.empty(), "no move without host scroll");
    require(control.host.presents > 0U, "the pan presents");
    std::uint64_t largest = 0U;
    for (const SurfaceDeviceRect& rect : control.host.last_damage) {
        const std::uint64_t area =
            static_cast<std::uint64_t>(rect.right - rect.left) * static_cast<std::uint64_t>(rect.bottom - rect.top);
        if (area > largest) largest = area;
    }
    require(largest >= moved_area, "without host scroll the moved area is composed as rectangles");
}

// The same steps on a harness: paints, then a pan with host scroll.
void raster_script(Harness& harness) {
    (*harness.canvas).set_view(1.0, gui_drawing::PointF{0.0F, 0.0F});
    harness.settle();
    harness.probe(1).invalidate(Dirty::paint);
    harness.settle();
    (*harness.canvas).set_view(1.0, gui_drawing::PointF{0.0F, 12.0F});
    harness.settle();
    (*harness.canvas).set_view(1.0, gui_drawing::PointF{3.0F, 30.0F});
    harness.settle();
}

// 7. A host that shows the window's raster ends with the screen a host of
//    the composed surface shows, and is not handed the surface meanwhile.
void test_raster_present_matches_the_surface() {
    Harness surface(PresentMode::presented, true, true);
    raster_script(surface);
    Harness raster(PresentMode::presented, true, true, 0U, true);
    const std::uint64_t acquired = raster.host.acquires;
    const std::uint64_t surface_presents = raster.host.surface_presents;
    raster_script(raster);
    require(raster.host.raster_presents > 0U, "the window's raster is shown");
    require(raster.host.surface_presents == surface_presents && raster.host.acquires == acquired,
            "the surface is neither acquired nor presented while the raster is shown");
    require(!raster.host.moved_moves.empty(), "the pan reaches the host as a move");
    require(raster.host.screen == surface.host.screen, "the screen is the composed surface's");
    // Negative control: a cursor the manager draws covers the window, so
    // the surface is composed, and the screen shows the cursor.
    Harness drawn(PresentMode::presented, true, true, 0U, true, false);
    SurfaceInputRecord moved;
    moved.kind = SurfaceInputKind::pointer;
    moved.action = SurfacePointerAction::move;
    moved.position = Point{150.0, 20.0};
    static_cast<void>(drawn.host.queue.post(moved));
    drawn.settle();
    const std::uint64_t before = drawn.host.surface_presents;
    raster_script(drawn);
    require(drawn.host.surface_presents > before, "a drawn cursor over the window makes the manager compose");
    require(drawn.host.screen != surface.host.screen, "the composed screen holds the cursor");
}

// Puts the process's damage limits back to the defaults when a test ends,
// however it ends.
struct RestoreDamageLimits final {
    RestoreDamageLimits() = default;
    RestoreDamageLimits(const RestoreDamageLimits&) = delete;
    RestoreDamageLimits& operator=(const RestoreDamageLimits&) = delete;
    ~RestoreDamageLimits() { static_cast<void>(set_damage_limits(DamageLimits{})); }
};

// Damages every cell, presents, and returns the rectangles the host got.
std::size_t present_cells(Harness& harness) {
    for (std::size_t index = 0U; index < harness.cells.size(); ++index) (*harness.cells[index]).invalidate(Dirty::paint);
    harness.turn();
    return harness.host.last_damage.size();
}

// 6. The present limit is the program's: with it raised to 64, one present
//    of 48 separately damaged cells carries a rectangle for each; at the
//    default (the negative control) the same present is united into 32.
void test_present_limit_is_settable() {
    constexpr std::size_t cell_count = 48U;
    const RestoreDamageLimits restore;
    {
        Harness control(PresentMode::presented, false, false, cell_count);
        require(damage_limits().present_rectangles == 32U, "the present limit defaults to 32");
        const std::size_t rects = present_cells(control);
        require(rects == 32U, "at the default, 48 damaged cells are united into 32 rectangles");
    }
    static_cast<void>(set_damage_limits(DamageLimits{64U, 64U}));
    {
        Harness harness(PresentMode::presented, false, false, cell_count);
        const std::size_t rects = present_cells(harness);
        require(rects >= cell_count && rects <= 64U, "with the limit raised, each damaged cell is its own rectangle");
    }
    static_cast<void>(set_damage_limits(DamageLimits{64U, 40U}));
    {
        Harness harness(PresentMode::presented, false, false, cell_count);
        const std::size_t rects = present_cells(harness);
        require(rects == 40U, "past its own raised limit a present is united into that many rectangles");
    }
}

} // namespace

int main() {
    try {
        test_one_paint_per_frame_taken();
        test_receipt_follows_the_take();
        test_timers_advance_per_frame_taken();
        test_no_stall_and_recovery();
        test_moves_reach_the_host();
        test_present_limit_is_settable();
        test_raster_present_matches_the_surface();
    } catch (const std::exception& error) {
        std::cerr << "surface frame loop tests failed: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "surface frame loop tests passed\n";
    return EXIT_SUCCESS;
}
