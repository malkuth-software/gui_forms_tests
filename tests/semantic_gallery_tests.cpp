// The Gallery's own semantics, read headless from Window::semantic_snapshot.
//
// The Windows MSAA and UI Automation Gallery clients
// (windows_accessibility_msaa_gallery_tests.cpp and
// windows_accessibility_uia_gallery_tests.cpp) run on the user's desktop
// under a machine-wide lock and take the foreground. They check two things:
// what the semantic tree says (semantics GUI.Forms owns) and how the Windows
// adapter maps it (what MSAA and UI Automation return). This test holds the
// first part, with no host, no client and no foreground, so it runs anywhere
// and in parallel:
// - registry coverage: every visual registry control publishes a node of
//   its own on some walked page of the Gallery's two programs
//   (support/gallery_programs.hpp, walked_gallery_page), with the notices
//   page's toast shown, or in the off-tree fixture, except the
//   presentational ones listed below, and that list names none that does;
// - the identities a host names nodes by: no node below the window has
//   runtime ID zero, and each (scope, node) pair is unique on a page;
// - a position in set is published with its set size, within it;
// - a tab's controlled panel, when it is in the tree, is a tab panel node;
// - every page, the toast shown and the off-tree fixture keep the library's
//   semantic role contracts (audit_semantic_contracts, gui-study item 15);
// - every shown Ribbon that is not minimized shows its command plane once
//   its page has settled (a ribbon given less height than its theme needs
//   hides its plane, its groups and its hosted controls);
// - one default action for every control type and semantic role pair,
//   chosen and judged by each client's rules (the MSAA client's and the UI
//   Automation client's, which differ slightly), performed through
//   Window::perform_semantic_action exactly as the Windows adapter performs
//   it (windows_semantic_source.cpp, SemanticSource::perform), and the change
//   it makes observed in the semantic tree; a reversible one is undone and
//   the undo observed too;
// - every enabled, visible node that offers the focus action takes focus
//   when a client asks for it.
// The adapter's part (roles, states, verbs, patterns, locations, parents,
// runtime IDs, stale elements, and one pattern call per role, action and
// node kind) stays in those two tests.
//
// Execution context: one thread, the windows' UI thread; every window is
// headless (no host session) and owned by the function that made it.

#include "gallery.hpp"
#include "gallery_catalog.hpp"
#include "gallery_page_specs.hpp"
#include "support/gallery_programs.hpp"
#include "gui_forms/controls/sparkline.hpp"
#include "gui_forms/controls/value_bar.hpp"
#include "gui_forms/controls/plot_view.hpp"
#include "gui_forms/controls/plot3d_view.hpp"
#include "gui_forms/controls/window_capsule.hpp"
#include "gui_forms/controls/wizard.hpp"
#include "gui_forms/controls/wizard_page.hpp"
#include "gui_forms/controls/callout.hpp"
#include "gui_forms/components/business_card/business_card.hpp"
#include "gui_forms/controls/modal_layer.hpp"
#include "gui_forms/controls/help_book_viewer.hpp"
#include "gui_forms/binding/property_type/property_type.hpp"
#include "gui_forms/commands/command/command.hpp"
#include "gui_forms/commands/types/command_types.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button_base.hpp"
#include "gui_forms/controls/font_dialog.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/property_grid.hpp"
#include "gui_forms/controls/range_control.hpp"
#include "gui_forms/controls/ribbon.hpp"
#include "gui_forms/controls/ribbon_color_picker.hpp"
#include "gui_forms/controls/scaled_panel.hpp"
#include "gui_forms/controls/scroll_bar.hpp"
#include "gui_forms/controls/splitter_panel.hpp"
#include "gui_forms/controls/svg_item.hpp"
#include "gui_forms/controls/task_dialog.hpp"
#include "gui_forms/controls/tool_strip_panel.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/event/delegate/delegate.hpp"
#include "gui_forms/event/subscription_token/subscription_token.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/rules/rule/rule.hpp"
#include "gui_forms/semantics/contracts/semantic_contracts.hpp"
#include "gui_forms/semantics/types/semantic_types.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/composites/composite_control/composite_control.hpp"
#include "gui_forms/window/window.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace gui_forms;

// The page whose buttons open the host's modal dialogs, write the system
// clipboard and play sounds: walked like every page, but no action is
// performed there (both clients skip it).
constexpr std::string_view host_services_page = "dialogs-and-host-services";

// The fixture window holding the registry controls the Gallery does not
// attach to its root tree, walked and acted on like a Gallery page.
constexpr std::string_view off_tree_page = "off-tree-controls";

// Registry entries that are not controls (nonvisual components and the
// LiveSurface service type), as the anatomy coverage test lists them.
constexpr std::array<std::string_view, 36> nonvisual_entries{
    "command", "gallery_command", "font_command", "color_command", "context_menu",
    "tool_tip", "ribbon_tool_tip", "timer", "background_worker", "notify_icon",
    "thread_exception_dialog", "image_list", "error_provider", "help_provider", "semantic_feedback", "binding",
    "binding_source", "binding_context", "live_surface", "dock_workspace", "open_file_dialog",
    "save_file_dialog",
    "color_dialog",
    "folder_browser_dialog",
    // A desktop notification: the platform's notification service shows it
    // outside the application's windows and exposes it to assistive
    // technology itself, so no window's tree holds a node for it (as for
    // notify_icon's balloon).
    "toast_notification",
    // Links the axes of PlotViews; it shows nothing of its own.
    "plot_link_group",
    // A PlotView's item children, which it paints as its own parts; the
    // About box, the print dialog and the help system, components shown
    // through their dialog, the host's print dialog or the print settings
    // panel, and viewer; and the abstract bases: GaugeBase, the gauges',
    // and TextBoxBase, ListControl and UpDownBase, the text, list and
    // up-down controls'.
    "plot_axis_item", "plot_series_item", "plot_annotation_item",
    "about_dialog", "print_dialog", "help_book_system", "gauge_base",
    "text_box_base", "list_control", "up_down_base",
};

// Registry controls that publish no node of their own: presentational
// containers whose children are published in their place, the overlay
// layer that only hosts an overlay's content, and RangeControl, the value base
// whose subclasses (track bar, scroll bars) publish their own roles. A
// ScrollableControl is not among them: given a landmark, as the Gallery's
// navigation sidebar is, it publishes a node of its own. The test fails
// when this list and the published tree disagree in either direction.
constexpr std::array<std::string_view, 9> unexposed_entries{
    "scaled_panel", "splitter_panel", "tool_strip_panel", "property_grid",
    "anchored_overlay_layer", "range_control",
    // A wizard page and the help viewer, containers whose content publishes
    // in their place, and the modal layer, which hosts its dialog.
    "wizard_page", "help_book_viewer", "modal_layer",
};

// The notices page with its toast shown (walk_toast): walked for coverage
// and identities, but no action is chosen there, since a fresh window shows
// no toast to act on.
constexpr std::string_view toast_page = "notices-and-badges (toast shown)";

// The most overlays an action's clean-up closes with Escape (a menu inside a
// menu is two).
constexpr int maximum_overlay_closes = 4;

bool listed(std::span<const std::string_view> list, std::string_view id) noexcept {
    for (const std::string_view entry : list) {
        if (entry == id) return true;
    }
    return false;
}

bool has_action(const SemanticNode& node, SemanticAction action) noexcept {
    for (const SemanticAction published : node.actions) {
        if (published == action) return true;
    }
    return false;
}

bool is_check_role(SemanticRole role) noexcept {
    const bool check = role == SemanticRole::check_box || role == SemanticRole::check_list_item;
    return check;
}

// A node a control publishes about itself (not a virtual child).
bool control_backed(const SemanticNode& node) noexcept {
    const bool backed = node.runtime_id != 0U && !is_virtual_semantic_runtime_id(node.runtime_id);
    return backed;
}

// -- the clients' rules ------------------------------------------------------

// Whose rules choose and judge an action: the MSAA client's
// (accDoDefaultAction, or accSelect for focus) or the UI Automation
// client's (one pattern call).
enum class ClientRules : std::uint8_t { msaa, uia };

const char* rules_name(ClientRules rules) noexcept {
    return rules == ClientRules::msaa ? "MSAA" : "UI Automation";
}

// What a node's default action is: the first of press, show menu, select,
// then expand or collapse by the node's expanded state; none leaves focus.
enum class DefaultKind : std::uint8_t { none, press, show_menu, select, expand, collapse };

DefaultKind expected_default(const SemanticNode& node) noexcept {
    if (has_action(node, SemanticAction::press)) return DefaultKind::press;
    if (has_action(node, SemanticAction::show_menu)) return DefaultKind::show_menu;
    if (has_action(node, SemanticAction::select)) return DefaultKind::select;
    const bool expanded = has_semantic_state(node.states, SemanticState::expanded);
    if (expanded && has_action(node, SemanticAction::collapse)) return DefaultKind::collapse;
    if (!expanded && has_action(node, SemanticAction::expand)) return DefaultKind::expand;
    return DefaultKind::none;
}

// A toggle as the UI Automation client expects one: a check role, or a
// node that can be checked and is pressed.
bool expects_toggle(const SemanticNode& node) noexcept {
    if (is_check_role(node.role)) return true;
    if (node.role == SemanticRole::radio_button) return false;
    const bool can_check = has_semantic_state(node.states, SemanticState::checkable) ||
                           has_semantic_state(node.states, SemanticState::checked) ||
                           has_semantic_state(node.states, SemanticState::mixed);
    const bool toggles = can_check && has_action(node, SemanticAction::press);
    return toggles;
}

bool expected_selected(const SemanticNode& node) noexcept {
    if (node.role == SemanticRole::radio_button) {
        return has_semantic_state(node.states, SemanticState::checked);
    }
    return has_semantic_state(node.states, SemanticState::selected);
}

// The semantic action the Windows adapter performs for a node's default
// action, by the client's route. MSAA: windows_accessibility.cpp's default
// action (and accSelect's focus). UI Automation: the pattern method the
// client calls (windows_automation.cpp): Toggle and Invoke press, a radio
// button's Select presses, Expand expands or shows the menu. An empty
// result is a pattern call the adapter answers without an action (Expand
// of an expanded node, Collapse of a collapsed one).
std::optional<SemanticAction> adapter_action(const SemanticNode& node, DefaultKind kind, ClientRules rules) {
    const bool expanded = has_semantic_state(node.states, SemanticState::expanded);
    switch (kind) {
    case DefaultKind::none: return SemanticAction::focus;
    case DefaultKind::press: return SemanticAction::press;
    case DefaultKind::select:
        if (rules == ClientRules::uia && node.role == SemanticRole::radio_button) return SemanticAction::press;
        return SemanticAction::select;
    case DefaultKind::show_menu:
        if (rules == ClientRules::msaa) return SemanticAction::show_menu;
        if (expanded) return std::nullopt;
        return has_action(node, SemanticAction::expand) ? SemanticAction::expand : SemanticAction::show_menu;
    case DefaultKind::expand:
        if (rules == ClientRules::msaa) return SemanticAction::expand;
        if (expanded) return std::nullopt;
        return has_action(node, SemanticAction::expand) ? SemanticAction::expand : SemanticAction::show_menu;
    case DefaultKind::collapse:
        if (rules == ClientRules::msaa || expanded) return SemanticAction::collapse;
        return std::nullopt;
    }
    return std::nullopt;
}

// -- the walk ----------------------------------------------------------------

// A control that publishes virtual children, with the stable IDs of all of
// them and their virtual descendants, so a virtual node's control type can
// be named.
struct VirtualOwner final {
    Control::Ptr control;
    std::string control_type;
    std::vector<std::string> stable_ids;
};

void collect_virtual_ids(const std::vector<SemanticNode>& nodes, std::vector<std::string>& ids) {
    for (const SemanticNode& node : nodes) {
        ids.push_back(node.stable_id);
        collect_virtual_ids(node.children, ids);
    }
}

void collect_virtual_owners(const Control::Ptr& control, std::vector<VirtualOwner>& owners) {
    if (!(*control).effectively_visible()) return;
    const std::vector<SemanticNode> published = (*control).semantic_virtual_children();
    if (!published.empty()) {
        VirtualOwner owner;
        owner.control = control;
        owner.control_type = std::string((*control).anatomy().control_id);
        collect_virtual_ids(published, owner.stable_ids);
        owners.push_back(std::move(owner));
    }
    const std::span<const Control::Ptr> children = gui_forms::unchecked_view((*control).children());
    for (std::size_t index = 0; index < children.size(); ++index) {
        collect_virtual_owners(children[index], owners);
    }
}

bool contains_text(const std::vector<std::string>& texts, std::string_view wanted) noexcept {
    for (const std::string& text : texts) {
        if (text == wanted) return true;
    }
    return false;
}

// One node chosen to have its default action performed: the first enabled
// node of its control type and role on a page other than the host-services
// page, preferring one whose change can be seen.
struct ActionCandidate final {
    std::string page;
    // The stable ID of the nearest control-backed node at or above the
    // node, which with the node's stable ID names it: a virtual child's
    // stable ID is unique only within its owner.
    std::string scope_id;
    std::string stable_id;
    std::string control_type;
    SemanticRole role{SemanticRole::generic};
    bool observable{};
};

struct Failure final {
    std::string page;
    std::string stable_id;
    std::string what;
};

// A node that publishes the focus action: its page, its scope's stable ID
// (as ActionCandidate) and its own.
struct FocusOffer final {
    std::string page;
    std::string scope_id;
    std::string stable_id;
};

struct Report final {
    // Per registry control type, how many nodes it published of its own.
    std::map<std::string, std::size_t> own_nodes;
    std::map<std::string, ActionCandidate> msaa_candidates;
    std::map<std::string, ActionCandidate> uia_candidates;
    std::vector<Failure> failures;
    // Every enabled, visible node that offers focus, on the pages actions
    // run on, and how many of them the check found again and asked.
    std::vector<FocusOffer> focus_offers;
    std::size_t focus_offers_asked{};
    std::size_t pages{};
    std::size_t nodes{};
    std::size_t positioned{};
    std::size_t controller_relations{};
    std::size_t actions{};
};

void fail(Report& report, std::string_view page, std::string_view stable_id, std::string what) {
    Failure failure;
    failure.page = std::string(page);
    failure.stable_id = std::string(stable_id);
    failure.what = std::move(what);
    report.failures.push_back(std::move(failure));
}

struct PageWalk final {
    Window& window;
    Report& report;
    std::string_view page;
    std::vector<VirtualOwner> owners;
    // (runtime ID of the scope node, runtime ID of the node): what a host
    // names a node by.
    std::set<std::pair<std::uint64_t, std::uint64_t>> identities;
    // Stable IDs of the control-backed nodes on the page, and every node's
    // role by its stable ID, for the tab-to-panel relation.
    std::map<std::string, SemanticRole> control_roles;
    std::vector<const SemanticNode*> tabs;
};

std::string node_control_type(const PageWalk& walk, const SemanticNode& node, std::string_view scope_id) {
    if (control_backed(node)) {
        const Control::Ptr control = walk.window.find(node.stable_id);
        if (!control) return std::string("(control not found)");
        // A composite's anatomy is named for its composite type; it is the
        // registry's composite_control, made only from a definition.
        if (dynamic_cast<const CompositeControl*>(control.get()) != nullptr) return std::string("composite_control");
        const std::string type((*control).anatomy().control_id);
        return type;
    }
    Control::Ptr scope;
    if (!scope_id.empty()) scope = walk.window.find(scope_id);
    for (const VirtualOwner& owner : walk.owners) {
        const bool within = !scope || owner.control == scope || (*scope).contains(*owner.control);
        if (within && contains_text(owner.stable_ids, node.stable_id)) return owner.control_type;
    }
    return std::string("(owner not found)");
}

// The MSAA client's choice: focus is the default for a focusable node and
// for one that publishes the focus action without being focusable (a
// composite whose own handler moves focus to an inner part). The UI
// Automation client's: focusable nodes only.
void consider_candidate(PageWalk& walk, const SemanticNode& node, const std::string& type,
                        std::string_view scope_id, ClientRules rules) {
    if (walk.page == host_services_page || walk.page == toast_page) return;
    if (!has_semantic_state(node.states, SemanticState::enabled)) return;
    const DefaultKind kind = expected_default(node);
    bool focus_only = kind == DefaultKind::none && has_semantic_state(node.states, SemanticState::focusable);
    if (rules == ClientRules::msaa && kind == DefaultKind::none && has_action(node, SemanticAction::focus)) {
        focus_only = true;
    }
    if (kind == DefaultKind::none && !focus_only) return;
    bool observable = true;
    if (kind == DefaultKind::select) observable = !has_semantic_state(node.states, SemanticState::selected);
    if (kind == DefaultKind::press && node.role == SemanticRole::radio_button) {
        observable = !has_semantic_state(node.states, SemanticState::checked);
    }
    if (kind == DefaultKind::none) observable = !has_semantic_state(node.states, SemanticState::focused);
    std::map<std::string, ActionCandidate>& candidates =
        rules == ClientRules::msaa ? walk.report.msaa_candidates : walk.report.uia_candidates;
    const std::string key = type + " / " + semantic_role_name(node.role);
    const std::map<std::string, ActionCandidate>::iterator existing = candidates.find(key);
    if (existing != candidates.end()) {
        if ((*existing).second.observable || !observable) return;
    }
    ActionCandidate candidate;
    candidate.page = std::string(walk.page);
    candidate.scope_id = std::string(scope_id);
    candidate.stable_id = node.stable_id;
    candidate.control_type = type;
    candidate.role = node.role;
    candidate.observable = observable;
    candidates[key] = std::move(candidate);
}

// Checks one node and descends. `scope` is the nearest control-backed node
// above `node`, or null; `scope_id` its stable ID, or empty.
void walk_node(PageWalk& walk, const SemanticNode& node, const SemanticNode* scope, std::string_view scope_id) {
    ++walk.report.nodes;
    const SemanticNode* own_scope = scope;
    std::string_view own_scope_id = scope_id;
    if (control_backed(node)) {
        own_scope = &node;
        own_scope_id = node.stable_id;
    }
    const std::string type = node_control_type(walk, node, scope_id);
    if (control_backed(node)) {
        ++walk.report.own_nodes[type];
        walk.control_roles[node.stable_id] = node.role;
    }
    // The identity a host names the node by. Hosts number nodes from their
    // runtime IDs (UI Automation's runtime ID, MSAA's child path), so none
    // is zero and none repeats within its scope.
    if (node.runtime_id == 0U) {
        fail(walk.report, walk.page, node.stable_id, "a node below the window has runtime ID zero");
    }
    const std::uint64_t scope_runtime = own_scope == &node || own_scope == nullptr ? 0U : (*own_scope).runtime_id;
    if (!walk.identities.insert(std::make_pair(scope_runtime, node.runtime_id)).second) {
        fail(walk.report, walk.page, node.stable_id, "two nodes share one runtime ID in one scope");
    }
    // A position is published with its set size or not at all (RB-22).
    if (node.position_in_set.present() != node.set_size.present()) {
        fail(walk.report, walk.page, node.stable_id, "a position in set without a set size, or the reverse");
    } else if (node.position_in_set.present()) {
        ++walk.report.positioned;
        if (*node.position_in_set.value() < 1U || *node.position_in_set.value() > *node.set_size.value()) {
            fail(walk.report, walk.page, node.stable_id,
                 "position " + std::to_string(*node.position_in_set.value()) + " outside a set of " +
                     std::to_string(*node.set_size.value()));
        }
    }
    if (node.role == SemanticRole::tab) walk.tabs.push_back(&node);
    if (walk.page != host_services_page && walk.page != toast_page &&
        has_semantic_state(node.states, SemanticState::enabled) &&
        has_semantic_state(node.states, SemanticState::visible) && has_action(node, SemanticAction::focus)) {
        walk.report.focus_offers.push_back(
            FocusOffer{std::string(walk.page), std::string(own_scope_id), node.stable_id});
    }
    consider_candidate(walk, node, type, own_scope_id, ClientRules::msaa);
    consider_candidate(walk, node, type, own_scope_id, ClientRules::uia);
    for (const SemanticNode& child : node.children) walk_node(walk, child, own_scope, own_scope_id);
}

// Every node of the page keeps its role's contract.
void audit_contracts(Report& report, std::string_view page, const SemanticSnapshot& snapshot) {
    std::vector<SemanticContractFinding> findings{};
    audit_semantic_contracts(snapshot, findings);
    for (const SemanticContractFinding& finding : findings) {
        fail(report, page, finding.stable_id, "role contract: " + semantic_contract_finding_text(finding));
    }
}

bool show_page(Window& window, std::string_view page) {
    if (page == off_tree_page) return true;
    const bool selected = gallery::select_gallery_page(window, page);
    return selected;
}

// Every shown Ribbon that is not minimized shows its command plane once the
// page has settled. The plane hides when the ribbon is given less height
// than its tab row and plane need (the document-area rule), which leaves
// its groups unshown and its hosted controls laid out at zero: a form that
// fixes a ribbon's height below what the theme's metrics need. Hunts the
// class on every page, not one ribbon. Recurses once per control level.
void check_ribbon_planes(const Control::Ptr& control, Report& report, std::string_view page) {
    if (!(*control).effectively_visible()) return;
    const Ribbon* const ribbon = dynamic_cast<const Ribbon*>(control.get());
    if (ribbon != nullptr && !(*ribbon).minimized.read() && (*ribbon).plane_hidden()) {
        fail(report, page, (*ribbon).stable_id().value(),
             "the ribbon is not minimized but hides its command plane: it is given less height than its "
             "tab row and plane need");
    }
    const std::span<const Control::Ptr> children = gui_forms::unchecked_view((*control).children());
    for (std::size_t index = 0; index < children.size(); ++index) {
        check_ribbon_planes(children[index], report, page);
    }
}

// The control-backed nodes below `nodes`, counted by control type as
// walk_node counts them, and their contracts audited by the caller; nothing
// else of the walk (no action candidates: the action pass shows each page
// as it opens, with its wizards on their first page).
void count_own_nodes(PageWalk& walk, const std::vector<SemanticNode>& nodes, std::string_view scope_id) {
    for (const SemanticNode& node : nodes) {
        std::string_view own_scope_id = scope_id;
        if (control_backed(node)) {
            ++walk.report.own_nodes[node_control_type(walk, node, scope_id)];
            own_scope_id = node.stable_id;
        }
        count_own_nodes(walk, node.children, own_scope_id);
    }
}

// The shown wizards below `control`. Recurses once per control level.
void collect_wizards(const Control::Ptr& control, std::vector<std::shared_ptr<Wizard>>& wizards) {
    if (!(*control).effectively_visible()) return;
    std::shared_ptr<Wizard> wizard = std::dynamic_pointer_cast<Wizard>(control);
    if (wizard) wizards.push_back(std::move(wizard));
    const std::span<const Control::Ptr> children = gui_forms::unchecked_view((*control).children());
    for (std::size_t index = 0; index < children.size(); ++index) {
        collect_wizards(children[index], wizards);
    }
}

// Steps every shown wizard on the page through its other pages, as a user
// pressing Next would see them, so the controls a later page holds publish
// their nodes too (a page shows only its wizard's current page); each step
// is audited and its control-backed nodes counted. The wizard goes back to
// the page it showed.
void walk_wizard_pages(Window& window, Report& report, std::string_view page) {
    std::vector<std::shared_ptr<Wizard>> wizards;
    collect_wizards(window.root(), wizards);
    for (const std::shared_ptr<Wizard>& wizard : wizards) {
        const std::uint32_t shown = (*wizard).current_page.read();
        const std::size_t count = (*wizard).page_count();
        for (std::size_t index = 0; index < count; ++index) {
            if (index == shown || !(*wizard).go_to(static_cast<std::uint32_t>(index))) continue;
            window.perform_layout();
            const SemanticSnapshot snapshot = window.semantic_snapshot();
            audit_contracts(report, page, snapshot);
            PageWalk walk{window, report, page, {}, {}, {}, {}};
            collect_virtual_owners(window.root(), walk.owners);
            count_own_nodes(walk, snapshot.roots, std::string_view());
        }
        if ((*wizard).current_page.read() != shown) static_cast<void>((*wizard).go_to(shown));
        window.perform_layout();
    }
}

void walk_page(Window& window, Report& report, std::string_view page) {
    if (!show_page(window, page)) throw std::runtime_error("a Gallery page cannot be selected: " + std::string(page));
    window.perform_layout();
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    audit_contracts(report, page, snapshot);
    check_ribbon_planes(window.root(), report, page);
    PageWalk walk{window, report, page, {}, {}, {}, {}};
    collect_virtual_owners(window.root(), walk.owners);
    for (const SemanticNode& root : snapshot.roots) walk_node(walk, root, nullptr, std::string_view());
    // A tab's controlled panel, when it is in the tree, is a tab panel (the
    // UI Automation client reads it as the tab's ControllerFor).
    for (const SemanticNode* tab : walk.tabs) {
        const std::string& panel = (*tab).controlled_panel;
        if (panel.empty()) continue;
        const std::map<std::string, SemanticRole>::const_iterator found = walk.control_roles.find(panel);
        if (found == walk.control_roles.end()) continue;
        ++report.controller_relations;
        if ((*found).second != SemanticRole::tab_panel) {
            fail(report, page, (*tab).stable_id,
                 "the controlled panel " + panel + " is a " + semantic_role_name((*found).second));
        }
    }
    walk_wizard_pages(window, report, page);
    ++report.pages;
}

// The first node below `nodes` whose stable ID starts with `prefix`, or null.
const SemanticNode* find_prefixed(const std::vector<SemanticNode>& nodes, std::string_view prefix) {
    for (const SemanticNode& node : nodes) {
        if (std::string_view(node.stable_id).substr(0, prefix.size()) == prefix) return &node;
        const SemanticNode* below = find_prefixed(node.children, prefix);
        if (below != nullptr) return below;
    }
    return nullptr;
}
const SemanticNode* find_prefixed(std::vector<SemanticNode>&& nodes, std::string_view prefix) = delete;

// Shows the notices page's toast through its button's press action, as a
// client would, and walks the tree while it shows: the toast publishes its
// own node, a polite live region named by its message that the hosts speak
// as it appears (semantic_announcement_due with no earlier node). The toast
// is hidden again afterwards.
void walk_toast(Window& window, Report& report) {
    constexpr std::string_view page = "notices-and-badges";
    if (!show_page(window, page)) throw std::runtime_error("a Gallery page cannot be selected: notices-and-badges");
    window.perform_layout();
    if (!window.perform_semantic_action("gallery.notices.show-toast", SemanticAction::press)) {
        fail(report, toast_page, "gallery.notices.show-toast", "the toast button refused its press action");
        return;
    }
    window.perform_layout();
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    // The toast's overlay publishes it as a root of its own, so the roots
    // are searched too, not only their children.
    const SemanticNode* toast = find_prefixed(snapshot.roots, "gallery.notices.toast.");
    if (toast == nullptr) {
        fail(report, toast_page, "gallery.notices.toast", "the shown toast publishes no node");
    } else if ((*toast).role != SemanticRole::live_region || (*toast).name != "Message archived." ||
               !semantic_announcement_due(nullptr, *toast)) {
        fail(report, toast_page, (*toast).stable_id,
             "the toast is not a live region announcing its message as it appears");
    }
    audit_contracts(report, toast_page, snapshot);
    PageWalk walk{window, report, toast_page, {}, {}, {}, {}};
    collect_virtual_owners(window.root(), walk.owners);
    for (const SemanticNode& root : snapshot.roots) walk_node(walk, root, nullptr, std::string_view());
    window.hide_toast();
    ++report.pages;
}

void place(Panel& root, const Control::Ptr& control, Rect bounds) {
    (*control).set_requested_bounds(bounds);
    root.add_child(control);
}

// The off-tree fixture, as both Windows clients build it: each registry
// control the Gallery does not attach to its root tree, in a cell of its
// own.
// A composite type for CompositeControl's registry entry, which is made
// only from a definition.
constexpr std::string_view coverage_chip_document = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<control xmlns="urn:gui-forms:control:1" name="coverage-chip" version="1.0" base="user-control" family="card">
  <property name="text" kind="text" default="Coverage chip" category="Appearance"/>
  <part name="face" role="face" box="inset(region, 0)"/>
  <focus target="none"/>
  <semantics role="group" name="property(text)" children="hidden"/>
</control>
)xml";

std::unique_ptr<Window> make_off_tree_fixture() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("off-tree"));
    const std::shared_ptr<ButtonBase> button_base =
        make_control<ButtonBase>(StableId("off-tree.button-base"), "Base command");
    place(*root, button_base, Rect{10.0, 10.0, 160.0, 30.0});
    place(*root, make_control<RangeControl>(StableId("off-tree.range-control")), Rect{10.0, 50.0, 160.0, 30.0});
    place(*root, make_control<ScrollBar>(StableId("off-tree.scroll-bar")), Rect{10.0, 90.0, 160.0, 18.0});
    const std::shared_ptr<ScaledPanel> scaled =
        make_control<ScaledPanel>(StableId("off-tree.scaled-panel"), Size{200.0, 100.0});
    place(*root, scaled, Rect{200.0, 10.0, 200.0, 100.0});
    const std::shared_ptr<Label> scaled_label =
        make_control<Label>(StableId("off-tree.scaled-panel.label"), "Scaled content");
    (*scaled_label).set_requested_bounds(Rect{4.0, 4.0, 150.0, 24.0});
    (*scaled).add_child(scaled_label);
    place(*root, make_control<SplitterPanel>(StableId("off-tree.splitter-panel")), Rect{420.0, 10.0, 160.0, 100.0});
    place(*root, make_control<ToolStripPanel>(StableId("off-tree.tool-strip-panel")),
          Rect{600.0, 10.0, 300.0, 40.0});
    place(*root, make_control<PropertyGrid>(StableId("off-tree.property-grid")), Rect{10.0, 130.0, 300.0, 240.0});
    place(*root, make_control<TaskDialog>(StableId("off-tree.task-dialog")), Rect{330.0, 130.0, 420.0, 240.0});
    place(*root, make_control<FontDialog>(StableId("off-tree.font-dialog")), Rect{10.0, 390.0, 640.0, 400.0});
    // The visual registry controls no Gallery page attaches: the instruments
    // and the plots, and the wizard, callout, modal layer, help viewer,
    // business card and window capsule controls, each placed bare (a callout
    // and a modal layer not shown).
    place(*root, make_control<Sparkline>(StableId("off-tree.sparkline")), Rect{670.0, 390.0, 160.0, 30.0});
    place(*root, make_control<ValueBar>(StableId("off-tree.value-bar")), Rect{850.0, 390.0, 160.0, 24.0});
    place(*root, make_control<PlotView>(StableId("off-tree.plot-view")), Rect{670.0, 430.0, 300.0, 150.0});
    place(*root, make_control<WizardPage>(StableId("off-tree.wizard-page")), Rect{990.0, 430.0, 200.0, 100.0});
    place(*root, make_control<Callout>(StableId("off-tree.callout")), Rect{670.0, 600.0, 200.0, 80.0});
    place(*root, make_control<ModalLayer>(StableId("off-tree.modal-layer")), Rect{890.0, 600.0, 160.0, 80.0});
    place(*root, make_control<HelpBookViewer>(StableId("off-tree.help-book-viewer")), Rect{1060.0, 600.0, 200.0, 190.0});
    place(*root, make_control<BusinessCard>(StableId("off-tree.business-card")), Rect{990.0, 60.0, 272.0, 164.0});
    // The 3D plot, bare, and the window capsule as the surface window
    // manager's title strip shows it: not interactive, so its group and its
    // three section buttons publish but offer no action. An interactive
    // capsule's presses only raise requests to its program, which change
    // nothing the semantic tree shows (window_capsule_tests covers them).
    place(*root, make_control<Plot3DView>(StableId("off-tree.plot3d-view")), Rect{990.0, 240.0, 270.0, 170.0});
    const std::shared_ptr<WindowCapsule> capsule = make_control<WindowCapsule>(StableId("off-tree.window-capsule"));
    (*capsule).set_interactive(false);
    place(*root, capsule, Rect{1060.0, 10.0, 80.0, 20.0});
    // CompositeControl, made only from a definition: a composite made from
    // one publishes the registry entry's node.
    const std::span<const CompositeChildType> no_child_types{};
    const CompositeLoadResult chip =
        load_composite_definition("coverage-chip.control", coverage_chip_document, no_child_types);
    if (!chip) throw std::runtime_error("the coverage composite is refused");
    place(*root, make_control<CompositeControl>(StableId("off-tree.composite"), chip.definition),
          Rect{1060.0, 545.0, 160.0, 40.0});
    constexpr std::string_view svg =
        "<svg width='160' height='80'><circle cx='40' cy='40' r='32' fill='#287d83'/>"
        "<path d='M88 24H148M88 40H140M88 56H128' stroke='#24545b' stroke-width='5'/></svg>";
    const std::span<const char> svg_bytes(svg.data(), svg.size());
    const VectorReadResult read = VectorDrawing::read_item(std::as_bytes(svg_bytes), {});
    if (!read.drawing || (*read.drawing).skipped_content()) {
        throw std::runtime_error("the semantic SVG fixture did not read completely");
    }
    const std::shared_ptr<SvgItem> item = make_control<SvgItem>(StableId("off-tree.svg-item"), read.drawing);
    (*item).accessible_name = "SVG illustration";
    place(*root, item, Rect{670.0, 700.0, 160.0, 80.0});
    const Size size{1280.0, 820.0};
    std::unique_ptr<Window> window = std::make_unique<Window>(root, size);
    return window;
}

std::unique_ptr<Window> make_window(std::string_view page) {
    if (page == off_tree_page) return make_off_tree_fixture();
    std::unique_ptr<Window> window = gallery::make_gallery(test_support::gallery_program_of(page));
    return window;
}

// Every visual registry control publishes a node of its own, except those
// unexposed_entries lists, which publish none. Returns the disagreement, or
// an empty string.
std::string registry_coverage(const Report& report) {
    std::size_t controls = 0;
    std::size_t exposed = 0;
    std::string missing;
    std::string stale;
    for (const gallery::CatalogEntry& entry : gallery::control_catalog) {
        if (listed(nonvisual_entries, entry.id)) continue;
        ++controls;
        const std::map<std::string, std::size_t>::const_iterator found = report.own_nodes.find(std::string(entry.id));
        const bool own_node = found != report.own_nodes.end() && (*found).second != 0U;
        if (own_node) ++exposed;
        const bool unexposed = listed(unexposed_entries, entry.id);
        if (!own_node && !unexposed) missing += " " + std::string(entry.id);
        if (own_node && unexposed) stale += " " + std::string(entry.id);
    }
    std::cout << "registry coverage: " << exposed << " of " << controls
              << " visual registry controls publish their own node; " << unexposed_entries.size()
              << " are presentational (" << nonvisual_entries.size() << " nonvisual entries excluded)\n";
    std::string disagreement;
    if (!missing.empty()) disagreement += "registry controls that publish no node:" + missing;
    if (!stale.empty()) disagreement += " unexposed_entries lists exposed controls:" + stale;
    return disagreement;
}

// -- the actions -------------------------------------------------------------

enum class ActionOutcome : std::uint8_t { changed, refused, unobserved, lost };

const char* outcome_name(ActionOutcome outcome) noexcept {
    switch (outcome) {
    case ActionOutcome::changed: return "changed";
    case ActionOutcome::refused: return "refused";
    case ActionOutcome::unobserved: return "no observable change";
    case ActionOutcome::lost: return "node lost";
    }
    return "unknown";
}

struct ActionResult final {
    std::string key;
    std::string evidence;
    ActionOutcome outcome{ActionOutcome::unobserved};
};

// The node a candidate names in `nodes` and its scope: the nearest
// control-backed node at or above it, or null.
struct NamedNode final {
    const SemanticNode* node{};
    const SemanticNode* scope{};
};

NamedNode find_named(const std::vector<SemanticNode>& nodes, std::string_view scope_id, std::string_view stable_id,
                     const SemanticNode* current_scope) {
    for (const SemanticNode& node : nodes) {
        const SemanticNode* node_scope = current_scope;
        if (control_backed(node)) node_scope = &node;
        const std::string_view node_scope_id =
            node_scope == nullptr ? std::string_view() : std::string_view((*node_scope).stable_id);
        if (node.stable_id == stable_id && node_scope_id == scope_id) {
            const NamedNode named{&node, node_scope};
            return named;
        }
        const NamedNode found = find_named(node.children, scope_id, stable_id, node_scope);
        if (found.node != nullptr) return found;
    }
    return NamedNode{};
}
NamedNode find_named(std::vector<SemanticNode>&&, std::string_view, std::string_view, const SemanticNode*) = delete;

// Performs `action` on a named node as the Windows adapter does
// (SemanticSource::perform): a node with no control-backed node above it by
// its stable ID, otherwise through its scope's runtime ID and, for a
// virtual child, the child's stable ID.
bool perform_as_adapter(Window& window, const NamedNode& named, SemanticAction action) {
    const SemanticNode& node = *named.node;
    if (named.scope == nullptr) {
        const bool handled = window.perform_semantic_action(node.stable_id, action);
        return handled;
    }
    const RuntimeId scope{(*named.scope).runtime_id};
    std::string_view virtual_child;
    if (named.scope != named.node) virtual_child = node.stable_id;
    const bool handled = window.perform_semantic_action(scope, virtual_child, action);
    return handled;
}

void press_escape(Window& window) {
    KeyEvent down;
    down.action = KeyAction::down;
    down.physical_key = PhysicalKey::escape;
    static_cast<void>(window.dispatch_key(down));
    KeyEvent up;
    up.action = KeyAction::up;
    up.physical_key = PhysicalKey::escape;
    static_cast<void>(window.dispatch_key(up));
}

// Closes overlays an action opened, so the page's root set is restored.
void close_overlays(Window& window, std::size_t baseline_roots) {
    for (int attempt = 0; attempt < maximum_overlay_closes; ++attempt) {
        const SemanticSnapshot snapshot = window.semantic_snapshot();
        const bool open = snapshot.roots.size() > baseline_roots || window.focus_scope_depth() != 0U;
        if (!open) return;
        press_escape(window);
    }
}

struct ClickCounter final {
    int count{};
    void clicked(ButtonBase&) { ++count; }
};

struct InvocationCounter final {
    int count{};
    void invoked(const CommandInvocation&) { ++count; }
};

// True when an action opened an overlay: the snapshot gained roots or nodes,
// or a focus scope began.
bool overlay_opened(const SemanticSnapshot& before, const SemanticSnapshot& after, std::size_t scopes_before,
                  std::size_t scopes_after) noexcept {
    const bool opened = after.roots.size() > before.roots.size() || after.node_count > before.node_count ||
                        scopes_after > scopes_before;
    return opened;
}

// Undoes a reversible action as the client does and reports whether the
// node's expanded and checked states are back to `before`'s. MSAA performs
// the node's default action again (as it reads now); UI Automation calls
// the reverse pattern method (Toggle again, or the opposite expansion).
bool undo_action(Window& window, const ActionCandidate& candidate, const SemanticNode& before,
                 DefaultKind kind, ClientRules rules) {
    const SemanticSnapshot current = window.semantic_snapshot();
    const NamedNode named = find_named(current.roots, candidate.scope_id, candidate.stable_id, nullptr);
    if (named.node == nullptr) return false;
    DefaultKind undo = kind;
    if (rules == ClientRules::msaa) {
        undo = expected_default(*named.node);
    } else if (kind == DefaultKind::expand || kind == DefaultKind::show_menu) {
        undo = DefaultKind::collapse;
    } else if (kind == DefaultKind::collapse) {
        undo = DefaultKind::expand;
    }
    const std::optional<SemanticAction> action = adapter_action(*named.node, undo, rules);
    if (action && !perform_as_adapter(window, named, *action)) return false;
    const SemanticSnapshot restored = window.semantic_snapshot();
    const NamedNode back = find_named(restored.roots, candidate.scope_id, candidate.stable_id, nullptr);
    if (back.node == nullptr) return false;
    const bool expanded = has_semantic_state((*back.node).states, SemanticState::expanded) ==
                          has_semantic_state(before.states, SemanticState::expanded);
    const bool checked = has_semantic_state((*back.node).states, SemanticState::checked) ==
                         has_semantic_state(before.states, SemanticState::checked);
    const bool undone = expanded && checked;
    return undone;
}

// Judges a performed action from the tree before and after it, by the
// client's rules (the two Windows clients' judges, which differ for a radio
// button's press, a composite's focus and which presses are reversed).
ActionResult judge(Window& window, const ActionCandidate& candidate, const SemanticNode& node,
                   const SemanticSnapshot& before, std::size_t scopes_before, std::uint64_t generation_before,
                   const ClickCounter& clicks, const InvocationCounter& invocations, ClientRules rules,
                   bool& reversible) {
    ActionResult result;
    const DefaultKind kind = expected_default(node);
    const SemanticSnapshot after = window.semantic_snapshot();
    const std::size_t scopes_after = window.focus_scope_depth();
    const NamedNode named = find_named(after.roots, candidate.scope_id, candidate.stable_id, nullptr);
    const SemanticNode* changed = named.node;
    const bool checked_before = has_semantic_state(node.states, SemanticState::checked);
    const bool mixed_before = has_semantic_state(node.states, SemanticState::mixed);
    const bool expanded_before = has_semantic_state(node.states, SemanticState::expanded);
    const bool opened = overlay_opened(before, after, scopes_before, scopes_after);
    const bool radio_press = rules == ClientRules::uia && kind == DefaultKind::press &&
                             node.role == SemanticRole::radio_button;
    result.outcome = ActionOutcome::unobserved;
    if (kind == DefaultKind::none) {
        const Control::Ptr control = window.find(node.stable_id);
        const Control::Ptr focused = window.focused_control();
        if (changed != nullptr && has_semantic_state((*changed).states, SemanticState::focused)) {
            result.outcome = ActionOutcome::changed;
            result.evidence = "focused";
        } else if (rules == ClientRules::msaa && control && focused && focused != control &&
                   (*control).contains(*focused)) {
            // A composite that is not focusable moved focus to an inner
            // control the semantic tree does not publish.
            result.outcome = ActionOutcome::changed;
            result.evidence = "focus moved inside, to " + std::string((*focused).stable_id().value());
        }
    } else if (kind == DefaultKind::select || radio_press) {
        const bool selected = rules == ClientRules::uia
                                  ? changed != nullptr && expected_selected(*changed)
                                  : changed != nullptr && has_semantic_state((*changed).states, SemanticState::selected);
        if (selected) {
            result.outcome = ActionOutcome::changed;
            result.evidence = node.role == SemanticRole::radio_button ? "checked" : "selected";
        }
    } else if (kind == DefaultKind::expand || kind == DefaultKind::collapse) {
        if (changed != nullptr && has_semantic_state((*changed).states, SemanticState::expanded) != expanded_before) {
            result.outcome = ActionOutcome::changed;
            result.evidence = expanded_before ? "collapsed" : "expanded";
        } else if (kind == DefaultKind::expand && opened) {
            result.outcome = ActionOutcome::changed;
            result.evidence = "an overlay opened";
        }
    } else if (kind == DefaultKind::show_menu) {
        if (opened) {
            result.outcome = ActionOutcome::changed;
            result.evidence = "an overlay opened";
        } else if (changed != nullptr && has_semantic_state((*changed).states, SemanticState::expanded)) {
            result.outcome = ActionOutcome::changed;
            result.evidence = "expanded";
        }
    } else if (changed != nullptr &&
               (has_semantic_state((*changed).states, SemanticState::checked) != checked_before ||
                has_semantic_state((*changed).states, SemanticState::mixed) != mixed_before)) {
        result.outcome = ActionOutcome::changed;
        result.evidence = has_semantic_state((*changed).states, SemanticState::checked) ? "checked" : "unchecked";
    } else if (clicks.count == 1) {
        result.outcome = ActionOutcome::changed;
        result.evidence = "clicked raised once";
    } else if (invocations.count == 1) {
        result.outcome = ActionOutcome::changed;
        result.evidence = "its command invoked once";
    } else if (opened) {
        result.outcome = ActionOutcome::changed;
        result.evidence = "an overlay opened";
    } else if (window.semantic_generation() != generation_before) {
        result.outcome = ActionOutcome::changed;
        result.evidence = "the semantic tree changed";
    }
    if (clicks.count > 1) {
        result.outcome = ActionOutcome::unobserved;
        result.evidence = "clicked raised " + std::to_string(clicks.count) + " times";
    }
    const bool reversed_press = rules == ClientRules::msaa ? is_check_role(node.role) : expects_toggle(node);
    reversible = result.outcome == ActionOutcome::changed &&
                 (kind == DefaultKind::expand || kind == DefaultKind::collapse ||
                  (kind == DefaultKind::press && reversed_press)) &&
                 changed != nullptr && result.evidence != "an overlay opened";
    return result;
}

// Performs one candidate's default action in `window`, whose page is shown,
// and judges it.
ActionResult perform_candidate(Window& window, const std::string& key, const ActionCandidate& candidate,
                               ClientRules rules) {
    const SemanticSnapshot before = window.semantic_snapshot();
    const std::size_t baseline_roots = before.roots.size();
    const NamedNode named = find_named(before.roots, candidate.scope_id, candidate.stable_id, nullptr);
    ActionResult result;
    result.key = key;
    if (named.node == nullptr) {
        result.outcome = ActionOutcome::lost;
        result.evidence = "the node is not in the tree when its page is shown again";
        return result;
    }
    const SemanticNode node = *named.node;
    const DefaultKind kind = expected_default(node);
    ClickCounter clicks;
    InvocationCounter invocations;
    SubscriptionToken click_subscription;
    SubscriptionToken invocation_subscription;
    const Control::Ptr control = window.find(node.stable_id);
    const std::shared_ptr<ButtonBase> button = std::dynamic_pointer_cast<ButtonBase>(control);
    if (button) {
        click_subscription =
            (*button).clicked().subscribe(Delegate<ButtonBase&>::bind<ClickCounter, &ClickCounter::clicked>(clicks));
    }
    // A colour picker's press commits its colour again through its command,
    // which changes no state when the colour is the same.
    const std::shared_ptr<RibbonColorPicker> picker = std::dynamic_pointer_cast<RibbonColorPicker>(control);
    if (picker && (*picker).command.read()) {
        const std::shared_ptr<Command>& command = (*(*picker).command.read()).command();
        invocation_subscription = (*command).invoked().subscribe(
            Delegate<const CommandInvocation&>::bind<InvocationCounter, &InvocationCounter::invoked>(invocations));
    }
    const std::uint64_t generation_before = window.semantic_generation();
    const std::size_t scopes_before = window.focus_scope_depth();
    const std::optional<SemanticAction> action = adapter_action(node, kind, rules);
    if (action && !perform_as_adapter(window, named, *action)) {
        result.outcome = ActionOutcome::refused;
        result.evidence = std::string("Window::perform_semantic_action refused ") + semantic_action_name(*action);
        close_overlays(window, baseline_roots);
        return result;
    }
    bool reversible = false;
    const ActionResult judged = judge(window, candidate, node, before, scopes_before, generation_before, clicks,
                                      invocations, rules, reversible);
    result.outcome = judged.outcome;
    result.evidence = judged.evidence;
    click_subscription = SubscriptionToken{};
    invocation_subscription = SubscriptionToken{};
    if (reversible) {
        const bool undone = undo_action(window, candidate, node, kind, rules);
        result.evidence += undone ? ", then restored" : ", but not restored";
        if (!undone) result.outcome = ActionOutcome::unobserved;
    }
    close_overlays(window, baseline_roots);
    return result;
}

// One action to perform: a candidate and its key in its candidate map.
struct ActionJob final {
    const std::string* key;
    const ActionCandidate* candidate;
};

// Performs each job in turn in one fresh window, appending one result per
// job.
void run_jobs(std::string_view page, const std::vector<ActionJob>& jobs, ClientRules rules,
              std::vector<ActionResult>& results) {
    std::unique_ptr<Window> window = make_window(page);
    for (const ActionJob& job : jobs) {
        if (!show_page(*window, page)) throw std::runtime_error("a Gallery page cannot be selected: " + std::string(page));
        (*window).perform_layout();
        results.push_back(perform_candidate(*window, *job.key, *job.candidate, rules));
    }
}

// Performs every candidate of `page` in one fresh window. An action whose
// change was not seen may have met an earlier action's effects; it runs
// again alone in a fresh window, and that result stands (both clients'
// rule).
void perform_page_actions(Report& report, const std::map<std::string, ActionCandidate>& candidates,
                          std::string_view page, ClientRules rules) {
    std::vector<ActionJob> jobs;
    for (const std::pair<const std::string, ActionCandidate>& entry : candidates) {
        if (entry.second.page != page) continue;
        jobs.push_back(ActionJob{&entry.first, &entry.second});
    }
    if (jobs.empty()) return;
    std::vector<ActionResult> results;
    run_jobs(page, jobs, rules, results);
    for (std::size_t index = 0; index < jobs.size(); ++index) {
        ++report.actions;
        if (results[index].outcome == ActionOutcome::changed) continue;
        const std::vector<ActionJob> alone{jobs[index]};
        std::vector<ActionResult> isolated;
        run_jobs(page, alone, rules, isolated);
        if (isolated[0].outcome == ActionOutcome::changed) continue;
        const ActionCandidate& candidate = *jobs[index].candidate;
        std::string what = std::string(rules_name(rules)) + " default action of " + *jobs[index].key + ": " +
                           outcome_name(isolated[0].outcome);
        if (!isolated[0].evidence.empty()) what += " (" + isolated[0].evidence + ")";
        what += ", alone in a fresh window, after \"" + std::string(outcome_name(results[index].outcome));
        if (!results[index].evidence.empty()) what += ", " + results[index].evidence;
        what += "\" in the page's window";
        fail(report, page, candidate.stable_id, std::move(what));
    }
}

void perform_all_actions(Report& report, const std::map<std::string, ActionCandidate>& candidates,
                         ClientRules rules) {
    for (const test_support::GalleryProgramTable& shown : test_support::gallery_programs()) {
        for (const std::string_view page : test_support::walked_gallery_pages(shown.pages)) {
            perform_page_actions(report, candidates, page, rules);
        }
    }
    perform_page_actions(report, candidates, off_tree_page, rules);
}

// Asks each of `offers` to take focus on `page` of `window`, as a client asks
// (perform_as_adapter), and returns those refused. A node the page publishes
// only in some states (one the walk's actions left) is not asked; `asked`
// counts the others.
std::vector<FocusOffer> ask_focus_offers(Window& window, std::string_view page, const std::vector<FocusOffer>& offers,
                                         std::size_t& asked) {
    if (!show_page(window, page)) throw std::runtime_error("a Gallery page cannot be selected: " + std::string(page));
    window.perform_layout();
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    const std::size_t baseline_roots = snapshot.roots.size();
    std::vector<FocusOffer> refused;
    for (const FocusOffer& offer : offers) {
        const NamedNode named = find_named(snapshot.roots, offer.scope_id, offer.stable_id, nullptr);
        if (named.node == nullptr) continue;
        ++asked;
        if (!perform_as_adapter(window, named, SemanticAction::focus)) refused.push_back(offer);
        if (window.focus_scope_depth() != 0U) close_overlays(window, baseline_roots);
    }
    return refused;
}

// Every node that offers focus takes it when asked: an action a node
// publishes and the window refuses is one a client reads, tries and sees
// fail (a DockSite with no seam offered focus it could not take). The
// default actions above try one node per control type and role; this tries
// them all. It runs last, in windows of its own: focus moved here is left
// where it lands.
//
// Focus selects, and a page answers a selection: a folder's files replace
// the last folder's, a dock tab hides its neighbour. A node refused after
// others took focus may be one that is no longer there, so the refused are
// asked again in a new window. The first asked there meets the page as it
// was published, and its refusal is a fault; each round settles at least
// that one.
void check_page_focus_offers(Report& report, Window& window, std::string_view page) {
    std::vector<FocusOffer> offers;
    for (const FocusOffer& offer : report.focus_offers) {
        if (offer.page == page) offers.push_back(offer);
    }
    std::vector<FocusOffer> refused = ask_focus_offers(window, page, offers, report.focus_offers_asked);
    while (!refused.empty()) {
        const std::unique_ptr<Window> fresh = make_window(page);
        std::size_t asked_again = 0U;
        std::vector<FocusOffer> again = ask_focus_offers(*fresh, page, refused, asked_again);
        if (asked_again != refused.size()) {
            fail(report, page, refused.front().stable_id, "a new window does not publish every node asked again");
            return;
        }
        const FocusOffer& first = refused.front();
        if (!again.empty() && again.front().scope_id == first.scope_id && again.front().stable_id == first.stable_id) {
            fail(report, page, first.stable_id,
                 "offers the focus action, and Window::perform_semantic_action refuses it in a new window");
            again.erase(again.begin());
        }
        refused = std::move(again);
    }
}

void check_focus_offers(Report& report) {
    for (const test_support::GalleryProgramTable& shown : test_support::gallery_programs()) {
        std::unique_ptr<Window> gallery_window = gallery::make_gallery(shown.program);
        for (const std::string_view page : test_support::walked_gallery_pages(shown.pages)) {
            check_page_focus_offers(report, *gallery_window, page);
        }
    }
    std::unique_ptr<Window> off_tree = make_off_tree_fixture();
    check_page_focus_offers(report, *off_tree, off_tree_page);
}

} // namespace

int main() {
    try {
        Report report;
        for (const test_support::GalleryProgramTable& shown : test_support::gallery_programs()) {
            std::unique_ptr<Window> gallery_window = gallery::make_gallery(shown.program);
            for (const std::string_view page : test_support::walked_gallery_pages(shown.pages)) {
                walk_page(*gallery_window, report, page);
            }
            // The toast's page is one of the Controls program's.
            if (!test_support::is_graphics_page(shown.pages.front().id)) walk_toast(*gallery_window, report);
        }
        {
            std::unique_ptr<Window> off_tree = make_off_tree_fixture();
            walk_page(*off_tree, report, off_tree_page);
        }
        const std::string coverage = registry_coverage(report);
        perform_all_actions(report, report.msaa_candidates, ClientRules::msaa);
        perform_all_actions(report, report.uia_candidates, ClientRules::uia);
        check_focus_offers(report);
        std::cout << "semantic Gallery: " << report.pages << " pages, " << report.nodes << " nodes, "
                  << report.positioned << " positioned, " << report.controller_relations
                  << " tab-to-panel relations; default actions " << report.msaa_candidates.size()
                  << " (MSAA rules) + " << report.uia_candidates.size() << " (UI Automation rules) = "
                  << report.actions << " performed; focus offers " << report.focus_offers_asked << " of "
                  << report.focus_offers.size() << " asked\n";
        if (!coverage.empty()) fail(report, "", "", coverage);
        if (!report.failures.empty()) {
            for (const Failure& failure : report.failures) {
                std::cerr << "gui_forms_semantic_gallery_tests: " << failure.page << " " << failure.stable_id << ": "
                          << failure.what << '\n';
            }
            std::cerr << report.failures.size() << " failures\n";
            return 1;
        }
        std::cout << "gui_forms_semantic_gallery_tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "gui_forms_semantic_gallery_tests: " << error.what() << '\n';
        return 1;
    }
}
