// Layout study, stage B: the font-relative units, the bounded lengths,
// display: contents and the rule that a theme sets no lengths. Each test
// hunts a class: every unit against the font and the ancestor it names,
// in every container; clamp() and its siblings over orderings of their
// bounds; contents children as items of every container that admits
// them; the rem users as exactly the panels whose records use rem; and
// every theme package and stock anatomy free of layout lengths.

#include "gui_forms/basic_controls.hpp"
#include "gui_forms/container_controls.hpp"
#include "gui_forms/window.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

bool near(double left, double right) {
    return std::abs(left - right) <= 1.0e-6;
}

std::string number(double value) {
    return std::to_string(value);
}

std::shared_ptr<Panel> box(const std::string& id, double width, double height) {
    std::shared_ptr<Panel> made = make_control<Panel>(StableId(id));
    (*made).set_bounds({0.0, 0.0, width, height});
    (*made).margin = {0.0, 0.0, 0.0, 0.0};
    return made;
}

std::shared_ptr<Label> sized_label(const std::string& id, double size) {
    std::shared_ptr<Label> made = make_control<Label>(StableId(id));
    (*made).font = stxlib::Optional<FontSpec>::of(FontSpec{FontRole::content, size, 400, false});
    (*made).margin = {0.0, 0.0, 0.0, 0.0};
    return made;
}

void set_style(Control& panel, const std::string& style) {
    panel.set_property_value("style", BindingValue{style});
}

void set_item_style(Control& panel, const Control& child, const std::string& style) {
    panel.set_child_property_value(child, "item_style", BindingValue{style});
}

// The three containers, each laid out with its children by item style.
enum class Container { flex, grid, block };

constexpr Container containers[] = {Container::flex, Container::grid, Container::block};

std::string container_name(Container container) {
    switch (container) {
    case Container::flex: return "FlexPanel";
    case Container::grid: return "GridPanel";
    case Container::block: return "BlockPanel";
    }
    return "?";
}

// A container as CSS's overflow: visible: auto_scroll is on by default, and
// a scroll container is its own formatting context with no automatic
// minimum.
Control::Ptr make_container(Container container, const std::string& id) {
    switch (container) {
    case Container::flex: {
        std::shared_ptr<FlexPanel> made = make_control<FlexPanel>(StableId(id));
        set_style(*made, "flex-direction: column; align-items: start");
        (*made).auto_scroll = false;
        return made;
    }
    case Container::grid: {
        std::shared_ptr<GridPanel> made = make_control<GridPanel>(StableId(id));
        set_style(*made, "grid-template-columns: 1fr; justify-items: start; align-items: start");
        (*made).auto_scroll = false;
        return made;
    }
    case Container::block:
        break;
    }
    std::shared_ptr<BlockPanel> made = make_control<BlockPanel>(StableId(id));
    (*made).auto_scroll = false;
    return made;
}

// em is the item's own font, rem the window root's, ch the advance of
// "0" in the item's font; a container's gaps take the container's em.
// Each unit in each container, beside a font that differs from the root's.
void test_units_resolve_against_their_font_and_ancestor() {
    for (const Container kind : containers) {
        const std::string name = container_name(kind);
        const Control::Ptr root = make_container(kind, "units.root");
        (*root).padding = {0.0, 0.0, 0.0, 0.0};
        const std::shared_ptr<Label> large = sized_label("units.large", 31.0);
        const std::shared_ptr<Label> rem_user = sized_label("units.rem", 31.0);
        const std::shared_ptr<Label> one_ch = sized_label("units.ch1", 31.0);
        const std::shared_ptr<Label> three_ch = sized_label("units.ch3", 31.0);
        (*root).add_child(large);
        (*root).add_child(rem_user);
        (*root).add_child(one_ch);
        (*root).add_child(three_ch);
        set_item_style(*root, *large, "width: 2em; height: 0.5em");
        set_item_style(*root, *rem_user, "width: 2rem; height: calc(1rem + 1em)");
        set_item_style(*root, *one_ch, "width: 1ch; height: 1px");
        set_item_style(*root, *three_ch, "width: 3ch; height: 1px");
        const std::unique_ptr<Window> held = std::make_unique<Window>(root, Size{900.0, 900.0});
        (*held).perform_layout();
        const double own = (*large).layout_font().size;
        const double root_size = (*root).layout_font().size;
        require(!near(own, root_size), name + ": the item's font must differ from the root's");
        require(near((*large).arranged_bounds().width, 2.0 * own), name + ": em is the item's font size");
        require(near((*large).arranged_bounds().height, 0.5 * own), name + ": em on the block axis");
        require(near((*rem_user).arranged_bounds().width, 2.0 * root_size), name + ": rem is the root's font size");
        require(near((*rem_user).arranged_bounds().height, root_size + own), name + ": rem and em in one calc()");
        const double ch = (*one_ch).arranged_bounds().width;
        require(ch > 0.0 && ch < own, name + ": ch is the advance of 0, got " + number(ch));
        require(near((*three_ch).arranged_bounds().width, 3.0 * ch), name + ": ch scales");
        require((*root).uses_root_font_units(), name + ": a panel whose records use rem reads the root font");
    }

    // rem names the window's root, not the nearest container: a nested
    // panel whose own em differs resolves rem against the root.
    const std::shared_ptr<FlexPanel> outer = make_control<FlexPanel>(StableId("units.outer"));
    set_style(*outer, "align-items: start");
    const std::shared_ptr<FlexPanel> inner = make_control<FlexPanel>(StableId("units.inner"));
    set_style(*inner, "align-items: start; column-gap: 1em");
    (*outer).add_child(inner);
    const std::shared_ptr<Panel> first = box("units.inner.first", 10.0, 10.0);
    const std::shared_ptr<Label> second = sized_label("units.inner.second", 27.0);
    (*inner).add_child(first);
    (*inner).add_child(second);
    set_item_style(*inner, *second, "width: 1rem; height: 1px");
    const std::unique_ptr<Window> held = std::make_unique<Window>(outer, Size{400.0, 200.0});
    (*held).perform_layout();
    const double root_size = (*outer).layout_font().size;
    require(near((*second).arranged_bounds().width, root_size), "a nested item's rem is the root's font size");
    require(near((*second).arranged_bounds().x, 10.0 + (*inner).layout_font().size),
            "a container's gap em is the container's font size");
    require((*inner).uses_root_font_units() && !(*outer).uses_root_font_units(),
            "the rem users are exactly the panels whose records use rem");
}

// clamp(lo, value, hi) is max(lo, min(value, hi)): lo wins over hi. Every
// ordering of the three, with a percentage among them, against min() and
// max() written out.
void test_bounded_lengths_order_their_bounds() {
    struct Case final {
        std::string_view style;
        double width;
    };
    // The item's percentage basis is the 200 px content box.
    const Case cases[] = {
        {"width: clamp(10px, 50%, 300px)", 100.0},  // lo < value < hi
        {"width: clamp(10px, 50%, 30px)", 30.0},    // lo < hi < value
        {"width: clamp(150px, 50%, 300px)", 150.0}, // value < lo < hi
        {"width: clamp(40px, 10px, 20px)", 40.0},   // hi < lo: lo wins
        {"width: clamp(40px, 50%, 20px)", 40.0},    // hi < lo < value: lo wins
        {"width: min(10px, 5%)", 10.0},
        {"width: min(30px, 5%)", 10.0},
        {"width: max(10px, 5%)", 10.0},
        {"width: max(30px, 5%)", 30.0},
        {"width: max(10px, 20px, 5px)", 20.0},
        {"width: calc(100% - min(10px, 30%))", 190.0},
        {"width: calc(10px + max(5%, 20px) * 2)", 50.0},
        {"width: clamp(0px, calc(100% - 250px), 60px)", 0.0},
    };
    for (const Container kind : containers) {
        for (const Case& entry : cases) {
            const std::string where = container_name(kind) + " \"" + std::string(entry.style) + "\"";
            const Control::Ptr root = make_container(kind, "bounded.root");
            (*root).padding = {0.0, 0.0, 0.0, 0.0};
            const std::shared_ptr<Panel> item = box("bounded.item", 7.0, 7.0);
            (*root).add_child(item);
            set_item_style(*root, *item, std::string(entry.style) + "; height: 5px");
            const std::unique_ptr<Window> held = std::make_unique<Window>(root, Size{200.0, 100.0});
            (*held).perform_layout();
            require(near((*item).arranged_bounds().width, entry.width),
                    where + ": width " + number((*item).arranged_bounds().width));
        }
    }
}

// A child laid out as contents gives its parent no box: its children are
// the grandparent's items in its place, in order, with their own records,
// in both containers that admit contents and for each contents-capable
// child type.
void test_contents_children_are_grandparent_items() {
    const Container outers[] = {Container::flex, Container::grid};
    for (const Container outer_kind : outers) {
        for (const Container inner_kind : containers) {
            const std::string where = container_name(outer_kind) + " over " + container_name(inner_kind);
            const Control::Ptr outer = make_container(outer_kind, "contents.outer");
            (*outer).padding = {0.0, 0.0, 0.0, 0.0};
            if (outer_kind == Container::flex) {
                set_style(*outer, "align-items: start");
            } else {
                set_style(*outer, "grid-template-columns: 10px 20px 30px 40px; justify-items: start; "
                                  "align-items: start");
            }
            const Control::Ptr inner = make_container(inner_kind, "contents.inner");
            (*inner).padding = {7.0, 7.0, 7.0, 7.0};
            // No margin, so the item after the boxed panel starts at its
            // right edge.
            (*inner).margin = {0.0, 0.0, 0.0, 0.0};
            const std::shared_ptr<Panel> a = box("contents.a", 10.0, 5.0);
            const std::shared_ptr<Panel> b = box("contents.b", 20.0, 5.0);
            const std::shared_ptr<Panel> c = box("contents.c", 30.0, 5.0);
            const std::shared_ptr<Panel> d = box("contents.d", 40.0, 5.0);
            (*outer).add_child(a);
            (*outer).add_child(inner);
            (*inner).add_child(b);
            (*inner).add_child(c);
            (*outer).add_child(d);
            set_item_style(*outer, *inner, "display: contents");
            const std::unique_ptr<Window> held = std::make_unique<Window>(outer, Size{400.0, 100.0});
            (*held).perform_layout();
            require((*inner).laid_out_as_contents(), where + ": the child is laid out as contents");
            const Rect inner_bounds = (*inner).arranged_bounds();
            const double b_x = inner_bounds.x + (*b).arranged_bounds().x;
            const double c_x = inner_bounds.x + (*c).arranged_bounds().x;
            require(near((*a).arranged_bounds().x, 0.0), where + ": the first item");
            require(near(b_x, 10.0), where + ": the first contents child follows it, got " + number(b_x));
            require(near(c_x, 30.0), where + ": the second, got " + number(c_x));
            require(near((*d).arranged_bounds().x, 60.0), where + ": the next item follows the contents children");
            require((*b).parent().get() == inner.get(), where + ": the tree keeps the contents child as parent");

            // Back to a box: the panel is one item again.
            set_item_style(*outer, *inner, "");
            (*held).perform_layout();
            require(!(*inner).laid_out_as_contents(), where + ": the child has its box again");
            const double next = outer_kind == Container::flex
                                    ? (*inner).arranged_bounds().x + (*inner).arranged_bounds().width
                                    : 30.0;
            require(near((*d).arranged_bounds().x, next), where + ": the panel is one item again: the next item at " +
                                                              number((*d).arranged_bounds().x) + ", expected " +
                                                              number(next));
        }
    }

    // Contents is for a container child: a control without children of
    // its own to lift is refused.
    const std::shared_ptr<FlexPanel> panel = make_control<FlexPanel>(StableId("contents.refused"));
    const std::shared_ptr<Panel> leaf = box("contents.leaf", 5.0, 5.0);
    (*panel).add_child(leaf);
    bool refused = false;
    try {
        FlexItemLayout layout{};
        layout.contents = true;
        (*panel).set_item_layout(*leaf, layout);
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "display: contents on a leaf child is refused");
}

// A theme sets no lengths: no stock anatomy registers an arrangement
// property a sheet could set, and no theme package defines a layout
// custom property.
void test_no_theme_sets_a_length(const std::filesystem::path& sources) {
    for (const ControlAnatomy& anatomy : stock_control_anatomies()) {
        for (const StylePropertyDeclaration& property : anatomy.style_properties) {
            require(property.use != StylePropertyUse::arrangement,
                    std::string(anatomy.control_id) + " registers the arrangement property " +
                        std::string(property.name));
        }
    }
    const std::string_view retired[] = {"--row-gap", "--column-gap", "--gap"};
    std::size_t packages = 0U;
    for (const std::string_view root : {"assets/themes", "demo/themes", "examples"}) {
        const std::filesystem::path directory = sources / std::string(root);
        if (!std::filesystem::exists(directory)) {
            continue;
        }
        for (const std::filesystem::directory_entry& entry :
             std::filesystem::recursive_directory_iterator(directory)) {
            if (!entry.is_regular_file() || entry.path().extension() != ".css") {
                continue;
            }
            if (!std::filesystem::exists(entry.path().parent_path() / "theme.json")) {
                continue;
            }
            ++packages;
            std::ifstream file(entry.path(), std::ios::binary);
            const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
            for (const std::string_view name : retired) {
                std::size_t at = text.find(name);
                while (at != std::string::npos) {
                    std::size_t after = at + name.size();
                    while (after < text.size() && text[after] == ' ') ++after;
                    require(after >= text.size() || text[after] != ':',
                            entry.path().string() + " defines " + std::string(name));
                    at = text.find(name, at + 1U);
                }
            }
        }
    }
    require(packages > 0U, "no theme package was found under " + sources.string());
}

} // namespace

int main(int argument_count, char** arguments) {
    try {
        require(argument_count == 2, "usage: gui_forms_layout_units_tests <gui_forms source directory>");
        test_units_resolve_against_their_font_and_ancestor();
        test_bounded_lengths_order_their_bounds();
        test_contents_children_are_grandparent_items();
        test_no_theme_sets_a_length(std::filesystem::path(arguments[1]));
        std::cout << "layout-units-tests: pass\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "layout-units-tests: fail: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
