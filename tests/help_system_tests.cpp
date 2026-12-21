// The help system's controls (help system study, sections 3 to 8): the
// HelpBook paper pane (links, sections, keyboard stops), the HelpBookViewer
// (on docking: contents sync, history, index and its chooser, search as
// you type and the results page, find in page, Show me, keys),
// the HelpBookSystem (F1 walking up to the window page and home, the window
// card, What's This, the program routes, external links) and print
// pagination; and the language files through the system (help H1): a
// control's help fields and HelpProvider as program values, the template
// export, a user override read back, the way back and a translation.

#include "gui_forms/components/help_provider/help_provider.hpp"
#include "gui_forms/components/ribbon_tool_tip/ribbon_tool_tip.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/help_book.hpp"
#include "gui_forms/controls/help_book_system.hpp"
#include "gui_forms/controls/help_book_viewer.hpp"
#include "gui_forms/controls/help_print.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/ribbon.hpp"
#include "gui_forms/controls/tab_control.hpp"
#include "gui_forms/controls/tab_page.hpp"
#include "gui_forms/controls/dock_workspace.hpp"
#include "gui_forms/docking/dock_layout/dock_layout.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/controls/tree_view.hpp"
#include "gui_forms/event/subscription_token/subscription_token.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/help/help_records/help_records.hpp"
#include "gui_forms/help/helpbook_section/helpbook_section.hpp"
#include "gui_forms/semantics/types/semantic_types.hpp"
#include "gui_forms/text/locale_file/locale_file.hpp"
#include "gui_forms/text/markdown/markdown.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/window/window.hpp"
#include "gui_forms/xml/types/xml_types.hpp"

#include <stxlib/optional.hpp>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << "FAILED: " << message << '\n';
    std::exit(1);
}

constexpr std::string_view program_locale =
    "<locale xml:lang=\"en\">\n"
    "  <controls>\n"
    "    <control name=\"app\" text=\"Sketch\" help-line=\"The drawing window.\">\n"
    "      <help keywords=\"window; drawing; canvas\">\n"
    "        Sketch draws on a canvas. Open [the tools](app.tools) or read [the site](https://example.org).\n"
    "\n"
    "        {collapsible}\n"
    "        ## Details\n"
    "\n"
    "        Hidden until opened.\n"
    "      </help>\n"
    "      <control name=\"tools\" text=\"Tools\" help-line=\"The tool panel.\">\n"
    "        <help keywords=\"tools; drawing; pen\">Pick a tool. See [the pen](app.tools.pen \"popup\").</help>\n"
    "        <control name=\"pen\" text=\"Pen\" help-line=\"Draws freehand lines.\"/>\n"
    "        <control name=\"eraser\" text=\"Eraser\" help-line=\"Removes strokes.\">\n"
    "          <help keywords=\"drawing; eraser\">Erases what it touches.</help>\n"
    "        </control>\n"
    "      </control>\n"
    "      <control name=\"silent\" text=\"Silent\"/>\n"
    "      <control name=\"where\" text=\"Where\">\n"
    "        <help keywords=\"where; show\">Press [Silent](app.silent \"show\") to do nothing.</help>\n"
    "      </control>\n"
    "    </control>\n"
    "  </controls>\n"
    "</locale>\n";

struct Program final {
    std::shared_ptr<Panel> root;
    std::shared_ptr<Panel> tools;
    std::shared_ptr<Button> pen;
    std::shared_ptr<Button> eraser;
    std::shared_ptr<Button> silent;
    std::shared_ptr<Panel> where;
    std::shared_ptr<HelpBookViewer> viewer;
    std::unique_ptr<Window> window;
};

Program make_program() {
    Program program;
    program.root = make_control<Panel>(StableId("app"));
    program.tools = make_control<Panel>(StableId("app.tools"));
    program.pen = make_control<Button>(StableId("app.tools.pen"), "Pen");
    program.eraser = make_control<Button>(StableId("app.tools.eraser"), "Eraser");
    program.silent = make_control<Button>(StableId("app.silent"), "Silent");
    (*program.tools).set_requested_bounds({0.0, 0.0, 200.0, 120.0});
    (*program.pen).set_requested_bounds({10.0, 10.0, 80.0, 28.0});
    (*program.eraser).set_requested_bounds({10.0, 50.0, 80.0, 28.0});
    (*program.silent).set_requested_bounds({220.0, 10.0, 80.0, 28.0});
    (*program.tools).add_child(program.pen);
    (*program.tools).add_child(program.eraser);
    (*program.root).add_child(program.tools);
    (*program.root).add_child(program.silent);
    program.where = make_control<Panel>(StableId("app.where"));
    (*program.where).set_requested_bounds({220.0, 50.0, 80.0, 28.0});
    (*program.root).add_child(program.where);
    program.viewer = make_control<HelpBookViewer>(StableId("app.help"));
    (*program.viewer).set_requested_bounds({320.0, 0.0, 700.0, 560.0});
    (*program.root).add_child(program.viewer);
    program.window = std::make_unique<Window>(program.root, Size{1040.0, 600.0});
    (*program.window).perform_layout();
    return program;
}

struct RecordLink final {
    std::vector<std::string>* seen{};
    void operator()(HelpLinkActivation& activation) const {
        (*seen).push_back(activation.target);
        activation.handled = true;
    }
};

struct RecordPrint final {
    std::vector<std::string>* seen{};
    void operator()(HelpPrintRequest& request) const { (*seen).push_back(request.page); }
};

void paper_pane() {
    Program program = make_program();
    HelpBookSystem help{};
    require(static_cast<bool>(help.load_built_in(program_locale)), "the program's locale loads");
    help.attach(*program.window);
    const std::shared_ptr<const HelpBookSection> section = help.section();
    require(section != nullptr && help.compile().rejections.empty(), "the helpbook compiles cleanly");
    std::shared_ptr<HelpBook> book = make_control<HelpBook>(StableId("app.paper"));
    (*book).set_requested_bounds({0.0, 0.0, 300.0, 400.0});
    (*program.root).add_child(book);
    require((*book).show_record(*section, "app"), "the book shows a record");
    (*program.window).perform_layout();
    require((*book).semantic_descriptor().role == SemanticRole::document, "the book is a document");
    const std::vector<SemanticNode> nodes = (*book).semantic_virtual_children();
    std::size_t headings = 0U;
    bool collapsed_heading = false;
    for (const SemanticNode& node : nodes) {
        if (node.role != SemanticRole::heading) continue;
        ++headings;
        const bool expandable = std::find(node.actions.begin(), node.actions.end(), SemanticAction::expand) !=
                                node.actions.end();
        if (expandable && node.level.present() && !has_semantic_state(node.states, SemanticState::expanded)) {
            collapsed_heading = true;
        }
    }
    require(headings >= 1U && collapsed_heading,
            "headings are heading nodes with a level; the closed section's heading can expand");
    require((*book).page().title == "Sketch" && (*book).page().sections.size() == 1U,
            "the page has its title and one collapsible section");
    require(!(*book).section_open(0U), "the section starts closed");
    (*book).set_section_open(0U, true);
    require((*book).section_open(0U), "it opens");
    require((*book).content_height() > 0.0, "the page lays out");
    require(!(*book).show_record(*section, "no.such.record"), "an unknown record is refused");
    // The listed controls: tools' page lists the pen's help line.
    require((*book).show_record(*section, "app.tools"), "the tools page shows");
    (*program.window).perform_layout();
    require((*book).page().find_anchor("app.tools.pen").present(), "the pen is a line on the tools page");
    // Links: Tab moves through the stops; Enter follows.
    std::vector<std::string> followed;
    SubscriptionToken following = (*book).link_activated().subscribe(RecordLink{&followed});
    require((*book).move_focus(true) && (*book).focused_stop().present(), "Tab reaches the first link");
    require((*book).activate_link(0U) && followed.size() == 1U && followed[0] == "app.tools.pen",
            "activating a link raises it");
}

void viewer() {
    Program program = make_program();
    HelpBookSystem help{};
    static_cast<void>(help.load_built_in(program_locale));
    help.attach(*program.window);
    help.set_viewer(program.viewer);
    (*program.window).perform_layout();
    HelpBookViewer& viewer = *program.viewer;
    require(viewer.current_page() == "app", "the viewer opens on home: the window's page");
    require(viewer.show("app.tools.eraser") && viewer.current_page() == "app.tools.eraser", "a page opens");
    require(std::string((*viewer.contents_tree()).selected_id.read()) == "app.tools.eraser",
            "the contents follow the page");
    require(viewer.show("app.tools") && viewer.back() && viewer.current_page() == "app.tools.eraser" &&
                viewer.forward() && viewer.current_page() == "app.tools",
            "back and forward walk history");
    require(!viewer.show("app.tools.pen"), "a control without a body has no page");
    // The index: "drawing" names three records, so its row opens the chooser.
    require(viewer.index_row_count() > 0U, "the index has rows");
    std::size_t drawing_row = viewer.index_row_count();
    viewer.show_index("drawing");
    require((*viewer.index_field()).text.read() == "drawing", "the index field holds the typed keyword");
    for (std::size_t row = 0U; row < viewer.index_row_count() && drawing_row == viewer.index_row_count(); ++row) {
        require(viewer.open_index_row(row), "an index row opens");
        if (!viewer.chooser_records().empty()) drawing_row = row;
    }
    require(drawing_row < viewer.index_row_count() && viewer.chooser_records().size() >= 2U,
            "a keyword with several pages opens the chooser");
    const std::string chosen = viewer.chooser_records().front();
    require(viewer.open_chooser_entry(0U) && viewer.current_page() == chosen, "the chooser opens its page");
    // Search: Enter shows the results page, a history entry of its own.
    viewer.show_search("erases");
    require(viewer.current_page() == "search:erases", "Enter opens the results page");
    require(!viewer.search_results().empty() && viewer.search_results().front() == "app.tools.eraser",
            "search finds the eraser");
    require(viewer.snapshot().last_hit_count > 0U && !viewer.snapshot().last_search_refused,
            "the results page counts its hits");
    require(viewer.open_search_result(0U) && viewer.current_page() == "app.tools.eraser", "a result opens");
    require(viewer.back() && viewer.current_page() == "search:erases", "Back returns to the results");
    require(viewer.show("app.tools.eraser"), "the eraser again");
    // Docking: the navigation pane is one locked stack beside the page.
    const DockLayout& layout = viewer.workspace().layout();
    require(layout.user_docking_locked(), "the viewer's docking is locked to the user");
    const DockNodeId stack = layout.locate(DockPanelId(std::string("app.help.contents"))).stack;
    require(layout.locate(DockPanelId(std::string("app.help.index"))).stack == stack &&
                layout.locate(DockPanelId(std::string("app.help.search"))).stack == stack,
            "Contents, Index and Search share one stack");
    require(layout.locate(DockPanelId(std::string("app.help.page"))).stack != stack, "the page stands apart");
    // Find in page.
    viewer.show_find("touches");
    require(viewer.find_bar_visible() && (*viewer.book()).find_count() >= 1U, "Find finds in the page");
    viewer.hide_find();
    require(!viewer.find_bar_visible(), "the find bar closes");
    // Keys: Alt+N selects Index, Alt+Left goes back, F6 moves to the book.
    viewer.select_tab(HelpNavigationTab::contents);
    (*program.window).perform_layout();
    require((*program.window).request_focus(viewer.contents_tree()), "focus in the contents");
    require((*program.window).dispatch_key({KeyAction::down, PhysicalKey::n, Modifier::alt}) &&
                viewer.selected_tab() == HelpNavigationTab::index,
            "Alt+N selects the index");
    const std::string before_back = viewer.current_page();
    static_cast<void>((*program.window).dispatch_key({KeyAction::down, PhysicalKey::left, Modifier::alt}));
    require(viewer.current_page() != before_back || !viewer.can_go_back(), "Alt+Left goes back");
    static_cast<void>((*program.window).dispatch_key({KeyAction::down, PhysicalKey::f6, Modifier::none}));
    require((*program.window).focused_control() == viewer.book(), "F6 moves to the paper");
    std::vector<std::string> printed;
    SubscriptionToken printing_token = help.print_requested().subscribe(RecordPrint{&printed});
    // Alt+Left came back to the results page, which is not printed; the
    // topic page ahead of it is.
    if (viewer.current_page().starts_with("search:")) {
        static_cast<void>((*program.window).dispatch_key({KeyAction::down, PhysicalKey::p, Modifier::control}));
        require(printed.empty(), "Ctrl+P on a results page asks for nothing");
        require(viewer.forward() && viewer.current_page() == "app.tools.eraser", "forward to the eraser");
    }
    static_cast<void>((*program.window).dispatch_key({KeyAction::down, PhysicalKey::p, Modifier::control}));
    require(printed.size() == 1U && printed[0] == viewer.current_page(), "Ctrl+P asks to print the page");
    // Hide folds the navigation pane to the edge; Show brings it back.
    viewer.set_navigation_visible(false);
    (*program.window).perform_layout();
    require(!viewer.navigation_visible() && !(*viewer.contents_tree()).effectively_visible(), "Hide hides the tabs");
    viewer.set_navigation_visible(true);
    (*program.window).perform_layout();
    require(viewer.navigation_visible(), "Show brings the pane back");
}

struct CountClicks final {
    std::size_t* clicks;
    void operator()(ButtonBase& button) const {
        static_cast<void>(button);
        ++*clicks;
    }
};

// Show me reveals and rings, and never invokes (help plan 2.4). Hunts the
// class: any path from a show link, the Show me button or show_control to
// a control's action, and a ring that stays when the user acts.
void show_me() {
    Program program = make_program();
    HelpBookSystem help{};
    static_cast<void>(help.load_built_in(program_locale));
    help.attach(*program.window);
    help.set_viewer(program.viewer);
    (*program.window).perform_layout();
    HelpBookViewer& viewer = *program.viewer;
    std::size_t clicks = 0U;
    SubscriptionToken clicked = (*program.silent).clicked().subscribe(CountClicks{&clicks});
    require(viewer.show("app.where"), "the page with a Show me link opens");
    const std::vector<HelpPageLink>& links = (*viewer.book()).page().links;
    std::size_t show_link = links.size();
    for (std::size_t index = 0U; index < links.size(); ++index) {
        if (links[index].kind == HelpLinkKind::show) show_link = index;
    }
    require(show_link < links.size(), "a show-titled link is a Show me link");
    require(viewer.page_names_control(), "the page names a control to show");
    require((*viewer.book()).activate_link(show_link), "the Show me link activates");
    (*program.window).perform_layout();
    require((*program.window).pointing_out() == program.silent, "the link rings its control");
    require(clicks == 0U, "Show me never invokes the control");
    require(viewer.status_text().find("Silent") != std::string::npos, "the status says what was shown");
    static_cast<void>((*program.window).dispatch_key({KeyAction::down, PhysicalKey::escape, Modifier::none}));
    require((*program.window).pointing_out() == nullptr, "the next key takes the ring back");
    // The Show me button shows the page's own control when the page is a
    // control's (HelpBookViewer::show_me): app.where, not the control its
    // body links to.
    require(viewer.show_me() && (*program.window).pointing_out() == program.where && clicks == 0U,
            "the Show me button rings without invoking");
    const HelpShowResult missing = help.show_control("app.nothing");
    require(!missing.found, "an unknown control is not found");
    // A control on a hidden tab page: its page is selected, nothing pressed.
    std::shared_ptr<TabControl> tabs = make_control<TabControl>(StableId("app.tabs"));
    std::shared_ptr<TabPage> first = make_control<TabPage>(StableId("app.tabs.first"), "First");
    std::shared_ptr<TabPage> second = make_control<TabPage>(StableId("app.tabs.second"), "Second");
    std::shared_ptr<Button> hidden = make_control<Button>(StableId("app.tabs.second.hidden"), "Hidden");
    std::size_t hidden_clicks = 0U;
    SubscriptionToken hidden_clicked = (*hidden).clicked().subscribe(CountClicks{&hidden_clicks});
    (*second).add_child(hidden);
    (*tabs).add_page(first);
    (*tabs).add_page(second);
    (*tabs).set_requested_bounds({10.0, 130.0, 300.0, 200.0});
    (*program.root).add_child(tabs);
    (*tabs).selected_tab = first;
    (*program.window).perform_layout();
    const HelpShowResult shown = help.show_control("app.tabs.second.hidden");
    require(shown.found && (*tabs).selected_tab.read() == second, "the hidden tab is revealed");
    require(shown.where.find("Second") != std::string::npos, "the result says which tab");
    (*program.window).perform_layout();
    require((*program.window).pointing_out() == hidden && hidden_clicks == 0U, "it is ringed, not pressed");
}

void system_routes() {
    Program program = make_program();
    HelpBookSystem help{};
    static_cast<void>(help.load_built_in(program_locale));
    help.attach(*program.window);
    help.set_viewer(program.viewer);
    (*program.window).perform_layout();
    // resolve: the eraser has a page; the pen has a line on tools' page;
    // silent has nothing and walks up to the window's page.
    const HelpTarget eraser = help.resolve(*program.eraser);
    require(eraser.page == "app.tools.eraser" && eraser.anchor.empty(), "a control with a body is its own page");
    const HelpTarget pen = help.resolve(*program.pen);
    require(pen.page == "app.tools" && pen.anchor == "app.tools.pen", "a help line is an anchor on the parent page");
    const HelpTarget silent = help.resolve(*program.silent);
    require(silent.page == "app" && !silent.home, "nothing on the way walks up to the window's page");
    // F1 on the focused pen.
    require((*program.window).request_focus(program.pen), "the pen takes focus");
    require((*program.window).dispatch_key({KeyAction::down, PhysicalKey::f1, Modifier::none}) &&
                (*program.viewer).current_page() == "app.tools",
            "F1 shows the focused control's page");
    // The window card: the pen's help line and More.
    require(help.show_card(program.pen) && help.popup_open(), "the card opens");
    const std::shared_ptr<HelpBook> card = help.popup_book();
    require(card != nullptr && (*card).page().links.size() == 1U && (*card).page().links[0].target == "app.tools" &&
                (*card).page().links[0].fragment == "app.tools.pen",
            "More goes to the pen's line on the tools page");
    // The card takes the focus into its layer, which dismisses on Escape.
    require((*program.window).dispatch_key({KeyAction::down, PhysicalKey::escape, Modifier::none}) &&
                !help.popup_open(),
            "Escape is taken and closes the card");
    help.close_popup();
    require(!help.popup_open(), "closing a closed popup leaves it closed");
    require(help.show_popup("app.tools", program.tools) && help.popup_open(), "a page popup opens");
    help.close_popup();
    // What's This: Shift+F1, then a click on the eraser.
    require((*program.window).dispatch_key({KeyAction::down, PhysicalKey::f1, Modifier::shift}) &&
                help.help_mode_active(),
            "Shift+F1 enters What's This");
    const Control::Ptr over = (*program.window).hit_test(Point{30.0, 60.0});
    require(over != nullptr && (*over).effective_cursor() == CursorKind::help,
            "the pointer over the window is the help cursor while What's This waits");
    PointerEvent press{};
    press.action = PointerAction::down;
    press.button = PointerButton::primary;
    press.position = Point{30.0, 60.0};
    static_cast<void>((*program.window).dispatch_pointer(press));
    require(!help.help_mode_active() && help.popup_open(), "the click ends the mode and shows the card");
    require((*help.popup_book()).page().stable_id == "app.tools.eraser", "the card is the eraser's");
    help.close_popup();
    require(help.enter_help_mode(*program.window), "the mode enters again");
    static_cast<void>((*program.window).dispatch_key({KeyAction::down, PhysicalKey::escape, Modifier::none}));
    require(!help.help_mode_active(), "Escape leaves What's This");
    // Program routes.
    HelpRequestEvent request{};
    request.target_stable_id = "app.tools.eraser";
    help.on_help_requested(request);
    require(request.handled && (*program.viewer).current_page() == "app.tools.eraser", "a HelpProvider request routes");
    RibbonToolTipHelpRequest ribbon{};
    ribbon.target_stable_id = "app.silent";
    ribbon.help_topic = "app.tools";
    help.on_ribbon_help(ribbon);
    require((*program.viewer).current_page() == "app.tools", "the ribbon's topic routes");
    // External links go to the program.
    std::vector<std::string> external;
    SubscriptionToken external_token = help.external_link().subscribe(RecordLink{&external});
    require((*program.viewer).show("app"), "the window page shows");
    HelpBook& book = *(*program.viewer).book();
    (*program.window).perform_layout();
    for (std::size_t link = 0U; link < book.page().links.size(); ++link) {
        if (book.page().links[link].kind == HelpLinkKind::external) static_cast<void>(book.activate_link(link));
    }
    require(external.size() == 1U && external[0] == "https://example.org", "an external link is offered");
    const HelpBookSystemSnapshot snapshot = help.snapshot();
    require(snapshot.attached_windows == 1U && snapshot.popups >= 3U && snapshot.help_mode_entries == 2U &&
                snapshot.external_links == 1U,
            "the snapshot counts what happened");
    help.detach(*program.window);
}

// The ribbon's help button (owner ruling N4): attach_ribbon answers it with the
// window card, the window's help line and More to the window's page, beside
// the ribbon; a ribbon in no attached window shows nothing.
void ribbon_help_card() {
    Program program = make_program();
    std::shared_ptr<Ribbon> ribbon = make_control<Ribbon>(StableId("app.ribbon"));
    (*ribbon).set_requested_bounds({0.0, 400.0, 300.0, 115.0});
    (*ribbon).help_button_visible = true;
    (*program.root).add_child(ribbon);
    HelpBookSystem help{};
    static_cast<void>(help.load_built_in(program_locale));
    help.attach(*program.window);
    help.attach_ribbon(*ribbon);
    (*program.window).perform_layout();
    const std::uint64_t requests = help.snapshot().requests;
    (*ribbon).request_help();
    require(help.snapshot().requests == requests + 1U && help.popup_open(), "the help button opens a card");
    const std::shared_ptr<HelpBook> card = help.popup_book();
    require(card != nullptr && (*card).page().stable_id == "app" && !(*card).page().runs.empty() &&
                (*card).page().runs[0].text == "The drawing window.",
            "the card is the window's help line");
    require((*card).page().links.size() == 1U && (*card).page().links[0].target == "app",
            "More goes to the window's page");
    help.close_popup();
    const RibbonHelpRequest routed{"app.ribbon", {}};
    help.on_ribbon_button_help(routed);
    require(help.popup_open() && (*help.popup_book()).page().stable_id == "app",
            "the program may route the request itself");
    help.close_popup();
    std::shared_ptr<Ribbon> stray = make_control<Ribbon>(StableId("stray.ribbon"));
    help.attach_ribbon(*stray);
    (*stray).request_help();
    require(!help.popup_open(), "a ribbon in no attached window shows nothing");
    help.detach(*program.window);
}

void printing() {
    Program program = make_program();
    HelpBookSystem help{};
    static_cast<void>(help.load_built_in(program_locale));
    help.attach(*program.window);
    help.set_viewer(program.viewer);
    (*program.window).perform_layout();
    HelpBook& book = *(*program.viewer).book();
    HelpPrintOptions options{};
    options.program_title = "Sketch";
    HelpPrintPlan plan;
    plan_help_print(book, options, plan);
    require(plan.sheets.size() == 1U && plan.content_height > 0.0, "a short page prints on one sheet");
    options.sheet = Size{816.0, 260.0};
    plan_help_print(book, options, plan);
    require(plan.sheets.size() >= 2U, "a short sheet breaks the page");
    double covered = 0.0;
    for (const HelpPrintSheet& sheet : plan.sheets) {
        require(sheet.top == covered && sheet.height > 0.0, "sheets follow each other without gaps");
        covered += sheet.height;
    }
    require(covered == plan.content_height, "the sheets cover the page");
}

// Help H1's round trip: author (the built-in file, a HelpProvider and a
// property set in code), export the template, apply a user override made
// from it, read it back; then the way back, removal and a translation.
void language_files() {
    Program program = make_program();
    HelpBookSystem help{};
    require(static_cast<bool>(help.load_built_in(program_locale)), "the built-in file loads");
    help.attach(*program.window);
    HelpProvider provider(*program.window);
    provider.set_help_string(program.silent, "Does nothing, quietly.");
    provider.set_help_keyword(program.silent, "silence; quiet, button");
    require((*program.silent).help_line.read() == "Does nothing, quietly." &&
                (*program.silent).keywords.read() == "silence; quiet, button",
            "HelpProvider writes the control's help line and keywords");
    (*program.pen).help = "Hold the button down and drag.";
    require(provider.help_string(*program.pen).empty() && provider.help_keyword(*program.silent) == "silence; quiet, button",
            "HelpProvider's getters read the controls' fields");
    bool refused = false;
    try {
        (*program.pen).keywords = "pen;;drawing";
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused && (*program.pen).keywords.read().empty(), "a malformed keyword list is refused, nothing changed");

    // The template: the built-in file, the program's values and the
    // declared text, with the built-in text as values.
    const XmlWriteResult exported = help.export_template("");
    require(static_cast<bool>(exported), "the template exports");
    const LocaleReadResult reread = read_locale(exported.text);
    require(static_cast<bool>(reread) && reread.info.language == "en" && reread.rejections.empty(),
            "the template reads back as a locale file");
    const LocaleRecord* silent = reread.records.find("app.silent");
    require(silent != nullptr && locale_record_field(*silent, LocaleField::text) == stxlib::Optional<gui_forms::String>::of("Silent") &&
                locale_record_field(*silent, LocaleField::help_line) ==
                    stxlib::Optional<gui_forms::String>::of("Does nothing, quietly.") &&
                locale_record_field(*silent, LocaleField::keywords) ==
                    stxlib::Optional<gui_forms::String>::of("silence; quiet, button"),
            "the template lists a record's file text and its program help fields");
    const LocaleRecord* pen = reread.records.find("app.tools.pen");
    require(pen != nullptr &&
                locale_record_field(*pen, LocaleField::help_line) == stxlib::Optional<gui_forms::String>::of("Draws freehand lines.") &&
                locale_record_field(*pen, LocaleField::help) ==
                    stxlib::Optional<gui_forms::String>::of("Hold the button down and drag."),
            "a help body set in code joins the file's help line");

    // A user override made from the template wins per field.
    LocaleLayer overrides;
    overrides.set("app.silent", LocaleField::help_line, "My own note.");
    LocaleFileInfo user_info{};
    user_info.language = "en";
    const XmlWriteResult user_file = write_locale(overrides, user_info);
    require(static_cast<bool>(user_file) && static_cast<bool>(help.load_user_overrides(user_file.text)),
            "the user's file loads");
    const LocaleResolvedField line = help.resolve_field("app.silent", LocaleField::help_line);
    require(line.text == "My own note." && line.origin == stxlib::Optional<gui_forms::LocaleLayerKind>::of(LocaleLayerKind::user), "the override reads back");
    const LocaleResolvedField keywords = help.resolve_field("app.silent", LocaleField::keywords);
    require(keywords.text == "silence; quiet, button" && keywords.origin == stxlib::Optional<gui_forms::LocaleLayerKind>::of(LocaleLayerKind::program),
            "fields the override leaves out keep the program's value");
    const HelpResolvedRecord shown = help.catalog().resolve("app.silent");
    require(shown.help_line.text == "My own note." && shown.help_line.origin == stxlib::Optional<gui_forms::HelpLayer>::of(HelpLayer::user),
            "the help view shows the override");
    require(provider.help_string(*program.silent) == "Does nothing, quietly.",
            "getters return the program's value, never the override");
    const XmlWriteResult again = help.export_template("");
    require(static_cast<bool>(again) && again.text.find("My own note.") == std::string::npos,
            "the template never carries the user's overrides");

    // The way back, then removing the file.
    help.use_built_in_language(true);
    require(help.resolve_field("app.silent", LocaleField::help_line).origin == stxlib::Optional<gui_forms::LocaleLayerKind>::of(LocaleLayerKind::program),
            "the way back sets the override aside");
    help.use_built_in_language(false);
    require(help.resolve_field("app.silent", LocaleField::help_line).origin == stxlib::Optional<gui_forms::LocaleLayerKind>::of(LocaleLayerKind::user),
            "leaving the way back restores it");
    help.clear_user_overrides();
    require(help.resolve_field("app.silent", LocaleField::help_line).text == "Does nothing, quietly.",
            "without the file the program's value shows");
    provider.set_help_string(program.silent, "");
    require(help.resolve_field("app.silent", LocaleField::help_line).origin.absent(),
            "a value cleared in code leaves the program layer");

    // A translation, and the language rule for user files.
    constexpr std::string_view french =
        "<locale xml:lang=\"fr\" name=\"Fran\xc3\xa7" "ais\"><controls><control name=\"app\">"
        "<control name=\"tools\"><control name=\"pen\" text=\"Stylo\" help-line=\"Trace a main lev\xc3\xa9" "e.\"/>"
        "</control></control></controls></locale>";
    require(static_cast<bool>(help.load_translation(french)), "the translation loads");
    const LocaleResolvedField pen_line = help.resolve_field("app.tools.pen", LocaleField::help_line);
    require(pen_line.origin == stxlib::Optional<gui_forms::LocaleLayerKind>::of(LocaleLayerKind::translation), "the translation's field shows");
    const LocaleResolvedField pen_body = help.resolve_field("app.tools.pen", LocaleField::help);
    require(pen_body.origin == stxlib::Optional<gui_forms::LocaleLayerKind>::of(LocaleLayerKind::program) && pen_body.fallback,
            "an untranslated field falls back to the program's value, marked");
    const LocaleReadResult english_user = help.load_user_overrides(user_file.text);
    require(english_user.error == LocaleFileError::language_mismatch, "an English user file is refused under French");
    const XmlWriteResult french_template = help.export_template("fr");
    require(static_cast<bool>(french_template) && french_template.text.find("Stylo") != std::string::npos &&
                french_template.text.find("Hold the button down and drag.") != std::string::npos,
            "a language's template continues its translation over the built-in text");
    help.detach(*program.window);
}

} // namespace

// Cancels What's This from the control that loses focus as it is entered.
struct CancelHelpModeOnBlur final {
    HelpBookSystem* help{};
    void operator()(bool focused) const {
        if (!focused) (*help).cancel_help_mode();
    }
};

// What's This as one presentation state: cancelled by a focus handler while
// it is entered, it reports false and leaves no scope; it enters cleanly
// afterwards. A popup replaced by another leaves one popup.
void help_mode_cancelled_while_entering() {
    Program program = make_program();
    HelpBookSystem help{};
    static_cast<void>(help.load_built_in(program_locale));
    help.attach(*program.window);
    (*program.window).perform_layout();
    require((*program.window).request_focus(program.pen), "the pen takes focus");
    SubscriptionToken blurred = (*program.pen).focus_observed().subscribe(CancelHelpModeOnBlur{&help});
    const bool entered = help.enter_help_mode(*program.window);
    blurred.disconnect();
    require(!entered && !help.help_mode_active() && (*program.window).focus_scope_depth() == 0U,
            "a cancel while What's This is entered is served and leaves no scope");
    require(help.enter_help_mode(*program.window) && help.help_mode_active(), "What's This enters afterwards");
    help.cancel_help_mode();
    require(!help.help_mode_active() && (*program.window).focus_scope_depth() == 0U, "and leaves cleanly");

    require(help.show_popup("app.tools", program.tools) && help.popup_open(), "a page popup opens");
    const std::shared_ptr<HelpBook> first = help.popup_book();
    require(help.show_card(program.pen) && help.popup_open() && help.popup_book() != nullptr &&
                help.popup_book() != first,
            "a card replaces it");
    help.close_popup();
    require(!help.popup_open() && help.popup_book() == nullptr, "and closes");
    help.detach(*program.window);
}

// N3 (state hunt, 2026-11-23): the window refuses a scope outside an active
// containing scope; the open must leave nothing shown, as the breaker found
// it did not (shown, with no scope).
void help_mode_refused_and_revoked() {
    Program program = make_program();
    HelpBookSystem help{};
    static_cast<void>(help.load_built_in(program_locale));
    help.attach(*program.window);
    Window& window = *program.window;
    window.perform_layout();
    const FocusScopeId fenced = window.begin_focus_scope(program.tools);
    bool refused = false;
    try {
        static_cast<void>(help.enter_help_mode(window));
    } catch (const std::logic_error&) {
        refused = true;
    }
    require(refused && !help.help_mode_active() && help.agrees_with_itself() && window.focus_scope_depth() == 1U,
            "What's This refused a scope is not left active");
    require(window.end_focus_scope(fenced) && help.enter_help_mode(window) && help.help_mode_active(),
            "once the containing scope ends, What's This enters");
    // S6: the window takes the pick layer back itself (its root hidden);
    // help mode ends without touching the window again.
    (*program.root).visible = false;
    window.perform_layout();
    require(!help.help_mode_active() && help.agrees_with_itself(), "a revoked pick layer ends What's This");
    (*program.root).visible = true;
    window.perform_layout();
    help.cancel_help_mode();
    require(help.enter_help_mode(window) && help.help_mode_active() && help.agrees_with_itself(),
            "What's This enters again afterwards");
    help.cancel_help_mode();
    require(!help.help_mode_active() && window.focus_scope_depth() == 0U, "and leaves cleanly");
    help.detach(window);
}

// STXC A6: a constant topic table, handed to the system at run time, joins
// the contents where its places say and the template export, after nothing
// ran before main.
constexpr HelpTopicRecord table_topics[] = {
    {StableIdLiteral("app.topic.start"), "Start drawing", "Pick [a tool](app.tools) and drag.\n",
     HelpTopicPlace::top(), "Where drawing starts.", "start; drawing"},
    {StableIdLiteral("app.topic.pens"), "About pens", "Pens draw lines.\n", HelpTopicPlace::under("app.tools")},
};

void topic_tables() {
    Program program = make_program();
    HelpBookSystem help{};
    require(static_cast<bool>(help.load_built_in(program_locale)), "the program's locale loads");
    help.attach(*program.window);
    help.set_viewer(program.viewer);
    const std::shared_ptr<const HelpBookSection> before = help.section();
    require(before != nullptr && (*before).contents.nodes[0].stable_id != "app.topic.start",
            "a table not yet given is not in the contents");
    help.add_topics(table_topics);
    const std::shared_ptr<const HelpBookSection> section = help.section();
    require(section != nullptr && section != before && help.compile().rejections.empty(),
            "adding a table compiles the section again, cleanly");
    const std::vector<HelpContentsNode>& nodes = (*section).contents.nodes;
    require(!nodes.empty() && nodes[0].stable_id == "app.topic.start" && nodes[0].topic &&
                nodes[0].title == "Start drawing",
            "a top topic of the table opens the contents");
    std::size_t tools = nodes.size();
    std::size_t pens = nodes.size();
    for (std::size_t index = 0U; index < nodes.size(); ++index) {
        if (nodes[index].stable_id == "app.tools") tools = index;
        if (nodes[index].stable_id == "app.topic.pens") pens = index;
    }
    require(tools < nodes.size() && pens < nodes.size() && nodes[pens].topic &&
                nodes[pens].parent == static_cast<std::uint32_t>(tools),
            "a topic placed under a record is its child");
    require(help.show("app.topic.start") && (*program.viewer).current_page() == "app.topic.start",
            "a table topic opens in the viewer");
    const XmlWriteResult exported = help.export_template("");
    const LocaleReadResult reread = read_locale(exported.text);
    require(static_cast<bool>(exported) && static_cast<bool>(reread), "the template exports and reads back");
    const LocaleRecord* start = reread.records.find("app.topic.start");
    require(start != nullptr &&
                locale_record_field(*start, LocaleField::text) == stxlib::Optional<gui_forms::String>::of(std::string("Start drawing")) &&
                locale_record_field(*start, LocaleField::help_line) ==
                    stxlib::Optional<gui_forms::String>::of(std::string("Where drawing starts.")) &&
                locale_record_field(*start, LocaleField::keywords) == stxlib::Optional<gui_forms::String>::of(std::string("start; drawing")),
            "the template lists a table topic's text, help line and keywords");
}

int main() {
    help_mode_refused_and_revoked();
    paper_pane();
    viewer();
    show_me();
    system_routes();
    help_mode_cancelled_while_entering();
    ribbon_help_card();
    printing();
    language_files();
    topic_tables();
    std::cout << "help system tests passed\n";
    return 0;
}
