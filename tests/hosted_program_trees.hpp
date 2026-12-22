#pragma once

// The semantic trees the frame program tests publish from a program
// (tests/hosted_program_child.cpp) and expect stitched in the frame
// (tests/hosted_program_semantics_tests.cpp): the same seed builds the same tree in
// both processes. Built and compared without recursion.

#include "gui_forms/semantics/types/semantic_types.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace hosted_program_trees {

// The program's runtime IDs: real (not virtual) and distinct per node.
inline constexpr std::uint64_t first_runtime_id = 1000U;

inline std::uint32_t next_random(std::uint32_t& state) {
    state ^= state << 13U;
    state ^= state >> 17U;
    state ^= state << 5U;
    return state;
}

// A tree of 1 to `most` nodes (seed 0: an empty tree), at most `depth`
// levels, every node a control's node that offers press and focus, with
// distinct stable IDs ("n<index>"), bounds inside 200 by 150 and a role and
// name from the seed. `chains` hangs half the nodes under the node before
// them, so the tree reaches its depth.
inline gui_forms::SemanticSnapshot sample_tree(std::uint32_t seed, std::size_t most = 300U, std::size_t depth = 12U,
                                               bool chains = false) {
    using namespace gui_forms;
    SemanticSnapshot snapshot{};
    snapshot.generation = seed;
    if (seed == 0U) {
        return snapshot;
    }
    std::uint32_t state = seed * 2654435761U | 1U;
    const std::size_t count = 1U + static_cast<std::size_t>(next_random(state) % most);
    static constexpr SemanticRole roles[] = {SemanticRole::button,   SemanticRole::group,     SemanticRole::static_text,
                                             SemanticRole::text_box, SemanticRole::list_item, SemanticRole::pane};
    std::vector<SemanticNode> flat(count);
    std::vector<std::size_t> parent(count, count);
    std::vector<std::size_t> level(count, 1U);
    for (std::size_t index = 0U; index < count; ++index) {
        SemanticNode& node = flat[index];
        node.runtime_id = first_runtime_id + index;
        node.stable_id = "n" + std::to_string(index);
        node.role = roles[next_random(state) % (sizeof(roles) / sizeof(roles[0]))];
        node.name = "node " + std::to_string(seed) + "." + std::to_string(index);
        // One draw per statement, so both processes draw the same numbers.
        const double x = static_cast<double>(next_random(state) % 180U);
        const double y = static_cast<double>(next_random(state) % 130U);
        const double width = static_cast<double>(1U + next_random(state) % 20U);
        const double height = static_cast<double>(1U + next_random(state) % 20U);
        node.bounds = Rect{x, y, width, height};
        node.states = SemanticState::enabled | SemanticState::visible | SemanticState::focusable;
        node.actions = {SemanticAction::press, SemanticAction::focus};
        // A root one time in eight, otherwise under an earlier node with
        // room below it.
        if (index != 0U && next_random(state) % 8U != 0U) {
            const bool chained = chains && next_random(state) % 2U == 0U;
            const std::size_t candidate = chained ? index - 1U : static_cast<std::size_t>(next_random(state) % index);
            if (level[candidate] < depth) {
                parent[index] = candidate;
                level[index] = level[candidate] + 1U;
            }
        }
    }
    // Children have larger indices than their parents: assembled from the
    // last node back, each is complete when it moves into its parent, and
    // inserting at the front keeps the order.
    std::vector<SemanticNode> roots{};
    for (std::size_t back = count; back > 0U; --back) {
        const std::size_t index = back - 1U;
        if (parent[index] == count) {
            roots.insert(roots.begin(), std::move(flat[index]));
        } else {
            std::vector<SemanticNode>& siblings = flat[parent[index]].children;
            siblings.insert(siblings.begin(), std::move(flat[index]));
        }
    }
    snapshot.roots = std::move(roots);
    snapshot.node_count = count;
    return snapshot;
}

// The document tree the program publishes for `seed`: odd seeds chain
// down to 40 levels (deeper than a window publishes virtual children, within
// what the wire carries), even seeds stay within 12.
inline gui_forms::SemanticSnapshot published_tree(std::uint32_t seed) {
    const bool deep = seed % 2U == 1U;
    gui_forms::SemanticSnapshot snapshot = sample_tree(seed, 300U, deep ? 40U : 12U, deep);
    return snapshot;
}

// The nodes of `roots`, depth first in publication order.
inline std::vector<const gui_forms::SemanticNode*> flatten(const std::vector<gui_forms::SemanticNode>& roots) {
    using namespace gui_forms;
    std::vector<const SemanticNode*> order{};
    std::vector<std::pair<const std::vector<SemanticNode>*, std::size_t>> stack{};
    stack.emplace_back(&roots, 0U);
    while (!stack.empty()) {
        std::pair<const std::vector<SemanticNode>*, std::size_t>& top = stack.back();
        if (top.second == (*top.first).size()) {
            stack.pop_back();
            continue;
        }
        const SemanticNode& node = (*top.first)[top.second];
        ++top.second;
        order.push_back(&node);
        // `top` is not used after the push.
        stack.emplace_back(&node.children, 0U);
    }
    return order;
}

// The deepest level of `roots` (1 for roots without children, 0 for none).
inline std::size_t depth_of(const std::vector<gui_forms::SemanticNode>& roots) {
    using namespace gui_forms;
    std::size_t deepest = 0U;
    std::vector<std::pair<const std::vector<SemanticNode>*, std::size_t>> stack{};
    stack.emplace_back(&roots, 0U);
    while (!stack.empty()) {
        std::pair<const std::vector<SemanticNode>*, std::size_t>& top = stack.back();
        if (top.second == (*top.first).size()) {
            stack.pop_back();
            continue;
        }
        const SemanticNode& node = (*top.first)[top.second];
        ++top.second;
        deepest = stack.size() > deepest ? stack.size() : deepest;
        stack.emplace_back(&node.children, 0U);
    }
    return deepest;
}

} // namespace hosted_program_trees
