// The OS presentation preferences a host reports (gui-study items 1 and 2):
// each setting arrives through the host's compositor report, changes with
// the next one, and is overridden by the window's PresentationOverrides;
// whether an assistive technology is attached flips with the report and has
// no override. And the class rule: a presentation change restyles and
// repaints, and lays out only for the fields that change sizes (text_scale
// and minimum_content_scale), whichever field it is.
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/event/delegate/delegate.hpp"
#include "gui_forms/event/subscription_token/subscription_token.hpp"
#include "gui_forms/host/compositor/window_backdrop.hpp"
#include "gui_forms/host/types/host_types.hpp"
#include "gui_forms/presentation/presentation_types.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "headless_host.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace gui_forms;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// Counts its layout callbacks.
class CountingControl final : public Control {
public:
    explicit CountingControl(StableId id) : Control(std::move(id)) {}
    Size measure(Size available) override {
        ++measure_calls;
        return Control::measure(available);
    }
    void arrange(Rect bounds) override {
        ++arrange_calls;
        Control::arrange(bounds);
    }
    std::uint64_t measure_calls{};
    std::uint64_t arrange_calls{};
};

// Records what each presentation_changed carried.
struct PresentationRecorder final {
    std::vector<PresentationSettings> seen{};
    void record(const PresentationSettings& settings) { seen.push_back(settings); }
};

CompositorState base_state(std::uint64_t generation) {
    CompositorState state{};
    state.generation.value = generation;
    state.compositing = CompositorPresence::present;
    state.support = {WindowBackdropSupport::supported, WindowBackdropSupport::supported,
                     WindowBackdropSupport::host_unsupported, WindowBackdropSupport::host_unsupported};
    return state;
}

struct Hosted final {
    Hosted()
        : root(make_control<Control>(StableId("root"))), child(make_control<CountingControl>(StableId("root.child"))),
          window(root, {120.0, 90.0}), host(window) {
        (*child).set_requested_bounds({10.0, 10.0, 60.0, 30.0});
        (*root).add_child(child);
        require(host.dispatch(HostAttachEvent{{120.0, 90.0}, 1.0}, 1).accepted(), "attach refused");
    }
    std::shared_ptr<Control> root;
    std::shared_ptr<CountingControl> child;
    Window window;
    host::HeadlessHost host;
    std::uint64_t generation{0U};
    std::uint64_t sequence{1U};

    void report(CompositorState state) {
        generation = generation + 1U;
        sequence = sequence + 1U;
        state.generation.value = generation;
        require(host.dispatch(HostCompositorEvent{state}, sequence).accepted(), "a compositor report refused");
    }
};

// One host-reported preference: how the report carries it, how the window
// reads it, and its override (none for a fact with no override).
struct HostCase final {
    const char* name;
    void (*report)(CompositorState& state, bool on);
    bool (*read)(const PresentationSettings& settings);
    void (*override_to)(PresentationOverrides& overrides, bool on);
};

void report_high_contrast(CompositorState& state, bool on) { state.high_contrast = on; }
void report_reduced_motion(CompositorState& state, bool on) { state.reduced_motion = on; }
void report_reduced_transparency(CompositorState& state, bool on) { state.reduced_transparency = on; }
void report_text_scale(CompositorState& state, bool on) { state.text_scale = on ? 1.5 : 1.0; }
void report_assistive(CompositorState& state, bool on) { state.assistive_technology = on; }
bool read_high_contrast(const PresentationSettings& settings) { return settings.high_contrast; }
bool read_reduced_motion(const PresentationSettings& settings) { return settings.reduced_motion; }
bool read_reduced_transparency(const PresentationSettings& settings) { return settings.reduced_transparency; }
bool read_text_scale(const PresentationSettings& settings) { return settings.text_scale == 1.5; }
bool read_assistive(const PresentationSettings& settings) { return settings.assistive_technology_active; }
void override_high_contrast(PresentationOverrides& overrides, bool on) {
    overrides.high_contrast = stxlib::Optional<bool>::of(on);
}
void override_reduced_motion(PresentationOverrides& overrides, bool on) {
    overrides.reduced_motion = stxlib::Optional<bool>::of(on);
}
void override_reduced_transparency(PresentationOverrides& overrides, bool on) {
    overrides.reduced_transparency = stxlib::Optional<bool>::of(on);
}
void override_text_scale(PresentationOverrides& overrides, bool on) {
    overrides.text_scale = stxlib::Optional<double>::of(on ? 1.5 : 1.0);
}

constexpr HostCase host_cases[] = {
    {"high contrast", &report_high_contrast, &read_high_contrast, &override_high_contrast},
    {"reduced motion", &report_reduced_motion, &read_reduced_motion, &override_reduced_motion},
    {"reduced transparency", &report_reduced_transparency, &read_reduced_transparency,
     &override_reduced_transparency},
    {"text scale", &report_text_scale, &read_text_scale, &override_text_scale},
    {"assistive technology", &report_assistive, &read_assistive, nullptr},
};

void fail_case(const HostCase& entry, const char* what) {
    throw std::runtime_error(std::string(entry.name) + ": " + what);
}

// Each preference arrives with a report, changes with the next, and the
// window's override wins over both; the assistive-technology fact flips
// with the report, and a reader of presentation_changed sees the flip.
void test_host_preferences_arrive_change_and_yield() {
    for (const HostCase& entry : host_cases) {
        const std::unique_ptr<Hosted> held = std::make_unique<Hosted>();
        Hosted& hosted = *held;
        PresentationRecorder recorder{};
        const SubscriptionToken token = hosted.window.presentation_changed().subscribe(
            Delegate<const PresentationSettings&>::bind<PresentationRecorder, &PresentationRecorder::record>(
                recorder));
        if ((*entry.read)(hosted.window.presentation_settings())) fail_case(entry, "set before any report");
        CompositorState state = base_state(0U);
        (*entry.report)(state, true);
        hosted.report(state);
        hosted.window.perform_layout();
        if (!(*entry.read)(hosted.window.presentation_settings())) fail_case(entry, "the report did not arrive");
        if (recorder.seen.empty() || !(*entry.read)(recorder.seen.back())) {
            fail_case(entry, "presentation_changed did not carry the report");
        }
        (*entry.report)(state, false);
        hosted.report(state);
        hosted.window.perform_layout();
        if ((*entry.read)(hosted.window.presentation_settings())) fail_case(entry, "the change did not arrive");
        if (entry.override_to == nullptr) {
            // No override: the program's own settings do not change the fact.
            PresentationSettings own = hosted.window.presentation_settings();
            own.assistive_technology_active = true;
            hosted.window.set_presentation_settings(own);
            if ((*entry.read)(hosted.window.presentation_settings())) {
                fail_case(entry, "a program's setting changed a host fact");
            }
            continue;
        }
        PresentationOverrides overrides{};
        (*entry.override_to)(overrides, true);
        hosted.window.set_presentation_overrides(overrides);
        if (!(*entry.read)(hosted.window.presentation_settings())) fail_case(entry, "the override did not win");
        hosted.report(state);
        (*entry.report)(state, true);
        hosted.report(state);
        (*entry.report)(state, false);
        hosted.report(state);
        if (!(*entry.read)(hosted.window.presentation_settings())) {
            fail_case(entry, "a host change beat the override");
        }
        hosted.window.set_presentation_overrides(PresentationOverrides{});
        if ((*entry.read)(hosted.window.presentation_settings())) {
            fail_case(entry, "clearing the override did not restore the host's value");
        }
    }
}

// One PresentationSettings field changed by the program, and whether its
// change may lay the window out.
struct FieldCase final {
    const char* name;
    void (*change)(PresentationSettings& settings);
    bool lays_out;
};

void change_text_scale(PresentationSettings& settings) { settings.text_scale = 1.25; }
void change_high_contrast(PresentationSettings& settings) { settings.high_contrast = true; }
void change_reduced_motion(PresentationSettings& settings) { settings.reduced_motion = true; }
void change_sound(PresentationSettings& settings) { settings.sound_enabled = false; }
void change_ambient_motion(PresentationSettings& settings) { settings.ambient_motion = false; }
void change_reduced_transparency(PresentationSettings& settings) { settings.reduced_transparency = true; }
void change_double_click(PresentationSettings& settings) {
    settings.double_click_milliseconds = 700U;
    settings.double_click_origin = SettingOrigin::host;
}
void change_caret(PresentationSettings& settings) {
    settings.caret.blink_milliseconds = settings.caret.blink_milliseconds + 100U;
}
void change_colour_scheme(PresentationSettings& settings) { settings.colour_scheme = ColourScheme::dark; }
void change_minimum_content_scale(PresentationSettings& settings) { settings.minimum_content_scale = 0.75; }

constexpr FieldCase field_cases[] = {
    {"text_scale", &change_text_scale, true},
    {"high_contrast", &change_high_contrast, false},
    {"reduced_motion", &change_reduced_motion, false},
    {"sound_enabled", &change_sound, false},
    {"ambient_motion", &change_ambient_motion, false},
    {"reduced_transparency", &change_reduced_transparency, false},
    {"double_click", &change_double_click, false},
    {"caret", &change_caret, false},
    {"colour_scheme", &change_colour_scheme, false},
    {"minimum_content_scale", &change_minimum_content_scale, true},
};

// The class rule over every field a program sets, and the host's
// assistive-technology fact: a change that does not change sizes is a
// restyle and a repaint, never a layout.
void test_presentation_changes_lay_out_only_for_sizes() {
    for (const FieldCase& entry : field_cases) {
        const std::unique_ptr<Hosted> held = std::make_unique<Hosted>();
        Hosted& hosted = *held;
        hosted.window.perform_layout();
        static_cast<void>(hosted.window.take_damage());
        (*hosted.child).measure_calls = 0U;
        (*hosted.child).arrange_calls = 0U;
        PresentationSettings settings = hosted.window.presentation_settings();
        (*entry.change)(settings);
        hosted.window.set_presentation_settings(settings);
        hosted.window.perform_layout();
        const bool laid_out = (*hosted.child).measure_calls != 0U || (*hosted.child).arrange_calls != 0U;
        if (laid_out != entry.lays_out) {
            throw std::runtime_error(std::string(entry.name) +
                                     (entry.lays_out ? ": a size change did not lay out"
                                                     : ": a change that keeps sizes laid the window out"));
        }
    }
    const std::unique_ptr<Hosted> held = std::make_unique<Hosted>();
    Hosted& hosted = *held;
    hosted.window.perform_layout();
    (*hosted.child).measure_calls = 0U;
    (*hosted.child).arrange_calls = 0U;
    CompositorState state = base_state(0U);
    state.assistive_technology = true;
    hosted.report(state);
    hosted.window.perform_layout();
    require(hosted.window.presentation_settings().assistive_technology_active &&
                (*hosted.child).measure_calls == 0U && (*hosted.child).arrange_calls == 0U,
            "an assistive technology attaching never lays the window out");
    // High contrast restyles: the window owes a paint.
    state.high_contrast = true;
    hosted.report(state);
    hosted.window.perform_layout();
    require(!hosted.window.take_damage().bounds().empty(), "a high-contrast change repaints");
}

} // namespace

int main() {
    try {
        test_host_preferences_arrive_change_and_yield();
        test_presentation_changes_lay_out_only_for_sizes();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
