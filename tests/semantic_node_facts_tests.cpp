// The node facts of the gui-study handoff (items 3 to 11, 13, 17 and 30),
// each tested as a class of defect rather than one case: relations that
// dangle or go one-sided over random forms and removals, a language that
// fails to inherit at any depth, shortcuts that miss a rebinding, a stale
// custom action that still runs, a scroll that skips the control's own
// scroll, a landmark lost on a control that publishes no node, a tab status
// that does not reach its node, and a debug build that loses where a
// control was made, and a keyboard selection a screen reader does not hear
// (the selected item is not the focused node, its active descendant).
#include "gui_forms/basic_controls.hpp"
#include "gui_forms/collection_controls.hpp"
#include "gui_forms/commands/command/command.hpp"
#include "gui_forms/commands/command_binding/command_binding.hpp"
#include "gui_forms/container_controls.hpp"
#include "gui_forms/controls/scrollable_control.hpp"
#include "gui_forms/controls/tab_control.hpp"
#include "gui_forms/controls/tab_page.hpp"
#include "gui_forms/inspection_controls.hpp"
#include "gui_forms/input_controls.hpp"
#include "gui_forms/window.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace gui_forms;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

// recursion-bound: maximum_control_tree_depth + maximum_virtual_semantic_depth; 48 bytes per level
const SemanticNode* find_node(const std::vector<SemanticNode>& nodes, std::string_view stable_id) {
    for (const SemanticNode& node : nodes) {
        if (node.stable_id == stable_id) return &node;
        const SemanticNode* const found = find_node(node.children, stable_id);
        if (found != nullptr) return found;
    }
    return nullptr;
}
const SemanticNode* find_node(std::vector<SemanticNode>&&, std::string_view) = delete;

// recursion-bound: maximum_control_tree_depth + maximum_virtual_semantic_depth; 64 bytes per level
void collect(const std::vector<SemanticNode>& nodes, std::vector<const SemanticNode*>& all) {
    for (const SemanticNode& node : nodes) {
        all.push_back(&node);
        collect(node.children, all);
    }
}

bool has_action(const SemanticNode& node, SemanticAction action) {
    for (const SemanticAction published : node.actions) {
        if (published == action) return true;
    }
    return false;
}

// Every relation of `snapshot` lands on another node, error-by is among
// described-by, and controlled-by is exactly the inverse of the controlled
// nodes and panels.
void require_relations_whole(const SemanticSnapshot& snapshot, const std::string& context) {
    std::vector<const SemanticNode*> all;
    collect(snapshot.roots, all);
    std::set<std::string> identities;
    std::set<std::pair<std::string, std::string>> controls;
    for (const SemanticNode* node : all) {
        identities.insert((*node).stable_id);
        for (const std::string& target : (*node).controlled_nodes) {
            controls.insert(std::make_pair((*node).stable_id, target));
        }
    }
    // A tab's panel is controlled too: controlled_by inverts controlled_panel
    // as well, where the panel is another node of the snapshot.
    for (const SemanticNode* node : all) {
        const std::string& panel = (*node).controlled_panel;
        if (!panel.empty() && panel != (*node).stable_id && identities.count(panel) == 1U) {
            controls.insert(std::make_pair((*node).stable_id, panel));
        }
    }
    std::set<std::pair<std::string, std::string>> inverse;
    for (const SemanticNode* node : all) {
        const std::string& self = (*node).stable_id;
        std::vector<std::string> targets = (*node).described_by;
        targets.insert(targets.end(), (*node).controlled_nodes.begin(), (*node).controlled_nodes.end());
        targets.insert(targets.end(), (*node).controlled_by.begin(), (*node).controlled_by.end());
        if (!(*node).labelled_by.empty()) targets.push_back((*node).labelled_by);
        if (!(*node).error_by.empty()) targets.push_back((*node).error_by);
        for (const std::string& target : targets) {
            require(target != self, context + ": " + self + " names itself");
            require(identities.count(target) == 1U, context + ": " + self + " names the missing " + target);
        }
        if (!(*node).error_by.empty()) {
            bool listed = false;
            for (const std::string& described : (*node).described_by) listed = listed || described == (*node).error_by;
            require(listed, context + ": " + self + "'s error-by is not among its described-by");
        }
        for (const std::string& controller : (*node).controlled_by) inverse.insert(std::make_pair(controller, self));
    }
    require(inverse == controls, context + ": controlled-by is not the inverse of the controlled nodes");
}

// Random forms: labels and fields that name each other, absent nodes and
// themselves at random; then a random third of the controls goes, and the
// next snapshot must drop every relation to them.
void test_relations_never_dangle_over_random_forms() {
    std::mt19937 random(536U);
    for (std::uint32_t round = 0U; round < 40U; ++round) {
        std::shared_ptr<Panel> root = make_control<Panel>(StableId("facts.root"));
        std::vector<std::shared_ptr<Control>> controls;
        const std::size_t count = 4U + random() % 12U;
        for (std::size_t index = 0U; index < count; ++index) {
            const std::string id = "facts.node" + std::to_string(index);
            std::shared_ptr<Control> control;
            if (random() % 2U == 0U) {
                std::shared_ptr<Label> label = make_control<Label>(StableId(id), "Label " + std::to_string(index));
                control = label;
            } else {
                std::shared_ptr<TextBox> field = make_control<TextBox>(StableId(id));
                (*field).accessible_name = "Field " + std::to_string(index);
                control = field;
            }
            (*control).set_requested_bounds({0.0, 24.0 * static_cast<double>(index), 120.0, 20.0});
            (*root).add_child(control);
            controls.push_back(control);
        }
        std::uniform_int_distribution<std::size_t> pick(0U, count + 2U);
        // An index past the controls names a node that never existed.
        for (const std::shared_ptr<Control>& control : controls) {
            std::vector<std::string> described;
            std::vector<std::string> controlled;
            for (std::size_t relation = 0U; relation < 3U; ++relation) {
                described.push_back("facts.node" + std::to_string(pick(random)));
                controlled.push_back("facts.node" + std::to_string(pick(random)));
            }
            (*control).set_semantic_described_by(described);
            (*control).set_semantic_controlled_nodes(controlled);
            (*control).set_semantic_labelled_by("facts.node" + std::to_string(pick(random)));
        }
        Window window(root, {200.0, 400.0});
        require_relations_whole(window.semantic_snapshot(), "round " + std::to_string(round));
        for (std::size_t index = 0U; index < controls.size(); ++index) {
            if (random() % 3U == 0U) static_cast<void>((*root).remove_child((*controls[index]).runtime_id()));
        }
        require_relations_whole(window.semantic_snapshot(), "round " + std::to_string(round) + " after removal");
    }
}

// A language set at any depth reaches every node below that sets none; a
// root without one takes the window's (none for "und").
void test_language_inherits_at_every_depth() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("lang.root"));
    (*root).accessible_name = "Root";
    std::shared_ptr<Control> parent = root;
    std::map<std::string, std::string> expected;
    std::string inherited{};
    const std::vector<std::string> tags{"", "fr", "", "de-CH", "", "", "ja"};
    for (std::size_t depth = 0U; depth < tags.size(); ++depth) {
        std::shared_ptr<Panel> panel = make_control<Panel>(StableId("lang.level" + std::to_string(depth)));
        (*panel).accessible_name = "Level " + std::to_string(depth);
        (*panel).set_semantic_language(tags[depth]);
        if (!tags[depth].empty()) inherited = tags[depth];
        expected["lang.level" + std::to_string(depth)] = inherited;
        std::shared_ptr<Button> leaf = make_control<Button>(StableId("lang.leaf" + std::to_string(depth)), "Leaf");
        expected["lang.leaf" + std::to_string(depth)] = inherited;
        (*panel).add_child(leaf);
        (*parent).add_child(panel);
        parent = panel;
    }
    Window window(root, {400.0, 400.0});
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    for (const std::pair<const std::string, std::string>& entry : expected) {
        const SemanticNode* const node = find_node(snapshot.roots, entry.first);
        require(node != nullptr, entry.first + " publishes a node");
        require((*node).language == entry.second, entry.first + " has the language " + entry.second);
    }
    bool refused = false;
    try {
        (*root).set_semantic_language("not a tag");
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "a language that is not a tag is refused");
}

// Required, the length and a described-by message reach the node, and a
// password box publishes no length.
void test_form_facts_reach_the_node() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("form.root"));
    std::shared_ptr<TextBox> name = make_control<TextBox>(StableId("form.name"), "Ada");
    (*name).accessible_name = "Name";
    (*name).maximum_length = 10U;
    (*name).set_semantic_required(true);
    std::shared_ptr<Label> hint = make_control<Label>(StableId("form.hint"), "Up to ten letters");
    (*name).set_semantic_described_by({"form.hint"});
    std::shared_ptr<TextBox> secret = make_control<TextBox>(StableId("form.secret"), "hunter2");
    (*secret).accessible_name = "Password";
    (*secret).maximum_length = 32U;
    (*secret).use_system_password_character = true;
    (*root).add_child(name);
    (*root).add_child(hint);
    (*root).add_child(secret);
    Window window(root, {300.0, 200.0});
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    const SemanticNode* const field = find_node(snapshot.roots, "form.name");
    require(field != nullptr && has_semantic_state((*field).states, SemanticState::required), "required is published");
    require((*field).current_length == stxlib::Optional<std::size_t>::of(3U) &&
                (*field).maximum_length == stxlib::Optional<std::size_t>::of(10U),
            "the length and its limit are published");
    require((*field).described_by.size() == 1U && (*field).described_by.front() == "form.hint",
            "the hint describes the field");
    const SemanticNode* const password = find_node(snapshot.roots, "form.secret");
    require(password != nullptr && (*password).current_length.absent(), "a password box publishes no length");
    const std::string json = snapshot.to_json();
    require(json.find("\"maximum_length\":10") != std::string::npos, "the JSON snapshot carries the limit");
}

// The button of a command speaks the window's chords for it, and follows
// every rebinding at the next snapshot; its reason is spoken only while the
// command disables it.
void test_command_facts_follow_bindings_and_state() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("command.root"));
    std::shared_ptr<Button> button = make_control<Button>(StableId("command.save"), "Save");
    (*root).add_child(button);
    const std::shared_ptr<Command> save = std::make_shared<Command>("command.save-command", "Save");
    CommandBinding binding(save, button);
    Window window(root, {200.0, 80.0});
    const std::vector<KeyGesture> chords{{PhysicalKey::s, Modifier::control},
                                         {PhysicalKey::d, Modifier::control | Modifier::shift},
                                         {PhysicalKey::f, Modifier::alt}};
    for (const KeyGesture& chord : chords) {
        AcceleratorToken token = (*save).bind_shortcut(window, chord);
        const SemanticSnapshot bound = window.semantic_snapshot();
        const SemanticNode* const node = find_node(bound.roots, "command.save");
        require(node != nullptr && (*node).shortcuts.size() == 1U &&
                    (*node).shortcuts.front() == semantic_shortcut_text(chord.physical_key, chord.modifiers),
                "the button speaks the chord bound now");
        token.disconnect();
        const SemanticSnapshot unbound = window.semantic_snapshot();
        const SemanticNode* const after = find_node(unbound.roots, "command.save");
        require(after != nullptr && (*after).shortcuts.empty(), "an unbound chord is no longer spoken");
    }
    (*save).set_availability_reason("Nothing to save");
    (*save).set_enabled(false);
    const SemanticSnapshot disabled = window.semantic_snapshot();
    const SemanticNode* const off = find_node(disabled.roots, "command.save");
    require(off != nullptr && (*off).description.find("Nothing to save") != std::string::npos,
            "a disabled command's reason is spoken");
    (*save).set_enabled(true);
    const SemanticSnapshot enabled = window.semantic_snapshot();
    const SemanticNode* const on = find_node(enabled.roots, "command.save");
    require(on != nullptr && (*on).description.find("Nothing to save") == std::string::npos,
            "an enabled command's reason is not spoken");
}

struct CountingAction final {
    std::shared_ptr<int> runs;
    bool operator()(SurfaceRoot&) const {
        ++*runs;
        return true;
    }
};

// A custom action runs its binding through the window; an ID the node no
// longer lists, or never listed, is refused, however it is asked.
void test_custom_actions_refuse_stale_ids() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("custom.root"));
    std::shared_ptr<Button> mail = make_control<Button>(StableId("custom.mail"), "Message");
    (*root).add_child(mail);
    const std::shared_ptr<int> archived = std::make_shared<int>(0);
    const std::shared_ptr<int> flagged = std::make_shared<int>(0);
    (*mail).set_semantic_custom_actions({{{"archive", "Archive"}, CountingAction{archived}},
                                         {{"flag", "Flag"}, CountingAction{flagged}}});
    Window window(root, {200.0, 80.0});
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    const SemanticNode* const node = find_node(snapshot.roots, "custom.mail");
    require(node != nullptr && (*node).custom_actions.size() == 2U && has_action(*node, SemanticAction::custom),
            "the custom actions and the custom action are published");
    require(window.perform_semantic_action("custom.mail", SemanticAction::custom, "archive") && *archived == 1,
            "a listed action runs");
    require(!window.perform_semantic_action("custom.mail", SemanticAction::custom, "delete"),
            "an ID never listed is refused");
    (*mail).set_semantic_custom_actions({{{"flag", "Flag"}, CountingAction{flagged}}});
    require(!window.perform_semantic_action("custom.mail", SemanticAction::custom, "archive") && *archived == 1,
            "an ID no longer listed is refused");
    require(window.perform_semantic_action("custom.mail", SemanticAction::custom, "flag") && *flagged == 1,
            "the action still listed runs");
    bool refused = false;
    try {
        (*mail).set_semantic_custom_actions({{{"same", "One"}, {}}, {{"same", "Two"}, {}}});
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "a repeated action ID is refused");
}

// A scroll reaches the control's own scroll as the user's would, by amount
// and by percent, and a malformed request is refused.
void test_scroll_reaches_the_control() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("scroll.root"));
    std::shared_ptr<ScrollableControl> viewer = make_control<ScrollableControl>(StableId("scroll.viewer"));
    (*viewer).accessible_name = "Viewer";
    (*viewer).auto_scroll = true;
    (*viewer).set_requested_bounds({0.0, 0.0, 200.0, 100.0});
    std::shared_ptr<Panel> content = make_control<Panel>(StableId("scroll.content"));
    (*content).set_requested_bounds({0.0, 0.0, 600.0, 1000.0});
    (*viewer).add_child(content);
    (*root).add_child(viewer);
    Window window(root, {240.0, 140.0});
    window.perform_layout();
    const SemanticSnapshot before = window.semantic_snapshot();
    const SemanticNode* const node = find_node(before.roots, "scroll.viewer");
    if (node == nullptr) {
        std::cerr << "scroll facts: no node for scroll.viewer\n";
    } else if (!semantic_node_scrolls(*node)) {
        std::cerr << "scroll facts: scroll.viewer publishes " << ((*node).scroll.present() ? "a scroll" : "no scroll")
                  << "; its view " << (*viewer).client_rectangle().width << " x " << (*viewer).client_rectangle().height
                  << '\n';
    }
    require(node != nullptr && semantic_node_scrolls(*node) && has_action(*node, SemanticAction::scroll),
            "a scrolling control publishes its scroll and the scroll action");
    require((*(*node).scroll.value()).vertical.position == 0.0, "it starts at the top");
    SemanticScrollRequest down{};
    down.vertical = SemanticScrollAmount::large_increment;
    require(window.perform_semantic_action("scroll.viewer", SemanticAction::scroll, semantic_scroll_request_text(down)),
            "a page down scrolls");
    window.perform_layout();
    const SemanticSnapshot paged = window.semantic_snapshot();
    const double after_page = (*(*find_node(paged.roots, "scroll.viewer")).scroll.value()).vertical.position;
    require(after_page > 0.0, "the position moved down");
    SemanticScrollRequest end{};
    end.vertical_percent = stxlib::Optional<double>::of(100.0);
    require(window.perform_semantic_action("scroll.viewer", SemanticAction::scroll, semantic_scroll_request_text(end)),
            "a scroll to 100% scrolls");
    window.perform_layout();
    const SemanticSnapshot bottom = window.semantic_snapshot();
    require((*(*find_node(bottom.roots, "scroll.viewer")).scroll.value()).vertical.position == 100.0,
            "the position is at the end");
    require(!window.perform_semantic_action("scroll.viewer", SemanticAction::scroll, "h=none;v=150%"),
            "a percent past 100 is refused");
    require(!window.perform_semantic_action("scroll.viewer", SemanticAction::scroll, "down"),
            "a malformed request is refused");
}

// A landmark or peripheral mark on any control reaches a node, a plain
// panel's included.
void test_landmarks_and_peripheral_publish_a_node() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("landmark.root"));
    const std::vector<SemanticLandmark> kinds{SemanticLandmark::main, SemanticLandmark::navigation,
                                              SemanticLandmark::search, SemanticLandmark::form,
                                              SemanticLandmark::region};
    for (std::size_t index = 0U; index < kinds.size(); ++index) {
        std::shared_ptr<Panel> panel = make_control<Panel>(StableId("landmark.panel" + std::to_string(index)));
        (*panel).set_semantic_landmark(kinds[index]);
        (*panel).add_child(make_control<Button>(StableId("landmark.button" + std::to_string(index)), "Go"));
        (*root).add_child(panel);
    }
    std::shared_ptr<Label> aside = make_control<Label>(StableId("landmark.aside"), "Tip");
    (*aside).set_semantic_peripheral(true);
    (*root).add_child(aside);
    Window window(root, {400.0, 300.0});
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    for (std::size_t index = 0U; index < kinds.size(); ++index) {
        const SemanticNode* const node = find_node(snapshot.roots, "landmark.panel" + std::to_string(index));
        require(node != nullptr && (*node).landmark == kinds[index], "a plain panel's landmark is a node");
        require(find_node((*node).children, "landmark.button" + std::to_string(index)) != nullptr,
                "the landmark holds its children");
    }
    const SemanticNode* const tip = find_node(snapshot.roots, "landmark.aside");
    require(tip != nullptr && (*tip).peripheral, "the peripheral mark is published");
}

// Each status kind of a tab page reaches its tab's node as item status, and
// clearing it clears the node.
void test_tab_status_reaches_the_tab() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("status.root"));
    std::shared_ptr<TabControl> tabs = make_control<TabControl>(StableId("status.tabs"));
    (*tabs).set_requested_bounds({0.0, 0.0, 400.0, 200.0});
    const std::vector<PageStatus> statuses{{PageStatusKind::attention, 0U, {}},
                                           {PageStatusKind::count, 7U, "unread"},
                                           {PageStatusKind::count, 120U, {}},
                                           {PageStatusKind::state, 0U, "Building"}};
    const std::vector<std::string> spoken{"needs attention", "7 unread", "120", "Building"};
    std::vector<std::shared_ptr<TabPage>> pages;
    for (std::size_t index = 0U; index < statuses.size(); ++index) {
        std::shared_ptr<TabPage> page =
            make_control<TabPage>(StableId("status.page" + std::to_string(index)), "Page " + std::to_string(index));
        (*page).set_status(statuses[index]);
        (*tabs).add_page(page);
        pages.push_back(page);
    }
    (*root).add_child(tabs);
    Window window(root, {420.0, 220.0});
    window.perform_layout();
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    std::vector<const SemanticNode*> all;
    collect(snapshot.roots, all);
    for (std::size_t index = 0U; index < statuses.size(); ++index) {
        bool found = false;
        for (const SemanticNode* node : all) {
            if ((*node).role == SemanticRole::tab && (*node).name == "Page " + std::to_string(index)) {
                found = (*node).item_status == spoken[index];
            }
        }
        if (!found) {
            std::cerr << "tab status: tab " << index << " should speak \"" << spoken[index] << "\"; the tab nodes:";
            for (const SemanticNode* node : all) {
                if ((*node).role == SemanticRole::tab) {
                    std::cerr << " [" << (*node).stable_id << " \"" << (*node).name << "\" \"" << (*node).item_status
                              << "\"]";
                }
            }
            std::cerr << '\n';
        }
        require(found, "tab " + std::to_string(index) + " speaks \"" + spoken[index] + "\"");
    }
    for (const std::shared_ptr<TabPage>& page : pages) (*page).set_status({});
    window.perform_layout();
    const SemanticSnapshot cleared = window.semantic_snapshot();
    std::vector<const SemanticNode*> after;
    collect(cleared.roots, after);
    for (const SemanticNode* node : after) {
        require((*node).role != SemanticRole::tab || (*node).item_status.empty(), "a cleared status is not spoken");
    }
}

// A focusable control that publishes nothing a reader can name.
class Nameless final : public Control {
public:
    explicit Nameless(StableId id) : Control(std::move(id)) { focusable = true; }
    [[nodiscard]] SemanticDescriptor semantic_descriptor() const override {
        SemanticDescriptor descriptor;
        descriptor.exposed = true;
        descriptor.actions = {SemanticAction::focus};
        return descriptor;
    }
};

// Debug builds: every node made by make_control carries where it was made,
// and a focused node without a role or name is diagnosed once per focus.
void test_debug_builds_name_the_creating_source() {
#if !defined(NDEBUG)
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("debug.root"));
    std::shared_ptr<Nameless> first = make_control<Nameless>(StableId("debug.first"));
    std::shared_ptr<Nameless> second = make_control<Nameless>(StableId("debug.second"));
    std::shared_ptr<Button> named = make_control<Button>(StableId("debug.named"), "Named");
    (*root).add_child(first);
    (*root).add_child(second);
    (*root).add_child(named);
    Window window(root, {200.0, 100.0});
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    std::vector<const SemanticNode*> all;
    collect(snapshot.roots, all);
    for (const SemanticNode* node : all) {
        if ((*node).runtime_id == 0U || is_virtual_semantic_runtime_id((*node).runtime_id)) continue;
        require((*node).source_file.find("semantic_node_facts_tests.cpp") != std::string::npos &&
                    (*node).source_line != 0U,
                (*node).stable_id + " carries where it was made");
    }
    const std::uint64_t start = window.semantic_author_diagnostic_count();
    require(window.request_focus(first), "the nameless control takes focus");
    static_cast<void>(window.semantic_snapshot());
    static_cast<void>(window.semantic_snapshot());
    require(window.semantic_author_diagnostic_count() == start + 1U, "one diagnostic for one focus");
    require(window.request_focus(named), "the named button takes focus");
    static_cast<void>(window.semantic_snapshot());
    require(window.semantic_author_diagnostic_count() == start + 1U, "a named focus is not diagnosed");
    require(window.request_focus(second), "the second nameless control takes focus");
    static_cast<void>(window.semantic_snapshot());
    require(window.semantic_author_diagnostic_count() == start + 2U, "each new nameless focus is diagnosed");
#endif
}

// The ids of the nodes holding `state` in `snapshot`.
std::set<std::string> ids_with(const SemanticSnapshot& snapshot, SemanticState state) {
    std::vector<const SemanticNode*> all;
    collect(snapshot.roots, all);
    std::set<std::string> ids;
    for (const SemanticNode* node : all) {
        if (has_semantic_state((*node).states, state)) ids.insert((*node).stable_id);
    }
    return ids;
}

// The ids in `after` not in `before`: the nodes a host announces as newly
// focused or selected between two snapshots.
std::set<std::string> gained(const std::set<std::string>& before, const std::set<std::string>& after) {
    std::set<std::string> fresh;
    for (const std::string& id : after) {
        if (before.count(id) == 0U) fresh.insert(id);
    }
    return fresh;
}

// A list that moves a keyboard selection publishes the selected item as its
// focused node (its active descendant), so every move is one focus change
// the hosts announce; the item left is no longer focused or selected. The
// property list's rows, read-only and edited alike, are such items, and an
// edited row holds its editor, so a reader meets each property once.
void test_keyboard_selection_is_the_active_descendant() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("selection.root"));
    std::shared_ptr<PropertyList> list = make_control<PropertyList>(StableId("selection.list"));
    PropertyGroupSpec group{.stable_id = "general", .title = "General", .rows = {}};
    group.rows.emplace_back("name", "Name", "Alpha");
    group.rows.emplace_back("title", "Title", "Beta", "", PropertyEditorKind::text);
    group.rows.back().resettable = true;
    group.rows.emplace_back("kind", "Kind", "Gamma");
    std::vector<PropertyGroupSpec> groups;
    groups.push_back(std::move(group));
    (*list).set_groups(std::move(groups));
    (*list).set_requested_bounds({0.0, 0.0, 320.0, 240.0});
    (*root).add_child(list);
    Window window(root, {340.0, 260.0});
    window.perform_layout();
    require(window.request_focus(list), "the property list takes focus");
    window.perform_layout();
    const SemanticSnapshot first = window.semantic_snapshot();
    const std::set<std::string> focused_first = ids_with(first, SemanticState::focused);
    require(focused_first.count("name") == 1U, "the first row is the list's active descendant");
    KeyEvent down{KeyAction::down, PhysicalKey::down, Modifier::none};
    require(window.dispatch_key(down), "Down moves the selection");
    window.perform_layout();
    const SemanticSnapshot second = window.semantic_snapshot();
    const std::set<std::string> focused_second = ids_with(second, SemanticState::focused);
    const std::set<std::string> newly_focused = gained(focused_first, focused_second);
    require(newly_focused.size() == 1U && newly_focused.count("title") == 1U,
            "Down makes the next row the active descendant: one focus change");
    require(focused_second.count("name") == 0U, "the row left is no longer focused");
    const std::set<std::string> selected = ids_with(second, SemanticState::selected);
    require(selected.count("title") == 1U && selected.count("name") == 0U, "the selection moved with it");
    require(window.focused_control() == list, "the list keeps the focus; its editor is not entered");
    // Each property is met once: the edited row's node holds its editor's
    // and its reset button's, the editor is labelled by the row, and the
    // value is the editor's alone.
    const SemanticNode* const row = find_node(second.roots, "title");
    require(row != nullptr && (*row).name == "Title" && (*row).value.empty(), "the edited row names the property");
    const SemanticNode* const editor = find_node((*row).children, "title.editor");
    require(editor != nullptr && (*editor).labelled_by == "title" && (*editor).value == "Beta",
            "the row holds its editor, which it labels and which carries the value");
    require(find_node((*row).children, "title.reset") != nullptr, "the row holds its reset button");
    std::vector<const SemanticNode*> all;
    collect(second.roots, all);
    std::size_t editors = 0U;
    for (const SemanticNode* node : all) {
        if ((*node).stable_id == "title.editor") ++editors;
    }
    require(editors == 1U, "the editor is published once, inside its row");
}

} // namespace

int main() {
    try {
        test_relations_never_dangle_over_random_forms();
        test_language_inherits_at_every_depth();
        test_form_facts_reach_the_node();
        test_command_facts_follow_bindings_and_state();
        test_custom_actions_refuse_stale_ids();
        test_scroll_reaches_the_control();
        test_landmarks_and_peripheral_publish_a_node();
        test_tab_status_reaches_the_tab();
        test_debug_builds_name_the_creating_source();
        test_keyboard_selection_is_the_active_descendant();
        std::cout << "gui_forms_semantic_node_facts_tests: all tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "gui_forms_semantic_node_facts_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
