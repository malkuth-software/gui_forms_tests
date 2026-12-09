// gui_forms::Settings (notes planning/studies/SETTINGS_STORE.md, section 6;
// the owner's decisions of 2026-11-22): plan refusals, the window placement
// and grid layout text forms, every kept item through the files and back,
// recent-file order and path comparison, two copies of a program (a
// conflict, its resolution, reload on window activation adopting only
// unchanged items, the conflict notice). Undeclared names and list indices
// past the count fail fast: modes "undeclared" and "past_count" each end
// the process, which CTest checks (cmake/expect_fail_fast.cmake).

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/data_grid_view.hpp"
#include "gui_forms/controls/dock_workspace.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/ribbon_state.hpp"
#include "gui_forms/controls/settings.hpp"
#include "gui_forms/controls/toast.hpp"
#include "gui_forms/window/window.hpp"

#include <stxlib/capabilities.hpp>
#include <stxlib/path.hpp>
#include <stxlib/settings.hpp>
#include <stxlib/text.hpp>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}

stxlib::TextView view_of(const std::string& text) {
    const stxlib::OperationResult<stxlib::TextView> checked = stxlib::validate_utf8(text.data(), text.size());
    require(checked.succeeded(), "test text is UTF-8");
    const stxlib::TextView result = *checked.value();
    return result;
}

std::string text_of(const std::string_view text) {
    std::string result(text);
    return result;
}

bool refused_with(const stxlib::OperationStatus& status, const stxlib::HostCode code) {
    if (status.succeeded()) return false;
    const bool result = (*status.error()).kind() == stxlib::ErrorKind::invalid_argument &&
                        (*status.error()).code() == static_cast<stxlib::u32>(code);
    return result;
}

// A fresh pair of folders (roaming, local) under the temporary directory.
struct Folders final {
    std::filesystem::path root{};
    std::filesystem::path roaming{};
    std::filesystem::path local{};

    explicit Folders(const std::string& name) {
        const long long stamp =
            static_cast<long long>(std::chrono::steady_clock::now().time_since_epoch().count());
        root = std::filesystem::temp_directory_path() / ("gui_forms_settings_" + name + "_" + std::to_string(stamp));
        roaming = root / "roaming";
        local = root / "local";
        std::filesystem::create_directories(roaming);
        std::filesystem::create_directories(local);
    }

    ~Folders() {
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
    }

    Folders(const Folders&) = delete;
    Folders& operator=(const Folders&) = delete;
};

stxlib::Path path_of(const std::filesystem::path& path) {
    const std::string text = path.string();
    stxlib::OperationResult<stxlib::Path> parsed = stxlib::Path::parse(view_of(text));
    require(parsed.succeeded(), "a temporary path parses");
    stxlib::Path result = std::move(parsed).take_value();
    return result;
}

// The plan every test program uses: one of each item and a preference.
SettingsPlan make_plan() {
    stxlib::OperationResult<SettingsPlan> created = SettingsPlan::create("app.example.settings-test");
    require(created.succeeded(), "a plan is created for a valid identity");
    SettingsPlan plan = std::move(created).take_value();
    require(plan.keep_window("main").succeeded(), "a window is kept");
    require(plan.keep_window("find").succeeded(), "a second window is kept");
    require(plan.keep_grid("files").succeeded(), "a grid is kept");
    require(plan.keep_dock_layout("ide").succeeded(), "a dock layout is kept");
    require(plan.keep_ribbon("main").succeeded(), "a ribbon is kept (names are per kind)");
    require(plan.keep_recent_files("documents", 3).succeeded(), "a recent list is kept");
    require(plan.keep_bookmarks("help").succeeded(), "bookmarks are kept");
    require(plan.preferences().add_integer("brush.size", 1, 64, 4).succeeded(), "a program key is added");
    return plan;
}

Settings open_settings(const Folders& folders) {
    stxlib::OperationResult<Settings> opened =
        Settings::open_in(make_plan(), path_of(folders.roaming), path_of(folders.local));
    require(opened.succeeded(), "settings open in fresh folders");
    Settings result = std::move(opened).take_value();
    return result;
}

void plan_refusals() {
    require(SettingsPlan::create("planpaint").failed(), "an identity needs three parts");
    require(SettingsPlan::create("app..x").failed(), "an identity has no empty part");
    require(SettingsPlan::create("App.example.x").failed(), "an identity is lower case");
    stxlib::OperationResult<SettingsPlan> versionless = SettingsPlan::create("app.example.x", 0);
    require(versionless.failed() && (*versionless.error()).code() == static_cast<stxlib::u32>(stxlib::HostCode::invalid_value),
            "preferences version 0 is refused");
    stxlib::OperationResult<SettingsPlan> created = SettingsPlan::create("app.example.x");
    require(created.succeeded(), "a valid identity makes a plan");
    SettingsPlan plan = std::move(created).take_value();
    require(refused_with(plan.keep_window(""), stxlib::HostCode::invalid_name), "an empty name is refused");
    require(refused_with(plan.keep_window("Main"), stxlib::HostCode::invalid_name), "a name is lower case");
    require(refused_with(plan.keep_window("a.b"), stxlib::HostCode::invalid_name), "a name has no '.'");
    require(refused_with(plan.keep_window(std::string(41, 'w')), stxlib::HostCode::invalid_name),
            "a name is at most 40 bytes");
    require(plan.keep_window(std::string(40, 'w')).succeeded(), "a 40-byte name is kept");
    require(plan.keep_window("main").succeeded(), "a window name is kept");
    require(refused_with(plan.keep_window("main"), stxlib::HostCode::invalid_name), "a repeated name is refused");
    require(plan.keep_grid("main").succeeded(), "the same name may name another kind");
    require(refused_with(plan.keep_recent_files("files", 0), stxlib::HostCode::invalid_value),
            "a recent list holds at least one path");
    require(refused_with(plan.keep_recent_files("files", 65), stxlib::HostCode::invalid_value),
            "a recent list holds at most 64 paths");

    SettingsPlan empty{};
    stxlib::OperationResult<Settings> refused = Settings::open(std::move(empty));
    require(refused.failed(), "an empty plan does not open");
}

void window_placement_form() {
    WindowPlacement placement{};
    placement.bounds = Rect{-1200.5, 40.0, 800.0, 600.25};
    placement.state = WindowPlacementState::maximized;
    placement.monitor_id = "DELL U2720Q #2";
    const std::string text = window_placement_text(placement);
    require(text == "1 -1200.5 40 800 600.25 maximized DELL U2720Q #2",
            "the placement text is stable, the monitor id last");
    const stxlib::Optional<WindowPlacement> parsed = parse_window_placement(text);
    require(parsed.present(), "the placement text reads back");
    const WindowPlacement& read = *parsed.value();
    require(read.bounds == placement.bounds && read.state == placement.state && read.monitor_id == "DELL U2720Q #2",
            "the placement round-trips");

    require(!parse_window_placement("2 0 0 10 10 normal x").present(), "another version is not read");
    require(!parse_window_placement("1 0 0 0 10 normal x").present(), "an empty width is not read");
    require(!parse_window_placement("1 0 0 10 10 iconic x").present(), "an unknown state is not read");
    require(!parse_window_placement("1 0 0 10").present(), "a short text is not read");
    require(!parse_window_placement("1 0 nan 10 10 normal").present(), "a coordinate that is not finite is not read");
    const stxlib::Optional<WindowPlacement> without_monitor = parse_window_placement("1 0 0 10 10 normal");
    require(without_monitor.present() && (*without_monitor.value()).monitor_id.empty(), "the monitor id may be absent");

    require(placement_state_of(FormWindowState::minimized, false) == WindowPlacementState::normal,
            "a minimized window comes back normal");
    require(placement_state_of(FormWindowState::maximized, false) == WindowPlacementState::maximized,
            "a maximized window comes back maximized");
    require(placement_state_of(FormWindowState::normal, true) == WindowPlacementState::full_screen,
            "full screen wins over the window state");

    std::vector<HostMonitor> monitors{};
    monitors.push_back(HostMonitor{"laptop", Rect{0.0, 0.0, 1440.0, 900.0}, Rect{0.0, 25.0, 1440.0, 875.0}, 2.0, true});
    const WindowPlacement fitted = fit_window_placement(placement, std::span<const HostMonitor>(monitors));
    require(fitted.monitor_id == "laptop", "a gone monitor falls back to the primary");
    require(fitted.bounds.width == 800.0 && fitted.bounds.height == 600.25, "the fitted window keeps its size");
    require(fitted.bounds.x >= 0.0 - 800.0 + 64.0 && fitted.bounds.y >= 25.0, "the fitted caption is reachable");
    const WindowPlacement unchanged = fit_window_placement(placement, std::span<const HostMonitor>());
    require(unchanged.bounds == placement.bounds && unchanged.monitor_id == "DELL U2720Q #2",
            "with no monitors the placement is unchanged");
}

std::shared_ptr<DataGridView> make_grid(const char* id) {
    std::shared_ptr<DataGridView> grid = make_control<DataGridView>(StableId(std::string(id)));
    std::vector<DataGridViewColumn> columns;
    columns.push_back({.name = "name", .header_text = "Name", .width = 120.0});
    columns.push_back({.name = "size", .header_text = "Size", .width = 60.0});
    columns.push_back({.name = "", .header_text = "Unnamed", .width = 40.0});
    columns.push_back({.name = "kind", .header_text = "Kind", .width = 80.0});
    (*grid).set_columns(std::move(columns));
    return grid;
}

void grid_layout_form() {
    std::shared_ptr<DataGridView> grid = make_grid("settings.grid.source");
    (*grid).set_column_width(1, 75.5);
    (*grid).set_column_visible(3, false);
    (*grid).set_column_display_index(0, DataGridViewDisplayIndex{1});
    require((*grid).sort(1, DataGridViewSortDirection::descending), "unbound rows sort");
    const std::string written = grid_layout_text(*grid);
    require(written.rfind("gui_forms.grid_layout 1\n", 0) == 0U, "the grid layout starts with its header");
    require(written.find("column=1 1 120 name\n") != std::string::npos &&
                written.find("1 75.5 size\n") != std::string::npos &&
                written.find(" 0 80 kind\n") != std::string::npos,
            "each named column keeps its display index, visibility and width");
    require(written.find("Unnamed") == std::string::npos && written.find(" 40 ") == std::string::npos,
            "a column without a name is not kept");
    require(written.find("sort=descending size\n") != std::string::npos, "the sorted column is kept");

    std::shared_ptr<DataGridView> target = make_grid("settings.grid.target");
    require(apply_grid_layout(*target, written), "the layout applies");
    require((*target).columns()[1].width == 75.5 && !(*target).columns()[3].visible &&
                (*target).column_display_index(0).value == 1U,
            "widths, visibility and order come back");
    const stxlib::Optional<std::size_t> sorted = (*target).sorted_column();
    require(sorted.present() && *sorted.value() == 1U &&
                (*target).sort_order() == DataGridViewSortDirection::descending,
            "the sort comes back");

    std::shared_ptr<DataGridView> untouched = make_grid("settings.grid.untouched");
    require(!apply_grid_layout(*untouched, "gui_forms.grid_layout 2\n"), "another version is refused");
    require(!apply_grid_layout(*untouched, "gui_forms.grid_layout 1\ncolumn=x 1 10 name\n"),
            "a malformed column line is refused");
    require((*untouched).columns()[0].width == 120.0, "a refused layout changes nothing");
    require(apply_grid_layout(*untouched, "gui_forms.grid_layout 1\ncolumn=0 1 5 name\ncolumn=0 1 50 gone\n"),
            "unknown names are skipped");
    require((*untouched).columns()[0].width == (*untouched).columns()[0].minimum_width,
            "a width below the minimum takes the minimum");
}

void items_through_files() {
    Folders folders("items");
    {
        Settings settings = open_settings(folders);
        require(!settings.window_placement("main").present(), "nothing is kept at first");
        require(settings.recent_file_count("documents") == 0U && settings.bookmark_count("help") == 0U,
                "lists start empty");
        const RibbonStateParseResult fresh = settings.ribbon_state("main");
        require(fresh.diagnostics.empty() && fresh.state == RibbonState{}, "an unkept ribbon is the default");

        WindowPlacement placement{};
        placement.bounds = Rect{10.0, 20.0, 640.0, 480.0};
        require(settings.set_window_placement("main", placement).succeeded(), "a placement is set");
        RibbonState ribbon{};
        ribbon.quick_access_command_ids = {"save", "undo"};
        ribbon.minimized = true;
        require(settings.keep_ribbon_state("main", ribbon).succeeded(), "a ribbon state is kept");
        require(settings.add_recent_file("documents", "/Users/x/a.rspaint").succeeded(), "a recent file is added");
        const std::vector<std::string_view> ids{"intro", "drawing/brushes"};
        require(settings.set_bookmarks("help", std::span<const std::string_view>(ids)).succeeded(), "bookmarks are set");
        const std::string not_utf8("\xff\xfe");
        const std::vector<std::string_view> bad{"intro", not_utf8};
        require(settings.set_bookmarks("help", std::span<const std::string_view>(bad)).failed(),
                "an id that is not UTF-8 is refused");
        require(settings.preferences().set_integer("brush.size", 9).succeeded(), "a program key is set");
        std::shared_ptr<DataGridView> grid = make_grid("settings.items.grid");
        (*grid).set_column_width(0, 200.0);
        require(settings.keep_grid_layout("files", *grid).succeeded(), "a grid layout is kept");
        DockWorkspace workspace("settings.items.ide");
        require(settings.keep_dock_layout("ide", workspace).succeeded(), "a dock layout is kept");
        require(settings.save().succeeded(), "everything saves");
        require(settings.finish().succeeded(), "the run finishes");
    }
    require(std::filesystem::exists(folders.roaming / "preferences.settings") &&
                std::filesystem::exists(folders.local / "layout.settings") &&
                std::filesystem::exists(folders.local / "recent.settings"),
            "the three files are written where their placement says");
    Settings settings = open_settings(folders);
    const stxlib::Optional<WindowPlacement> placement = settings.window_placement("main");
    require(placement.present() && (*placement.value()).bounds == (Rect{10.0, 20.0, 640.0, 480.0}),
            "the placement reads back");
    require(!settings.window_placement("find").present(), "another window stays unkept");
    const RibbonStateParseResult ribbon = settings.ribbon_state("main");
    require(ribbon.diagnostics.empty() && ribbon.state.minimized && ribbon.state.quick_access_command_ids.size() == 2U,
            "the ribbon state reads back");
    require(settings.recent_file_count("documents") == 1U &&
                text_of(settings.recent_file("documents", 0)) == "/Users/x/a.rspaint",
            "the recent file reads back");
    require(settings.bookmark_count("help") == 2U && text_of(settings.bookmark("help", 1)) == "drawing/brushes",
            "the bookmarks read back");
    require(settings.preferences().integer("brush.size") == 9, "the program key reads back");
    std::shared_ptr<DataGridView> grid = make_grid("settings.items.restored");
    require(settings.restore_grid_layout("files", *grid) && (*grid).columns()[0].width == 200.0,
            "the grid layout reads back");
    DockWorkspace workspace("settings.items.ide");
    const DockRestoreResult restored = settings.restore_dock_layout("ide", workspace);
    require(restored.status == DockRestoreStatus::restored, "the dock layout reads back");
    require(settings.diagnostic_count() == 0U, "a clean round trip has no diagnostics");
    require(settings.diagnostic(0).key.empty(), "past the count, diagnostic() is empty");
}

void recent_files() {
    Folders folders("recent");
    Settings settings = open_settings(folders);
    require(settings.add_recent_file("documents", "C:\\Docs\\a.txt").succeeded(), "a drive path is added");
    require(settings.add_recent_file("documents", "/srv/b.txt").succeeded(), "a second path is added");
    require(settings.add_recent_file("documents", "c:/docs/./a.txt").succeeded(), "the first again, spelled otherwise");
    require(settings.recent_file_count("documents") == 2U, "the same file is listed once");
    require(text_of(settings.recent_file("documents", 0)) == "c:/docs/./a.txt" &&
                text_of(settings.recent_file("documents", 1)) == "/srv/b.txt",
            "the latest spelling is first");
    require(settings.add_recent_file("documents", "/srv/B.txt").succeeded(), "a POSIX path differing in case is added");
    require(settings.recent_file_count("documents") == 3U, "POSIX paths compare with case");
    require(settings.add_recent_file("documents", "/srv/c.txt").succeeded(), "a fourth path is added");
    require(settings.recent_file_count("documents") == 3U && text_of(settings.recent_file("documents", 2)) == "c:/docs/./a.txt",
            "the oldest drops past the maximum");
    require(settings.remove_recent_file("documents", "/srv//B.txt").succeeded(), "a path is removed");
    require(settings.recent_file_count("documents") == 2U, "the removed path is gone");
    require(settings.remove_recent_file("documents", "/nowhere").succeeded() &&
                settings.recent_file_count("documents") == 2U,
            "removing an unlisted path changes nothing");
    require(refused_with(settings.add_recent_file("documents", ""), stxlib::HostCode::invalid_value),
            "an empty path is refused");
    require(refused_with(settings.add_recent_file("documents", std::string(4097, 'p')), stxlib::HostCode::invalid_value),
            "a path past 4096 bytes is refused");
    require(refused_with(settings.add_recent_file("documents", std::string("/x/\xff")), stxlib::HostCode::invalid_value),
            "a path that is not UTF-8 is refused");
    require(settings.clear_recent_files("documents").succeeded() && settings.recent_file_count("documents") == 0U,
            "the list clears");
}

// Mode "undeclared": a name declared for another kind is a defect for this
// one, which ends the process (prints "survived" only if it did not).
void undeclared_name_stops() {
    Folders folders("undeclared");
    Settings settings = open_settings(folders);
    static_cast<void>(settings.window_placement("files"));
    std::cout << "survived\n";
}

// Mode "past_count": an index past a list's count ends the process.
void index_past_count_stops() {
    Folders folders("past-count");
    Settings settings = open_settings(folders);
    static_cast<void>(settings.recent_file("documents", 0));
    std::cout << "survived\n";
}

WindowPlacement placement_at(double x) {
    WindowPlacement placement{};
    placement.bounds = Rect{x, 0.0, 300.0, 200.0};
    return placement;
}

double placement_x(const Settings& settings, const std::string_view name) {
    const stxlib::Optional<WindowPlacement> placement = settings.window_placement(name);
    require(placement.present(), "a placement is kept");
    const double result = (*placement.value()).bounds.x;
    return result;
}

void two_copies() {
    Folders folders("copies");
    Settings first = open_settings(folders);
    Settings second = open_settings(folders);

    // Different items: both are written.
    require(first.set_window_placement("main", placement_at(1.0)).succeeded(), "the first copy moves main");
    require(second.set_window_placement("find", placement_at(2.0)).succeeded(), "the second copy moves find");
    require(first.save().succeeded() && second.save().succeeded(), "both copies save");
    require(first.conflict_count() == 0U && second.conflict_count() == 0U, "different items do not conflict");
    require(!first.window_placement("find").present(), "a copy's view is frozen until it reloads");

    // Reload on activation adopts only what this copy did not change.
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("settings.copies.root"));
    std::shared_ptr<Button> owner = make_control<Button>(StableId("settings.copies.owner"), "Save");
    (*owner).set_requested_bounds(Rect{10.0, 10.0, 120.0, 30.0});
    (*root).add_child(owner);
    Window window(root, Size{600.0, 400.0});
    window.perform_layout();
    first.follow_activation(window);
    require(first.add_recent_file("documents", "/mine").succeeded(), "the first copy changes its recent list");
    window.set_active(false);
    window.set_active(true);
    require(placement_x(first, "find") == 2.0, "activation adopts the other copy's saved item");
    require(first.recent_file_count("documents") == 1U && text_of(first.recent_file("documents", 0)) == "/mine",
            "activation keeps this copy's own unsaved change");

    // The same item: the second save is refused for that item.
    require(first.set_window_placement("main", placement_at(10.0)).succeeded(), "the first copy moves main again");
    require(second.set_window_placement("main", placement_at(20.0)).succeeded(), "the second copy moves main too");
    require(first.save().succeeded(), "the first copy saves first");
    require(second.save().succeeded(), "the second save succeeds as a whole");
    require(second.conflict_count() == 1U, "the second copy's change to main is a conflict");
    require(placement_x(second, "main") == 20.0, "the conflicting change stays in memory");

    // The notice offers "Use mine".
    const std::uint64_t toast = second.show_conflict_notice(window, owner);
    require(toast != 0U && window.toast_visible(), "the conflict notice shows");
    const std::shared_ptr<Toast> notice = std::dynamic_pointer_cast<Toast>(window.toast_content());
    require(notice != nullptr && (*notice).content().action_text == "Use mine", "the notice offers Use mine");
    (*notice).action_invoked().emit();
    require(second.conflict_count() == 0U, "Use mine settles the conflict");
    window.set_active(false);
    window.set_active(true);
    require(placement_x(first, "main") == 20.0, "Use mine wrote the second copy's value, which the first adopts");
    require(first.show_conflict_notice(window, owner) == 0U, "no conflict, no notice");

    // keep_theirs drops this copy's change.
    require(first.set_window_placement("find", placement_at(30.0)).succeeded(), "the first copy moves find");
    require(second.reload_if_changed().succeeded(), "the second copy reloads");
    require(second.set_window_placement("find", placement_at(40.0)).succeeded(), "the second copy moves find");
    require(second.save().succeeded() && first.save().succeeded(), "both save");
    require(first.conflict_count() == 1U, "the first copy's change to find conflicts");
    require(first.resolve_conflicts(stxlib::settings::Resolution::keep_theirs).succeeded(), "keep theirs");
    require(first.conflict_count() == 0U && placement_x(first, "find") == 40.0, "the other copy's value is adopted");

    // finish() keeps an unsettled change in a conflict copy.
    require(first.set_window_placement("main", placement_at(50.0)).succeeded(), "the first copy moves main");
    require(second.set_window_placement("main", placement_at(60.0)).succeeded(), "the second copy moves main");
    require(second.save().succeeded() && first.save().succeeded(), "both save");
    require(first.conflict_count() == 1U, "a conflict is left");
    first.stop_following();
    require(first.finish().succeeded(), "the first copy finishes");
    Settings third = open_settings(folders);
    require(third.conflict_copy_count() == 1U, "the next run finds the conflict copy");
    require(placement_x(third, "main") == 60.0, "the file kept the other copy's value");
    require(third.adopt_conflict_copies().succeeded() && third.conflict_copy_count() == 0U, "the copy is adopted");
    require(placement_x(third, "main") == 50.0, "adopting brings the unsettled change back");
    require(third.discard_conflict_copies().succeeded(), "discarding none succeeds");
}

} // namespace

int main(int argc, char** argv) {
    const std::string_view mode = argc >= 2 ? std::string_view(argv[1]) : std::string_view();
    if (mode == "undeclared") {
        undeclared_name_stops();
        return 0;
    }
    if (mode == "past_count") {
        index_past_count_stops();
        return 0;
    }
    plan_refusals();
    window_placement_form();
    grid_layout_form();
    items_through_files();
    recent_files();
    two_copies();
    std::cout << "Settings: plan refusals, text forms, items through files, recent files and two copies passed\n";
    return 0;
}
