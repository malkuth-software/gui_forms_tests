// What a window shows in its Popup slots, as a model reads and acts on it:
// a menu, its open submenu and a drop-down's list live in Popup windows of
// their own, and are part of the window's tree all the same.
//
// - For every shown Popup slot, each node its window publishes is in the
//   window's flattened tree and in snapshot's outline, with its bounds in
//   the window's client coordinates, and the nodes that read as focused are
//   one chain: each an ancestor of the next (a focused container and its
//   own current item), across the window and its Popup slots.
// - An act on such a node by its stable ID reaches it.
// - The window behind a menu or a drop-down stays in the tree, whether the
//   run has Popup windows or the menu shows on the overlay layer; a modal
//   layer still hides it, and a drop-down opened in the layer does not give
//   it back.
// - A tooltip's window is never in the tree.
#include "gui_forms/application.hpp"
#include "gui_forms/basic_controls.hpp"
#include "gui_forms/commands.hpp"
#include "gui_forms/control.hpp"
#include "gui_forms/controls/combo_box.hpp"
#include "gui_forms/controls/menu_strip.hpp"
#include "gui_forms/controls/modal_layer.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/host.hpp"
#include "gui_forms/window.hpp"
#include "application/headless_application.hpp"
#include "src/controls/automation/control/automation_control.hpp"
#include "src/controls/automation/core/automation_core.hpp"
#include "support/named_callbacks.hpp"

#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <stxlib/optional.hpp>

namespace {
using namespace gui_forms;
using namespace gui_forms::automation;
namespace callbacks = gui_forms::test_support;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

bool contains(const std::string& text, std::string_view part) {
    const bool found = text.find(part) != std::string::npos;
    return found;
}

bool near(double left, double right) noexcept {
    const bool close = std::abs(left - right) < 0.001;
    return close;
}

struct KeepReady final {
    ApplicationWindowHandle* handle{};
    Window** model{};
    void operator()(Window& window, ApplicationWindowHandle value) const {
        *handle = value;
        *model = &window;
    }
};

// Lets a model take control when its first act asks.
class TakingPresenter final : public AutomationPresenter {
public:
    std::size_t takes{};

    void window_attached(Window&) override {}
    void window_detached(Window&) noexcept override {}
    void client_changed(const ClientIdentity&) override {}
    void activity(Window&, AutomationActivity) override {}
    void calls_finished() noexcept override {}
    void pointer_moved(Window&, Point, bool) noexcept override {}
    void control_changed(ControlState, const ClientIdentity&) override {}
    void ask_take(const ClientIdentity&, std::chrono::milliseconds) override { ++takes; }
    void offer_take_back(const ClientIdentity&) override {}
    void ask_consent(const ClientIdentity&) override {}
    void user_step_needed(Window&, const SemanticNode&, std::string_view) override {}
    void disconnected() noexcept override {}
    [[nodiscard]] bool presenter_window(const SurfaceRoot&) const noexcept override { return false; }
};

void turn(Window& window, FrameTime now) {
    static_cast<void>(window.poll_frame_schedule(now));
    static_cast<void>(window.drain_posted_work());
    window.perform_layout();
    static_cast<void>(window.take_damage());
}

// The owner's clock and that of every Popup window it shows.
class DeskPump final : public AutomationPump {
public:
    DeskPump(Window& window, AutomationControl& control, TakingPresenter& presenter)
        : window_(window), control_(control), presenter_(presenter) {}

    [[nodiscard]] FrameTime now() const noexcept override { return now_; }

    void advance(FrameTime until) override {
        if (until > now_) now_ = until;
        turn(window_, now_);
        for (std::size_t slot = 0U; slot < Window::maximum_popup_windows; ++slot) {
            Window* const popup = window_.popup_window_model(slot);
            if (popup != nullptr) turn(*popup, now_);
        }
        if (presenter_.takes > answered_) {
            answered_ = presenter_.takes;
            control_.answer_take(true);
        }
    }

private:
    Window& window_;
    AutomationControl& control_;
    TakingPresenter& presenter_;
    FrameTime now_{FrameClock::now()};
    std::size_t answered_{};
};

// The window "main": a menu strip (Room: Open, and More with Tile), a combo
// box and a button behind them, joined to a core.
struct Desk final {
    ApplicationWindowHandle main{};
    Window* model{};
    std::shared_ptr<Panel> root{make_control<Panel>(StableId("root"))};
    std::shared_ptr<MenuStrip> strip{make_control<MenuStrip>(StableId("strip"))};
    std::shared_ptr<ComboBox> combo{make_control<ComboBox>(StableId("combo"))};
    std::shared_ptr<Button> behind{make_control<Button>(StableId("behind"), "Behind")};
    std::shared_ptr<Command> open{std::make_shared<Command>("room.open", "Open")};
    std::shared_ptr<Command> tile{std::make_shared<Command>("room.tile", "Tile")};
    std::uint64_t opens{};
    std::uint64_t tiles{};
    SubscriptionToken opened{};
    SubscriptionToken tiled{};
    std::unique_ptr<host::HeadlessApplication> application{};
    TakingPresenter presenter{};
    AutomationControl control{ControlSettings{}, &presenter};
    AutomationCore core{control};
    std::unique_ptr<DeskPump> pump{};

    explicit Desk(const bool popup_windows) {
        std::vector<MenuItemSpec> more;
        more.emplace_back("room.more.tile", MenuItemKind::command, tile);
        std::vector<MenuItemSpec> room;
        room.emplace_back("room.open", MenuItemKind::command, open);
        room.emplace_back("room.more", MenuItemKind::submenu, std::shared_ptr<Command>{}, "More", std::move(more));
        MenuStripItemSpec entry{};
        entry.stable_id = "room";
        entry.text = "&Room";
        entry.items = std::move(room);
        std::vector<MenuStripItemSpec> items;
        items.push_back(std::move(entry));
        (*strip).set_items(std::move(items));
        (*strip).set_requested_bounds(Rect{0.0, 0.0, 800.0, 26.0});
        (*combo).items = std::vector<std::string>{"All", "Named versions", "This morning"};
        (*combo).set_requested_bounds(Rect{230.0, 60.0, 240.0, 30.0});
        (*behind).set_requested_bounds(Rect{20.0, 300.0, 100.0, 28.0});
        (*behind).tool_tip_text = "Sits behind";
        (*root).add_child(strip);
        (*root).add_child(combo);
        (*root).add_child(behind);
        opened = (*open).invoked().subscribe(
            callbacks::IncrementCounter<std::uint64_t, const CommandInvocation&>(opens));
        tiled = (*tile).invoked().subscribe(
            callbacks::IncrementCounter<std::uint64_t, const CommandInvocation&>(tiles));

        ApplicationWindow primary{};
        primary.stable_id = "main";
        primary.model = std::make_unique<Window>(root, Size{800.0, 600.0});
        primary.options.title = "main";
        primary.options.initial_size = {800.0, 600.0};
        primary.options.ready = KeepReady{&main, &model};
        std::vector<ApplicationWindow> windows;
        windows.push_back(std::move(primary));
        application = std::make_unique<host::HeadlessApplication>(std::move(windows));
        require(model != nullptr && main.active(), "the main window is ready");
        (*application).windowing().set_popup_windows(popup_windows);
        (*model).perform_layout();
        require(core.attach_window(*model, "main"), "the window joins the automation");
        pump = std::make_unique<DeskPump>(*model, control, presenter);
    }

    // The reply's text; throws with the failure's own text otherwise.
    std::string succeed(std::string_view tool, std::string arguments) {
        const ToolReply reply = core.run(tool, std::move(arguments), *pump);
        const ToolSuccess* const success = reply.success_value();
        const ToolFailure* const failure = reply.failure_value();
        require(success != nullptr,
                std::string(tool) + " succeeds: " + (failure == nullptr ? std::string{} : (*failure).message));
        return (*success).text;
    }

    std::vector<FlatNode> tree() {
        std::vector<FlatNode> nodes{};
        core.flatten_window(*model, nodes);
        return nodes;
    }
};

const FlatNode* named(const std::vector<FlatNode>& nodes, std::string_view stable_id) {
    for (const FlatNode& node : nodes) {
        if (node.stable_id == stable_id) return &node;
    }
    return nullptr;
}
const FlatNode* named(std::vector<FlatNode>&&, std::string_view) = delete;

// The first node of `role` in a Popup slot whose name is `name`.
std::string popup_node_id(const std::vector<FlatNode>& nodes, SemanticRole role, std::string_view name) {
    for (const FlatNode& node : nodes) {
        if (node.popup_slot != no_popup_slot && node.role == role && node.name == name) return node.stable_id;
    }
    throw std::runtime_error("no such node in a Popup slot: " + std::string(name));
}

// The nodes a Popup's own window publishes, in no particular order.
std::vector<SemanticNode> published(Window& popup) {
    const SemanticSnapshot snapshot = popup.semantic_snapshot();
    std::vector<SemanticNode> nodes(snapshot.roots.begin(), snapshot.roots.end());
    for (std::size_t next = 0U; next < nodes.size(); ++next) {
        const std::vector<SemanticNode> children(nodes[next].children.begin(), nodes[next].children.end());
        nodes.insert(nodes.end(), children.begin(), children.end());
    }
    return nodes;
}

// The nodes that read as focused, in document order: an ancestor first.
std::vector<std::size_t> focused_nodes(const std::vector<FlatNode>& tree) {
    std::vector<std::size_t> focused{};
    for (std::size_t index = 0U; index < tree.size(); ++index) {
        if (has_semantic_state(tree[index].states, SemanticState::focused)) focused.push_back(index);
    }
    return focused;
}

bool lies_under(const std::vector<FlatNode>& tree, std::size_t node, std::size_t ancestor) {
    for (std::size_t up = tree[node].parent; up != no_parent; up = tree[up].parent) {
        if (up == ancestor) return true;
    }
    return false;
}

// The class: whatever the Popup slots show is in the window's tree and
// outline, where it is on the window. Returns how many slots show.
std::size_t popups_are_in_the_tree(Desk& desk, const std::string& label) {
    const std::vector<FlatNode> tree = desk.tree();
    const std::string outline = desk.succeed("snapshot", "{}");
    std::size_t slots = 0U;
    for (std::size_t slot = 0U; slot < Window::maximum_popup_windows; ++slot) {
        const ShownPopupWindow shown = (*desk.model).shown_popup_window(slot);
        if (shown.model == nullptr) continue;
        ++slots;
        const std::vector<SemanticNode> nodes = published(*shown.model);
        require(!nodes.empty(), label + ": the Popup publishes nodes");
        for (const SemanticNode& node : nodes) {
            const FlatNode* found = nullptr;
            for (const FlatNode& candidate : tree) {
                if (candidate.popup_slot == slot && candidate.runtime_id == node.runtime_id) {
                    found = &candidate;
                }
            }
            require(found != nullptr, label + ": the window's tree holds the Popup's " + node.stable_id);
            require(near((*found).bounds.x, node.bounds.x + shown.bounds.x) &&
                        near((*found).bounds.y, node.bounds.y + shown.bounds.y) &&
                        near((*found).bounds.width, node.bounds.width) &&
                        near((*found).bounds.height, node.bounds.height),
                    label + ": bounds are the window's for " + node.stable_id);
            require(node.stable_id.empty() || contains(outline, "[" + node.stable_id + "]"),
                    label + ": snapshot shows " + node.stable_id);
        }
    }
    const std::vector<std::size_t> focused = focused_nodes(tree);
    for (std::size_t next = 1U; next < focused.size(); ++next) {
        require(lies_under(tree, focused[next], focused[next - 1U]),
                label + ": the focused nodes are one chain, not " + tree[focused[next - 1U]].stable_id + " beside " +
                    tree[focused[next]].stable_id);
    }
    require(named(tree, "behind") != nullptr, label + ": the window behind stays in the tree");
    return slots;
}

void menus_and_submenus_are_read_and_acted_on() {
    Desk desk(true);
    const std::string opened = desk.succeed("act", "{\"action\":\"press\",\"target\":\"room\"}");
    require(contains(opened, "added"), "the act's reply shows the menu it opened");
    require(popups_are_in_the_tree(desk, "menu") == 1U, "the menu shows in one Popup");
    require(contains(desk.succeed("find", "{\"role\":\"menu_item\"}"), "More"), "find names the menu's rows");

    const std::string more = popup_node_id(desk.tree(), SemanticRole::menu_item, "More");
    static_cast<void>(desk.succeed("act", "{\"action\":\"expand\",\"target\":\"" + more + "\"}"));
    require(popups_are_in_the_tree(desk, "submenu") == 2U, "the submenu shows in a Popup of its own");
    const std::string tile = popup_node_id(desk.tree(), SemanticRole::menu_item, "Tile");
    static_cast<void>(desk.succeed("act", "{\"action\":\"press\",\"target\":\"" + tile + "\"}"));
    require(desk.tiles == 1U && desk.opens == 0U, "a submenu's row runs its own command");
    require(!(*desk.strip).is_open() && popups_are_in_the_tree(desk, "closed") == 0U, "the menus close with it");

    // The pointer aims in the window's coordinates and reaches the Popup.
    static_cast<void>(desk.succeed("act", "{\"action\":\"press\",\"target\":\"room\"}"));
    const std::string open = popup_node_id(desk.tree(), SemanticRole::menu_item, "Open");
    static_cast<void>(desk.succeed("pointer", "{\"action\":\"click\",\"target\":\"" + open + "\"}"));
    require(desk.opens == 1U, "a click on a menu's row chooses it");
}

void drop_downs_are_read_and_acted_on() {
    Desk desk(true);
    static_cast<void>(desk.succeed("act", "{\"action\":\"expand\",\"target\":\"combo\"}"));
    require(popups_are_in_the_tree(desk, "drop-down") == 1U, "the list shows in one Popup");
    const std::string item = popup_node_id(desk.tree(), SemanticRole::list_item, "This morning");
    static_cast<void>(desk.succeed("act", "{\"action\":\"press\",\"target\":\"" + item + "\"}"));
    require((*desk.combo).selected_index.read().value_or(0U) == 2U, "a row pressed by its ID is chosen");
}

void a_menu_on_the_overlay_layer_leaves_the_window() {
    Desk desk(false);
    static_cast<void>(desk.succeed("act", "{\"action\":\"press\",\"target\":\"room\"}"));
    require((*desk.strip).is_open() && popups_are_in_the_tree(desk, "overlay menu") == 0U,
            "without Popup windows the menu is on the window's own layer");
    require(contains(desk.succeed("find", "{\"role\":\"menu_item\"}"), "More"), "find names its rows");
    static_cast<void>(desk.succeed("act", "{\"action\":\"collapse\",\"target\":\"room\"}"));
    require(!(*desk.strip).is_open(), "the item that opened the menu closes it");
}

void a_modal_layer_still_hides_the_window() {
    for (const bool popup_windows : {true, false}) {
        Desk desk(popup_windows);
        const std::shared_ptr<ModalLayer> layer = make_control<ModalLayer>(StableId("layer"));
        const std::shared_ptr<Panel> content = make_control<Panel>(StableId("layer.content"));
        (*content).set_requested_bounds(Rect{0.0, 0.0, 300.0, 200.0});
        const std::shared_ptr<ComboBox> inside = make_control<ComboBox>(StableId("layer.combo"));
        (*inside).items = std::vector<std::string>{"One", "Two"};
        (*inside).set_requested_bounds(Rect{20.0, 20.0, 200.0, 30.0});
        (*content).add_child(inside);
        require((*layer).show(desk.behind, content), "the modal layer shows");
        (*desk.model).perform_layout();
        const std::vector<FlatNode> under_layer = desk.tree();
        require(named(under_layer, "layer.combo") != nullptr && named(under_layer, "behind") == nullptr,
                "a modal layer hides the window behind it");
        (*inside).dropped_down = true;
        (*desk.model).perform_layout();
        const std::vector<FlatNode> dropped = desk.tree();
        bool listed = false;
        for (const FlatNode& node : dropped) {
            listed = listed || (node.role == SemanticRole::list_item && node.name == "Two");
        }
        require(listed && named(dropped, "layer.combo") != nullptr, "the layer's drop-down shows with the layer");
        require(named(dropped, "behind") == nullptr, "a drop-down in the layer does not give the window back");
        (*inside).dropped_down = false;
        require((*layer).close(DialogResult::cancel), "the layer closes");
    }
}

void a_tooltip_is_never_in_the_tree() {
    Desk desk(true);
    (*desk.model).show_tool_tip(desk.behind,
                                stxlib::Optional<std::chrono::milliseconds>::of(std::chrono::milliseconds(0)));
    const ShownPopupWindow tip = (*desk.model).shown_popup_window(Window::maximum_popup_windows);
    require(tip.model != nullptr, "the tooltip shows in a window of its own");
    const std::vector<FlatNode> tree = desk.tree();
    for (const SemanticNode& node : published(*tip.model)) {
        for (const FlatNode& candidate : tree) {
            require(candidate.runtime_id != node.runtime_id, "no node of the tooltip is in the tree");
        }
    }
    require(popups_are_in_the_tree(desk, "tooltip") == 0U, "no Popup slot shows");
    (*desk.model).hide_tool_tip();
}

} // namespace

int main() {
    try {
        menus_and_submenus_are_read_and_acted_on();
        drop_downs_are_read_and_acted_on();
        a_menu_on_the_overlay_layer_leaves_the_window();
        a_modal_layer_still_hides_the_window();
        a_tooltip_is_never_in_the_tree();
    } catch (const std::exception& error) {
        std::cerr << "automation popup tests failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "automation popup tests passed\n";
    return 0;
}
