// The reference for retained presenting (structure refactor stage B, 2.7):
// for every row of stock_specimens() in each of six states (rest, hot,
// pressed, focused, disabled, toggled), a fresh window is painted with
// retained presenting on and again, in another fresh window, with it off
// (the immediate path), and the two must give the same painter calls in
// the same order (CommandLogPainter, over the first paint and over the paint
// after the state is driven, so that a re-record is compared too). Where
// the skia raster is built (GUI_FORMS_REFERENCE_PIXELS), the two windows'
// captures at the surface's own scale must also have the same pixels.
//
// Deterministic: fixed text metrics for the command logs, a motion clock
// that does not move, reduced motion and no ambient motion. Each window
// sets the switch before it paints and leaves it for its whole life.
//
// Run with GUI_FORMS_PUBLISHED_CHECKING=1 too: the retained run reads only
// published states while painting.

#include "gui_forms/anatomy/types/anatomy_types.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/stock_specimens.hpp"
#include "gui_forms/engine/motion_clock/motion_clock.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/presentation/presentation_types.hpp"
#include "gui_forms/semantics/types/semantic_types.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/command_log_painter.hpp"
#if defined(GUI_FORMS_REFERENCE_PIXELS)
#include "gui_forms/capture/offscreen_raster/offscreen_raster.hpp"
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;

enum class ReferenceState : std::uint8_t { rest, hot, pressed, focused, disabled, toggled };

constexpr std::array<ReferenceState, 6U> reference_states{ReferenceState::rest,    ReferenceState::hot,
                                                          ReferenceState::pressed, ReferenceState::focused,
                                                          ReferenceState::disabled, ReferenceState::toggled};

std::string_view state_name(ReferenceState state) noexcept {
    switch (state) {
    case ReferenceState::rest: return "rest";
    case ReferenceState::hot: return "hot";
    case ReferenceState::pressed: return "pressed";
    case ReferenceState::focused: return "focused";
    case ReferenceState::disabled: return "disabled";
    case ReferenceState::toggled: return "toggled";
    }
    return "unknown";
}

// Deterministic text metrics: each byte is half the font size wide.
class FixedMetrics final : public TextMetricsProvider {
public:
    ResolvedTextLayout resolve_text_layout_utf8(std::string_view utf8, FontSpec font) override {
        ResolvedTextLayout layout{};
        layout.effective_font = font;
        layout.logical_size = {static_cast<double>(utf8.size()) * font.size * 0.5, font.size * 1.3};
        layout.ascent = font.size;
        layout.descent = font.size * 0.3;
        return layout;
    }
};

// A motion clock's time that stays where it is.
class ManualTime final : public MotionTimeSource {
public:
    [[nodiscard]] FrameTime now() const noexcept override { return time; }
    FrameTime time{std::chrono::seconds(1000)};
};

StableId specimen_id(std::string_view control_id) {
    std::string segment(control_id);
    std::replace(segment.begin(), segment.end(), '_', '-');
    StableId id("reference." + segment);
    return id;
}

bool declares(const Control& control, AnatomyState state) {
    for (const AnatomyState declared : control.anatomy().states) {
        if (declared == state) return true;
    }
    return false;
}

void send_pointer(Window& window, PointerAction action, PointerButton button, Point position) {
    PointerEvent event{};
    event.action = action;
    event.button = button;
    event.position = position;
    static_cast<void>(window.dispatch_pointer(event));
}

// The control's centre when the control itself is hit there, else the
// first point of a 9 by 9 lattice that hits it, else the centre.
Point own_point(Window& window, const Control::Ptr& control) {
    const Rect bounds = (*control).absolute_bounds();
    const Point centre{bounds.x + bounds.width * 0.5, bounds.y + bounds.height * 0.5};
    if (window.hit_test(centre) == control) return centre;
    constexpr std::size_t lattice = 9U;
    const double steps = static_cast<double>(lattice);
    for (std::size_t row = 0U; row < lattice; ++row) {
        for (std::size_t column = 0U; column < lattice; ++column) {
            const Point point{bounds.x + bounds.width * (static_cast<double>(column) + 0.5) / steps,
                              bounds.y + bounds.height * (static_cast<double>(row) + 0.5) / steps};
            if (window.hit_test(point) == control) return point;
        }
    }
    return centre;
}

// Drives the subject into `state` (the part snapshot's routes).
void drive(Window& window, const Control::Ptr& subject, ReferenceState state) {
    switch (state) {
    case ReferenceState::rest:
        return;
    case ReferenceState::hot:
        send_pointer(window, PointerAction::move, PointerButton::none, own_point(window, subject));
        return;
    case ReferenceState::pressed: {
        const Point target = own_point(window, subject);
        send_pointer(window, PointerAction::move, PointerButton::none, target);
        send_pointer(window, PointerAction::down, PointerButton::primary, target);
        return;
    }
    case ReferenceState::focused:
        static_cast<void>(
            window.perform_semantic_action((*subject).runtime_id(), std::string_view(), SemanticAction::focus));
        return;
    case ReferenceState::disabled:
        (*subject).enabled = false;
        return;
    case ReferenceState::toggled: {
        const bool checks = declares(*subject, AnatomyState::checked);
        const bool selects = declares(*subject, AnatomyState::selected);
        if (!checks && !selects) return;
        const SemanticAction action = checks ? SemanticAction::press : SemanticAction::select;
        static_cast<void>(window.perform_semantic_action((*subject).runtime_id(), std::string_view(), action));
        return;
    }
    }
}

// What one window painted: the calls of its first paint and of its paint
// after the state was driven, and, with pixels, its capture.
struct Painted final {
    std::string first;
    std::string driven;
    std::vector<std::byte> pixels;
    bool captured{};
};

// Metrics, time and painters are declared before the window that borrows
// them, so they outlive it.
Painted paint_specimen(const StockSpecimen& row, ReferenceState state, bool retained) {
    detail::set_retained_presenting(retained);
    Painted painted{};
    const StockSpecimenInstance instance = make_stock_specimen(row, specimen_id(row.control_id));
    FixedMetrics metrics{};
    ManualTime time{};
    test_support::CommandLogPainter first{};
    test_support::CommandLogPainter driven{};
    Window window(instance.root, row.size);
    window.set_text_metrics_provider(&metrics);
    window.motion_clock().set_time_source(&time);
    window.set_active(true);
    PresentationSettings settings = window.presentation_settings();
    settings.reduced_motion = true;
    settings.ambient_motion = false;
    window.set_presentation_settings(settings);
    window.perform_layout();
    present_stock_specimen(row, instance, window);
    window.perform_layout();
    const Rect whole{0.0, 0.0, row.size.width, row.size.height};
    static_cast<void>(window.paint(first, whole));
    drive(window, instance.subject, state);
    window.perform_layout();
    static_cast<void>(window.paint(driven, whole));
    painted.first = std::move(first.log);
    painted.driven = std::move(driven.log);
    return painted;
}

#if defined(GUI_FORMS_REFERENCE_PIXELS)
// The same window driven into `state`, captured at the surface's own scale
// (so that the retained run specifies before the capture's walk).
void capture_specimen(OffscreenRaster& raster, const StockSpecimen& row, ReferenceState state, bool retained,
                      Painted& painted) {
    detail::set_retained_presenting(retained);
    const StockSpecimenInstance instance = make_stock_specimen(row, specimen_id(row.control_id));
    ManualTime time{};
    Window window(instance.root, row.size);
    window.motion_clock().set_time_source(&time);
    window.set_active(true);
    PresentationSettings settings = window.presentation_settings();
    settings.reduced_motion = true;
    settings.ambient_motion = false;
    window.set_presentation_settings(settings);
    OffscreenAttachment attached(raster, window);
    window.perform_layout();
    present_stock_specimen(row, instance, window);
    drive(window, instance.subject, state);
    window.perform_layout();
    OffscreenCaptureOptions options{};
    options.scale = window.scale();
    const std::optional<WindowCapture> capture = attached.capture_window(options);
    if (!capture.has_value()) return;
    painted.pixels = (*capture).bgra;
    painted.captured = true;
}
#endif

// The first line where two logs differ, for the failure message.
std::string first_difference(const std::string& left, const std::string& right) {
    std::size_t at = 0U;
    const std::size_t shorter = std::min(left.size(), right.size());
    while (at < shorter && left[at] == right[at]) ++at;
    const std::size_t line_start = left.rfind('\n', at == 0U ? 0U : at - 1U);
    const std::size_t from = line_start == std::string::npos ? 0U : line_start + 1U;
    const std::string retained_line = left.substr(from, left.find('\n', from) - from);
    const std::string immediate_line = right.substr(from, right.find('\n', from) - from);
    std::string text = "retained: " + retained_line + " | immediate: " + immediate_line;
    return text;
}

} // namespace

int main() {
    std::size_t compared = 0U;
    std::size_t failures = 0U;
#if defined(GUI_FORMS_REFERENCE_PIXELS)
    OffscreenRasterOptions raster_options{};
    raster_options.font_directory = GUI_FORMS_TEST_FONT_DIR;
    OffscreenRasterCreateResult made_raster = OffscreenRaster::create(raster_options);
    if (!made_raster.succeeded()) {
        std::cerr << "retained reference: the bundled faces make no raster\n";
        return 1;
    }
    const std::unique_ptr<OffscreenRaster> raster = made_raster.take_raster();
#endif
    for (const StockSpecimen& row : stock_specimens()) {
        for (const ReferenceState state : reference_states) {
            const Painted retained = paint_specimen(row, state, true);
            const Painted immediate = paint_specimen(row, state, false);
            ++compared;
            if (retained.first != immediate.first) {
                ++failures;
                std::cerr << "retained reference: " << row.control_id << " " << state_name(state)
                          << ": first paint differs: " << first_difference(retained.first, immediate.first) << '\n';
            }
            if (retained.driven != immediate.driven) {
                ++failures;
                std::cerr << "retained reference: " << row.control_id << " " << state_name(state)
                          << ": driven paint differs: " << first_difference(retained.driven, immediate.driven)
                          << '\n';
            }
#if defined(GUI_FORMS_REFERENCE_PIXELS)
            Painted retained_pixels{};
            Painted immediate_pixels{};
            capture_specimen(*raster, row, state, true, retained_pixels);
            capture_specimen(*raster, row, state, false, immediate_pixels);
            if (retained_pixels.captured != immediate_pixels.captured ||
                retained_pixels.pixels != immediate_pixels.pixels) {
                ++failures;
                std::cerr << "retained reference: " << row.control_id << " " << state_name(state)
                          << ": pixels differ\n";
            }
#endif
        }
    }
    detail::set_retained_presenting(true);
    if (failures > 0U) {
        std::cerr << "retained reference: " << failures << " differences in " << compared << " cases\n";
        return 1;
    }
    std::cout << "retained reference: " << compared << " cases equal\n";
    return 0;
}
