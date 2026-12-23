#include "support.hpp"
#include "gui_forms/controls/list_view_values.hpp"
#include "gui_forms/prepared_text/types/prepared_text_types.hpp"
#include "src/core/theme/contrast/theme_contrast.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include <span>
#include <string_view>

namespace gallery_pages_tests {

// Each program's window: every id of its proving families, a substantial
// first paint, and every page of its table shown alone in its turn.
void test_page_contract_and_rendering() {
    const std::array<std::string_view, 10> controls_ids{
        "gallery.text.primary",      "gallery.collections.single.list", "gallery.containers.split",
        "gallery.images.picture.4",  "gallery.date.primary",            "gallery.host.clipboard.editor",
        "gallery.layout.flow.0",     "gallery.layout.table",            "gallery.dock.canvas",
        "gallery.anchor.canvas"};
    const std::array<std::string_view, 6> graphics_ids{
        "gallery.animation.easing", "gallery.live-surfaces.start",  "gallery.lcd.pane.on",
        "gallery.instrument",       "gallery.graphics-curves.view", "gallery.chart-marks.candles"};
    const std::array<std::span<const std::string_view>, 2> program_ids{controls_ids, graphics_ids};
    // The commands each program's first page paints at the least.
    const std::array<std::size_t, 2> first_paint{150U, 50U};
    std::size_t program = 0U;
    for (const test_support::GalleryProgramTable& shown : test_support::gallery_programs()) {
        std::unique_ptr<Window> owned = gallery::make_gallery(shown.program);
        Window& window = *owned;
        window.perform_layout();
        const std::string name(gallery::gallery_program_name(shown.program));
        for (const std::string_view id : program_ids[program]) {
            require(window.find(id) != nullptr, (name + " publishes the stable ID " + std::string(id)).c_str());
        }
        CountingPainter painter;
        window.paint(painter, {0.0, 0.0, 1280.0, 820.0});
        require(painter.commands > first_paint[program], (name + " paints a substantial first page").c_str());
        ++program;
        for (const gallery::GalleryPageSpec& page : shown.pages) {
            select_page(window, page.id);
        }
        // A page of the other program is on neither the navigation nor the window.
        for (const test_support::GalleryProgramTable& other : test_support::gallery_programs()) {
            if (other.pages.data() == shown.pages.data()) continue;
            for (const gallery::GalleryPageSpec& page : other.pages) {
                const std::string surface = std::string(gallery::surface_id_prefix) + std::string(page.id);
                require(window.find(surface) == nullptr && !gallery::select_gallery_page(window, page.id),
                        (name + " does not hold " + std::string(page.id)).c_str());
            }
        }
    }
    std::unique_ptr<Window> controls = gallery::make_gallery(gallery::GalleryProgram::controls);
    (*controls).perform_layout();
    require((*controls).metrics_snapshot().control_count >= 200U,
            "the Controls program retains a broad public control population");
}

namespace {

bool press_key(Window& window, std::uint32_t key, Modifier modifiers = Modifier::none) {
    KeyEvent event{};
    event.action = KeyAction::down;
    event.physical_key = key;
    event.modifiers = modifiers;
    const bool handled = window.dispatch_key(event);
    KeyEvent release = event;
    release.action = KeyAction::up;
    static_cast<void>(window.dispatch_key(release));
    return handled;
}

// Whether `control` is `ancestor` or below it.
bool holds(const Control::Ptr& ancestor, Control::Ptr control) {
    while (control) {
        if (control == ancestor) return true;
        control = (*control).parent();
    }
    return false;
}

// The surface of the page at navigation `index`.
Control::Ptr page_surface(Window& window, const ListView& list, std::size_t index) {
    const std::string_view row_id = list.items()[index].stable_id;
    const std::string page_id(row_id.substr(gallery::navigation_id_prefix.size()));
    const Control::Ptr viewport =
        window.find(std::string(gallery::surface_id_prefix) + page_id);
    require(viewport != nullptr, "every navigation row has a page surface");
    return viewport;
}

const SemanticNode* find_node(const SemanticNode& node, std::string_view stable_id) {
    if (node.stable_id == stable_id) return &node;
    for (const SemanticNode& child : node.children) {
        const SemanticNode* found = find_node(child, stable_id);
        if (found != nullptr) return found;
    }
    return nullptr;
}

const SemanticNode* find_node(const SemanticSnapshot&& snapshot, std::string_view stable_id) = delete;

const SemanticNode* find_node(const SemanticSnapshot& snapshot, std::string_view stable_id) {
    for (const SemanticNode& root : snapshot.roots) {
        const SemanticNode* found = find_node(root, stable_id);
        if (found != nullptr) return found;
    }
    return nullptr;
}

} // namespace

// The shell's keyboard order (owner rulings 2026-11-13): the navigation is
// one ListView, one Tab stop moved through with the arrow keys and opened
// with Enter; Tab goes from it into the page body and Shift+Tab comes back;
// F6 moves between the panes.
void test_shell_keyboard_order() {
    std::unique_ptr<Window> owned = gallery::make_gallery(gallery::GalleryProgram::controls);
    Window& window = *owned;
    window.perform_layout();
    const std::shared_ptr<ListView> list = navigation_list(window);
    require((*list).item_count() > 10U && (*list).grouped(), "the navigation lists every page in its groups");
    require((*list).tab_stop.read() && (*list).header_style.read() == ListViewHeaderStyle::none &&
                (*list).activation.read() == ListViewActivation::one_click,
            "the navigation is one Tab stop without a header, opened by one click");
    const Control::Ptr first_page = page_surface(window, *list, 0U);
    const Control::Ptr second_page = page_surface(window, *list, 1U);
    require((*list).is_selected(0U) && (*first_page).effectively_visible(), "the first page is open and selected");

    require(window.request_focus(list), "the navigation takes focus");
    require(press_key(window, PhysicalKey::down) && (*list).focused_index() == stxlib::Optional<std::size_t>::of(1U),
            "Down moves to the next page");
    require((*first_page).effectively_visible() && !(*second_page).effectively_visible(),
            "moving between rows opens no page");
    require(press_key(window, PhysicalKey::enter), "Enter opens the row's page");
    window.perform_layout();
    require((*second_page).effectively_visible() && !(*first_page).effectively_visible(),
            "Enter on a row shows its page");
    require(press_key(window, PhysicalKey::up) && press_key(window, PhysicalKey::enter), "Enter opens the first page");
    window.perform_layout();
    require((*first_page).effectively_visible(), "the first page shows again");

    require(press_key(window, PhysicalKey::tab), "Tab moves on from the navigation");
    const Control::Ptr body_first = window.focused_control();
    require(body_first != nullptr && holds(first_page, body_first),
            "Tab from the navigation goes into the page body, before the status strip");
    require(press_key(window, PhysicalKey::tab, Modifier::shift) && window.focused_control() == list,
            "Shift+Tab from the body's first control returns to the navigation");

    const Control::Ptr content = window.find("gallery.content");
    const Control::Ptr command_strip = window.find("gallery.command-strip");
    require(content != nullptr && command_strip != nullptr, "the shell's panes resolve");
    require(press_key(window, PhysicalKey::f6) && holds(content, window.focused_control()),
            "F6 from the navigation moves into the page area");
    require(press_key(window, PhysicalKey::f6, Modifier::shift) && window.focused_control() == list,
            "Shift+F6 returns to the navigation");
    require(press_key(window, PhysicalKey::f6, Modifier::shift) && holds(command_strip, window.focused_control()),
            "Shift+F6 again reaches the command strip");

    // The navigation publishes as one named list whose items are the pages
    // (a one-column headerless view is a list: item n of its category
    // group), the open page's selected; the page body's controls sit under
    // the window too.
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    const SemanticNode* navigation = find_node(snapshot, "gallery.sidebar.pages");
    require(navigation != nullptr && (*navigation).name == "Pages", "the navigation list is published by name");
    const SemanticNode* first_item = find_node(snapshot, (*list).items()[0].stable_id);
    require(first_item != nullptr && (*first_item).role == SemanticRole::list_item &&
                has_semantic_state((*first_item).states, SemanticState::selected) &&
                (*first_item).position_in_set == stxlib::Optional<std::size_t>::of(1U),
            "the open page's item is item 1 of its group, selected");
    const SemanticNode* body_node = find_node(snapshot, std::string((*body_first).stable_id().value()));
    require(body_node != nullptr, "the page body's controls are published under the window");
}

void test_gallery_semantic_surface() {
    std::unique_ptr<Window> owned = gallery::make_gallery(gallery::GalleryProgram::controls);
    Window& window = *owned;
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    require(snapshot.node_count >= 30U && !snapshot.roots.empty(),
            "visible gallery page must publish a substantial semantic surface");
    require(snapshot.to_json().find("gallery.controls.button.0") != std::string::npos &&
                snapshot.to_json().find("\"role\":\"check_box\"") != std::string::npos &&
                snapshot.to_json().find("\"role\":\"radio_button\"") != std::string::npos,
            "gallery semantics must include distinct stock control roles and stable IDs");
}

namespace {

// A painter that keeps the first plate a control paints (an engine raster's
// centre, unpremultiplied; a material's top solid fill; or a plain fill at
// least `plate_width` wide) and the last text colour, and draws nothing.
class PlateAndInkPainter final : public Painter {
public:
    explicit PlateAndInkPainter(double plate_width) noexcept : plate_width_(plate_width) {}

    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    void fill_rect(Rect rect, Color color) override {
        if (rect.width >= plate_width_) note_plate(color);
    }
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view, FontSpec, Color color) override {
        ink = color;
        inked = true;
    }
    PreparedTextPaintResult draw_prepared_text(const PreparedTextLayout&, const LayoutAuthority, const Point,
                                               const Color color) override {
        ink = color;
        inked = true;
        const PreparedTextPaintResult unavailable{};
        return unavailable;
    }
    void draw_image(ImageId, Rect, double) override {}
    void draw_part_raster(const std::shared_ptr<const PartRaster>& raster, Point, double) override {
        if (raster != nullptr) note_raster(*raster);
    }
    void draw_part_raster_scaled(const std::shared_ptr<const PartRaster>& raster, Rect, double) override {
        if (raster != nullptr) note_raster(*raster);
    }
    void draw_surface_material(Rect, const SurfaceMaterial& material) override { note_material(material); }
    void draw_baked_surface_material(Rect, const std::shared_ptr<const SurfaceMaterial>& material,
                                     const std::shared_ptr<const PartRaster>& raster, double) override {
        if (raster != nullptr) {
            note_raster(*raster);
            return;
        }
        if (material != nullptr) note_material(*material);
    }

    Color plate{};
    bool plated{};
    Color ink{};
    bool inked{};

private:
    void note_plate(Color color) noexcept {
        if (plated) return;
        plate = color;
        plated = true;
    }
    // The centre pixel of premultiplied BGRA8 rows, as its straight colour.
    void note_raster(const PartRaster& raster) noexcept {
        const DeviceExtent extent = raster.extent();
        if (extent.width == 0U || extent.height == 0U) return;
        const std::size_t offset = static_cast<std::size_t>(extent.height / 2U) * raster.row_bytes() +
                                   static_cast<std::size_t>(extent.width / 2U) * 4U;
        const std::span<const std::uint8_t> pixels = gui_forms::unchecked_view(raster.pixels());
        if (offset + 4U > pixels.size() || pixels[offset + 3U] == 0U) return;
        const unsigned alpha = pixels[offset + 3U];
        const unsigned blue = pixels[offset] * 255U / alpha;
        const unsigned green = pixels[offset + 1U] * 255U / alpha;
        const unsigned red = pixels[offset + 2U] * 255U / alpha;
        note_plate(Color::rgba(static_cast<std::uint8_t>(red), static_cast<std::uint8_t>(green),
                               static_cast<std::uint8_t>(blue), static_cast<std::uint8_t>(alpha)));
    }
    void note_material(const SurfaceMaterial& material) noexcept {
        if (material.fills.empty()) return;
        const MaterialFillLayer& top = material.fills.back();
        if (top.kind == MaterialFillKind::solid) note_plate(top.color);
    }

    double plate_width_{};
};

// The text colour `id` paints, painted alone.
Color label_ink(Window& window, std::string_view id) {
    const Control::Ptr label = window.find(id);
    require(label != nullptr, "the lifecycle card's labels are in the Gallery");
    PlateAndInkPainter painter(1.0e9);
    const Rect bounds = (*label).committed_arranged_bounds();
    (*label).on_paint(painter, Rect{0.0, 0.0, bounds.width, bounds.height});
    require(painter.inked, "a lifecycle card label paints its text");
    return painter.ink;
}

} // namespace

// The basics page's lifecycle card under the dark scheme (theme lab
// finding, cp29): its plate follows the scheme, so its labels' light ink
// reads on it at the body-text ratio (4.5:1). The card's plate was a
// literal near-white fill whatever the scheme. The basics page is shown
// first: a page not shown arranges its card to no size, which paints no
// plate.
void test_basics_card_dark_contrast() {
    std::unique_ptr<Window> owned = gallery::make_gallery(gallery::GalleryProgram::controls);
    Window& window = *owned;
    PresentationSettings settings = window.presentation_settings();
    settings.colour_scheme = ColourScheme::dark;
    window.set_presentation_settings(settings);
    window.perform_layout();
    select_page(window, "basics");
    const Control::Ptr card = window.find("gallery.lifecycle-card");
    require(card != nullptr, "the basics page holds the lifecycle card");
    reveal_in_page_viewport(window, card);
    const Rect bounds = (*card).committed_arranged_bounds();
    require(bounds.width > 0.0 && bounds.height > 0.0, "the shown basics page arranges the lifecycle card");
    PlateAndInkPainter painter(bounds.width * 0.5);
    (*card).on_paint(painter, Rect{0.0, 0.0, bounds.width, bounds.height});
    require(painter.plated, "the lifecycle card paints a plate");
    const double plate_luminance = detail::relative_luminance(painter.plate);
    require(plate_luminance < 0.2, "under the dark scheme the lifecycle card's plate is dark");
    const Color title = label_ink(window, "gallery.lifecycle-title");
    const Color status = label_ink(window, "gallery.lifecycle-status");
    require(detail::contrast_ratio(title, painter.plate) >= 4.5,
            "the card title reads on the dark plate at 4.5:1");
    require(detail::contrast_ratio(status, painter.plate) >= 4.5,
            "the card status reads on the dark plate at 4.5:1");
}

// The basics page's backplane under the dark scheme (Windows field report
// D2): its wash stayed light (222,235,247) under the group's light ink, at
// 1.05:1. It follows the scheme both ways, and the group caption and
// check-box label read on it.
void test_basics_backplane_follows_the_scheme() {
    std::unique_ptr<Window> owned = gallery::make_gallery(gallery::GalleryProgram::controls);
    Window& window = *owned;
    select_page(window, "basics");
    const Control::Ptr backplane = window.find("gallery.backplane");
    require(backplane != nullptr, "the basics page holds its backplane");
    const ColourScheme schemes[] = {ColourScheme::dark, ColourScheme::light, ColourScheme::dark};
    for (const ColourScheme scheme : schemes) {
        PresentationSettings settings = window.presentation_settings();
        settings.colour_scheme = scheme;
        window.set_presentation_settings(settings);
        window.perform_layout();
        reveal_in_page_viewport(window, backplane);
        const Rect bounds = (*backplane).committed_arranged_bounds();
        PlateAndInkPainter painter(bounds.width * 0.5);
        (*backplane).on_paint(painter, Rect{0.0, 0.0, bounds.width, bounds.height});
        require(painter.plated, "the basics backplane paints its wash");
        const bool dark = scheme == ColourScheme::dark;
        require((detail::relative_luminance(painter.plate) < 0.2) == dark,
                "the basics backplane's wash follows the colour scheme");
        const Color caption = label_ink(window, "gallery.intro");
        require(detail::contrast_ratio(caption, painter.plate) >= 4.5,
                "the basics page's text reads on its backplane at 4.5:1");
    }
}

// The page navigator under the wheel (Windows field report D10: thirty
// notches moved it about seventy pixels on Windows, three over the page
// about 140). One notch, as every host sends it (wheel_delta.y of one line
// per notch, positive up), scrolls the list three rows, notch after notch.
void test_navigator_wheel_scrolls_rows() {
    std::unique_ptr<Window> owned = gallery::make_gallery(gallery::GalleryProgram::controls);
    Window& window = *owned;
    window.perform_layout();
    const std::shared_ptr<ListView> pages = std::dynamic_pointer_cast<ListView>(window.find("gallery.sidebar.pages"));
    require(pages != nullptr, "the Gallery's navigator is a ListView");
    const Rect bounds = (*pages).absolute_bounds();
    const Point over{bounds.x + bounds.width * 0.5, bounds.y + bounds.height * 0.5};
    const std::size_t first = (*pages).top_index();
    std::size_t previous = first;
    for (int notch = 0; notch < 4; ++notch) {
        PointerEvent move{PointerAction::move, PointerButton::none, over};
        static_cast<void>(window.dispatch_pointer(move));
        PointerEvent wheel{PointerAction::wheel, PointerButton::none, over};
        wheel.wheel_delta = {0.0, -1.0};
        static_cast<void>(window.dispatch_pointer(wheel));
        window.perform_layout();
        const std::size_t top = (*pages).top_index();
        require(top > previous, ("each wheel notch over the navigator scrolls it: top " + std::to_string(previous) +
                                 " then " + std::to_string(top)).c_str());
        previous = top;
    }
    // Three rows a notch, a group header among them now and then.
    require(previous >= first + 8U, "four notches scroll the navigator about twelve rows");
}

namespace {

// The shell's command strip fits its box: at the Gallery's default size it
// has no scroll range on either axis, so a focus move along it scrolls
// nothing; and at larger text it reflows (grows taller and wraps) rather
// than scrolling, with every item inside it. Its items once overflowed it
// (ranges 0..20 and 0..11), so each focus move at the window's edge moved
// every item and repainted the strip. Hunts the class over the text
// scales and both directions the pages reflow at.
void check_command_strip(gallery::GalleryProgram program) {
    std::unique_ptr<Window> owned = gallery::make_gallery(program);
    Window& window = *owned;
    window.perform_layout();
    const std::shared_ptr<ScrollableControl> strip =
        std::dynamic_pointer_cast<ScrollableControl>(window.find("gallery.command-strip"));
    require(strip != nullptr, "the shell's command strip is a scrollable container");
    const std::array<double, 3> scales{1.0, 1.5, 2.0};
    const std::array<LayoutDirection, 2> directions{LayoutDirection::left_to_right, LayoutDirection::right_to_left};
    for (const LayoutDirection direction : directions) {
        (*strip).layout_direction = direction;
        for (const double scale : scales) {
            window.set_text_scale(scale);
            window.perform_layout();
            const std::string name = std::to_string(static_cast<int>(scale * 100.0 + 0.5)) + " %" +
                                     (direction == LayoutDirection::right_to_left ? ", right to left" : "");
            const ScrollSnapshot scroll = (*strip).scroll_snapshot();
            require(!scroll.horizontal.visible && !scroll.vertical.visible,
                    ("the command strip shows no scroll bar at " + name).c_str());
            require(scroll.position == Point{},
                    ("the command strip is not scrolled at " + name).c_str());
            const Rect outer = (*strip).absolute_bounds();
            for (const Control::Ptr& child : (*strip).children()) {
                if (!(*child).effectively_visible()) continue;
                const Rect placed = (*child).absolute_bounds();
                const bool inside = placed.x + 0.5 >= outer.x && placed.y + 0.5 >= outer.y &&
                                    placed.x + placed.width <= outer.x + outer.width + 0.5 &&
                                    placed.y + placed.height <= outer.y + outer.height + 0.5;
                require(inside, (std::string((*child).stable_id().value()) +
                                 " lies inside the command strip at " + name).c_str());
            }
        }
    }
    (*strip).layout_direction = LayoutDirection::inherit;
    window.set_text_scale(1.0);
    window.perform_layout();
}

} // namespace

void test_command_strip_fits_without_scrolling() {
    for (const test_support::GalleryProgramTable& shown : test_support::gallery_programs()) {
        check_command_strip(shown.program);
    }
}

} // namespace gallery_pages_tests
