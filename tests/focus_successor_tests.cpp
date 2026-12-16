// The focus successor (gui-study item 14, SurfaceRoot::focus_successor_
// proposed). Over random trees, each Tab stop in turn is focused and taken
// away by each of the four causes (disabled, hidden, detached, begins
// initialization), on itself or on its parent: nothing is raised inside
// the removal; at the settle that follows the event names the control and
// the proposal; focus lands on the next Tab stop in tab order, else the
// previous one, as an oracle walk of the tree says, and never on a dead,
// hidden, disabled or detached control; it stays with the window only when
// the scope has no candidate. A handler's choice is taken when it can take
// focus and ignored when it cannot; an open focus scope bounds the
// candidates.
#include "gui_forms/control.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/event/delegate/delegate.hpp"
#include "gui_forms/event/subscription_token/subscription_token.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

// A fixed-seed xorshift generator: the same trees on every host.
struct TreeRandom final {
    std::uint64_t state{};
    std::uint32_t below(std::uint32_t bound) {
        state ^= state << 13U;
        state ^= state >> 7U;
        state ^= state << 17U;
        const std::uint32_t value = static_cast<std::uint32_t>(state % bound);
        return value;
    }
};

// One random tree in its window. `nodes` holds every control below the
// root, in the order made.
struct RandomTree final {
    Control::Ptr root{};
    std::vector<Control::Ptr> nodes{};
    std::unique_ptr<Window> window{};
};

constexpr std::uint32_t maximum_depth = 3U;

// Recurses once per tree level: at most maximum_depth.
void grow(const Control::Ptr& parent, std::uint32_t depth, TreeRandom& random, std::vector<Control::Ptr>& nodes) {
    if (depth >= maximum_depth) {
        return;
    }
    const std::uint32_t least = depth == 0U ? 2U : 0U;
    const std::uint32_t count = least + random.below(4U);
    for (std::uint32_t index = 0U; index < count; ++index) {
        const std::string id = "succession.n" + std::to_string(nodes.size());
        const Control::Ptr child = make_control<Control>(StableId(id));
        (*child).focusable = random.below(10U) < 7U;
        (*child).tab_index = random.below(4U);
        // A laid-out area: traversal stops at nothing without one.
        (*child).set_requested_bounds(Rect{4.0, 4.0, 40.0, 24.0});
        (*parent).add_child(child);
        nodes.push_back(child);
        grow(child, depth + 1U, random, nodes);
    }
}

RandomTree make_tree(std::uint64_t seed) {
    RandomTree tree{};
    TreeRandom random{seed * 2654435761U + 1U};
    tree.root = make_control<Control>(StableId("succession.root"));
    grow(tree.root, 0U, random, tree.nodes);
    tree.window = std::make_unique<Window>(tree.root, Size{400.0, 300.0});
    (*tree.window).perform_layout();
    return tree;
}

bool tab_order_less(const Control::Ptr& left, const Control::Ptr& right) {
    return (*left).tab_index.read() < (*right).tab_index.read();
}

// The oracle's own walk: every control in tab order (children stably by
// tab_index, depth first).
void collect_tab_order(const Control::Ptr& control, std::vector<Control::Ptr>& order) {
    order.push_back(control);
    std::vector<Control::Ptr> children{};
    for (const Control::Ptr& child : (*control).children()) {
        children.push_back(child);
    }
    std::stable_sort(children.begin(), children.end(), tab_order_less);
    for (const Control::Ptr& child : children) {
        collect_tab_order(child, order);
    }
}

bool tab_stop_now(const Control::Ptr& control) {
    const bool stop = (*control).eligible_for_input() && (*control).focusable.read() && (*control).tab_stop.read();
    return stop;
}

bool inside(const Control::Ptr& subtree, const Control::Ptr& control) {
    const bool within = subtree == control || (*subtree).contains(*control);
    return within;
}

// The successor the handoff names for taking `removed` away, from the tree
// as it stands before: the first Tab stop after its subtree in tab order,
// else the last one before it, else none.
Control::Ptr expected_successor(const Control::Ptr& root, const Control::Ptr& removed) {
    std::vector<Control::Ptr> order{};
    collect_tab_order(root, order);
    std::size_t at = 0U;
    while (at < order.size() && order[at] != removed) {
        ++at;
    }
    require(at < order.size(), "the oracle finds the removed control");
    std::size_t after = at;
    while (after < order.size() && inside(removed, order[after])) {
        ++after;
    }
    for (std::size_t index = after; index < order.size(); ++index) {
        if (tab_stop_now(order[index])) {
            return order[index];
        }
    }
    for (std::size_t index = at; index > 0U; --index) {
        if (tab_stop_now(order[index - 1U])) {
            return order[index - 1U];
        }
    }
    return Control::Ptr{};
}

// Records each proposal, and optionally sets the successor.
struct SuccessionRecorder final {
    std::vector<FocusSuccession> seen{};
    Control::Ptr choose{};
    void on_proposed(FocusSuccession& succession) {
        seen.push_back(succession);
        if (choose) {
            succession.successor = choose;
        }
    }
};

SubscriptionToken record(Window& window, SuccessionRecorder& recorder) {
    SubscriptionToken token = window.focus_successor_proposed().subscribe(
        Delegate<FocusSuccession&>::bind<SuccessionRecorder, &SuccessionRecorder::on_proposed>(recorder));
    return token;
}

enum class RemovalCause : std::uint8_t {
    disabled,
    hidden,
    detached,
    initializing,
};

// Takes `target` away by `cause`. A detached control is returned so that
// it lives on outside the window, as a caller's would.
Control::Ptr remove_by(const Control::Ptr& target, RemovalCause cause) {
    switch (cause) {
    case RemovalCause::disabled:
        (*target).enabled = false;
        return Control::Ptr{};
    case RemovalCause::hidden:
        (*target).visible = false;
        return Control::Ptr{};
    case RemovalCause::detached: {
        const Control::Ptr parent = (*target).parent();
        Control::Ptr kept = (*parent).remove_child((*target).runtime_id());
        return kept;
    }
    case RemovalCause::initializing:
        (*target).begin_init();
        return Control::Ptr{};
    default:
        break;
    }
    require(false, "every removal cause is driven");
    return Control::Ptr{};
}

// Focus on `focused` is never on a control that cannot hold it.
void require_live_focus(Window& window, const Control::Ptr& focused, const Control::Ptr& removed) {
    require((*focused).is_alive() && (*focused).attached_surface_root() == &window,
            "focus lands on a live control in the window");
    require((*focused).effectively_visible() && (*focused).eligible_for_input() && (*focused).focusable.read(),
            "focus lands on a shown, enabled, focusable control");
    require(!inside(removed, focused), "focus never lands inside what was taken away");
}

void test_random_trees() {
    constexpr std::array<RemovalCause, 4> causes{RemovalCause::disabled, RemovalCause::hidden,
                                                 RemovalCause::detached, RemovalCause::initializing};
    std::uint64_t walks = 0U;
    for (std::uint64_t seed = 1U; seed <= 40U; ++seed) {
        const std::size_t node_count = make_tree(seed).nodes.size();
        for (std::size_t focus_index = 0U; focus_index < node_count; ++focus_index) {
            for (const RemovalCause cause : causes) {
                // The whole tree again, so each walk starts from the same state.
                RandomTree tree = make_tree(seed);
                Window& window = *tree.window;
                const Control::Ptr focus = tree.nodes[focus_index];
                if (!tab_stop_now(focus) || !window.request_focus(focus) || window.focused_control() != focus) {
                    continue;
                }
                // Odd seeds take the parent away, so whole subtrees go too.
                Control::Ptr target = focus;
                const Control::Ptr parent = (*focus).parent();
                if ((seed % 2U) == 1U && parent && parent != tree.root) {
                    target = parent;
                }
                const Control::Ptr expected = expected_successor(tree.root, target);
                SuccessionRecorder recorder{};
                const SubscriptionToken token = record(window, recorder);
                const Control::Ptr kept = remove_by(target, cause);
                require(!window.focused_control(), "the removal drops focus at once");
                require(recorder.seen.empty(), "nothing is raised inside the removal");
                window.perform_layout();
                require(recorder.seen.size() == 1U, "the settle proposes one successor");
                const FocusSuccession& proposal = recorder.seen.front();
                require(proposal.removed_id == (*focus).runtime_id() &&
                            proposal.removed_stable_id == std::string((*focus).stable_id().value()),
                        "the proposal names the control focus left");
                require(proposal.proposed == expected, "the proposal is the next Tab stop, else the previous one");
                const Control::Ptr focused = window.focused_control();
                require(focused == expected, "focus moves to the proposal");
                if (focused) {
                    require_live_focus(window, focused, target);
                } else {
                    for (const Control::Ptr& node : tree.nodes) {
                        require(inside(target, node) || !tab_stop_now(node),
                                "focus stays with the window only when no candidate is left");
                    }
                }
                if (cause == RemovalCause::initializing) {
                    (*target).end_init();
                }
                static_cast<void>(kept);
                ++walks;
            }
        }
    }
    require(walks > 200U, "the random trees cover many walks");
}

// Three fields in a row: a, b and c.
struct Row final {
    Control::Ptr root{make_control<Control>(StableId("succession.row"))};
    Control::Ptr a{make_control<Control>(StableId("succession.a"))};
    Control::Ptr b{make_control<Control>(StableId("succession.b"))};
    Control::Ptr c{make_control<Control>(StableId("succession.c"))};
    std::unique_ptr<Window> window{};

    Row() {
        double x = 4.0;
        for (const Control::Ptr& field : std::array<Control::Ptr, 3>{a, b, c}) {
            (*field).focusable = true;
            // A laid-out area: traversal stops at nothing without one.
            (*field).set_requested_bounds(Rect{x, 4.0, 80.0, 24.0});
            x += 90.0;
            (*root).add_child(field);
        }
        window = std::make_unique<Window>(root, Size{300.0, 100.0});
        (*window).perform_layout();
    }
};

void test_handler_choices() {
    {
        Row row{};
        SuccessionRecorder recorder{};
        recorder.choose = row.a;
        const SubscriptionToken token = record(*row.window, recorder);
        require((*row.window).request_focus(row.b), "b takes focus");
        (*row.b).enabled = false;
        (*row.window).perform_layout();
        require(recorder.seen.size() == 1U && recorder.seen.front().proposed == row.c,
                "the proposal after b is c");
        require((*row.window).focused_control() == row.a, "a live, focusable choice is taken");
    }
    {
        Row row{};
        SuccessionRecorder recorder{};
        recorder.choose = row.b;
        const SubscriptionToken token = record(*row.window, recorder);
        require((*row.window).request_focus(row.b), "b takes focus");
        (*row.b).visible = false;
        (*row.window).perform_layout();
        require((*row.window).focused_control() == row.c, "a choice that cannot take focus gives way to the proposal");
    }
    {
        Row row{};
        SuccessionRecorder recorder{};
        const SubscriptionToken token = record(*row.window, recorder);
        require((*row.window).request_focus(row.c), "c takes focus");
        (*row.c).enabled = false;
        require((*row.window).request_focus(row.a), "a takes focus before the settle");
        (*row.window).perform_layout();
        require(recorder.seen.empty() && (*row.window).focused_control() == row.a,
                "focus given elsewhere before the settle is kept, and nothing is proposed");
    }
    {
        Row row{};
        SuccessionRecorder recorder{};
        const SubscriptionToken token = record(*row.window, recorder);
        require((*row.window).request_focus(row.c), "c takes focus");
        (*row.c).enabled = false;
        (*row.b).enabled = false;
        (*row.window).perform_layout();
        require((*row.window).focused_control() == row.a, "the previous Tab stop is taken when none follows");
    }
}

void test_scope_bounds_candidates() {
    const Control::Ptr root = make_control<Control>(StableId("succession.scoped"));
    const Control::Ptr panel = make_control<Control>(StableId("succession.scoped.panel"));
    const Control::Ptr x = make_control<Control>(StableId("succession.scoped.x"));
    const Control::Ptr y = make_control<Control>(StableId("succession.scoped.y"));
    const Control::Ptr outside = make_control<Control>(StableId("succession.scoped.outside"));
    for (const Control::Ptr& field : std::array<Control::Ptr, 3>{x, y, outside}) {
        (*field).focusable = true;
        // A laid-out area: traversal stops at nothing without one.
        (*field).set_requested_bounds(Rect{4.0, 4.0, 80.0, 24.0});
    }
    (*panel).set_requested_bounds(Rect{0.0, 40.0, 200.0, 60.0});
    (*panel).add_child(x);
    (*panel).add_child(y);
    (*root).add_child(panel);
    (*root).add_child(outside);
    Window window(root, Size{300.0, 200.0});
    window.perform_layout();
    static_cast<void>(window.begin_focus_scope(panel, x));
    require(window.focused_control() == x, "the scope focuses x");
    (*x).enabled = false;
    window.perform_layout();
    require(window.focused_control() == y, "the successor comes from the scope");
    (*y).enabled = false;
    window.perform_layout();
    require(!window.focused_control(), "a scope with no candidate leaves focus with the window");
}

} // namespace

int main() {
    try {
        test_random_trees();
        test_handler_choices();
        test_scope_bounds_candidates();
        std::cout << "gui_forms_focus_successor_tests: all tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "gui_forms_focus_successor_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
