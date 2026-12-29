// The frame's bits (structure refactor E-1): the segment's walkable
// bitsets (describe_owed, describe_deferred, resolve_owed, present_owed)
// and the per-slot shown bits (hidden, out_of_view).
// - The segment alone: a set bit reads set and is pending; take hands the
//   indices over in slot order and clears them; a release clears every
//   frame bit and every shown bit of the slot, and the summary with them.
// - Presenter objects: held only by the slots given one, replaced and
//   destroyed with the slot's release; a stale slot keeps none.
// - A window: an attached control owes its description and its resolution
//   at the settle; describing it clears describe_owed; a paint mark owes
//   it again.
// - Shown: visible written false sets hidden, true clears it; a child
//   arranged outside its parent's child viewport is out of view, and back
//   inside it is not.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/tracker/record/record.hpp"
#include "gui_forms/tracker/segment/segment.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/command_log_painter.hpp"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;
using detail::tracker::DescribeState;
using detail::tracker::DescribeTiming;
using detail::tracker::PresentRequest;
using detail::tracker::ShownBit;
using detail::tracker::Slot;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_frame_bits_tests: " << message << '\n';
    std::exit(1);
}

// The segment's frame state, one value per slot (DescribeState,
// PresentRequest): the class hunted is a slot holding two contradicting
// facts (owed and deferred, a presentation kind with none owed, explicit
// and whole at once) or a transition that loses an owed description.
void test_segment_bits() {
    detail::tracker::Segment table;
    detail::tracker::Record first;
    detail::tracker::Record second;
    const Slot a = table.assign(first, 201U);
    const Slot b = table.assign(second, 202U);
    require(!table.descriptions_pending(DescribeState::owed), "a new segment owes nothing");
    table.owe_description(b, DescribeTiming::this_frame);
    table.owe_description(a, DescribeTiming::this_frame);
    require(table.describe_state(a) == DescribeState::owed && table.descriptions_pending(DescribeState::owed),
            "an owed description reads owed and is pending");
    require(!table.resolve_owed(a), "resolution is apart");
    std::vector<std::uint32_t> indices;
    static_cast<void>(table.take_descriptions(DescribeState::owed, indices));
    require(indices.size() == 2U && indices[0] == a.index && indices[1] == b.index, "take hands over slot order");
    require(!table.descriptions_pending(DescribeState::owed) && table.describe_state(a) == DescribeState::current,
            "take returns the slots to current");

    // One state: deferring an owed slot leaves it deferred only; owing a
    // deferred slot leaves it owed only.
    table.owe_description(a, DescribeTiming::this_frame);
    table.defer_description(a);
    require(table.describe_state(a) == DescribeState::deferred && !table.descriptions_pending(DescribeState::owed),
            "a deferred slot is not also owed");
    table.owe_description(a, DescribeTiming::this_frame);
    require(table.describe_state(a) == DescribeState::owed && !table.descriptions_pending(DescribeState::deferred),
            "an owed slot is not also deferred");
    // The next frame: an owed slot stays owed; a current one waits.
    table.owe_description(a, DescribeTiming::next_frame);
    require(table.describe_state(a) == DescribeState::owed, "owed this frame stays owed");
    table.owe_description(b, DescribeTiming::next_frame);
    require(table.describe_state(b) == DescribeState::next, "a current slot waits for the next frame");
    // A description made clears owed and deferred, never next.
    table.description_made(a);
    table.description_made(b);
    require(table.describe_state(a) == DescribeState::current && table.describe_state(b) == DescribeState::next,
            "a description made keeps a mark its routine made");
    require(!table.reveal_description(a, DescribeTiming::this_frame), "only a deferred slot is revealed");
    table.defer_description(a);
    require(table.reveal_description(a, DescribeTiming::this_frame) && table.describe_state(a) == DescribeState::owed,
            "a revealed slot is owed");

    // Presentations: the stronger kind stands; none owed holds no kind.
    require(table.presentation(a) == PresentRequest::none && !table.presentations_pending(), "nothing presented");
    table.owe_presentation(a, PresentRequest::explicit_regions);
    table.owe_presentation(a, PresentRequest::variant);
    require(table.presentation(a) == PresentRequest::variant, "a variant outweighs explicit regions");
    table.owe_presentation(a, PresentRequest::whole);
    table.owe_presentation(a, PresentRequest::explicit_regions);
    require(table.presentation(a) == PresentRequest::whole, "whole outweighs every kind");
    std::vector<PresentRequest> kinds;
    indices.clear();
    static_cast<void>(table.take_presentations(indices, kinds));
    require(indices.size() == 1U && kinds.size() == 1U && kinds[0] == PresentRequest::whole,
            "take hands over each slot's kind");
    require(table.presentation(a) == PresentRequest::none && !table.presentations_pending(),
            "a taken presentation holds no kind");

    table.owe_description(a, DescribeTiming::this_frame);
    table.owe_presentation(a, PresentRequest::variant);
    table.owe_resolve(a);
    table.set_shown_bit(a, ShownBit::hidden, true);
    table.set_shown_bit(a, ShownBit::out_of_view, true);
    table.release(a);
    require(!table.descriptions_pending(DescribeState::owed) && !table.presentations_pending() &&
                !table.resolves_pending(),
            "a release clears the slot's frame state");
    const Slot reused = table.assign(first, 203U);
    require(table.describe_state(reused) == DescribeState::current &&
                table.presentation(reused) == PresentRequest::none,
            "a reused slot owes nothing");
    require(!table.shown_bit(reused, ShownBit::hidden) && !table.shown_bit(reused, ShownBit::out_of_view),
            "a reused slot starts shown");
}

// Presenter objects destroyed so far (test_presenter_objects).
int destroyed_presenter_objects = 0;

void destroy_counted(void* object) noexcept {
    delete static_cast<int*>(object);
    ++destroyed_presenter_objects;
}

void test_presenter_objects() {
    detail::tracker::Segment table;
    detail::tracker::Record first;
    detail::tracker::Record second;
    const Slot a = table.assign(first, 301U);
    const Slot b = table.assign(second, 302U);
    require(table.presenter_object(a) == nullptr, "a new slot holds no presenter object");
    int* const held = new int(7);
    table.adopt_presenter_object(a, detail::tracker::Segment::SlotObject(held, &destroy_counted));
    require(table.presenter_object(a) == held && table.presenter_object(b) == nullptr,
            "the presenter object is the slot's alone");
    table.adopt_presenter_object(a, detail::tracker::Segment::SlotObject(new int(8), &destroy_counted));
    require(destroyed_presenter_objects == 1, "adopting another destroys the one held");
    table.release(a);
    require(destroyed_presenter_objects == 2, "the slot's release destroys its presenter object");
    require(table.presenter_object(a) == nullptr, "a released slot holds none");
    const Slot reused = table.assign(first, 303U);
    require(table.presenter_object(reused) == nullptr, "a reused slot starts with none");
    table.adopt_presenter_object(a, detail::tracker::Segment::SlotObject(new int(9), &destroy_counted));
    require(destroyed_presenter_objects == 3 && table.presenter_object(reused) == nullptr,
            "a stale slot keeps nothing and destroys what it was given");
}

void paint_all(Window& window) {
    window.perform_layout();
    test_support::CommandLogPainter painter{};
    const Size client = window.client_size();
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, client.width, client.height}));
    static_cast<void>(window.take_damage());
}

void test_window_bits() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("bits.root"));
    (*root).set_requested_bounds(Rect{0.0, 0.0, 200.0, 100.0});
    std::shared_ptr<Panel> parent = make_control<Panel>(StableId("bits.parent"));
    (*parent).set_requested_bounds(Rect{0.0, 0.0, 100.0, 100.0});
    std::shared_ptr<Panel> child = make_control<Panel>(StableId("bits.child"));
    (*child).set_requested_bounds(Rect{10.0, 10.0, 20.0, 20.0});
    (*parent).add_child(child);
    (*root).add_child(parent);
    Window window(root, Size{200.0, 100.0});
    window.perform_layout();
    const detail::tracker::Segment& segment = window.segment();
    require(segment.describe_state((*child).surface_slot()) == DescribeState::owed,
            "an attached control owes its description");
    require(segment.resolve_owed((*child).surface_slot()), "an attached control owes its resolution");
    paint_all(window);
    require(segment.describe_state((*child).surface_slot()) == DescribeState::current,
            "describing returns it to current");
    (*child).invalidate(Dirty::paint);
    window.perform_layout();
    require(segment.describe_state((*child).surface_slot()) == DescribeState::owed, "a paint mark owes it again");
    paint_all(window);

    (*child).visible = false;
    require(segment.shown_bit((*child).surface_slot(), ShownBit::hidden), "visible false hides");
    (*child).visible = true;
    require(!segment.shown_bit((*child).surface_slot(), ShownBit::hidden), "visible true shows");

    // Out of view is written where the draw order is built, at the frame's
    // preparation (what is described and what is drawn agree by
    // construction), not by layout: each move is followed by a frame.
    // The parent clips: a panel's default contain (VA decision 4) would
    // scale the moved child into view.
    (*parent).viewport_fit = ViewportFit{OverflowAnswer::clip};
    paint_all(window);
    (*child).set_requested_bounds(Rect{150.0, 10.0, 20.0, 20.0});
    paint_all(window);
    require(segment.shown_bit((*child).surface_slot(), ShownBit::out_of_view),
            "a child outside its parent's viewport is out of view");
    (*child).set_requested_bounds(Rect{10.0, 10.0, 20.0, 20.0});
    paint_all(window);
    require(!segment.shown_bit((*child).surface_slot(), ShownBit::out_of_view),
            "back inside it is in view");
}

} // namespace

int main() {
    test_segment_bits();
    test_presenter_objects();
    test_window_bits();
    std::cout << "gui_forms_frame_bits_tests: all tests passed\n";
    return EXIT_SUCCESS;
}
