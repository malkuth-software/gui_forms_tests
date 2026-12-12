// The Windows Forms members of the information display family (Label,
// TextBlock, Badge, IndicatorLamp, InfoBanner, EmptyState, ProgressBar,
// ProgressRing, Spinner, Sparkline, SevenSegmentDisplay, LcdPane,
// StepIndicator, LcdGauge), each held to its documented behavior: every
// type's property table and its mouse events by click style
// (tests/support/member_contracts.hpp). The passive displays pass input
// through to the panel. InfoBanner and StepIndicator accept hits and
// their click styles govern which events reach them.

#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/badge.hpp"
#include "gui_forms/controls/empty_state.hpp"
#include "gui_forms/controls/gauge_base.hpp"
#include "gui_forms/controls/indicator_lamp.hpp"
#include "gui_forms/controls/info_banner.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/lcd_gauge.hpp"
#include "gui_forms/controls/lcd_pane.hpp"
#include "gui_forms/controls/progress_bar.hpp"
#include "gui_forms/controls/progress_ring.hpp"
#include "gui_forms/controls/range_control.hpp"
#include "gui_forms/controls/seven_segment_display.hpp"
#include "gui_forms/controls/sparkline.hpp"
#include "gui_forms/controls/spinner.hpp"
#include "gui_forms/controls/step_indicator.hpp"
#include "gui_forms/controls/text_block.hpp"
#include "support/member_contracts.hpp"

#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>

namespace {

using namespace gui_forms;
using test_support::check_mouse_events_by_click_style;
using test_support::check_property_table;

// Each table through its own type's static accessor (called on an
// instance, so the call names the type it belongs to), over its base's.
void property_tables() {
    std::shared_ptr<Label> label = make_control<Label>(StableId("members.table.label"), "Text");
    check_property_table(*label, (*label).label_property_entries(), Control::control_property_entries(), "Label");
    std::shared_ptr<TextBlock> text_block = make_control<TextBlock>(StableId("members.table.text-block"), "Text");
    check_property_table(*text_block, (*text_block).text_block_property_entries(), Control::control_property_entries(), "TextBlock");
    std::shared_ptr<Badge> badge = make_control<Badge>(StableId("members.table.badge"));
    check_property_table(*badge, (*badge).badge_property_entries(), Control::control_property_entries(), "Badge");
    std::shared_ptr<IndicatorLamp> indicator_lamp = make_control<IndicatorLamp>(StableId("members.table.indicator-lamp"), "Lamp");
    check_property_table(*indicator_lamp, (*indicator_lamp).indicator_lamp_property_entries(), Control::control_property_entries(), "IndicatorLamp");
    std::shared_ptr<InfoBanner> info_banner = make_control<InfoBanner>(StableId("members.table.info-banner"));
    check_property_table(*info_banner, (*info_banner).info_banner_property_entries(), Control::control_property_entries(), "InfoBanner");
    std::shared_ptr<EmptyState> empty_state = make_control<EmptyState>(StableId("members.table.empty-state"));
    check_property_table(*empty_state, (*empty_state).empty_state_property_entries(), Control::control_property_entries(), "EmptyState");
    std::shared_ptr<ProgressBar> progress_bar = make_control<ProgressBar>(StableId("members.table.progress-bar"));
    check_property_table(*progress_bar, (*progress_bar).progress_bar_property_entries(), RangeControl::range_control_property_entries(), "ProgressBar");
    std::shared_ptr<ProgressRing> progress_ring = make_control<ProgressRing>(StableId("members.table.progress-ring"));
    check_property_table(*progress_ring, (*progress_ring).progress_ring_property_entries(), Control::control_property_entries(), "ProgressRing");
    std::shared_ptr<Spinner> spinner = make_control<Spinner>(StableId("members.table.spinner"));
    check_property_table(*spinner, (*spinner).spinner_property_entries(), Control::control_property_entries(), "Spinner");
    std::shared_ptr<Sparkline> sparkline = make_control<Sparkline>(StableId("members.table.sparkline"));
    check_property_table(*sparkline, (*sparkline).sparkline_property_entries(), Control::control_property_entries(), "Sparkline");
    std::shared_ptr<SevenSegmentDisplay> seven_segment_display = make_control<SevenSegmentDisplay>(StableId("members.table.seven-segment-display"));
    check_property_table(*seven_segment_display, (*seven_segment_display).seven_segment_display_property_entries(), Control::control_property_entries(), "SevenSegmentDisplay");
    std::shared_ptr<LcdPane> lcd_pane = make_control<LcdPane>(StableId("members.table.lcd-pane"));
    check_property_table(*lcd_pane, (*lcd_pane).lcd_pane_property_entries(), Control::control_property_entries(), "LcdPane");
    std::shared_ptr<StepIndicator> step_indicator = make_control<StepIndicator>(StableId("members.table.step-indicator"));
    check_property_table(*step_indicator, (*step_indicator).step_indicator_property_entries(), Control::control_property_entries(), "StepIndicator");
    std::shared_ptr<LcdGauge> lcd_gauge = make_control<LcdGauge>(StableId("members.table.lcd-gauge"));
    check_property_table(*lcd_gauge, (*lcd_gauge).lcd_gauge_property_entries(), GaugeBase::gauge_base_property_entries(), "LcdGauge");
}

void mouse_events() {
    check_mouse_events_by_click_style(make_control<Label>(StableId("members.mouse.label"), "Text"), "Label", test_support::MouseTarget::parent);
    check_mouse_events_by_click_style(make_control<TextBlock>(StableId("members.mouse.text-block"), "Text"), "TextBlock", test_support::MouseTarget::parent);
    check_mouse_events_by_click_style(make_control<Badge>(StableId("members.mouse.badge")), "Badge", test_support::MouseTarget::parent);
    check_mouse_events_by_click_style(make_control<IndicatorLamp>(StableId("members.mouse.indicator-lamp"), "Lamp"), "IndicatorLamp", test_support::MouseTarget::parent);
    check_mouse_events_by_click_style(make_control<InfoBanner>(StableId("members.mouse.info-banner")), "InfoBanner");
    check_mouse_events_by_click_style(make_control<EmptyState>(StableId("members.mouse.empty-state")), "EmptyState", test_support::MouseTarget::parent);
    check_mouse_events_by_click_style(make_control<ProgressBar>(StableId("members.mouse.progress-bar")), "ProgressBar", test_support::MouseTarget::parent);
    check_mouse_events_by_click_style(make_control<ProgressRing>(StableId("members.mouse.progress-ring")), "ProgressRing", test_support::MouseTarget::parent);
    check_mouse_events_by_click_style(make_control<Spinner>(StableId("members.mouse.spinner")), "Spinner", test_support::MouseTarget::parent);
    check_mouse_events_by_click_style(make_control<Sparkline>(StableId("members.mouse.sparkline")), "Sparkline", test_support::MouseTarget::parent);
    check_mouse_events_by_click_style(make_control<SevenSegmentDisplay>(StableId("members.mouse.seven-segment-display")), "SevenSegmentDisplay", test_support::MouseTarget::parent);
    check_mouse_events_by_click_style(make_control<LcdPane>(StableId("members.mouse.lcd-pane")), "LcdPane", test_support::MouseTarget::parent);
    check_mouse_events_by_click_style(make_control<StepIndicator>(StableId("members.mouse.step-indicator")), "StepIndicator");
    check_mouse_events_by_click_style(make_control<LcdGauge>(StableId("members.mouse.lcd-gauge")), "LcdGauge", test_support::MouseTarget::parent);
}

} // namespace

int main() {
    try {
        property_tables();
        mouse_events();
    } catch (const std::exception& failure) {
        std::cerr << "members_information_display_tests: " << failure.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "members_information_display_tests: property tables, mouse events by click style\n";
    return EXIT_SUCCESS;
}
