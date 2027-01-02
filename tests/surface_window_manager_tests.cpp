// The single-surface window manager driven headless (owner decision,
// 2026-11-15): a test host keeps the surface in memory and posts the input
// records a browser or a framebuffer host would; real windows paint with
// the CPU Skia raster. Covers composing and damage limits, the drawn
// cursor, resizing by a frame grip, minimising, maximising and restoring
// by the title bar's boxes, the tab and a title bar double click, closing
// by the close box, focus order, modal blocking, and the window capsule's
// gestures as the manager carries them out: the three-click close, the
// left half's double click and downward drag, the right half's live move
// to a half of the surface and back to floating with its snap preview,
// the help call point and the title on hover, and the keyboard paths;
// touch contacts as the framebuffer host posts them: routed to the window
// they went down on, reaching a button through its owned padding where a
// mouse click at the same point misses, steering a frame drag from the
// title bar one contact at a time, and a cancelled contact clicking
// nothing; and a window shown only after its first frame is painted
// (src/host/surface/manager/surface_manager_internal.hpp). The manager is
// also the presentation shim's reference (docs/user/presentation.md): its
// trace follows the normative order, and its host scroll moves the
// surface's pixels to exactly what a whole compose gives.

#include "src/host/surface/manager/surface_manager_internal.hpp"
#include "gui_forms/canvas.hpp"
#include "gui_forms/components/business_card/business_card.hpp"
#include "support/test_paths.hpp"
#include "src/render/skia/executor/sealed_pages.hpp"

#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <deque>
#include <iostream>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;
using namespace gui_forms::host;
using namespace gui_forms::host::surface_detail;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

// The surface in memory: every present is recorded and shown at once.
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
    // As a framebuffer has none: the manager draws the cursor.
    [[nodiscard]] bool draws_cursor() const noexcept override { return false; }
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
        start.extent = Size{800.0, 600.0};
        start.scale = 1.0;
        start.primary_framed = primary_framed;
        return start;
    }
    [[nodiscard]] SurfaceInputQueue& input() noexcept override { return queue; }
    SurfaceView acquire_surface(std::uint32_t width, std::uint32_t height) override {
        pixels.assign(static_cast<std::size_t>(width) * height * 4U, 0U);
        surface_width = width;
        SurfaceView view{};
        view.pixels = pixels.data();
        view.row_bytes = static_cast<std::size_t>(width) * 4U;
        view.width = width;
        view.height = height;
        ++acquired;
        return view;
    }
    SurfacePresentResult present(std::span<const SurfaceDeviceRect> damage,
                                 std::span<const SurfaceMove> moves) override {
        ++presents;
        last_damage.assign(damage.begin(), damage.end());
        moves_received += moves.size();
        return SurfacePresentResult::presented;
    }
    void want_frames(bool) override {}
    [[nodiscard]] presentation::PresentTrace* presentation_trace() noexcept override { return &trace; }
    [[nodiscard]] presentation::PresentPolicy presentation_policy() const override { return policy; }
    void set_title(std::string_view text) override { title.assign(text); }
    void set_cursor(CursorKind) override { ++host_cursor_calls; }
    void pointer_capture(bool) override {}
    void write_clipboard(std::string_view) override {}
    void place_text_input(Rect, bool) override {}
    void toggle_full_screen() override {}
    HostServiceStatus start_dialog(const HostDialogRequest&, std::uint64_t) override {
        return {HostServiceError::unsupported};
    }

    // The surface pixel at x, y as 0xRRGGBB.
    [[nodiscard]] std::uint32_t rgb(std::uint32_t x, std::uint32_t y) const {
        const std::size_t at = (static_cast<std::size_t>(y) * surface_width + x) * 4U;
        const std::uint32_t value = (static_cast<std::uint32_t>(pixels[at + 2U]) << 16U) |
                                    (static_cast<std::uint32_t>(pixels[at + 1U]) << 8U) | pixels[at];
        return value;
    }

    SurfaceInputQueue queue;
    // As a framebuffer: the primary window has its own frame.
    bool primary_framed{};
    std::vector<std::uint8_t> pixels;
    std::uint32_t surface_width{};
    std::vector<SurfaceDeviceRect> last_damage;
    std::uint64_t presents{};
    std::uint64_t moves_received{};
    std::uint64_t acquired{};
    std::uint64_t host_cursor_calls{};
    std::string title;
    // The reference trace, recording from the start, and the policy the
    // run reads when it begins.
    presentation::PresentTrace trace;
    presentation::PresentPolicy policy{};
};

struct CountClicks final {
    int* count;
    void operator()(ButtonBase&) const { ++(*count); }
};

struct MarkClosed final {
    bool* closed;
    void operator()() const { *closed = true; }
};

// A window whose client area is one button at (20, 20, 120, 30). Its
// closed callback writes into it, and the runtime force-closes every window
// still open when the Harness goes: each test declares its TestWindow
// objects before its Harness, so they outlive the runtime that borrows them
// (B-gf-tests-10-F1).
struct TestWindow final {
    std::shared_ptr<Button> button;
    SubscriptionToken token;
    int clicks{};
    bool closed{};
};

SurfaceApplicationWindow window_entry(TestWindow& state, std::string stable_id, std::string owner, Size size) {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId(stable_id + ".root"));
    state.button = make_control<Button>(StableId(stable_id + ".button"), std::string("Press"));
    (*state.button).set_bounds({20.0, 20.0, 120.0, 30.0});
    (*root).add_child(state.button);
    state.token = (*state.button).clicked().subscribe(CountClicks{&state.clicks});
    SurfaceApplicationWindow entry;
    entry.stable_id = std::move(stable_id);
    entry.owner_id = std::move(owner);
    entry.options.title = entry.stable_id;
    entry.options.initial_size = size;
    entry.options.minimum_size = Size{120.0, 80.0};
    entry.options.print_metrics_on_close = false;
    entry.options.closed = MarkClosed{&state.closed};
    entry.model = std::make_unique<Window>(root, size);
    return entry;
}

// One run on the test host: the primary window and the windowing, as
// run_surface_application sets them up. primary is declared before runtime,
// which borrows it through the closed callback: when the constructor throws,
// the destructor body does not run and the members go in reverse order, so
// runtime must go before primary.
struct Harness final {
    TestWindow primary;
    TestHost host;
    std::shared_ptr<gui_forms::detail::BundledFontSet> fonts;
    std::unique_ptr<Runtime> runtime;

    // `host_scroll` turns the reference host scroll on for the run;
    // `direct_named` gives the host a policy that names the retired "direct".
    // `primary_framed` gives the run a host whose primary window is framed
    // (a framebuffer), with the title bar's boxes, at 600 by 400.
    explicit Harness(bool host_scroll = false, bool direct_named = false, bool primary_framed = false) {
        host.policy.host_scroll = host_scroll;
        host.policy.direct_named = direct_named;
        host.primary_framed = primary_framed;
        host.trace.set_enabled(true);
        fonts = gui_forms::detail::shared_bundled_font_set(host.fonts_directory(), host.sealed_pages());
        runtime = std::make_unique<Runtime>(host, fonts);
        (*runtime).windowing = std::make_unique<SurfaceWindowing>(*runtime);
        if (primary_framed) use_boxes();
        const Size primary_size = primary_framed ? Size{600.0, 400.0} : Size{800.0, 600.0};
        const HostWindowAdmission admission =
            (*(*runtime).windowing).open(window_entry(primary, "main", "", primary_size), false);
        require(admission.status.accepted(), "the primary window opens");
        (*(*runtime).windowing).mark_started();
        for (std::size_t index = 0U; index < (*runtime).windows.size(); ++index) (*(*runtime).windows[index]).ready();
        settle();
    }
    ~Harness() {
        if (runtime) (*(*runtime).windowing).shutdown();
        runtime.reset();
    }
    Harness(const Harness&) = delete;
    Harness& operator=(const Harness&) = delete;

    // A few turns, each woken, so painting and composing finish.
    void settle() {
        for (int turn = 0; turn < 4; ++turn) {
            host.queue.wake();
            (*runtime).step();
            (*runtime).reclaim();
        }
    }
    HostWindowId open(TestWindow& state, std::string stable_id) {
        const HostWindowAdmission admission =
            (*(*runtime).windowing).open(window_entry(state, std::move(stable_id), "main", Size{300.0, 200.0}), true);
        require(admission.status.accepted(), "an owned window opens");
        settle();
        return admission.window;
    }
    void post_pointer(SurfacePointerAction action, Point position, double time) {
        SurfaceInputRecord record;
        record.kind = SurfaceInputKind::pointer;
        record.action = action;
        record.position = position;
        record.button = action == SurfacePointerAction::move ? PointerButton::none : PointerButton::primary;
        record.time = time;
        static_cast<void>(host.queue.post(record));
    }
    void post_touch(SurfacePointerAction action, std::uint32_t contact, Point position, double time) {
        SurfaceInputRecord record;
        record.kind = SurfaceInputKind::touch;
        record.action = action;
        record.contact = contact;
        record.position = position;
        record.time = time;
        static_cast<void>(host.queue.post(record));
    }
    void tap(std::uint32_t contact, Point position, double time = 0.0) {
        post_touch(SurfacePointerAction::down, contact, position, time);
        post_touch(SurfacePointerAction::up, contact, position, time + 40.0);
        settle();
    }
    // The capsule (the default) or the classic title bar boxes, for windows
    // opened after.
    void use_capsule() {
        SurfaceFrameTheme theme = (*runtime).desk.theme();
        theme.window_controls = SurfaceWindowControls::capsule;
        (*runtime).desk.set_theme(theme);
    }
    void use_boxes() {
        SurfaceFrameTheme theme = (*runtime).desk.theme();
        theme.window_controls = SurfaceWindowControls::boxes;
        (*runtime).desk.set_theme(theme);
    }
    void post_key(std::uint32_t physical_key, Modifier modifiers) {
        SurfaceInputRecord record;
        record.kind = SurfaceInputKind::key;
        record.physical_key = physical_key;
        record.modifiers = modifiers;
        record.down = true;
        static_cast<void>(host.queue.post(record));
        record.down = false;
        static_cast<void>(host.queue.post(record));
        settle();
    }
    void click(Point position, double time = 0.0) {
        post_pointer(SurfacePointerAction::move, position, time);
        post_pointer(SurfacePointerAction::down, position, time);
        post_pointer(SurfacePointerAction::up, position, time);
        settle();
    }
    [[nodiscard]] Rect content(HostWindowId window) const { return *(*runtime).desk.content(window); }
};

// An owned 300 by 200 window opens centred: client (250, 200, 300, 200),
// frame (249, 172, 302, 229); its title bar spans y 173 to 200. With the
// classic boxes (Harness::use_boxes), the close box is at x 510 to 550,
// maximise 470 to 510 and minimise 430 to 470.
void test_compose_and_damage() {
    TestWindow owned;
    Harness harness;
    const HostWindowId window = harness.open(owned, "owned");
    require(harness.host.presents > 0U && harness.host.acquired == 1U, "the surface was acquired once and presented");
    require(harness.host.rgb(249U, 300U) == (*harness.runtime).desk.theme().border_active,
            "the active window's edge is composed");
    require(harness.content(window) == (Rect{250.0, 200.0, 300.0, 200.0}), "centred over its owner");
    const std::uint64_t settled = harness.host.presents;
    harness.settle();
    require(harness.host.presents == settled, "nothing changed, nothing is composed");
    harness.post_pointer(SurfacePointerAction::move, Point{700.0, 100.0}, 0.0);
    harness.settle();
    require(harness.host.presents == settled + 1U, "a pointer move composes the drawn cursor");
    for (std::size_t index = 0U; index < harness.host.last_damage.size(); ++index) {
        const SurfaceDeviceRect rect = harness.host.last_damage[index];
        require(rect.right - rect.left < 64 && rect.bottom - rect.top < 64, "only the cursor's places are composed");
    }
    require(harness.host.host_cursor_calls == 0U, "the host without a cursor is never asked for one");
    require(harness.host.title == "main", "the primary window's title is the host's");
}

void test_resize_by_grip() {
    TestWindow owned;
    Harness harness;
    const HostWindowId window = harness.open(owned, "owned");
    harness.post_pointer(SurfacePointerAction::move, Point{552.0, 300.0}, 0.0);
    harness.post_pointer(SurfacePointerAction::down, Point{552.0, 300.0}, 0.0);
    harness.post_pointer(SurfacePointerAction::move, Point{602.0, 330.0}, 10.0);
    harness.post_pointer(SurfacePointerAction::up, Point{602.0, 330.0}, 20.0);
    harness.settle();
    require(harness.content(window) == (Rect{250.0, 200.0, 350.0, 200.0}), "the right grip widens the window");
    const NativeWindow* native = (*harness.runtime).window(window);
    require(native != nullptr && (*native).content.width == 350.0, "and the window follows");
    harness.post_pointer(SurfacePointerAction::down, Point{248.0, 403.0}, 100.0);
    harness.post_pointer(SurfacePointerAction::move, Point{240.0, 100.0}, 110.0);
    harness.post_pointer(SurfacePointerAction::up, Point{240.0, 100.0}, 120.0);
    harness.settle();
    require(harness.content(window).height == 80.0, "the bottom left corner stops at the minimum height");
}

void test_minimize_maximize_restore() {
    TestWindow owned;
    Harness harness;
    harness.use_boxes();
    const HostWindowId window = harness.open(owned, "owned");
    harness.click(Point{490.0, 186.0});
    require((*harness.runtime).desk.state(window) == SurfaceWindowState::maximized, "the maximise box maximises");
    require(harness.content(window) == (Rect{1.0, 28.0, 798.0, 571.0}), "to the whole surface");
    harness.click(Point{740.0, 14.0});
    require((*harness.runtime).desk.state(window) == SurfaceWindowState::normal, "the same box restores");
    require(harness.content(window) == (Rect{250.0, 200.0, 300.0, 200.0}), "the rectangle it had");
    harness.click(Point{450.0, 186.0});
    require((*harness.runtime).desk.state(window) == SurfaceWindowState::minimized, "the minimise box minimises");
    require((*harness.runtime).desk.active() != window, "the keyboard leaves it");
    harness.click(Point{50.0, 580.0});
    require((*harness.runtime).desk.state(window) == SurfaceWindowState::normal, "its tab restores it");
    require((*harness.runtime).desk.active() == window, "and gives it the keyboard");
    harness.click(Point{350.0, 186.0}, 1000.0);
    harness.click(Point{350.0, 186.0}, 1100.0);
    require((*harness.runtime).desk.state(window) == SurfaceWindowState::maximized,
            "a double click on the title bar maximises");
}

void test_close_box() {
    TestWindow owned;
    Harness harness;
    harness.use_boxes();
    const HostWindowId window = harness.open(owned, "owned");
    harness.post_pointer(SurfacePointerAction::down, Point{530.0, 186.0}, 0.0);
    harness.post_pointer(SurfacePointerAction::up, Point{100.0, 100.0}, 10.0);
    harness.settle();
    require(!owned.closed, "a press on the close box released elsewhere does not close");
    harness.click(Point{530.0, 186.0});
    require(owned.closed && (*harness.runtime).window(window) == nullptr, "a click on the close box closes");
    require((*harness.runtime).desk.active().valid(), "the keyboard returns to the primary window");
}

void test_focus_order() {
    TestWindow first;
    TestWindow second;
    Harness harness;
    const HostWindowId a = harness.open(first, "first");
    const HostWindowId b = harness.open(second, "second");
    require((*harness.runtime).desk.active() == b, "the window opened last has the keyboard");
    require((*harness.runtime).desk.order().back() == b, "and is in front");
    // The second window cascades 24 to the right and down; the first's
    // client area still shows at its top left.
    harness.click(Point{260.0, 210.0});
    require((*harness.runtime).desk.active() == a, "a click on the first window activates it");
    require((*harness.runtime).desk.order().back() == a, "and raises it");
    NativeWindow* keyboard = (*harness.runtime).keyboard_window();
    require(keyboard != nullptr && (*keyboard).window_id == a, "keys go to it");
}

void test_modal_blocking() {
    TestWindow dialog;
    Harness harness;
    harness.use_boxes();
    const HostWindowId window = harness.open(dialog, "dialog");
    // Queued for the modal loop: a click on the primary window's button,
    // then the dialog's close box.
    harness.post_pointer(SurfacePointerAction::move, Point{50.0, 30.0}, 0.0);
    harness.post_pointer(SurfacePointerAction::down, Point{50.0, 30.0}, 0.0);
    harness.post_pointer(SurfacePointerAction::up, Point{50.0, 30.0}, 10.0);
    harness.post_pointer(SurfacePointerAction::move, Point{530.0, 186.0}, 20.0);
    harness.post_pointer(SurfacePointerAction::down, Point{530.0, 186.0}, 20.0);
    harness.post_pointer(SurfacePointerAction::up, Point{530.0, 186.0}, 30.0);
    const HostServiceStatus status = (*(*harness.runtime).windowing).run_modal(window);
    require(status.accepted(), "the modal loop ran");
    require(dialog.closed, "the dialog's close box ended it");
    require(harness.primary.clicks == 0, "the blocked primary window took no click");
    require((*harness.runtime).desk.modal_depth() == 0U, "the modal session ended");
    harness.click(Point{50.0, 30.0}, 1000.0);
    require(harness.primary.clicks == 1, "afterwards the primary window takes clicks again");
}

// A-gf-host-02-F2: a modal loop that begins while a button is held on the
// window it blocks. The press kept the pointer for that window; once the
// modal loop blocks it, the modal window takes the release and later
// presses (before, every record went to the blocked owner and the loop
// below never ended).
void test_modal_begun_during_a_press() {
    TestWindow dialog;
    Harness harness;
    harness.use_boxes();
    const HostWindowId window = harness.open(dialog, "dialog");
    harness.post_pointer(SurfacePointerAction::move, Point{50.0, 30.0}, 0.0);
    harness.post_pointer(SurfacePointerAction::down, Point{50.0, 30.0}, 0.0);
    harness.settle();
    require((*harness.runtime).pressed_window.valid(), "the press on the primary window holds the pointer");
    // Queued for the modal loop: the release over the primary window, then
    // a click on the dialog's close box.
    harness.post_pointer(SurfacePointerAction::up, Point{50.0, 30.0}, 10.0);
    harness.post_pointer(SurfacePointerAction::move, Point{530.0, 186.0}, 20.0);
    harness.post_pointer(SurfacePointerAction::down, Point{530.0, 186.0}, 20.0);
    harness.post_pointer(SurfacePointerAction::up, Point{530.0, 186.0}, 30.0);
    const HostServiceStatus status = (*(*harness.runtime).windowing).run_modal(window);
    require(status.accepted(), "the modal loop begun during a press ran");
    require(dialog.closed, "the dialog's close box took the click although a press was held on its owner");
    require(harness.primary.clicks == 0, "the blocked primary window took no click");
    harness.click(Point{50.0, 30.0}, 1000.0);
    require(harness.primary.clicks == 1, "afterwards the primary window takes clicks again");
}

// Runs a modal loop for a window from a click handler.
struct RunModalOnClick final {
    Runtime* runtime;
    HostWindowId window;
    HostServiceStatus* status;
    void operator()(ButtonBase&) const { *status = (*(*runtime).windowing).run_modal(window); }
};

// A-gf-host-02-F3: records taken in one batch behind the record whose
// handler opens a nested loop. The click on the primary window's button
// runs a modal loop for the dialog; the click on the dialog's close box was
// queued in the same batch. The nested loop must handle it (before, it
// waited in the outer turn's local batch and the modal loop never ended).
void test_nested_loop_takes_the_rest_of_the_batch() {
    TestWindow dialog;
    Harness harness;
    harness.use_boxes();
    const HostWindowId window = harness.open(dialog, "dialog");
    HostServiceStatus modal_status{HostServiceError::unsupported};
    const SubscriptionToken modal_on_click = (*harness.primary.button).clicked().subscribe(
        RunModalOnClick{harness.runtime.get(), window, &modal_status});
    harness.post_pointer(SurfacePointerAction::move, Point{50.0, 30.0}, 0.0);
    harness.post_pointer(SurfacePointerAction::down, Point{50.0, 30.0}, 0.0);
    harness.post_pointer(SurfacePointerAction::up, Point{50.0, 30.0}, 10.0);
    harness.post_pointer(SurfacePointerAction::move, Point{530.0, 186.0}, 20.0);
    harness.post_pointer(SurfacePointerAction::down, Point{530.0, 186.0}, 20.0);
    harness.post_pointer(SurfacePointerAction::up, Point{530.0, 186.0}, 30.0);
    harness.settle();
    require(harness.primary.clicks == 1, "the primary window's button was clicked");
    require(modal_status.accepted(), "its handler's modal loop ran and ended");
    require(dialog.closed, "the nested loop handled the close box click queued behind the record that opened it");
}

// With the capsule, the owned window's capsule lies at x 468 to 544, y
// 176.5 to 196.5: its left half to 496, the question mark to 516, then its
// right half.
const Point capsule_left{480.0, 186.0};
const Point capsule_help{506.0, 186.0};
const Point capsule_right{530.0, 186.0};

void test_capsule_three_click_close() {
    TestWindow owned;
    TestWindow kept;
    Harness harness;
    harness.use_capsule();
    const HostWindowId window = harness.open(owned, "owned");
    require((*harness.runtime).desk.capsule(window) == (Rect{468.0, 176.5, 76.0, 20.0}),
            "the capsule sits at the title bar's right end");
    harness.click(capsule_left, 0.0);
    require((*harness.runtime).capsule.arm() == WindowCapsuleArm::left, "the first click arms the left half");
    harness.click(capsule_right, 100.0);
    require((*harness.runtime).capsule.arm() == WindowCapsuleArm::close, "the second makes the X");
    require(!owned.closed, "two clicks do not close");
    harness.click(capsule_help, 200.0);
    require(owned.closed && (*harness.runtime).window(window) == nullptr, "the third click closes the window");
    require(!(*harness.runtime).capsule.window().valid(), "and the capsule forgets it");

    const HostWindowId second = harness.open(kept, "kept");
    harness.click(capsule_left, 1000.0);
    harness.post_pointer(SurfacePointerAction::move, Point{300.0, 300.0}, 1050.0);
    harness.settle();
    require((*harness.runtime).capsule.arm() == WindowCapsuleArm::idle, "leaving the capsule disarms it");
    harness.click(capsule_right, 1100.0);
    require((*harness.runtime).capsule.arm() == WindowCapsuleArm::right,
            "so the next click arms one half again, not the X");
    require(!kept.closed && (*harness.runtime).window(second) != nullptr, "and nothing closed");
}

void test_capsule_left_half() {
    TestWindow owned;
    Harness harness;
    harness.use_capsule();
    const HostWindowId window = harness.open(owned, "owned");
    harness.click(capsule_left, 1000.0);
    harness.click(capsule_left, 1100.0);
    require((*harness.runtime).desk.state(window) == SurfaceWindowState::maximized,
            "a double click on the left half maximises");
    require((*harness.runtime).capsule.arm() == WindowCapsuleArm::idle, "and leaves nothing armed");
    // Maximised, the frame is the surface: the capsule at x 717, y 4.5.
    harness.click(Point{729.0, 14.0}, 2000.0);
    harness.click(Point{729.0, 14.0}, 2100.0);
    require((*harness.runtime).desk.state(window) == SurfaceWindowState::normal, "and another restores");
    require(harness.content(window) == (Rect{250.0, 200.0, 300.0, 200.0}), "to the rectangle it had");
    harness.post_pointer(SurfacePointerAction::move, capsule_left, 3000.0);
    harness.post_pointer(SurfacePointerAction::down, capsule_left, 3000.0);
    harness.post_pointer(SurfacePointerAction::move, Point{481.0, 200.0}, 3010.0);
    harness.post_pointer(SurfacePointerAction::up, Point{481.0, 200.0}, 3020.0);
    harness.settle();
    require((*harness.runtime).desk.state(window) == SurfaceWindowState::normal,
            "a short drag down does not minimise");
    harness.post_pointer(SurfacePointerAction::move, capsule_left, 4000.0);
    harness.post_pointer(SurfacePointerAction::down, capsule_left, 4000.0);
    harness.post_pointer(SurfacePointerAction::move, Point{481.0, 240.0}, 4010.0);
    harness.post_pointer(SurfacePointerAction::up, Point{481.0, 240.0}, 4020.0);
    harness.settle();
    require((*harness.runtime).desk.state(window) == SurfaceWindowState::minimized,
            "dragged down far enough, the left half minimises");
    require((*harness.runtime).desk.active() != window, "and the keyboard leaves the window");
}

void test_capsule_right_half_moves() {
    TestWindow owned;
    Harness harness;
    harness.use_capsule();
    const HostWindowId window = harness.open(owned, "owned");
    const std::uint32_t before = harness.host.rgb(100U, 500U);
    harness.post_pointer(SurfacePointerAction::move, capsule_right, 0.0);
    harness.post_pointer(SurfacePointerAction::down, capsule_right, 0.0);
    harness.post_pointer(SurfacePointerAction::move, Point{560.0, 200.0}, 10.0);
    harness.settle();
    require(harness.content(window) == (Rect{280.0, 214.0, 300.0, 200.0}), "the window moves with the pointer");
    harness.post_pointer(SurfacePointerAction::move, Point{5.0, 300.0}, 20.0);
    harness.settle();
    require((*harness.runtime).capsule.snap() == WindowCapsuleSnap::left_half, "the left edge arms the left half");
    require(harness.host.rgb(100U, 500U) != before, "and its snap preview is composed");
    harness.post_pointer(SurfacePointerAction::up, Point{5.0, 300.0}, 30.0);
    harness.settle();
    require((*harness.runtime).desk.state(window) == SurfaceWindowState::tiled_left, "released, it tiles left");
    require(harness.content(window) == (Rect{1.0, 28.0, 398.0, 571.0}), "filling the left half");
    // Tiled, the frame is (0, 0, 400, 600): the right half at x 365 to 393.
    harness.post_pointer(SurfacePointerAction::move, Point{380.0, 14.0}, 100.0);
    harness.post_pointer(SurfacePointerAction::down, Point{380.0, 14.0}, 100.0);
    harness.post_pointer(SurfacePointerAction::move, Point{400.0, 30.0}, 110.0);
    harness.post_pointer(SurfacePointerAction::move, Point{420.0, 300.0}, 120.0);
    harness.post_pointer(SurfacePointerAction::up, Point{420.0, 300.0}, 130.0);
    harness.settle();
    require((*harness.runtime).desk.state(window) == SurfaceWindowState::normal, "dragged to the middle, it floats");
    require(harness.content(window).width == 300.0 && harness.content(window).height == 200.0,
            "at its normal size");
    require(harness.host.rgb(100U, 500U) == before, "and the preview is gone");
}

int help_calls = 0;
HostWindowId help_window{};

void count_help(void* context, HostWindowId window) {
    int* calls = static_cast<int*>(context);
    ++(*calls);
    help_window = window;
}

void test_capsule_help_and_keyboard() {
    TestWindow owned;
    Harness harness;
    harness.use_capsule();
    (*harness.runtime).capsule_help = SurfaceCapsuleHelpTarget{&help_calls, &count_help};
    const HostWindowId window = harness.open(owned, "owned");
    harness.post_pointer(SurfacePointerAction::move, capsule_help, 0.0);
    harness.settle();
    require((*harness.runtime).capsule.title_shown(), "hovering the question mark shows the title");
    harness.click(capsule_help, 10.0);
    require(help_calls == 1 && help_window == window, "a click on it reaches the help call point");
    harness.post_pointer(SurfacePointerAction::move, Point{300.0, 300.0}, 20.0);
    harness.settle();

    harness.post_key(PhysicalKey::space, Modifier::alt);
    require((*harness.runtime).capsule.keyboard(), "Alt+Space gives the capsule the keyboard");
    harness.post_key(PhysicalKey::right, Modifier::shift);
    require((*harness.runtime).desk.state(window) == SurfaceWindowState::tiled_right, "Shift+Right tiles right");
    harness.post_key(PhysicalKey::down, Modifier::shift);
    require((*harness.runtime).desk.state(window) == SurfaceWindowState::normal, "Shift+Down floats it again");
    harness.post_key(PhysicalKey::up, Modifier::none);
    require((*harness.runtime).desk.state(window) == SurfaceWindowState::maximized, "Up maximises");
    harness.post_key(PhysicalKey::up, Modifier::none);
    const Rect normal = harness.content(window);
    harness.post_key(PhysicalKey::right, Modifier::control);
    require(harness.content(window).x == normal.x + 16.0, "Control+Right moves the window");
    harness.post_key(PhysicalKey::f1, Modifier::none);
    require(help_calls == 2, "F1 opens the help");
    harness.post_key(PhysicalKey::enter, Modifier::none);
    harness.post_key(PhysicalKey::enter, Modifier::none);
    require(!owned.closed, "two Enters only arm the close");
    harness.post_key(PhysicalKey::enter, Modifier::none);
    require(owned.closed, "the third Enter closes, as the third click does");
    (*harness.runtime).capsule_help = SurfaceCapsuleHelpTarget{};
}

// Without a help target of the program's, the capsule's question mark
// shows the business card in the hand over the window (the one card every
// program shows); a press beside the card, or Escape, puts it away, and
// the window takes clicks again.
void test_capsule_help_shows_business_card() {
    TestWindow owned;
    Harness harness;
    harness.use_capsule();
    const HostWindowId window = harness.open(owned, "owned");
    NativeWindow* const native = (*harness.runtime).window(window);
    require(native != nullptr && (*native).entry.model != nullptr, "the owned window has its model");
    Window& model = *(*native).entry.model;
    require(!business_card_shown(model), "no card before the question mark");
    harness.click(capsule_help, 0.0);
    require(business_card_shown(model), "the question mark shows the business card");
    const std::shared_ptr<BusinessCard> card = shown_business_card(model);
    require(card != nullptr && (*card).presentation() == BusinessCardPresentation::hand, "held in the hand");
    harness.click(Point{256.0, 206.0}, 1000.0);
    require(!business_card_shown(model), "a press beside the card puts it away");
    require(owned.clicks == 0, "and reaches nothing beneath");
    harness.click(capsule_help, 2000.0);
    require(business_card_shown(model), "the card comes out again");
    harness.post_key(PhysicalKey::escape, Modifier::none);
    require(!business_card_shown(model), "Escape puts it away");
}


// A-gf-host-02-F14: a full queue drops pointer motion, not the records
// whose loss would leave state stuck.
void test_full_queue_keeps_control_records() {
    SurfaceInputQueue queue;
    SurfaceInputRecord move{};
    move.kind = SurfaceInputKind::pointer;
    move.action = SurfacePointerAction::move;
    for (std::size_t index = 0U; index < SurfaceInputQueue::maximum_records; ++index) {
        require(queue.post(move), "moves are admitted up to the limit");
    }
    require(!queue.post(move), "a move past the limit is dropped");
    SurfaceInputRecord wheel{};
    wheel.kind = SurfaceInputKind::wheel;
    require(!queue.post(wheel), "a wheel turn past the limit is dropped");
    SurfaceInputRecord release{};
    release.kind = SurfaceInputKind::pointer;
    release.action = SurfacePointerAction::up;
    require(queue.post(release), "a release is admitted past the motion limit");
    SurfaceInputRecord presented{};
    presented.kind = SurfaceInputKind::presented;
    require(queue.post(presented), "presented is admitted past the motion limit");
    require(queue.dropped() == 2U, "the dropped motion is counted");
}

// Hunt r48 C38: on a queue full even for control records, the level
// records (presented, focus, close and the rest) still enter; the newer
// one of a kind supersedes the older, so the newest state is taken.
void test_full_queue_keeps_level_records() {
    SurfaceInputQueue queue;
    SurfaceInputRecord release{};
    release.kind = SurfaceInputKind::pointer;
    release.action = SurfacePointerAction::up;
    SurfaceInputRecord focus{};
    focus.kind = SurfaceInputKind::focus;
    focus.down = true;
    require(queue.post(focus), "a focus record enters an empty queue");
    for (std::size_t index = 1U; index < SurfaceInputQueue::maximum_control_records; ++index) {
        require(queue.post(release), "control records are admitted up to their limit");
    }
    require(!queue.post(release), "a control record past the limit is dropped");
    SurfaceInputRecord presented{};
    presented.kind = SurfaceInputKind::presented;
    require(queue.post(presented), "presented enters a full queue");
    SurfaceInputRecord close{};
    close.kind = SurfaceInputKind::close;
    require(queue.post(close), "close enters a full queue");
    focus.down = false;
    require(queue.post(focus), "a newer focus enters a full queue");
    std::deque<SurfaceInputRecord> taken{};
    require(queue.take(taken, std::chrono::steady_clock::now()), "the records are taken");
    std::size_t focus_records = 0U;
    bool focus_lost = false;
    bool presented_taken = false;
    bool close_taken = false;
    for (const SurfaceInputRecord& record : taken) {
        if (record.kind == SurfaceInputKind::focus) {
            ++focus_records;
            focus_lost = !record.down;
        }
        if (record.kind == SurfaceInputKind::presented) presented_taken = true;
        if (record.kind == SurfaceInputKind::close) close_taken = true;
    }
    require(presented_taken && close_taken, "presented and close are not lost");
    require(focus_records == 1U && focus_lost, "the newer focus superseded the older one");
    require(taken.size() <= SurfaceInputQueue::maximum_control_records + 7U, "the queue stays bounded");
}

std::vector<presentation::PresentTraceRecord> trace_records(const presentation::PresentTrace& trace) {
    std::vector<presentation::PresentTraceRecord> records(trace.size());
    const std::size_t count = trace.fill(records);
    records.resize(count);
    return records;
}

// Every compose acquires the surface through the shim and presents it: the
// first acquire finds a new surface (age 0), later ones the same surface
// (age 1), and the trace follows the normative order.
void test_reference_trace() {
    TestWindow owned;
    Harness harness;
    static_cast<void>(harness.open(owned, "owned"));
    harness.post_pointer(SurfacePointerAction::move, Point{700.0, 100.0}, 0.0);
    harness.settle();
    const std::vector<presentation::PresentTraceRecord> records = trace_records(harness.host.trace);
    require(!records.empty(), "the reference records its presents");
    const presentation::PresentTraceCheck check = presentation::check_present_trace(records);
    require(check.passed(), "the reference trace follows the normative order (record " +
                                std::to_string(check.index) + ")");
    require(records[0].event == presentation::PresentTraceEvent::acquire && records[0].detail == 0U,
            "the first compose acquires a new surface");
    std::size_t presents = 0U;
    for (std::size_t index = 0U; index < records.size(); ++index) {
        const presentation::PresentTraceRecord& record = records[index];
        require(record.path == presentation::PresentPath::direct, "the surface is the direct path");
        if (record.event == presentation::PresentTraceEvent::acquire && index > 0U)
            require(record.detail == 1U, "the kept surface holds the frame before");
        if (record.event == presentation::PresentTraceEvent::present) ++presents;
    }
    require(presents == harness.host.presents, "each host present is one traced present");
    const HostCapabilities report = (*harness.runtime).capabilities();
    require(report.supports(HostCapability::reference_presentation) && report.supports(HostCapability::direct_buffers),
            "the manager reports itself as the reference");
    require(!report.supports(HostCapability::host_scroll), "host scroll stays off unless the policy turns it on");
}

// The native direct paths were retired; the window manager's is not. A
// policy naming "direct" changes nothing for it: the surface is still the
// direct path, and it still reports direct_buffers.
void test_reference_direct_survives_the_retirement() {
    Harness harness(false, true);
    const HostCapabilities report = (*harness.runtime).capabilities();
    require(report.supports(HostCapability::direct_buffers) && report.supports(HostCapability::reference_presentation),
            "the manager reports direct_buffers whatever the policy names");
    require(!report.supports(HostCapability::host_scroll), "naming direct turns nothing else on");
    const std::vector<presentation::PresentTraceRecord> records = trace_records(harness.host.trace);
    require(!records.empty(), "the manager presents");
    for (const presentation::PresentTraceRecord& record : records)
        require(record.path == presentation::PresentPath::direct, "every present is on the surface");
}

std::shared_ptr<gui_drawing::Bitmap> pattern_bitmap() {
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

// The reference host scroll: an owned window's canvas pans by whole pixels,
// the window's raster takes a scroll copy, and the manager moves the
// surface's pixels instead of composing the canvas again. The trace shows
// the scroll, and the surface then equals a whole compose of the scene.
void test_reference_host_scroll() {
    Harness harness(true);
    require((*harness.runtime).capabilities().supports(HostCapability::host_scroll),
            "the policy turns the reference host scroll on");
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("canvas.root"));
    (*root).set_background(Color::rgba(240, 240, 240));
    const std::shared_ptr<RasterCanvas> canvas = make_control<RasterCanvas>(StableId("canvas.view"));
    (*canvas).bitmap = pattern_bitmap();
    (*canvas).canvas_background = Color::rgba(23, 37, 51);
    // The automatic checker cell size follows the visible area, so a pan
    // under it repaints instead of copying (RasterCanvas::set_view); the
    // bitmap is opaque, so the grid is off.
    (*canvas).transparency_grid = false;
    (*canvas).set_requested_bounds(Rect{10.0, 10.0, 280.0, 180.0});
    (*root).add_child(canvas);
    SurfaceApplicationWindow entry;
    entry.stable_id = "canvas";
    entry.owner_id = "main";
    entry.options.title = "canvas";
    entry.options.initial_size = Size{300.0, 200.0};
    entry.options.minimum_size = Size{120.0, 80.0};
    entry.options.print_metrics_on_close = false;
    entry.model = std::make_unique<Window>(root, Size{300.0, 200.0});
    const HostWindowAdmission admission = (*(*harness.runtime).windowing).open(std::move(entry), true);
    require(admission.status.accepted(), "the canvas window opens");
    harness.settle();
    (*canvas).set_view(1.0, gui_drawing::PointF{0.0F, 0.0F});
    harness.settle();
    harness.host.trace.clear();
    (*canvas).set_view(1.0, gui_drawing::PointF{0.0F, 12.0F});
    harness.settle();
    const std::vector<presentation::PresentTraceRecord> records = trace_records(harness.host.trace);
    require(presentation::check_present_trace(records).passed(), "the scrolling trace follows the normative order");
    bool moved = false;
    for (std::size_t index = 0U; index < records.size(); ++index) {
        if (records[index].event == presentation::PresentTraceEvent::scroll) moved = true;
    }
    require(moved, "the pan moved the surface's pixels");
    require(harness.host.moves_received > 0U, "the host is handed the move");
    const std::vector<std::uint8_t> scrolled = harness.host.pixels;
    (*harness.runtime).damage_surface();
    harness.settle();
    require(harness.host.pixels == scrolled, "the moved surface equals a whole compose of the scene");
}

// Touch contacts (SurfaceInputKind::touch). The owned window's button is
// at client (20, 20, 120, 30): surface (270, 220) to (390, 250). It owns
// 4 u of touch padding (docs/user/touch-and-control-size.md), so surface
// y 253 is inside its padding and outside what it paints.
void test_touch_reaches_through_owned_padding() {
    TestWindow owned;
    Harness harness;
    harness.open(owned, "owned");
    harness.tap(7U, Point{330.0, 235.0});
    require(owned.clicks == 1, "a tap on the button clicks it");
    harness.click(Point{330.0, 253.0});
    require(owned.clicks == 1, "a mouse click in the button's owned padding misses it");
    harness.tap(7U, Point{330.0, 253.0}, 1000.0);
    require(owned.clicks == 2, "a tap there reaches it");
    require(harness.primary.clicks == 0, "the window under it is never pressed");
}

void test_touch_follows_the_window_it_went_down_on() {
    TestWindow owned;
    Harness harness;
    harness.open(owned, "owned");
    // Down on the owned window's button, lifted over the primary window:
    // the contact stays the owned window's, and leaving the slop it is a
    // pan, never a click of either button.
    harness.post_touch(SurfacePointerAction::down, 3U, Point{330.0, 235.0}, 0.0);
    harness.post_touch(SurfacePointerAction::move, 3U, Point{100.0, 60.0}, 20.0);
    harness.post_touch(SurfacePointerAction::up, 3U, Point{100.0, 60.0}, 40.0);
    harness.settle();
    require(owned.clicks == 0 && harness.primary.clicks == 0, "a contact that left the button clicks nothing");
    // A cancelled contact clicks nothing, and its identity is free again.
    harness.post_touch(SurfacePointerAction::down, 3U, Point{330.0, 235.0}, 1000.0);
    harness.post_touch(SurfacePointerAction::cancel, 3U, Point{330.0, 235.0}, 1010.0);
    harness.settle();
    require(owned.clicks == 0, "a cancelled tap clicks nothing");
    harness.tap(3U, Point{330.0, 235.0}, 2000.0);
    require(owned.clicks == 1, "the same identity taps again");
    // A down for an identity still down ends the first: the second taps.
    harness.post_touch(SurfacePointerAction::down, 4U, Point{100.0, 60.0}, 3000.0);
    harness.tap(4U, Point{330.0, 235.0}, 3100.0);
    require(owned.clicks == 2 && harness.primary.clicks == 0, "a repeated down starts a new contact");
}

void test_touch_steers_a_frame_drag() {
    TestWindow owned;
    Harness harness;
    harness.use_boxes();
    const HostWindowId window = harness.open(owned, "owned");
    harness.post_touch(SurfacePointerAction::down, 1U, Point{350.0, 186.0}, 0.0);
    // A second finger on the title bar while the first steers: ignored.
    harness.post_touch(SurfacePointerAction::down, 2U, Point{360.0, 186.0}, 5.0);
    harness.post_touch(SurfacePointerAction::move, 2U, Point{360.0, 400.0}, 10.0);
    harness.post_touch(SurfacePointerAction::up, 2U, Point{360.0, 400.0}, 15.0);
    harness.post_touch(SurfacePointerAction::move, 1U, Point{350.0, 236.0}, 20.0);
    harness.post_touch(SurfacePointerAction::up, 1U, Point{350.0, 236.0}, 30.0);
    harness.settle();
    require(harness.content(window) == (Rect{250.0, 250.0, 300.0, 200.0}),
            "a contact on the title bar drags the window, one contact at a time");
    // The drag moved the frame 50 down: the title bar spans y 223 to 250,
    // the close box x 510 to 550.
    harness.tap(5U, Point{530.0, 236.0}, 1000.0);
    require(owned.closed, "a tap on the close box closes");
}

// The capsule's close by three taps: a finger lifted over the capsule does
// not leave it, so the sequence the mouse makes is the one a finger makes.
void test_touch_capsule_close() {
    TestWindow owned;
    Harness harness;
    harness.use_capsule();
    harness.open(owned, "owned");
    harness.tap(1U, capsule_left, 0.0);
    harness.tap(1U, capsule_right, 100.0);
    require(!owned.closed, "two taps do not close");
    harness.tap(1U, capsule_help, 200.0);
    require(owned.closed, "the third tap closes the window");
}

// A host with no chrome of its own (a framebuffer) frames the primary
// window: it opens centred at its initial size, client (100, 100, 600,
// 400), title bar y 72 to 100, close box x 660 to 700. Its title bar
// moves it with the mouse and with a finger, and its close box ends it.
// Paint first, then display (owner, 2026-12-05): a window asked to show is
// neither composed nor activated until its first frame is painted, at its
// first open and again after a hide. Hunts the class: any path that makes a
// desk layer visible ahead of its raster.
bool in_scene(const Runtime& runtime, HostWindowId window) {
    std::vector<SurfaceDeskQuad> quads;
    runtime.desk.scene(quads);
    for (std::size_t index = 0U; index < quads.size(); ++index) {
        if (quads[index].window == window) return true;
    }
    return false;
}

void test_window_shown_after_its_first_frame() {
    TestWindow owned;
    Harness harness;
    Runtime& runtime = *harness.runtime;
    const HostWindowAdmission admission =
        (*runtime.windowing).open(window_entry(owned, "owned", "main", Size{300.0, 200.0}), true);
    require(admission.status.accepted(), "an owned window opens");
    const HostWindowId window = admission.window;
    require(runtime.desk.visible(window) && runtime.desk.paints(window), "asked to show, it paints");
    require(!runtime.desk.shown(window) && !in_scene(runtime, window), "not composed before its first frame");
    require(runtime.desk.active() != window, "not activated before its first frame");
    harness.settle();
    require(runtime.desk.shown(window) && in_scene(runtime, window), "composed once its first frame is painted");
    require(runtime.desk.active() == window, "activated once shown");
    require(harness.host.rgb(249U, 300U) == runtime.desk.theme().border_active, "its edge is on the surface");
    NativeWindow* native = nullptr;
    for (std::size_t index = 0U; index < runtime.windows.size(); ++index) {
        if ((*runtime.windows[index]).window_id == window) native = runtime.windows[index].get();
    }
    require(native != nullptr, "the window is the runtime's");
    (*native).set_visible(false);
    harness.settle();
    require(!runtime.desk.visible(window) && !in_scene(runtime, window), "hidden");
    (*native).set_visible(true);
    require(!runtime.desk.shown(window) && !in_scene(runtime, window), "shown again only after a fresh frame");
    harness.settle();
    require(runtime.desk.shown(window) && in_scene(runtime, window), "composed after its fresh frame");
}

void test_framed_primary_window() {
    Harness harness(false, false, true);
    const HostWindowId window = (*(*harness.runtime).windows[0]).window_id;
    require((*harness.runtime).desk.framed(window), "the primary window has a frame");
    require(harness.content(window) == (Rect{100.0, 100.0, 600.0, 400.0}), "centred at its initial size");
    require(harness.host.rgb(10U, 10U) == (*harness.runtime).desk.theme().background,
            "the surface around it is the desk's background");
    harness.post_pointer(SurfacePointerAction::move, Point{300.0, 86.0}, 0.0);
    harness.post_pointer(SurfacePointerAction::down, Point{300.0, 86.0}, 0.0);
    harness.post_pointer(SurfacePointerAction::move, Point{300.0, 136.0}, 10.0);
    harness.post_pointer(SurfacePointerAction::up, Point{300.0, 136.0}, 20.0);
    harness.settle();
    require(harness.content(window) == (Rect{100.0, 150.0, 600.0, 400.0}), "the mouse drags it by its title bar");
    // The title bar is now y 122 to 150.
    harness.post_touch(SurfacePointerAction::down, 1U, Point{300.0, 136.0}, 100.0);
    harness.post_touch(SurfacePointerAction::move, 1U, Point{260.0, 136.0}, 110.0);
    harness.post_touch(SurfacePointerAction::up, 1U, Point{260.0, 136.0}, 120.0);
    harness.settle();
    require(harness.content(window) == (Rect{60.0, 150.0, 600.0, 400.0}), "a finger drags it by its title bar");
    // The close box is now x 620 to 660, y 122 to 150.
    harness.tap(2U, Point{640.0, 136.0}, 1000.0);
    require(harness.primary.closed, "its close box closes it, ending the run");
}

// A control whose paint is refused memory while `refusals` lasts (the
// refusal injected in the paint path, as an allocation the fixed region
// refuses throws it), or throws another error while `breaks` is set.
class RefusingProbe final : public Control {
public:
    explicit RefusingProbe(StableId id) : Control(std::move(id)) {}
    void on_paint(Painter&, Rect) override {
        if (breaks) throw std::runtime_error("the probe is broken");
        if (refusals > 0) {
            --refusals;
            throw std::bad_alloc();
        }
        ++painted;
    }
    int refusals{};
    bool breaks{};
    int painted{};
};

// window_entry's window, owned by "main", with the probe below its button.
SurfaceApplicationWindow refusing_entry(TestWindow& state, std::shared_ptr<RefusingProbe>& probe) {
    const Size size{300.0, 200.0};
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("refusing.root"));
    state.button = make_control<Button>(StableId("refusing.button"), std::string("Press"));
    (*state.button).set_bounds({20.0, 20.0, 120.0, 30.0});
    (*root).add_child(state.button);
    probe = make_control<RefusingProbe>(StableId("refusing.probe"));
    (*probe).set_bounds({20.0, 80.0, 200.0, 60.0});
    (*root).add_child(probe);
    SurfaceApplicationWindow entry;
    entry.stable_id = "refusing";
    entry.owner_id = "main";
    entry.options.title = entry.stable_id;
    entry.options.initial_size = size;
    entry.options.minimum_size = Size{120.0, 80.0};
    entry.options.print_metrics_on_close = false;
    entry.options.closed = MarkClosed{&state.closed};
    entry.model = std::make_unique<Window>(root, size);
    return entry;
}

// The pressure hook, then degrade on refusal (Runtime::yield_caches_to_pressure,
// drop_refused_frames): a draw whose memory is refused once is served by
// the retry after the caches yield, so no frame is dropped; refused twice
// (the negative control: the retry is refused too) the frame is dropped,
// a later draw is owed, and the run draws again; it never stops. The last
// control: an error that is not a refusal still leaves the turn, so the
// recovery is the refusal's alone.
void test_refused_frame_draws_again() {
    TestWindow owned;
    std::shared_ptr<RefusingProbe> probe;
    Harness harness;
    Runtime& runtime = *harness.runtime;
    const HostWindowAdmission admission = (*runtime.windowing).open(refusing_entry(owned, probe), true);
    require(admission.status.accepted(), "the refusing window opens");
    harness.settle();
    require((*probe).painted > 0 && runtime.refused_frames() == 0U && runtime.pressure_yields() == 0U,
            "it painted, nothing refused");
    // One refusal: the caches yield and the retry draws the frame.
    int painted = (*probe).painted;
    (*probe).refusals = 1;
    (*probe).invalidate(Dirty::paint);
    harness.host.queue.wake();
    runtime.step();
    require(runtime.pressure_yields() == 1U, "the refusal asks the caches to yield");
    require(runtime.refused_frames() == 0U && (*probe).painted > painted, "the retry draws, no frame is dropped");
    // The control: refused twice, the retry is refused too and the frame
    // is dropped.
    painted = (*probe).painted;
    const std::uint64_t presents = harness.host.presents;
    (*probe).refusals = 2;
    (*probe).invalidate(Dirty::paint);
    harness.host.queue.wake();
    runtime.step(); // the refused frame: dropped, not thrown
    require(runtime.pressure_yields() == 2U, "the caches yield before the drop");
    require(runtime.refused_frames() == 1U, "the refused frame is counted");
    require(runtime.turn_wait().has_value(), "a later draw is owed");
    harness.settle();
    require((*probe).painted > painted, "the window paints again after the refusal");
    require(harness.host.presents > presents, "and its frame is composed");
    require(harness.host.rgb(249U, 300U) == runtime.desk.theme().border_active, "the window is on the surface");
    require(runtime.refused_frames() == 1U, "one double refusal, one dropped frame");
    // The same window, again: a second double refusal is recovered the
    // same way.
    (*probe).refusals = 2;
    (*probe).invalidate(Dirty::paint);
    harness.settle();
    require(runtime.refused_frames() == 2U && (*probe).painted > painted + 1, "a second refusal recovers too");
    // The control.
    (*probe).breaks = true;
    (*probe).invalidate(Dirty::paint);
    harness.host.queue.wake();
    bool thrown = false;
    try {
        runtime.step();
    } catch (const std::runtime_error&) {
        thrown = true;
    }
    (*probe).breaks = false;
    require(thrown && runtime.refused_frames() == 2U, "an error that is not a refusal is not taken for one");
}

// A root whose layout is refused memory while `refusals` lasts (the
// refusal injected in the layout an attach or a resize makes: a resize lays
// out under the host session's delivery, behind its fail-fast gate, which
// takes the refusal for the turn, HostDispatchError::memory_refused), or
// throws another error while `breaks` is set. The run-level split of the
// same two classes is surface_region_windows_tests'
// test_failed_turn_ends_the_run.
class RefusingRoot final : public Panel {
public:
    explicit RefusingRoot(StableId id) : Panel(std::move(id)) {}
    void arrange(Rect final_bounds) override {
        if (breaks) throw std::runtime_error("the root is broken");
        if (refusals > 0) {
            --refusals;
            ++refused;
            throw std::bad_alloc();
        }
        ++arranged;
        Panel::arrange(final_bounds);
    }
    int refusals{};
    int refused{};
    int arranged{};
    bool breaks{};
};

SurfaceApplicationWindow refusing_root_entry(TestWindow& state, std::shared_ptr<RefusingRoot>& root,
                                             std::string stable_id) {
    const Size size{300.0, 200.0};
    root = make_control<RefusingRoot>(StableId(stable_id + ".root"));
    state.button = make_control<Button>(StableId(stable_id + ".button"), std::string("Press"));
    (*state.button).set_bounds({20.0, 20.0, 120.0, 30.0});
    (*root).add_child(state.button);
    SurfaceApplicationWindow entry;
    entry.stable_id = std::move(stable_id);
    entry.owner_id = "main";
    entry.options.title = entry.stable_id;
    entry.options.initial_size = size;
    entry.options.minimum_size = Size{120.0, 80.0};
    entry.options.print_metrics_on_close = false;
    entry.options.closed = MarkClosed{&state.closed};
    entry.model = std::make_unique<Window>(root, size);
    return entry;
}

// The window manager's other paths take a refusal as the draw does
// (NativeWindow::update, attach, Runtime::handle_refusing): a window whose
// opening is refused twice opens anyway, owes its attach and draws at a later
// turn; a resize refused once is served by the retry after the caches
// yield; refused twice it is owed, the frame dropped, and the window takes
// the new size and draws at a later turn. The run never stops. The control,
// the mode broken_open (cmake/expect_fail_fast.cmake): an error that is not
// a refusal at the opening is not taken for one; it ends the process at the
// host session's gate (gui_forms 5da45e461: memory refusals recover in
// place, every other error ends the program).
void test_refused_open_and_resize_draw_again() {
    TestWindow owned;
    std::shared_ptr<RefusingRoot> root;
    Harness harness;
    Runtime& runtime = *harness.runtime;
    // The opening, refused twice.
    SurfaceApplicationWindow entry = refusing_root_entry(owned, root, "refused.open");
    (*root).refusals = 2;
    const HostWindowAdmission admission = (*runtime.windowing).open(std::move(entry), true);
    require(admission.status.accepted(), "a window whose opening is refused still opens");
    harness.host.queue.wake();
    runtime.step();
    require((*root).refused == 2, "the refusal was injected while the window opened");
    require(runtime.pressure_yields() >= 1U && runtime.refused_frames() >= 1U,
            "the caches yielded and the frame was dropped, not the run");
    harness.settle();
    harness.settle();
    const HostWindowId window = admission.window;
    require((*root).arranged > 0, "the window was laid out at a later turn");
    require(runtime.desk.shown(window) && harness.host.rgb(249U, 300U) == runtime.desk.theme().border_active,
            "and drawn on the surface");
    // A resize refused once: the retry serves it, nothing is dropped.
    const std::uint64_t yields = runtime.pressure_yields();
    const std::uint64_t dropped = runtime.refused_frames();
    SurfaceInputRecord region;
    region.kind = SurfaceInputKind::region;
    region.request = window.value;
    region.position = Point{250.0, 200.0};
    region.extent = Size{260.0, 180.0};
    (*root).refusals = 1;
    static_cast<void>(harness.host.queue.post(region));
    harness.settle();
    require((*root).refused == 3 && runtime.pressure_yields() == yields + 1U, "the resize's refusal yields the caches");
    require(runtime.refused_frames() == dropped, "the retry serves it, no frame is dropped");
    require(harness.content(window) == (Rect{250.0, 200.0, 260.0, 180.0}), "the window has the new size");
    // The class: what the manager records as delivered is what the model
    // holds (a refused delivery recorded as made left the model at the old
    // size, and the retry sent nothing).
    NativeWindow* const resized = runtime.window(window);
    require(resized != nullptr && (*(*resized).entry.model).client_size() == (Size{260.0, 180.0}),
            "the model has the size the manager recorded");
    // A resize refused twice: owed, the frame dropped, then made.
    region.extent = Size{240.0, 160.0};
    (*root).refusals = 2;
    static_cast<void>(harness.host.queue.post(region));
    harness.host.queue.wake();
    runtime.step();
    require((*root).refused == 5 && runtime.refused_frames() == dropped + 1U, "refused twice, the frame is dropped");
    harness.settle();
    harness.settle();
    NativeWindow* native = runtime.window(window);
    require(native != nullptr && (*native).content.width == 240.0 && (*native).content.height == 160.0,
            "the owed resize is made at a later turn");
    require((*(*native).entry.model).client_size() == (Size{240.0, 160.0}),
            "and the model has it, not the size before the refusals");
    require(harness.host.rgb(249U, 300U) == runtime.desk.theme().border_active, "and the window drawn again");
}

// The control of test_refused_open_and_resize_draw_again: a root that
// throws an error that is not a refusal while its window opens. The open
// must end the process through the fail-fast path, never survive it.
void broken_open_mode() {
    TestWindow broken;
    std::shared_ptr<RefusingRoot> broken_root;
    Harness harness;
    Runtime& runtime = *harness.runtime;
    SurfaceApplicationWindow broken_entry = refusing_root_entry(broken, broken_root, "broken.open");
    (*broken_root).breaks = true;
    const HostWindowAdmission refused = (*runtime.windowing).open(std::move(broken_entry), true);
    std::cout << "survived: the open returned, accepted " << (refused.status.accepted() ? 1 : 0) << '\n';
}

} // namespace

int main(int argc, char** argv) {
    const std::string_view mode = argc > 1 ? std::string_view(argv[1]) : std::string_view();
    if (mode == "broken_open") {
        broken_open_mode();
        return EXIT_SUCCESS;
    }
    if (!mode.empty()) {
        std::cerr << "usage: gui_forms_surface_window_manager_tests [broken_open]\n";
        return 2;
    }
    try {
        test_full_queue_keeps_control_records();
    test_full_queue_keeps_level_records();
        test_compose_and_damage();
        test_resize_by_grip();
        test_minimize_maximize_restore();
        test_close_box();
        test_focus_order();
        test_modal_blocking();
        test_modal_begun_during_a_press();
        test_nested_loop_takes_the_rest_of_the_batch();
        test_capsule_three_click_close();
        test_capsule_left_half();
        test_capsule_right_half_moves();
        test_capsule_help_and_keyboard();
        test_capsule_help_shows_business_card();
        test_reference_trace();
        test_reference_host_scroll();
        test_reference_direct_survives_the_retirement();
        test_touch_reaches_through_owned_padding();
        test_touch_follows_the_window_it_went_down_on();
        test_touch_steers_a_frame_drag();
        test_touch_capsule_close();
        test_framed_primary_window();
        test_window_shown_after_its_first_frame();
        test_refused_frame_draws_again();
        test_refused_open_and_resize_draw_again();
    } catch (const std::exception& error) {
        std::cerr << "surface window manager tests failed: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "surface window manager tests passed\n";
    return EXIT_SUCCESS;
}
