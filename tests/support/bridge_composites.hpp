#pragma once

// The bridge composites (demo/bridge/controls): sixteen composite controls
// written as .control documents, fixtures for the tests that hold for every
// composite of a real set. A program that includes this names the directory
// in GUI_FORMS_BRIDGE_CONTROLS_DIR (cmake/TestPaths.cmake).

#include "gui_forms/composites/composite_control/composite_control.hpp"
#include "gui_forms/controls/badge.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/flex_panel.hpp"
#include "gui_forms/controls/indicator_lamp.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/linear_gauge.hpp"
#include "gui_forms/controls/radial_gauge.hpp"
#include "gui_forms/controls/seven_segment_display.hpp"
#include "gui_forms/controls/toggle_switch.hpp"
#include "gui_forms/controls/track_bar.hpp"
#include "test_paths.hpp"

#include <array>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#ifndef GUI_FORMS_BRIDGE_CONTROLS_DIR
#error "GUI_FORMS_BRIDGE_CONTROLS_DIR names demo/bridge/controls"
#endif

namespace gui_forms::test_support {

// The child types the composites name.
inline constexpr std::array<CompositeChildType, 10> bridge_child_types{
    composite_child_type<FlexPanel>("flex_panel"),
    composite_child_type<Label>("label"),
    composite_child_type<Button>("button"),
    composite_child_type<Badge>("badge"),
    composite_child_type<IndicatorLamp>("indicator_lamp"),
    composite_child_type<LinearGauge>("linear_gauge"),
    composite_child_type<RadialGauge>("radial_gauge"),
    composite_child_type<SevenSegmentDisplay>("seven_segment_display"),
    composite_child_type<ToggleSwitch>("toggle_switch"),
    composite_child_type<TrackBar>("track_bar"),
};

// The composites by document name, in the order the committed control
// schema lists them (manifests/control-schema.json, composites).
inline constexpr std::array<std::string_view, 16> bridge_composite_names{
    "bridge-alert-row",     "bridge-bar-gauge", "bridge-switch-unit",  "bridge-radial-gauge",
    "bridge-command-lever", "bridge-top-bar",   "bridge-alert-button", "bridge-mode-key",
    "bridge-readout",       "bridge-frequency", "bridge-brilliance",   "bridge-setpoint-readout",
    "bridge-rate-of-turn",  "bridge-rudder",    "bridge-heading",      "bridge-attitude"};

// A file's bytes as text; empty when it cannot be read.
[[nodiscard]] inline std::string read_text_file(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    std::ostringstream contents{};
    contents << stream.rdbuf();
    std::string text = contents.str();
    return text;
}

// One of each composite, "bridge.<name>", in bridge_composite_names' order.
// Throws std::runtime_error naming the document the loader refuses.
[[nodiscard]] inline std::vector<std::shared_ptr<CompositeControl>> make_bridge_composites() {
    std::vector<std::shared_ptr<CompositeControl>> composites{};
    composites.reserve(bridge_composite_names.size());
    const std::filesystem::path directory(std::string(GUI_FORMS_BRIDGE_CONTROLS_DIR));
    for (const std::string_view name : bridge_composite_names) {
        const std::string file = std::string(name) + ".control";
        const std::string text = read_text_file(directory / file);
        const CompositeLoadResult loaded = load_composite_definition(file, text, bridge_child_types);
        if (!loaded) throw std::runtime_error("the bridge composite does not load: " + file);
        composites.push_back(
            make_control<CompositeControl>(StableId("bridge." + std::string(name)), loaded.definition));
    }
    return composites;
}

} // namespace gui_forms::test_support
