// The Wayland host's plain-value rules (src/host/linux/wayland/wayland_rules.hpp),
// tested by class rather than by case: each test drives a rule through
// sequences or sweeps and checks the invariant every member of the class
// must keep (a precise scroll begins once and ends once; a popup anchor is
// always inside its parent; every buffer holds the frame once it is
// attached; a key repeat never bursts; and so on). No Wayland headers, so
// tested on every platform, as the X11 host's linux_input_rules are.

#include "src/host/linux/wayland/wayland_rules.hpp"
#include "gui_forms/types/engine_types/engine_types.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace gui_forms;
using namespace gui_forms::host::wayland_detail;

void require(bool condition, const std::string &message) {
    if (!condition) throw std::runtime_error(message);
}

bool near(double left, double right) noexcept { return std::abs(left - right) < 1e-9; }

// --- Host choice -------------------------------------------------------------

void test_host_choice() {
    require(linux_host_choice(nullptr, nullptr) == LinuxHostChoice::x11, "no session is X11");
    require(linux_host_choice("", nullptr) == LinuxHostChoice::x11, "an empty WAYLAND_DISPLAY is no session");
    require(linux_host_choice("wayland-0", nullptr) == LinuxHostChoice::wayland, "a Wayland session is Wayland");
    require(linux_host_choice("wayland-0", "x11") == LinuxHostChoice::x11, "x11 forces X11 on a Wayland session");
    require(linux_host_choice(nullptr, "wayland") == LinuxHostChoice::wayland,
            "wayland asks for Wayland without WAYLAND_DISPLAY");
    // Any other value is ignored: the session decides.
    const std::array<const char *, 4> others{"", "X11", "auto", "wayland "};
    for (std::size_t index = 0; index < others.size(); ++index) {
        require(linux_host_choice("wayland-1", others[index]) == LinuxHostChoice::wayland,
                std::string("an unknown value leaves the session's choice: '") + others[index] + "'");
        require(linux_host_choice(nullptr, others[index]) == LinuxHostChoice::x11,
                std::string("an unknown value without a session is X11: '") + others[index] + "'");
    }
}

// --- Axis frames into wheel events ----------------------------------------

struct WheelTally final {
    std::size_t began{};
    std::size_t changed{};
    std::size_t ended{};
    std::size_t lines{};
    std::size_t unphased{};
    // Whether a began came while one was open, or a changed or ended with
    // none open.
    bool broken{};
    bool open{};
    Point pixels{};
};

void tally(WheelTally &tally, const WaylandWheelReport &report) {
    for (std::size_t index = 0; index < report.count; ++index) {
        const PointerEvent &event = report.events[index];
        require(event.action == PointerAction::wheel, "every report event is a wheel event");
        if (event.wheel_unit == WheelDeltaUnit::lines) {
            require(event.wheel_phase == WheelPhase::none, "detented lines carry no phase");
            require(!tally.open, "lines never arrive inside an open precise scroll");
            tally.lines = tally.lines + 1U;
            continue;
        }
        switch (event.wheel_phase) {
        case WheelPhase::began:
            tally.broken = tally.broken || tally.open;
            tally.open = true;
            tally.began = tally.began + 1U;
            break;
        case WheelPhase::changed:
            tally.broken = tally.broken || !tally.open;
            tally.changed = tally.changed + 1U;
            break;
        case WheelPhase::ended:
            tally.broken = tally.broken || !tally.open;
            tally.open = false;
            tally.ended = tally.ended + 1U;
            require(event.wheel_delta.x == 0.0 && event.wheel_delta.y == 0.0, "an ended carries no travel");
            break;
        default:
            tally.unphased = tally.unphased + 1U;
            break;
        }
        tally.pixels.x = tally.pixels.x + event.wheel_delta.x;
        tally.pixels.y = tally.pixels.y + event.wheel_delta.y;
    }
}

WaylandAxisFrame finger_frame(double vertical, double horizontal, bool stop_vertical, bool stop_horizontal) {
    WaylandAxisFrame frame{};
    frame.source = WaylandAxisSource::finger;
    if (vertical != 0.0) frame.value[0] = vertical;
    if (horizontal != 0.0) frame.value[1] = horizontal;
    frame.stopped[0] = stop_vertical;
    frame.stopped[1] = stop_horizontal;
    return frame;
}

WaylandAxisFrame wheel_frame(std::int32_t vertical120) {
    WaylandAxisFrame frame{};
    frame.source = WaylandAxisSource::wheel;
    frame.value[0] = static_cast<double>(vertical120) / 8.0;
    frame.value120[0] = vertical120;
    return frame;
}

// Every precise scroll, however its frames fall (one or two axes moving,
// the axes stopping together or apart, a wheel detent interrupting it),
// gives began once, changed only after it, and ended once after the last
// axis stopped; lines never fall inside it; the travel is the negated sum.
void test_precise_scroll_phases() {
    // Each sequence: frames (vertical, horizontal, stop vertical, stop
    // horizontal); a vertical of 999 stands for a wheel detent.
    struct Step final {
        double vertical;
        double horizontal;
        bool stop_vertical;
        bool stop_horizontal;
    };
    const std::vector<std::vector<Step>> sequences{
        {{3.0, 0.0, false, false}, {2.0, 0.0, false, false}, {0.0, 0.0, true, false}},
        {{3.0, 1.0, false, false}, {0.0, 0.0, true, false}, {0.0, 2.0, false, false}, {0.0, 0.0, false, true}},
        {{3.0, 1.0, false, false}, {0.0, 0.0, true, true}},
        {{1.0, 0.0, true, false}},
        {{0.0, 0.0, true, false}, {4.0, 0.0, false, false}, {0.0, 0.0, true, false}},
        {{2.0, 0.0, false, false}, {999.0, 0.0, false, false}, {3.0, 0.0, false, false}, {0.0, 0.0, true, false}},
        {{2.0, 0.0, false, false}, {0.0, 0.0, false, true}, {1.0, 0.0, false, false}, {0.0, 0.0, true, false}},
    };
    for (std::size_t sequence = 0; sequence < sequences.size(); ++sequence) {
        WaylandScrollState state{};
        WheelTally seen{};
        double vertical_travel = 0.0;
        std::size_t detents = 0;
        std::size_t scrolls = 0;
        bool moving = false;
        for (std::size_t index = 0; index < sequences[sequence].size(); ++index) {
            const Step step = sequences[sequence][index];
            WaylandWheelReport report{};
            if (step.vertical == 999.0) {
                report = wayland_wheel_from_frame(state, wheel_frame(120), Point{5.0, 5.0}, Modifier::none, 0U);
                detents = detents + 1U;
                moving = false;
            } else {
                if (!moving && (step.vertical != 0.0 || step.horizontal != 0.0)) {
                    scrolls = scrolls + 1U;
                    moving = true;
                }
                vertical_travel = vertical_travel + step.vertical;
                report = wayland_wheel_from_frame(
                    state, finger_frame(step.vertical, step.horizontal, step.stop_vertical, step.stop_horizontal),
                    Point{5.0, 5.0}, Modifier::none, 0U);
            }
            tally(seen, report);
            if (!seen.open) moving = false;
        }
        const std::string label = "sequence " + std::to_string(sequence) + ": ";
        require(!seen.broken, label + "phases stay in order");
        require(!seen.open, label + "every scroll ends");
        require(seen.began == seen.ended, label + "one ended per began");
        require(seen.began == scrolls, label + "one began per scroll");
        require(seen.lines == detents, label + "one lines event per detent");
        require(seen.unphased == 0U, label + "a finger source is always phased");
        require(near(seen.pixels.y, -vertical_travel), label + "the pixel travel is the frames' negated sum");
    }
}

// Detented sources: value120 wins over the value, a missing value120 uses
// 15 a detent, tilt is horizontal, and no source with no value120 is a
// precise wheel without phases.
void test_detented_wheels() {
    const std::array<std::int32_t, 6> steps{120, -120, 60, 240, -30, 1};
    for (std::size_t index = 0; index < steps.size(); ++index) {
        WaylandScrollState state{};
        WaylandAxisFrame frame = wheel_frame(steps[index]);
        frame.value[0] = 1000.0; // value120 must win over any value
        const WaylandWheelReport report = wayland_wheel_from_frame(state, frame, Point{}, Modifier::none, 7U);
        require(report.count == 1U, "one detent frame is one event");
        require(near(report.events[0].wheel_delta.y, -static_cast<double>(steps[index]) / 120.0),
                "value120 gives lines, negated");
        require(report.events[0].timestamp_nanoseconds == 7U, "the frame's time is the event's");
    }
    WaylandScrollState state{};
    WaylandAxisFrame legacy{};
    legacy.source = WaylandAxisSource::wheel;
    legacy.value[0] = 30.0;
    WaylandWheelReport report = wayland_wheel_from_frame(state, legacy, Point{}, Modifier::none, 0U);
    require(report.count == 1U && near(report.events[0].wheel_delta.y, -2.0), "without value120, 15 a detent");
    WaylandAxisFrame tilt{};
    tilt.source = WaylandAxisSource::wheel_tilt;
    tilt.value120[1] = 120;
    report = wayland_wheel_from_frame(state, tilt, Point{}, Modifier::none, 0U);
    require(report.count == 1U && near(report.events[0].wheel_delta.x, -1.0) && report.events[0].wheel_delta.y == 0.0,
            "a tilt is horizontal lines");
    WaylandAxisFrame unnamed{};
    unnamed.value[0] = 4.0;
    report = wayland_wheel_from_frame(state, unnamed, Point{}, Modifier::none, 0U);
    require(report.count == 1U && report.events[0].wheel_unit == WheelDeltaUnit::pixels &&
                report.events[0].wheel_phase == WheelPhase::none,
            "no source and no value120 is a precise wheel without phases");
    WaylandAxisFrame empty{};
    empty.source = WaylandAxisSource::finger;
    report = wayland_wheel_from_frame(state, empty, Point{}, Modifier::none, 0U);
    require(report.count == 0U, "a frame with no axis event dispatches nothing");
    WaylandAxisFrame invalid{};
    invalid.source = WaylandAxisSource::continuous;
    invalid.value[0] = std::nan("");
    report = wayland_wheel_from_frame(state, invalid, Point{}, Modifier::none, 0U);
    require(report.count == 0U, "a value that is not finite moves nothing");
}

// --- Swipes ---------------------------------------------------------------

void test_swipe_events() {
    const std::array<WaylandGestureStage, 3> stages{WaylandGestureStage::begin, WaylandGestureStage::update,
                                                    WaylandGestureStage::end};
    for (std::size_t index = 0; index < stages.size(); ++index) {
        for (int cancelled = 0; cancelled < 2; ++cancelled) {
            const GestureEvent event = wayland_swipe_event(stages[index], cancelled != 0, Point{3.0, 4.0},
                                                           Point{10.0, -5.0}, Modifier::shift, 11U);
            require(event.kind == GestureKind::swipe, "a swipe is a swipe");
            const bool travels = stages[index] == WaylandGestureStage::update;
            require(travels ? (event.translation.x == 10.0 && event.translation.y == -5.0)
                            : (event.translation.x == 0.0 && event.translation.y == 0.0),
                    "only an update travels");
            require(event.position.x == 3.0 && event.position.y == 4.0 && event.timestamp_nanoseconds == 11U &&
                        event.modifiers == Modifier::shift,
                    "position, time and modifiers pass through");
        }
    }
    require(wayland_swipe_event(WaylandGestureStage::begin, false, {}, {}, Modifier::none, 0U).gesture_phase ==
                GesturePhase::began,
            "begin is began");
    require(wayland_swipe_event(WaylandGestureStage::end, false, {}, {}, Modifier::none, 0U).gesture_phase ==
                GesturePhase::ended,
            "end is ended");
    require(wayland_swipe_event(WaylandGestureStage::end, true, {}, {}, Modifier::none, 0U).gesture_phase ==
                GesturePhase::cancelled,
            "a cancelled end is cancelled");
    const GestureEvent wild = wayland_swipe_event(WaylandGestureStage::update, false, Point{std::nan(""), 1.0},
                                                  Point{INFINITY, std::nan("")}, Modifier::none, 0U);
    require(wild.translation.x == 0.0 && wild.translation.y == 0.0 && wild.position.x == 0.0,
            "travel and position that are not finite are zero");
}

// --- Configure sequences -----------------------------------------------------

WaylandToplevelConfigure configure(std::int32_t width, std::int32_t height) {
    WaylandToplevelConfigure next{};
    next.width = width;
    next.height = height;
    return next;
}

// Through any order of maximize, full screen, tile, restore and resize:
// the strip is subtracted exactly when it shows, full screen never shows
// it, a restore with no size returns to the last floating size, the limits
// hold only while floating, and the changed flags are true exactly when
// the value changed.
void test_configure_sequences() {
    constexpr double strip = 28.0;
    const Size minimum{200.0, 100.0};
    const Size maximum{0.0, 0.0};
    WaylandToplevelState state{};
    state.floating_size = Size{640.0, 480.0};

    WaylandConfigureOutcome outcome = wayland_apply_configure(state, configure(0, 0), strip, minimum, maximum);
    require(outcome.content == Size(640.0, 480.0) && outcome.size_changed && outcome.state_changed,
            "the first configure with no size takes the floating size, and is a change");
    require(outcome.strip_shown && outcome.state == NativeWindowState::normal, "a floating window shows the strip");

    outcome = wayland_apply_configure(state, configure(0, 0), strip, minimum, maximum);
    require(!outcome.size_changed && !outcome.state_changed && !outcome.activation_changed,
            "the same configure again changes nothing");

    WaylandToplevelConfigure maximized = configure(1920, 1080);
    maximized.maximized = true;
    maximized.activated = true;
    outcome = wayland_apply_configure(state, maximized, strip, minimum, maximum);
    require(outcome.content == Size(1920.0, 1080.0 - strip), "the strip comes off the suggested geometry");
    require(outcome.state == NativeWindowState::maximized && outcome.state_changed && outcome.activation_changed,
            "maximized, and now active");

    WaylandToplevelConfigure fullscreen = configure(1920, 1080);
    fullscreen.fullscreen = true;
    fullscreen.maximized = true;
    fullscreen.activated = true;
    outcome = wayland_apply_configure(state, fullscreen, strip, minimum, maximum);
    require(!outcome.strip_shown && outcome.content == Size(1920.0, 1080.0) &&
                outcome.state == NativeWindowState::full_screen,
            "full screen hides the strip and wins over maximized");

    WaylandToplevelConfigure restored = configure(0, 0);
    restored.activated = true;
    outcome = wayland_apply_configure(state, restored, strip, minimum, maximum);
    require(outcome.content == Size(640.0, 480.0) && outcome.state == NativeWindowState::normal,
            "a restore with no size returns to the floating size");

    WaylandToplevelConfigure resizing = configure(900, 728);
    resizing.resizing = true;
    resizing.activated = true;
    outcome = wayland_apply_configure(state, resizing, strip, minimum, maximum);
    require(outcome.content == Size(900.0, 700.0) && state.floating_size == Size(900.0, 700.0),
            "an interactive resize becomes the floating size");

    WaylandToplevelConfigure tiny = configure(50, 50);
    tiny.activated = true;
    outcome = wayland_apply_configure(state, tiny, strip, minimum, maximum);
    require(outcome.content == minimum, "a floating window is held at its minimum");

    WaylandToplevelConfigure tiled = configure(50, 50);
    tiled.tiled = true;
    tiled.activated = true;
    outcome = wayland_apply_configure(state, tiled, strip, minimum, maximum);
    require(outcome.state == NativeWindowState::snapped && outcome.content == Size(50.0, 22.0),
            "a tiled window takes the compositor's size, minimum or not");

    WaylandToplevelState capped{};
    capped.floating_size = Size{2000.0, 2000.0};
    outcome = wayland_apply_configure(capped, configure(0, 0), 0.0, Size{}, Size{800.0, 600.0});
    require(outcome.content == Size(800.0, 600.0) && !outcome.strip_shown,
            "a maximum holds a floating window, and no strip height shows no strip");

    WaylandToplevelState degenerate{};
    outcome = wayland_apply_configure(degenerate, configure(10, 10), 28.0, Size{}, Size{});
    require(outcome.content.width >= 1.0 && outcome.content.height >= 1.0, "content is never empty");

    WaylandToplevelConfigure suspended = configure(0, 0);
    suspended.suspended = true;
    WaylandToplevelState held{};
    held.floating_size = Size{300.0, 200.0};
    outcome = wayland_apply_configure(held, suspended, strip, Size{}, Size{});
    require(outcome.state == NativeWindowState::normal, "suspension is not a window state");
}

// --- Popup placement -------------------------------------------------------

// Wherever the popup is asked for (inside, outside, beyond every edge,
// enormous values), the anchor is inside the parent's geometry and anchor
// plus offset is the asked-for point in geometry coordinates.
void test_popup_placement() {
    const std::array<Point, 3> parents{Point{0.0, 0.0}, Point{100.0, 50.0}, Point{-300.0, 900.0}};
    const std::array<Point, 2> insets{Point{0.0, 0.0}, Point{0.0, 28.0}};
    const std::array<Size, 3> geometries{Size{640.0, 480.0}, Size{1.0, 1.0}, Size{0.0, 0.0}};
    const std::array<double, 9> offsets{-1e12, -5000.0, -1.0, 0.0, 0.4, 0.6, 320.0, 639.0, 1e12};
    for (std::size_t parent = 0; parent < parents.size(); ++parent)
        for (std::size_t inset = 0; inset < insets.size(); ++inset)
            for (std::size_t geometry = 0; geometry < geometries.size(); ++geometry)
                for (std::size_t x = 0; x < offsets.size(); ++x)
                    for (std::size_t y = 0; y < offsets.size(); ++y) {
                        const Point origin{parents[parent].x + offsets[x], parents[parent].y + offsets[y]};
                        const WaylandPopupPlacement placement = wayland_popup_placement(
                            origin, Size{120.0, 0.0}, parents[parent], insets[inset], geometries[geometry]);
                        const std::int32_t width = std::max<std::int32_t>(
                            1, static_cast<std::int32_t>(std::round(geometries[geometry].width)));
                        const std::int32_t height = std::max<std::int32_t>(
                            1, static_cast<std::int32_t>(std::round(geometries[geometry].height)));
                        require(placement.anchor_x >= 0 && placement.anchor_x < width && placement.anchor_y >= 0 &&
                                    placement.anchor_y < height,
                                "the anchor is inside the parent's geometry");
                        require(placement.anchor_width == 1 && placement.anchor_height == 1,
                                "the anchor is one point");
                        require(placement.width == 120 && placement.height == 1, "sizes are at least 1");
                        if (std::abs(offsets[x]) < 1e6 && std::abs(offsets[y]) < 1e6) {
                            const double wanted_x = std::round(offsets[x] + insets[inset].x);
                            const double wanted_y = std::round(offsets[y] + insets[inset].y);
                            require(static_cast<double>(placement.anchor_x + placement.offset_x) == wanted_x &&
                                        static_cast<double>(placement.anchor_y + placement.offset_y) == wanted_y,
                                    "anchor plus offset is the asked-for point");
                        } else {
                            // Held within int32 without overflow.
                            const std::int64_t sum_x =
                                static_cast<std::int64_t>(placement.anchor_x) + placement.offset_x;
                            require(std::abs(sum_x) <= (1LL << 31), "an enormous offset stays in int32");
                        }
                    }
}

// --- Scale and extent --------------------------------------------------------

// For every output scale and fractional preference: a viewport only for a
// fractional value with a viewporter; an integer buffer scale otherwise,
// and the extent then a whole multiple of it; every extent within the
// present's limit and at least 1.
void test_scale_and_extent() {
    const std::array<std::int32_t, 5> outputs{-1, 0, 1, 2, 3};
    const std::array<std::uint32_t, 7> preferred{0U, 120U, 150U, 180U, 240U, 1U, 100000U};
    const std::array<Size, 4> sizes{Size{640.0, 480.0}, Size{0.2, 0.2}, Size{1e9, 1e9}, Size{333.5, 101.25}};
    for (std::size_t output = 0; output < outputs.size(); ++output)
        for (std::size_t fraction = 0; fraction < preferred.size(); ++fraction)
            for (int viewporter = 0; viewporter < 2; ++viewporter) {
                const WaylandSurfaceScale scale =
                    wayland_surface_scale(outputs[output], preferred[fraction], viewporter != 0);
                const bool fractional =
                    viewporter != 0 && preferred[fraction] != 0U && preferred[fraction] % 120U != 0U;
                require(scale.viewport == fractional, "a viewport exactly for a fractional preference");
                require(scale.scale >= minimum_device_scale && scale.scale <= maximum_device_scale,
                        "the scale is within the core's device scales");
                if (!scale.viewport)
                    require(scale.buffer_scale >= 1 && scale.scale == static_cast<double>(scale.buffer_scale),
                            "an integer scale is its buffer scale");
                else
                    require(scale.buffer_scale == 1, "a viewported surface has buffer scale 1");
                for (std::size_t size = 0; size < sizes.size(); ++size) {
                    const DeviceExtent extent = wayland_buffer_extent(sizes[size], scale);
                    require(extent.width >= 1U && extent.height >= 1U && extent.width <= 16384U &&
                                extent.height <= 16384U,
                            "the extent is within the present's limit");
                    if (!scale.viewport)
                        require(extent.width % static_cast<std::uint32_t>(scale.buffer_scale) == 0U &&
                                    extent.height % static_cast<std::uint32_t>(scale.buffer_scale) == 0U,
                                "an integer-scaled buffer is a whole multiple of its scale");
                }
            }
    require(wayland_surface_scale(1, 240U, true).buffer_scale == 2, "a whole fractional preference is the integer");
    require(wayland_surface_scale(2, 150U, false).buffer_scale == 2, "without a viewporter, the output's scale");
    const WaylandSurfaceScale one_and_quarter = wayland_surface_scale(1, 150U, true);
    require(near(one_and_quarter.scale, 1.25) &&
                wayland_buffer_extent(Size{800.0, 600.0}, one_and_quarter).width == 1000U,
            "1.25 draws 800 logical as 1000 device pixels");
}

// --- Owed damage across buffers -------------------------------------------

// A model of the frame: a small grid whose cells hold the version of the
// frame that last wrote them. Through any rotation of buffers and any
// presents, a buffer that is attached holds the whole current frame after
// its copy rectangles are written: the owed damage loses nothing.
constexpr int grid = 12;
using Grid = std::array<std::uint32_t, grid * grid>;

void write_rectangles(Grid &target, const Grid &frame, const std::vector<WaylandPixelRect> &rectangles) {
    for (std::size_t index = 0; index < rectangles.size(); ++index) {
        const WaylandPixelRect rect = rectangles[index];
        for (int y = std::max(0, rect.top); y < std::min(grid, rect.bottom); ++y)
            for (int x = std::max(0, rect.left); x < std::min(grid, rect.right); ++x)
                target[static_cast<std::size_t>(y * grid + x)] = frame[static_cast<std::size_t>(y * grid + x)];
    }
}

void test_owed_damage() {
    const DeviceExtent extent{static_cast<std::uint32_t>(grid), static_cast<std::uint32_t>(grid)};
    for (std::size_t buffer_count = 1; buffer_count <= 3; ++buffer_count) {
        std::vector<WaylandBufferOwed> owed(buffer_count);
        std::vector<Grid> contents(buffer_count);
        for (std::size_t index = 0; index < buffer_count; ++index) contents[index].fill(0xFFFFFFFFU);
        Grid frame{};
        frame.fill(0U);
        std::uint32_t seed = 12345U;
        std::vector<WaylandPixelRect> copy;
        for (std::uint32_t version = 1U; version < 400U; ++version) {
            // A pseudo-random set of damaged rectangles, sometimes many (to
            // cross the owed limit), sometimes none.
            seed = seed * 1103515245U + 12345U;
            const std::size_t count = (seed >> 8U) % 6U == 0U ? 20U : (seed >> 12U) % 3U;
            std::vector<WaylandPixelRect> presented;
            for (std::size_t index = 0; index < count; ++index) {
                seed = seed * 1103515245U + 12345U;
                const int left = static_cast<int>((seed >> 4U) % grid);
                const int top = static_cast<int>((seed >> 10U) % grid);
                const int right = left + 1 + static_cast<int>((seed >> 16U) % 4U);
                const int bottom = top + 1 + static_cast<int>((seed >> 20U) % 4U);
                presented.push_back(WaylandPixelRect{left, top, right, bottom});
            }
            for (std::size_t index = 0; index < presented.size(); ++index) {
                const WaylandPixelRect rect = presented[index];
                for (int y = rect.top; y < std::min(grid, rect.bottom); ++y)
                    for (int x = rect.left; x < std::min(grid, rect.right); ++x)
                        frame[static_cast<std::size_t>(y * grid + x)] = version;
            }
            // The compositor releases buffers in no fixed order: pick one.
            seed = seed * 1103515245U + 12345U;
            const std::size_t written = (seed >> 7U) % buffer_count;
            wayland_buffer_copy_rectangles(owed[written], presented, extent, copy);
            write_rectangles(contents[written], frame, copy);
            wayland_note_present(owed, written, presented);
            require(contents[written] == frame,
                    "buffers " + std::to_string(buffer_count) + ", version " + std::to_string(version) +
                        ": an attached buffer holds the whole frame");
            for (std::size_t index = 0; index < buffer_count; ++index)
                require(owed[index].whole || owed[index].rectangles.size() <= wayland_buffer_owed_limit,
                        "owed rectangles stay within the limit");
        }
    }
    std::vector<WaylandBufferOwed> owed(2);
    wayland_note_present(owed, 5U, {WaylandPixelRect{0, 0, 1, 1}});
    require(owed[0].whole && owed[1].whole, "an index outside the buffers changes nothing");
}

// --- Presentation timing ---------------------------------------------------

void test_presentation_timing() {
    const FrameTime now = FrameClock::now();
    const std::array<std::uint64_t, 3> ages{0U, 5'000'000U, 40'000'000U};
    for (std::size_t index = 0; index < ages.size(); ++index) {
        const std::uint64_t clock_now = 10'000'000'000U;
        const stxlib::Optional<DisplayTiming> timing =
            wayland_presentation_timing(clock_now - ages[index], 16'666'667U, clock_now, now);
        require(timing.present(), "a 60 Hz feedback gives timing");
        const DisplayTiming held = *timing.value();
        require(held.source == DisplayTimingSource::display, "the source is the display");
        const std::int64_t phase_age =
            std::chrono::duration_cast<std::chrono::nanoseconds>(now - held.presentation_phase).count();
        require(std::llabs(phase_age - static_cast<std::int64_t>(ages[index])) < 1000,
                "the phase is the presentation carried to the frame clock");
    }
    require(wayland_presentation_timing(1U, 0U, 2U, now).absent(), "an unknown refresh gives nothing");
    require(wayland_presentation_timing(1U, 100U, 2U, now).absent(), "a period below the minimum gives nothing");
    require(wayland_presentation_timing(1U, 2'000'000'000U, 2U, now).absent(),
            "a period above the maximum gives nothing");
    require(wayland_mode_period(60000) > std::chrono::microseconds(16600) &&
                wayland_mode_period(60000) < std::chrono::microseconds(16700),
            "60 Hz is 16.67 ms");
    require(wayland_mode_period(0) == FrameInterval::zero() && wayland_mode_period(-1) == FrameInterval::zero() &&
                wayland_mode_period(2000000) == FrameInterval::zero(),
            "rates outside 1 to 1000 Hz give no period");
}

// --- Keys ------------------------------------------------------------------

// The evdev table maps each code to its own usage: no two codes share a
// non-zero usage, and the codes the keyboard rules depend on are right.
void test_physical_keys() {
    std::array<std::uint32_t, 256> seen{};
    for (std::uint32_t code = 0U; code < 256U; ++code) {
        const std::uint32_t usage = wayland_physical_key(code);
        // KEY_MENU is the second spelling of the context-menu key.
        if (usage == 0U || code == 139U) continue;
        require(usage < 256U, "a usage is on the keyboard page");
        require(seen[usage] == 0U, "evdev " + std::to_string(code) + " shares a usage with evdev " +
                                       std::to_string(seen[usage] - 1U));
        seen[usage] = code + 1U;
    }
    require(wayland_physical_key(30U) == 0x04U, "KEY_A is A");
    require(wayland_physical_key(1U) == 0x29U, "KEY_ESC is Escape");
    require(wayland_physical_key(28U) == 0x28U, "KEY_ENTER is Enter");
    require(wayland_physical_key(103U) == 0x52U && wayland_physical_key(108U) == 0x51U, "the arrows");
    require(wayland_physical_key(127U) == 0x65U && wayland_physical_key(139U) == PhysicalKey::context_menu,
            "both context-menu codes");
    require(wayland_physical_key(100000U) == 0U, "a code past the table has no usage");
}

// Through any interleaving of presses, releases and late wakes: never more
// than one repeat per wake, none before the delay, none after the key's
// release, and a rate of 0 never repeats.
void test_key_repeat() {
    constexpr std::uint64_t millisecond = 1'000'000U;
    WaylandKeyRepeat repeat{};
    repeat.rate = 25;
    repeat.delay = 600;
    wayland_key_repeat_press(repeat, 30U, 0U);
    require(wayland_key_repeat_due(repeat, 599U * millisecond) == 0U, "nothing before the delay");
    require(wayland_key_repeat_due(repeat, 600U * millisecond) == 1U, "the first repeat at the delay");
    require(wayland_key_repeat_due(repeat, 600U * millisecond) == 0U, "then not again at once");
    require(wayland_key_repeat_due(repeat, 640U * millisecond) == 1U, "then every 40 ms");
    require(wayland_key_repeat_due(repeat, 5000U * millisecond) == 1U, "a late wake sends one");
    require(wayland_key_repeat_due(repeat, 5000U * millisecond) == 0U, "and no burst after it");
    require(repeat.next_nanoseconds > 5000U * millisecond, "the next deadline is in the future");
    wayland_key_repeat_release(repeat, 31U);
    require(repeat.armed, "releasing another key keeps the repeat");
    wayland_key_repeat_press(repeat, 31U, 6000U * millisecond);
    wayland_key_repeat_release(repeat, 30U);
    require(repeat.armed && repeat.key == 31U, "the newest key repeats; the old one's release does nothing");
    wayland_key_repeat_release(repeat, 31U);
    require(wayland_key_repeat_due(repeat, 9000U * millisecond) == 0U, "nothing after the release");
    WaylandKeyRepeat off{};
    off.rate = 0;
    wayland_key_repeat_press(off, 30U, 0U);
    require(!off.armed && wayland_key_repeat_due(off, 1'000'000U * millisecond) == 0U, "rate 0 never repeats");
}

// --- Frame edges -------------------------------------------------------------

// A sweep of the geometry: the edge found is the mirror of the edge at the
// mirrored point (left and right, top and bottom swap), corners only within
// the corner size of two edges, nothing inside or outside or when fixed.
WaylandFrameEdge mirrored(WaylandFrameEdge edge, bool horizontal) {
    switch (edge) {
    case WaylandFrameEdge::left: return horizontal ? WaylandFrameEdge::right : edge;
    case WaylandFrameEdge::right: return horizontal ? WaylandFrameEdge::left : edge;
    case WaylandFrameEdge::top: return horizontal ? edge : WaylandFrameEdge::bottom;
    case WaylandFrameEdge::bottom: return horizontal ? edge : WaylandFrameEdge::top;
    case WaylandFrameEdge::top_left: return horizontal ? WaylandFrameEdge::top_right : WaylandFrameEdge::bottom_left;
    case WaylandFrameEdge::top_right: return horizontal ? WaylandFrameEdge::top_left : WaylandFrameEdge::bottom_right;
    case WaylandFrameEdge::bottom_left:
        return horizontal ? WaylandFrameEdge::bottom_right : WaylandFrameEdge::top_left;
    case WaylandFrameEdge::bottom_right:
        return horizontal ? WaylandFrameEdge::bottom_left : WaylandFrameEdge::top_right;
    default: return edge;
    }
}

void test_frame_edges() {
    const Size size{400.0, 300.0};
    constexpr double grip = 4.0;
    constexpr double corner = 12.0;
    for (double y = 0.5; y < size.height; y += 1.0)
        for (double x = 0.5; x < size.width; x += 1.0) {
            const WaylandFrameEdge edge = wayland_frame_edge(Point{x, y}, size, grip, corner, true);
            const WaylandFrameEdge across =
                wayland_frame_edge(Point{size.width - x, y}, size, grip, corner, true);
            const WaylandFrameEdge down =
                wayland_frame_edge(Point{x, size.height - y}, size, grip, corner, true);
            require(across == mirrored(edge, true) && down == mirrored(edge, false), "edges mirror");
            const bool inside = x >= grip && x < size.width - grip && y >= grip && y < size.height - grip;
            require(inside == (edge == WaylandFrameEdge::none), "the inside has no edge, the border always one");
            require(wayland_frame_edge(Point{x, y}, size, grip, corner, false) == WaylandFrameEdge::none,
                    "a fixed window has no edge");
        }
    require(wayland_frame_edge(Point{-1.0, 10.0}, size, grip, corner, true) == WaylandFrameEdge::none &&
                wayland_frame_edge(Point{10.0, 301.0}, size, grip, corner, true) == WaylandFrameEdge::none &&
                wayland_frame_edge(Point{std::nan(""), 1.0}, size, grip, corner, true) == WaylandFrameEdge::none,
            "outside, or not finite, is none");
    require(wayland_frame_edge(Point{1.0, 10.0}, size, grip, corner, true) == WaylandFrameEdge::top_left,
            "the left edge within the corner size is the corner");
    require(wayland_frame_edge(Point{1.0, 13.0}, size, grip, corner, true) == WaylandFrameEdge::left,
            "past the corner size it is the edge");
}

} // namespace

int main() {
    try {
        test_host_choice();
        test_precise_scroll_phases();
        test_detented_wheels();
        test_swipe_events();
        test_configure_sequences();
        test_popup_placement();
        test_scale_and_extent();
        test_owed_damage();
        test_presentation_timing();
        test_physical_keys();
        test_key_repeat();
        test_frame_edges();
    } catch (const std::exception &error) {
        std::cerr << "wayland_rules_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "wayland_rules_tests: passed\n";
    return EXIT_SUCCESS;
}
