// The two scroll settings (gui-study item 21; owner, 2026-12-14):
// auto_scroll, on by default, and has_scrollbars. One class test over
// random content and viewport sizes, on both settings:
// - with has_scrollbars, a bar stands beside the viewport on exactly the
//   axes that overflow (a bar's thickness counted against the other axis),
//   and the viewport is the client less the shown bars;
// - autohide (auto_scroll without has_scrollbars): the viewport is the
//   whole client, no bar part is published until the content scrolls, and
//   a scroll shows the bars over the content's edge, inside the client;
// - the anchors are upper and inline start, left to right upper left and
//   right to left upper right (owner, 2026-12-14): through any resize the
//   scroll position is the one held before it, clamped to the new range,
//   so the upper inline-start content point stays put.

#include "gui_forms/basic_controls.hpp"
#include "gui_forms/container_controls.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/scrollable_control.hpp"
#include "gui_forms/window.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <string>

using namespace gui_forms;

namespace {

int failures = 0;

void require(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

bool near(double left, double right) {
    return std::abs(left - right) <= 0.01;
}

class Draw final {
public:
    explicit Draw(std::uint32_t seed) : state_(seed) {}
    double between(std::uint32_t low, std::uint32_t high) {
        state_ = state_ * 1664525U + 1013904223U;
        return static_cast<double>(low + (state_ >> 8U) % (high - low + 1U));
    }

private:
    std::uint32_t state_{};
};

struct Scroller final {
    std::shared_ptr<Panel> panel{};
    std::shared_ptr<Control> content{};
};

Scroller scroller(const std::string& id, Size content) {
    Scroller made{};
    made.panel = make_control<Panel>(StableId(id));
    (*made.panel).padding = {0.0, 0.0, 0.0, 0.0};
    made.content = make_control<Control>(StableId(id + ".content"));
    (*made.content).margin = {0.0, 0.0, 0.0, 0.0};
    (*made.content).set_requested_bounds({0.0, 0.0, content.width, content.height});
    (*made.panel).add_child(made.content);
    return made;
}

// The bar thickness the theme gives: a panel overflowing on both axes
// loses it from each.
double bar_thickness() {
    const Scroller probe = scroller("scroll.probe", Size{1000.0, 1000.0});
    Window window(probe.panel, Size{200.0, 200.0});
    window.perform_layout();
    const double thickness = 200.0 - (*probe.panel).viewport_rectangle().width;
    return thickness;
}

struct Bars final {
    bool horizontal{};
    bool vertical{};
};

// Which axes overflow, a shown bar taking its thickness from the other.
Bars expected_bars(Size content, Size client, double reserved) {
    Bars bars{};
    for (int pass = 0; pass < 3; ++pass) {
        const bool horizontal = content.width > client.width - (bars.vertical ? reserved : 0.0) + 0.001;
        const bool vertical = content.height > client.height - (bars.horizontal ? reserved : 0.0) + 0.001;
        if (horizontal == bars.horizontal && vertical == bars.vertical) {
            break;
        }
        bars = Bars{horizontal, vertical};
    }
    return bars;
}

std::string describe(Size content, Size client, bool shown) {
    return std::string(shown ? "bars" : "autohide") + " content " + std::to_string(content.width) + "x" +
           std::to_string(content.height) + " in " + std::to_string(client.width) + "x" +
           std::to_string(client.height);
}

void test_default() {
    const std::shared_ptr<Panel> panel = make_control<Panel>(StableId("scroll.default"));
    require((*panel).auto_scroll.read() && (*panel).has_scrollbars.read() && !(*panel).scroll_bars_autohide(),
            "auto_scroll and has_scrollbars are on by default");
    (*panel).has_scrollbars = false;
    require((*panel).scroll_bars_autohide(), "auto scroll without has_scrollbars is autohide");
    (*panel).auto_scroll = false;
    require(!(*panel).scroll_bars_autohide(), "without auto scroll there is nothing to hide");
}

void test_random_sizes() {
    const double thickness = bar_thickness();
    require(thickness > 0.0, "a shown bar takes space");
    Draw draw(21U);
    for (std::uint32_t round = 0U; round < 150U; ++round) {
        const Size content{draw.between(20U, 900U), draw.between(20U, 900U)};
        const Size client{draw.between(60U, 600U), draw.between(60U, 600U)};
        for (const bool shown : {true, false}) {
            const std::string where = describe(content, client, shown);
            const Scroller made = scroller("scroll." + std::to_string(round), content);
            (*made.panel).has_scrollbars = shown;
            Window window(made.panel, client);
            window.perform_layout();
            const double reserved = shown ? thickness : 0.0;
            const Bars bars = expected_bars(content, client, reserved);
            require((*made.panel).hscroll() == bars.horizontal && (*made.panel).vscroll() == bars.vertical,
                    where + ": the axes that scroll are the axes that overflow");
            const Rect viewport = (*made.panel).viewport_rectangle();
            require(near(viewport.width, client.width - (bars.vertical ? reserved : 0.0)) &&
                        near(viewport.height, client.height - (bars.horizontal ? reserved : 0.0)),
                    where + ": the viewport is the client less the shown bars");
            const ScrollableControl::Parts parts = (*made.panel).parts().scrollable;
            if (shown) {
                require(parts.vertical_track.present == bars.vertical &&
                            parts.horizontal_track.present == bars.horizontal,
                        where + ": a bar stands on each overflowing axis and no other");
                if (bars.vertical) {
                    require(parts.vertical_track.bounds.x >= viewport.width - 0.01,
                            where + ": the vertical bar stands beside the viewport");
                }
                continue;
            }
            require(!parts.vertical_track.present && !parts.horizontal_track.present &&
                        !(*made.panel).scroll_bars_revealed(),
                    where + ": autohide shows no bar while the content is still");
            if (!bars.horizontal && !bars.vertical) {
                continue;
            }
            static_cast<void>((*made.panel).scroll_to(Point{bars.horizontal ? 5.0 : 0.0, bars.vertical ? 5.0 : 0.0}));
            window.perform_layout();
            const ScrollableControl::Parts scrolled = (*made.panel).parts().scrollable;
            require((*made.panel).scroll_bars_revealed() && scrolled.vertical_track.present == bars.vertical &&
                        scrolled.horizontal_track.present == bars.horizontal,
                    where + ": a scroll shows the overflowing axes' bars");
            if (bars.vertical) {
                require(scrolled.vertical_track.bounds.right() <= client.width + 0.01 &&
                            scrolled.vertical_track.bounds.x < viewport.width,
                        where + ": autohide's bar stands over the content, inside the client");
            }
        }
    }
}

// Left to right the anchor is upper left; right to left, upper right.
void test_upper_inline_start_anchor(bool right_to_left) {
    Draw draw(right_to_left ? 2113U : 2112U);
    const std::string direction = right_to_left ? "rtl" : "ltr";
    for (std::uint32_t round = 0U; round < 80U; ++round) {
        const Size content{draw.between(300U, 1200U), draw.between(300U, 1200U)};
        const Size first{draw.between(80U, 280U), draw.between(80U, 280U)};
        const Scroller made = scroller("scroll.anchor." + direction + "." + std::to_string(round), content);
        if (round % 2U == 1U) {
            (*made.panel).has_scrollbars = false;
        }
        if (right_to_left) {
            (*made.panel).layout_direction = LayoutDirection::right_to_left;
        }
        Window window(made.panel, first);
        window.perform_layout();
        const Point held{draw.between(0U, 400U), draw.between(0U, 400U)};
        static_cast<void>((*made.panel).scroll_to(held));
        window.perform_layout();
        Point before = (*made.panel).scroll_position();
        for (int resize = 0; resize < 4; ++resize) {
            const Size next{draw.between(60U, 900U), draw.between(60U, 900U)};
            window.resize(next);
            window.perform_layout();
            const Rect viewport = (*made.panel).viewport_rectangle();
            const double most_x = (*made.panel).hscroll() ? std::max(0.0, content.width - viewport.width) : 0.0;
            const double most_y = (*made.panel).vscroll() ? std::max(0.0, content.height - viewport.height) : 0.0;
            const Point position = (*made.panel).scroll_position();
            const std::string where =
                direction + " anchor round " + std::to_string(round) + " resize " + std::to_string(resize);
            require(std::abs(position.x - std::min(before.x, most_x)) <= 1.0 &&
                        std::abs(position.y - std::min(before.y, most_y)) <= 1.0,
                    where + ": the scroll position holds, clamped to the new range");
            if (right_to_left) {
                // Upper right: the content's right edge stands the position
                // past the viewport's right edge.
                const double right_edge = (*made.content).arranged_bounds().x + content.width;
                const double viewport_right = viewport.x + viewport.width;
                require(std::abs(right_edge - (viewport_right + position.x)) <= 1.0,
                        where + ": the content's right edge is where the position puts it");
            } else {
                require(near((*made.content).arranged_bounds().x, -std::round(position.x)) ||
                            near((*made.content).arranged_bounds().x, -position.x),
                        where + ": the content's left edge is where the position puts it");
            }
            // A clamp is kept: the next resize holds the clamped position.
            before = position;
        }
    }
}

} // namespace

int main() {
    try {
        test_default();
        test_random_sizes();
        test_upper_inline_start_anchor(false);
        test_upper_inline_start_anchor(true);
    } catch (const std::exception& failure) {
        std::cerr << "FAIL: " << failure.what() << '\n';
        return 1;
    }
    if (failures != 0) {
        std::cerr << failures << " scroll settings checks failed\n";
        return 1;
    }
    std::cout << "scroll settings tests passed\n";
    return 0;
}
