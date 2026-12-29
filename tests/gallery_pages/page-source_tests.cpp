#include "support.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/choice_group.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/text_box.hpp"

#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

// The page header's Source button: it shows a page's embedded sources in
// place of the page body, builder first, and puts the body back.
namespace gallery_pages_tests {
namespace {

template <typename Kind>
std::shared_ptr<Kind> find_as(Window& window, std::string_view id) {
    const std::shared_ptr<Kind> found = std::dynamic_pointer_cast<Kind>(window.find(id));
    if (!found) throw std::runtime_error("missing control " + std::string(id));
    return found;
}

} // namespace

void test_page_source_button(Window& window) {
    select_page(window, "hit-areas");
    const std::shared_ptr<Button> source = find_as<Button>(window, "gallery.surface.hit-areas.source");
    const std::string action((*source).accessible_name.read());
    click(window, source);
    window.perform_layout();
    require((*source).text.read() == "Back to page" && (*source).accessible_name.read() == "Back to page",
            "the visible and spoken actions both return to the page");
    const Control::Ptr column = window.find("gallery.surface.hit-areas");
    const Control::Ptr viewer = window.find("gallery.surface.hit-areas.source-view");
    require(column && viewer && (*viewer).absolute_bounds().right() <= (*column).absolute_bounds().right() + 0.5,
            "the source viewer stays within the page column");
    require(!(*window.find("gallery.body.hit-areas")).visible.read(), "the page body hides");
    const std::shared_ptr<TextBox> text = find_as<TextBox>(window, "gallery.surface.hit-areas.source-view.text");
    require((*text).text.read().find("class HitAreasPage") != std::string::npos,
            "the viewer shows the page's builder first");
    require((*text).selection() == TextSelection{}, "the builder opens at the first line");
    const std::shared_ptr<ChoiceGroup> files =
        find_as<ChoiceGroup>(window, "gallery.surface.hit-areas.source-view.files");
    (*files).selected_index = 1;
    require((*text).text.read().find("inline void add_page_heading") != std::string::npos,
            "the shared page part is the page's second file");
    require((*text).selection() == TextSelection{}, "switching files starts at the beginning");
    click(window, source);
    window.perform_layout();
    require((*window.find("gallery.body.hit-areas")).visible.read() &&
                (*source).accessible_name.read() == action, "Back to page restores the body and the source action");

    select_page(window, "basics");
    click(window, window.find("gallery.surface.basics.source"));
    window.perform_layout();
    require((*find_as<Label>(window, "gallery.surface.basics.source-view.path")).text.read().starts_with(
                "demo/gallery_form_pages.form"),
            "a window form page shows the window's form pages document");
    click(window, window.find("gallery.surface.basics.source"));
}

} // namespace gallery_pages_tests
