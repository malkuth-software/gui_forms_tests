// The window manager on a region host (src/host/surface/manager/
// surface_host.hpp, presents_windows; the static web build's host): one
// program, N windows, each bound to an area of the host's (a page
// element). For every N tried, each window lays out to its own area, draws
// into its own raster and is presented on its own, with nothing composed;
// pointer input reaches only the window under it, and keys only the window
// last pressed; a new area lays the window out again and presents it
// whole; and the run is made in turns that never wait
// (start_surface_application, turn_surface_application), each owing the
// next turn only when work is due.

#include "src/host/surface/manager/surface_manager_internal.hpp"
#include "gui_forms/canvas.hpp"
#include "support/test_paths.hpp"
#include "src/render/skia/executor/sealed_pages.hpp"
#if defined(__EMSCRIPTEN__)
#include "src/host/web/fonts/sealed_pages_web.hpp"
#endif

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

#include <chrono>
#include <cstdio>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace gui_forms;
using namespace gui_forms::host;
using namespace gui_forms::host::surface_detail;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

// What the host saw of one window.
struct HostWindow final {
    std::string stable_id;
    Rect area{};
    bool shown{};
    std::uint32_t raster_width{};
    std::uint32_t raster_height{};
    std::uint64_t presents{};
    std::uint64_t presented_pixels{};
    // The device rectangles of the last present.
    std::vector<SurfaceDeviceRect> last_damage{};
};

// A page with an element per window: the areas are given, every present is
// recorded per window, and nothing is ever composed.
class RegionHost final : public SurfaceHost {
public:
    [[nodiscard]] HostCapabilities capabilities() const override {
        return {HostCapabilities::current_protocol_version, "test-regions",
                HostCapability::lifecycle | HostCapability::scale_notifications | HostCapability::monitor_geometry |
                    HostCapability::scheduled_wake | HostCapability::pointer_input | HostCapability::keyboard_input |
                    HostCapability::text_composition | HostCapability::pointer_capture | HostCapability::cursor |
                    HostCapability::clipboard | HostCapability::runtime_windows | HostCapability::transient_surfaces,
                pc_key_map()};
    }
    [[nodiscard]] bool draws_cursor() const noexcept override { return true; }
    [[nodiscard]] std::string_view monitor_id() const noexcept override { return "test-regions"; }
    [[nodiscard]] std::filesystem::path fonts_directory() const override {
        return std::filesystem::path(GUI_FORMS_TEST_FONT_DIR);
    }
    [[nodiscard]] gui_forms::detail::SealedPageFunctions sealed_pages() const noexcept override {
#if defined(_WIN32)
        return windows_sealed_pages();
#elif defined(__EMSCRIPTEN__)
        // The static web build's own (GUI_FORMS_WEB_STATIC), under node.
        return gui_forms::host::web_sealed_pages();
#else
        return posix_sealed_pages();
#endif
    }
    SurfaceHostStart start() override {
        SurfaceHostStart start{};
        start.extent = Size{1200.0, 3000.0};
        start.scale = 2.0;
        return start;
    }
    [[nodiscard]] SurfaceInputQueue& input() noexcept override { return queue; }
    SurfaceView acquire_surface(std::uint32_t, std::uint32_t) override {
        ++acquired;
        return {};
    }
    SurfacePresentResult present(std::span<const SurfaceDeviceRect>, std::span<const SurfaceMove>) override {
        ++composed_presents;
        return SurfacePresentResult::failed;
    }
    [[nodiscard]] bool presents_windows() const noexcept override { return true; }
    std::optional<Rect> bind_window(std::string_view stable_id, HostWindowId window) override {
        const std::map<std::string, Rect>::const_iterator found = areas.find(std::string(stable_id));
        if (found == areas.end()) return std::nullopt;
        HostWindow& seen = windows[window.value];
        seen.stable_id = std::string(stable_id);
        return (*found).second;
    }
    SurfacePresentResult present_window(HostWindowId window, const SurfaceView& raster,
                                        std::span<const SurfaceDeviceRect> damage, bool) override {
        HostWindow& seen = windows[window.value];
        require(raster.pixels != nullptr && !damage.empty(), "a present carries its raster and its damage");
        for (const SurfaceDeviceRect& rect : damage) {
            require(rect.left >= 0 && rect.top >= 0 && rect.right <= static_cast<std::int32_t>(raster.width) &&
                        rect.bottom <= static_cast<std::int32_t>(raster.height) && !rect.empty(),
                    "every rectangle lies within the window's own raster");
            seen.presented_pixels += static_cast<std::uint64_t>(rect.right - rect.left) *
                                     static_cast<std::uint64_t>(rect.bottom - rect.top);
        }
        seen.raster_width = raster.width;
        seen.raster_height = raster.height;
        seen.last_damage.assign(damage.begin(), damage.end());
        ++seen.presents;
        return SurfacePresentResult::presented;
    }
    void place_window(HostWindowId window, Rect area, bool shown) override {
        HostWindow& seen = windows[window.value];
        seen.area = area;
        seen.shown = shown;
    }
    void want_frames(bool) override {}
    void set_title(std::string_view) override {}
    void set_cursor(CursorKind) override {}
    void pointer_capture(bool) override {}
    void write_clipboard(std::string_view) override {}
    void place_text_input(Rect, bool) override {}
    void toggle_full_screen() override {}
    HostServiceStatus start_dialog(const HostDialogRequest&, std::uint64_t) override {
        return {HostServiceError::unsupported};
    }

    // The window the host knows by `stable_id`, and its identity.
    [[nodiscard]] std::uint64_t id_of(const std::string& stable_id) const {
        for (const std::pair<const std::uint64_t, HostWindow>& entry : windows) {
            if (entry.second.stable_id == stable_id) return entry.first;
        }
        throw std::runtime_error("no window " + stable_id);
    }

    SurfaceInputQueue queue;
    std::map<std::string, Rect> areas;
    std::map<std::uint64_t, HostWindow> windows;
    std::uint64_t acquired{};
    std::uint64_t composed_presents{};
};

struct CountClicks final {
    int* count;
    void operator()(ButtonBase&) const { ++(*count); }
};

// One window's content: a button at (20, 20, 120, 30), and a panel that
// records its size at each layout.
struct RecordingPanel final : public Panel {
    using Panel::Panel;
    void arrange(Rect final_bounds) override {
        laid_out = Size{final_bounds.width, final_bounds.height};
        ++layouts;
        Panel::arrange(final_bounds);
    }
    Size laid_out{};
    int layouts{};
};

struct RegionWindow final {
    std::shared_ptr<RecordingPanel> root;
    std::shared_ptr<Button> button;
    SubscriptionToken token;
    int clicks{};
};

SurfaceApplicationWindow region_entry(RegionWindow& state, const std::string& stable_id, const std::string& owner) {
    state.root = make_control<RecordingPanel>(StableId(stable_id + ".root"));
    state.button = make_control<Button>(StableId(stable_id + ".button"), std::string("Press"));
    (*state.button).set_bounds({20.0, 20.0, 120.0, 30.0});
    (*state.root).add_child(state.button);
    state.token = (*state.button).clicked().subscribe(CountClicks{&state.clicks});
    SurfaceApplicationWindow entry;
    entry.stable_id = stable_id;
    entry.owner_id = owner;
    entry.options.title = stable_id;
    entry.options.initial_size = Size{640.0, 480.0};
    entry.options.print_metrics_on_close = false;
    entry.model = std::make_unique<Window>(state.root, Size{640.0, 480.0});
    return entry;
}

// Turns until none is owed at once (a few at most); fails past 64.
void settle() {
    for (int turn = 0; turn < 64; ++turn) {
        std::optional<std::chrono::milliseconds> next{};
        require(turn_surface_application(next), "the run continues");
        if (!next.has_value() || (*next).count() > 0) return;
    }
    throw std::runtime_error("turns are owed without end");
}

void post_pointer(RegionHost& host, SurfacePointerAction action, Point position) {
    SurfaceInputRecord record;
    record.kind = SurfaceInputKind::pointer;
    record.action = action;
    record.position = position;
    record.button = action == SurfacePointerAction::move ? PointerButton::none : PointerButton::primary;
    static_cast<void>(host.queue.post(record));
}

void click(RegionHost& host, Point position) {
    post_pointer(host, SurfacePointerAction::move, position);
    post_pointer(host, SurfacePointerAction::down, position);
    post_pointer(host, SurfacePointerAction::up, position);
    settle();
}

// N windows in N areas of one document, stacked down the page with gaps.
void test_regions(std::size_t count) {
    std::vector<RegionWindow> states(count);
    RegionHost host;
    std::vector<std::string> ids;
    for (std::size_t index = 0U; index < count; ++index) {
        ids.push_back("region." + std::to_string(index));
        const double width = 300.0 + 40.0 * static_cast<double>(index);
        const double height = 160.0 + 20.0 * static_cast<double>(index);
        host.areas[ids.back()] = Rect{50.0 + 10.0 * static_cast<double>(index), 100.0 + 400.0 * static_cast<double>(index),
                                      width, height};
    }
    std::vector<SurfaceApplicationWindow> entries;
    for (std::size_t index = 0U; index < count; ++index) {
        entries.push_back(region_entry(states[index], ids[index], index == 0U ? "" : ids[0]));
    }
    require(start_surface_application(host, std::move(entries), {}) == 0, "the run starts with every window");
    settle();
    const std::string where = " (" + std::to_string(count) + " windows)";
    require(host.acquired == 0U && host.composed_presents == 0U, "nothing is composed on a region host" + where);
    for (std::size_t index = 0U; index < count; ++index) {
        const HostWindow& seen = host.windows[host.id_of(ids[index])];
        const Rect area = host.areas[ids[index]];
        require(seen.shown && seen.area == area, "each window is placed in its own area" + where);
        require((*states[index].root).laid_out == (Size{area.width, area.height}),
                "each window lays out to its own area" + where);
        require(seen.presents >= 1U && seen.raster_width == static_cast<std::uint32_t>(area.width * 2.0) &&
                    seen.raster_height == static_cast<std::uint32_t>(area.height * 2.0),
                "each window draws its own raster at the host's scale" + where);
    }
    // Clicking each window's button (desk coordinates: its area's origin plus
    // the button's) counts on that window alone.
    for (std::size_t index = 0U; index < count; ++index) {
        const Rect area = host.areas[ids[index]];
        click(host, Point{area.x + 40.0, area.y + 35.0});
        for (std::size_t other = 0U; other < count; ++other) {
            require(states[other].clicks == (other <= index ? 1 : 0), "a press reaches only the window under it" + where);
        }
    }
    // A click between areas reaches none.
    click(host, Point{20.0, 20.0});
    for (std::size_t other = 0U; other < count; ++other) {
        require(states[other].clicks == 1, "a press outside every area reaches none" + where);
    }
    // The space key presses the focused button of the window last pressed.
    const std::size_t last = count - 1U;
    const Rect last_area = host.areas[ids[last]];
    click(host, Point{last_area.x + 40.0, last_area.y + 35.0});
    for (const bool down : {true, false}) {
        SurfaceInputRecord key;
        key.kind = SurfaceInputKind::key;
        key.physical_key = 0x2CU; // HID Space
        key.down = down;
        static_cast<void>(host.queue.post(key));
    }
    settle();
    require(states[last].clicks == 3, "keys go to the window last pressed" + where);
    for (std::size_t other = 0U; other + 1U < count; ++other) {
        require(states[other].clicks == 1, "and to no other" + where);
    }
    // Nothing changed: a turn presents nothing.
    std::vector<std::uint64_t> before;
    for (std::size_t index = 0U; index < count; ++index) before.push_back(host.windows[host.id_of(ids[index])].presents);
    host.queue.wake();
    settle();
    for (std::size_t index = 0U; index < count; ++index) {
        require(host.windows[host.id_of(ids[index])].presents == before[index], "an idle turn presents nothing" + where);
    }
    // The first window's element grows: it alone lays out again, at the new
    // size, and is presented whole.
    const std::uint64_t first = host.id_of(ids[0]);
    const int others_layouts = count > 1U ? (*states[1].root).layouts : 0;
    SurfaceInputRecord region;
    region.kind = SurfaceInputKind::region;
    region.request = first;
    region.position = Point{70.0, 90.0};
    region.extent = Size{500.0, 250.0};
    static_cast<void>(host.queue.post(region));
    settle();
    const HostWindow& grown = host.windows[first];
    require(grown.area == (Rect{70.0, 90.0, 500.0, 250.0}), "a new area places the window again" + where);
    require((*states[0].root).laid_out == (Size{500.0, 250.0}), "and lays it out at the new size" + where);
    require(grown.raster_width == 1000U && grown.raster_height == 500U && grown.last_damage.size() == 1U &&
                grown.last_damage[0].left == 0 && grown.last_damage[0].top == 0 &&
                grown.last_damage[0].right == 1000 && grown.last_damage[0].bottom == 500,
            "and presents its new raster whole" + where);
    if (count > 1U) {
        require((*states[1].root).layouts == others_layouts, "the other windows are not laid out again" + where);
    }
    // The moved window takes input at its new place.
    const int before_move_click = states[0].clicks;
    click(host, Point{70.0 + 40.0, 90.0 + 35.0});
    require(states[0].clicks == before_move_click + 1, "input follows the new area" + where);
    end_surface_application();
}

// A window whose layout throws while `breaks` lasts: a refusal
// (std::bad_alloc) when `refuses`, else std::invalid_argument with `text`
// (a layout callback that fails, as a control refusing bounds computed
// from a narrow area does).
struct BreakingPanel final : public Panel {
    using Panel::Panel;
    void arrange(Rect final_bounds) override {
        ++layouts;
        if (breaks > 0) {
            --breaks;
            if (refuses) throw std::bad_alloc();
            throw std::invalid_argument(text);
        }
        Panel::arrange(final_bounds);
    }
    int breaks{};
    int layouts{};
    bool refuses{};
    std::string text{"the panel is broken"};
};

// A click handler whose memory is refused while `refusals` lasts (the
// refusal injected under the host session's delivery, behind its fail-fast
// gate, as an allocation the fixed region refuses throws it); else counts.
struct RefusingClicks final {
    int* refusals;
    int* clicks;
    void operator()(ButtonBase&) const {
        if (*refusals > 0) {
            --(*refusals);
            throw std::bad_alloc();
        }
        ++(*clicks);
    }
};

// Turns until the window presents past `before`: a refusal's dropped frame
// is drawn again after the refusal's wait (Runtime::drop_refused_frames).
bool presents_again(RegionHost& host, std::uint64_t window, std::uint64_t before) {
    for (int attempt = 0; attempt < 40; ++attempt) {
        host.queue.wake();
        settle();
        if (host.windows[window].presents > before) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    return false;
}

// How often `needle` occurs in `text`.
std::size_t occurrences(const std::string& text, const std::string& needle) {
    std::size_t count = 0U;
    for (std::size_t at = text.find(needle); at != std::string::npos; at = text.find(needle, at + needle.size())) {
        ++count;
    }
    return count;
}

// The process's standard error, captured below the C++ streams: the
// surface manager says its failures through stxlib's console (gui_forms
// 70a112210, write_console_line), which writes the standard error handle
// itself, so std::cerr's buffer never sees them. While it lives, standard
// error goes to a temporary file; text() restores it and reads the file.
class StandardErrorCapture final {
public:
    StandardErrorCapture() {
        std::fflush(stderr);
        std::cerr.flush();
#if defined(_WIN32)
        wchar_t folder[MAX_PATH + 1U]{};
        wchar_t name[MAX_PATH + 1U]{};
        if (GetTempPathW(MAX_PATH + 1U, folder) != 0U && GetTempFileNameW(folder, L"gfe", 0U, name) != 0U) {
            file_ = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        }
        saved_ = GetStdHandle(STD_ERROR_HANDLE);
        capturing_ = file_ != INVALID_HANDLE_VALUE && SetStdHandle(STD_ERROR_HANDLE, file_) != 0;
#else
        file_ = std::tmpfile();
        saved_ = ::dup(STDERR_FILENO);
        capturing_ = file_ != nullptr && saved_ >= 0 && ::dup2(::fileno(file_), STDERR_FILENO) >= 0;
#endif
    }
    StandardErrorCapture(const StandardErrorCapture&) = delete;
    StandardErrorCapture& operator=(const StandardErrorCapture&) = delete;
    ~StandardErrorCapture() {
        restore();
#if defined(_WIN32)
        if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_);
#else
        if (file_ != nullptr) std::fclose(file_);
        if (saved_ >= 0) ::close(saved_);
#endif
    }

    // Everything written to standard error since the capture began; the
    // standard error is the process's own again.
    [[nodiscard]] std::string text() {
        restore();
        std::string said{};
        char buffer[4096];
#if defined(_WIN32)
        if (file_ == INVALID_HANDLE_VALUE || SetFilePointer(file_, 0, nullptr, FILE_BEGIN) == INVALID_SET_FILE_POINTER) {
            return said;
        }
        DWORD read = 0U;
        while (ReadFile(file_, buffer, sizeof buffer, &read, nullptr) != 0 && read != 0U) said.append(buffer, read);
#else
        if (file_ == nullptr) return said;
        std::rewind(file_);
        for (std::size_t read = std::fread(buffer, 1U, sizeof buffer, file_); read != 0U;
             read = std::fread(buffer, 1U, sizeof buffer, file_)) {
            said.append(buffer, read);
        }
#endif
        return said;
    }

private:
    void restore() {
        if (!capturing_) return;
        capturing_ = false;
        std::fflush(stderr);
        std::cerr.flush();
#if defined(_WIN32)
        SetStdHandle(STD_ERROR_HANDLE, saved_);
#else
        ::dup2(saved_, STDERR_FILENO);
#endif
    }

#if defined(_WIN32)
    HANDLE file_{INVALID_HANDLE_VALUE};
    HANDLE saved_{nullptr};
#else
    std::FILE* file_{nullptr};
    int saved_{-1};
#endif
    bool capturing_{};
};

// The owner's rule (2026-12-29): a memory refusal recovers in place, and
// every other error ends the program (the recovery from that is a nested
// instance's restart, not a retry in the run). Two classes, each the
// other's control, through the run's own turns (turn_surface_application):
// - A refusal is stopped on its way to the turn: by a fail-fast gate
//   between the turn and the allocation (the host session's delivery, an
//   event's handler), or taken for a failure. A refused layout and a
//   refused click handler each leave the run going; the window presents
//   again and takes input, and the refused click is dropped, not repeated.
// - A failure that is not a refusal is retried or swallowed. A layout that
//   throws std::invalid_argument ends the run: the turn returns false, owes
//   no turn, and the failure is said once on the standard error.
// surface_window_manager_tests holds the same split one level down, on the
// window manager's step (test_refused_frame_draws_again,
// test_refused_open_and_resize_draw_again).
void test_failed_turn_ends_the_run() {
    RegionHost host;
    host.areas["failing"] = Rect{40.0, 60.0, 320.0, 200.0};
    std::shared_ptr<BreakingPanel> root = make_control<BreakingPanel>(StableId("failing.root"));
    std::shared_ptr<Button> button = make_control<Button>(StableId("failing.button"), std::string("Press"));
    (*button).set_bounds({20.0, 20.0, 120.0, 30.0});
    (*root).add_child(button);
    int clicks = 0;
    int refused_clicks = 0;
    SubscriptionToken token = (*button).clicked().subscribe(RefusingClicks{&refused_clicks, &clicks});
    std::vector<SurfaceApplicationWindow> entries;
    SurfaceApplicationWindow entry;
    entry.stable_id = "failing";
    entry.options.title = "failing";
    entry.options.initial_size = Size{640.0, 480.0};
    entry.options.print_metrics_on_close = false;
    entry.model = std::make_unique<Window>(root, Size{640.0, 480.0});
    entries.push_back(std::move(entry));
    require(start_surface_application(host, std::move(entries), {}) == 0, "the failing window's run starts");
    settle();
    const std::uint64_t window = host.id_of("failing");
    StandardErrorCapture said{};
    // The control: a refused layout leaves the run going, and the window
    // presents again and takes a press once the refusal passes.
    (*root).refuses = true;
    (*root).breaks = 1;
    (*root).invalidate(Dirty::arrange | Dirty::paint);
    const std::uint64_t presents = host.windows[window].presents;
    host.queue.wake();
    std::optional<std::chrono::milliseconds> next{};
    require(turn_surface_application(next), "a refused turn does not end the run");
    host.queue.wake();
    settle();
    require((*root).breaks == 0 && host.windows[window].presents > presents,
            "the window presents again after the refusal");
    const Rect area = host.areas["failing"];
    click(host, Point{area.x + 40.0, area.y + 35.0});
    require(clicks == 1, "the window takes input after the refusal");
    // A refusal under the delivery: the click handler is refused once.
    refused_clicks = 1;
    const std::uint64_t before_refused_click = host.windows[window].presents;
    click(host, Point{area.x + 40.0, area.y + 35.0});
    require(refused_clicks == 0 && clicks == 1, "the refused click reached the handler and was dropped");
    require(presents_again(host, window, before_refused_click), "the window presents again after the refused click");
    click(host, Point{area.x + 40.0, area.y + 35.0});
    require(clicks == 2, "the window takes input after the refused click");
    // The class: a layout that fails otherwise ends the run, said once.
    (*root).refuses = false;
    (*root).breaks = 3;
    (*root).invalidate(Dirty::arrange | Dirty::paint);
    host.queue.wake();
    next.reset();
    require(!turn_surface_application(next), "a turn that fails otherwise ends the run");
    require(!next.has_value(), "an ended run owes no turn");
    require((*root).breaks == 2, "the failing layout is not retried within the turn");
    require(occurrences(said.text(), "GUI.Forms surface window manager: the panel is broken") == 1U,
            "the failure is said once");
    end_surface_application();
}

} // namespace

int main() {
    try {
        for (const std::size_t count : {std::size_t{1}, std::size_t{2}, std::size_t{4}}) test_regions(count);
        test_failed_turn_ends_the_run();
    } catch (const std::exception& error) {
        std::cerr << "surface region windows tests failed: " << error.what() << '\n';
        end_surface_application();
        return EXIT_FAILURE;
    }
    std::cout << "surface region windows tests passed\n";
    return EXIT_SUCCESS;
}
