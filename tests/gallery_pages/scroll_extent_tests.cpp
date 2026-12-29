#include "page_tests.hpp"

#include <algorithm>
#include <memory>
#include <string>

namespace gallery_pages_tests {

namespace {

// The lowest bottom edge, in window coordinates, of the shown direct
// children of a page body: the page's last control.
double lowest_child_bottom(const Control& body) {
    double lowest = 0.0;
    for (const Control::Ptr& child : body.children()) {
        if (!(*child).effectively_visible()) continue;
        const Rect bounds = (*child).absolute_bounds();
        lowest = std::max(lowest, bounds.y + bounds.height);
    }
    return lowest;
}

// Every page of `shown`, first shown in a window shorter than the Gallery's
// design (as on a laptop screen), keeps its viewport inside the page area
// and scrolls its last control into view, and its flow (the page the
// viewport scrolls) is laid out as tall as its body reaches, so nothing on
// it is cut off by the flow's own bounds. A page's viewport, hidden at the
// first layout, took its anchor distances when first shown, against the
// shorter page area, and overhung it by the difference: the last controls
// of the live-surfaces and timing pages could not be reached. A page flow
// measured against the viewport's height came out no taller than it, and a
// page twice that tall showed only its top half.
void check_scroll_ends(const test_support::GalleryProgramTable& shown) {
    std::unique_ptr<Window> owned = gallery::make_gallery(shown.program);
    Window& window = *owned;
    window.resize({1280.0, 640.0});
    window.perform_layout();
    for (const gallery::GalleryPageSpec& page : shown.pages) {
        const std::string id(page.id);
        select_page(window, page.id);
        window.perform_layout();
        const std::shared_ptr<ScrollableControl> viewport = std::dynamic_pointer_cast<ScrollableControl>(
            window.find(std::string(gallery::surface_id_prefix) + id + ".viewport"));
        const Control::Ptr flow = window.find(std::string(gallery::surface_id_prefix) + id);
        // A flow page's content takes the design surface's place, the last
        // child of the page's flow (layout study, stage D).
        Control::Ptr body = window.find(std::string(gallery::body_id_prefix) + id);
        if (body == nullptr && flow != nullptr && (*flow).child_count() > 0U) {
            body = (*flow).child_at((*flow).child_count() - 1U);
        }
        const std::string missing = "every Gallery page has a viewport and a body: " + id;
        require(viewport != nullptr && body != nullptr && flow != nullptr && (*viewport).parent() != nullptr,
                missing.c_str());
        const Rect area = (*(*viewport).parent()).absolute_bounds();
        const Rect port = (*viewport).absolute_bounds();
        const std::string overhang = "the page's viewport stays inside the page area: " + id;
        require(port.y + port.height <= area.y + area.height + 0.5, overhang.c_str());
        static_cast<void>((*viewport).scroll_to({0.0, 1.0e6}));
        window.perform_layout();
        const double visible_bottom = port.y + (*viewport).viewport_rectangle().height;
        const double last = lowest_child_bottom(*body);
        const std::string unreachable = "the page scrolls its last control into view: " + id +
                                        " (last control ends at " + std::to_string(last) + ", the view at " +
                                        std::to_string(visible_bottom) + ")";
        require(last <= visible_bottom + 0.5, unreachable.c_str());
        const Rect flow_bounds = (*flow).absolute_bounds();
        const Rect body_bounds = (*body).absolute_bounds();
        const bool contained = body_bounds.x >= flow_bounds.x - 0.5 &&
                               body_bounds.right() <= flow_bounds.right() + 0.5;
        const std::string horizontal = "the design column holds both sides of its body on " + id;
        require(contained, horizontal.c_str());
        const double reach = std::max(last, body_bounds.y + body_bounds.height);
        const std::string clipped = "the page's flow holds its whole body: " + id + " (the body reaches " +
                                    std::to_string(reach) + ", the flow ends at " +
                                    std::to_string(flow_bounds.y + flow_bounds.height) + ")";
        require(reach <= flow_bounds.y + flow_bounds.height + 0.5, clipped.c_str());
        static_cast<void>((*viewport).scroll_to({0.0, 0.0}));
    }
}

} // namespace

void test_every_page_scrolls_to_its_end() {
    for (const test_support::GalleryProgramTable& shown : test_support::gallery_programs()) {
        check_scroll_ends(shown);
    }
}

} // namespace gallery_pages_tests
