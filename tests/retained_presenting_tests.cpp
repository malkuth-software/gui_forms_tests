// Retained presenting (structure refactor stage B): the pieces the
// reference test (retained_reference_tests) does not reach.
//
// - The retained specification block (tracker::SpecifiedParts): its bound
//   refuses past 16,384 entries and notes it; its text survives the arena's
//   growth; its remembered variants are found by key, made current by
//   exchange, dropped least recently current first, and dropped all at
//   once; two specifications compare equal only when equal.
// - A transition frame records a control again from its specification: a
//   button whose face cross-fades runs its routine on the hover that starts
//   the fade and not on the frames after it.
// - A control marked during the paint walk after the pass was specified
//   keeps its mark, shows its last chunk this frame and is specified at the
//   next one.
// - The engine part table's owner-keyed acquire finds the record the
//   text-keyed one makes, keeps owners apart, and forgets a released one.
// - The retained switch reads back what it was set to.

#include "src/core/tracker/parts/specified_parts.hpp"

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/engine/motion_clock/motion_clock.hpp"
#include "gui_forms/engine/part_table/engine_part_table.hpp"
#include "gui_forms/engine/theme_rules/theme_rules.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/theme/part_painting/part_painting.hpp"
#include "gui_forms/theme/theme/theme.hpp"
#include "gui_forms/tracker/record/record.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/clip_tracking_painter.hpp"
#include "support/theme_definition_heap.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <typeinfo>
#include <utility>

namespace {
using namespace gui_forms;
namespace tracker = detail::tracker;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_retained_presenting_tests: " << message << '\n';
    std::exit(1);
}

PartPaint labelled(std::string_view text) {
    PartPaint part{};
    part.role = PartRole::label;
    part.bounds = Rect{1.0, 2.0, 30.0, 12.0};
    part.text = lend_paint_text(text);
    return part;
}

void test_the_bound_refuses_and_notes() {
    tracker::SpecifiedParts parts{};
    parts.begin();
    const PartPaint part = labelled("x");
    for (std::size_t index = 0U; index < tracker::SpecifiedParts::maximum_entries; ++index) {
        require(parts.append_part(part, tracker::Slot{0U, 0U}, index), "an entry under the bound is kept");
    }
    require(!parts.painted_at_once(), "nothing was painted at once under the bound");
    require(!parts.append_part(part, tracker::Slot{0U, 0U}, 0U), "the entry past the bound is refused");
    require(parts.painted_at_once(), "the refusal is noted, as a part painted at once");
    require(parts.entry_count() == tracker::SpecifiedParts::maximum_entries, "the bound holds");
    parts.begin();
    require(parts.entry_count() == 0U && !parts.painted_at_once(), "begin clears the entries and the notes");
}

void test_text_survives_the_arena_growing() {
    tracker::SpecifiedParts parts{};
    parts.begin();
    std::string first = "first label";
    require(parts.append_part(labelled(first), tracker::Slot{0U, 0U}, 0U), "the first part is kept");
    // The routine's own string ends with its call; the block holds a copy.
    first.assign(first.size(), '?');
    const std::string long_text(4096U, 'w');
    for (std::size_t index = 0U; index < 64U; ++index) {
        require(parts.append_part(labelled(long_text), tracker::Slot{0U, 0U}, index), "a long part is kept");
    }
    const detail::PaintScope scope;
    const PartPaint restored = parts.part_at(0U);
    const std::string_view text = restored.text;
    require(text == "first label", "a part's text is the block's copy, unmoved by later growth");
    PartPaint keyed = labelled("k");
    const std::string item = "item-7";
    keyed.key.set(PartKey{"face", item, {}});
    require(parts.append_part(keyed, tracker::Slot{0U, 0U}, 70U), "a keyed part is kept");
    const PartPaint keyed_back = parts.part_at(parts.entry_count() - 1U);
    require(keyed_back.key.present() && (*keyed_back.key.value()).part == "face" &&
                (*keyed_back.key.value()).item == "item-7",
            "a key's names are the block's copies");
}

void test_variants_by_key() {
    tracker::SpecifiedParts parts{};
    // Five specifications written under keys 0 to 4; four are kept.
    for (std::uint8_t key = 0U; key < 5U; ++key) {
        parts.begin();
        require(parts.append_part(labelled("v"), tracker::Slot{0U, 0U}, key), "a part is kept");
        parts.finish();
        parts.set_written_under(key, AnatomyStateSet{});
        if (key < 4U) parts.remember_current(tracker::SpecifiedParts::maximum_variants);
    }
    require(parts.framework_key() == 4U, "the current specification is the last written");
    require(parts.find_variant(0U, AnatomyStateSet{}) != tracker::SpecifiedParts::maximum_variants,
            "key 0 is remembered");
    require(parts.find_variant(3U, AnatomyStateSet{}) != tracker::SpecifiedParts::maximum_variants,
            "key 3 is remembered");
    const std::size_t found = parts.find_variant(2U, AnatomyStateSet{});
    parts.make_variant_current(found);
    require(parts.framework_key() == 2U, "making a variant current exchanges it with the current one");
    require(parts.find_variant(4U, AnatomyStateSet{}) != tracker::SpecifiedParts::maximum_variants,
            "the former current specification is kept as a variant");
    parts.remember_current(tracker::SpecifiedParts::maximum_variants);
    require(parts.find_variant(2U, AnatomyStateSet{}) != tracker::SpecifiedParts::maximum_variants,
            "key 2 is kept again");
    parts.drop_variants();
    for (std::uint8_t key = 0U; key < 5U; ++key) {
        require(parts.find_variant(key, AnatomyStateSet{}) == tracker::SpecifiedParts::maximum_variants,
                "dropping forgets every key");
    }
}

void test_same_specification() {
    tracker::SpecifiedParts left{};
    tracker::SpecifiedParts right{};
    left.begin();
    right.begin();
    require(left.append_part(labelled("same"), tracker::Slot{1U, 0U}, 0U), "kept");
    require(right.append_part(labelled("same"), tracker::Slot{1U, 0U}, 0U), "kept");
    require(left.same_specification(right), "equal specifications compare equal");
    require(right.append_cover(Rect{0.0, 0.0, 4.0, 4.0}, 0U), "kept");
    require(!left.same_specification(right), "an extra entry differs");
    tracker::SpecifiedParts other_text{};
    other_text.begin();
    require(other_text.append_part(labelled("other"), tracker::Slot{1U, 0U}, 0U), "kept");
    require(!left.same_specification(other_text), "another text differs");
}

// A button that counts its routine's runs and follows the framework's
// states.
class CountingButton final : public Button {
public:
    explicit CountingButton(StableId stable_id) : Button(std::move(stable_id), "Count") {
        follow_framework_states(typeid(CountingButton));
        // Like Button, its enablement is a paint mark (declined per type).
        decline_enablement_following();
    }
    void on_paint(Painter& painter, Rect local_damage) override {
        ++runs;
        Button::on_paint(painter, local_damage);
    }
    std::size_t runs{};
};

class ManualTime final : public MotionTimeSource {
public:
    [[nodiscard]] FrameTime now() const noexcept override { return time; }
    FrameTime time{std::chrono::seconds(1000)};
};

std::shared_ptr<const Theme> fading_theme() {
    ThemeRule rule{};
    rule.label = "fading";
    rule.level = CascadeLevel::class_rule;
    rule.selector.classes.push_back("fading");
    rule.selector.role.set(PartRole::face);
    rule.declarations.push_back(RuleDeclaration::primitive("pill_plate"));
    PropertyTransition fade{};
    fade.property = std::string(face_property);
    fade.curve = MotionCurve::timed(std::chrono::milliseconds(100), MotionEasing::linear);
    rule.transitions.push_back(fade);
    std::unique_ptr<ThemeDefinition> held = test_support::professional_definition();
    ThemeDefinition& definition = *held;
    definition.id = "retained-presenting-fading";
    definition.rules.rules.push_back(rule);
    std::shared_ptr<const Theme> theme = Theme::create(definition);
    return theme;
}

void paint_whole(Window& window) {
    window.flush();
    test_support::ClipTrackingPainter painter{};
    const Size client = window.client_size();
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, client.width, client.height}));
}

void move_pointer(Window& window, Point position) {
    PointerEvent move{PointerAction::move, PointerButton::none, position};
    static_cast<void>(window.dispatch_pointer(move));
}

void test_a_transition_frame_runs_no_routine() {
    detail::set_retained_presenting(true);
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("frames.root"));
    std::shared_ptr<CountingButton> button = make_control<CountingButton>(StableId("frames.button"));
    (*button).set_requested_bounds(Rect{8.0, 8.0, 90.0, 28.0});
    static_cast<void>((*button).add_class("fading"));
    (*root).add_child(button);
    ManualTime time{};
    Window window(root, Size{120.0, 50.0});
    window.motion_clock().set_time_source(&time);
    window.set_theme(fading_theme());
    window.perform_layout();
    paint_whole(window);
    move_pointer(window, Point{50.0, 20.0});
    paint_whole(window);
    const std::size_t started = (*button).runs;
    std::uint64_t ticks = 0U;
    for (std::size_t frame = 0U; frame < 4U; ++frame) {
        time.time += std::chrono::milliseconds(16);
        const FramePollResult polled = window.poll_frame_schedule(time.time);
        ticks += polled.motion_clock_ticks;
        paint_whole(window);
    }
    require(ticks > 0U, "the cross-fade ran frames");
    require((*button).runs == started, "a transition frame records again from the specification, the routine not run");
}

// A panel that counts its routine's runs.
class CountingPanel final : public Panel {
public:
    explicit CountingPanel(StableId stable_id) : Panel(std::move(stable_id)) {}
    void on_paint(Painter& painter, Rect local_damage) override {
        ++runs;
        Panel::on_paint(painter, local_damage);
    }
    std::size_t runs{};
};

// A panel whose routine marks another control, once, when armed.
class MarkingPanel final : public Panel {
public:
    explicit MarkingPanel(StableId stable_id) : Panel(std::move(stable_id)) {}
    void on_paint(Painter& painter, Rect local_damage) override {
        Panel::on_paint(painter, local_damage);
        if (armed && target) {
            armed = false;
            (*target).invalidate(Dirty::paint);
        }
    }
    bool armed{};
    std::shared_ptr<Control> target{};
};

void test_a_mark_after_the_pass_waits_a_frame() {
    detail::set_retained_presenting(true);
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("late.root"));
    std::shared_ptr<CountingPanel> earlier = make_control<CountingPanel>(StableId("late.earlier"));
    std::shared_ptr<MarkingPanel> later = make_control<MarkingPanel>(StableId("late.later"));
    (*earlier).set_requested_bounds(Rect{0.0, 0.0, 40.0, 40.0});
    (*later).set_requested_bounds(Rect{50.0, 0.0, 40.0, 40.0});
    (*later).target = earlier;
    (*root).add_child(earlier);
    (*root).add_child(later);
    Window window(root, Size{100.0, 50.0});
    window.perform_layout();
    paint_whole(window);
    const std::size_t before = (*earlier).runs;
    (*later).armed = true;
    (*later).invalidate(Dirty::paint);
    paint_whole(window);
    require((*earlier).runs == before, "a control marked after the pass is not specified in that frame");
    require(has_dirty((*earlier).dirty(), Dirty::paint), "it keeps its mark");
    paint_whole(window);
    require((*earlier).runs == before + 1U, "the next frame specifies it");
}

void test_owner_keyed_records() {
    EnginePartTable table{};
    const PartOwnerKey owner{3U, 1U};
    const PartOwnerKey other{4U, 1U};
    const PartKey face{"face", {}, {}};
    const PartRecordAcquisition by_owner = table.acquire(owner, "button.a", face);
    require(by_owner.created, "the first acquire makes the record");
    const PartRecordAcquisition again = table.acquire(owner, "button.a", face);
    require(!again.created && again.handle == by_owner.handle, "the owner key finds it again");
    const PartRecordAcquisition by_text = table.acquire("button.a", face);
    require(!by_text.created && by_text.handle == by_owner.handle, "the text key finds the same record");
    const PartRecordAcquisition second_owner = table.acquire(other, "button.b", face);
    require(second_owner.created && !(second_owner.handle == by_owner.handle), "another owner has its own record");
    require(table.release_control("button.a") == 1U, "release by stable ID releases the owner's record");
    const PartRecordAcquisition after = table.acquire(owner, "button.a", face);
    require(after.created, "a released record is not found by its old owner key");
    const PartKey item{"row", "item-1", {}};
    const PartRecordAcquisition item_record = table.acquire(owner, "button.a", item);
    const stxlib::Optional<PartRecordHandle> found = table.find("button.a", item);
    require(found.present() && *found.value() == item_record.handle, "an item's part takes the text key");
}

void test_the_switch_reads_back() {
    detail::set_retained_presenting(false);
    require(!detail::retained_presenting(), "off reads off");
    detail::set_retained_presenting(true);
    require(detail::retained_presenting(), "on reads on");
}

} // namespace

int main() {
    test_the_bound_refuses_and_notes();
    test_text_survives_the_arena_growing();
    test_variants_by_key();
    test_same_specification();
    test_a_transition_frame_runs_no_routine();
    test_a_mark_after_the_pass_waits_a_frame();
    test_owner_keyed_records();
    test_the_switch_reads_back();
    std::cout << "gui_forms_retained_presenting_tests: pass\n";
    return 0;
}
