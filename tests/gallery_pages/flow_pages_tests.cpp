// The Gallery's flow pages (layout study, stage D): every page whose form
// holds one CSS layout panel, which the shell puts in the page body's place.
// The test hunts the class of defect a flow page has and a design surface
// hid: a control given a fixed size, or left without a natural size, that
// no longer fits once its text grows or its direction mirrors.
//   - At 100 %, 150 % and 200 % text scale, left to right and right to
//     left, nothing inside the flow records an unanswered overflow: the
//     page reflows and grows, and only scrolling views overflow, answered.
//   - Every shown direct child of the flow, and of each group box's content
//     panel, lies inside its container horizontally: a fixed width wider
//     than the page's 1000 px column is found here, not by eye.
// Pages that keep a design surface (dock, anchor, absolute placement and
// the scaled compositions) are skipped: their subject is the coordinates.

#include "page_tests.hpp"
#include "support.hpp"

#include "gui_forms/controls/flex_panel.hpp"
#include "gui_forms/controls/group_box.hpp"
#include "gui_forms/layout/viewport_fit/viewport_fit.hpp"

#include <array>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace gallery_pages_tests {

namespace {

constexpr std::array<double, 3> flow_text_scales{1.0, 1.5, 2.0};
constexpr std::array<LayoutDirection, 2> flow_directions{LayoutDirection::left_to_right,
                                                         LayoutDirection::right_to_left};

// Whether `control` is `ancestor` or lies below it.
bool inside(const Control::Ptr& control, const Control& ancestor) {
    Control::Ptr walk = control;
    while (walk != nullptr) {
        if (walk.get() == &ancestor) return true;
        walk = (*walk).parent();
    }
    return false;
}

// The page's flow content: the last child of the page column when it is a
// FlexPanel whose stable ID ends in ".flow", or nothing for a design page.
std::shared_ptr<FlexPanel> flow_content(Window& window, const std::string& id) {
    const Control::Ptr column = window.find(std::string(gallery::surface_id_prefix) + id);
    if (column == nullptr || (*column).child_count() == 0U) return std::shared_ptr<FlexPanel>{};
    const std::shared_ptr<FlexPanel> last =
        std::dynamic_pointer_cast<FlexPanel>((*column).child_at((*column).child_count() - 1U));
    if (last == nullptr) return last;
    const std::string_view stable = (*last).stable_id().value();
    const std::string_view suffix = ".flow";
    const bool named = stable.size() > suffix.size() && stable.substr(stable.size() - suffix.size()) == suffix;
    return named ? last : std::shared_ptr<FlexPanel>{};
}

std::string case_text(const std::string& id, const double scale, const LayoutDirection direction) {
    return id + " at " + std::to_string(static_cast<int>(scale * 100.0 + 0.5)) + " %, " +
           (direction == LayoutDirection::right_to_left ? "right to left" : "left to right");
}

// The shown direct children of `container` that overhang it horizontally.
void find_overhangs(const Control& container, const std::string& name, std::vector<std::string>& failures) {
    const Rect outer = container.absolute_bounds();
    for (const Control::Ptr& child : container.children()) {
        if (!(*child).effectively_visible()) continue;
        const Rect placed = (*child).absolute_bounds();
        if (placed.x + 0.5 < outer.x || placed.x + placed.width > outer.x + outer.width + 0.5) {
            failures.push_back(name + ": " + std::string((*child).stable_id().value()) + " overhangs " +
                               std::string(container.stable_id().value()) + " (" + std::to_string(placed.x) +
                               " + " + std::to_string(placed.width) + " against " + std::to_string(outer.x) +
                               " + " + std::to_string(outer.width) + ")");
        }
    }
}

// Every group box below `control`: its content panel's children.
void find_group_overhangs(const Control& control, const std::string& name, std::vector<std::string>& failures) {
    for (const Control::Ptr& child : control.children()) {
        if (!(*child).effectively_visible()) continue;
        if (std::dynamic_pointer_cast<GroupBox>(child) != nullptr && (*child).child_count() == 1U) {
            find_overhangs(*(*child).child_at(0U), name, failures);
        }
        find_group_overhangs(*child, name, failures);
    }
}

// The flow pages of `shown`; what fails is appended to `failures`.
std::size_t check_flow_pages(const test_support::GalleryProgramTable& shown, std::vector<std::string>& failures) {
    std::unique_ptr<Window> owned = gallery::make_gallery(shown.program);
    Window& window = *owned;
    window.resize({1280.0, 800.0});
    window.perform_layout();
    std::size_t flow_pages = 0U;
    for (const gallery::GalleryPageSpec& page : shown.pages) {
        const std::string id(page.id);
        select_page(window, page.id);
        window.perform_layout();
        const std::shared_ptr<FlexPanel> flow = flow_content(window, id);
        if (flow == nullptr) continue;
        ++flow_pages;
        for (const LayoutDirection direction : flow_directions) {
            (*flow).layout_direction = direction;
            for (const double scale : flow_text_scales) {
                window.set_text_scale(scale);
                window.perform_layout();
                const std::string name = case_text(id, scale, direction);
                const stxlib::View<OverflowRecord> records = window.overflow_records();
                for (std::size_t index = 0; index < records.count(); ++index) {
                    const OverflowRecord& record = records[index];
                    const Control::Ptr owner = window.overflow_owner(record);
                    if (owner == nullptr || !inside(owner, *flow) || record.answered) continue;
                    failures.push_back(name + ": " + std::string((*owner).stable_id().value()) +
                                       " overflows unanswered (content " +
                                       std::to_string(record.content_extent.width) + " x " +
                                       std::to_string(record.content_extent.height) + ", viewport " +
                                       std::to_string(record.viewport_extent.width) + " x " +
                                       std::to_string(record.viewport_extent.height) + ")");
                }
                find_overhangs(*flow, name, failures);
                find_group_overhangs(*flow, name, failures);
            }
        }
        (*flow).layout_direction = LayoutDirection::inherit;
        window.set_text_scale(1.0);
        window.perform_layout();
    }
    return flow_pages;
}

} // namespace

void test_flow_pages_reflow() {
    std::size_t flow_pages = 0U;
    std::vector<std::string> failures{};
    for (const test_support::GalleryProgramTable& shown : test_support::gallery_programs()) {
        flow_pages += check_flow_pages(shown, failures);
    }
    // Most of the two programs' form pages flow; a count this low means the
    // shell stopped finding them.
    require(flow_pages >= 25U, "the Gallery programs have their flow pages");
    if (!failures.empty()) {
        std::string report = "every flow page reflows at every text scale and direction:";
        for (const std::string& failure : failures) {
            report += "\n  " + failure;
        }
        require(false, report.c_str());
    }
}

} // namespace gallery_pages_tests
