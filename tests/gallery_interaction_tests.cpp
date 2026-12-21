#include "demo/gallery.hpp"
#include "gui_forms/components/business_card/business_card.hpp"
#include "gui_forms/controls/check_box.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/list_box.hpp"
#include "gui_forms/controls/progress_bar.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/controls/track_bar.hpp"
#include "demo/gallery_instrument.hpp"
#include "demo/gallery_model.hpp"
#include "demo/gallery_parts.hpp"
#include "src/controls/gallery_controls.hpp"
#include "support/partial_paint_check.hpp"

#include <array>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

// The stable IDs of demo/gallery.form's command strip, own pages and diagnostics.
constexpr std::array<std::string_view, 41> gallery_form_ids{
    "gallery.command-strip", "gallery.command.reset", "gallery.command.diagnostics",
    "gallery.command.status-badge", "gallery.command.status", "gallery.backplane",
    "gallery.basics-group", "gallery.intro", "gallery.text-input", "gallery.default-button",
    "gallery.disabled-button", "gallery.checkbox", "gallery.radio.classic", "gallery.radio.quiet",
    "gallery.checkbox.indeterminate", "gallery.link", "gallery.lifecycle-card",
    "gallery.lifecycle-title", "gallery.lifecycle-status", "gallery.values-group",
    "gallery.slider", "gallery.progress", "gallery.value-label", "gallery.collection-group",
    "gallery.collection", "gallery.instrument-group", "gallery.instrument", "gallery.diagnostics",
    "gallery.diagnostics.flow", "gallery.diagnostics.about", "gallery.diagnostics.renderer", "gallery.diagnostics.controls",
    "gallery.diagnostics.layout", "gallery.diagnostics.paint", "gallery.diagnostics.input",
    "gallery.diagnostics.flush", "gallery.diagnostics.present", "gallery.diagnostics.font",
    "gallery.diagnostics.invalidation", "gallery.diagnostics.help", "gallery.diagnostics.shortcut"};

void expect(bool condition, std::string_view message)
{
    if (!condition) {
        std::cerr << "gallery interaction failure: " << message << '\n';
        std::exit(1);
    }
}

class CountingPainter final : public gui_forms::Painter {
public:
    void save() override { ++saves; }
    void restore() override { ++restores; }
    void translate(gui_forms::Point) override {}
    void clip_rect(gui_forms::Rect rect) override {
        ++clips;
        clip_rectangles.push_back(rect);
    }
    void fill_rect(gui_forms::Rect, gui_forms::Color) override { ++fills; }
    void stroke_rect(gui_forms::Rect, gui_forms::Color, double) override { ++strokes; }
    void fill_rounded_rect(gui_forms::Rect, double, gui_forms::Color) override { ++fills; }
    void stroke_rounded_rect(gui_forms::Rect, double, gui_forms::Color, double) override { ++strokes; }
    void draw_line(gui_forms::Point, gui_forms::Point, gui_forms::Color, double) override {
        ++lines;
    }
    void draw_text_utf8(gui_forms::Point,
                        std::string_view text,
                        gui_forms::FontSpec font,
                        gui_forms::Color) override {
        ++texts;
        text_roles.emplace_back(text, font.role);
    }
    void draw_image(gui_forms::ImageId, gui_forms::Rect, double) override { ++images; }

    std::uint64_t saves{};
    std::uint64_t restores{};
    std::uint64_t clips{};
    std::uint64_t fills{};
    std::uint64_t strokes{};
    std::uint64_t lines{};
    std::uint64_t texts{};
    std::uint64_t images{};
    std::vector<gui_forms::Rect> clip_rectangles;
    std::vector<std::pair<std::string, gui_forms::FontRole>> text_roles;

    [[nodiscard]] bool observed_role(std::string_view text,
                                     gui_forms::FontRole role) const {
        for (const std::pair<std::string, gui_forms::FontRole>& observed : text_roles) {
            if (observed.first == text && observed.second == role) {
                return true;
            }
        }
        return false;
    }
};

class OverflowPaintProbe final : public gui_forms::Control {
public:
    explicit OverflowPaintProbe(gui_forms::StableId id)
        : Control(std::move(id)) {}

    void on_paint(gui_forms::Painter& painter, gui_forms::Rect) override {
        const gui_forms::Rect bounds = committed_arranged_bounds();
        painter.fill_rect({0.0, 0.0, bounds.width, bounds.height},
                          gui_forms::Color::rgba(255, 0, 0));
    }
};

[[nodiscard]] bool contains(gui_forms::Rect parent, gui_forms::Rect child)
{
    constexpr double tolerance = 0.001;
    return child.x + tolerance >= parent.x && child.y + tolerance >= parent.y &&
           child.x + child.width <= parent.x + parent.width + tolerance &&
           child.y + child.height <= parent.y + parent.height + tolerance;
}

[[nodiscard]] gui_forms::Point center_of(const gui_forms::Control::Ptr& control)
{
    const gui_forms::Rect bounds = (*control).absolute_bounds();
    return {bounds.x + bounds.width * 0.5, bounds.y + bounds.height * 0.5};
}

void click(gui_forms::Window& window, std::string_view stable_id)
{
    const gui_forms::Control::Ptr control = window.find(stable_id);
    expect(control != nullptr, "click target must resolve by stable ID");
    const gui_forms::Point point = center_of(control);
    const gui_forms::Control::Ptr hit = window.hit_test(point);
    if (hit == nullptr || (*hit).stable_id().value() != stable_id) {
        std::cerr << "expected hit " << stable_id << ", got "
                  << (hit == nullptr ? std::string_view("<none>") : (*hit).stable_id().value())
                  << '\n';
    }
    expect(hit != nullptr && (*hit).stable_id().value() == stable_id,
           "click center must hit the retained target");
    expect(window.dispatch_pointer({gui_forms::PointerAction::down,
                                    gui_forms::PointerButton::primary,
                                    point}),
           "pointer down must be handled");
    expect(window.dispatch_pointer({gui_forms::PointerAction::up,
                                    gui_forms::PointerButton::primary,
                                    point}),
           "pointer up must be handled");
}

// The physical D key and the host's secondary click count are
// independent. Generate the press and release pair on the retained
// target, as the native host does.
void secondary_press(gui_forms::Window& window, gui_forms::Point point, std::uint32_t count)
{
    gui_forms::PointerEvent mouse{};
    mouse.position = point;
    mouse.button = gui_forms::PointerButton::secondary;
    mouse.pointer_id = 1U;
    mouse.click_count = count;
    mouse.action = gui_forms::PointerAction::down;
    static_cast<void>(window.dispatch_pointer(mouse));
    mouse.action = gui_forms::PointerAction::up;
    static_cast<void>(window.dispatch_pointer(mouse));
}

void test_badge_help()
{
    using namespace gui_forms;
    const bool initial = diagnostic_overlay();
    const ProgramIdentity original = program_identity();
    ProgramIdentity fixture{};
    fixture.product = "GUI.Forms Gallery";
    fixture.vendor = "GUI.Forms";
    set_program_identity(fixture);
    set_diagnostic_overlay(false);
    const std::unique_ptr<Window> owned = gallery::make_gallery();
    Window& window = *owned;
    window.perform_layout();
    const Control::Ptr badge = window.find("gallery.command.status-badge");
    const std::shared_ptr<CheckBox> live =
        std::dynamic_pointer_cast<CheckBox>(window.find("gallery.diagnostics.invalidation"));
    const Control::Ptr panel = window.find("gallery.diagnostics");
    expect(badge && live && panel && !(*panel).effectively_visible(), "Help starts on the badge with diagnostics shut");
    const Point mark = center_of(badge);
    secondary_press(window, mark, 1U);
    secondary_press(window, mark, 2U);
    expect(!window.invalidation_overlay_enabled() && !business_card_shown(window),
           "a secondary double click without D is inert");
    static_cast<void>(window.dispatch_key({KeyAction::down, PhysicalKey::d}));
    secondary_press(window, mark, 1U);
    expect(!window.invalidation_overlay_enabled(), "one secondary press with D cannot arm the overlay");
    secondary_press(window, mark, 2U);
    static_cast<void>(window.dispatch_key({KeyAction::up, PhysicalKey::d}));
    expect(window.invalidation_overlay_enabled() && (*live).checked.read() && !(*panel).effectively_visible() &&
               !business_card_shown(window) && !window.invalidation_overlay_setting().present(),
           "D and the second press show the live overlay independently of the panel and card");
    static_cast<void>(window.dispatch_key({KeyAction::down, PhysicalKey::d}));
    secondary_press(window, mark, 1U);
    secondary_press(window, mark, 2U);
    static_cast<void>(window.dispatch_key({KeyAction::up, PhysicalKey::d}));
    expect(!window.invalidation_overlay_enabled() && !(*live).checked.read(), "the same gesture switches it off");

    click(window, "gallery.command.status-badge");
    window.perform_layout();
    const std::shared_ptr<BusinessCard> hand = shown_business_card(window);
    expect(hand && business_card_shown(window), "a regular click opens the stock business card");
    const Rect vendor = (*hand).rectangle_to_window((*hand).vendor_name_band());
    expect(!vendor.empty(), "the Gallery card carries its vendor");
    static_cast<void>(window.dispatch_key({KeyAction::down, PhysicalKey::d}));
    secondary_press(window, {vendor.x + vendor.width * 0.5, vendor.y + vendor.height * 0.5}, 1U);
    static_cast<void>(window.dispatch_key({KeyAction::up, PhysicalKey::d}));
    static_cast<void>(window.dispatch_key({KeyAction::down, PhysicalKey::escape}));
    static_cast<void>(window.dispatch_key({KeyAction::up, PhysicalKey::escape}));
    window.perform_layout();
    expect(!business_card_shown(window) && window.invalidation_overlay_enabled() && (*live).checked.read(),
           "the stock vendor gesture updates the same live setting after Escape");
    click(window, "gallery.command.diagnostics");
    window.perform_layout();
    click(window, "gallery.diagnostics.invalidation");
    expect(!window.invalidation_overlay_enabled() && !diagnostic_overlay(),
           "the panel turns off what the stock card turned on");
    click(window, "gallery.diagnostics.help");
    expect(business_card_shown(window), "the diagnostics panel also opens the stock card");
    hide_business_card(window);
    expect(window.request_help(true) && business_card_shown(window), "window Help reaches the business card");
    hide_business_card(window);
    set_diagnostic_overlay(initial);
    set_program_identity(original);
}


}  // namespace

int main()
{
    using gui_forms::gallery::GalleryModel;
    using gui_forms::gallery::StyleMode;

    test_badge_help();
    GalleryModel gallery;
    expect(gallery.state().precise_updates, "checkbox begins checked");
    expect(gallery.activate("gallery.checkbox"), "checkbox accepts activation");
    expect(!gallery.state().precise_updates, "checkbox toggles deterministically");

    expect(gallery.activate("gallery.radio.quiet"), "quiet radio accepts activation");
    expect(gallery.state().style_mode == StyleMode::quiet_relief, "quiet radio is exclusive");
    expect(gallery.activate("gallery.radio.classic"), "classic radio accepts activation");
    expect(gallery.state().style_mode == StyleMode::classic_relief, "classic radio is exclusive");

    expect(gallery.set_slider_value(67.0), "slider mutation changes state");
    expect(gallery.state().progress_value == 67.0, "slider updates bound progress");
    expect(gallery.state().instrument_value == 0.67, "slider updates custom instrument");
    expect(gui_forms::gallery::format_percent(gallery.state().progress_value) == "67%",
           "bound value label is deterministic");
    expect(gallery.set_slider_value(200.0), "slider accepts an out-of-range value");
    expect(gallery.state().slider_value == 100.0, "slider clamps to declared maximum");

    expect(gallery.replace_text("Retained text"), "text edit changes application state");
    expect(gallery.state().text == "Retained text", "text edit remains retained");

    expect(gallery.select_collection_row("gallery.collection.gamma"),
           "collection selection changes");
    expect(gallery.state().selected_collection_row == "gallery.collection.gamma",
           "collection selection is retained by stable ID");

    expect(!gallery.activate("gallery.disabled-button"), "disabled button cannot activate");
    expect(!gallery.activate("gallery.unknown"), "unknown stable ID cannot activate");

    expect(gallery.activate("gallery.command.diagnostics"), "diagnostics toggle activates");
    expect(gallery.state().diagnostics_visible, "diagnostics become visible");

    const std::uint64_t revision_before_reset = gallery.state().revision;
    expect(gallery.activate("gallery.command.reset"), "reset command activates");
    expect(gallery.state().revision > revision_before_reset, "reset is an observable mutation");
    expect(gallery.state().slider_value == 42.0, "reset restores linked values");

    std::unique_ptr<gui_forms::Window> window = gui_forms::gallery::make_gallery();
    // GUI_FORMS_PARTIAL_PAINT_CHECK=1: every paint below is checked against
    // a whole repaint (support/partial_paint_check.hpp).
    test_support::PartialPaintCheck checked((*window).client_size(), (*window).scale());
    bool every_form_id_resolves = true;
    for (const std::string_view id : gallery_form_ids) {
        if ((*window).find(id) == nullptr) {
            std::cerr << "unresolved Gallery ID " << id << '\n';
            every_form_id_resolves = false;
        }
    }
    expect(every_form_id_resolves && (*window).metrics_snapshot().control_count > gallery_form_ids.size(),
           "the form document's controls reach the retained window beside the registry-driven shell");
    expect(gui_forms::gallery::selected_gallery_page(*window) == "control-spectrum" &&
               gui_forms::gallery::select_gallery_page(*window, "control-spectrum") &&
               (*window).find("gallery.surface.basics") != nullptr,
           "navigation rows and page surfaces resolve by stable page id");
    expect((*window).find("gallery.instrument") != nullptr,
           "custom instrument resolves by stable ID");
    expect((*window).find("gallery.diagnostics") != nullptr,
           "hidden diagnostics remain addressable by stable ID");
    const std::shared_ptr<gui_forms::UserControl> lifecycle = std::dynamic_pointer_cast<gui_forms::UserControl>(
        (*window).find("gallery.lifecycle-card"));
    const std::shared_ptr<gui_forms::Label> lifecycle_status = std::dynamic_pointer_cast<gui_forms::Label>(
        (*window).find("gallery.lifecycle-status"));
    expect(lifecycle != nullptr && (*lifecycle).is_loaded() &&
               (*lifecycle).attachment_count() == 1 && lifecycle_status != nullptr &&
               (*lifecycle_status).text.read() == "Load 1 · attach 1 · init 1",
           "Gallery visibly consumes composed UserControl load and initialization lifecycle");
    expect(gui_forms::gallery::select_gallery_page(*window, "instrument"),
           "instrument page selects by stable id");
    // The instrument sweeps on its own paint-gated UI timer (ADR-016),
    // which starts when the shown instrument is first painted.
    CountingPainter instrument_painter;
    checked.paint(*window, instrument_painter);
    expect((*window).next_wake().present(),
           "custom instrument schedules its sweep timer while shown");
    const gui_forms::ImageRegistrySnapshot images = (*window).image_resource_snapshot();
    // One validated PNG (the status badge, 146 encoded bytes), the six
    // in-memory BGRA fixtures the image pages consume (128x80 test card, three
    // 16x16 folder icons, 18x18 nine-patch, 8x8 tile: 45,584 source bytes) and
    // the images page's 12x12 RasterCanvas bitmap (576 bytes). The
    // three originals, three thumbnails and six icons enter the registry
    // once. The print proof borrows the document image from that window.
    constexpr std::size_t snapshot_bytes = 286465U;
    expect(images.resource_count == 8U + 12U && images.encoded_bytes == 46306U + snapshot_bytes &&
               images.decoded_bytes > 16U * 16U * 4U,
           "Gallery status badge is owned and bounded by the core PNG registry");
    expect(!(*(*window).find("gallery.diagnostics")).visible.read(),
           "diagnostics begin hidden");
    for (const std::string_view id : gallery_form_ids) {
        const gui_forms::Control::Ptr control = (*window).find(id);
        if (control == nullptr || !(*control).effectively_visible()) {
            continue;
        }
        const gui_forms::Control::Ptr parent = (*control).parent();
        if (parent != nullptr) {
            if (!contains((*parent).absolute_bounds(), (*control).absolute_bounds())) {
                const gui_forms::Rect parent_bounds = (*parent).absolute_bounds();
                const gui_forms::Rect child_bounds = (*control).absolute_bounds();
                std::cerr << "containment parent=" << (*parent).stable_id().value()
                          << " child=" << (*control).stable_id().value()
                          << " parent_bounds=" << parent_bounds.x << ',' << parent_bounds.y
                          << ',' << parent_bounds.width << ',' << parent_bounds.height
                          << " child_bounds=" << child_bounds.x << ',' << child_bounds.y
                          << ',' << child_bounds.width << ',' << child_bounds.height << '\n';
            }
            expect(contains((*parent).absolute_bounds(), (*control).absolute_bounds()),
                   "every visible Gallery child must remain inside its parent edge");
        }
    }

    expect(gui_forms::gallery::select_gallery_page(*window, "basics"),
           "basics page selects by stable id");
    CountingPainter painter;
    checked.paint_area(*window, painter, {0.0, 0.0, 1280.0, 820.0});
    expect(painter.saves == painter.restores, "painter state is balanced");
    expect(painter.fills > 10 && painter.lines + painter.strokes > 10 && painter.texts > 10,
           "gallery paints surfaces, edges, and labels");
    expect(painter.images == 1,
           "Gallery replays exactly one validated PNG status resource");
    expect(painter.observed_role("Apply", gui_forms::FontRole::control) &&
               painter.observed_role("COMPOSED", gui_forms::FontRole::control) &&
               painter.observed_role("Load 1 · attach 1 · init 1",
                                     gui_forms::FontRole::content) &&
               painter.observed_role("Information display", gui_forms::FontRole::control),
           "titles and control chrome must use the control typography role");
    expect(painter.observed_role("Edit this text", gui_forms::FontRole::content),
           "editable field text must use the content typography role");
    expect(gui_forms::gallery::select_gallery_page(*window, "retained-rows"),
           "retained rows page selects by stable id");
    CountingPainter rows_painter;
    checked.paint_area(*window, rows_painter, {0.0, 0.0, 1280.0, 820.0});
    expect(rows_painter.observed_role("Alpha channel", gui_forms::FontRole::content),
           "collection field text must use the content typography role");
    expect(gui_forms::gallery::select_gallery_page(*window, "basics"),
           "basics page selects again by stable id");
    // Selecting a page damages the whole page surface; present that frame so
    // the checkbox toggle below is the only pending damage.
    CountingPainter page_switch_painter;
    checked.paint(*window, page_switch_painter);
    (*window).reset_activity_metrics();

    const std::shared_ptr<gui_forms::CheckBox> checkbox = std::dynamic_pointer_cast<gui_forms::CheckBox>(
        (*window).find("gallery.checkbox"));
    expect(checkbox != nullptr && (*checkbox).checked.read(), "retained checkbox begins checked");
    const std::uint64_t activations_before_checkbox = (*window).metrics_snapshot().activations;
    click(*window, "gallery.checkbox");
    expect(!(*checkbox).checked.read(), "window dispatch toggles checkbox state");
    expect((*window).metrics_snapshot().activations == activations_before_checkbox + 1U,
           "matching press and release produces exactly one activation");
    CountingPainter partial_painter;
    checked.paint(*window, partial_painter);
    const gui_forms::MetricsSnapshot partial_metrics = (*window).metrics_snapshot();
    expect(partial_metrics.partial_paints > 0U,
           "localized checkbox mutation produces a partial paint");
    expect(partial_metrics.display_chunks_rebuilt > 0U &&
               partial_metrics.display_chunks_rebuilt < partial_metrics.control_count,
           "localized checkbox mutation rebuilds fewer chunks than the tree size");
    expect(partial_metrics.display_chunks_rebuilt ==
               partial_metrics.paint_invalidations_consumed &&
               partial_metrics.display_commands_replayed > 0U,
           "localized checkbox mutation replays only its rebuilt chunk commands");
    expect(partial_metrics.paint_invalidations_consumed > 0U &&
               partial_metrics.paint_invalidations_consumed < partial_metrics.control_count,
           "localized checkbox mutation consumes fewer paint invalidations than the tree size");

    const gui_forms::Control::Ptr disabled =
        (*window).find("gallery.disabled-button");
    const std::uint64_t activations_before_disabled = (*window).metrics_snapshot().activations;
    const gui_forms::Point disabled_point = center_of(disabled);
    (void)(*window).dispatch_pointer({gui_forms::PointerAction::down,
                                    gui_forms::PointerButton::primary,
                                    disabled_point});
    (void)(*window).dispatch_pointer({gui_forms::PointerAction::up,
                                    gui_forms::PointerButton::primary,
                                    disabled_point});
    expect((*window).focused_control() != disabled, "disabled control cannot receive focus");
    // A disabled control is transparent to hit testing, so the press lands on
    // the group box holding it; the group box records the one pass-through
    // activation and the disabled button records none.
    const gui_forms::Control::Ptr beneath = (*window).hit_test(disabled_point);
    expect(beneath != nullptr && beneath != disabled &&
               (*beneath).stable_id().value() == "gallery.basics-group",
           "disabled control passes the press through to its group box");
    expect((*window).metrics_snapshot().activations == activations_before_disabled + 1U,
           "disabled control cannot activate");

    click(*window, "gallery.text-input");
    const std::shared_ptr<gui_forms::TextBox> text_input = std::dynamic_pointer_cast<gui_forms::TextBox>(
        (*window).find("gallery.text-input"));
    expect(text_input != nullptr && (*window).focused_control() == text_input,
           "a click focuses the Gallery text box");
    const gui_forms::Utf8Offset text_end((*text_input).text.read().size());
    (*text_input).select(text_end, text_end);
    expect((*window).dispatch_text({" retained", false, -1, 0, false}),
           "focused text input accepts committed UTF-8 text");
    expect((*text_input).text.read() == "Edit this text retained",
           "text edit survives event dispatch in the retained text box");

    expect(gui_forms::gallery::select_gallery_page(*window, "values"),
           "values page selects by stable id");
    const std::shared_ptr<gui_forms::TrackBar> slider = std::dynamic_pointer_cast<gui_forms::TrackBar>(
        (*window).find("gallery.slider"));
    const std::shared_ptr<gui_forms::ProgressBar> progress = std::dynamic_pointer_cast<gui_forms::ProgressBar>(
        (*window).find("gallery.progress"));
    const std::shared_ptr<gui_forms::gallery::Instrument> instrument = std::dynamic_pointer_cast<gui_forms::gallery::Instrument>(
        (*window).find("gallery.instrument"));
    const gui_forms::Rect slider_bounds = (*slider).absolute_bounds();
    const gui_forms::Point near_end {slider_bounds.x + slider_bounds.width - 11.0,
                                     slider_bounds.y + slider_bounds.height * 0.5};
    expect((*window).dispatch_pointer({gui_forms::PointerAction::down,
                                     gui_forms::PointerButton::primary,
                                     near_end}),
           "slider handles pointer down");
    expect((*window).dispatch_pointer({gui_forms::PointerAction::up,
                                     gui_forms::PointerButton::primary,
                                     near_end}),
           "slider handles pointer up");
    expect((*slider).value.read() > 98.0, "slider maps pointer position to bounded value");
    expect((*progress).value.read() == (*slider).value.read(), "progress remains bound to slider");
    expect((*instrument).value() == (*slider).value.read() / 100.0,
           "custom instrument remains bound to slider");

    expect(gui_forms::gallery::select_gallery_page(*window, "retained-rows"),
           "retained rows page selects before row interaction");
    const std::shared_ptr<gui_forms::ListBox> collection = std::dynamic_pointer_cast<gui_forms::ListBox>(
        (*window).find("gallery.collection"));
    expect(collection != nullptr && (*collection).selected_index() == stxlib::Optional<std::size_t>::of(0U) &&
               (*collection).item_stable_id(2U) == "gallery.collection.gamma",
           "the collection begins on its alpha row and names its rows by stable ID");
    // The third row (gamma), below the list's 2-pixel frame.
    const gui_forms::Rect collection_bounds = (*collection).absolute_bounds();
    const gui_forms::Point gamma_point{collection_bounds.x + collection_bounds.width * 0.5,
                                       collection_bounds.y + 2.0 + (*collection).item_height.read() * 2.5};
    (void)(*window).dispatch_pointer({gui_forms::PointerAction::down,
                                    gui_forms::PointerButton::primary, gamma_point});
    (void)(*window).dispatch_pointer({gui_forms::PointerAction::up,
                                    gui_forms::PointerButton::primary, gamma_point});
    expect((*collection).selected_index() == stxlib::Optional<std::size_t>::of(2U) &&
               (*collection).selected_indices().size() == 1U,
           "retained list row selection is exclusive");

    gui_forms::DragEvent drag;
    drag.action = gui_forms::DragAction::enter;
    drag.session_id = 41;
    drag.position = gamma_point;
    drag.allowed_effects = gui_forms::DragEffect::copy;
    drag.items = {gui_forms::DragFileListData{{"/captures/live.iq"}}};
    expect((*window).dispatch_drag(drag).accepted_effect == gui_forms::DragEffect::copy,
           "Gallery collection advertises a retained copy drop target");
    drag.action = gui_forms::DragAction::drop;
    expect((*window).dispatch_drag(std::move(drag)).handled,
           "Gallery collection handles a typed file drop");
    const std::shared_ptr<gui_forms::Label> status = std::dynamic_pointer_cast<gui_forms::Label>(
        (*window).find("gallery.command.status"));
    expect((*status).text.read() == "Drop received · 1 file · 0 text · 0 data",
           "Gallery exposes the accepted typed drop without platform payloads");
    expect((*collection).items.read().size() == 5U && (*collection).items.read()[4] == "File: live.iq" &&
               (*collection).item_stable_id(4U) == "gallery.collection.drop.1" &&
               (*collection).item_stable_id(2U) == "gallery.collection.gamma",
           "a dropped file shows as a row of the collection, after the authored rows");
    expect((*collection).selected_index() == stxlib::Optional<std::size_t>::of(2U),
           "a drop keeps the selected row");

    // Text and data each add a row; past eight dropped rows the oldest go.
    gui_forms::DragEvent mixed;
    mixed.action = gui_forms::DragAction::drop;
    mixed.session_id = 42;
    mixed.position = gamma_point;
    mixed.allowed_effects = gui_forms::DragEffect::copy;
    mixed.items = {gui_forms::DragTextData{"Hello rows\nsecond line"},
                   gui_forms::DragBinaryData{"application/octet-stream", {1U, 2U, 3U}},
                   gui_forms::DragFileListData{{"C:\\captures\\a.iq", "/b.iq", "/c.iq", "/d.iq", "/e.iq", "/f.iq"}}};
    expect((*window).dispatch_drag(std::move(mixed)).handled, "Gallery collection handles a mixed drop");
    const gui_forms::gallery::CollectionList& list = dynamic_cast<const gui_forms::gallery::CollectionList&>(*collection);
    expect(list.dropped_row_count() == gui_forms::gallery::CollectionList::max_dropped_rows &&
               (*collection).items.read().size() == 12U,
           "the collection keeps at most eight dropped rows");
    expect((*collection).items.read()[4] == "Text: Hello rows" &&
               (*collection).items.read()[5] == "Data: application/octet-stream · 3 bytes" &&
               (*collection).items.read()[6] == "File: a.iq" && (*collection).items.read()[11] == "File: f.iq" &&
               (*collection).item_stable_id(11U) == "gallery.collection.drop.9",
           "text, data and files show as rows, the first drop's row gone");
    expect((*status).text.read() == "Drop received · 6 files · 1 text · 1 data",
           "the status line still summarizes the drop");
    click(*window, "gallery.command.reset");
    expect(list.dropped_row_count() == 0U && (*collection).items.read().size() == 4U &&
               (*collection).item_stable_id(3U) == "gallery.collection.delta",
           "Reset removes the dropped rows and keeps the authored ones");

    click(*window, "gallery.command.diagnostics");
    expect((*(*window).find("gallery.diagnostics")).visible.read(),
           "diagnostics command reveals structured metrics panel");
    const std::shared_ptr<gui_forms::Label> diagnostic = std::dynamic_pointer_cast<gui_forms::Label>(
        (*window).find("gallery.diagnostics.input"));
    expect((*diagnostic).text.read().find("input ") == 0,
           "on-screen diagnostics consume the core MetricsSnapshot");

    std::shared_ptr<OverflowPaintProbe> clip_root =
        gui_forms::make_control<OverflowPaintProbe>(
        gui_forms::StableId("clip.root"));
    std::shared_ptr<OverflowPaintProbe> clip_child =
        gui_forms::make_control<OverflowPaintProbe>(
        gui_forms::StableId("clip.child"));
    (*clip_child).set_requested_bounds({40.0, 40.0, 30.0, 30.0});
    (*clip_root).add_child(clip_child);
    gui_forms::Window clip_window(clip_root, {50.0, 50.0});
    clip_window.perform_layout();
    CountingPainter clip_painter;
    clip_window.paint(clip_painter, {0.0, 0.0, 50.0, 50.0});
    bool observed_ancestor_clip = false;
    for (const gui_forms::Rect clip : clip_painter.clip_rectangles) {
        observed_ancestor_clip = observed_ancestor_clip ||
            clip == gui_forms::Rect{0.0, 0.0, 10.0, 10.0};
    }
    expect(observed_ancestor_clip,
           "descendant paint must inherit the intersection of every ancestor edge");

    std::cout << "gallery_interaction_tests: ok\n";
    return 0;
}
