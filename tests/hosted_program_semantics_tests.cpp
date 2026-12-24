// Frame programs, stage 2 (docs/user/frame-programs.md): what a hosted
// program asks of its frame and shows through it. The tests hunt classes,
// not single faults:
//
//   - the stage's records (requests, answers, published state, semantic
//     trees and actions, menus, routed calls and replies): every record
//     round-trips, every truncation and extension is refused, noise and
//     flipped bytes never decode into a record out of range, a tree over
//     the depth or node limits is refused on both sides, and a menu whose
//     parents do not come first (a cycle, a self parent, a forward parent)
//     or that repeats an id is refused;
//   - stitched-tree parity: for every tree a program publishes, of every
//     shape the seeds give, the frame's stitched nodes are the program's,
//     in order, with the document's prefix and offset, for the document
//     and for a popup; a tree deeper than the virtual depth bound is cut
//     there with each cut node counting what it left out, so every node is
//     shown or counted; an action on a stitched node reaches the program's
//     node and nothing else;
//   - no request outlives its reason: every outstanding request is revoked
//     (and answered `revoked` to the program) when the document loses the
//     focus, when it is ended and when its program crashes; an answer
//     reaches the program once, and a second answer or an answer after the
//     revocation is refused;
//   - the program's main menu is the document's menu strip, item for item,
//     and choosing an item runs it in the program; its unsaved mark and
//     cursor are the document's.
//
// gui_forms_hosted_program_child (tests/hosted_program_child.cpp) is the
// program in its modes.

#include "gui_forms/components/context_menu/context_menu.hpp"
#include "gui_forms/content/hosted/hosted_program_wire.hpp"
#include "gui_forms/controls/menu_strip.hpp"
#include "gui_forms/event/subscription_token/subscription_token.hpp"
#include "hosted_program_frame.hpp"
#include "hosted_program_trees.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace gui_forms;
using namespace hosted_program_frame;

// -- the stage's records ---------------------------------------------------------

struct DecodeOutcome final {
    bool decoded{};
    bool in_range{true};
};

bool utf8_bounded(const std::string& text, std::size_t limit) {
    return text.size() <= limit;
}

DecodeOutcome decode_request(std::span<const std::byte> payload) {
    HostedRequestRecord record{};
    DecodeOutcome outcome{};
    outcome.decoded = decode_hosted_request(payload, record);
    if (outcome.decoded) {
        outcome.in_range = record.request != 0U && record.layer != 0U &&
                           static_cast<std::uint32_t>(record.kind) < hosted_request_kind_count &&
                           utf8_bounded(record.text, maximum_hosted_request_text_bytes) &&
                           utf8_bounded(record.title, maximum_hosted_request_line_bytes) &&
                           record.filters.size() <= maximum_hosted_request_filters;
    }
    return outcome;
}

DecodeOutcome decode_answer(std::span<const std::byte> payload) {
    HostedAnswerRecord record{};
    DecodeOutcome outcome{};
    outcome.decoded = decode_hosted_answer(payload, record);
    if (outcome.decoded) {
        outcome.in_range = record.request != 0U &&
                           static_cast<std::uint32_t>(record.outcome) <=
                               static_cast<std::uint32_t>(HostedAnswerOutcome::revoked) &&
                           record.paths.size() <= maximum_hosted_answer_paths;
    }
    return outcome;
}

DecodeOutcome decode_published(std::span<const std::byte> payload) {
    HostedPublishedRecord record{};
    DecodeOutcome outcome{};
    outcome.decoded = decode_hosted_published(payload, record);
    if (outcome.decoded) {
        outcome.in_range = record.caret_width >= 0.0 && record.caret_height >= 0.0;
    }
    return outcome;
}

// Every node of a decoded tree within the limits, counted and measured
// without recursion.
bool tree_in_range(const SemanticSnapshot& snapshot) {
    const std::vector<const SemanticNode*> nodes = hosted_program_trees::flatten(snapshot.roots);
    if (nodes.size() > maximum_hosted_semantic_nodes || nodes.size() != snapshot.node_count) {
        return false;
    }
    for (const SemanticNode* node : nodes) {
        if (static_cast<std::uint32_t>((*node).role) >= static_cast<std::uint32_t>(SemanticRole::count) ||
            (*node).actions.size() > maximum_hosted_semantic_actions ||
            (*node).name.size() > maximum_hosted_semantic_text_bytes) {
            return false;
        }
        for (const SemanticAction action : (*node).actions) {
            if (static_cast<std::uint32_t>(action) >= static_cast<std::uint32_t>(SemanticAction::count)) {
                return false;
            }
        }
    }
    return true;
}

DecodeOutcome decode_tree(std::span<const std::byte> payload) {
    std::uint32_t layer = 0U;
    SemanticSnapshot snapshot{};
    DecodeOutcome outcome{};
    outcome.decoded = decode_hosted_semantic_tree(payload, layer, snapshot);
    if (outcome.decoded) {
        outcome.in_range = layer != 0U && tree_in_range(snapshot);
    }
    return outcome;
}

DecodeOutcome decode_action(std::span<const std::byte> payload) {
    HostedSemanticActionRecord record{};
    DecodeOutcome outcome{};
    outcome.decoded = decode_hosted_semantic_action(payload, record);
    if (outcome.decoded) {
        const bool named = record.layer == 0U ? !record.virtual_child.empty() : record.control != 0U;
        outcome.in_range =
            named && static_cast<std::uint32_t>(record.action) < static_cast<std::uint32_t>(SemanticAction::count);
    }
    return outcome;
}

// A decoded menu's parents all come before their children.
bool menu_in_range(const HostedMenuRecord& menu) {
    if (menu.items.size() > maximum_hosted_menu_items) {
        return false;
    }
    std::vector<std::string> seen{};
    for (const HostedMenuItemRecord& item : menu.items) {
        if (item.id.empty() || std::find(seen.begin(), seen.end(), item.id) != seen.end()) {
            return false;
        }
        if (!item.parent.empty() && std::find(seen.begin(), seen.end(), item.parent) == seen.end()) {
            return false;
        }
        if (item.kind > static_cast<std::uint32_t>(MenuItemKind::submenu)) {
            return false;
        }
        seen.push_back(item.id);
    }
    return true;
}

DecodeOutcome decode_menu(std::span<const std::byte> payload) {
    HostedMenuRecord record{};
    DecodeOutcome outcome{};
    outcome.decoded = decode_hosted_menu(payload, record);
    if (outcome.decoded) {
        outcome.in_range = menu_in_range(record);
    }
    return outcome;
}

DecodeOutcome decode_call(std::span<const std::byte> payload) {
    HostedAutomationCallRecord record{};
    DecodeOutcome outcome{};
    outcome.decoded = decode_hosted_automation_call(payload, record);
    if (outcome.decoded) {
        outcome.in_range = record.call != 0U && !record.tool.empty() &&
                           record.tool.size() <= maximum_hosted_tool_name_bytes &&
                           record.path.size() <= maximum_hosted_call_path_bytes;
    }
    return outcome;
}

DecodeOutcome decode_reply(std::span<const std::byte> payload) {
    HostedAutomationReplyRecord record{};
    DecodeOutcome outcome{};
    outcome.decoded = decode_hosted_automation_reply(payload, record);
    if (outcome.decoded) {
        outcome.in_range = record.call != 0U && record.images.size() <= maximum_hosted_reply_images;
    }
    return outcome;
}

using Decoder = DecodeOutcome (*)(std::span<const std::byte>);

struct ValidPayload final {
    const char* name{};
    Decoder decode{};
    std::vector<std::byte> payload{};
};

std::vector<ValidPayload> valid_payloads() {
    std::vector<ValidPayload> cases{};
    std::vector<std::byte> payload{};
    HostedRequestRecord request{};
    request.request = 4U;
    request.layer = 1U;
    request.kind = HostedRequestKind::save_file;
    request.title = "Save \xE2\x9C\x93";
    request.text = "/tmp";
    request.name = "a.txt";
    request.filters = {"Text\ttxt", "All\t*"};
    encode_hosted_request(payload, request);
    cases.push_back(ValidPayload{"request", &decode_request, payload});
    HostedAnswerRecord answer{};
    answer.request = 4U;
    answer.outcome = HostedAnswerOutcome::accepted;
    answer.paths = {"/tmp/a.txt"};
    encode_hosted_answer(payload, answer);
    cases.push_back(ValidPayload{"answer", &decode_answer, payload});
    HostedPublishedRecord published{};
    published.cursor = 2U;
    published.caret_x = 4.0;
    published.caret_height = 12.0;
    published.editing = true;
    published.unsaved = true;
    encode_hosted_published(payload, published);
    cases.push_back(ValidPayload{"published", &decode_published, payload});
    encode_hosted_semantic_tree(payload, 1U, hosted_program_trees::sample_tree(3U, 12U, 4U));
    cases.push_back(ValidPayload{"semantic tree", &decode_tree, payload});
    HostedSemanticActionRecord action{};
    action.layer = 2U;
    action.control = 1001U;
    action.virtual_child = "row3";
    action.action = SemanticAction::select;
    action.value = "x";
    encode_hosted_semantic_action(payload, action);
    cases.push_back(ValidPayload{"semantic action", &decode_action, payload});
    HostedMenuRecord menu{};
    menu.items.push_back(HostedMenuItemRecord{"file", "", 4U, "File", "", true, false});
    menu.items.push_back(HostedMenuItemRecord{"file.open", "file", 0U, "Open", "Ctrl+O", true, true});
    encode_hosted_menu(payload, menu);
    cases.push_back(ValidPayload{"menu", &decode_menu, payload});
    HostedAutomationCallRecord call{};
    call.call = 9U;
    call.tool = "press";
    call.path = "main.ok";
    call.arguments_json = "{\"id\":\"ok\"}";
    encode_hosted_automation_call(payload, call);
    cases.push_back(ValidPayload{"automation call", &decode_call, payload});
    HostedAutomationReplyRecord reply{};
    reply.call = 9U;
    reply.succeeded = true;
    reply.text = "pressed";
    reply.images.push_back(HostedReplyImage{"image/png", std::vector<std::byte>(5U, std::byte{7})});
    encode_hosted_automation_reply(payload, reply);
    cases.push_back(ValidPayload{"automation reply", &decode_reply, payload});
    return cases;
}

void stage_records_round_trip() {
    std::vector<std::byte> payload{};
    const SemanticSnapshot tree = hosted_program_trees::sample_tree(7U);
    encode_hosted_semantic_tree(payload, 3U, tree);
    std::uint32_t layer = 0U;
    SemanticSnapshot back{};
    require(decode_hosted_semantic_tree(payload, layer, back) && layer == 3U, "a semantic tree survives the wire");
    const std::vector<const SemanticNode*> sent = hosted_program_trees::flatten(tree.roots);
    const std::vector<const SemanticNode*> received = hosted_program_trees::flatten(back.roots);
    require(sent.size() == received.size(), "every node of the tree arrives");
    for (std::size_t index = 0U; index < sent.size(); ++index) {
        const SemanticNode& a = *sent[index];
        const SemanticNode& b = *received[index];
        require(a.runtime_id == b.runtime_id && a.stable_id == b.stable_id && a.role == b.role && a.name == b.name &&
                    a.bounds == b.bounds && a.states == b.states && a.actions == b.actions &&
                    a.children.size() == b.children.size(),
                "each node arrives as it was sent, in its place");
    }
    HostedMenuRecord menu{};
    menu.items.push_back(HostedMenuItemRecord{"edit", "", 4U, "Edit", "", true, false});
    menu.items.push_back(HostedMenuItemRecord{"edit.undo", "edit", 0U, "Undo", "Ctrl+Z", false, false});
    encode_hosted_menu(payload, menu);
    HostedMenuRecord menu_back{};
    require(decode_hosted_menu(payload, menu_back) && menu_back.items.size() == 2U &&
                menu_back.items[1].parent == "edit" && menu_back.items[1].shortcut == "Ctrl+Z" &&
                !menu_back.items[1].enabled,
            "a menu survives the wire");
}

void every_stage_record_refuses_truncation_and_noise() {
    const std::vector<ValidPayload> cases = valid_payloads();
    for (const ValidPayload& entry : cases) {
        require((*entry.decode)(entry.payload).decoded, entry.name);
        for (std::size_t length = 0U; length < entry.payload.size(); ++length) {
            const DecodeOutcome cut = (*entry.decode)(std::span<const std::byte>(entry.payload.data(), length));
            require(!cut.decoded, "a truncated record is refused");
        }
        std::vector<std::byte> longer = entry.payload;
        longer.push_back(std::byte{0});
        require(!(*entry.decode)(longer).decoded, "a record with a byte over is refused");
        for (std::uint32_t seed = 1U; seed <= 1000U; ++seed) {
            const std::vector<std::byte> random = noise(seed, entry.payload.size());
            require((*entry.decode)(random).in_range, "noise never decodes into a record out of range");
        }
        for (std::size_t index = 0U; index < entry.payload.size(); ++index) {
            std::vector<std::byte> flipped = entry.payload;
            flipped[index] = static_cast<std::byte>(static_cast<unsigned>(flipped[index]) ^ 0xA5U);
            require((*entry.decode)(flipped).in_range, "a flipped byte never decodes out of range");
        }
    }
}

// A chain `levels` deep: one node per level.
SemanticSnapshot chain(std::size_t levels) {
    SemanticSnapshot snapshot{};
    SemanticNode node{};
    for (std::size_t level = levels; level > 0U; --level) {
        SemanticNode parent{};
        parent.runtime_id = level;
        parent.stable_id = "c" + std::to_string(level);
        if (level != levels) {
            parent.children.push_back(std::move(node));
        }
        node = std::move(parent);
    }
    snapshot.roots.push_back(std::move(node));
    snapshot.node_count = levels;
    return snapshot;
}

bool encode_refused(std::uint32_t layer, const SemanticSnapshot& snapshot) {
    std::vector<std::byte> payload{};
    try {
        encode_hosted_semantic_tree(payload, layer, snapshot);
    } catch (const std::length_error&) {
        return true;
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

// The limits hold on both sides: the encoder refuses what the decoder
// would, and a hand-made payload over a limit is refused when read.
void trees_and_menus_over_their_limits_are_refused() {
    require(!encode_refused(1U, chain(maximum_hosted_semantic_depth)), "a tree at the depth limit is sent");
    require(encode_refused(1U, chain(maximum_hosted_semantic_depth + 1U)), "a tree one level deeper is refused");
    require(encode_refused(0U, chain(2U)), "a tree names its layer");
    SemanticSnapshot wide{};
    wide.roots.resize(static_cast<std::size_t>(maximum_hosted_semantic_nodes) + 1U);
    for (std::size_t index = 0U; index < wide.roots.size(); ++index) {
        wide.roots[index].runtime_id = index + 1U;
    }
    wide.node_count = wide.roots.size();
    require(encode_refused(1U, wide), "a tree over the node limit is refused");
    // The node count of an encoded tree raised past the limit (layer u32,
    // generation u64, then the count) is refused when read.
    std::vector<std::byte> payload{};
    encode_hosted_semantic_tree(payload, 1U, chain(3U));
    const std::uint32_t claimed = maximum_hosted_semantic_nodes + 1U;
    for (std::size_t index = 0U; index < 4U; ++index) {
        payload[12U + index] = static_cast<std::byte>((claimed >> (8U * index)) & 0xFFU);
    }
    std::uint32_t layer = 0U;
    SemanticSnapshot back{};
    require(!decode_hosted_semantic_tree(payload, layer, back), "a count over the node limit is refused unread");

    // Menus whose parents do not come first, or that repeat an id: refused
    // by the encoder (so never sent).
    struct BadMenu final {
        const char* name;
        std::vector<HostedMenuItemRecord> items;
    };
    const std::vector<BadMenu> bad{
        {"a self parent", {{"a", "a", 0U, "A", "", true, false}}},
        {"a forward parent", {{"b", "a", 0U, "B", "", true, false}, {"a", "", 4U, "A", "", true, false}}},
        {"a cycle", {{"a", "b", 4U, "A", "", true, false}, {"b", "a", 4U, "B", "", true, false}}},
        {"a repeated id", {{"a", "", 4U, "A", "", true, false}, {"a", "", 4U, "A", "", true, false}}},
        {"an empty id", {{"", "", 4U, "A", "", true, false}}},
        {"a kind out of range", {{"a", "", 99U, "A", "", true, false}}},
    };
    for (const BadMenu& entry : bad) {
        HostedMenuRecord menu{};
        menu.items = entry.items;
        bool refused = false;
        std::vector<std::byte> bytes{};
        try {
            encode_hosted_menu(bytes, menu);
        } catch (const std::invalid_argument&) {
            refused = true;
        } catch (const std::length_error&) {
            refused = true;
        }
        require(refused, entry.name);
    }
    // A chain of submenus deeper than maximum_menu_depth is refused.
    HostedMenuRecord deep{};
    for (std::size_t level = 0U; level <= maximum_menu_depth + 1U; ++level) {
        const std::string parent = level == 0U ? std::string() : "m" + std::to_string(level - 1U);
        deep.items.push_back(HostedMenuItemRecord{"m" + std::to_string(level), parent, 4U, "M", "", true, false});
    }
    bool refused = false;
    try {
        encode_hosted_menu(payload, deep);
    } catch (const std::invalid_argument&) {
        refused = true;
    } catch (const std::length_error&) {
        refused = true;
    }
    require(refused, "a menu deeper than the menu depth is refused");
}

// -- stitched-tree parity --------------------------------------------------------

// The program's tree as a window publishes it: a node at the virtual depth
// bound keeps no children and counts the descendants it left out, so a
// deep tree is cut where it must be and never in silence.
std::vector<SemanticNode> capped(const std::vector<SemanticNode>& roots) {
    std::vector<SemanticNode> copy = roots;
    std::vector<std::pair<std::vector<SemanticNode>*, std::size_t>> stack{};
    stack.emplace_back(&copy, 0U);
    while (!stack.empty()) {
        std::pair<std::vector<SemanticNode>*, std::size_t>& top = stack.back();
        if (top.second == (*top.first).size()) {
            stack.pop_back();
            continue;
        }
        SemanticNode& node = (*top.first)[top.second];
        ++top.second;
        if (stack.size() == maximum_virtual_semantic_depth && !node.children.empty()) {
            node.omitted_descendants = hosted_program_trees::flatten(node.children).size();
            node.children.clear();
            continue;
        }
        // `top` is not used after the push.
        stack.emplace_back(&node.children, 0U);
    }
    return copy;
}

// Whether `stitched` is `published` under `prefix`, placed at `origin`:
// the program's tree as capped() cuts it, node for node in publication
// order, each with the prefixed stable ID, a virtual runtime ID, offset
// bounds, the same children and the same count of nodes left out; and
// every node of the program either shown or counted.
bool stitched_equal(const std::vector<SemanticNode>& stitched, const SemanticSnapshot& published,
                    const std::string& prefix, Point origin) {
    const std::vector<SemanticNode> expected_tree = capped(published.roots);
    const std::vector<const SemanticNode*> left = hosted_program_trees::flatten(stitched);
    const std::vector<const SemanticNode*> right = hosted_program_trees::flatten(expected_tree);
    if (left.size() != right.size() || hosted_program_trees::depth_of(stitched) > maximum_virtual_semantic_depth) {
        return false;
    }
    std::size_t counted = 0U;
    for (std::size_t index = 0U; index < left.size(); ++index) {
        const SemanticNode& frame_node = *left[index];
        const SemanticNode& program_node = *right[index];
        const Rect expected{origin.x + program_node.bounds.x, origin.y + program_node.bounds.y,
                            program_node.bounds.width, program_node.bounds.height};
        const bool same = frame_node.stable_id == prefix + program_node.stable_id &&
                          is_virtual_semantic_runtime_id(frame_node.runtime_id) &&
                          frame_node.role == program_node.role && frame_node.name == program_node.name &&
                          frame_node.bounds == expected && frame_node.actions == program_node.actions &&
                          frame_node.children.size() == program_node.children.size() &&
                          frame_node.omitted_descendants == program_node.omitted_descendants;
        if (!same) {
            return false;
        }
        counted += 1U + frame_node.omitted_descendants;
    }
    return counted == hosted_program_trees::flatten(published.roots).size();
}

struct DocumentTreeIs final {
    std::uint32_t seed{};
    bool operator()(const Frame& frame) const {
        const HostedDocument& document = *frame.document;
        const std::string prefix = std::string(document.stable_id().value()) + ".";
        const Rect bounds = document.absolute_bounds();
        return stitched_equal(document.semantic_virtual_children(), hosted_program_trees::published_tree(seed), prefix,
                              Point{bounds.x, bounds.y});
    }
};

// The node `stable_id` of the window's published snapshot, or null.
const SemanticNode* window_node(const SemanticSnapshot& snapshot, const std::string& stable_id) {
    const std::vector<const SemanticNode*> nodes = hosted_program_trees::flatten(snapshot.roots);
    for (const SemanticNode* node : nodes) {
        if ((*node).stable_id == stable_id) {
            return node;
        }
    }
    return nullptr;
}
const SemanticNode* window_node(const SemanticSnapshot&& snapshot, const std::string& stable_id) = delete;

void type(Window& window, std::uint32_t key) {
    static_cast<void>(window.dispatch_key(KeyEvent{.action = KeyAction::down, .physical_key = key}));
    static_cast<void>(window.dispatch_key(KeyEvent{.action = KeyAction::up, .physical_key = key}));
}

void stitched_trees_are_the_programs_trees() {
    Frame frame = open_frame("program.tree", "tree", {}, false);
    require(settle(frame, LayersOpen{1U}), "the program runs");
    Window& window = *frame.window;
    require(window.request_focus(frame.document), "the document takes the focus");
    // Every seed's tree, one after another in the same document: each
    // replaces the last whole.
    for (std::uint32_t seed = 1U; seed <= 12U; ++seed) {
        if (seed != 1U) {
            type(window, PhysicalKey::n);
        }
        require(settle(frame, DocumentTreeIs{seed}), "the document's stitched tree is the program's");
    }
    // Published by the window: the stitched nodes are in its snapshot, and
    // an action on one reaches that node of the program.
    const std::string prefix = std::string((*frame.document).stable_id().value()) + ".";
    const SemanticSnapshot published = hosted_program_trees::published_tree(12U);
    const std::vector<const SemanticNode*> program_nodes = hosted_program_trees::flatten(published.roots);
    const SemanticNode& target = *program_nodes[program_nodes.size() / 2U];
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    require(window_node(snapshot, prefix + target.stable_id) != nullptr, "the window publishes the stitched node");
    require(window.perform_semantic_action(prefix + target.stable_id, SemanticAction::press),
            "the stitched node takes the action");
    const std::string token = "s1:" + std::to_string(target.runtime_id) + "::" +
                              std::to_string(static_cast<std::uint32_t>(SemanticAction::press));
    require(settle(frame, LogHas{token}), "the action reached the program's node");
    require(!window.perform_semantic_action(prefix + "missing", SemanticAction::press),
            "a node the program does not have takes no action");
    // A popup's tree is stitched under its overlay.
    type(window, PhysicalKey::p);
    require(settle(frame, LayersOpen{2U}), "the popup opened");
    const std::string overlay = std::string((*frame.document).stable_id().value()) + ".layer2";
    struct PopupTreeIs final {
        std::string overlay;
        std::uint32_t seed{};
        bool operator()(const Frame& candidate) const {
            const SemanticSnapshot shown = (*candidate.window).semantic_snapshot();
            const SemanticNode* node = window_node(shown, overlay);
            if (node == nullptr) {
                return false;
            }
            std::vector<SemanticNode> stitched{};
            for (const SemanticNode& child : (*node).children) {
                if (is_virtual_semantic_runtime_id(child.runtime_id)) {
                    stitched.push_back(child);
                }
            }
            std::vector<HostedLayerView> layers = (*candidate.document).layers();
            Point origin{};
            const Rect document = (*candidate.document).absolute_bounds();
            for (const HostedLayerView& view : layers) {
                if (view.layer == 2U) {
                    origin = Point{document.x + view.bounds.x, document.y + view.bounds.y};
                }
            }
            return stitched_equal(stitched, hosted_program_trees::sample_tree(seed + 100U, 40U, 8U), overlay + ".",
                                  origin);
        }
    };
    require(settle(frame, PopupTreeIs{overlay, 12U}), "the popup's stitched tree is the program's");
    finish(frame);
}

// -- requests --------------------------------------------------------------------

// Takes every request for the frame's own showing, answering none.
struct HoldRequests final {
    std::vector<std::uint64_t>* held;
    void operator()(HostedDocumentRequest& raised) const {
        raised.handled = true;
        (*held).push_back(raised.request.request);
    }
};

struct CollectRevoked final {
    std::vector<std::uint64_t>* revoked;
    void operator()(const std::vector<std::uint64_t>& requests) const {
        (*revoked).insert((*revoked).end(), requests.begin(), requests.end());
    }
};

struct HeldCount final {
    const std::vector<std::uint64_t>* held;
    std::size_t wanted{};
    bool operator()(const Frame&) const { return (*held).size() >= wanted; }
};

bool same_requests(std::vector<std::uint64_t> left, std::vector<std::uint64_t> right) {
    std::sort(left.begin(), left.end());
    std::sort(right.begin(), right.end());
    return left == right;
}

void no_request_outlives_its_reason() {
    // Focus loss: one answer goes through once; the rest are revoked.
    {
        Frame frame = open_frame("program.requests.focus", "requests", {}, false);
        require(settle(frame, LayersOpen{1U}), "the program runs");
        std::vector<std::uint64_t> held{};
        std::vector<std::uint64_t> revoked{};
        SubscriptionToken hold = (*frame.document).request_raised().subscribe(HoldRequests{&held});
        SubscriptionToken collect = (*frame.document).requests_revoked().subscribe(CollectRevoked{&revoked});
        Window& window = *frame.window;
        require(window.request_focus(frame.document), "the document takes the focus");
        type(window, PhysicalKey::r);
        require(settle(frame, HeldCount{&held, 3U}), "the program's requests reached the frame");
        HostedAnswerRecord answer{};
        answer.request = held[0];
        answer.outcome = HostedAnswerOutcome::accepted;
        answer.paths = {"/tmp/chosen.txt"};
        require((*frame.document).answer_request(answer), "an outstanding request is answered");
        require(!(*frame.document).answer_request(answer), "a request is answered once");
        require(window.request_focus(frame.after), "the focus leaves the document");
        require(same_requests(revoked, {held[1], held[2]}), "the focus loss revoked every outstanding request");
        require((*frame.document).link().outstanding_requests().empty(), "nothing stays outstanding");
        answer.request = held[1];
        require(!(*frame.document).answer_request(answer), "a revoked request cannot be answered");
        const std::string accepted = "a" + std::to_string(held[0]) + ":1";
        const std::string first_revoked = "a" + std::to_string(held[1]) + ":3";
        const std::string second_revoked = "a" + std::to_string(held[2]) + ":3";
        require(settle(frame, LogHas{second_revoked}), "the program heard the revocations");
        const std::string& log = (*(*frame.document).surface()).content_semantics().text;
        require(count_token(log, accepted) == 1U && count_token(log, first_revoked) == 1U &&
                    count_token(log, second_revoked) == 1U,
                "each request reached the program answered exactly once");
        finish(frame);
    }
    // Ended: every request is revoked.
    {
        Frame frame = open_frame("program.requests.end", "requests", {}, false);
        require(settle(frame, LayersOpen{1U}), "the program runs");
        std::vector<std::uint64_t> held{};
        std::vector<std::uint64_t> revoked{};
        SubscriptionToken hold = (*frame.document).request_raised().subscribe(HoldRequests{&held});
        SubscriptionToken collect = (*frame.document).requests_revoked().subscribe(CollectRevoked{&revoked});
        require((*frame.window).request_focus(frame.document), "the document takes the focus");
        type(*frame.window, PhysicalKey::r);
        require(settle(frame, HeldCount{&held, 3U}), "the program's requests reached the frame");
        (*frame.document).terminate();
        require(settle(frame, DocumentIs{ContentSurfaceStatus::ended}), "the program ended");
        require(same_requests(revoked, held), "ending the program revoked every request");
        require((*frame.document).link().outstanding_requests().empty(), "nothing stays outstanding");
    }
    // Crashed: every request is revoked.
    {
        Frame frame = open_frame("program.requests.crash", "requests_crash", {}, false);
        std::vector<std::uint64_t> held{};
        std::vector<std::uint64_t> revoked{};
        SubscriptionToken hold = (*frame.document).request_raised().subscribe(HoldRequests{&held});
        SubscriptionToken collect = (*frame.document).requests_revoked().subscribe(CollectRevoked{&revoked});
        require(settle(frame, DocumentIs{ContentSurfaceStatus::failed}), "the crashed program fails its document");
        require(held.size() == 3U, "the requests reached the frame before the crash");
        require(same_requests(revoked, held), "the crash revoked every request");
        require((*frame.document).link().outstanding_requests().empty(), "nothing stays outstanding");
        HostedAnswerRecord answer{};
        answer.request = held[0];
        require(!(*frame.document).answer_request(answer), "a crashed program's request cannot be answered");
        finish(frame);
    }
}

// -- menus and published state ---------------------------------------------------

void the_programs_menu_and_state_are_the_documents() {
    Frame frame = open_frame("program.menu", "tree", {}, false);
    require(settle(frame, LayersOpen{1U}), "the program runs");
    Window& window = *frame.window;
    require(window.request_focus(frame.document), "the document takes the focus");
    type(window, PhysicalKey::m);
    struct MenuShown final {
        bool operator()(const Frame& candidate) const {
            return (*(*candidate.document).menu_strip()).items().size() == 2U;
        }
    };
    require(settle(frame, MenuShown{}), "the program's menu reached the document's strip");
    MenuStrip& strip = *(*frame.document).menu_strip();
    const std::span<const MenuStripItemSpec> tops = strip.items();
    require(tops[0].stable_id == "file" && tops[0].text == "File" && tops[1].stable_id == "edit",
            "the top-level menus are the program's, in order");
    require(tops[0].items.size() == 2U && tops[0].items[0].stable_id == "file.open" &&
                tops[0].items[1].stable_id == "file.recent" && tops[0].items[1].children.size() == 1U &&
                tops[0].items[1].children[0].stable_id == "file.recent.one",
            "the items and submenus are the program's, in order");
    require(!tops[1].items[0].enabled, "a disabled item stays disabled");
    MenuStripInvocation invocation{};
    invocation.menu_strip_id = std::string(strip.stable_id().value());
    invocation.top_level_id = "file";
    invocation.item.menu_id = "file.recent";
    invocation.item.item_id = "file.recent.one";
    strip.item_invoked().emit(invocation);
    require(settle(frame, LogHas{"mfile.recent.one"}), "choosing an item runs it in the program");
    type(window, PhysicalKey::u);
    struct Unsaved final {
        bool operator()(const Frame& candidate) const { return (*candidate.document).unsaved(); }
    };
    require(settle(frame, Unsaved{}), "the program's unsaved mark is the document's");
    const stxlib::Optional<CursorKind> cursor = (*(*frame.document).surface()).cursor.read();
    require(cursor.present() && *cursor.value() == CursorKind::hand, "the program's cursor is the document's");
    finish(frame);
}

} // namespace

int main() {
    try {
        stage_records_round_trip();
        every_stage_record_refuses_truncation_and_noise();
        trees_and_menus_over_their_limits_are_refused();
        stitched_trees_are_the_programs_trees();
        no_request_outlives_its_reason();
        the_programs_menu_and_state_are_the_documents();
    } catch (const std::exception& error) {
        std::cerr << "hosted program semantics tests failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "hosted program semantics tests passed\n";
    return 0;
}
