#include "support.hpp"
#include "application/headless_application.hpp"
#include "gui_forms/application/application.hpp"
#include "gui_forms/controls/check_box.hpp"
#include "gui_forms/controls/dock_site.hpp"
#include "gui_forms/controls/dock_workspace.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/list_box.hpp"
#include "gui_forms/controls/page_strip.hpp"
#include "gui_forms/controls/page_view.hpp"
#include "gui_forms/docking/dock_layout/dock_layout.hpp"
#include "gui_forms/docking/types/dock_types.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/host/windowing/host_windowing.hpp"
#include "gui_forms/semantics/types/semantic_types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace gallery_pages_tests {

namespace {

// The page's panel list, in its row order (docking-panels.cpp's
// panel_specs).
constexpr std::array<std::string_view, 9> panel_rows{"explorer", "outline", "properties", "output", "terminal",
                                                     "timeline", "inspector", "main.cpp", "notes.md"};

// The page's controls, found once.
struct PanelsPage final {
    std::shared_ptr<DockSite> site;
    DockWorkspace* workspace{};
    std::shared_ptr<ListBox> subject;
    std::shared_ptr<Label> result;
    std::shared_ptr<Label> placement;
    std::shared_ptr<Label> reachability;
    std::shared_ptr<CheckBox> maximize;
};

PanelsPage find_page(Window& window) {
    PanelsPage page{};
    page.site = std::dynamic_pointer_cast<DockSite>(window.find("gallery.panels.site"));
    page.subject = std::dynamic_pointer_cast<ListBox>(window.find("gallery.panels.subject"));
    page.result = std::dynamic_pointer_cast<Label>(window.find("gallery.panels.result"));
    page.placement = std::dynamic_pointer_cast<Label>(window.find("gallery.panels.placement"));
    page.reachability = std::dynamic_pointer_cast<Label>(window.find("gallery.panels.reachability"));
    page.maximize = std::dynamic_pointer_cast<CheckBox>(window.find("gallery.panels.maximize"));
    require(page.site && page.subject && page.result && page.placement && page.reachability && page.maximize,
            "the docking-panels page has its site, panel list, labels and check box");
    page.workspace = (*page.site).workspace();
    require(page.workspace != nullptr, "the page's site shows a real workspace");
    return page;
}

DockPlacementKind placement_of(const PanelsPage& page, std::string_view panel) {
    const DockPlacementKind placement =
        (*page.workspace).layout().locate(DockPanelId(std::string(panel))).placement;
    return placement;
}

DockNodeId stack_of(const PanelsPage& page, std::string_view panel) {
    const DockNodeId stack = (*page.workspace).layout().locate(DockPanelId(std::string(panel))).stack;
    return stack;
}

bool result_says(const PanelsPage& page, std::string_view words) {
    const bool says = (*page.result).text.read().find(words) != std::string::npos;
    return says;
}

// Chooses `panel` in the page's list, as a user's click on its row does.
void choose(Window& window, const PanelsPage& page, std::string_view panel) {
    for (std::size_t index = 0U; index < panel_rows.size(); ++index) {
        if (panel_rows[index] != panel) continue;
        (*page.subject).select_index(index);
        window.perform_layout();
        return;
    }
    require(false, "the panel is a row of the page's list");
}

void press(Window& window, std::string_view button) {
    click(window, window.find("gallery.panels." + std::string(button)));
    window.perform_layout();
}

// Whether `panel`'s stack stands against the main site's `side` edge: the
// root split's child on that side, along the matching axis.
bool against_edge(const PanelsPage& page, std::string_view panel, DockSide side) {
    const DockLayout& layout = (*page.workspace).layout();
    const DockNode* const root = layout.find_node(layout.state().main_root);
    if (root == nullptr || (*root).kind != DockNodeKind::split) return false;
    const bool across = side == DockSide::left || side == DockSide::right;
    const bool first = side == DockSide::left || side == DockSide::top;
    const DockAxis axis = across ? DockAxis::horizontal : DockAxis::vertical;
    const DockNodeId child = first ? (*root).first : (*root).second;
    const bool against = (*root).axis == axis && child == stack_of(page, panel);
    return against;
}

// The ratio of the first split above `panel`'s stack, or -1.
double split_ratio_above(const PanelsPage& page, std::string_view panel) {
    const DockLayout& layout = (*page.workspace).layout();
    DockNodeId node = stack_of(page, panel);
    for (std::size_t depth = 0U; depth < dock_maximum_depth; ++depth) {
        const DockNode* const current = layout.find_node(node);
        if (current == nullptr || (*current).parent == DockNodeId{}) return -1.0;
        const DockNode* const parent = layout.find_node((*current).parent);
        if (parent == nullptr) return -1.0;
        if ((*parent).kind == DockNodeKind::split) return (*parent).ratio;
        node = (*parent).id;
    }
    return -1.0;
}

// The finders borrow from the vector they search; the rvalue forms are
// deleted so that no temporary snapshot is searched.
const SemanticNode* find_node(const std::vector<SemanticNode>& nodes, std::string_view stable_id) {
    for (const SemanticNode& node : nodes) {
        if (node.stable_id == stable_id) return &node;
        const SemanticNode* const nested = find_node(node.children, stable_id);
        if (nested != nullptr) return nested;
    }
    return nullptr;
}
const SemanticNode* find_node(std::vector<SemanticNode>&& nodes, std::string_view stable_id) = delete;

const SemanticNode* find_named(const std::vector<SemanticNode>& nodes, SemanticRole role, std::string_view name) {
    for (const SemanticNode& node : nodes) {
        if (node.role == role && node.name == name) return &node;
        const SemanticNode* const nested = find_named(node.children, role, name);
        if (nested != nullptr) return nested;
    }
    return nullptr;
}
const SemanticNode* find_named(std::vector<SemanticNode>&& nodes, SemanticRole role, std::string_view name) = delete;

bool key(Window& window, std::uint32_t physical_key, Modifier modifiers = Modifier::none) {
    KeyEvent event{KeyAction::down, physical_key};
    event.modifiers = modifiers;
    const bool handled = window.dispatch_key(event);
    return handled;
}

bool focus_in_stack(Window& window, const PanelsPage& page, std::string_view panel) {
    const Control::Ptr focused = window.focused_control();
    const std::shared_ptr<PageView> view = (*page.site).stack_view(stack_of(page, panel));
    const bool inside = focused != nullptr && view != nullptr && (*view).contains(*focused);
    return inside;
}

// -- the page as built ---------------------------------------------------------

void starts_with_every_kind_of_place(const PanelsPage& page) {
    require(placement_of(page, "explorer") == DockPlacementKind::docked &&
                placement_of(page, "outline") == DockPlacementKind::docked &&
                stack_of(page, "explorer") == stack_of(page, "outline"),
            "Explorer and Outline share one tabbed group");
    require(stack_of(page, "output") == stack_of(page, "terminal") &&
                placement_of(page, "terminal") == DockPlacementKind::docked,
            "Output and Terminal share one tabbed group");
    require(placement_of(page, "properties") == DockPlacementKind::docked &&
                placement_of(page, "timeline") == DockPlacementKind::docked &&
                placement_of(page, "main.cpp") == DockPlacementKind::docked &&
                placement_of(page, "notes.md") == DockPlacementKind::docked,
            "Properties, Timeline and both documents are docked");
    require(placement_of(page, "inspector") == DockPlacementKind::auto_hidden &&
                (*page.site).side_strip(DockSide::right) != nullptr,
            "the Inspector is pinned out behind a side tab on the right edge");
    require((*page.workspace).layout().check_invariants().valid, "the layout as built keeps its invariants");
}

// -- docking to each side and tabbing ------------------------------------------

void docks_to_each_side(Window& window, const PanelsPage& page) {
    choose(window, page, "timeline");
    constexpr std::array<std::string_view, 4> buttons{"dock-left", "dock-top", "dock-right", "dock-bottom"};
    constexpr std::array<DockSide, 4> sides{DockSide::left, DockSide::top, DockSide::right, DockSide::bottom};
    for (std::size_t index = 0U; index < buttons.size(); ++index) {
        press(window, buttons[index]);
        require(result_says(page, "done") && placement_of(page, "timeline") == DockPlacementKind::docked &&
                    against_edge(page, "timeline", sides[index]),
                "each side button docks Timeline against that edge of the site");
    }
    choose(window, page, "properties");
    press(window, "tab");
    require(result_says(page, "done") && stack_of(page, "properties") == stack_of(page, "explorer") &&
                (*(*page.workspace).layout().find_node(stack_of(page, "explorer"))).panels.size() == 3U,
            "Tab into Explorer makes Properties a third tab of Explorer's group");
    press(window, "dock-right");
    require(placement_of(page, "properties") == DockPlacementKind::docked &&
                !(stack_of(page, "properties") == stack_of(page, "explorer")),
            "docking it right takes it out of the group again");
    press(window, "as-document");
    const DockNode* const stack = (*page.workspace).layout().find_node(stack_of(page, "properties"));
    require(stack != nullptr && (*stack).kind == DockNodeKind::document_stack,
            "Dock as document puts Properties among the documents");
    press(window, "dock-back");
    const DockNode* const back = (*page.workspace).layout().find_node(stack_of(page, "properties"));
    require(back != nullptr && (*back).kind == DockNodeKind::tool_stack, "Dock back returns it to the tool stacks");
}

// -- the side restrictions, the pin and the flyout ------------------------------

void holds_the_restricted_panel(Window& window, const PanelsPage& page) {
    choose(window, page, "inspector");
    require((*page.placement).text.read().find("auto-hidden on the right edge") != std::string::npos,
            "the placement line names the Inspector's edge");
    press(window, "flyout");
    require((*page.site).flyout_open() && (*page.site).flyout_panel().present() &&
                ((*page.site).flyout_panel().take()).value == "inspector",
            "Open flyout slides the Inspector out of its side tab");
    (*page.site).close_flyout();
    press(window, "dock-top");
    require(result_says(page, "refused") && result_says(page, "placement not allowed") &&
                placement_of(page, "inspector") == DockPlacementKind::auto_hidden,
            "the Inspector may not dock on top, and stays pinned out");
    press(window, "dock-bottom");
    require(result_says(page, "placement not allowed"), "nor at the bottom");
    press(window, "float");
    require(result_says(page, "refused") && placement_of(page, "inspector") == DockPlacementKind::auto_hidden,
            "nor float");
    press(window, "tab");
    require(result_says(page, "tabbing not allowed"), "nor join a tabbed group");
    press(window, "dock-left");
    require(result_says(page, "done") && against_edge(page, "inspector", DockSide::left),
            "the left edge is allowed");
    press(window, "auto-hide");
    require(result_says(page, "done") && placement_of(page, "inspector") == DockPlacementKind::auto_hidden &&
                (*page.site).side_strip(DockSide::left) != nullptr,
            "Auto-hide pins its stack out to the nearest edge, the left");
    press(window, "dock-back");
    require(placement_of(page, "inspector") == DockPlacementKind::docked &&
                against_edge(page, "inspector", DockSide::left),
            "Dock back unpins it where it stood");
}

// -- floating, splitters, hiding, closing and reopening --------------------------

void floats_and_docks_back(Window& window, const PanelsPage& page) {
    choose(window, page, "output");
    press(window, "float");
    require(placement_of(page, "output") == DockPlacementKind::floating &&
                (*page.workspace).layout().state().floating_sites.size() == 1U &&
                (*page.placement).text.read().find("floating") != std::string::npos,
            "Float puts Output in a floating site of the layout");
    press(window, "dock-back");
    require(placement_of(page, "output") == DockPlacementKind::docked &&
                stack_of(page, "output") == stack_of(page, "terminal") &&
                (*page.workspace).layout().state().floating_sites.empty(),
            "Dock back returns it to Terminal's group and the floating site goes");
}

void moves_splitters(Window& window, const PanelsPage& page) {
    choose(window, page, "explorer");
    const double before = split_ratio_above(page, "explorer");
    require(before > 0.0, "Explorer stands in a split");
    press(window, "widen");
    const double widened = split_ratio_above(page, "explorer");
    require(widened > 0.0 && widened != before && result_says(page, "moved"), "Splitter +24 moves Explorer's seam");
    press(window, "narrow");
    require(split_ratio_above(page, "explorer") != widened, "Splitter -24 moves it back");
}

void hides_closes_and_reopens(Window& window, const PanelsPage& page) {
    choose(window, page, "terminal");
    press(window, "hide");
    require(placement_of(page, "terminal") == DockPlacementKind::hidden, "Hide keeps Terminal's place");
    press(window, "reopen");
    require(placement_of(page, "terminal") == DockPlacementKind::docked &&
                stack_of(page, "terminal") == stack_of(page, "output"),
            "Reopen puts it back in its group");
    press(window, "close");
    require(placement_of(page, "terminal") == DockPlacementKind::hidden && result_says(page, "closed"),
            "a closed tool panel keeps its place");
    press(window, "reopen");
    require(placement_of(page, "terminal") == DockPlacementKind::docked, "and reopens there");
    choose(window, page, "notes.md");
    press(window, "close");
    require(placement_of(page, "notes.md") == DockPlacementKind::absent, "a closed document leaves the layout");
    press(window, "reopen");
    require(placement_of(page, "notes.md") == DockPlacementKind::docked, "Reopen opens it among the documents");
}

// -- saved layouts --------------------------------------------------------------

void saves_restores_and_resets(Window& window, const PanelsPage& page) {
    choose(window, page, "outline");
    press(window, "dock-bottom");
    press(window, "save");
    require(result_says(page, "bytes of layout XML") && (*window.find("gallery.panels.restore")).enabled.read(),
            "Save layout keeps the layout and enables Restore");
    press(window, "hide");
    require(placement_of(page, "outline") == DockPlacementKind::hidden, "Outline is hidden after the save");
    press(window, "restore");
    require(result_says(page, "layout restored") && placement_of(page, "outline") == DockPlacementKind::docked &&
                against_edge(page, "outline", DockSide::bottom),
            "Restore layout brings back the saved layout");
    press(window, "reset");
    require(result_says(page, "layout restored") && stack_of(page, "outline") == stack_of(page, "explorer") &&
                placement_of(page, "inspector") == DockPlacementKind::auto_hidden,
            "Reset layout returns to the layout as built");
}

// -- keys, the menu, the navigator and the maximized documents ------------------

void takes_the_keys(Window& window, const PanelsPage& page) {
    window.perform_layout();
    const Control::Ptr explorer_field = window.find("gallery.panels.field.explorer");
    require(explorer_field != nullptr && window.request_focus(explorer_field) &&
                focus_in_stack(window, page, "explorer"),
            "focus starts in Explorer's field");
    require(key(window, PhysicalKey::f6) && !focus_in_stack(window, page, "explorer"),
            "F6 moves focus to the next region");
    require(window.request_focus(explorer_field) && key(window, PhysicalKey::minus, Modifier::alt) &&
                (*page.site).position_menu_open(),
            "Alt+Hyphen opens the active panel's position menu");
    (*page.site).close_position_menu();
    require(window.request_focus(explorer_field) && key(window, PhysicalKey::tab, Modifier::control) &&
                (*page.site).navigator_open(),
            "Ctrl+Tab opens the navigator");
    (*page.site).close_navigator();
    const std::vector<DockSite::Seam> seams = (*page.site).realized_seams();
    require(!seams.empty() && (*page.site).focus_seam(0U), "a splitter takes the keyboard");
    const double before = (*(*page.workspace).layout().find_node(seams[0].split)).ratio;
    require(key(window, PhysicalKey::right) || key(window, PhysicalKey::down), "an arrow moves the splitter");
    require((*(*page.workspace).layout().find_node(seams[0].split)).ratio != before, "its split's ratio changes");
    require(window.request_focus(explorer_field) && key(window, PhysicalKey::escape, Modifier::shift) &&
                placement_of(page, "explorer") == DockPlacementKind::hidden,
            "Shift+Escape hides the active tool panel");
    require((*page.workspace).show_panel(DockPanelId("explorer")).applied, "Explorer shows again");
    window.perform_layout();
    choose(window, page, "explorer");
    press(window, "menu");
    require((*page.site).position_menu_open(), "Position menu opens the chosen panel's menu");
    (*page.site).close_position_menu();
    press(window, "navigator");
    require((*page.site).navigator_open() && result_says(page, "open"), "Navigator opens the documents' navigator");
    (*page.site).close_navigator();
    click(window, page.maximize);
    window.perform_layout();
    require((*page.site).document_area_maximized(), "the check box maximizes the document area");
    click(window, page.maximize);
    window.perform_layout();
    require(!(*page.site).document_area_maximized(), "and restores it");
}

// -- MCP reachability -------------------------------------------------------------

void reaches_every_panel_and_part(Window& window, const PanelsPage& page) {
    press(window, "reach");
    const std::string reached = (*page.reachability).text.read();
    require(reached.find("MCP reaches") == 0U && reached.find("missing") == std::string::npos,
            "the page's check reaches every shown panel, pane, caption part and splitter");
    window.perform_layout();
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    std::size_t captions = 0U;
    for (const DockSite::Stack& stack : (*page.site).realized_stack_items()) {
        const SemanticNode* const pane = find_node(snapshot.roots, stack.stable_id);
        require(pane != nullptr && (*pane).role == SemanticRole::pane, "every stack is a pane the automation reaches");
        if (stack.kind != DockNodeKind::tool_stack) continue;
        ++captions;
        require(find_node((*pane).children, stack.stable_id + ".menu") != nullptr &&
                    find_node((*pane).children, stack.stable_id + ".close") != nullptr,
                "every tool stack's caption menu and close are its pane's children");
        if (stack.parts.caption_pin.present) {
            require(find_node((*pane).children, stack.stable_id + ".pin") != nullptr,
                    "a shown pin is its pane's child");
        }
    }
    require(captions >= 4U, "the page shows at least four tool stacks with captions");
    for (const DockSite::Seam& seam : (*page.site).realized_seams()) {
        const SemanticNode* const node = find_node(snapshot.roots, seam.stable_id);
        require(node != nullptr && (*node).role == SemanticRole::split_pane, "every splitter is a split pane");
    }
    require(find_named(snapshot.roots, SemanticRole::tab, "Inspector") != nullptr,
            "the pinned-out Inspector's side tab is reachable");
    // An automation's press, as the MCP act tool performs it: the pin of
    // Timeline's caption pins its stack out.
    const std::string timeline = (*page.site).stack_identity(stack_of(page, "timeline"));
    require(window.perform_semantic_action(timeline + ".pin", SemanticAction::press) &&
                placement_of(page, "timeline") == DockPlacementKind::auto_hidden,
            "pressing a caption's pin through the semantic tree auto-hides the stack");
    choose(window, page, "timeline");
    press(window, "dock-back");
    require(placement_of(page, "timeline") == DockPlacementKind::docked, "and Dock back returns it");
    require((*page.workspace).layout().check_invariants().valid && (*page.site).agrees_with_itself(),
            "after every operation the layout keeps its invariants and the site agrees with itself");
}

// -- a real floating window -----------------------------------------------------

// The Gallery window's ready callback in an application run: keeps the
// handle and the model, and hands the window to the Gallery as a program's
// gallery_main does (attach_gallery_window).
struct KeepGalleryWindow final {
    ApplicationWindowHandle* handle{};
    Window** model{};
    bool* attached{};
    void operator()(Window& window, ApplicationWindowHandle value) const {
        *handle = value;
        *model = &window;
        *attached = gallery::attach_gallery_window(window, value, "main");
    }
};

// The floating window realizing `panel`'s site, or an inactive handle.
ApplicationWindowHandle floating_window_of(const PanelsPage& page, std::string_view panel) {
    const DockSiteId site = (*page.workspace).layout().locate(DockPanelId(std::string(panel))).site;
    const ApplicationWindowHandle handle = (*page.workspace).floating_window(site);
    return handle;
}

// Float opens Output in a floating window of its own: a window of the run
// whose root is a DockSite holding Output's panel; a user move of the
// window is written to the layout; Dock back docks it into Terminal's
// group and the window closes; floated again, its close button hides
// Output and the window closes, and Reopen docks it back. The restricted
// Inspector still may not float.
void opens_a_real_floating_window(host::HeadlessApplication& application, Window& window) {
    select_page(window, "docking-panels");
    window.perform_layout();
    const PanelsPage page = find_page(window);
    require((*page.workspace).windows_attached() && result_says(page, "Floating windows attached"),
            "the page's workspace attaches to the Gallery window the run handed over");
    choose(window, page, "output");
    press(window, "float");
    application.reclaim();
    window.perform_layout();
    const ApplicationWindowHandle floating = floating_window_of(page, "output");
    require(placement_of(page, "output") == DockPlacementKind::floating && floating.active() &&
                (*page.workspace).floating_window_count() == 1U && result_says(page, "its own window") &&
                (*page.placement).text.read().find("in its own window") != std::string::npos,
            "Float opens Output in a floating window of its own");
    Window* const model = application.model(floating.id());
    require(model != nullptr, "the floating window is a window of the run");
    (*model).perform_layout();
    require(std::dynamic_pointer_cast<DockSite>((*model).root()) != nullptr &&
                (*model).find("gallery.panels.field.output") != nullptr &&
                window.find("gallery.panels.field.output") == nullptr,
            "its root is a DockSite holding Output's panel, which left the Gallery window");
    const HostWindowFrameResult main = application.handle("main").frame();
    const HostWindowFrameResult opened = floating.frame();
    require(main.status.accepted() && opened.status.accepted() &&
                opened.frame.content.width == 320.0 && opened.frame.content.height == 240.0,
            "the floating window opens 320 by 240");
    const Rect moved{main.frame.content.x + 420.0, main.frame.content.y + 200.0, 300.0, 220.0};
    application.simulate_user_frame(floating.id(), moved);
    const DockFloatingSite* const site =
        (*page.workspace).layout().find_floating_site((*page.workspace).layout().locate(DockPanelId("output")).site);
    require(site != nullptr && (*site).frame == moved, "a user move of the floating window is written to the layout");
    press(window, "dock-back");
    application.reclaim();
    window.perform_layout();
    require(placement_of(page, "output") == DockPlacementKind::docked &&
                stack_of(page, "output") == stack_of(page, "terminal") &&
                (*page.workspace).floating_window_count() == 0U && !floating.active() &&
                window.find("gallery.panels.field.output") != nullptr,
            "Dock back docks Output into Terminal's group and its window closes");
    press(window, "float");
    application.reclaim();
    const ApplicationWindowHandle again = floating_window_of(page, "output");
    require(again.active() && (*page.workspace).floating_window_count() == 1U, "Output floats again");
    application.simulate_user_close(again.id());
    static_cast<void>(window.drain_posted_work());
    application.reclaim();
    window.perform_layout();
    require(placement_of(page, "output") == DockPlacementKind::hidden &&
                (*page.workspace).floating_window_count() == 0U,
            "the floating window's close button hides Output and the window closes");
    // Reopen restores a panel's remembered place (dock_layout_edits.cpp
    // try_remembered): Output was floating when its window closed, so it
    // floats again in a new window. Dock back then returns it to Terminal's group.
    press(window, "reopen");
    application.reclaim();
    require(placement_of(page, "output") == DockPlacementKind::floating &&
                floating_window_of(page, "output").active() && (*page.workspace).floating_window_count() == 1U,
            "Reopen floats Output again, where it was when its window closed");
    press(window, "dock-back");
    application.reclaim();
    window.perform_layout();
    require(placement_of(page, "output") == DockPlacementKind::docked && (*page.workspace).floating_window_count() == 0U,
            "Dock back docks the reopened Output");
    choose(window, page, "inspector");
    press(window, "float");
    application.reclaim();
    require(result_says(page, "refused") && (*page.workspace).floating_window_count() == 0U,
            "the Inspector may not float, and no window opens");
    press(window, "reset");
}

} // namespace

// The docking-panels page in an application run (owner, 2026-11-28:
// docking comprehensively driven): the Gallery window is handed to the
// Gallery (attach_gallery_window), so Float opens a real floating window.
void test_docking_panels_floating_window() {
    ApplicationWindowHandle handle{};
    Window* model = nullptr;
    bool attached = false;
    std::vector<ApplicationWindow> windows{};
    ApplicationWindow primary{};
    primary.stable_id = "main";
    primary.model = gallery::make_gallery(gallery::GalleryProgram::controls);
    primary.options.title = "Gallery";
    primary.options.initial_size = gallery::gallery_default_size;
    primary.options.minimum_size = gallery::gallery_minimum_size;
    primary.options.ready = KeepGalleryWindow{&handle, &model, &attached};
    windows.push_back(std::move(primary));
    host::HeadlessApplication application(std::move(windows));
    require(model != nullptr && handle.active() && attached, "the run hands the Gallery window to the Gallery");
    require(!gallery::attach_gallery_window(*model, handle, "main"), "a second hand-over is refused");
    (*model).perform_layout();
    opens_a_real_floating_window(application, *model);
}

// The docking-panels page (GUI.Forms 1.0.7; owner, 2026-11-28: docking is a
// first-order capability, driven and dogfed on its own Gallery page): every
// docking operation through the page's own controls, the keys in the site,
// and the semantic tree the MCP automation reads.
void test_docking_panels(Window& window) {
    select_page(window, "docking-panels");
    window.perform_layout();
    const PanelsPage page = find_page(window);
    starts_with_every_kind_of_place(page);
    docks_to_each_side(window, page);
    holds_the_restricted_panel(window, page);
    floats_and_docks_back(window, page);
    moves_splitters(window, page);
    hides_closes_and_reopens(window, page);
    saves_restores_and_resets(window, page);
    takes_the_keys(window, page);
    press(window, "reset");
    reaches_every_panel_and_part(window, page);
    press(window, "reset");
}

} // namespace gallery_pages_tests
