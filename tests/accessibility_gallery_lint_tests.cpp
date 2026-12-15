// Accessibility lints over every Gallery page, headless, read from
// Window::semantic_snapshot and the window's own focus order. Each lint is
// a class gate: it holds every control family the Gallery shows to one
// rule, so a new control or page that breaks the rule fails here.
// - names (WCAG 4.1.2): every operable node and every image or figure has
//   an accessible name;
// - label in name (WCAG 2.5.3): a button's or label's visible text is part
//   of its accessible name;
// - target size (WCAG 2.5.8, minimum): every pointer target is at least 24
//   by 24 units, or its 24-unit circle reaches no other target;
// - keyboard reach and no trap (WCAG 2.1.1, 2.1.2): Tab around
//   the window reaches every focusable control the page shows, and comes
//   back to where it started;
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
#include "gui_forms/semantics/types/semantic_types.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"

#include <algorithm>
#include <utility>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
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

// WCAG 2.5.8's minimum target, in device-independent units.
constexpr double minimum_target = 24.0;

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

// Lower case, runs of white space as one space, the ends trimmed.
std::string folded(std::string_view text) {
    std::string result;
    bool space = false;
    for (const char raw : text) {
        const unsigned char character = static_cast<unsigned char>(raw);
        if (std::isspace(character) != 0) {
            space = !result.empty();
            continue;
        }
        if (space) result.push_back(' ');
        space = false;
        result.push_back(static_cast<char>(std::tolower(character)));
    }
    return result;
}

struct PageWalk final {
    Window& window;
    Report& report;
    std::string_view page;
    std::vector<const SemanticNode*> targets;
    std::vector<const SemanticNode*> focusable;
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
        visible = shown_text((*label).text.read(), (*label).use_mnemonic.read());
    } else {
        return;
    }
    const std::string text = folded(visible);
    if (text.empty()) return;
    ++walk.report.labelled;
    if (folded(node.name).find(text) == std::string::npos) {
        fail(walk.report, "label in name", walk.page, node.stable_id,
             "the visible text \"" + visible + "\" is not part of the name \"" + node.name + "\"");
    }
}

// recursion-bound: maximum_control_tree_depth + maximum_virtual_semantic_depth (80 levels); about 96 bytes of stack
// per level.
void walk_node(PageWalk& walk, const SemanticNode& node) {
    check_name(walk, node);
    check_label_in_name(walk, node);
    if (enabled(node) && shown(node) && pointer_target(node)) walk.targets.push_back(&node);
    const bool focusable = control_backed(node) && enabled(node) && shown(node) &&
                           has_semantic_state(node.states, SemanticState::focusable);
    // A radio button and a tab are reached by the arrow keys inside their
    // group, which is the one Tab stop.
    if (focusable && node.role != SemanticRole::radio_button && node.role != SemanticRole::tab) {
        walk.focusable.push_back(&node);
    }
    for (const SemanticNode& child : node.children) walk_node(walk, child);
}

double centre_x(const Rect& box) noexcept {
    return box.x + box.width / 2.0;
}
double centre_y(const Rect& box) noexcept {
    return box.y + box.height / 2.0;
}

bool undersized(const Rect& box) noexcept {
    return box.width < minimum_target || box.height < minimum_target;
}

// Whether the circle of minimum_target diameter at `box`'s centre reaches
// `other`.
bool circle_reaches(const Rect& box, const Rect& other) noexcept {
    const double x = centre_x(box);
    const double y = centre_y(box);
    const double nearest_x = std::clamp(x, other.x, other.x + other.width);
    const double nearest_y = std::clamp(y, other.y, other.y + other.height);
    const double distance = std::hypot(x - nearest_x, y - nearest_y);
    const bool reaches = distance < minimum_target / 2.0;
    return reaches;
}

bool circles_overlap(const Rect& left, const Rect& right) noexcept {
    const double distance = std::hypot(centre_x(left) - centre_x(right), centre_y(left) - centre_y(right));
    const bool overlap = distance < minimum_target;
    return overlap;
}

bool contains_box(const Rect& outer, const Rect& inner) noexcept {
    const bool inside = inner.x >= outer.x && inner.y >= outer.y && inner.x + inner.width <= outer.x + outer.width &&
                        inner.y + inner.height <= outer.y + outer.height;
    return inside;
}

// WCAG 2.5.8's spacing exception: an undersized target passes when its
// circle reaches no other target and no other undersized target's circle.
// A target inside another (a tab's close button in its tab) is the
// other's part and is measured against its siblings only.
void check_target_sizes(PageWalk& walk) {
    for (const SemanticNode* target : walk.targets) {
        ++walk.report.targets;
        const Rect& box = (*target).bounds;
        if (!undersized(box)) continue;
        for (const SemanticNode* other : walk.targets) {
            if (other == target) continue;
            const Rect& near = (*other).bounds;
            if (contains_box(near, box) || contains_box(box, near)) continue;
            const bool crowded = circle_reaches(box, near) || (undersized(near) && circles_overlap(box, near));
            if (crowded) {
                fail(walk.report, "target size", walk.page, (*target).stable_id,
                     std::to_string(box.width) + " by " + std::to_string(box.height) +
                         ", closer than 24 units to " + (*other).stable_id);
                break;
            }
        }
    }
}

// Tab through the window from where focus is: every focusable control is visited,
// and the walk comes back to the first control it focused (no trap).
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
    for (const SemanticNode* node : walk.focusable) {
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
// described-by; controlled-by is the inverse of the controlled nodes. Also
// collects the landmarks and the tabs' item statuses.
// recursion-bound: maximum_control_tree_depth + maximum_virtual_semantic_depth (80 levels); about 128 bytes of stack
// per level.
void check_relations(Report& report, std::string_view page, const SemanticNode& node,
                     const std::set<std::string>& identities,
                     const std::set<std::pair<std::string, std::string>>& controls) {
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
    for (const SemanticNode& child : node.children) check_relations(report, page, child, identities, controls);
}

// recursion-bound: maximum_control_tree_depth + maximum_virtual_semantic_depth (80 levels); about 64 bytes of stack
// per level.
void collect_controls(const SemanticNode& node, std::set<std::pair<std::string, std::string>>& controls) {
    for (const std::string& target : node.controlled_nodes) controls.insert(std::make_pair(node.stable_id, target));
    for (const SemanticNode& child : node.children) collect_controls(child, controls);
}

void walk_relations(const SemanticSnapshot& snapshot, Report& report, std::string_view page) {
    std::set<std::string> identities;
    std::set<std::pair<std::string, std::string>> controls;
    for (const SemanticNode& root : snapshot.roots) {
        collect_identities(root, identities);
        collect_controls(root, controls);
    }
    for (const SemanticNode& root : snapshot.roots) check_relations(report, page, root, identities, controls);
}

void walk_page(Window& window, Report& report, std::string_view page) {
    if (!gallery::select_gallery_page(window, page)) {
        throw std::runtime_error("a Gallery page cannot be selected: " + std::string(page));
    }
    window.perform_layout();
    {
        const SemanticSnapshot snapshot = window.semantic_snapshot();
        PageWalk walk{window, report, page, {}, {}};
        for (const SemanticNode& root : snapshot.roots) walk_node(walk, root);
        check_target_sizes(walk);
        check_keyboard_reach(walk, "keyboard reach");
        walk_relations(snapshot, report, page);
    }
    // Reflow at twice the text size.
    window.set_text_scale(2.0);
    window.perform_layout();
    {
        const SemanticSnapshot snapshot = window.semantic_snapshot();
        PageWalk walk{window, report, page, {}, {}};
        for (const SemanticNode& root : snapshot.roots) walk_node(walk, root);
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
