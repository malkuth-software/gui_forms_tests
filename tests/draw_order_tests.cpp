// The kept draw order (the draw engine, D-2): the window keeps one list of
// draw entries per plane, rebuilt when the tree, a shown bit or a placement
// changes. Over random trees of panels, and again after random changes, the
// control plane's list is held to a recursive walk of the same tree: the
// same entries in the same order, each control at its window origin and
// clipped by its ancestors' bounds, each content effect bracketed by a
// group's begin and end, and each entry's cover the last control entry at
// or before it outside every group.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/surface_material/paint_group_effect/paint_group_effect.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/command_log_painter.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_draw_order_tests: " << message << '\n';
    std::exit(1);
}

// A fixed-seed linear congruential generator, so every run builds the same
// trees. Owner: the test case that made it.
struct Random final {
    std::uint64_t state{};

    std::uint32_t next(std::uint32_t bound) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        const std::uint32_t high = static_cast<std::uint32_t>(state >> 33U);
        const std::uint32_t result = high % bound;
        return result;
    }
};

// One panel of the model tree and the indices of its children in drawing
// order. Owner: Tree::nodes; `attached` is false once the panel is removed.
struct Node final {
    std::shared_ptr<Panel> panel;
    std::size_t parent{};
    std::vector<std::size_t> children;
    bool attached{true};
    bool effect{};
};

// The model of the window's tree the walk reads. Owner: the test case.
struct Tree final {
    std::vector<Node> nodes;
};

// An entry the walk expects: the list entry's kind, where the control is
// drawn and its clip, the index of the group's other end (groups) and the
// expected cover.
struct Expected final {
    detail::DrawEntryKind kind{detail::DrawEntryKind::control};
    double x{};
    double y{};
    Rect clip{};
    std::uint32_t other_end{detail::no_draw_entry};
    std::uint32_t cover{detail::no_draw_entry};
};

constexpr Rect unbounded_clip{-1.0e9, -1.0e9, 2.0e9, 2.0e9};

Rect random_bounds(Random& random) {
    // Some children reach past their parent, so the clip is exercised.
    const Rect bounds{static_cast<double>(random.next(160U)) - 20.0, static_cast<double>(random.next(120U)) - 20.0,
                      static_cast<double>(random.next(140U) + 10U), static_cast<double>(random.next(100U) + 10U)};
    return bounds;
}

void set_effect(Node& node, bool effect) {
    node.effect = effect;
    if (!effect) {
        (*node.panel).set_content_effect(std::shared_ptr<const PaintGroupEffect>{});
        return;
    }
    PaintGroupEffect blur{};
    blur.blur = 2.0;
    (*node.panel).set_content_effect(std::make_shared<const PaintGroupEffect>(blur));
}

void add_node(Tree& tree, Random& random, std::size_t parent, std::size_t depth) {
    const std::size_t index = tree.nodes.size();
    Node node{};
    node.panel = make_control<Panel>(StableId("order.node." + std::to_string(index)));
    node.parent = parent;
    (*node.panel).set_requested_bounds(random_bounds(random));
    tree.nodes.push_back(node);
    (*tree.nodes[parent].panel).add_child(tree.nodes[index].panel);
    tree.nodes[parent].children.push_back(index);
    if (random.next(6U) == 0U) (*tree.nodes[index].panel).visible = false;
    if (random.next(8U) == 0U) set_effect(tree.nodes[index], true);
    if (depth >= 4U) return;
    const std::uint32_t children = random.next(4U);
    for (std::uint32_t child = 0U; child < children; ++child) add_node(tree, random, index, depth + 1U);
}

Tree make_tree(Random& random) {
    Tree tree{};
    Node root{};
    root.panel = make_control<Panel>(StableId("order.root"));
    root.parent = 0U;
    tree.nodes.push_back(root);
    const std::uint32_t children = random.next(5U) + 1U;
    for (std::uint32_t child = 0U; child < children; ++child) add_node(tree, random, 0U, 1U);
    return tree;
}

// The walk: appends `index`'s entries and its subtree's in drawing order.
// `open_groups` counts the groups open around the current entry; `cover` is
// the last control entry outside every group.
void walk(const Tree& tree, std::size_t index, Rect clip, std::vector<Expected>& expected, std::size_t& open_groups,
          std::uint32_t& cover) {
    const Node& node = tree.nodes[index];
    if (!(*node.panel).effectively_visible()) return;
    const Rect bounds = (*node.panel).absolute_bounds();
    std::size_t begin = 0U;
    if (node.effect) {
        Expected group{};
        group.kind = detail::DrawEntryKind::group_begin;
        group.x = bounds.x;
        group.y = bounds.y;
        group.clip = clip;
        group.cover = cover;
        begin = expected.size();
        expected.push_back(group);
        ++open_groups;
    }
    Expected entry{};
    entry.x = bounds.x;
    entry.y = bounds.y;
    entry.clip = clip;
    if (open_groups == 0U) cover = static_cast<std::uint32_t>(expected.size());
    entry.cover = cover;
    expected.push_back(entry);
    const Rect child_clip = Rect::intersection(clip, bounds);
    for (const std::size_t child : node.children) walk(tree, child, child_clip, expected, open_groups, cover);
    if (node.effect) {
        --open_groups;
        Expected end{};
        end.kind = detail::DrawEntryKind::group_end;
        end.other_end = static_cast<std::uint32_t>(begin);
        end.cover = cover;
        expected[begin].other_end = static_cast<std::uint32_t>(expected.size());
        expected.push_back(end);
    }
}

bool near(double left, double right) {
    const bool result = std::fabs(left - right) <= 1.0e-9;
    return result;
}

bool same_rect(Rect left, Rect right) {
    const bool result = near(left.x, right.x) && near(left.y, right.y) && near(left.width, right.width) &&
                        near(left.height, right.height);
    return result;
}

void paint(Window& window) {
    static_cast<void>(window.take_damage());
    gui_forms::test_support::CommandLogPainter painter{};
    const Size client = window.client_size();
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, client.width, client.height}));
}

void compare(Window& window, const Tree& tree, std::string_view when) {
    paint(window);
    std::vector<Expected> expected{};
    std::size_t open_groups = 0U;
    std::uint32_t cover = detail::no_draw_entry;
    walk(tree, 0U, unbounded_clip, expected, open_groups, cover);
    const std::span<const detail::DrawEntry> entries = window.draw_order(PaintPlane::control);
    const std::string prefix = std::string(when) + ": ";
    require(entries.size() == expected.size(), prefix + "the list holds the walk's entries");
    for (std::size_t index = 0U; index < entries.size(); ++index) {
        const detail::DrawEntry& entry = entries[index];
        const Expected& wanted = expected[index];
        const std::string at = prefix + "entry " + std::to_string(index) + ": ";
        require(entry.kind == wanted.kind, at + "the walk's kind, in the walk's order");
        require(entry.cover == wanted.cover, at + "the cover is the last control entry outside every group");
        if (entry.kind == detail::DrawEntryKind::group_end) {
            require(entry.other_end == wanted.other_end, at + "a group's end names its begin");
            continue;
        }
        require(near(entry.frame.origin.x, wanted.x) && near(entry.frame.origin.y, wanted.y),
                at + "drawn at the control's window origin");
        require(near(entry.frame.scale, 1.0), at + "at scale 1 where nothing contains");
        require(same_rect(entry.clip, wanted.clip), at + "clipped by its ancestors' bounds");
        if (entry.kind == detail::DrawEntryKind::group_begin) {
            require(entry.other_end == wanted.other_end, at + "a group's begin names its end");
            require(!entry.cover_capable, at + "a group's begin is no cover");
        }
    }
    require(window.draw_order(PaintPlane::backplane).empty() && window.draw_order(PaintPlane::overlay).empty(),
            prefix + "panels draw in the control plane only");
}

// One random change the lists must follow: a shown bit, a placement, a
// content effect, a removal or an addition.
void change(Tree& tree, Random& random) {
    const std::size_t index = random.next(static_cast<std::uint32_t>(tree.nodes.size() - 1U)) + 1U;
    Node& node = tree.nodes[index];
    if (!node.attached) return;
    const std::uint32_t kind = random.next(5U);
    if (kind == 0U) {
        (*node.panel).visible = !(*node.panel).visible.read();
    } else if (kind == 1U) {
        (*node.panel).set_requested_bounds(random_bounds(random));
    } else if (kind == 2U) {
        set_effect(node, !node.effect);
    } else if (kind == 3U) {
        Node& parent = tree.nodes[node.parent];
        static_cast<void>((*parent.panel).remove_child((*node.panel).runtime_id()));
        std::vector<std::size_t> kept{};
        for (const std::size_t child : parent.children) {
            if (child != index) kept.push_back(child);
        }
        parent.children = kept;
        node.attached = false;
    } else {
        add_node(tree, random, index, 4U);
    }
}

void test_random_trees() {
    Random random{};
    random.state = 20261203U;
    for (std::size_t round = 0U; round < 24U; ++round) {
        Tree tree = make_tree(random);
        Window window(tree.nodes[0].panel, Size{400.0, 300.0});
        compare(window, tree, "tree " + std::to_string(round));
        for (std::size_t step = 0U; step < 6U; ++step) {
            change(tree, random);
            compare(window, tree, "tree " + std::to_string(round) + " change " + std::to_string(step));
        }
    }
}

} // namespace

int main() {
    test_random_trees();
    std::cout << "gui_forms_draw_order_tests: all tests passed\n";
    return EXIT_SUCCESS;
}
