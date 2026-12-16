// Accessibility lints over every Gallery page, headless, read from
// Window::semantic_snapshot and the window's own focus order. Each lint is
// a class gate: it holds every control family the Gallery shows to one
// rule, so a new control or page that breaks the rule fails here.
// - names (WCAG 4.1.2): every operable node and every image or figure has
//   an accessible name;
// - label in name (WCAG 2.5.3): a button's or label's visible text is part
//   of its accessible name;
// - target size (WCAG 2.5.8, minimum; the owner's rule, 2026-12-15): every
//   press or select target is at least 24 by 24 units, or no other target
//   lies inside the 24-unit circle on its centre (check_target_sizes);
// - touch target size (the owner's R1 to R6, 2026-12-15): every small
//   target's touch region, its box and owned band, is 24 by 24, or the
//   24-unit circle on its centre touches no other target's region
//   (check_touch_target_sizes);
// - named actions: every node with an action has a name
//   (check_named_actions);
// - keyboard reach and no trap (WCAG 2.1.1, 2.1.2): Tab around
//   the window reaches every focusable control the page shows, and comes
//   back to where it started; an item of a toolbar (a roving composite:
//   one Tab stop, the items reached by the arrow keys) counts as reached
//   when the Right arrow from the toolbar's Tab stop reaches it, and a
//   control inside a container declaring selection navigation
//   (KeyboardNavigation::selection: a property list's rows) when Tab from
//   the container reaches it once the container's keys select its item;
// - reflow at text scale 2 (WCAG 1.4.4): at PresentationSettings::
//   text_scale 2 every page lays out, every focusable control keeps a
//   non-empty box, and Tab still reaches them all.
// Failures are printed by page and stable ID.
//
// Execution context: one thread, the window's UI thread; the window is
// headless (no host session) and owned by main.

#include "gallery.hpp"
#include "gallery_page_specs.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/controls/button_base.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/semantics/guidelines/window_guidelines.hpp"
#include "gui_forms/semantics/types/semantic_types.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"

#include <algorithm>
#include <utility>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;

struct Failure final {
    std::string lint;
    std::string page;
    std::string stable_id;
    std::string what;
};

struct Report final {
    std::vector<Failure> failures;
    std::size_t pages{};
    std::size_t named{};
    std::size_t labelled{};
    std::size_t targets{};
    std::size_t stops{};
    // The relations followed and the landmarks and tab statuses seen
    // (gui-study items 6 to 8 and 30).
    std::size_t relations{};
    std::set<std::string> landmarks{};
    std::set<std::string> tab_statuses{};
};

void fail(Report& report, std::string_view lint, std::string_view page, std::string_view stable_id,
          std::string what) {
    Failure failure;
    failure.lint = std::string(lint);
    failure.page = std::string(page);
    failure.stable_id = std::string(stable_id);
    failure.what = std::move(what);
    report.failures.push_back(std::move(failure));
}

bool enabled(const SemanticNode& node) noexcept {
    return has_semantic_state(node.states, SemanticState::enabled);
}

bool shown(const SemanticNode& node) noexcept {
    return !node.clipped && node.bounds.width > 0.0 && node.bounds.height > 0.0;
}

// The roles a user operates or reads as content, which must carry a name.
bool needs_name(SemanticRole role) noexcept {
    switch (semantic_role_fallback(role)) {
    case SemanticRole::button:
    case SemanticRole::check_box:
    case SemanticRole::radio_button:
    case SemanticRole::link:
    case SemanticRole::text_box:
    case SemanticRole::combo_box:
    case SemanticRole::slider:
    case SemanticRole::numeric_field:
    case SemanticRole::list:
    case SemanticRole::tree:
    case SemanticRole::table:
    case SemanticRole::tree_grid:
    case SemanticRole::tab:
    case SemanticRole::menu_item:
    case SemanticRole::menu_bar_item:
    case SemanticRole::split_button:
    case SemanticRole::menu_button:
    case SemanticRole::date_picker:
    case SemanticRole::progress_bar:
    case SemanticRole::meter:
    case SemanticRole::image:
    case SemanticRole::figure:
    case SemanticRole::dialog: return true;
    default: return false;
    }
}

// The node is a pointer target: it is pressed, toggled, selected, opened or
// closed by a click.
bool pointer_target(const SemanticNode& node) {
    for (const SemanticAction action : node.actions) {
        if (action == SemanticAction::press || action == SemanticAction::select || action == SemanticAction::expand ||
            action == SemanticAction::collapse || action == SemanticAction::close) {
            return true;
        }
    }
    return false;
}

struct PageWalk final {
    Window& window;
    Report& report;
    std::string_view page;
    std::vector<const SemanticNode*> targets;
    std::vector<const SemanticNode*> focusable;
    // At the same positions as `focusable`: the nearest toolbar the node
    // lies in (a composite whose items share one Tab stop and are reached
    // by the arrow keys: a command bar, a shelf bar), or null.
    std::vector<const SemanticNode*> composites;
};

void check_name(PageWalk& walk, const SemanticNode& node) {
    if (!needs_name(node.role) || !shown(node)) return;
    ++walk.report.named;
    if (node.name.empty()) {
        fail(walk.report, "names", walk.page, node.stable_id,
             std::string("a ") + semantic_role_name(node.role) + " without an accessible name");
    }
}

// A node a control publishes about itself (not a virtual child, not the
// client node).
bool control_backed(const SemanticNode& node) noexcept {
    const bool backed = node.runtime_id != 0U && !is_virtual_semantic_runtime_id(node.runtime_id);
    return backed;
}

// The words of a text, for the label-in-name comparison (WCAG 2.5.3's
// understanding): its ASCII letters and digits, lower case, in runs joined
// by single spaces. Symbols and punctuation (a "+" or "<" key, a ring
// glyph, a minus sign) are no words, so they neither need to be in the
// name nor break a match.
std::string label_words(std::string_view text) {
    std::string result;
    bool space = false;
    for (const char raw : text) {
        const unsigned char character = static_cast<unsigned char>(raw);
        if (character >= 0x80U || std::isalnum(character) == 0) {
            space = !result.empty();
            continue;
        }
        if (space) result.push_back(' ');
        space = false;
        result.push_back(static_cast<char>(std::tolower(character)));
    }
    return result;
}

// The text a button or label shows: its text without the mnemonic marker.
// A label's case transform is left out; the name comparison folds case.
std::string shown_text(const std::string& text, const bool use_mnemonic) {
    return use_mnemonic ? parse_mnemonic_text(text).display_text : text;
}

void check_label_in_name(PageWalk& walk, const SemanticNode& node) {
    if (!control_backed(node) || node.name.empty()) return;
    const Control::Ptr control = walk.window.find(node.stable_id);
    if (!control) return;
    std::string visible;
    if (const ButtonBase* button = dynamic_cast<const ButtonBase*>(control.get())) {
        visible = shown_text((*button).text.read(), (*button).use_mnemonic.read());
    } else if (const Label* label = dynamic_cast<const Label*>(control.get())) {
        // A static text is no user interface component (2.5.3 names
        // components): a readout named by its caption shows its value.
        if (node.role == SemanticRole::static_text) return;
        visible = shown_text((*label).text.read(), (*label).use_mnemonic.read());
    } else {
        return;
    }
    const std::string text = label_words(visible);
    if (text.empty()) return;
    // The text is the control's value, not its label (a property editor's
    // "True").
    if (!node.value.empty() && label_words(node.value) == text) return;
    ++walk.report.labelled;
    if (label_words(node.name).find(text) == std::string::npos) {
        fail(walk.report, "label in name", walk.page, node.stable_id,
             "the visible text \"" + visible + "\" is not part of the name \"" + node.name + "\"");
    }
}

// recursion-bound: maximum_control_tree_depth + maximum_virtual_semantic_depth (80 levels); about 96 bytes of stack
// per level.
void walk_node(PageWalk& walk, const SemanticNode& node, const SemanticNode* composite) {
    check_name(walk, node);
    check_label_in_name(walk, node);
    if (enabled(node) && shown(node) && pointer_target(node)) walk.targets.push_back(&node);
    const bool focusable = control_backed(node) && enabled(node) && shown(node) &&
                           has_semantic_state(node.states, SemanticState::focusable);
    // A radio button and a tab are reached by the arrow keys inside their
    // group, which is the one Tab stop.
    if (focusable && node.role != SemanticRole::radio_button && node.role != SemanticRole::tab) {
        walk.focusable.push_back(&node);
        walk.composites.push_back(composite);
    }
    const SemanticNode* const inner = node.role == SemanticRole::toolbar ? &node : composite;
    for (const SemanticNode& child : node.children) walk_node(walk, child, inner);
}

// The library's guideline checks that need no pixels (gui-study item 16):
// target size by the owner's rule (24 by 24, or smaller with no other target
// inside the 24-unit circle on its centre) and a name on every node with an
// action.
void check_guidelines(PageWalk& walk, const SemanticSnapshot& snapshot) {
    walk.report.targets += walk.targets.size();
    std::vector<WindowGuidelineFinding> findings{};
    check_target_sizes(snapshot, findings);
    check_touch_target_sizes(snapshot, findings);
    check_named_actions(snapshot, findings);
    for (const WindowGuidelineFinding& finding : findings) {
        const std::string_view lint = finding.check == "target_size"         ? "target size"
                                      : finding.check == "touch_target_size" ? "touch target size"
                                                                             : "named actions";
        fail(walk.report, lint, walk.page, finding.stable_id, finding.detail);
    }
}

// Whether `id` names `composite`'s control or one inside it.
bool inside_composite(Window& window, const SemanticNode& composite, const std::string& id) {
    const Control::Ptr outer = window.find(composite.stable_id);
    const Control::Ptr inner = window.find(id);
    const bool inside = outer && inner && (*outer).contains(*inner);
    return inside;
}

// Roving focus (WCAG 2.1.1 through a composite's one Tab stop): from the
// item of `composite` that Tab reached, the Right arrow pressed once per
// item and once more, adding to `arrowed` every control it focuses. False
// when Tab reached none of its items: the composite has no Tab stop.
bool arrow_through(Window& window, const SemanticNode& composite, const std::set<std::string>& visited,
                   std::size_t items, std::set<std::string>& arrowed) {
    std::string start;
    for (const std::string& id : visited) {
        if (inside_composite(window, composite, id)) {
            start = id;
            break;
        }
    }
    if (start.empty()) return false;
    const Control::Ptr first = window.find(start);
    if (!first || !window.request_focus(first)) return false;
    arrowed.insert(start);
    for (std::size_t press = 0U; press <= items; ++press) {
        static_cast<void>(window.dispatch_key({KeyAction::down, PhysicalKey::right}));
        static_cast<void>(window.dispatch_key({KeyAction::up, PhysicalKey::right}));
        const Control::Ptr focused = window.focused_control();
        if (focused) arrowed.insert(std::string((*focused).stable_id().value()));
    }
    return true;
}

// The nearest control above `id`'s that declares selection navigation
// (KeyboardNavigation::selection), or null.
Control::Ptr selection_container(Window& window, const std::string& id) {
    const Control::Ptr control = window.find(id);
    if (!control) return {};
    for (Control::Ptr ancestor = (*control).parent(); ancestor; ancestor = (*ancestor).parent()) {
        if ((*ancestor).keyboard_navigation() == KeyboardNavigation::selection) return ancestor;
    }
    return {};
}

// Selection navigation (WCAG 2.1.1 through a container's documented keys):
// from the container's Tab stop, Home and then Down until a Down moves
// nothing (or `items` presses); after each, Tab while the focus stays inside
// the container, adding to `selected` every control it focuses. False when
// Tab never stopped at the container.
bool select_through(Window& window, const Control::Ptr& container, const std::set<std::string>& visited,
                    std::size_t items, std::set<std::string>& selected) {
    if (visited.count(std::string((*container).stable_id().value())) == 0U) return false;
    for (std::size_t press = 0U; press <= items; ++press) {
        if (!window.request_focus(container)) return false;
        const std::uint32_t key = press == 0U ? PhysicalKey::home : PhysicalKey::down;
        const bool moved = window.dispatch_key({KeyAction::down, key});
        static_cast<void>(window.dispatch_key({KeyAction::up, key}));
        if (press != 0U && !moved) break;
        window.perform_layout();
        for (std::size_t step = 0U; step < 8U; ++step) {
            if (!window.move_focus(true)) break;
            window.perform_layout();
            const Control::Ptr focused = window.focused_control();
            if (!focused || !(*container).contains(*focused)) break;
            selected.insert(std::string((*focused).stable_id().value()));
        }
    }
    return true;
}

// Tab through the window from where focus is: every focusable control is visited,
// and the walk comes back to the first control it focused (no trap). An item
// of a toolbar Tab does not stop at counts as reached when the arrow keys
// reach it from the toolbar's Tab stop (roving focus).
void check_keyboard_reach(PageWalk& walk, std::string_view lint) {
    Window& window = walk.window;
    std::set<std::string> visited;
    const std::size_t limit = walk.focusable.size() * 2U + 64U;
    std::string first;
    bool returned = false;
    for (std::size_t step = 0U; step < limit; ++step) {
        if (!window.move_focus(true)) break;
        const Control::Ptr focused = window.focused_control();
        if (!focused) break;
        const std::string id((*focused).stable_id().value());
        if (first.empty()) {
            first = id;
        } else if (id == first) {
            returned = true;
            break;
        }
        visited.insert(id);
    }
    walk.report.stops += visited.size();
    if (!first.empty() && !returned) {
        fail(walk.report, lint, walk.page, first, "Tab never comes back to the first control: focus is trapped");
    }
    std::vector<std::size_t> unreached;
    for (std::size_t position = 0U; position < walk.focusable.size(); ++position) {
        const SemanticNode* const node = walk.focusable[position];
        // A control focuses its own focus target (a composite's inner box);
        // the node's control or one inside it counts.
        bool reached = visited.count((*node).stable_id) != 0U;
        const Control::Ptr control = window.find((*node).stable_id);
        if (!reached && control) {
            for (const std::string& id : visited) {
                const Control::Ptr visit = window.find(id);
                if (visit && (*control).contains(*visit)) {
                    reached = true;
                    break;
                }
            }
        }
        if (!reached) unreached.push_back(position);
    }
    // Roving focus: each toolbar with an unreached item is walked once with
    // the arrow keys from its Tab stop.
    std::set<std::string> walked;
    std::set<std::string> arrowed;
    std::set<std::string> selected;
    for (const std::size_t position : unreached) {
        const SemanticNode* const node = walk.focusable[position];
        const SemanticNode* const composite = walk.composites[position];
        bool reached = false;
        if (composite != nullptr && !(*composite).stable_id.empty()) {
            if (walked.insert((*composite).stable_id).second) {
                const std::size_t items = static_cast<std::size_t>(std::count(walk.composites.begin(),
                                                                              walk.composites.end(), composite));
                if (!arrow_through(window, *composite, visited, items, arrowed)) {
                    fail(walk.report, lint, walk.page, (*composite).stable_id,
                         "Tab reaches no item of this toolbar: it has no Tab stop");
                }
            }
            reached = arrowed.count((*node).stable_id) != 0U;
        }
        if (!reached) {
            // Selection navigation: each container declaring it is walked
            // once with its keys from its Tab stop.
            const Control::Ptr container = selection_container(window, (*node).stable_id);
            if (container) {
                const std::string container_id((*container).stable_id().value());
                if (walked.insert(container_id).second &&
                    !select_through(window, container, visited, walk.focusable.size(), selected)) {
                    fail(walk.report, lint, walk.page, container_id,
                         "Tab never stops at this selection container");
                }
                reached = selected.count((*node).stable_id) != 0U;
            }
        }
        if (!reached) fail(walk.report, lint, walk.page, (*node).stable_id, "Tab never reaches this control");
    }
}

// Every node's identity, so a relation can be checked to land.
// recursion-bound: maximum_control_tree_depth + maximum_virtual_semantic_depth (80 levels); about 64 bytes of stack
// per level.
void collect_identities(const SemanticNode& node, std::set<std::string>& identities) {
    if (!node.stable_id.empty()) identities.insert(node.stable_id);
    for (const SemanticNode& child : node.children) collect_identities(child, identities);
}

void check_relation(Report& report, std::string_view page, const SemanticNode& node, std::string_view relation,
                    const std::string& target, const std::set<std::string>& identities) {
    ++report.relations;
    if (target == node.stable_id) {
        fail(report, "relations", page, node.stable_id, std::string(relation) + " names the node itself");
    } else if (identities.count(target) == 0U) {
        fail(report, "relations", page, node.stable_id,
             std::string(relation) + " names \"" + target + "\", which no node of the window has");
    }
}

// The class of a dangling or one-sided relation (gui-study items 5 to 7):
// every labelled-by, label-for, described-by, error-by, controlled and
// controlled-by identity names another published node; error-by is among
// described-by; controlled-by is the inverse of the controlled nodes and
// panels; a tab's panel is labelled (by its tab, or a label of its own).
// Also collects the landmarks and the tabs' item statuses.
// recursion-bound: maximum_control_tree_depth + maximum_virtual_semantic_depth (80 levels); about 128 bytes of stack
// per level.
void check_relations(Report& report, std::string_view page, const SemanticNode& node,
                     const std::set<std::string>& identities,
                     const std::set<std::pair<std::string, std::string>>& controls,
                     const std::set<std::string>& tab_panels) {
    if (!node.stable_id.empty() && node.labelled_by.empty() && tab_panels.count(node.stable_id) != 0U) {
        fail(report, "relations", page, node.stable_id, "a tab's panel publishes no labelled-by");
    }
    if (!node.labelled_by.empty()) check_relation(report, page, node, "labelled-by", node.labelled_by, identities);
    if (!node.label_for.empty()) check_relation(report, page, node, "label-for", node.label_for, identities);
    if (!node.error_by.empty()) {
        check_relation(report, page, node, "error-by", node.error_by, identities);
        if (std::find(node.described_by.begin(), node.described_by.end(), node.error_by) == node.described_by.end()) {
            fail(report, "relations", page, node.stable_id, "error-by is not among described-by");
        }
    }
    for (const std::string& target : node.described_by) {
        check_relation(report, page, node, "described-by", target, identities);
    }
    for (const std::string& target : node.controlled_nodes) {
        check_relation(report, page, node, "controls", target, identities);
    }
    for (const std::string& controller : node.controlled_by) {
        check_relation(report, page, node, "controlled-by", controller, identities);
        if (controls.count(std::make_pair(controller, node.stable_id)) == 0U) {
            fail(report, "relations", page, node.stable_id,
                 "controlled-by names \"" + controller + "\", which does not control it");
        }
    }
    if (node.landmark != SemanticLandmark::none) report.landmarks.insert(semantic_landmark_name(node.landmark));
    if (node.role == SemanticRole::tab && !node.item_status.empty()) report.tab_statuses.insert(node.item_status);
    for (const SemanticNode& child : node.children) {
        check_relations(report, page, child, identities, controls, tab_panels);
    }
}

// recursion-bound: maximum_control_tree_depth + maximum_virtual_semantic_depth (80 levels); about 64 bytes of stack
// per level.
void collect_controls(const SemanticNode& node, std::set<std::pair<std::string, std::string>>& controls,
                      std::set<std::string>& tab_panels) {
    // A tab's panel is among what it controls (SemanticNode::controlled_by
    // inverts controlled_nodes and controlled_panel both).
    if (!node.controlled_panel.empty()) {
        controls.insert(std::make_pair(node.stable_id, node.controlled_panel));
        if (node.role == SemanticRole::tab) tab_panels.insert(node.controlled_panel);
    }
    for (const std::string& target : node.controlled_nodes) controls.insert(std::make_pair(node.stable_id, target));
    for (const SemanticNode& child : node.children) collect_controls(child, controls, tab_panels);
}

void walk_relations(const SemanticSnapshot& snapshot, Report& report, std::string_view page) {
    std::set<std::string> identities;
    std::set<std::pair<std::string, std::string>> controls;
    std::set<std::string> tab_panels;
    for (const SemanticNode& root : snapshot.roots) {
        collect_identities(root, identities);
        collect_controls(root, controls, tab_panels);
    }
    for (const SemanticNode& root : snapshot.roots) {
        check_relations(report, page, root, identities, controls, tab_panels);
    }
}

void walk_page(Window& window, Report& report, std::string_view page) {
    if (!gallery::select_gallery_page(window, page)) {
        throw std::runtime_error("a Gallery page cannot be selected: " + std::string(page));
    }
    window.perform_layout();
    {
        const SemanticSnapshot snapshot = window.semantic_snapshot();
        PageWalk walk{window, report, page, {}, {}, {}};
        for (const SemanticNode& root : snapshot.roots) walk_node(walk, root, nullptr);
        check_guidelines(walk, snapshot);
        check_keyboard_reach(walk, "keyboard reach");
        walk_relations(snapshot, report, page);
    }
    // Reflow at twice the text size.
    window.set_text_scale(2.0);
    window.perform_layout();
    {
        const SemanticSnapshot snapshot = window.semantic_snapshot();
        PageWalk walk{window, report, page, {}, {}, {}};
        for (const SemanticNode& root : snapshot.roots) walk_node(walk, root, nullptr);
        for (const SemanticNode* node : walk.focusable) {
            if ((*node).bounds.width <= 0.0 || (*node).bounds.height <= 0.0) {
                fail(report, "text scale 2", page, (*node).stable_id, "an empty box at text scale 2");
            }
        }
        check_keyboard_reach(walk, "text scale 2 keyboard reach");
    }
    window.set_text_scale(1.0);
    window.perform_layout();
    ++report.pages;
}

} // namespace

int main() {
    try {
        Report report;
        std::unique_ptr<Window> window = gallery::make_gallery();
        for (const gallery::GalleryPageSpec& page : gallery::gallery_pages) walk_page(*window, report, page.id);
        // The shell declares its landmarks, and the docking page shows each
        // status hint kind on its tabs (gui-study items 8 and 30).
        const std::array<std::string_view, 3> landmarks{"main", "navigation", "region"};
        for (const std::string_view landmark : landmarks) {
            if (report.landmarks.count(std::string(landmark)) == 0U) {
                fail(report, "landmarks", "shell", {}, "no " + std::string(landmark) + " landmark is published");
            }
        }
        const std::array<std::string_view, 4> statuses{"3 errors", "Running", "needs attention", "modified"};
        for (const std::string_view status : statuses) {
            if (report.tab_statuses.count(std::string(status)) == 0U) {
                fail(report, "tab status", "docking-panels", {},
                     "no tab publishes the item status \"" + std::string(status) + "\"");
            }
        }
        std::cout << "accessibility Gallery lints: " << report.pages << " pages, " << report.relations
                  << " relations, " << report.named
                  << " named nodes, " << report.labelled << " labelled, " << report.targets << " targets, "
                  << report.stops << " Tab stops\n";
        if (!report.failures.empty()) {
            for (const Failure& failure : report.failures) {
                std::cerr << "gui_forms_accessibility_gallery_lint_tests: " << failure.lint << ": " << failure.page
                          << " " << failure.stable_id << ": " << failure.what << '\n';
            }
            std::cerr << report.failures.size() << " failures\n";
            return 1;
        }
        std::cout << "gui_forms_accessibility_gallery_lint_tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "gui_forms_accessibility_gallery_lint_tests: " << error.what() << '\n';
        return 1;
    }
}
