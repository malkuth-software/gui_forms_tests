// Inventory pacing (the coordinator's design note
// LIVE_INVENTORY_PACING_2026-12-01): a LiveSurface's buffer ownership
// (detail::LiveSurfaceSlot against its IC declaration,
// src/core/live_surface/slots/live_surface_slots.ic.toml), the slot table,
// buffer age (LiveSurfaceWriteLease::held_generation and the sub-surface's
// detail::PublishedChanges), a skipped grant, a reconfigure, and a slow
// producer's rate under each pacing, simulated on a virtual clock so the
// result does not depend on the machine.

#include "gui_forms/live_surface.hpp"

#include "live_surface/slots/live_surface_slots.hpp"
#include "surface_root/sub_surface/published_changes.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>

namespace {

using namespace gui_forms;
using detail::LiveSlotState;
using detail::LiveSlotStep;
using detail::LiveSurfaceSlot;
using detail::LiveSurfaceSlots;
using detail::PixelRectangle;
using detail::PublishedChanges;

// Throws on failure, so the check runs in every build type (Release defines
// NDEBUG); an uncaught throw fails the test.
void require(const bool condition, const char* const message) {
    if (!condition) throw std::runtime_error(message);
}

void require(const bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

// A slot brought to `state` through the machine's own events, holding
// frame 7 when granted or presenting.
LiveSurfaceSlot slot_in(const LiveSlotState state) {
    LiveSurfaceSlot slot;
    if (state == LiveSlotState::free) return slot;
    require(slot.reserve() == LiveSlotStep::moved, "reserve from free");
    if (state == LiveSlotState::writing) return slot;
    require(slot.grant(7U) == LiveSlotStep::moved, "grant from writing");
    if (state == LiveSlotState::granted) return slot;
    require(slot.take() == LiveSlotStep::moved, "take from granted");
    return slot;
}

constexpr std::array<LiveSlotState, 4> every_state{LiveSlotState::free, LiveSlotState::writing,
                                                    LiveSlotState::granted, LiveSlotState::presenting};

std::string state_name(const LiveSlotState state) {
    switch (state) {
    case LiveSlotState::free:
        return "free";
    case LiveSlotState::writing:
        return "writing";
    case LiveSlotState::granted:
        return "granted";
    case LiveSlotState::presenting:
        return "presenting";
    default:
        return "undefined";
    }
}

// One event of the machine against one state: the step it must answer and
// the state it must leave.
struct Expected final {
    LiveSlotStep step{LiveSlotStep::violation};
    LiveSlotState after{LiveSlotState::free};
};

enum class SlotEvent : std::uint8_t { reserve, abandon, grant, take, retire, retire_other };

std::string event_name(const SlotEvent event) {
    switch (event) {
    case SlotEvent::reserve:
        return "reserve";
    case SlotEvent::abandon:
        return "abandon";
    case SlotEvent::grant:
        return "grant";
    case SlotEvent::take:
        return "take";
    case SlotEvent::retire:
        return "retire";
    case SlotEvent::retire_other:
        return "retire (another frame)";
    default:
        return "undefined";
    }
}

LiveSlotStep apply_event(LiveSurfaceSlot& slot, const SlotEvent event) {
    switch (event) {
    case SlotEvent::reserve:
        return slot.reserve();
    case SlotEvent::abandon:
        return slot.abandon();
    case SlotEvent::grant:
        return slot.grant(9U);
    case SlotEvent::take:
        return slot.take();
    case SlotEvent::retire:
        return slot.retire(7U);
    case SlotEvent::retire_other:
        return slot.retire(6U);
    default:
        throw std::logic_error("an undefined slot event");
    }
}

// The declaration's table: in each admitting state the event moves; in
// every other state it answers violation (or ignored, for a retirement),
// unchanged.
Expected expected_for(const LiveSlotState state, const SlotEvent event) {
    const Expected unchanged_violation{LiveSlotStep::violation, state};
    const Expected unchanged_ignored{LiveSlotStep::ignored, state};
    switch (event) {
    case SlotEvent::reserve:
        return state == LiveSlotState::free ? Expected{LiveSlotStep::moved, LiveSlotState::writing}
                                            : unchanged_violation;
    case SlotEvent::abandon:
        return state == LiveSlotState::writing ? Expected{LiveSlotStep::moved, LiveSlotState::free}
                                               : unchanged_violation;
    case SlotEvent::grant:
        return state == LiveSlotState::writing ? Expected{LiveSlotStep::moved, LiveSlotState::granted}
                                               : unchanged_violation;
    case SlotEvent::take:
        return state == LiveSlotState::granted ? Expected{LiveSlotStep::moved, LiveSlotState::presenting}
                                               : unchanged_violation;
    case SlotEvent::retire: {
        const bool held = state == LiveSlotState::granted || state == LiveSlotState::presenting;
        return held ? Expected{LiveSlotStep::moved, LiveSlotState::free} : unchanged_ignored;
    }
    case SlotEvent::retire_other:
        return unchanged_ignored;
    default:
        throw std::logic_error("an undefined slot event");
    }
}

// Every (state, event) pair answers as live_surface_slots.ic.toml declares.
void slot_machine_follows_its_declaration() {
    constexpr std::array<SlotEvent, 6> events{SlotEvent::reserve, SlotEvent::abandon, SlotEvent::grant,
                                              SlotEvent::take,    SlotEvent::retire,  SlotEvent::retire_other};
    for (const LiveSlotState state : every_state) {
        for (const SlotEvent event : events) {
            LiveSurfaceSlot slot = slot_in(state);
            const Expected expected = expected_for(state, event);
            const LiveSlotStep step = apply_event(slot, event);
            const std::string pair = event_name(event) + " in " + state_name(state);
            require(step == expected.step, pair + ": the step");
            require(slot.state() == expected.after, pair + ": the state after");
        }
    }
    // An abandoned write holds no frame; a grant names its frame.
    LiveSurfaceSlot abandoned = slot_in(LiveSlotState::granted);
    require(abandoned.retire(7U) == LiveSlotStep::moved, "a granted slot retires");
    require(abandoned.generation() == 7U, "a freed buffer still holds its frame (buffer age)");
    require(abandoned.reserve() == LiveSlotStep::moved && abandoned.abandon() == LiveSlotStep::moved,
            "reserve and abandon");
    require(abandoned.generation() == 0U, "an abandoned write leaves the buffer holding no frame");
}

// The table: the lowest free, unleased slot by bitmask; WOULD_BLOCK when
// none; a grant under inventory pacing keeps the previous latest, latest
// wins retires it; a tick takes the newest and retires the rest; a late
// report never frees the latest.
void slot_table_hands_buffers_over() {
    LiveSurfaceSlots slots;
    slots.reset(3U);
    require(slots.free_mask() == 0b111U && slots.latest() == LiveSurfaceSlots::none, "three free slots, no frame");
    require(slots.reserve(0b001U) == 1U, "the lowest free slot no reader leases");
    require(slots.reserve(0U) == LiveSurfaceSlots::none, "one writer at a time");
    require(slots.grant(1U, false) == 0U && slots.latest() == 1U, "frame 1 is the latest");
    require(slots.reserve(0U) == 0U, "slot 0 next");
    require(slots.grant(2U, false) == 0U, "frame 2, frame 1 kept granted (inventory)");
    require(slots.granted_count() == 2U, "two grants wait for the tick");
    require(slots.reserve(0U) == 2U, "the last free slot");
    require(slots.grant(3U, false) == 0U, "frame 3");
    require(slots.reserve(0U) == LiveSurfaceSlots::none, "WOULD_BLOCK: every slot is held");

    const detail::LiveSlotTake take = slots.take_latest();
    require(take.skipped == 2U && take.retired == 2U, "the tick takes frame 3 and skips frames 1 and 2");
    require(slots.slot(2U).state() == LiveSlotState::presenting, "frame 3 is presenting");
    require(slots.free_mask() == 0b011U, "two buffers given back");

    // A late report of an older frame frees nothing it should not.
    require(slots.reserve(0U) == 0U, "slot 0 again");
    require(slots.grant(4U, false) == 0U, "frame 4 granted while frame 3 is presenting");
    require(slots.retire_presented(2U) == 0U, "a report of frame 2 skips nothing");
    require(slots.slot(2U).state() == LiveSlotState::presenting, "a report of frame 2 keeps frame 3");
    require(slots.retire_presented(4U) == 0U, "frame 3 was taken, not skipped");
    require(slots.slot(0U).state() == LiveSlotState::granted, "a report never frees the latest frame");
    require(slots.slot(2U).state() == LiveSlotState::free, "the report of a newer frame frees frame 3");

    // A frame shown through its control's paint is read, never taken: its
    // report retires the older frames still granted (skipped), so the
    // producer gets its buffers back, and keeps the latest.
    LiveSurfaceSlots painted;
    painted.reset(3U);
    require(painted.reserve(0U) == 0U && painted.grant(1U, false) == 0U, "frame 1 granted");
    require(painted.reserve(0U) == 1U && painted.grant(2U, false) == 0U, "frame 2 granted");
    require(painted.reserve(0U) == 2U && painted.grant(3U, false) == 0U, "frame 3 granted");
    require(painted.reserve(0U) == LiveSurfaceSlots::none, "every slot held by an untaken frame");
    require(painted.retire_presented(3U) == 2U, "the report of painted frame 3 retires frames 1 and 2");
    require(painted.slot(2U).state() == LiveSlotState::granted, "and keeps the latest");
    require(painted.free_mask() == 0b011U, "two buffers back for the producer");

    // Latest wins: the previous latest is retired at the grant, granted
    // (skipped) or presenting alike.
    LiveSurfaceSlots latest_wins;
    latest_wins.reset(2U);
    require(latest_wins.reserve(0U) == 0U, "slot 0");
    require(latest_wins.grant(1U, true) == 0U, "frame 1");
    require(latest_wins.reserve(0U) == 1U, "slot 1");
    require(latest_wins.grant(2U, true) == 1U, "frame 1 is skipped at the grant");
    static_cast<void>(latest_wins.take_latest());
    require(latest_wins.reserve(0U) == 0U, "slot 0 again");
    require(latest_wins.grant(3U, true) == 0U, "frame 2 was taken: retired, not skipped");
    require(latest_wins.free_mask() == 0b10U, "the presented frame went back at the grant");
}

std::uint64_t publish_one(LiveSurface& surface, Rect damage = {}) {
    LiveSurfaceWriteLease lease = surface.try_acquire_write();
    require(static_cast<bool>(lease), "a write lease");
    const std::uint64_t generation = lease.publish(damage);
    return generation;
}

LiveSurfaceDescription described(const std::uint32_t width, const std::uint32_t height, const LivePacing pacing,
                                 const std::size_t buffers = default_live_surface_buffer_count) {
    LiveSurfaceDescription description;
    description.width = width;
    description.height = height;
    description.buffer_count = buffers;
    description.pacing = pacing;
    return description;
}

// Buffer age 2 and 3: a recycled buffer reports the frame it holds, and the
// changes kept since then are exactly the ones it missed.
void stale_buffers_report_their_age() {
    std::shared_ptr<LiveSurface> surface = LiveSurface::create(described(16U, 8U, LivePacing::inventory));
    require(static_cast<bool>(surface), "surface");
    PublishedChanges changes;
    const PixelRectangle first{0U, 0U, 4U, 4U};
    const PixelRectangle second{4U, 0U, 8U, 4U};
    const PixelRectangle third{8U, 4U, 12U, 8U};
    // No presenter: latest wins, so each grant frees the previous buffer.
    changes.record(publish_one(*surface), first);
    changes.record(publish_one(*surface), second);
    {
        LiveSurfaceWriteLease lease = (*surface).try_acquire_write();
        require(static_cast<bool>(lease), "a lease");
        require(lease.held_generation() == 1U && lease.latest_generation() == 2U,
                "age 2: the buffer holds frame 1 while frame 2 is the latest");
        PixelRectangle missed{};
        require(changes.changes_since(lease.held_generation(), lease.latest_generation(), missed),
                "the change it missed is kept");
        require(missed == second, "it missed frame 2's change only");
        lease.abandon();
    }

    // Age 3: a reader's lease keeps frame 1's buffer out of reach while
    // frames 2 and 3 go out; released, it is the lowest free buffer again.
    std::shared_ptr<LiveSurface> aged = LiveSurface::create(described(16U, 8U, LivePacing::inventory));
    PublishedChanges aged_changes;
    aged_changes.record(publish_one(*aged), first);
    LiveSurfaceFrame reader = (*aged).acquire_latest();
    require(reader.generation() == 1U, "a reader holds frame 1");
    aged_changes.record(publish_one(*aged), second);
    aged_changes.record(publish_one(*aged), third);
    reader = {};
    LiveSurfaceWriteLease lease = (*aged).try_acquire_write();
    require(lease.held_generation() == 1U && lease.latest_generation() == 3U,
            "age 3: the buffer holds frame 1 while frame 3 is the latest");
    PixelRectangle missed{};
    require(aged_changes.changes_since(1U, 3U, missed), "both changes are kept");
    require(missed == (PixelRectangle{4U, 0U, 12U, 8U}), "it missed frames 2 and 3");
    lease.abandon();
    require((*aged).try_acquire_write().held_generation() == 0U,
            "an abandoned write leaves its buffer holding no frame");

    // A buffer with no frame, a change no longer kept, or a held frame newer
    // than the latest: the whole frame is copied.
    PixelRectangle none{};
    require(!changes.changes_since(0U, 2U, none) && none.empty(), "a buffer holding no frame copies whole");
    require(!changes.changes_since(3U, 2U, none), "a held frame newer than the latest copies whole");
    PublishedChanges full;
    for (std::uint64_t generation = 1U; generation <= PublishedChanges::capacity + 2U; ++generation) {
        full.record(generation, first);
    }
    require(!full.changes_since(1U, PublishedChanges::capacity + 2U, none), "a change no longer kept copies whole");
    require(full.changes_since(PublishedChanges::capacity + 2U, PublishedChanges::capacity + 2U, none) &&
                none.empty(),
            "a current buffer copies nothing more");
}

class CountWake final {
public:
    explicit CountWake(std::atomic<int>& count) noexcept : count_(&count) {}
    void operator()() const { ++(*count_); }

private:
    std::atomic<int>* count_;
};

// A skipped grant: under inventory pacing the presenter's tick takes the
// newest grant and retires the older one, whose damage is in the region it
// composes; the producer was refused (WOULD_BLOCK) until the tick gave its
// buffers back, and the tick's wake says so.
void skipped_grants_fold_their_damage() {
    std::shared_ptr<LiveSurface> surface = LiveSurface::create(described(32U, 16U, LivePacing::inventory));
    require(static_cast<bool>(surface), "surface");
    std::atomic<int> wakes{};
    LiveSurfaceWakeConnection wake = (*surface).connect_presented_wake(CountWake(wakes));
    int presenter = 0;
    require(publish_one(*surface) == 1U, "frame 1");
    require(static_cast<bool>((*surface).acquire_for_presentation(&presenter)), "the first tick takes frame 1");
    require(publish_one(*surface, Rect{0.0, 0.0, 4.0, 4.0}) == 2U, "frame 2");
    require(publish_one(*surface, Rect{8.0, 8.0, 4.0, 4.0}) == 3U, "frame 3");
    const LiveSurfaceSnapshot held = (*surface).snapshot();
    require(held.granted_frames == 2U && held.free_buffers == 0U, "two grants and frame 1 hold every buffer");
    const std::uint64_t dropped = held.dropped_acquires;
    require(!(*surface).try_acquire_write(), "WOULD_BLOCK until the tick");
    require((*surface).snapshot().dropped_acquires == dropped + 1U, "the refusal is counted");

    const int wakes_before = wakes.load();
    const LiveSurfaceFrame shown = (*surface).acquire_for_presentation(&presenter);
    require(shown.generation() == 3U, "the tick takes the newest grant");
    require(shown.damage() == Rect(0.0, 0.0, 12.0, 12.0), "the skipped grant's damage is in the region");
    const LiveSurfaceSnapshot after = (*surface).snapshot();
    require(after.skipped_frames == 1U && after.granted_frames == 0U, "frame 2 skipped, nothing waits");
    require(wakes.load() == wakes_before + 1, "a tick that gives buffers back wakes the producer");
    require(static_cast<bool>((*surface).try_acquire_write()), "a buffer is free again");
    wake.disconnect();
}

// A reconfigure: new buffers hold no frame, so generations and buffer ages
// start again and a lease's held generation is 0 (the sub-surface clears
// its PublishedChanges with the whole frame it publishes then).
void reconfigure_restarts_buffer_age() {
    std::shared_ptr<LiveSurface> surface = LiveSurface::create(described(8U, 8U, LivePacing::inventory));
    require(static_cast<bool>(surface), "surface");
    static_cast<void>(publish_one(*surface));
    static_cast<void>(publish_one(*surface));
    require((*surface).reconfigure(described(12U, 8U, LivePacing::inventory, 2U)), "reconfigured");
    const LiveSurfaceSnapshot snapshot = (*surface).snapshot();
    require(snapshot.description.buffer_count == 2U && snapshot.free_buffers == 2U, "two new free buffers");
    LiveSurfaceWriteLease lease = (*surface).try_acquire_write();
    require(lease.held_generation() == 0U && lease.latest_generation() == 0U, "no frame yet in the new epoch");
    require(lease.publish() == 1U, "the new epoch's generations start at 1");
    PublishedChanges changes;
    changes.record(5U, PixelRectangle{0U, 0U, 2U, 2U});
    changes.clear();
    PixelRectangle missed{};
    require(!changes.changes_since(4U, 5U, missed), "a cleared history knows no change");
}

// Display pacing is unchanged: a newer publication replaces a frame the
// presenter has not taken (latest wins), so the producer is never refused
// by grants, and the pacer's frame time has no inventory lead.
void display_pacing_keeps_latest_wins() {
    std::shared_ptr<LiveSurface> surface = LiveSurface::create(described(8U, 8U, LivePacing::display));
    require(static_cast<bool>(surface), "surface");
    int presenter = 0;
    static_cast<void>(publish_one(*surface));
    static_cast<void>((*surface).acquire_for_presentation(&presenter));
    for (std::uint64_t frame = 2U; frame <= 6U; ++frame) {
        require(publish_one(*surface) == frame, "display pacing publishes over an untaken frame");
    }
    require((*surface).snapshot().skipped_frames == 4U, "each untaken frame is skipped at the next grant");
    require((*surface).snapshot().granted_frames == 1U, "only the newest waits");
}

// A slow producer, on a virtual clock of whole quarter refreshes: painting a
// frame costs one and a half refreshes. Display pacing paints the next frame
// only once the last was shown: a frame every two refreshes. Inventory pacing
// paints whenever a buffer is free: a frame every one and a half refreshes,
// so its rate holds at the paint rate instead of halving.
constexpr FrameInterval refresh = std::chrono::duration_cast<FrameInterval>(std::chrono::microseconds(16'667));
constexpr int steps_per_refresh = 4;
constexpr int paint_steps = 6;
constexpr int simulated_refreshes = 60;

std::uint64_t frames_shown(const LivePacing pacing) {
    std::shared_ptr<LiveSurface> surface = LiveSurface::create(described(8U, 8U, pacing));
    require(static_cast<bool>(surface), "surface");
    LiveSurfacePacer pacer(surface);
    const FrameTime start{std::chrono::seconds(10)};
    const FrameInterval step = refresh / steps_per_refresh;
    int presenter = 0;
    LiveSurfaceWriteLease painting;
    int paint_done = 0;
    std::uint64_t shown = 0U;
    std::uint64_t last_shown = 0U;
    for (int tick = 0; tick <= simulated_refreshes * steps_per_refresh; ++tick) {
        const FrameTime now = start + step * tick;
        // A paint that ends now publishes before a tick at the same time.
        if (painting && tick >= paint_done) static_cast<void>(painting.publish());
        if (!painting) {
            bool start_paint = true;
            if (pacing == LivePacing::display) {
                const LivePacingOutcome outcome = pacer.plan(now).outcome;
                start_paint = outcome == LivePacingOutcome::frame || outcome == LivePacingOutcome::deadline;
            }
            if (start_paint) {
                // Inventory: refused while no buffer is free (WOULD_BLOCK).
                painting = (*surface).try_acquire_write();
                paint_done = tick + paint_steps;
            }
        }
        if (tick % steps_per_refresh != 0) continue;
        const LiveSurfaceFrame frame = (*surface).acquire_for_presentation(&presenter);
        if (!frame) continue;
        if (frame.generation() != last_shown) {
            ++shown;
            last_shown = frame.generation();
        }
        LiveDisplayTiming timing;
        timing.refresh_period = refresh;
        timing.last_vblank = now;
        timing.source = LiveTimingSource::display_phased;
        (*surface).notify_presented(frame.generation(), timing);
    }
    return shown;
}

void slow_producer_keeps_its_rate() {
    const std::uint64_t display = frames_shown(LivePacing::display);
    const std::uint64_t inventory = frames_shown(LivePacing::inventory);
    const std::string counts = " (display " + std::to_string(display) + ", inventory " + std::to_string(inventory) +
                               " frames shown in " + std::to_string(simulated_refreshes) + " refreshes)";
    // Display: one frame per two refreshes. Inventory: two per three.
    require(display >= 28U && display <= 31U, "display pacing halves a slow producer's rate" + counts);
    require(inventory >= 38U && inventory <= 41U, "inventory pacing holds a slow producer at its paint rate" + counts);
}

} // namespace

int main() {
    try {
        slot_machine_follows_its_declaration();
        slot_table_hands_buffers_over();
        stale_buffers_report_their_age();
        skipped_grants_fold_their_damage();
        reconfigure_restarts_buffer_age();
        display_pacing_keeps_latest_wins();
        slow_producer_keeps_its_rate();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "gui_forms_live_surface_slots_tests: %s\n", error.what());
        return 1;
    }
    return 0;
}
