// A scroll container's bars are its overlay (Control::paints_overlay): drawn
// after, and above, every descendant, within the container's own clip, and
// hit before them. Held for the class, over containers and contents of
// several kinds (a ScrollableControl, a Panel in the backplane over a
// control in the control plane, a nested section, one axis and both), at scales 1
// and 2:
// - a child that covers a bar's strip never hides the bar, and a point on
//   the bar hits the container, not the child;
// - autohide showing or hiding its bars damages only their strips, and the
//   frame painted from that damage alone equals a whole repaint;
// - a scroll copy under shown bars leaves no copy of them behind: after
//   every copied step the raster equals a whole repaint.
// Each holds a negative control that the same check fails on: a container
// that paints the same bars beneath its children (paints_overlay false, the
// order before the bars were an overlay), a mark of the whole container,
// and a copied frame painted without the bars' bands.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/scrollable_control.hpp"
#include "gui_forms/scheduler/types/scheduler_types.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"
#include "skia_raster.hpp"

#include <stxlib/optional.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace gui_forms;
using gui_forms::render::SkiaRaster;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

constexpr Size window_size{280.0, 220.0};
constexpr Rect scroller_bounds{20.0, 30.0, 200.0, 150.0};
// The bars' thickness (ScrollableControl's default).
constexpr double bar_thickness = 16.0;
// How far inside the viewport's edge autohide's bars and their ink reach
// (ScrollableControl::scroll_bar_reach): the strips a show or hide repaints.
constexpr double strip_reach = 2.0 * bar_thickness;

// The order before the bars were an overlay: the same bars, recorded after
// the container's own paint and beneath its children, and no hit before
// them. The negative control of every check below.
class UnderlaidScroller final : public ScrollableControl {
public:
    explicit UnderlaidScroller(StableId stable_id) : ScrollableControl(std::move(stable_id)) {}
    [[nodiscard]] bool paints_overlay() const noexcept override { return false; }
    [[nodiscard]] std::size_t overlay_hit_rectangles(
        std::span<Rect, maximum_overlay_hit_rectangles>) const noexcept override {
        return 0U;
    }
};

// A section of the content in the control plane, painting an opaque fill
// over its whole box.
class Section final : public Control {
public:
    Section(StableId stable_id, Color fill) : Control(std::move(stable_id)), fill_(fill) {}
    void on_paint(Painter& painter, Rect) override { painter.fill_rect(client_rectangle(), fill_); }

private:
    Color fill_;
};

enum class ContainerKind : std::uint8_t {
    // A ScrollableControl with a Panel section filling its width.
    scrollable,
    // A Panel (the backplane) with a Section (the control plane).
    panel_over_section,
    // A ScrollableControl whose section holds a second, full-width one.
    nested,
    // The order before the overlay (UnderlaidScroller).
    underlaid,
};

struct Scene final {
    std::shared_ptr<Panel> root;
    std::shared_ptr<ScrollableControl> scroller;
};

std::string kind_name(ContainerKind kind) {
    switch (kind) {
    case ContainerKind::scrollable:
        return "scrollable";
    case ContainerKind::panel_over_section:
        return "panel over section";
    case ContainerKind::nested:
        return "nested";
    case ContainerKind::underlaid:
        return "underlaid (negative control)";
    default:
        return "unknown";
    }
}

// An autohide container (auto_scroll on, has_scrollbars off) whose content
// overflows its height, and its width when `both_axes`; its sections fill
// the content's width, so their ground covers the bars' strips.
Scene make_scene(ContainerKind kind, bool both_axes) {
    Scene scene{};
    scene.root = make_control<Panel>(StableId("overlay.root"));
    // An opaque ground whose paint does not depend on its size: what a
    // scroll copy needs beneath the viewport.
    (*scene.root).set_background(Color::rgba(240, 240, 240));
    if (kind == ContainerKind::panel_over_section) {
        scene.scroller = make_control<Panel>(StableId("overlay.scroller"));
    } else if (kind == ContainerKind::underlaid) {
        scene.scroller = make_control<UnderlaidScroller>(StableId("overlay.scroller"));
    } else {
        scene.scroller = make_control<ScrollableControl>(StableId("overlay.scroller"));
    }
    (*scene.scroller).auto_scroll = true;
    (*scene.scroller).has_scrollbars = false;
    (*scene.scroller).set_requested_bounds(scroller_bounds);
    const double content_width = both_axes ? 480.0 : scroller_bounds.width;
    const Rect section{0.0, 0.0, content_width, 600.0};
    if (kind == ContainerKind::panel_over_section) {
        const std::shared_ptr<Section> fill =
            make_control<Section>(StableId("overlay.section"), Color::rgba(200, 40, 60));
        (*fill).set_requested_bounds(section);
        (*scene.scroller).add_child(fill);
    } else if (kind == ContainerKind::nested) {
        const std::shared_ptr<Panel> outer = make_control<Panel>(StableId("overlay.section"));
        (*outer).set_background(Color::rgba(30, 90, 160));
        (*outer).set_requested_bounds(section);
        const std::shared_ptr<Panel> inner = make_control<Panel>(StableId("overlay.inner"));
        (*inner).set_background(Color::rgba(200, 40, 60));
        (*inner).set_requested_bounds(Rect{0.0, 0.0, content_width, 600.0});
        (*outer).add_child(inner);
        (*scene.scroller).add_child(outer);
    } else {
        const std::shared_ptr<Panel> panel = make_control<Panel>(StableId("overlay.section"));
        (*panel).set_background(Color::rgba(200, 40, 60));
        (*panel).set_requested_bounds(section);
        (*scene.scroller).add_child(panel);
    }
    // Stripes, so that content a scroll moves differs row by row.
    for (int stripe = 0; stripe < 12; ++stripe) {
        const std::shared_ptr<Panel> band =
            make_control<Panel>(StableId("overlay.stripe." + std::to_string(stripe)));
        (*band).set_background(Color::rgba(static_cast<std::uint8_t>(20 * stripe), 160, 90));
        (*band).set_requested_bounds(Rect{8.0, 20.0 + 48.0 * stripe, 60.0, 14.0});
        (*scene.scroller).add_child(band);
    }
    (*scene.root).add_child(scene.scroller);
    return scene;
}

std::vector<std::uint32_t> pixels_of(const SkiaRaster& raster) {
    const std::uint32_t width = raster.pixel_width();
    const std::uint32_t height = raster.pixel_height();
    const std::uint8_t* const source = static_cast<const std::uint8_t*>(raster.pixels());
    require(source != nullptr && width != 0U && height != 0U, "the raster has pixels");
    std::vector<std::uint32_t> pixels(static_cast<std::size_t>(width) * height);
    for (std::uint32_t row = 0U; row < height; ++row) {
        std::memcpy(&pixels[static_cast<std::size_t>(row) * width], source + row * raster.row_bytes(),
                    static_cast<std::size_t>(width) * 4U);
    }
    return pixels;
}

// The pixel at window point `point` (logical) in `pixels` of a raster at
// `scale`.
std::uint32_t pixel_at(const std::vector<std::uint32_t>& pixels, std::uint32_t width, double scale, Point point) {
    const std::size_t x = static_cast<std::size_t>(point.x * scale);
    const std::size_t y = static_cast<std::size_t>(point.y * scale);
    const std::size_t index = y * width + x;
    require(index < pixels.size(), "the probe lies inside the raster");
    return pixels[index];
}

// Paints `damage` into `raster`, the copies applied first, as a host does.
void paint_frame(SkiaRaster& raster, Window& window, const DamageRegion& damage,
                 const std::vector<ScrollCopy>& copies) {
    if (damage.empty() && copies.empty()) return;
    require(raster.synchronize_images(window.image_resources()), "the images synchronize");
    raster.begin_frame(damage);
    for (const ScrollCopy& copy : copies) {
        require(raster.scroll_copy(copy.clip, copy.offset), "the raster applies the copy");
    }
    if (!damage.empty()) {
        require(window.paint(raster, damage.rectangles()).present(), "the window paints");
    }
    raster.end_frame();
}

DamageRegion whole_window() {
    DamageRegion damage;
    damage.add({0.0, 0.0, window_size.width, window_size.height});
    return damage;
}

std::vector<std::uint32_t> reference_pixels(Window& window, double scale) {
    SkiaRaster reference;
    require(reference.resize(window_size, scale), "the reference raster is allocated");
    paint_frame(reference, window, whole_window(), std::vector<ScrollCopy>{});
    return pixels_of(reference);
}

std::size_t differing_pixels(const std::vector<std::uint32_t>& left, const std::vector<std::uint32_t>& right,
                             std::uint32_t width, bool report) {
    require(left.size() == right.size(), "the rasters differ in extent");
    std::size_t differing = 0U;
    for (std::size_t index = 0U; index < left.size(); ++index) {
        if (left[index] == right[index]) continue;
        if (report && differing < 8U) {
            std::cerr << "  pixel (" << index % width << ", " << index / width << "): " << std::hex << left[index]
                      << " != " << right[index] << std::dec << "\n";
        }
        ++differing;
    }
    return differing;
}

// Hides autohide's bars: the window is polled at each wake it arms, on
// time, until their check passes its delay (a bounded number of checks).
void hide_bars(Window& window, const ScrollableControl& scroller) {
    for (int check = 0; check < 1000 && scroller.scroll_bars_revealed(); ++check) {
        const stxlib::Optional<FrameTime> wake = window.next_wake();
        const FrameTime* const armed = wake.value();
        require(armed != nullptr, "autohide's shown bars keep a wake armed");
        static_cast<void>(window.poll_frame_schedule(*armed));
    }
}

// The window points at the middle of each thumb shown.
std::vector<Point> thumb_centres(const ScrollableControl& scroller) {
    const ScrollableControl::Parts parts = scroller.parts();
    std::vector<Point> centres;
    const Rect thumbs[] = {parts.vertical_thumb.bounds, parts.horizontal_thumb.bounds};
    for (const Rect thumb : thumbs) {
        if (thumb.empty()) continue;
        centres.push_back(Point{scroller_bounds.x + thumb.x + thumb.width * 0.5,
                                scroller_bounds.y + thumb.y + thumb.height * 0.5});
    }
    return centres;
}

// The strips a show or hide may damage, in window coordinates: the
// vertical bar's, and the horizontal bar's when that axis scrolls; each
// reaches strip_reach inside the viewport's edge, which autohide's bars
// leave the whole container.
std::vector<Rect> bar_strips(bool both_axes) {
    std::vector<Rect> strips{};
    strips.push_back(Rect{scroller_bounds.right() - strip_reach, scroller_bounds.y, strip_reach, scroller_bounds.height});
    if (both_axes) {
        strips.push_back(Rect{scroller_bounds.x, scroller_bounds.bottom() - strip_reach, scroller_bounds.width, strip_reach});
    }
    return strips;
}

// `rectangles` moved by `offset`.
std::vector<Rect> moved_by(const std::vector<Rect>& rectangles, Point offset) {
    std::vector<Rect> moved{};
    for (const Rect rectangle : rectangles) {
        moved.push_back(Rect{rectangle.x + offset.x, rectangle.y + offset.y, rectangle.width, rectangle.height});
    }
    return moved;
}

// The logical pixels of the window (their centres) that `damage` covers
// and none of `allowed` does.
std::size_t damaged_outside(const DamageRegion& damage, const std::vector<Rect>& allowed) {
    std::size_t outside = 0U;
    for (int y = 0; y < static_cast<int>(window_size.height); ++y) {
        for (int x = 0; x < static_cast<int>(window_size.width); ++x) {
            const Point centre{x + 0.5, y + 0.5};
            bool damaged = false;
            for (const Rect rectangle : damage.rectangles()) {
                if (rectangle.contains(centre)) damaged = true;
            }
            if (!damaged) continue;
            bool permitted = false;
            for (const Rect rectangle : allowed) {
                if (rectangle.contains(centre)) permitted = true;
            }
            if (!permitted) ++outside;
        }
    }
    return outside;
}

struct CaseName final {
    std::string text;
};

CaseName case_name(ContainerKind kind, bool both_axes, double scale) {
    const CaseName name{kind_name(kind) + (both_axes ? ", both axes" : ", vertical") + ", scale " +
                        std::to_string(scale)};
    return name;
}

// A covering child never hides a bar, and a point on a bar hits the
// container. With the bars hidden the same points show and hit the child:
// the probe lies on the child's ground. The underlaid container shows the
// child there with its bars shown too: the check catches the wrong order.
void check_covering_child(ContainerKind kind, bool both_axes, double scale) {
    const CaseName name = case_name(kind, both_axes, scale);
    Scene scene = make_scene(kind, both_axes);
    Window window(scene.root, window_size);
    window.set_scale(scale);
    window.perform_layout();
    // A scroll shows the bars.
    require((*scene.scroller).scroll_by(Point{both_axes ? 12.0 : 0.0, 24.0}), name.text + ": the content scrolls");
    window.perform_layout();
    require((*scene.scroller).scroll_bars_revealed(), name.text + ": a scroll shows autohide's bars");
    const std::vector<Point> probes = thumb_centres(*scene.scroller);
    require(probes.size() == (both_axes ? 2U : 1U), name.text + ": each scrolling axis shows a thumb");
    const std::vector<std::uint32_t> shown = reference_pixels(window, scale);
    std::vector<Control::Ptr> shown_hits;
    for (const Point probe : probes) shown_hits.push_back(window.hit_test(probe));
    hide_bars(window, *scene.scroller);
    window.perform_layout();
    require(!(*scene.scroller).scroll_bars_revealed(), name.text + ": the bars hide after their delay");
    const std::vector<std::uint32_t> hidden = reference_pixels(window, scale);
    const std::uint32_t width = static_cast<std::uint32_t>(window_size.width * scale);
    for (std::size_t index = 0U; index < probes.size(); ++index) {
        const Point probe = probes[index];
        // With the bars hidden the probe lies on content: a child (the
        // covering section, or a stripe over it) takes it.
        const Control::Ptr hidden_hit = window.hit_test(probe);
        require(hidden_hit != nullptr && hidden_hit != scene.scroller,
                name.text + ": with the bars hidden the probe hits a child");
        const bool bar_seen = pixel_at(shown, width, scale, probe) != pixel_at(hidden, width, scale, probe);
        const bool bar_hit = shown_hits[index] == scene.scroller;
        if (kind == ContainerKind::underlaid) {
            require(!bar_seen && !bar_hit && shown_hits[index] == hidden_hit,
                    name.text + ": beneath the child the bar is neither seen nor hit (the check's negative control)");
        } else {
            require(bar_seen, name.text + ": the child's ground must not hide the shown bar");
            require(bar_hit, name.text + ": a point on the shown bar must hit the container, not the child");
        }
    }
}

// The exposed band of a copy that moves its clip's content up by
// -offset.y: the rows at the clip's bottom it brought into view.
Rect exposed_band(const ScrollCopy& copy) {
    const double rows = -copy.offset.y;
    const Rect band{copy.clip.x, copy.clip.bottom() - rows, copy.clip.width, rows};
    return band;
}

// Autohide's show and hide damage only the bars' strips (with a scroll
// copy's band for the show), and the frame painted from that damage alone
// equals a whole repaint. A repaint of the whole container falls outside
// them: the check tells strips from the whole.
void check_show_and_hide_damage(bool both_axes, double scale) {
    const CaseName name = case_name(ContainerKind::scrollable, both_axes, scale);
    Scene scene = make_scene(ContainerKind::scrollable, both_axes);
    Window window(scene.root, window_size);
    window.set_scale(scale);
    window.set_scroll_copies_supported(true);
    window.perform_layout();
    SkiaRaster raster;
    require(raster.resize(window_size, scale), name.text + ": the raster is allocated");
    paint_frame(raster, window, whole_window(), std::vector<ScrollCopy>{});
    static_cast<void>(window.take_damage());
    std::vector<ScrollCopy> copies;
    window.take_scroll_copies(copies);
    const std::uint32_t width = raster.pixel_width();

    // The show: a copied scroll of 8 units down. Besides the strips, the
    // band the copy exposed, and the strips moved by the copy: the bars'
    // bands are repainted where the copy took what they drew, and damage
    // placed before the copy moves with the pixels it moves (once more).
    copies.clear();
    require((*scene.scroller).scroll_by(Point{0.0, 8.0}), name.text + ": the content scrolls");
    const DamageRegion shown = window.take_damage();
    window.take_scroll_copies(copies);
    require((*scene.scroller).scroll_bars_revealed(), name.text + ": the scroll shows the bars");
    require(copies.size() == 1U, name.text + ": the scroll is copied");
    std::vector<Rect> show_allowed = bar_strips(both_axes);
    const Point offset = copies[0].offset;
    const std::vector<Rect> moved = moved_by(bar_strips(both_axes), offset);
    const std::vector<Rect> moved_twice = moved_by(bar_strips(both_axes), Point{2.0 * offset.x, 2.0 * offset.y});
    show_allowed.insert(show_allowed.end(), moved.begin(), moved.end());
    show_allowed.insert(show_allowed.end(), moved_twice.begin(), moved_twice.end());
    show_allowed.push_back(exposed_band(copies[0]));
    const std::size_t shown_outside = damaged_outside(shown, show_allowed);
    require(shown_outside == 0U, name.text + ": showing the bars damages only their strips and the copy's band (" +
                                     std::to_string(shown_outside) + " pixels outside)");
    paint_frame(raster, window, shown, copies);
    require(differing_pixels(pixels_of(raster), reference_pixels(window, scale), width, true) == 0U,
            name.text + ": the frame that shows the bars equals a whole repaint");

    // The hide.
    copies.clear();
    hide_bars(window, *scene.scroller);
    const DamageRegion hidden = window.take_damage();
    window.take_scroll_copies(copies);
    require(!(*scene.scroller).scroll_bars_revealed(), name.text + ": the bars hide after their delay");
    const std::size_t hidden_outside = damaged_outside(hidden, bar_strips(both_axes));
    require(!hidden.empty() && hidden_outside == 0U,
            name.text + ": hiding the bars damages their strips alone (" + std::to_string(hidden_outside) +
                " pixels outside)");
    paint_frame(raster, window, hidden, copies);
    require(differing_pixels(pixels_of(raster), reference_pixels(window, scale), width, true) == 0U,
            name.text + ": the frame that hides the bars equals a whole repaint");

    // The negative control: the whole container repainted, as the show and
    // hide once did, lies outside the strips.
    (*scene.scroller).invalidate(Rect{0.0, 0.0, scroller_bounds.width, scroller_bounds.height});
    const DamageRegion whole = window.take_damage();
    require(damaged_outside(whole, show_allowed) > 0U,
            name.text + ": a repaint of the whole container must fall outside the strips (the check's negative control)");
}

// Copied scroll steps under shown bars: after each the raster equals a
// whole repaint. Painting a copied frame's exposed band alone, without the
// bars' bands the container marked, leaves the copy of the bars behind.
void check_no_bar_ghost(bool both_axes, double scale) {
    const CaseName name = case_name(ContainerKind::scrollable, both_axes, scale);
    Scene scene = make_scene(ContainerKind::scrollable, both_axes);
    Window window(scene.root, window_size);
    window.set_scale(scale);
    window.set_scroll_copies_supported(true);
    window.perform_layout();
    require((*scene.scroller).scroll_by(Point{both_axes ? 16.0 : 0.0, 16.0}), name.text + ": the content scrolls");
    window.perform_layout();
    SkiaRaster raster;
    require(raster.resize(window_size, scale), name.text + ": the raster is allocated");
    paint_frame(raster, window, whole_window(), std::vector<ScrollCopy>{});
    static_cast<void>(window.take_damage());
    std::vector<ScrollCopy> copies;
    window.take_scroll_copies(copies);
    const std::uint32_t width = raster.pixel_width();

    // The negative control, on a raster of its own: one copied step painted
    // in its exposed band alone.
    {
        SkiaRaster partial;
        require(partial.resize(window_size, scale), name.text + ": the partial raster is allocated");
        paint_frame(partial, window, whole_window(), std::vector<ScrollCopy>{});
        copies.clear();
        require((*scene.scroller).scroll_by(Point{0.0, 24.0}), name.text + ": the content scrolls");
        static_cast<void>(window.take_damage());
        window.take_scroll_copies(copies);
        require(copies.size() == 1U && copies[0].offset.y < 0.0, name.text + ": the step is copied");
        DamageRegion band;
        band.add(exposed_band(copies[0]));
        paint_frame(partial, window, band, copies);
        require(differing_pixels(pixels_of(partial), reference_pixels(window, scale), width, false) > 0U,
                name.text + ": a copy painted without the bars' bands leaves them behind (the check's negative control)");
        // Back where the main raster stands.
        copies.clear();
        require((*scene.scroller).scroll_by(Point{0.0, -24.0}), name.text + ": the content scrolls back");
        static_cast<void>(window.take_damage());
        window.take_scroll_copies(copies);
        paint_frame(raster, window, whole_window(), std::vector<ScrollCopy>{});
    }

    const Point steps[] = {{0.0, 8.0}, {0.0, 8.0}, {0.0, 24.0}, {0.0, -8.0}, {0.0, 0.5}, {0.0, -16.0}};
    std::size_t step_index = 0U;
    for (const Point step : steps) {
        copies.clear();
        require((*scene.scroller).scroll_by(step), name.text + ": the content scrolls");
        window.perform_layout();
        const DamageRegion damage = window.take_damage();
        window.take_scroll_copies(copies);
        require((*scene.scroller).scroll_bars_revealed(), name.text + ": the bars stay shown while it scrolls");
        paint_frame(raster, window, damage, copies);
        const std::size_t differing =
            differing_pixels(pixels_of(raster), reference_pixels(window, scale), width, true);
        require(differing == 0U, name.text + ", step " + std::to_string(step_index) + ": " +
                                     std::to_string(differing) + " pixels differ from a whole repaint after a copied scroll");
        ++step_index;
    }
}

} // namespace

int main() {
    try {
        const double scales[] = {1.0, 2.0};
        const ContainerKind kinds[] = {ContainerKind::scrollable, ContainerKind::panel_over_section,
                                       ContainerKind::nested, ContainerKind::underlaid};
        const bool axes[] = {false, true};
        for (const double scale : scales) {
            for (const bool both_axes : axes) {
                for (const ContainerKind kind : kinds) {
                    check_covering_child(kind, both_axes, scale);
                }
                check_show_and_hide_damage(both_axes, scale);
                check_no_bar_ghost(both_axes, scale);
            }
        }
    } catch (const std::exception& error) {
        std::cerr << "scroll bar overlay failure: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "scroll bar overlay tests passed\n";
    return EXIT_SUCCESS;
}
