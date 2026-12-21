// TimelineStrip (gui-study item 32): labels the subject owns, beside a
// scroll bar the strip only follows. The tests hunt the class the item
// names: a long list with section labels keeps every label at its content
// position through scrolling, resizing and a new range, its kept labels
// never overlap, and the thumb label follows a drag. Also: labels are
// refused whole, an earlier bar is no longer followed, and the strip is a
// group to assistive technology.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/timeline_strip.hpp"
#include "gui_forms/controls/v_scroll_bar.hpp"
#include "gui_forms/semantics/types/semantic_types.hpp"
#include "gui_forms/window/window.hpp"

#include <cmath>
#include <cstddef>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;

int failures = 0;

void require(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}

[[nodiscard]] bool near(double left, double right) {
    return std::fabs(left - right) < 1e-6;
}

PointerEvent pointer(PointerAction action, Point at, PointerButton button) {
    PointerEvent event{};
    event.action = action;
    event.button = button;
    event.position = at;
    event.pointer_id = 1U;
    return event;
}

// A list of `count` sections every `every` units of a 0 to 1000 bar.
[[nodiscard]] std::vector<TimelineLabel> sections(std::size_t count, double every) {
    std::vector<TimelineLabel> labels{};
    for (std::size_t index = 0U; index < count; ++index) {
        labels.push_back(TimelineLabel{.position = static_cast<double>(index) * every,
                                       .text = "Section " + std::to_string(index)});
    }
    return labels;
}

struct Rig final {
    std::shared_ptr<Panel> root{make_control<Panel>(StableId("timeline.root"))};
    std::shared_ptr<VScrollBar> bar{make_control<VScrollBar>(StableId("timeline.bar"))};
    std::shared_ptr<TimelineStrip> strip{make_control<TimelineStrip>(StableId("timeline.strip"))};
    std::unique_ptr<Window> window{};

    Rig() {
        (*bar).set_range(0.0, 1000.0);
        (*bar).large_change = 100.0;
        (*bar).set_requested_bounds(Rect{0.0, 0.0, 18.0, 400.0});
        (*strip).set_requested_bounds(Rect{20.0, 0.0, 120.0, 400.0});
        (*root).add_child(bar);
        (*root).add_child(strip);
        window = std::make_unique<Window>(root, Size{200.0, 700.0});
        (*strip).follow(bar);
        (*window).perform_layout();
    }
};

// Every kept label is at its content position: its offset is the share of
// the range its position is, of the strip's height, and its text is
// centred on it unless that would cross an end; and no two overlap.
void require_at_content_positions(const TimelineStrip& strip, double height, std::string_view when) {
    const std::span<const TimelineLabel> labels = strip.labels();
    const std::span<const std::size_t> shown = strip.shown_labels();
    require(!shown.empty(), std::string("positions: labels are shown ") + std::string(when));
    double previous_bottom = -1.0;
    for (std::size_t kept = 0U; kept < shown.size(); ++kept) {
        const TimelineLabel& label = labels[shown[kept]];
        const stxlib::Optional<double> offset = strip.offset_of(label.position);
        require(offset.present() && near(*offset.value(), label.position / 1000.0 * height),
                std::string("positions: the offset is the content position ") + std::string(when));
        const Rect text = strip.label_bounds(kept);
        const double centred = *offset.value() - text.height * 0.5;
        const double clamped = std::fmin(std::fmax(centred, 0.0), height - text.height);
        require(near(text.y, clamped), std::string("positions: the text sits on its position ") + std::string(when));
        require(text.y >= previous_bottom, std::string("positions: kept labels do not overlap ") + std::string(when));
        previous_bottom = text.y + text.height;
    }
    require(shown.front() == 0U, std::string("positions: the first label is kept ") + std::string(when));
}

void test_positions_through_scroll_and_resize() {
    Rig rig{};
    const std::vector<TimelineLabel> labels = sections(21U, 50.0);
    (*rig.strip).set_labels(labels);
    require_at_content_positions(*rig.strip, 400.0, "after set_labels");
    const std::vector<std::size_t> before((*rig.strip).shown_labels().begin(), (*rig.strip).shown_labels().end());
    std::vector<Rect> bounds_before{};
    for (std::size_t kept = 0U; kept < before.size(); ++kept) {
        bounds_before.push_back((*rig.strip).label_bounds(kept));
    }
    // Scrolling moves no label.
    for (double value = 0.0; value <= 900.0; value += 37.0) {
        (*rig.bar).value = value;
        (*rig.window).perform_layout();
        const std::span<const std::size_t> shown = (*rig.strip).shown_labels();
        bool same = shown.size() == before.size();
        for (std::size_t kept = 0U; same && kept < shown.size(); ++kept) {
            same = shown[kept] == before[kept] && (*rig.strip).label_bounds(kept) == bounds_before[kept];
        }
        require(same, "scroll: the labels stay where they are at value " + std::to_string(value));
    }
    // Resizing places them again in the new extent.
    for (const double height : {600.0, 250.0, 400.0}) {
        (*rig.strip).set_requested_bounds(Rect{20.0, 0.0, 120.0, height});
        (*rig.window).perform_layout();
        require_at_content_positions(*rig.strip, height, "at height " + std::to_string(height));
    }
    // A new range moves every label to its share of it.
    (*rig.bar).set_range(0.0, 2000.0);
    (*rig.window).perform_layout();
    const stxlib::Optional<double> middle = (*rig.strip).offset_of(1000.0);
    require(middle.present() && near(*middle.value(), 200.0), "range: a new range halves the offsets");
    (*rig.bar).set_range(0.0, 1000.0);
    (*rig.window).perform_layout();
    require_at_content_positions(*rig.strip, 400.0, "after the range is restored");
}

void test_same_size_font_change() {
    Rig rig{};
    (*rig.strip).set_labels(sections(21U, 50.0));
    (*rig.window).perform_layout();
    const Rect strip = (*rig.strip).arranged_bounds();
    const Rect before = (*rig.strip).label_bounds(0U);
    static_cast<void>((*rig.strip).set_inline_style("font-size: 21px;"));
    (*rig.window).perform_layout();
    const Rect changed = (*rig.strip).label_bounds(0U);
    require((*rig.strip).arranged_bounds() == strip && changed.width > before.width && changed.height > before.height,
            "changing the font refreshes the clipping rectangles at the same size");
    require_at_content_positions(*rig.strip, 400.0, "after the font changes");
}

void test_dense_labels_thin() {
    Rig rig{};
    (*rig.strip).set_labels(sections(1001U, 1.0));
    require((*rig.strip).shown_labels().size() < 1001U, "thin: dense labels are thinned");
    require_at_content_positions(*rig.strip, 400.0, "when dense");
    // Out of the range or empty: never shown.
    std::vector<TimelineLabel> outside{{.position = -5.0, .text = "Before"},
                                       {.position = 500.0, .text = ""},
                                       {.position = 1005.0, .text = "After"},
                                       {.position = 10.0, .text = "Kept"}};
    (*rig.strip).set_labels(outside);
    const std::span<const std::size_t> shown = (*rig.strip).shown_labels();
    require(shown.size() == 1U && (*rig.strip).labels()[shown[0]].text == "Kept",
            "thin: labels outside the range or empty are not shown");
}

void test_thumb_label_follows_a_drag() {
    Rig rig{};
    (*rig.strip).set_labels(sections(21U, 50.0));
    const Rect thumb = (*rig.bar).thumb_bounds();
    const Rect bar = (*rig.bar).absolute_bounds();
    const Point grip{bar.x + thumb.x + thumb.width * 0.5, bar.y + thumb.y + thumb.height * 0.5};
    require(!(*rig.strip).dragging(), "drag: no thumb label at rest");
    static_cast<void>((*rig.window).dispatch_pointer(pointer(PointerAction::down, grip, PointerButton::primary)));
    for (double down = 20.0; down <= 200.0; down += 20.0) {
        static_cast<void>((*rig.window).dispatch_pointer(
            pointer(PointerAction::move, Point{grip.x, grip.y + down}, PointerButton::none)));
        const double value = (*rig.bar).value.read();
        require((*rig.strip).dragging(), "drag: the thumb label shows while dragging");
        const std::size_t section = static_cast<std::size_t>(std::floor(value / 50.0));
        require((*rig.strip).thumb_text() == "Section " + std::to_string(section),
                "drag: the thumb label is the section at the value " + std::to_string(value));
        (*rig.window).perform_layout();
        require((*rig.strip).parts().thumb_label.present, "drag: the thumb label is published");
    }
    static_cast<void>((*rig.window).dispatch_pointer(
        pointer(PointerAction::up, Point{grip.x, grip.y + 200.0}, PointerButton::primary)));
    require(!(*rig.strip).dragging(), "drag: the release hides the thumb label");
}

void test_refusals_and_follow() {
    Rig rig{};
    (*rig.strip).set_labels(sections(3U, 100.0));
    std::vector<TimelineLabel> bad = sections(3U, 100.0);
    bad[1].position = std::nan("");
    bool threw = false;
    try {
        (*rig.strip).set_labels(bad);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    require(threw && (*rig.strip).labels().size() == 3U && near((*rig.strip).labels()[1].position, 100.0),
            "refusal: a label not finite throws and changes nothing");
    // A second bar is followed; the first is not.
    std::shared_ptr<VScrollBar> other = make_control<VScrollBar>(StableId("timeline.other"));
    (*other).set_range(0.0, 500.0);
    (*rig.root).add_child(other);
    (*rig.strip).follow(other);
    (*rig.window).perform_layout();
    const stxlib::Optional<double> middle = (*rig.strip).offset_of(250.0);
    require(middle.present() && near(*middle.value(), 200.0), "follow: the new bar's range places the labels");
    (*rig.bar).set_range(0.0, 4000.0);
    const stxlib::Optional<double> still = (*rig.strip).offset_of(250.0);
    require(still.present() && near(*still.value(), 200.0), "follow: the earlier bar is no longer followed");
    const SemanticDescriptor described = (*rig.strip).semantic_descriptor();
    require(described.exposed && described.role == SemanticRole::group && described.name == "Timeline" &&
                described.value == std::string((*rig.strip).thumb_text()) && described.actions.empty(),
            "semantics: the strip is a group named Timeline, its value the section at the bar's value");
}

} // namespace

int main() {
    test_positions_through_scroll_and_resize();
    test_same_size_font_change();
    test_dense_labels_thin();
    test_thumb_label_follows_a_drag();
    test_refusals_and_follow();
    if (failures != 0) {
        std::cerr << failures << " timeline strip check(s) failed\n";
        return 1;
    }
    return 0;
}
