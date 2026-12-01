#include "support.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/lcd_gauge.hpp"
#include "gui_forms/controls/lcd_pane.hpp"

#include <memory>
#include <string>
#include <string_view>

// The lcd-panes page: the LCD pane in each lamp mode and the gauge at
// several values, all in gui.material whatever the Gallery's theme.
namespace gallery_pages_tests {
namespace {

template <typename Kind>
std::shared_ptr<Kind> find_lcd(Window& window, std::string_view id) {
    const std::shared_ptr<Kind> found = std::dynamic_pointer_cast<Kind>(window.find(id));
    require(found != nullptr, "the lcd-panes page has its control");
    return found;
}

} // namespace

void test_lcd_panes(Window& window) {
    select_page(window, "lcd-panes");
    const std::shared_ptr<LcdPane> off = find_lcd<LcdPane>(window, "gallery.lcd.pane.off");
    const std::shared_ptr<LcdPane> on = find_lcd<LcdPane>(window, "gallery.lcd.pane.on");
    const std::shared_ptr<LcdPane> green = find_lcd<LcdPane>(window, "gallery.lcd.pane.green");
    const std::shared_ptr<LcdPane> timed = find_lcd<LcdPane>(window, "gallery.lcd.pane.timed");
    const std::shared_ptr<LcdPane> blink = find_lcd<LcdPane>(window, "gallery.lcd.pane.blink");
    const std::shared_ptr<LcdPane> flash = find_lcd<LcdPane>(window, "gallery.lcd.pane.flash");
    const std::shared_ptr<LcdPane> bar = find_lcd<LcdPane>(window, "gallery.lcd.pane.bar");
    if (!off || !on || !green || !timed || !blink || !flash || !bar) return;
    require((*off).backlight.read() == LcdBacklight::off && (*on).backlight.read() == LcdBacklight::on &&
                (*timed).backlight.read() == LcdBacklight::timed &&
                (*blink).backlight.read() == LcdBacklight::slow_blink &&
                (*flash).backlight.read() == LcdBacklight::flash,
            "the page shows the lamp off, on and in each mode");
    const Color* const lamp = (*green).lamp_color.read().value();
    require(lamp != nullptr && *lamp == engine_lcd::green_lamp, "one pane lights green");
    require((*bar).icon_dots().lit_count() > 0U, "one pane sets dots under its text");
    const engine_lcd::LcdGridShape shape = (*bar).grid();
    require(shape.columns == (*bar).icon_dots().columns() && shape.rows == (*bar).icon_dots().rows(),
            "the bar's dots are made for the tall pane's grid");
    require((*off).semantic_descriptor().value == (*off).text.read(), "each pane reads its text as its value");

    // The activity button wakes the timed lamp again.
    click(window, window.find("gallery.lcd.activity"));
    require((*timed).lamp_level() > 0.999, "Activity lights the timed lamp");

    const std::shared_ptr<LcdGauge> low = find_lcd<LcdGauge>(window, "gallery.lcd.gauge.low");
    const std::shared_ptr<LcdGauge> full = find_lcd<LcdGauge>(window, "gallery.lcd.gauge.full");
    if (!low || !full) return;
    require((*low).backlight.read() == LcdBacklight::off && (*full).backlight.read() == LcdBacklight::on,
            "the gauges show the lamp off and on");
    require((*low).value.read() < (*full).value.read(), "the gauges show several values");
    require((*full).semantic_descriptor().value == "88 kPa", "a gauge reads its value with its units");
}

} // namespace gallery_pages_tests
