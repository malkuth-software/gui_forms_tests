// The tracker's index against a plain model (structure refactor, stage 1).
//
// Two windows and a pool of panels go through seeded random sequences of
// attach, detach, reparent within a window, move between the windows,
// dispose and paint marks, with a settle now and then. After every step the
// two segments are held to a model the test keeps itself:
// - a control is indexed exactly while its tree hangs from a window's root,
//   by the segment of that window, at the slot it reports, with its own
//   runtime identity;
// - a control's record has one address for the control's whole life, in
//   either window and between them;
// - every slot a control held before is stale: its segment answers null;
// - each segment's live count is the number of controls the model places
//   in its window;
// - a paint mark leaves the control's paint bit pending until the next
//   settle, and a settle leaves no bit pending.
// Everything is seeded: a failure prints the seed and the step.

#include "support/random_rules.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/tracker/record/record.hpp"
#include "gui_forms/tracker/segment/segment.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace gui_forms;
using gui_forms::test_support::Draw;
using detail::tracker::DirtyKind;
using detail::tracker::Record;
using detail::tracker::Segment;
using detail::tracker::Slot;

constexpr std::size_t no_node = std::numeric_limits<std::size_t>::max();
constexpr std::size_t window_count = 2U;
// Nodes 0 and 1 are the two windows' roots; the rest start loose.
constexpr std::size_t pool_size = 22U;
constexpr std::size_t steps_per_seed = 160U;
constexpr std::uint64_t seed_count = 40U;

void require(bool condition, const char* message, std::uint64_t seed, std::size_t step) {
    if (condition) return;
    std::cerr << "gui_forms_tracker_record_tests: " << message << " (seed " << seed << ", step " << step << ")\n";
    std::exit(1);
}

// A slot a control held, and the window whose segment gave it.
struct HeldSlot final {
    std::size_t window{};
    Slot slot{};
};

// The model of one control: its parent in the model's tree, whether it is
// disposed, the record address first seen for it, and every slot it held.
struct Node final {
    std::shared_ptr<Panel> control;
    std::size_t parent{no_node};
    bool disposed{};
    const Record* record{};
    std::vector<HeldSlot> held{};
};

struct World final {
    std::vector<Node> nodes{};
    std::array<std::unique_ptr<Window>, window_count> windows{};
};

// The window whose root the node's tree hangs from, or no_node. The walk
// is bounded by the pool size: the model's tree has no cycle.
std::size_t window_of(const World& world, std::size_t index) {
    if (world.nodes[index].disposed) return no_node;
    std::size_t current = index;
    for (std::size_t steps = 0U; steps <= world.nodes.size(); ++steps) {
        const std::size_t parent = world.nodes[current].parent;
        if (parent == no_node) break;
        current = parent;
    }
    if (current < window_count) return current;
    return no_node;
}

// Whether `candidate` is `ancestor` or below it in the model's tree.
bool within(const World& world, std::size_t candidate, std::size_t ancestor) {
    std::size_t current = candidate;
    for (std::size_t steps = 0U; steps <= world.nodes.size(); ++steps) {
        if (current == ancestor) return true;
        current = world.nodes[current].parent;
        if (current == no_node) return false;
    }
    return false;
}

bool has_children(const World& world, std::size_t index) {
    for (const Node& node : world.nodes) {
        if (node.parent == index) return true;
    }
    return false;
}

// A node drawn from those `accepts` admits; no_node when there is none.
template <typename Accepts>
std::size_t draw_node(const World& world, Draw& draw, const Accepts& accepts) {
    std::vector<std::size_t> candidates{};
    for (std::size_t index = 0U; index < world.nodes.size(); ++index) {
        if (accepts(world, index)) candidates.push_back(index);
    }
    if (candidates.empty()) return no_node;
    return candidates[draw.below(candidates.size())];
}

struct AttachedIn final {
    std::size_t window{};
    bool operator()(const World& world, std::size_t index) const {
        return window_of(world, index) == window;
    }
};

struct LooseTop final {
    bool operator()(const World& world, std::size_t index) const {
        const Node& node = world.nodes[index];
        return index >= window_count && !node.disposed && node.parent == no_node;
    }
};

struct AttachedChild final {
    bool operator()(const World& world, std::size_t index) const {
        return index >= window_count && world.nodes[index].parent != no_node && window_of(world, index) != no_node;
    }
};

struct AnyChild final {
    bool operator()(const World& world, std::size_t index) const {
        return index >= window_count && !world.nodes[index].disposed && world.nodes[index].parent != no_node;
    }
};

struct DisposableLeaf final {
    bool operator()(const World& world, std::size_t index) const {
        return index >= window_count && !world.nodes[index].disposed && !has_children(world, index);
    }
};

// A target in `window` that is not in `moved`'s subtree.
struct TargetOutside final {
    std::size_t window{};
    std::size_t moved{};
    bool operator()(const World& world, std::size_t index) const {
        return window_of(world, index) == window && !within(world, index, moved);
    }
};

const Segment& segment_of(const World& world, std::size_t window) {
    const Segment& segment = (*world.windows[window]).control_table();
    return segment;
}

void check_index(World& world, std::uint64_t seed, std::size_t step) {
    std::array<std::size_t, window_count> placed{};
    for (std::size_t index = 0U; index < world.nodes.size(); ++index) {
        Node& node = world.nodes[index];
        const std::size_t window = window_of(world, index);
        const Slot slot = (*node.control).surface_slot();
        if (window == no_node) {
            require(!slot.assigned(), "a control outside both windows holds a slot", seed, step);
        } else {
            ++placed[window];
            require(slot.assigned(), "an attached control holds no slot", seed, step);
            const Segment& segment = segment_of(world, window);
            const Record* const record = segment.record_at(slot);
            require(record != nullptr, "an attached control's slot reaches no record", seed, step);
            require(segment.runtime_id_at(slot) == (*node.control).runtime_id().value,
                    "an attached control's slot holds another identity", seed, step);
            require(segment.record_with_runtime_id((*node.control).runtime_id().value) == record,
                    "the runtime identity finds another record", seed, step);
            if (node.record == nullptr) node.record = record;
            require(record == node.record, "a control's record moved", seed, step);
            const std::size_t other = 1U - window;
            require(segment_of(world, other).record_at(slot) != record,
                    "the other window's segment indexes the record", seed, step);
            const bool known = !node.held.empty() && node.held.back().window == window && node.held.back().slot == slot;
            if (!known) node.held.push_back(HeldSlot{window, slot});
        }
        for (const HeldSlot& held : node.held) {
            if (held.window == window && held.slot == slot) continue;
            require(segment_of(world, held.window).record_at(held.slot) == nullptr,
                    "a slot a control held before is not stale", seed, step);
        }
    }
    for (std::size_t window = 0U; window < window_count; ++window) {
        require(segment_of(world, window).live_count() == placed[window],
                "a segment's live count differs from the model", seed, step);
    }
}

void settle(World& world, std::uint64_t seed, std::size_t step) {
    for (std::size_t window = 0U; window < window_count; ++window) {
        Window& shown = *world.windows[window];
        shown.perform_layout();
        static_cast<void>(shown.take_damage());
        const Segment& segment = shown.control_table();
        require(!segment.pending(DirtyKind::layout) && !segment.pending(DirtyKind::paint) &&
                    !segment.pending(DirtyKind::other) && !segment.pending(DirtyKind::subtree),
                "a settle leaves a bit pending", seed, step);
    }
}

void attach(World& world, Draw& draw) {
    const std::size_t moved = draw_node(world, draw, LooseTop{});
    const std::size_t window = draw.below(window_count);
    const std::size_t target = draw_node(world, draw, TargetOutside{window, moved == no_node ? 0U : moved});
    if (moved == no_node || target == no_node) return;
    (*world.nodes[target].control).add_child(world.nodes[moved].control);
    world.nodes[moved].parent = target;
}

void detach(World& world, Draw& draw) {
    const std::size_t moved = draw_node(world, draw, AnyChild{});
    if (moved == no_node) return;
    Node& node = world.nodes[moved];
    Control::Ptr removed = (*world.nodes[node.parent].control).remove_child((*node.control).runtime_id());
    static_cast<void>(removed);
    node.parent = no_node;
}

void reparent(World& world, Draw& draw) {
    const std::size_t moved = draw_node(world, draw, AttachedChild{});
    if (moved == no_node) return;
    const std::size_t window = window_of(world, moved);
    const std::size_t target = draw_node(world, draw, TargetOutside{window, moved});
    if (target == no_node) return;
    (*world.nodes[target].control).add_child(world.nodes[moved].control);
    world.nodes[moved].parent = target;
}

void move_between_windows(World& world, Draw& draw) {
    const std::size_t moved = draw_node(world, draw, AttachedChild{});
    if (moved == no_node) return;
    const std::size_t other = 1U - window_of(world, moved);
    const std::size_t target = draw_node(world, draw, AttachedIn{other});
    if (target == no_node) return;
    Node& node = world.nodes[moved];
    Control::Ptr removed = (*world.nodes[node.parent].control).remove_child((*node.control).runtime_id());
    node.parent = no_node;
    (*world.nodes[target].control).add_child(std::move(removed));
    node.parent = target;
}

void dispose_leaf(World& world, Draw& draw) {
    const std::size_t disposed = draw_node(world, draw, DisposableLeaf{});
    if (disposed == no_node) return;
    Node& node = world.nodes[disposed];
    (*node.control).dispose();
    node.disposed = true;
    node.parent = no_node;
}

void mark(World& world, Draw& draw, std::uint64_t seed, std::size_t step) {
    const std::size_t window = draw.below(window_count);
    const std::size_t marked = draw_node(world, draw, AttachedIn{window});
    if (marked == no_node) return;
    Node& node = world.nodes[marked];
    (*node.control).invalidate(Dirty::paint);
    const Segment& segment = segment_of(world, window);
    require(segment.pending((*node.control).surface_slot(), DirtyKind::paint),
            "a paint mark leaves no paint bit pending", seed, step);
}

void run_seed(std::uint64_t seed) {
    Draw draw(seed + 7000U);
    World world{};
    for (std::size_t index = 0U; index < pool_size; ++index) {
        Node node{};
        std::string name = "tracker.node";
        name += std::to_string(index);
        node.control = make_control<Panel>(StableId(name));
        (*node.control).set_bounds(Rect{0.0, 0.0, 40.0, 30.0});
        world.nodes.push_back(std::move(node));
    }
    for (std::size_t window = 0U; window < window_count; ++window) {
        world.windows[window] = std::make_unique<Window>(world.nodes[window].control, Size{320.0, 240.0});
    }
    check_index(world, seed, 0U);
    for (std::size_t step = 1U; step <= steps_per_seed; ++step) {
        const std::size_t choice = draw.below(10U);
        if (choice < 3U) {
            attach(world, draw);
        } else if (choice == 3U) {
            detach(world, draw);
        } else if (choice == 4U) {
            reparent(world, draw);
        } else if (choice == 5U) {
            move_between_windows(world, draw);
        } else if (choice == 6U) {
            dispose_leaf(world, draw);
        } else if (choice < 9U) {
            mark(world, draw, seed, step);
        } else {
            settle(world, seed, step);
        }
        check_index(world, seed, step);
    }
    // The windows end before the controls they hold (the nodes outlive
    // them in `world`, declared first).
    for (std::size_t window = 0U; window < window_count; ++window) world.windows[window].reset();
}

} // namespace

int main() {
    for (std::uint64_t seed = 1U; seed <= seed_count; ++seed) run_seed(seed);
    std::cout << "gui_forms_tracker_record_tests: " << seed_count << " seeds of " << steps_per_seed
              << " steps passed\n";
    return 0;
}
