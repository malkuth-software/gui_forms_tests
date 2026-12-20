#include "gui_forms/application/application.hpp"
#include "gui_forms/binding/property_type/property_type.hpp"
#include "gui_forms/components/tool_tip/tool_tip.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/types/part_raster/part_raster.hpp"
#include "gui_forms/types/engine_types/engine_types.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/combo_box.hpp"
#include "gui_forms/controls/combo_box_values.hpp"
#include "gui_forms/controls/numeric_up_down.hpp"
#include "gui_forms/controls/rich_text_box.hpp"
#include "gui_forms/controls/tab_control.hpp"
#include "gui_forms/controls/tab_page.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/controls/tool_strip.hpp"
#include "gui_forms/event/subscription_token/subscription_token.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/scheduler/types/scheduler_types.hpp"
#include "gui_forms/semantics/types/semantic_types.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/text/markdown/markdown.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/visual_inspection/types/visual_inspection_types.hpp"
#include "gui_forms/surface_root/tool_tips/tool_tips.hpp"
#include "gui_forms/window/window.hpp"
#include "src/core/surface_root/tool_tips/tool_tip_bubble.hpp"
#include "src/core/surface_root/tool_tips/tool_tip_width.hpp"
#include "support/professional_theme.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <stxlib/optional.hpp>

namespace {

using namespace gui_forms;
using namespace std::chrono_literals;

// show_tool_tip takes stxlib::Optional; a plain duration, {} or a standard
// optional (its overload left in S1-1) must not reach it. Each is refused
// (the deleted overload, an ambiguity or no conversion), and the stxlib form
// and the default are accepted.
template <typename Root>
concept takes_plain_duration = requires(Root& root, const Control::Ptr& target) {
    root.show_tool_tip(target, std::chrono::milliseconds(0));
};
template <typename Root>
concept takes_empty_duration = requires(Root& root, const Control::Ptr& target) { root.show_tool_tip(target, {}); };
template <typename Root>
concept takes_optional_duration = requires(Root& root, const Control::Ptr& target) {
    root.show_tool_tip(target, stxlib::Optional<std::chrono::milliseconds>::none());
    root.show_tool_tip(target);
};
template <typename Root>
concept takes_standard_duration = requires(Root& root, const Control::Ptr& target) {
    root.show_tool_tip(target, std::optional<std::chrono::milliseconds>{});
};
static_assert(!takes_plain_duration<Window> && !takes_empty_duration<Window> && !takes_standard_duration<Window>);
static_assert(takes_optional_duration<Window>);

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

const SemanticNode* find_role(const std::vector<SemanticNode>& nodes,
                              SemanticRole role) {
    for (const gui_forms::SemanticNode& node : nodes) {
        if (node.role == role) return &node;
        if (const SemanticNode* found = find_role(node.children, role)) return found;
    }
    return nullptr;
}
const SemanticNode* find_role(std::vector<SemanticNode>&& nodes, SemanticRole role) = delete;

const SemanticNode* find_id(const std::vector<SemanticNode>& nodes, std::string_view id) {
    for (const gui_forms::SemanticNode& node : nodes) {
        if (node.stable_id == id) return &node;
        if (const SemanticNode* found = find_id(node.children, id)) return found;
    }
    return nullptr;
}
const SemanticNode* find_id(std::vector<SemanticNode>&& nodes, std::string_view id) = delete;

std::size_t count_role(const std::vector<SemanticNode>& nodes,
                       SemanticRole role) {
    std::size_t count = 0U;
    for (const gui_forms::SemanticNode& node : nodes) {
        count += node.role == role ? 1U : 0U;
        count += count_role(node.children, role);
    }
    return count;
}

// Runs every wake due within the next second (tooltip delays and caret
// blinks alike).
void run_due(Window& window) {
    static_cast<void>(window.poll_frame_schedule(FrameClock::now() + std::chrono::seconds(1)));
}

// Paints nothing: the window records each control's display operations.
class NullPainter final : public Painter {
public:
    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    void clip_rounded_rect(Rect, double) override {}
    void fill_rect(Rect, Color) override {}
    void fill_rounded_rect(Rect, double, Color) override {}
    void stroke_rect(Rect, Color, double) override {}
    void stroke_rounded_rect(Rect, double, Color, double) override {}
    void fill_linear_gradient(Rect, Point, Point, std::span<const GradientStop>) override {}
    void fill_radial_gradient(Rect, Point, Size, std::span<const GradientStop>) override {}
    void draw_box_shadow(Rect, double, Point, double, double, Color) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    void draw_image(ImageId, Rect, double) override {}
};

// Whether the control `stable_id` drew `text` when the window last painted
// everything.
bool painted_text(Window& window, std::string_view stable_id, std::string_view text) {
    window.perform_layout();
    NullPainter painter;
    const Size client = window.client_size();
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, client.width, client.height}));
    VisualInspectionOptions options{};
    options.include_text = true;
    const VisualInspectionSnapshot snapshot = window.visual_inspection_snapshot(options);
    for (const VisualControlInspection& control : snapshot.controls) {
        if (control.stable_id != stable_id) continue;
        for (const VisualPaintOperationSnapshot& operation : control.display_operations) {
            if (operation.operation == VisualPaintOperation::draw_text && operation.text == text) return true;
        }
    }
    return false;
}

struct Fixture final {
    Fixture() : window(root, {420.0, 240.0}) {
        (*root).set_requested_bounds({0.0, 0.0, 420.0, 240.0});
        (*button).set_requested_bounds({40.0, 45.0, 130.0, 34.0});
        (*other).set_requested_bounds({220.0, 45.0, 130.0, 34.0});
        (*root).add_child(button);
        (*root).add_child(other);
        window.perform_layout();
        static_cast<void>(window.take_damage());
    }

    Control::Ptr root = make_control<Control>(StableId("tooltip.root"));
    std::shared_ptr<Button> button =
        make_control<Button>(StableId("tooltip.target"), "Hover target");
    std::shared_ptr<Button> other =
        make_control<Button>(StableId("tooltip.other"), "Other target");
    Window window;
};

void hover(Window& window, Point point) {
    static_cast<void>(window.dispatch_pointer(
        {PointerAction::move, PointerButton::none, point}));
}

void press_key(Window& window, std::uint32_t key) {
    KeyEvent event{};
    event.action = KeyAction::down;
    event.physical_key = key;
    static_cast<void>(window.dispatch_key(event));
}

void fire_next(Window& window) {
    const stxlib::Optional<FrameTime> wake = window.next_wake();
    require(wake.present(), "test expected a scheduled UI deadline");
    static_cast<void>(window.poll_frame_schedule(*wake.value()));
}

std::size_t tool_tip_nodes(Window& window) {
    window.perform_layout();
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    const std::size_t count = count_role(snapshot.roots, SemanticRole::tool_tip);
    return count;
}

class CountTooltipVisibility final {
public:
    CountTooltipVisibility(int& shown, int& hidden)
        : shown_(shown), hidden_(hidden) {}

    void operator()(const ToolTipEvent& event) const {
        event.shown ? ++shown_ : ++hidden_;
    }

private:
    int& shown_;
    int& hidden_;
};

class RecordTooltip final {
public:
    explicit RecordTooltip(ToolTipEvent& last) : last_(last) {}

    void operator()(const ToolTipEvent& event) const { last_ = event; }

private:
    ToolTipEvent& last_;
};

void test_hover_delay_cancel_and_accessible_overlay() {
    Fixture fixture;
    ToolTip tips(fixture.window);
    tips.initial_delay = 30ms;
    tips.auto_pop_delay = 200ms;
    tips.set_tool_tip(fixture.button, "Opens the calibrated input selector");
    require((*fixture.button).tool_tip_text.read() == "Opens the calibrated input selector",
            "ToolTip writes the target's own tooltip text");
    int shown = 0;
    int hidden = 0;
    SubscriptionToken changes = tips.visibility_changed().subscribe(
        CountTooltipVisibility(shown, hidden));

    hover(fixture.window, {60.0, 60.0});
    require(!tips.visible() && fixture.window.next_wake().present(),
            "hover must arm the initial delay without opening synchronously");
    hover(fixture.window, {390.0, 210.0});
    require(!tips.visible() && fixture.window.next_wake().absent(),
            "leaving before the delay must cancel the pending overlay and wake");

    hover(fixture.window, {60.0, 60.0});
    fire_next(fixture.window);
    fixture.window.perform_layout();
    const SemanticSnapshot snapshot = fixture.window.semantic_snapshot();
    const SemanticNode* tooltip = find_role(snapshot.roots, SemanticRole::tool_tip);
    require(tips.visible() && fixture.window.tool_tip_visible() && shown == 1 && hidden == 0 && tooltip &&
                (*tooltip).name == "Opens the calibrated input selector" &&
                fixture.window.hit_test({65.0, 60.0}) == fixture.button,
            "a due hover must open a named semantic, input-transparent overlay");
    const SemanticNode* target_node = find_id(snapshot.roots, "tooltip.target");
    require(target_node && (*target_node).tool_tip == "Opens the calibrated input selector",
            "the control's semantic node carries its tooltip");

    hover(fixture.window, {390.0, 210.0});
    const SemanticSnapshot after_leave = fixture.window.semantic_snapshot();
    require(!tips.visible() && shown == 1 && hidden == 1 &&
                !find_role(after_leave.roots,
                           SemanticRole::tool_tip),
            "leave must remove both the retained overlay and its semantic node");
}

// The pointer must rest for the whole delay: a motion over the target before
// the deadline moves the deadline, and nothing shows until it comes.
void test_motion_restarts_the_rest() {
    Fixture fixture;
    ToolTipSettings settings = fixture.window.tool_tip_settings();
    settings.initial_delay = 40ms;
    fixture.window.set_tool_tip_settings(settings);
    (*fixture.button).tool_tip_text = "Resting help";
    hover(fixture.window, {60.0, 60.0});
    const stxlib::Optional<FrameTime> first = fixture.window.next_wake();
    require(first.present(), "hover arms a wake");
    hover(fixture.window, {62.0, 61.0});
    // Woken at the first deadline, the presenter sees the later motion.
    static_cast<void>(fixture.window.poll_frame_schedule(*first.value()));
    if (fixture.window.tool_tip_visible()) {
        // The second motion came within the clock's resolution of the first:
        // the deadline did not move. Nothing else to check.
        return;
    }
    const stxlib::Optional<FrameTime> second = fixture.window.next_wake();
    require(second.present() && *second.value() > *first.value(), "a later motion moves the deadline");
    static_cast<void>(fixture.window.poll_frame_schedule(*second.value()));
    require(fixture.window.tool_tip_visible() && fixture.window.tool_tip_text() == "Resting help",
            "the tooltip shows once the pointer has rested");
}

// A window's tooltip timing reads its input clock (InputTimeSource), the
// clock it is polled with, never the steady clock: the hover delay, the
// auto-pop and the reshow window, at a clock far behind the steady clock
// and far ahead of it. A steady-clock read anywhere in them shows a tooltip
// at once or never, at one of the two.
class SetInputTime final : public InputTimeSource {
public:
    [[nodiscard]] FrameTime now() const noexcept override { return time; }
    FrameTime time{};
};

void test_tooltip_timing_reads_the_input_clock() {
    const FrameTime epochs[] = {FrameTime{std::chrono::seconds(1)}, FrameClock::now() + std::chrono::hours(24 * 365)};
    for (const FrameTime epoch : epochs) {
        Fixture fixture;
        SetInputTime clock{};
        clock.time = epoch;
        fixture.window.set_input_time_source(&clock);
        ToolTipSettings settings = fixture.window.tool_tip_settings();
        settings.initial_delay = 300ms;
        settings.reshow_delay = 50ms;
        settings.auto_pop_delay = 200ms;
        fixture.window.set_tool_tip_settings(settings);
        (*fixture.button).tool_tip_text = "First help";
        (*fixture.other).tool_tip_text = "Second help";

        hover(fixture.window, {60.0, 60.0});
        const stxlib::Optional<FrameTime> due = fixture.window.next_wake();
        require(due.present() && *due.value() == epoch + 300ms, "the hover delay runs from the input clock's now");
        static_cast<void>(fixture.window.poll_frame_schedule(epoch + 299ms));
        require(!fixture.window.tool_tip_visible(), "nothing shows before the delay on the input clock");
        clock.time = epoch + 300ms;
        static_cast<void>(fixture.window.poll_frame_schedule(clock.time));
        require(fixture.window.tool_tip_visible() && fixture.window.tool_tip_text() == "First help",
                "the tooltip shows when the input clock reaches the delay");
        static_cast<void>(fixture.window.poll_frame_schedule(epoch + 499ms));
        require(fixture.window.tool_tip_visible(), "the auto-pop runs from the input clock's now");
        clock.time = epoch + 500ms;
        static_cast<void>(fixture.window.poll_frame_schedule(clock.time));
        require(!fixture.window.tool_tip_visible(), "the tooltip pops when the input clock reaches the auto-pop");

        clock.time = epoch + 510ms;
        hover(fixture.window, {260.0, 60.0});
        const stxlib::Optional<FrameTime> reshow = fixture.window.next_wake();
        require(reshow.present() && *reshow.value() == epoch + 560ms,
                "within the initial delay of a close, the reshow delay applies on the input clock");
        fixture.window.set_input_time_source(nullptr);
    }
}

void test_keyboard_focus_shows_below_and_follows_the_target() {
    Fixture fixture;
    ToolTip tips(fixture.window);
    tips.initial_delay = 1ms;
    tips.auto_pop_delay = 40ms;
    tips.set_tool_tip(fixture.button, "Keyboard help");
    // Focus by the program, with no keyboard cue, shows no bubble.
    require(fixture.window.request_focus(fixture.button), "fixture button must accept focus");
    require(fixture.window.next_wake().absent() && !tips.visible(),
            "focus without the keyboard cue shows nothing");
    require(fixture.window.request_focus(fixture.other), "fixture other button must accept focus");
    ToolTipEvent last{};
    SubscriptionToken record = fixture.window.tool_tip_visibility_changed().subscribe(RecordTooltip(last));
    press_key(fixture.window, PhysicalKey::tab);
    require(fixture.window.focused_control() == fixture.button, "Tab moves focus to the button");
    fire_next(fixture.window);
    fixture.window.perform_layout();
    const SemanticSnapshot before_snapshot = fixture.window.semantic_snapshot();
    const SemanticNode* before =
        find_role(before_snapshot.roots, SemanticRole::tool_tip);
    require(before && tips.visible() && last.shown && last.keyboard_initiated &&
                last.target_stable_id == "tooltip.target" && (*before).bounds.y >= 45.0 + 34.0,
            "keyboard focus shows the tooltip below its control");
    const Rect old_bounds = (*before).bounds;

    (*fixture.button).set_requested_bounds({250.0, 145.0, 130.0, 34.0});
    fixture.window.perform_layout();
    const SemanticSnapshot after_snapshot = fixture.window.semantic_snapshot();
    const SemanticNode* after =
        find_role(after_snapshot.roots, SemanticRole::tool_tip);
    require(after && (*after).bounds != old_bounds && (*after).bounds.x >= 250.0,
            "a visible tooltip must remain anchored when its target moves");

    // WCAG 1.4.13, persistent: the auto-pop does not close the keyboard's
    // tooltip; Escape does.
    const stxlib::Optional<FrameTime> wake = fixture.window.next_wake();
    if (wake.present()) static_cast<void>(fixture.window.poll_frame_schedule(*wake.value()));
    require(tips.visible(), "a keyboard tooltip outlasts the auto-pop delay");
    press_key(fixture.window, PhysicalKey::escape);
    require(!tips.visible(), "Escape dismisses a keyboard tooltip");
}

// WCAG 1.4.13, hoverable: the pointer may leave its thing for the bubble,
// crossing the gap between them, and the bubble stays; leaving both
// closes it. Checked on both presentations the presenter uses (the window's
// overlay, here headless) through the bubble's published bounds.
void test_pointer_can_move_onto_the_bubble() {
    Fixture fixture;
    ToolTipSettings settings = fixture.window.tool_tip_settings();
    settings.initial_delay = 1ms;
    fixture.window.set_tool_tip_settings(settings);
    (*fixture.button).tool_tip_text = "Hoverable help";
    hover(fixture.window, {60.0, 60.0});
    fire_next(fixture.window);
    fixture.window.perform_layout();
    const SemanticSnapshot snapshot = fixture.window.semantic_snapshot();
    const SemanticNode* bubble = find_role(snapshot.roots, SemanticRole::tool_tip);
    require(bubble != nullptr && fixture.window.tool_tip_visible(), "the resting pointer shows the bubble");
    const Rect bounds = (*bubble).bounds;
    const Point onto{bounds.x + bounds.width / 2.0, bounds.y + bounds.height / 2.0};
    // Across the gap: halfway between the pointer and the bubble.
    hover(fixture.window, {(60.0 + onto.x) / 2.0, (60.0 + onto.y) / 2.0});
    require(fixture.window.tool_tip_visible(), "crossing to the bubble keeps it");
    hover(fixture.window, onto);
    require(fixture.window.tool_tip_visible(), "the pointer on the bubble keeps it");
    hover(fixture.window, {410.0, 230.0});
    require(!fixture.window.tool_tip_visible(), "leaving the thing and the bubble closes it");
}

void test_repeated_focus_show_hide_reuses_no_stale_overlay_identity() {
    Fixture fixture;
    ToolTip tips(fixture.window);
    tips.initial_delay = 1ms;
    tips.reshow_delay = 1ms;
    tips.auto_pop_delay = 5s;
    tips.set_tool_tip(fixture.button, "Repeated keyboard help");
    // A key shows the keyboard cue, so the program's focus moves below count
    // as keyboard focus.
    press_key(fixture.window, PhysicalKey::escape);
    for (std::size_t cycle = 0U; cycle < 32U; ++cycle) {
        require(fixture.window.request_focus(fixture.button),
                "repeated tooltip target must accept focus");
        fire_next(fixture.window);
        const std::size_t shown = tool_tip_nodes(fixture.window);
        if (!tips.visible() || shown != 1U) {
            throw std::runtime_error(
                "tooltip focus cycle " + std::to_string(cycle) +
                " opened visible=" + (tips.visible() ? "true" : "false") +
                " count=" + std::to_string(shown));
        }
        require(fixture.window.request_focus(fixture.other),
                "focus must leave the repeated tooltip target");
        require(!tips.visible() && tool_tip_nodes(fixture.window) == 0U,
                "focus departure must detach the tooltip subtree and identity");
    }
}

// One presenter: two ToolTips write the same thing's text, the last one
// holds, and one bubble shows.
void test_one_presenter_for_every_provider_and_owner_disposal() {
    Fixture fixture;
    ToolTip first(fixture.window);
    ToolTip second(fixture.window);
    first.set_tool_tip(fixture.button, "First provider");
    second.set_tool_tip(fixture.button, "Second provider");
    require((*fixture.button).tool_tip_text.read() == "Second provider", "the last text set holds");
    first.show(fixture.button, 0ms);
    second.show(fixture.button, 0ms);
    require(first.visible() && second.visible() && tool_tip_nodes(fixture.window) == 1U,
            "the window shows one tooltip whoever asked");
    const SemanticSnapshot snapshot = fixture.window.semantic_snapshot();
    const SemanticNode* tip = find_role(snapshot.roots, SemanticRole::tool_tip);
    require(tip && (*tip).name == "Second provider", "the bubble shows the thing's text");

    (*fixture.button).dispose();
    require(!first.visible() && !second.visible() && !first.active_control() &&
                !fixture.window.tool_tip_visible(),
            "disposing a target must synchronously revoke the overlay");
    require(tool_tip_nodes(fixture.window) == 0U,
            "owner disposal must leave no stale tooltip semantic nodes");
}

void test_mapping_removal_and_provider_disposal_are_quiescent() {
    Fixture fixture;
    std::unique_ptr<gui_forms::ToolTip> tips = std::make_unique<ToolTip>(fixture.window);
    (*tips).initial_delay = 20ms;
    (*tips).set_tool_tip(fixture.button, "Disposable mapping");
    hover(fixture.window, {60.0, 60.0});
    require((*tips).remove_tool_tip(*fixture.button) && (*fixture.button).tool_tip_text.read().empty(),
            "removing a mapping clears the target's text");
    hover(fixture.window, {61.0, 60.0});
    require(fixture.window.next_wake().absent(), "a target without text arms nothing");
    require(!(*tips).remove_tool_tip(*fixture.other), "a target the ToolTip never set is refused");
    (*tips).set_tool_tip(fixture.button, "Disposable provider");
    (*tips).show(fixture.button, 0ms);
    require((*tips).visible(), "explicit persistent tooltip must open");
    fixture.window.perform_layout();
    const SemanticSnapshot explicit_snapshot = fixture.window.semantic_snapshot();
    const SemanticNode* explicit_tip =
        find_role(explicit_snapshot.roots, SemanticRole::tool_tip);
    require(explicit_tip && (*explicit_tip).bounds.x >= (*fixture.button).absolute_bounds().x,
            "programmatic ToolTip show must anchor to its target, not the client origin");
    (*tips).dispose();
    require(fixture.window.next_wake().absent() && tool_tip_nodes(fixture.window) == 0U &&
                (*fixture.button).tool_tip_text.read().empty(),
            "provider disposal clears its text and removes overlay and scheduled work");
}

void test_show_always_supports_a_disabled_visible_owner() {
    Fixture fixture;
    ToolTip tips(fixture.window);
    tips.set_tool_tip(fixture.button, "Why this command is unavailable");
    (*fixture.button).enabled = false;
    tips.show(fixture.button, 0ms);
    require(!tips.visible(), "a disabled control shows no tooltip by default");
    tips.show_always = true;
    require(fixture.window.tool_tip_settings().show_when_disabled, "ShowAlways is the window's setting");
    tips.show(fixture.button, 0ms);
    fixture.window.perform_layout();
    const SemanticSnapshot snapshot = fixture.window.semantic_snapshot();
    const SemanticNode* tip = find_role(snapshot.roots, SemanticRole::tool_tip);
    require(tips.visible() && tip && (*tip).name == "Why this command is unavailable",
            "ShowAlways must allow passive help owned by a disabled visible control");
}

void test_maximum_width_is_bounded_and_shapes_overlay() {
    Fixture fixture;
    ToolTip tips(fixture.window);
    tips.maximum_width = 120.0;
    require(tips.maximum_width.read() == 120.0 && fixture.window.tool_tip_settings().maximum_width == 120.0,
            "ToolTip must retain an explicit bounded maximum width on its window");
    bool rejected = false;
    try {
        tips.maximum_width = 40.0;
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    require(rejected && tips.maximum_width.read() == 120.0, "ToolTip must reject unusably narrow maximum widths");
    bool negative = false;
    try {
        tips.initial_delay = -1ms;
    } catch (const std::invalid_argument&) {
        negative = true;
    }
    require(negative, "a negative delay is refused");
    tips.set_tool_tip(
        fixture.button,
        "A deliberately long tooltip sentence that must wrap into multiple lines");
    tips.show(fixture.button, 0ms);
    fixture.window.perform_layout();
    const SemanticSnapshot snapshot = fixture.window.semantic_snapshot();
    const SemanticNode* tip = find_role(snapshot.roots, SemanticRole::tool_tip);
    require(tip && (*tip).bounds.width <= 140.0 && (*tip).bounds.height > 30.0,
            "ToolTip bubble must honor maximum text width plus chrome, wrapping onto more lines");
}

// The tooltip width rule (owner, 2026-11-22; tool_tip_width.hpp): the
// range, the candidates and the golden-box error.
void test_the_width_rule_picks_candidates_round_the_golden_box() {
    const detail::ToolTipWrapRange range = detail::tool_tip_wrap_range(12.0, 2048.0, 1000.0);
    require(range.minimum == 192.0 && range.one_line == 288.0 && range.maximum == 1000.0,
            "at 12 units the text wraps no narrower than 16 ems, stays one line to 24 ems, and stops at the room");
    const detail::ToolTipWrapRange capped = detail::tool_tip_wrap_range(12.0, 120.0, 1000.0);
    require(capped.minimum == 120.0 && capped.one_line == 120.0 && capped.maximum == 120.0,
            "a program cap below the minimum wins");
    const detail::ToolTipWrapRange roomless = detail::tool_tip_wrap_range(12.0, 2048.0, 0.0);
    require(roomless.maximum == 2048.0, "an unknown room leaves the cap");

    detail::ToolTipWrapInput short_text{};
    short_text.total_width = 250.0;
    short_text.widest_width = 250.0;
    short_text.line_height = 15.0;
    short_text.chrome = {18.0, 10.0};
    short_text.range = range;
    const detail::ToolTipWrapCandidates one = detail::tool_tip_wrap_candidates(short_text);
    require(one.count == 1U && one.widths[0] == range.one_line, "text that fits the one-line width stays one line");

    detail::ToolTipWrapInput long_text = short_text;
    long_text.total_width = 2400.0;
    long_text.widest_width = 2400.0;
    const detail::ToolTipWrapCandidates several = detail::tool_tip_wrap_candidates(long_text);
    require(several.count >= 4U && several.count <= detail::maximum_tool_tip_wrap_candidates,
            "long text tries several widths");
    double best = 1.0e9;
    for (std::size_t index = 0U; index < several.count; ++index) {
        const double width = several.widths[index];
        require(width >= range.minimum && width <= range.maximum, "every candidate lies in the range");
        const double lines = std::ceil(long_text.total_width / width);
        const Size face{width + long_text.chrome.width, lines * long_text.line_height + long_text.chrome.height};
        best = std::min(best, detail::tool_tip_aspect_error(face));
    }
    require(best < std::log(1.15), "one candidate's face lies within 15 percent of the golden box");

    const double golden = detail::tool_tip_aspect_error(Size{detail::tool_tip_golden_ratio * 100.0, 100.0});
    const double wide = detail::tool_tip_aspect_error(Size{detail::tool_tip_golden_ratio * 200.0, 100.0});
    const double tall = detail::tool_tip_aspect_error(Size{detail::tool_tip_golden_ratio * 50.0, 100.0});
    require(golden < 1.0e-12 && std::abs(wide - tall) < 1.0e-12 && wide > 0.6,
            "the error is 0 for the golden box and the same for too wide and too tall by one factor");
    require(std::isinf(detail::tool_tip_aspect_error(Size{0.0, 10.0})), "an empty face is infinitely far");
}

// Text of exactly `length` characters: plain English words, repeated.
std::string help_text(std::size_t length) {
    const std::string_view words =
        "Shows the help for this command, which changes the open picture and keeps the colour you chose last. ";
    std::string text;
    while (text.size() < length) text.append(words);
    text.resize(length);
    if (text.back() == ' ') text.back() = 'x';
    return text;
}

// A window wide enough that no tooltip below reaches its edges.
struct WideFixture final {
    WideFixture() : window(root, {1000.0, 700.0}) {
        (*root).set_requested_bounds({0.0, 0.0, 1000.0, 700.0});
        (*button).set_requested_bounds({40.0, 45.0, 130.0, 34.0});
        (*root).add_child(button);
        window.perform_layout();
    }

    Control::Ptr root = make_control<Control>(StableId("tooltip.wide.root"));
    std::shared_ptr<Button> button = make_control<Button>(StableId("tooltip.wide.target"), "Hover target");
    Window window;
};

// The face of the tooltip `tips` shows on the fixture's button for `text`.
Size shown_face(WideFixture& fixture, ToolTip& tips, const std::string& text) {
    tips.set_tool_tip(fixture.button, text);
    tips.show(fixture.button, 0ms);
    fixture.window.perform_layout();
    const SemanticSnapshot snapshot = fixture.window.semantic_snapshot();
    const SemanticNode* tip = find_role(snapshot.roots, SemanticRole::tool_tip);
    require(tip != nullptr && (*tip).name == text, "the tooltip shows its text");
    const Size face{(*tip).bounds.width, (*tip).bounds.height};
    tips.hide();
    return face;
}

// Owner, 2026-11-22 (decision 7): a tooltip's width follows its text. One
// and 40 characters stay on one line, as wide as they need; 120 characters
// wrap at no less than the readable minimum (wider than golden, since the
// minimum governs); 400 characters wrap to a box near the golden ratio.
void test_tooltip_width_follows_its_text() {
    WideFixture fixture;
    ToolTip tips(fixture.window);
    const std::string one = help_text(1U);
    const std::string forty = help_text(40U);
    const std::string hundred_twenty = help_text(120U);
    const std::string four_hundred = help_text(400U);
    require(one.size() == 1U && forty.size() == 40U && hundred_twenty.size() == 120U && four_hundred.size() == 400U,
            "the texts have their lengths");
    const Size one_face = shown_face(fixture, tips, one);
    const Size forty_face = shown_face(fixture, tips, forty);
    const Size wrapped_face = shown_face(fixture, tips, hundred_twenty);
    const Size long_face = shown_face(fixture, tips, four_hundred);
    require(one_face.width > 0.0 && one_face.width < 60.0, "one character makes a small box");
    require(forty_face.height == one_face.height && forty_face.width > one_face.width * 3.0,
            "40 characters stay on one line, as wide as they need");
    const double line = one_face.height - 10.0;
    require(wrapped_face.height >= one_face.height + line * 0.9, "120 characters wrap");
    require(wrapped_face.width >= 16.0 * 12.0 * 0.8 && wrapped_face.width <= 24.0 * 12.0 + 18.0 + 1.0,
            "120 characters wrap between the readable minimum and the one-line width");
    require(wrapped_face.width / wrapped_face.height >= detail::tool_tip_golden_ratio,
            "the minimum keeps 120 characters wider than golden");
    const double aspect = long_face.width / long_face.height;
    require(aspect > detail::tool_tip_golden_ratio / 1.25 && aspect < detail::tool_tip_golden_ratio * 1.25,
            "400 characters wrap to a box near the golden ratio");
    require(long_face.width > wrapped_face.width * 0.8, "long text is no narrower than the readable minimum allows");
}

void test_window_and_program_switches() {
    // The fixture's window joins the application, made first and destroyed
    // after it.
    const ApplicationCreateResult created = Application::create(ApplicationConfig{});
    require(static_cast<bool>(created), "the application is made");
    Application& application = *created.application;
    Fixture fixture;
    require(fixture.window.application() == &application, "the window joins the current application");
    ToolTipSettings settings = fixture.window.tool_tip_settings();
    settings.initial_delay = 1ms;
    fixture.window.set_tool_tip_settings(settings);
    (*fixture.button).tool_tip_text = "Switched help";
    require(fixture.window.tool_tips_shown_setting().absent() && fixture.window.tool_tips_shown(),
            "a window follows the program, which shows tooltips by default");
    hover(fixture.window, {60.0, 60.0});
    fire_next(fixture.window);
    require(fixture.window.tool_tip_visible(), "the tooltip shows");
    fixture.window.set_tool_tips_shown(stxlib::Optional<bool>::of(false));
    require(!fixture.window.tool_tip_visible(), "turning the window's tooltips off closes the one that shows");
    hover(fixture.window, {390.0, 210.0});
    hover(fixture.window, {60.0, 60.0});
    require(fixture.window.next_wake().absent(), "a window with tooltips off waits for nothing");
    fixture.window.set_tool_tips_shown(stxlib::Optional<bool>::none());
    application.set_tool_tips_shown(false);
    require(!fixture.window.tool_tips_shown(), "an unset window follows the program's switch");
    hover(fixture.window, {390.0, 210.0});
    hover(fixture.window, {60.0, 60.0});
    require(fixture.window.next_wake().absent(), "the program's switch stops the wait");
    fixture.window.set_tool_tips_shown(stxlib::Optional<bool>::of(true));
    require(fixture.window.tool_tips_shown(), "the window's own switch wins over the program's");
    hover(fixture.window, {390.0, 210.0});
    hover(fixture.window, {60.0, 60.0});
    fire_next(fixture.window);
    require(fixture.window.tool_tip_visible(), "a window switched on shows its tooltips");
    application.set_tool_tips_shown(true);
    fixture.window.show_tool_tip(fixture.button, stxlib::Optional<std::chrono::milliseconds>::of(0ms));
    fixture.window.set_tool_tips_shown(stxlib::Optional<bool>::of(false));
    require(fixture.window.tool_tip_visible(), "a tooltip the program showed stays whatever the switches");
    fixture.window.hide_tool_tip();
    require(!fixture.window.tool_tip_visible(), "hide closes it");
}

// Owner rules, 2026-11-09: blank tooltip text never shows, whoever asks;
// and while a menu or another contained surface is open (an active focus
// scope), the controls beneath it, its invoker among them, show no tooltip
// from the pointer.
void test_blank_text_and_open_scopes() {
    require(!tool_tip_text_shows("") && !tool_tip_text_shows(" \t\r\n") &&
                !tool_tip_text_shows("\xC2\xA0\xE3\x80\x80") && tool_tip_text_shows(" Help "),
            "only text with something but white space shows");
    Fixture fixture;
    ToolTipSettings settings = fixture.window.tool_tip_settings();
    settings.initial_delay = 1ms;
    fixture.window.set_tool_tip_settings(settings);
    (*fixture.button).tool_tip_text = " \t\xC2\xA0";
    fixture.window.show_tool_tip(fixture.button, stxlib::Optional<std::chrono::milliseconds>::of(0ms));
    require(!fixture.window.tool_tip_visible(), "blank text does not show even when the program asks");
    hover(fixture.window, {60.0, 60.0});
    run_due(fixture.window);
    require(!fixture.window.tool_tip_visible(), "nor when the pointer rests on it");
    (*fixture.button).tool_tip_text = "Main menu";
    hover(fixture.window, {390.0, 210.0});
    hover(fixture.window, {60.0, 60.0});
    const FocusScopeId scope = fixture.window.begin_focus_scope(fixture.other, fixture.other);
    run_due(fixture.window);
    require(!fixture.window.tool_tip_visible(), "a wait beneath a scope that opens does not show");
    hover(fixture.window, {390.0, 210.0});
    hover(fixture.window, {60.0, 60.0});
    run_due(fixture.window);
    require(!fixture.window.tool_tip_visible(), "the invoker beneath an open menu shows no tooltip");
    require(fixture.window.end_focus_scope(scope), "the menu closes");
    hover(fixture.window, {390.0, 210.0});
    hover(fixture.window, {60.0, 60.0});
    run_due(fixture.window);
    require(fixture.window.tool_tip_visible(), "once it has closed, the tooltip shows again");
    fixture.window.hide_tool_tip();
    hover(fixture.window, {390.0, 210.0});
    hover(fixture.window, {60.0, 60.0});
    run_due(fixture.window);
    require(fixture.window.tool_tip_visible(), "a tooltip that shows");
    const FocusScopeId later = fixture.window.begin_focus_scope(fixture.other, fixture.other);
    require(!fixture.window.tool_tip_visible(), "closes when a menu opens over its control");
    require(fixture.window.end_focus_scope(later), "the later menu closes");
}

void test_press_hides_and_text_changes_follow() {
    Fixture fixture;
    ToolTipSettings settings = fixture.window.tool_tip_settings();
    settings.initial_delay = 1ms;
    settings.auto_pop_delay = 0ms;
    fixture.window.set_tool_tip_settings(settings);
    (*fixture.button).tool_tip_text = "Before";
    hover(fixture.window, {60.0, 60.0});
    fire_next(fixture.window);
    require(fixture.window.tool_tip_text() == "Before" && fixture.window.next_wake().absent(),
            "a zero auto-pop keeps the tooltip without a wake");
    (*fixture.button).tool_tip_text = "After";
    require(fixture.window.tool_tip_visible() && fixture.window.tool_tip_text() == "After",
            "a tooltip that shows shows its thing's new text");
    fixture.window.perform_layout();
    const SemanticSnapshot snapshot = fixture.window.semantic_snapshot();
    const SemanticNode* tip = find_role(snapshot.roots, SemanticRole::tool_tip);
    require(tip && (*tip).name == "After", "the bubble is rebuilt with the new text");
    static_cast<void>(fixture.window.dispatch_pointer({PointerAction::down, PointerButton::primary, {60.0, 60.0}}));
    static_cast<void>(fixture.window.dispatch_pointer({PointerAction::up, PointerButton::primary, {60.0, 60.0}}));
    require(!fixture.window.tool_tip_visible(), "a press closes the tooltip");
    hover(fixture.window, {61.0, 61.0});
    require(fixture.window.next_wake().absent(), "after a press nothing waits until the pointer leaves the thing");
    hover(fixture.window, {390.0, 210.0});
    hover(fixture.window, {60.0, 60.0});
    require(fixture.window.next_wake().present(), "back over the thing, its tooltip waits again");
    (*fixture.button).tool_tip_text = std::string{};
    require(fixture.window.next_wake().absent() && !fixture.window.tool_tip_visible(),
            "emptying the text of a waiting thing cancels the wait");
    bool refused = false;
    try {
        (*fixture.button).tool_tip_text = std::string("\xff", 1U);
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused && (*fixture.button).tool_tip_text.read().empty(), "invalid UTF-8 is refused, changing nothing");
    require((*fixture.button).has_bindable_property("tool_tip_text"), "the text is a bindable property");
    bool explicit_refused = false;
    try {
        fixture.window.show_tool_tip(fixture.button);
    } catch (const std::invalid_argument&) {
        explicit_refused = true;
    }
    require(explicit_refused, "showing a control without text is refused");
}

// Escape dismisses a bubble without moving the pointer or focus (WCAG
// 1.4.13): the keyboard's does not show again for the same thing on the
// next key, the pointer's not until the pointer leaves its thing. The
// contention fuzzer's seed 3 found a focus bubble outliving four Escapes.
void test_escape_dismisses() {
    Fixture fixture;
    ToolTipSettings settings = fixture.window.tool_tip_settings();
    settings.initial_delay = 1ms;
    settings.auto_pop_delay = 0ms;
    fixture.window.set_tool_tip_settings(settings);
    (*fixture.button).tool_tip_text = "Keyboard help";
    require(fixture.window.request_focus(fixture.other), "fixture other button must accept focus");
    press_key(fixture.window, PhysicalKey::tab);
    require(fixture.window.focused_control() == fixture.button, "Tab moves focus to the button");
    fire_next(fixture.window);
    require(fixture.window.tool_tip_visible(), "keyboard focus shows the bubble");
    press_key(fixture.window, PhysicalKey::escape);
    require(!fixture.window.tool_tip_visible() && fixture.window.focused_control() == fixture.button,
            "Escape closes the keyboard's bubble and leaves focus where it was");
    press_key(fixture.window, PhysicalKey::left_shift);
    require(fixture.window.next_wake().absent() && !fixture.window.tool_tip_visible(),
            "another key on the same thing does not show it again");
    static_cast<void>(fixture.window.request_focus(fixture.other));
    hover(fixture.window, {60.0, 60.0});
    fire_next(fixture.window);
    require(fixture.window.tool_tip_visible(), "the pointer resting on the button shows the bubble");
    press_key(fixture.window, PhysicalKey::escape);
    require(!fixture.window.tool_tip_visible(), "Escape closes the pointer's bubble");
    hover(fixture.window, {61.0, 61.0});
    require(fixture.window.next_wake().absent(), "after Escape nothing waits until the pointer leaves the thing");
    hover(fixture.window, {390.0, 210.0});
    hover(fixture.window, {60.0, 60.0});
    require(fixture.window.next_wake().present(), "back over the thing, its bubble waits again");
}

// A strip's items carry their own tooltips; the presenter finds the one
// under the pointer and the one the keyboard is on.
void test_strip_item_tooltips() {
    Control::Ptr root = make_control<Control>(StableId("strip-tips.root"));
    (*root).set_requested_bounds({0.0, 0.0, 420.0, 200.0});
    std::shared_ptr<ToolStrip> strip = make_control<ToolStrip>(StableId("strip-tips.strip"));
    (*strip).set_requested_bounds({0.0, 0.0, 420.0, 30.0});
    std::vector<ToolStripItemSpec> items{};
    items.push_back({.stable_id = "open", .text = "Open", .tool_tip_text = "Open a file"});
    items.push_back({.stable_id = "save", .text = "Save", .tool_tip_text = "Save (Ctrl+S)"});
    items.push_back({.stable_id = "plain", .text = "Plain"});
    (*strip).set_items(items);
    (*root).add_child(strip);
    Window window(root, {420.0, 200.0});
    ToolTipSettings settings = window.tool_tip_settings();
    settings.initial_delay = 1ms;
    settings.reshow_delay = 1ms;
    window.set_tool_tip_settings(settings);
    window.perform_layout();
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    const SemanticNode* save = find_id(snapshot.roots, "save");
    const SemanticNode* plain = find_id(snapshot.roots, "plain");
    require(save && (*save).tool_tip == "Save (Ctrl+S)" && plain && (*plain).tool_tip.empty(),
            "item tooltips reach the items' semantic nodes");
    const Rect save_bounds = (*save).bounds;
    const Rect plain_bounds = (*plain).bounds;

    hover(window, {save_bounds.x + 4.0, save_bounds.y + 4.0});
    fire_next(window);
    require(window.tool_tip_visible() && window.tool_tip_item_id() == "save" &&
                window.tool_tip_text() == "Save (Ctrl+S)" && window.tool_tip_target() == strip,
            "resting over an item shows the item's tooltip");
    hover(window, {plain_bounds.x + 4.0, plain_bounds.y + 4.0});
    require(!window.tool_tip_visible(), "leaving the item closes its tooltip");
    if (window.next_wake().present()) fire_next(window);
    require(window.tool_tip_visible() && window.tool_tip_text() == "Plain" && window.tool_tip_item_id() == "plain",
            "an item without a tooltip shows its text (Windows Forms' AutoToolTip)");
    // An item's tooltip overrides the strip's own, and so does an item's
    // text where it has no tooltip.
    hover(window, {390.0, 150.0});
    (*strip).tool_tip_text = "Commands";
    hover(window, {save_bounds.x + 4.0, save_bounds.y + 4.0});
    fire_next(window);
    require(window.tool_tip_text() == "Save (Ctrl+S)", "an item's tooltip overrides the strip's");
    hover(window, {plain_bounds.x + 4.0, plain_bounds.y + 4.0});
    if (window.next_wake().present()) fire_next(window);
    require(window.tool_tip_visible() && window.tool_tip_text() == "Plain" && window.tool_tip_item_id() == "plain",
            "an item's text overrides the strip's own");
    (*strip).tool_tip_text = "";
    hover(window, {390.0, 150.0});
    if (window.next_wake().present()) fire_next(window);

    // The keyboard: focus reaches the strip, and the arrows move between
    // items. The pointer leaves first: the strip's keyboard item starts at
    // the item under the pointer.
    hover(window, {390.0, 150.0});
    press_key(window, PhysicalKey::tab);
    require(window.focused_control() == strip, "Tab focuses the strip");
    fire_next(window);
    require(window.tool_tip_visible() && window.tool_tip_item_id() == "open",
            "keyboard focus shows the tooltip of the item it is on");
    press_key(window, PhysicalKey::right);
    require(!window.tool_tip_visible(), "moving to another item closes the tooltip");
    fire_next(window);
    require(window.tool_tip_visible() && window.tool_tip_item_id() == "save",
            "the next item's tooltip shows");
}

// A tab page's tooltip shows over its header, never over its body.
void test_tab_header_tooltips() {
    std::shared_ptr<TabControl> tabs = make_control<TabControl>(StableId("tab-tips"));
    (*tabs).set_requested_bounds({0.0, 0.0, 400.0, 240.0});
    std::shared_ptr<TabPage> first = make_control<TabPage>(StableId("tab-tips.first"), "General");
    std::shared_ptr<TabPage> second = make_control<TabPage>(StableId("tab-tips.second"), "Advanced");
    (*second).tool_tip_text = "Network and cache settings";
    (*tabs).add_page(first);
    (*tabs).add_page(second);
    Window window(tabs, {400.0, 240.0});
    ToolTipSettings settings = window.tool_tip_settings();
    settings.initial_delay = 1ms;
    window.set_tool_tip_settings(settings);
    window.perform_layout();
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    const SemanticNode* header = find_id(snapshot.roots, "tab-tips.second.tab");
    require(header && (*header).tool_tip == "Network and cache settings", "the header carries its page's tooltip");
    const Rect header_bounds = (*header).bounds;
    hover(window, {header_bounds.x + 6.0, header_bounds.y + 6.0});
    fire_next(window);
    require(window.tool_tip_visible() && window.tool_tip_item_id() == "tab-tips.second.tab" &&
                window.tool_tip_text() == "Network and cache settings",
            "resting over the header shows the page's tooltip");
    (*tabs).selected_index = stxlib::Optional<std::size_t>::of(1U);
    window.perform_layout();
    hover(window, {200.0, 160.0});
    require(!window.tool_tip_visible(), "leaving the header closes it");
    if (window.next_wake().present()) fire_next(window);
    require(!window.tool_tip_visible(), "the page's body shows no tooltip");
}

// Typed-text fields show their tooltip as light grey hint text in the empty
// field while they have focus, never as a bubble; a placeholder wins, and
// hover still shows the bubble.
void test_typed_text_fields_show_hints() {
    Control::Ptr root = make_control<Control>(StableId("hint.root"));
    (*root).set_requested_bounds({0.0, 0.0, 420.0, 320.0});
    std::shared_ptr<TextBox> name = make_control<TextBox>(StableId("hint.name"));
    std::shared_ptr<TextBox> search = make_control<TextBox>(StableId("hint.search"));
    std::shared_ptr<NumericUpDown> copies = make_control<NumericUpDown>(StableId("hint.copies"));
    std::shared_ptr<RichTextBox> notes = make_control<RichTextBox>(StableId("hint.notes"));
    (*name).set_requested_bounds({20.0, 20.0, 200.0, 28.0});
    (*search).set_requested_bounds({20.0, 60.0, 200.0, 28.0});
    (*copies).set_requested_bounds({20.0, 100.0, 120.0, 28.0});
    (*notes).set_requested_bounds({20.0, 140.0, 300.0, 160.0});
    (*name).tool_tip_text = "Your full name";
    (*search).tool_tip_text = "Searches every folder";
    (*search).placeholder_text = "Search";
    (*copies).tool_tip_text = "How many copies";
    (*notes).tool_tip_text = "Notes for the reviewer";
    (*root).add_child(name);
    (*root).add_child(search);
    (*root).add_child(copies);
    (*root).add_child(notes);
    Window window(root, {420.0, 320.0});
    ToolTipSettings settings = window.tool_tip_settings();
    settings.initial_delay = 1ms;
    window.set_tool_tip_settings(settings);
    window.perform_layout();
    require(!painted_text(window, "hint.name", "Your full name"), "a field without focus shows no hint");

    press_key(window, PhysicalKey::tab);
    require(window.focused_control() == name && window.focus_cue_visible(), "Tab focuses the first field");
    // A field's caret blinks on its own wake; whatever is due runs, and no
    // bubble opens.
    run_due(window);
    require(!window.tool_tip_visible(), "keyboard focus on a typed-text field shows no bubble");
    require(painted_text(window, "hint.name", "Your full name"), "the focused empty field shows its hint");
    (*name).text = "Ada";
    require(!painted_text(window, "hint.name", "Your full name"), "typed text replaces the hint");

    static_cast<void>(window.request_focus(search));
    require(painted_text(window, "hint.search", "Search") && !painted_text(window, "hint.search", "Searches every folder"),
            "a placeholder that has been set wins");

    const std::shared_ptr<TextBox> copies_editor = (*copies).editor();
    static_cast<void>(window.request_focus(copies_editor));
    run_due(window);
    require(!window.tool_tip_visible(), "an up-down's edit field shows no bubble either");
    (*copies_editor).text = std::string{};
    const std::string editor_id((*copies_editor).stable_id().value());
    require(painted_text(window, editor_id, "How many copies"), "an emptied up-down field shows the up-down's hint");
    (*copies).tool_tip_text = "Copies to print";
    require(painted_text(window, editor_id, "Copies to print"), "the edit field follows its owner's new text");

    // An editable combo box: its hint shows in the empty edit field, and a
    // placeholder set on the combo box wins there too.
    std::shared_ptr<ComboBox> city = make_control<ComboBox>(StableId("hint.city"));
    (*city).drop_down_style = ComboBoxStyle::drop_down;
    (*city).set_requested_bounds({240.0, 20.0, 160.0, 28.0});
    (*city).tool_tip_text = "The city you live in";
    (*root).add_child(city);
    window.perform_layout();
    const std::shared_ptr<TextBox> city_editor = (*city).editor();
    require(city_editor != nullptr, "an editable combo box has an edit field");
    const std::string city_editor_id((*city_editor).stable_id().value());
    static_cast<void>(window.request_focus(city_editor));
    run_due(window);
    require(!window.tool_tip_visible() && painted_text(window, city_editor_id, "The city you live in"),
            "an editable combo box shows its hint in the edit field");
    (*city).placeholder_text = "City";
    require(painted_text(window, city_editor_id, "City") &&
                !painted_text(window, city_editor_id, "The city you live in"),
            "the combo box's placeholder wins in its edit field");

    static_cast<void>(window.request_focus(notes));
    run_due(window);
    require(!window.tool_tip_visible() && painted_text(window, "hint.notes", "Notes for the reviewer"),
            "an empty rich text box shows its hint");

    hover(window, {30.0, 30.0});
    run_due(window);
    require(window.tool_tip_visible() && window.tool_tip_text() == "Your full name",
            "resting the pointer on a field still shows its bubble");
}

// The colours a tooltip bubble drew: its text ink and whether it filled a
// plate in `forbidden` (the bubble is the control whose stable ID ends in
// ".bubble").
struct BubbleColours final {
    bool found{};
    bool text_drawn{};
    bool text_black{};
    bool forbidden_fill{};
};

BubbleColours bubble_colours(Window& window, Color forbidden) {
    window.perform_layout();
    NullPainter painter;
    const Size client = window.client_size();
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, client.width, client.height}));
    VisualInspectionOptions options{};
    options.include_text = true;
    const VisualInspectionSnapshot snapshot = window.visual_inspection_snapshot(options);
    BubbleColours colours{};
    const std::string_view suffix = ".bubble";
    for (const VisualControlInspection& control : snapshot.controls) {
        const std::string_view id = control.stable_id;
        if (id.size() < suffix.size() || id.substr(id.size() - suffix.size()) != suffix) continue;
        colours.found = true;
        colours.text_black = true;
        for (const VisualPaintOperationSnapshot& operation : control.display_operations) {
            if (operation.operation == VisualPaintOperation::draw_text) {
                colours.text_drawn = true;
                colours.text_black = colours.text_black && operation.color == Color::rgba(0, 0, 0);
            }
            const bool fill = operation.operation == VisualPaintOperation::fill_rect ||
                              operation.operation == VisualPaintOperation::fill_rounded_rect;
            if (fill && operation.color == forbidden) colours.forbidden_fill = true;
        }
    }
    return colours;
}

// cp29 (owner mandate 2026-11-11): tooltip text is black on the light
// plate, and a tooltip ignores the ForeColor and BackColor the window or
// its panels authored: its ink and plate are the tool_tip role's.
void test_tooltip_ink_is_black_and_ignores_inherited_colours() {
    Fixture fixture;
    const Color white = Color::rgba(255, 255, 255);
    const Color night = Color::rgba(32, 34, 40);
    (*fixture.root).fore_color = stxlib::Optional<Color>::of(white);
    (*fixture.root).back_color = stxlib::Optional<Color>::of(night);
    ToolTip tips(fixture.window);
    tips.initial_delay = 30ms;
    tips.auto_pop_delay = 2000ms;
    tips.set_tool_tip(fixture.button, "Sample rate");
    hover(fixture.window, {60.0, 60.0});
    fire_next(fixture.window);
    require(tips.visible(), "a due hover opens the tooltip");
    const BubbleColours colours = bubble_colours(fixture.window, night);
    require(colours.found && colours.text_drawn, "the tooltip bubble draws its text");
    require(colours.text_black, "tooltip text is black, not the window's authored white ForeColor");
    require(!colours.forbidden_fill, "the tooltip plate is not the window's authored BackColor");
}

// Gap P7: a Splash bubble baked under one theme is never blitted under
// another. The bake key names the window's theme (as the window's part
// rasters are keyed to it), so a theme change between the prebake and the
// show paints the bubble live with the new theme; with no change the bake
// is blitted and the bubble draws no text of its own.
void test_stale_prebake_is_not_shown_after_a_theme_change() {
    const Control::Ptr root = make_control<Control>(StableId("tooltip.bake.root"));
    (*root).set_requested_bounds({0.0, 0.0, 200.0, 100.0});
    detail::ToolTipLines lines{};
    lines.lines = {"Tip"};
    lines.text_width = 20.0;
    lines.line_height = 14.0;
    const Size face = detail::tool_tip_face_size(lines);
    const std::shared_ptr<detail::ToolTipBubble> bubble =
        make_control<detail::ToolTipBubble>(StableId("tooltip.bake.bubble"), "Tip", lines);
    (*bubble).set_requested_bounds({20.0, 20.0, face.width, face.height});
    (*root).add_child(bubble);
    const std::unique_ptr<Window> held_window = std::make_unique<Window>(root, Size{200.0, 100.0});
    Window& window = *held_window;
    window.perform_layout();
    require(painted_text(window, "tooltip.bake.bubble", "Tip"), "an unbaked bubble paints its text");

    const double scale = window.scale();
    const DeviceExtent extent{static_cast<std::uint32_t>(face.width * scale) + 32U,
                              static_cast<std::uint32_t>(face.height * scale) + 32U};
    const std::shared_ptr<PartRaster> raster = PartRaster::create(extent, DeviceScale{scale});
    require(raster != nullptr, "the stand-in bake is made");
    detail::ToolTipBakeKey key{};
    key.text = "Tip";
    key.face = (*bubble).face_size();
    key.font = lines.font;
    key.shadow = true;
    key.scale = scale;
    key.theme = window.theme_ptr();
    key.text_scale = (*bubble).effective_text_scale();

    (*bubble).set_baked(raster, key);
    require(!painted_text(window, "tooltip.bake.bubble", "Tip"),
            "a bake from the theme shown is blitted in place of the live paint");

    (*bubble).set_baked(raster, key);
    window.set_theme(test_support::professional_theme());
    require(window.theme_ptr() != key.theme, "the window shows another theme");
    require(painted_text(window, "tooltip.bake.bubble", "Tip"),
            "a bake from the theme before the change is not shown: the bubble paints with the new theme");
    require(!(*bubble).baked(), "the stale offer is used up");
}

} // namespace

int main() {
    try {
        test_hover_delay_cancel_and_accessible_overlay();
        test_motion_restarts_the_rest();
        test_tooltip_timing_reads_the_input_clock();
        test_keyboard_focus_shows_below_and_follows_the_target();
        test_pointer_can_move_onto_the_bubble();
        test_repeated_focus_show_hide_reuses_no_stale_overlay_identity();
        test_one_presenter_for_every_provider_and_owner_disposal();
        test_mapping_removal_and_provider_disposal_are_quiescent();
        test_show_always_supports_a_disabled_visible_owner();
        test_maximum_width_is_bounded_and_shapes_overlay();
        test_the_width_rule_picks_candidates_round_the_golden_box();
        test_tooltip_width_follows_its_text();
        test_window_and_program_switches();
        test_blank_text_and_open_scopes();
        test_press_hides_and_text_changes_follow();
        test_escape_dismisses();
        test_strip_item_tooltips();
        test_tab_header_tooltips();
        test_typed_text_fields_show_hints();
        test_tooltip_ink_is_black_and_ignores_inherited_colours();
        test_stale_prebake_is_not_shown_after_a_theme_change();
        std::cout << "tooltip tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "tooltip tests failed: " << error.what() << '\n';
        return 1;
    }
}
