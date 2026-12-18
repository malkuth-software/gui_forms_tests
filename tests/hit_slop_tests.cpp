// The class of a part taking presses outside what it draws, held to the
// window's hit slop switch (SurfaceRoot::set_hit_slop, owner 2026-12-15):
// every stock part with hit slop reports its drawn and hit boxes
// (collect_hit_areas, computed by the function its hit test reads), and
// - with the slop on, the default, a point 1 unit outside the drawn box,
//   on a side its hit box reaches past, is inside the hit box;
// - with it off, applied at the next settle, the same point is outside,
//   and the hit box lies inside the drawn one.
// The parts: SplitContainer's seam, MasterDetailView's (its
// SplitContainer's), DockSite's seam, ListView's and TreeListView's column
// dividers, TreeView's expander, PropertyList's group and row expanders and
// DateTimePicker's check box. A press at that point is also dispatched to a
// TreeView, a PropertyList row and a DateTimePicker: it toggles with the
// slop on and does nothing with it off, so the reported boxes are the ones
// the presses meet. A new part with slop that reports no area, or a site
// that ignores the switch, fails here.
//
// Execution context: one thread, the windows' UI thread; each window is
// headless (no host session) and owned by its phase.
#include "gui_forms/controls/date_time_picker.hpp"
#include "gui_forms/controls/dock_site.hpp"
#include "gui_forms/controls/dock_workspace.hpp"
#include "gui_forms/controls/dock_workspace_values.hpp"
#include "gui_forms/controls/list_view.hpp"
#include "gui_forms/controls/master_detail_view.hpp"
#include "gui_forms/controls/property_list.hpp"
#include "gui_forms/controls/split_container.hpp"
#include "gui_forms/controls/tree_list_view.hpp"
#include "gui_forms/controls/tree_view.hpp"
#include "gui_forms/diagnostics/hit_areas/hit_areas.hpp"
#include "gui_forms/docking/dock_layout/dock_layout.hpp"
#include "gui_forms/docking/types/dock_types.hpp"
#include "gui_forms/inspection/inspection_types.hpp"
#include "gui_forms/inspection/property_row_spec/property_row_spec.hpp"
#include "gui_forms/window.hpp"

#include <array>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

// The DockSite's panels: an empty Panel each.
struct PanelFactory final {
    void make(DockPanelCreation& creation) {
        creation.content = make_control<Panel>(StableId("slop.dock.content." + creation.panel.value));
    }
};

// Every part with hit slop, one of each, in one window.
struct Fixture final {
    PanelFactory factory{};
    std::unique_ptr<DockWorkspace> workspace;
    std::shared_ptr<Panel> root;
    std::shared_ptr<TreeView> tree;
    std::shared_ptr<PropertyList> properties;
    std::shared_ptr<DateTimePicker> picker;
};

void register_panel(Fixture& fixture, std::string_view id, DockPanelKind kind) {
    DockPanelRegistration registration{};
    registration.descriptor.id = DockPanelId(std::string(id));
    registration.descriptor.kind = kind;
    registration.descriptor.default_placement.side = DockSide::left;
    registration.descriptor.default_placement.ratio = 0.4;
    registration.descriptor.minimum_size = {60.0, 60.0};
    registration.title = std::string(id);
    registration.factory = Delegate<DockPanelCreation&>::bind<PanelFactory, &PanelFactory::make>(fixture.factory);
    static_cast<void>((*fixture.workspace).register_panel(registration));
    static_cast<void>((*fixture.workspace).show_panel(registration.descriptor.id));
}

void build(Fixture& fixture) {
    fixture.root = make_control<Panel>(StableId("slop.root"));
    Panel& root = *fixture.root;

    std::shared_ptr<SplitContainer> split = make_control<SplitContainer>(StableId("slop.split"));
    (*split).orientation = Orientation::vertical;
    (*split).set_requested_bounds({0.0, 0.0, 300.0, 150.0});
    (*split).splitter_distance = 140.0;
    root.add_child(split);

    std::shared_ptr<MasterDetailView> master_detail = make_control<MasterDetailView>(StableId("slop.master-detail"));
    MasterDetailLayout layout;
    layout.master_extent = 120.0;
    layout.master_minimum = 60.0;
    layout.detail_minimum = 60.0;
    layout.compact_threshold = 100.0;
    (*master_detail).set_master_detail_layout(layout);
    static_cast<void>((*master_detail).set_master(make_control<Panel>(StableId("slop.master-detail.master"))));
    static_cast<void>((*master_detail).set_detail(make_control<Panel>(StableId("slop.master-detail.detail"))));
    (*master_detail).set_requested_bounds({320.0, 0.0, 300.0, 150.0});
    root.add_child(master_detail);

    fixture.workspace = std::make_unique<DockWorkspace>("slop.workspace");
    register_panel(fixture, "tools", DockPanelKind::tool);
    register_panel(fixture, "document", DockPanelKind::document);
    std::shared_ptr<DockSite> site = make_control<DockSite>(StableId("slop.dock"), *fixture.workspace);
    (*site).set_requested_bounds({0.0, 160.0, 400.0, 200.0});
    root.add_child(site);

    std::shared_ptr<ListView> list = make_control<ListView>(StableId("slop.list"));
    (*list).view = ListViewView::details;
    (*list).set_columns({{.stable_id = "name", .text = "Name", .width = 120.0},
                         {.stable_id = "size", .text = "Size", .width = 80.0}});
    (*list).set_items({{.stable_id = "a", .text = "Alpha", .sub_items = {"1 KB"}},
                       {.stable_id = "b", .text = "Beta", .sub_items = {"2 KB"}}});
    (*list).set_requested_bounds({420.0, 160.0, 300.0, 120.0});
    root.add_child(list);

    std::shared_ptr<TreeListView> tree_list = make_control<TreeListView>(StableId("slop.tree-list"));
    (*tree_list).set_columns({{.stable_id = "task", .text = "Task", .width = 140.0},
                              {.stable_id = "owner", .text = "Owner", .width = 90.0}});
    TreeListNode parent{};
    parent.stable_id = "parent";
    parent.text = "Parent";
    parent.cells = {"Ana"};
    parent.expandable = true;
    parent.expanded = true;
    TreeListNode child{};
    child.stable_id = "child";
    child.text = "Child";
    child.cells = {"Kenji"};
    child.depth = 1U;
    (*tree_list).set_nodes({parent, child});
    (*tree_list).set_requested_bounds({420.0, 290.0, 300.0, 120.0});
    root.add_child(tree_list);

    fixture.tree = make_control<TreeView>(StableId("slop.tree"));
    TreeViewItem folder{};
    folder.stable_id = "folder";
    folder.text = "Folder";
    folder.expandable = true;
    folder.expanded = true;
    TreeViewItem file{};
    file.stable_id = "file";
    file.text = "File";
    file.depth = 1U;
    (*fixture.tree).set_items({folder, file});
    (*fixture.tree).set_requested_bounds({0.0, 380.0, 200.0, 150.0});
    root.add_child(fixture.tree);

    fixture.properties = make_control<PropertyList>(StableId("slop.properties"));
    PropertyGroupSpec group{.stable_id = "message", .title = "Message", .rows = {}};
    PropertyRowSpec delivery("delivery", "Delivery", "Normal");
    delivery.expandable = true;
    PropertyRowSpec importance("delivery.importance", "Importance", "Normal");
    importance.parent_id = "delivery";
    importance.depth = 1U;
    group.rows.push_back(std::move(delivery));
    group.rows.push_back(std::move(importance));
    std::vector<PropertyGroupSpec> groups;
    groups.push_back(std::move(group));
    (*fixture.properties).set_groups(std::move(groups));
    (*fixture.properties).set_requested_bounds({220.0, 380.0, 300.0, 200.0});
    root.add_child(fixture.properties);

    fixture.picker = make_control<DateTimePicker>(StableId("slop.picker"));
    (*fixture.picker).show_check_box = true;
    (*fixture.picker).checked = true;
    (*fixture.picker).set_requested_bounds({540.0, 420.0, 200.0, 24.0});
    root.add_child(fixture.picker);
}

// A point 1 unit outside `area`'s drawn box on a side its hit box reaches
// at least 1.5 past (with the slop on); the drawn box's centre when none
// does.
Point probe_of(const HitArea& area) {
    const Rect& drawn = area.drawn;
    const Rect& hit = area.hit;
    const double middle_x = drawn.x + drawn.width * 0.5;
    const double middle_y = drawn.y + drawn.height * 0.5;
    if (hit.right() - drawn.right() >= 1.5) return {drawn.right() + 1.0, middle_y};
    if (drawn.x - hit.x >= 1.5) return {drawn.x - 1.0, middle_y};
    if (hit.bottom() - drawn.bottom() >= 1.5) return {middle_x, drawn.bottom() + 1.0};
    if (drawn.y - hit.y >= 1.5) return {middle_x, drawn.y - 1.0};
    return {middle_x, middle_y};
}

bool inside(const Rect& outer, const Rect& inner) {
    const double slack = 0.001;
    const bool held = inner.x >= outer.x - slack && inner.y >= outer.y - slack &&
                      inner.right() <= outer.right() + slack && inner.bottom() <= outer.bottom() + slack;
    return held;
}

// The probes taken with the slop on, by part, for the phase with it off.
struct Probe final {
    std::uint64_t runtime_id{};
    std::string part;
    Point point{};
};

constexpr std::array<std::string_view, 6> parts_with_slop{"seam",         "column_divider", "expander",
                                                          "group_expander", "row_expander", "check"};

std::vector<Probe> check_slop_on(const std::vector<HitArea>& areas) {
    std::vector<Probe> probes;
    for (const std::string_view part : parts_with_slop) {
        bool seen = false;
        for (const HitArea& area : areas) {
            seen = seen || area.part == part;
        }
        require(seen, "no " + std::string(part) + " hit area is reported");
    }
    std::size_t seams = 0U;
    for (const HitArea& area : areas) {
        if (area.part == "seam") ++seams;
        const Point point = probe_of(area);
        require(!area.drawn.contains(point) && area.hit.contains(point),
                std::string(area.part) + ": with hit slop, a point 1 unit outside the drawn box is hit");
        probes.push_back({area.runtime_id, std::string(area.part), point});
    }
    // The SplitContainer's, the MasterDetailView's and the DockSite's.
    require(seams >= 3U, "a seam of each container is reported");
    return probes;
}

void check_slop_off(const std::vector<HitArea>& areas, const std::vector<Probe>& probes) {
    require(areas.size() == probes.size(), "the same parts are reported with the hit slop off");
    for (std::size_t index = 0; index < areas.size(); ++index) {
        const HitArea& area = areas[index];
        require(inside(area.drawn, area.hit),
                std::string(area.part) + ": without hit slop, the hit box lies inside the drawn box");
        require(!area.hit.contains(probes[index].point),
                std::string(area.part) + ": without hit slop, a point 1 unit outside the drawn box is not hit");
    }
}

// The first area of `part` reported by `control`.
const HitArea& area_of(const std::vector<HitArea>& areas, const Control& control, std::string_view part) {
    for (const HitArea& area : areas) {
        if (area.runtime_id == control.runtime_id().value && area.part == part) return area;
    }
    throw std::runtime_error("no " + std::string(part) + " area for control " +
                             std::to_string(control.runtime_id().value));
}
const HitArea& area_of(std::vector<HitArea>&& areas, const Control& control, std::string_view part) = delete;

void press(Window& window, Point point) {
    static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, point}));
    static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, point}));
}

// One phase in a fresh window, so no press of one phase counts as a second
// click of the other. With `slop` the probes are taken and returned;
// without, `probes` (the first phase's) are checked.
std::vector<Probe> run_phase(bool slop, const std::vector<Probe>& probes) {
    Fixture fixture{};
    build(fixture);
    Window window(fixture.root, Size{800.0, 620.0});
    require(window.hit_slop(), "the hit slop is on by default");
    if (!slop) {
        window.set_hit_slop(false);
        require(window.hit_slop(), "set_hit_slop takes force at the next settle, not at the write");
    }
    window.perform_layout();
    require(window.hit_slop() == slop, "the settle applies the hit slop setting");
    std::vector<HitArea> areas;
    collect_hit_areas(*fixture.root, areas);
    std::vector<Probe> taken;
    if (slop) {
        taken = check_slop_on(areas);
    } else {
        check_slop_off(areas, probes);
    }
    const std::vector<Probe>& points = slop ? taken : probes;
    // The presses meet the reported boxes.
    for (const Probe& probe : points) {
        if (probe.runtime_id == (*fixture.tree).runtime_id().value && probe.part == "expander") {
            const bool before = (*fixture.tree).expanded("folder");
            press(window, probe.point);
            window.perform_layout();
            require(((*fixture.tree).expanded("folder") != before) == slop,
                    "a press 1 unit outside the TreeView's expander toggles it only with hit slop");
            break;
        }
    }
    for (const Probe& probe : points) {
        if (probe.runtime_id == (*fixture.properties).runtime_id().value && probe.part == "row_expander") {
            press(window, probe.point);
            window.perform_layout();
            const bool expanded =
                (*fixture.properties).row_expanded("delivery") == stxlib::Optional<bool>::of(true);
            require(expanded == slop,
                    "a press 1 unit outside the PropertyList row's expander toggles it only with hit slop");
            break;
        }
    }
    require(area_of(areas, *fixture.picker, "check").drawn.width > 0.0, "the check box is drawn");
    for (const Probe& probe : points) {
        if (probe.runtime_id == (*fixture.picker).runtime_id().value && probe.part == "check") {
            press(window, probe.point);
            window.perform_layout();
            require((*fixture.picker).checked.read() != slop,
                    "a press 1 unit outside the DateTimePicker's check box clears it only with hit slop");
            break;
        }
    }
    return taken;
}

} // namespace

int main() {
    try {
        const std::vector<Probe> probes = run_phase(true, {});
        static_cast<void>(run_phase(false, probes));
    } catch (const std::exception& failure) {
        std::cerr << "gui_forms_hit_slop_tests: " << failure.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "gui_forms_hit_slop_tests passed\n";
    return EXIT_SUCCESS;
}
