// Handler exceptions with no channel end the process (owner ruling
// 2026-11-30, option 1: deliver where the contract gives a channel, fail fast
// where it gives none; an exception not derived from std::exception always
// fails fast). Each mode raises one such exception and must end through the
// fail-fast path with its report (cmake/expect_fail_fast.cmake checks the
// "GUI.Forms: fatal exception at <site>: <text>" line and that "survived" is
// never printed):
// - page_set_batch_destructor: a pages_changed handler throws while a
//   PageSetBatch's destructor publishes (close() hands it to its caller;
//   page_set_tests covers that channel);
// - owner_draw_handler: an item content paint handler throws (paint has no
//   channel);
// - object_view_non_standard_observer: a selection observer throws an
//   exception not derived from std::exception (control change notifications
//   have no channel, and a non-standard exception has none anywhere).

#include "gui_forms/collection_controls.hpp"
#include "gui_forms/component.hpp"
#include "gui_forms/control.hpp"
#include "gui_forms/pages.hpp"
#include "gui_forms/theme/owner_draw/owner_draw.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window.hpp"

#include <cstdio>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace {
using namespace gui_forms;

// A death test must not open the system's crash dialog.
void quiet_crash_reporting() {
#if defined(_WIN32)
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#if defined(_MSC_VER) || defined(_UCRT)
    _set_abort_behavior(0U, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
#endif
}

// --- page_set_batch_destructor ------------------------------------------------

// Throws from pages_changed.
class ThrowingPagesHandler final : public Component {
public:
    void on_pages(const PageSetChange&) { throw std::runtime_error("a pages_changed handler failed"); }
};

PageRecord page(const char* id) {
    PageRecord record{};
    record.id = PageId(id);
    record.title = id;
    return record;
}

void page_set_batch_destructor_mode() {
    PageSet set{};
    ThrowingPagesHandler handler{};
    on(set.pages_changed(), handler, &ThrowingPagesHandler::on_pages);
    {
        PageSetBatch batch(set);
        static_cast<void>(set.insert(page("a"), PagePlacement::end_of_group()));
    }
    std::printf("survived: pages=%zu\n", set.count());
}

// --- owner_draw_handler ---------------------------------------------------------

// A painter that draws nothing.
class NullPainter final : public Painter {
public:
    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    void fill_rect(Rect, Color) override {}
    void fill_rounded_rect(Rect, double, Color) override {}
    void stroke_rect(Rect, Color, double) override {}
    void stroke_rounded_rect(Rect, double, Color, double) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    void draw_image(ImageId, Rect, double) override {}
};

// A handler that fails after drawing.
class ThrowAfterDrawing final {
public:
    void operator()(ItemContentPaint& item) const {
        item.painter.fill_rect(item.content, item.text);
        throw std::runtime_error("handler failed");
    }
};

void owner_draw_handler_mode() {
    NullPainter painter;
    Event<ItemContentPaint&> event;
    SubscriptionToken token = event.subscribe(ThrowAfterDrawing{});
    ItemContentPaint item{.painter = painter, .content = {0.0, 0.0, 20.0, 10.0}};
    const bool draw_default = raise_item_content_paint(event, item);
    std::printf("survived: draw_default=%d\n", draw_default ? 1 : 0);
    token.disconnect();
}

// --- object_view_non_standard_observer ------------------------------------------

// Not derived from std::exception.
struct ObserverFailure final {};

struct NonStandardObserver final {
    void operator()(const ObjectSelectionChange&) const { throw ObserverFailure{}; }
};

void object_view_non_standard_observer_mode() {
    const std::shared_ptr<ObjectView> owner = make_control<ObjectView>(StableId("handler.fail_fast.objects"));
    ObjectView& view = *owner;
    view.set_requested_bounds({0.0, 0.0, 200.0, 120.0});
    std::vector<ObjectViewItem> items(2U);
    items[0U].stable_id = "first";
    items[0U].name = "First";
    items[1U].stable_id = "second";
    items[1U].name = "Second";
    view.set_items(std::move(items));
    Window window(owner, {200.0, 120.0});
    window.flush();
    SubscriptionToken observer = view.selection_changed().subscribe(NonStandardObserver{});
    view.selected_id = "second";
    std::printf("survived: selected=%s\n", view.selected_id.read().c_str());
    observer.disconnect();
}

} // namespace

int main(int argc, char** argv) {
    quiet_crash_reporting();
    const std::string_view mode = argc > 1 ? std::string_view(argv[1]) : std::string_view();
    try {
        if (mode == "page_set_batch_destructor") page_set_batch_destructor_mode();
        else if (mode == "owner_draw_handler") owner_draw_handler_mode();
        else if (mode == "object_view_non_standard_observer") object_view_non_standard_observer_mode();
        else {
            std::fprintf(stderr, "usage: gui_forms_handler_fail_fast_tests page_set_batch_destructor|"
                                 "owner_draw_handler|object_view_non_standard_observer\n");
            return 2;
        }
    } catch (const std::exception& error) {
        std::cerr << "handler-fail-fast-tests: survived with an exception: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
