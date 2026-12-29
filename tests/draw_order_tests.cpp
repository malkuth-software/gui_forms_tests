// The kept draw order (the draw engine, D-2, D-2b): the window keeps one
// list of draw entries per plane, a cold row and a hot row per entry,
// rebuilt whole when the structure changes and rewritten over one subtree's
// range when that subtree moves. Over random trees of panels (some
// scrolling, some hidden, some with a content effect), and again after
// random changes, the control plane's list is held to a recursive walk of
// the same tree:
// - the same entries in the same order, each control at its window origin
//   and clipped by its ancestors' child viewports, each content effect
//   bracketed by a group whose ends name each other, each panel's overlay
//   (its scroll bars) an entry after its subtree that its entry names;
// - each entry's skip one past its subtree, and its box holding everything
//   its subtree can draw;
// - for random rectangles, the scan with the skips draws exactly the
//   entries a scan of every entry draws, in the same order.
// A move rewrites only the moved subtree's entries.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/surface_material/paint_group_effect/paint_group_effect.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/command_log_painter.hpp"

#include <array>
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

// A panel that shows the walk its child viewport (protected on Control).
class OrderPanel final : public Panel {
public:
    // Clipping, as the model walk clips each subtree to its parent's
    // viewport: a Windows Forms panel's default contain (VA decision 4)
    // would scale an overflowing subtree into view instead.
    // The control plane, chosen here: a Panel takes the backplane unless
    // an ancestor below the root draws in the control plane
    // (Panel::on_attached_to_window), so a tree of panels alone would list
    // every entry in the backplane and none where the walk reads.
    explicit OrderPanel(StableId stable_id) : Panel(std::move(stable_id)) {
        viewport_fit = ViewportFit{OverflowAnswer::clip};
        set_paint_plane(PaintPlane::control);
    }
    [[nodiscard]] Rect viewport() const noexcept { return child_viewport_rectangle(); }
};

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
    std::shared_ptr<OrderPanel> panel;
    std::size_t parent{};
    std::vector<std::size_t> children;
    bool attached{true};
    bool effect{};
    bool scrolls{};
};

// The model of the window's tree the walk reads. Owner: the test case.
struct Tree final {
    std::vector<Node> nodes;
};

// An entry the walk expects: the list entry's kind, where the control is
// drawn, its clip, the index of the group's other end (groups) or of its
// overlay's entry (a control) and the index one past its subtree (skip).
struct Expected final {
    detail::DrawEntryKind kind{detail::DrawEntryKind::control};
    double x{};
    double y{};
    Rect clip{};
    std::uint32_t other_end{detail::no_draw_entry};
    std::uint32_t skip{};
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
    node.panel = make_control<OrderPanel>(StableId("order.node." + std::to_string(index)));
    node.parent = parent;
    (*node.panel).set_requested_bounds(random_bounds(random));
    tree.nodes.push_back(node);
    (*tree.nodes[parent].panel).add_child(tree.nodes[index].panel);
    tree.nodes[parent].children.push_back(index);
    if (random.next(6U) == 0U) (*tree.nodes[index].panel).visible = false;
    if (random.next(8U) == 0U) set_effect(tree.nodes[index], true);
    if (random.next(5U) == 0U) {
        tree.nodes[index].scrolls = true;
        (*tree.nodes[index].panel).auto_scroll = true;
    }
    if (depth >= 4U) return;
    const std::uint32_t children = random.next(4U);
    for (std::uint32_t child = 0U; child < children; ++child) add_node(tree, random, index, depth + 1U);
}

Tree make_tree(Random& random) {
    Tree tree{};
    Node root{};
    root.panel = make_control<OrderPanel>(StableId("order.root"));
    root.parent = 0U;
    tree.nodes.push_back(root);
    const std::uint32_t children = random.next(5U) + 1U;
    for (std::uint32_t child = 0U; child < children; ++child) add_node(tree, random, 0U, 1U);
    return tree;
}

// The walk: appends `index`'s entries and its subtree's in drawing order.
// recursion-bound: the model tree's depth (5); stack 200 bytes per level
void walk(const Tree& tree, std::size_t index, Rect clip, std::vector<Expected>& expected) {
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
        begin = expected.size();
        expected.push_back(group);
    }
    const std::size_t own = expected.size();
    Expected entry{};
    entry.x = bounds.x;
    entry.y = bounds.y;
    entry.clip = clip;
    expected.push_back(entry);
    const Rect child_clip = Rect::intersection(clip, (*node.panel).rectangle_to_window((*node.panel).viewport()));
    for (const std::size_t child : node.children) walk(tree, child, child_clip, expected);
    // A panel's overlay (its scroll bars, Control::paints_overlay) after its
    // subtree, inside it; the control entry names it.
    Expected overlay{};
    overlay.kind = detail::DrawEntryKind::overlay;
    overlay.x = bounds.x;
    overlay.y = bounds.y;
    overlay.clip = clip;
    overlay.skip = static_cast<std::uint32_t>(expected.size() + 1U);
    expected[own].other_end = static_cast<std::uint32_t>(expected.size());
    expected.push_back(overlay);
    expected[own].skip = static_cast<std::uint32_t>(expected.size());
    if (node.effect) {
        Expected end{};
        end.kind = detail::DrawEntryKind::group_end;
        end.other_end = static_cast<std::uint32_t>(begin);
        end.skip = static_cast<std::uint32_t>(expected.size() + 1U);
        expected[begin].other_end = static_cast<std::uint32_t>(expected.size());
        expected.push_back(end);
        expected[begin].skip = static_cast<std::uint32_t>(expected.size());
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

Rect grown(Rect rectangle, double reach) {
    const Rect result{rectangle.x - reach, rectangle.y - reach, rectangle.width + 2.0 * reach,
                      rectangle.height + 2.0 * reach};
    return result;
}

// Whether a hot box holds `rectangle` (an empty rectangle is held by any).
bool box_holds(const detail::DrawHot& hot, Rect rectangle) {
    if (rectangle.empty()) return true;
    const bool holds = static_cast<double>(hot.left) <= rectangle.x &&
                       rectangle.right() <= static_cast<double>(hot.right) &&
                       static_cast<double>(hot.top) <= rectangle.y &&
                       rectangle.bottom() <= static_cast<double>(hot.bottom);
    return holds;
}

bool box_meets(const detail::DrawHot& hot, Rect region) {
    const bool meets = region.x < static_cast<double>(hot.right) && static_cast<double>(hot.left) < region.right() &&
                       region.y < static_cast<double>(hot.bottom) && static_cast<double>(hot.top) < region.bottom();
    return meets;
}

// The exact area entries [begin, end) can draw in: each control entry's
// visual bounds within its clip, a group's contents grown by its reach.
// recursion-bound: the list's group nesting (the model tree's depth, 5)
Rect exact_area(std::span<const detail::DrawEntry> cold, std::size_t begin, std::size_t end) {
    Rect area{};
    std::size_t index = begin;
    while (index < end) {
        const detail::DrawEntry& entry = cold[index];
        Rect piece{};
        if (entry.kind == detail::DrawEntryKind::group_begin) {
            // A group whose members draw nothing (clipped away) draws
            // nothing: its reach grows only what is drawn.
            const Rect inside = exact_area(cold, index + 1U, entry.other_end);
            if (!inside.empty()) piece = grown(inside, entry.reach);
            index = entry.other_end + 1U;
        } else {
            if (entry.kind == detail::DrawEntryKind::control || entry.kind == detail::DrawEntryKind::overlay) {
                piece = Rect::intersection(entry.clip, entry.visual);
            }
            ++index;
        }
        if (!piece.empty()) area = area.empty() ? piece : Rect::united(area, piece);
    }
    return area;
}

// The control entries a scan of `region` draws, in order. `skips` uses the
// hot rows' boxes and skips as the window's draw does; without, every entry
// is visited. A group is entered where the region grown by its reach meets
// its bounds within its clip.
std::vector<std::size_t> drawn_entries(std::span<const detail::DrawEntry> cold, std::span<const detail::DrawHot> hot,
                                       Rect region, bool skips) {
    std::vector<std::size_t> drawn{};
    std::array<Rect, 16U> regions{};
    std::size_t depth = 0U;
    regions[0] = region;
    std::size_t index = 0U;
    while (index < cold.size()) {
        const detail::DrawEntry& entry = cold[index];
        const Rect current = regions[depth];
        if (entry.kind == detail::DrawEntryKind::group_end) {
            if (depth > 0U) --depth;
            ++index;
            continue;
        }
        if (skips && !box_meets(hot[index], current)) {
            index = hot[index].skip;
            continue;
        }
        if (entry.kind == detail::DrawEntryKind::group_begin) {
            const Rect wider = grown(current, entry.reach);
            if (Rect::intersection(Rect::intersection(wider, entry.clip), entry.group_bounds).empty() ||
                depth + 1U >= regions.size()) {
                index = entry.other_end + 1U;
                continue;
            }
            ++depth;
            regions[depth] = wider;
            ++index;
            continue;
        }
        if (!Rect::intersection(Rect::intersection(current, entry.clip), entry.visual).empty()) drawn.push_back(index);
        ++index;
    }
    return drawn;
}

void paint(Window& window) {
    static_cast<void>(window.take_damage());
    gui_forms::test_support::CommandLogPainter painter{};
    const Size client = window.client_size();
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, client.width, client.height}));
}

void compare(Window& window, const Tree& tree, Random& random, std::string_view when) {
    paint(window);
    std::vector<Expected> expected{};
    walk(tree, 0U, unbounded_clip, expected);
    const std::span<const detail::DrawEntry> entries = window.draw_order(PaintPlane::control);
    const std::span<const detail::DrawHot> hot = window.draw_order_hot(PaintPlane::control);
    const std::string prefix = std::string(when) + ": ";
    if (entries.size() != expected.size() || hot.size() != expected.size()) {
        // The evidence for the next run: both lists' controls, named by
        // stable ID through their slots.
        std::cerr << "gui_forms_draw_order_tests: " << prefix << entries.size() << " entries, " << hot.size()
                  << " hot rows, " << expected.size() << " expected\n  list:";
        for (const detail::DrawEntry& entry : entries) {
            std::string name = "slot " + std::to_string(entry.slot_index);
            for (const Node& node : tree.nodes) {
                if ((*node.panel).surface_slot().index == entry.slot_index) {
                    name = std::string((*node.panel).stable_id().value());
                }
            }
            std::cerr << ' ' << static_cast<int>(entry.kind) << ':' << name;
        }
        std::cerr << "\n  walk:";
        for (const Node& node : tree.nodes) {
            if (!node.attached) continue;
            std::cerr << ' ' << (*node.panel).stable_id().value() << ((*node.panel).effectively_visible() ? "" : "(hidden)")
                      << (node.effect ? "(group)" : "");
        }
        std::cerr << '\n';
    }
    require(entries.size() == expected.size() && hot.size() == expected.size(),
            prefix + "the list holds the walk's entries");
    for (std::size_t index = 0U; index < entries.size(); ++index) {
        const detail::DrawEntry& entry = entries[index];
        const Expected& wanted = expected[index];
        const std::string at = prefix + "entry " + std::to_string(index) + ": ";
        require(entry.kind == wanted.kind && hot[index].kind == wanted.kind, at + "the walk's kind, in the walk's order");
        require(hot[index].skip == wanted.skip, at + "the skip is one past the subtree");
        if (entry.kind == detail::DrawEntryKind::group_end) {
            require(entry.other_end == wanted.other_end, at + "a group's end names its begin");
            continue;
        }
        require(near(entry.frame.origin.x, wanted.x) && near(entry.frame.origin.y, wanted.y),
                at + "drawn at the control's window origin");
        require(near(entry.frame.scale, 1.0), at + "at scale 1 where nothing contains");
        require(same_rect(entry.clip, wanted.clip), at + "clipped by its ancestors' child viewports");
        if (entry.kind == detail::DrawEntryKind::group_begin) {
            require(entry.other_end == wanted.other_end, at + "a group's begin names its end");
        }
        if (entry.kind == detail::DrawEntryKind::control) {
            require(entry.other_end == wanted.other_end, at + "a control entry names its overlay's entry");
        }
        const std::size_t end = entry.kind == detail::DrawEntryKind::group_begin ? entry.other_end + 1U : hot[index].skip;
        const Rect area = exact_area(entries, index, end);
        if (!box_holds(hot[index], area)) {
            // The evidence for the next run: the box, the area, and each
            // entry of the subtree (its kind, visual and clip).
            std::cerr << "gui_forms_draw_order_tests: " << at << "box {" << hot[index].left << ", " << hot[index].top
                      << ", " << hot[index].right << ", " << hot[index].bottom << "}, area {" << area.x << ", "
                      << area.y << ", " << area.right() << ", " << area.bottom() << "}\n";
            for (std::size_t inner = index; inner < end; ++inner) {
                const detail::DrawEntry& shown = entries[inner];
                std::cerr << "  " << inner << " kind " << static_cast<int>(shown.kind) << " skip " << hot[inner].skip
                          << " visual {" << shown.visual.x << ", " << shown.visual.y << ", " << shown.visual.width
                          << ", " << shown.visual.height << "} clip {" << shown.clip.x << ", " << shown.clip.y << ", "
                          << shown.clip.width << ", " << shown.clip.height << "} reach " << shown.reach << '\n';
            }
        }
        require(box_holds(hot[index], area), at + "the box holds what the subtree draws");
    }
    require(window.draw_order(PaintPlane::backplane).empty() && window.draw_order(PaintPlane::overlay).empty(),
            prefix + "panels draw in the control plane only");
    const Size client = window.client_size();
    for (std::size_t probe = 0U; probe < 8U; ++probe) {
        const Rect region{static_cast<double>(random.next(static_cast<std::uint32_t>(client.width))),
                          static_cast<double>(random.next(static_cast<std::uint32_t>(client.height))),
                          static_cast<double>(random.next(120U) + 1U), static_cast<double>(random.next(90U) + 1U)};
        require(drawn_entries(entries, hot, region, true) == drawn_entries(entries, hot, region, false),
                prefix + "the scan with skips draws what a scan of every entry draws, in order");
    }
}

// One random change the lists must follow: a shown bit, a placement, a
// content effect, a removal, an addition or a scroll.
void change(Tree& tree, Random& random) {
    const std::size_t index = random.next(static_cast<std::uint32_t>(tree.nodes.size() - 1U)) + 1U;
    Node& node = tree.nodes[index];
    if (!node.attached) return;
    const std::uint32_t kind = random.next(6U);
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
    } else if (kind == 4U) {
        add_node(tree, random, index, 4U);
    } else {
        Node& scroller = node.scrolls ? node : tree.nodes[node.parent];
        if (scroller.scrolls) {
            (*scroller.panel).auto_scroll_position = Point{0.0, static_cast<double>(random.next(60U))};
        }
    }
}

void test_random_trees() {
    Random random{};
    random.state = 20261203U;
    for (std::size_t round = 0U; round < 24U; ++round) {
        Tree tree = make_tree(random);
        Window window(tree.nodes[0].panel, Size{400.0, 300.0});
        compare(window, tree, random, "tree " + std::to_string(round));
        for (std::size_t step = 0U; step < 8U; ++step) {
            change(tree, random);
            compare(window, tree, random, "tree " + std::to_string(round) + " change " + std::to_string(step));
        }
    }
}

// A move rewrites the moved subtree's range, not the window's lists; a
// structural change builds whole (no entry rewritten).
void test_move_rewrites_its_subtree() {
    Tree tree{};
    Node root{};
    root.panel = make_control<OrderPanel>(StableId("order.move.root"));
    tree.nodes.push_back(root);
    Random random{};
    random.state = 7U;
    for (std::size_t child = 0U; child < 6U; ++child) add_node(tree, random, 0U, 3U);
    for (Node& node : tree.nodes) {
        if (node.panel != tree.nodes[0].panel) (*node.panel).visible = true;
    }
    Window window(tree.nodes[0].panel, Size{400.0, 300.0});
    compare(window, tree, random, "move: before");
    const std::size_t moved = tree.nodes[0].children[2];
    std::vector<Expected> subtree{};
    walk(tree, moved, unbounded_clip, subtree);
    (*tree.nodes[moved].panel).set_requested_bounds(Rect{30.0, 40.0, 90.0, 60.0});
    compare(window, tree, random, "move: after");
    require(window.frame_draw_counts().entries_rewritten == subtree.size(),
            "a move rewrites exactly its subtree's entries");
    std::vector<Expected> all{};
    walk(tree, 0U, unbounded_clip, all);
    require(subtree.size() < all.size(), "and not the window's");
    add_node(tree, random, 0U, 4U);
    compare(window, tree, random, "move: attach");
    require(window.frame_draw_counts().entries_rewritten == 0U, "an attach builds whole");
}

} // namespace

int main() {
    test_random_trees();
    test_move_rewrites_its_subtree();
    std::cout << "gui_forms_draw_order_tests: all tests passed\n";
    return EXIT_SUCCESS;
}
