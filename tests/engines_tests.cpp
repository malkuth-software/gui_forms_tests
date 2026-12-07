// The three engines (structure refactor E-3): take_damage prepares the
// frame (settle, resolve, layout, describe, collect) and returns an exact
// region; paint draws only.
// - One paint mark: the control's routine runs once, in take_damage; the
//   region taken is the control's drawing, inside its bounds, and nothing
//   else; the paint that follows runs no routine.
// - A mark that changes nothing drawn: the routine runs and no region is
//   collected.
// - A new committed size owes a description with no mark.
// - Not shown: a hidden control's mark is deferred, its routine not run;
//   shown again, it is described. A child outside its parent's viewport
//   likewise, until it is moved back inside.
// - A mark a routine makes waits for the next frame.
// - A routine that throws leaves the control's description and its bit.
// - A self-marking control is described once a frame; a presentation
//   owed by a control not shown is deferred (the E-3 fixes).
// - A hole the walk finds (a wrong shown bit) is counted and repaired.
// - A localized mark's region is its rectangle (the E-3 fix); with a whole
//   mark beside it, the extent.
// - resolve_owed is owed at the settle of a style mark and taken by the
//   frame (E-5).
// - The draw walk only replays (E-4): a paint prepares the frame itself, and
//   a paint with nothing owed runs no routine.
// - A subtree that leaves the screen and comes back damages its place,
//   whatever route it took: an overlay closed and opened again, a child
//   removed and added again, a control hidden and shown. Its descriptions
//   are equal to the chunks it kept, so collect alone adds nothing (the
//   ribbon's File menu opened a second time and did not show).

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/tracker/segment/segment.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"
#include "gui_forms/basic_controls.hpp"
#include "support/command_log_painter.hpp"
#include "support/fake_framebuffer.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <stxlib/optional.hpp>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {
using namespace gui_forms;
using detail::tracker::FrameBit;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_engines_tests: " << message << '\n';
    std::exit(1);
}

// Fills a 10 x 10 square at (2, 2) in its colour and two 4 x 4 dots at (20, 20)
// and (30, 20) in theirs; counts its routine's
// runs; can mark itself, or throw, from its routine.
class Square final : public Control {
public:
    explicit Square(StableId id) : Control(std::move(id)) {}
    void on_paint(Painter& painter, Rect /*local_damage*/) override {
        ++runs;
        if (throws) throw std::runtime_error("square routine threw");
        painter.fill_rect(Rect{2.0, 2.0, 10.0, 10.0}, colour);
        painter.fill_rect(Rect{20.0, 20.0, 4.0, 4.0}, dots[0]);
        painter.fill_rect(Rect{30.0, 20.0, 4.0, 4.0}, dots[1]);
        if (marks_itself) {
            marks_itself = false;
            invalidate(Dirty::paint);
        }
    }
    void set_colour(Color value) {
        colour = value;
        invalidate(Dirty::paint);
    }
    // A dot's colour, marked by its rectangle alone (invalidate(Rect)).
    void set_dot(std::size_t dot, Color value) {
        dots[dot] = value;
        invalidate(Rect{20.0 + 10.0 * static_cast<double>(dot), 20.0, 4.0, 4.0});
    }
    Color colour{20, 40, 60, 255};
    std::array<Color, 2> dots{{Color{1, 1, 1, 255}, Color{2, 2, 2, 255}}};
    std::uint64_t runs{};
    bool marks_itself{};
    bool throws{};
};

struct Scene final {
    std::shared_ptr<Panel> root;
    std::shared_ptr<Panel> holder;
    std::shared_ptr<Square> square;
    std::unique_ptr<Window> window;
};

Scene make_scene() {
    Scene scene;
    scene.root = make_control<Panel>(StableId("engines.root"));
    (*scene.root).set_requested_bounds(Rect{0.0, 0.0, 300.0, 200.0});
    scene.holder = make_control<Panel>(StableId("engines.holder"));
    (*scene.holder).set_requested_bounds(Rect{100.0, 50.0, 100.0, 100.0});
    scene.square = make_control<Square>(StableId("engines.square"));
    (*scene.square).set_requested_bounds(Rect{10.0, 10.0, 40.0, 40.0});
    (*scene.holder).add_child(scene.square);
    (*scene.root).add_child(scene.holder);
    scene.window = std::make_unique<Window>(scene.root, Size{300.0, 200.0});
    // Settled: everything described and painted once.
    static_cast<void>((*scene.window).take_damage());
    gui_forms::test_support::CommandLogPainter painter{};
    static_cast<void>((*scene.window).paint(painter, Rect{0.0, 0.0, 300.0, 200.0}));
    return scene;
}

void test_one_mark() {
    Scene scene = make_scene();
    Square& square = *scene.square;
    const std::uint64_t before = square.runs;
    square.set_colour(Color{200, 0, 0, 255});
    const DamageRegion region = (*scene.window).take_damage();
    require(square.runs == before + 1U, "one mark runs the routine once, in take_damage");
    const FrameEngineCounts counts = (*scene.window).frame_engine_counts();
    require(counts.visited == 1U && counts.described == 1U && counts.presented == 0U,
            "the describe engine visits and describes the one marked control and no other");
    // The square is at (110, 60) in the window; it draws from (2, 2) to
    // (34, 24): the square and its two dots.
    const Rect bounds = region.bounds();
    require(!bounds.empty() && Rect{112.0, 62.0, 32.0, 22.0} == Rect::intersection(bounds, Rect{0.0, 0.0, 300.0, 200.0}),
            "the region taken is what the control draws");
    gui_forms::test_support::CommandLogPainter painter{};
    static_cast<void>((*scene.window).paint(painter, bounds));
    require(square.runs == before + 1U, "the paint runs no routine");
}

void test_equal_description_collects_nothing() {
    Scene scene = make_scene();
    Square& square = *scene.square;
    const std::uint64_t before = square.runs;
    square.invalidate(Dirty::paint);
    const DamageRegion region = (*scene.window).take_damage();
    require(square.runs == before + 1U, "the mark runs the routine");
    require(region.empty(), "a description that draws the same collects nothing");
}

void test_size_change_describes() {
    Scene scene = make_scene();
    Square& square = *scene.square;
    const std::uint64_t before = square.runs;
    square.set_requested_bounds(Rect{10.0, 10.0, 50.0, 40.0});
    static_cast<void>((*scene.window).take_damage());
    require(square.runs == before + 1U, "a new committed size owes a description");
}

void test_not_shown_is_deferred() {
    Scene scene = make_scene();
    Square& square = *scene.square;
    const std::uint64_t before = square.runs;
    (*scene.holder).visible = false;
    static_cast<void>((*scene.window).take_damage());
    square.set_colour(Color{0, 200, 0, 255});
    static_cast<void>((*scene.window).take_damage());
    require(square.runs == before, "a hidden control's routine does not run");
    require((*scene.window).segment().frame_bit(square.surface_slot(), FrameBit::describe_deferred),
            "its description is deferred");
    (*scene.holder).visible = true;
    static_cast<void>((*scene.window).take_damage());
    require(square.runs == before + 1U, "shown again, it is described");

    // The holder clips: a panel's default contain (VA decision 4) would
    // scale the moved square into view.
    (*scene.holder).viewport_fit = ViewportFit{OverflowAnswer::clip};
    static_cast<void>((*scene.window).take_damage());
    const std::uint64_t again = square.runs;
    square.set_requested_bounds(Rect{150.0, 10.0, 40.0, 40.0});
    static_cast<void>((*scene.window).take_damage());
    square.set_colour(Color{0, 0, 200, 255});
    static_cast<void>((*scene.window).take_damage());
    require(square.runs == again, "a child outside its parent's viewport is not described");
    square.set_requested_bounds(Rect{10.0, 10.0, 40.0, 40.0});
    static_cast<void>((*scene.window).take_damage());
    require(square.runs == again + 1U, "moved back inside, it is described");
}

void test_routine_mark_waits() {
    Scene scene = make_scene();
    Square& square = *scene.square;
    const std::uint64_t before = square.runs;
    square.marks_itself = true;
    square.invalidate(Dirty::paint);
    static_cast<void>((*scene.window).take_damage());
    require(square.runs == before + 1U, "the routine runs once in a frame");
    require((*scene.window).segment().frame_bit(square.surface_slot(), FrameBit::describe_next),
            "the mark it made is owed to the next frame");
    static_cast<void>((*scene.window).take_damage());
    require(square.runs == before + 2U, "the next frame describes it");
}

void test_throwing_routine_keeps_its_bit() {
    Scene scene = make_scene();
    Square& square = *scene.square;
    square.throws = true;
    square.invalidate(Dirty::paint);
    bool thrown = false;
    try {
        static_cast<void>((*scene.window).take_damage());
    } catch (const std::runtime_error&) {
        thrown = true;
    }
    require(thrown, "the routine's exception leaves take_damage");
    require((*scene.window).segment().frame_bit(square.surface_slot(), FrameBit::describe_owed),
            "the description stays owed");
    require(square.display_chunk_info().present(), "the old description is kept");
    square.throws = false;
    static_cast<void>((*scene.window).take_damage());
    require(!(*scene.window).segment().frame_bit(square.surface_slot(), FrameBit::describe_owed),
            "described at the next frame");
}

// E-4: the draw walk only replays. A paint with no take_damage before it
// prepares the frame itself; a second paint runs no routine.
void test_walk_only_replays() {
    Scene scene = make_scene();
    Square& square = *scene.square;
    const std::uint64_t before = square.runs;
    square.set_colour(Color{90, 90, 90, 255});
    gui_forms::test_support::CommandLogPainter painter{};
    static_cast<void>((*scene.window).paint(painter, Rect{0.0, 0.0, 300.0, 200.0}));
    require(square.runs == before + 1U, "a paint prepares the frame: the routine runs once");
    gui_forms::test_support::CommandLogPainter again{};
    static_cast<void>((*scene.window).paint(again, Rect{0.0, 0.0, 300.0, 200.0}));
    require(square.runs == before + 1U, "a paint with nothing owed runs no routine");
}

// E-3 fix 1: a routine that marks its own control is described once a
// host frame (take_damage, then paint), however often the frame is
// prepared, and a capture between frames does not describe it again.
void test_self_mark_once_a_frame() {
    Scene scene = make_scene();
    Square& square = *scene.square;
    ::test_support::FakeRaster raster{};
    (*scene.window).set_framebuffer_painter(&raster);
    // The first description marks itself, so that every frame of the loop
    // owes one.
    square.marks_itself = true;
    square.invalidate(Dirty::paint);
    static_cast<void>((*scene.window).take_damage());
    for (int frame = 0; frame < 4; ++frame) {
        square.marks_itself = true;
        const std::uint64_t before = square.runs;
        static_cast<void>((*scene.window).take_damage());
        gui_forms::test_support::CommandLogPainter painter{};
        static_cast<void>((*scene.window).paint(painter, Rect{0.0, 0.0, 300.0, 200.0}));
        require(square.runs == before + 1U, "a self-marking control is described once a frame");
        if (frame == 1) {
            const std::uint64_t at_capture = square.runs;
            static_cast<void>((*scene.window).capture_window(WindowCaptureOptions{}));
            require(square.runs == at_capture, "a capture between frames does not describe it again");
        }
    }
    (*scene.window).set_framebuffer_painter(nullptr);
}

// E-3 fix 2: a presentation owed by a control that is not shown is
// deferred as a description: a check box whose disabled look was remembered is
// disabled while out of view, and moved back into view it is described,
// not shown with its old chunk.
void test_hidden_presentation_is_deferred() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("deferred.root"));
    (*root).set_requested_bounds(Rect{0.0, 0.0, 300.0, 200.0});
    std::shared_ptr<Panel> holder = make_control<Panel>(StableId("deferred.holder"));
    (*holder).set_requested_bounds(Rect{0.0, 0.0, 200.0, 100.0});
    std::shared_ptr<CheckBox> button = make_control<CheckBox>(StableId("deferred.check"));
    (*button).set_requested_bounds(Rect{10.0, 10.0, 80.0, 24.0});
    (*holder).add_child(button);
    (*root).add_child(holder);
    Window window(root, Size{300.0, 200.0});
    static_cast<void>(window.take_damage());
    // Seen disabled and enabled: both looks remembered.
    (*holder).enabled = false;
    static_cast<void>(window.take_damage());
    (*holder).enabled = true;
    static_cast<void>(window.take_damage());
    (*button).set_requested_bounds(Rect{250.0, 10.0, 80.0, 24.0});
    static_cast<void>(window.take_damage());
    (*holder).enabled = false;
    static_cast<void>(window.take_damage());
    require(!window.segment().frame_bit((*button).surface_slot(), FrameBit::present_owed),
            "the presentation was taken");
    const stxlib::Optional<DisplayChunkInfo> before = (*button).display_chunk_info();
    const std::uint64_t generation = (*before.value()).generation;
    (*button).set_requested_bounds(Rect{10.0, 10.0, 80.0, 24.0});
    static_cast<void>(window.take_damage());
    const stxlib::Optional<DisplayChunkInfo> after = (*button).display_chunk_info();
    require((*after.value()).generation != generation,
            "back in view, the control is described, not shown with its old chunk");
}

// E-4 fix: a hole the draw walk finds is counted and repaired at the next
// frame. The square's out_of_view bit is set by hand while it is in view;
// its mark is deferred by the engine, the walk reaches it with its
// description owed, counts it, and the next frame describes it.
// Under published checking a hole fails fast by design
// (surface_root.frame_hole): the repair path is the default mode's.
void test_hole_is_counted_and_repaired() {
    if (gui_forms::detail::published_checking()) return;
    Scene scene = make_scene();
    Square& square = *scene.square;
    const std::uint64_t holes = (*scene.window).frame_holes();
    detail::tracker::Segment& segment = const_cast<detail::tracker::Segment&>((*scene.window).segment());
    segment.set_shown_bit(square.surface_slot(), detail::tracker::ShownBit::out_of_view, true);
    const std::uint64_t before = square.runs;
    square.set_colour(Color{10, 200, 10, 255});
    static_cast<void>((*scene.window).take_damage());
    require(square.runs == before, "the wrong bit defers the description");
    gui_forms::test_support::CommandLogPainter painter{};
    static_cast<void>((*scene.window).paint(painter, Rect{0.0, 0.0, 300.0, 200.0}));
    require((*scene.window).frame_holes() == holes + 1U, "the walk counts the hole");
    static_cast<void>((*scene.window).take_damage());
    require(square.runs == before + 1U, "the next frame describes it");
    require(!(*scene.window).segment().shown_bit(square.surface_slot(), detail::tracker::ShownBit::out_of_view),
            "its shown bit is written again from its inputs");
}

// E-5: resolve_owed's life. A style mark (an ancestor's back colour) owes
// the control its resolution at the settle; the frame takes it.
void test_resolve_owed_life() {
    Scene scene = make_scene();
    Square& square = *scene.square;
    (*scene.holder).back_color = stxlib::Optional<Color>::of(Color{1, 2, 3, 255});
    (*scene.window).perform_layout();
    require((*scene.window).segment().frame_bit(square.surface_slot(), FrameBit::resolve_owed),
            "a style mark owes the resolution at the settle");
    static_cast<void>((*scene.window).take_damage());
    require(!(*scene.window).segment().frame_bit(square.surface_slot(), FrameBit::resolve_owed),
            "the frame takes it");
}

// E-3 fix: a localized mark's region is its rectangle, not the extent. The
// square is at (110, 60): its dots at (130, 80) and (140, 80), 4 x 4.
void test_localized_marks_keep_their_rectangles() {
    Scene scene = make_scene();
    Square& square = *scene.square;
    square.set_dot(0U, Color{200, 10, 10, 255});
    const DamageRegion one = (*scene.window).take_damage();
    require(one.bounds() == Rect{130.0, 80.0, 4.0, 4.0}, "a localized mark's region is its rectangle");
    square.set_dot(0U, Color{10, 200, 10, 255});
    square.set_dot(1U, Color{10, 10, 200, 255});
    const DamageRegion two = (*scene.window).take_damage();
    require(two.rectangles().size() == 2U && two.bounds() == Rect{130.0, 80.0, 14.0, 4.0},
            "two localized marks give both rectangles");
    square.set_dot(0U, Color{90, 90, 10, 255});
    square.set_colour(Color{90, 10, 90, 255});
    const DamageRegion both = (*scene.window).take_damage();
    require(both.bounds().contains(Rect{112.0, 62.0, 10.0, 10.0}) &&
                both.bounds().contains(Rect{140.0, 80.0, 4.0, 4.0}),
            "a localized and a whole mark give the extent");
}

// A control drawing 3 past its bounds (its visual outsets): a localized
// mark at its edge reaches them, since invalidate(Rect) is clamped to the
// client rectangle and could not name them.
class OutsetSquare final : public Control {
public:
    explicit OutsetSquare(StableId id) : Control(std::move(id)) {}
    [[nodiscard]] Insets visual_outsets() const noexcept override { return Insets{3.0, 3.0, 3.0, 3.0}; }
    void on_paint(Painter& painter, Rect /*local_damage*/) override {
        // The corner fills exactly the mark grown by the outsets, and the
        // body keeps its colour: a corner reaching past the mark, or a body
        // in the corner's colour, would change outside what the mark names
        // (published checking's localized-claim check).
        painter.fill_rect(Rect{-3.0, -3.0, 7.0, 7.0}, colour);
        painter.fill_rect(Rect{10.0, 10.0, 4.0, 4.0}, body);
    }
    void set_corner(Color value) {
        colour = value;
        invalidate(Rect{0.0, 0.0, 4.0, 4.0});
    }
    Color colour{20, 40, 60, 255};
    Color body{60, 40, 20, 255};
};

void test_edge_mark_reaches_the_outsets() {
    Scene scene = make_scene();
    const std::shared_ptr<OutsetSquare> edge = make_control<OutsetSquare>(StableId("engines.edge"));
    (*edge).set_requested_bounds(Rect{60.0, 10.0, 20.0, 20.0});
    (*scene.holder).add_child(edge);
    (*scene.window).perform_layout();
    static_cast<void>((*scene.window).take_damage());
    (*edge).set_corner(Color{200, 10, 10, 255});
    const DamageRegion damage = (*scene.window).take_damage();
    require(damage.bounds().contains(Rect{157.0, 57.0, 7.0, 7.0}),
            "a localized mark at the client edge reaches the visual outsets on that side");
    require(!damage.bounds().contains(Rect{170.0, 70.0, 4.0, 4.0}), "and only the sides it touches");
}

// A subtree leaving the screen and coming back, by each route, damages the
// place it draws. The square draws at (112, 62) in the window when held at
// (100, 50); the overlay holds its own square at the same place.
void present_once(Scene& scene) {
    static_cast<void>((*scene.window).take_damage());
    gui_forms::test_support::CommandLogPainter painter{};
    static_cast<void>((*scene.window).paint(painter, Rect{0.0, 0.0, 300.0, 200.0}));
}

bool damages_square(Scene& scene) {
    const DamageRegion region = (*scene.window).take_damage();
    const Rect drawn{112.0, 62.0, 10.0, 10.0};
    for (const Rect& rectangle : region.rectangles()) {
        if (rectangle.contains(drawn)) return true;
    }
    return false;
}

void test_returning_subtree_damages_its_place() {
    Scene scene = make_scene();
    // Removed and added again.
    const Control::Ptr removed = (*scene.holder).remove_child((*scene.square).runtime_id());
    require(removed != nullptr, "the square is removed");
    present_once(scene);
    (*scene.holder).add_child(removed);
    require(damages_square(scene), "a child added again damages its place");
    present_once(scene);
    // Hidden and shown.
    (*scene.holder).visible = false;
    present_once(scene);
    (*scene.holder).visible = true;
    require(damages_square(scene), "a control shown again damages its place");
    present_once(scene);
    // An overlay closed and opened again (a menu opened a second time).
    (*scene.holder).visible = false;
    present_once(scene);
    const std::shared_ptr<Panel> overlay = make_control<Panel>(StableId("engines.overlay"));
    (*overlay).set_requested_bounds(Rect{100.0, 50.0, 100.0, 100.0});
    const std::shared_ptr<Square> menu = make_control<Square>(StableId("engines.menu"));
    (*menu).set_requested_bounds(Rect{10.0, 10.0, 40.0, 40.0});
    (*overlay).add_child(menu);
    OverlayToken first = (*scene.window).open_overlay(scene.root, overlay);
    require(first.connected(), "the overlay opens");
    require(damages_square(scene), "an overlay opened damages its place");
    present_once(scene);
    first.disconnect();
    present_once(scene);
    OverlayToken second = (*scene.window).open_overlay(scene.root, overlay);
    require(damages_square(scene), "an overlay opened again damages its place");
    present_once(scene);
    second.disconnect();
}

} // namespace

int main() {
    if (!detail::retained_presenting()) {
        std::cout << "gui_forms_engines_tests: skipped, the engines run with retained presenting\n";
        return EXIT_SUCCESS;
    }
    test_one_mark();
    test_equal_description_collects_nothing();
    test_size_change_describes();
    test_not_shown_is_deferred();
    test_routine_mark_waits();
    test_throwing_routine_keeps_its_bit();
    test_walk_only_replays();
    test_self_mark_once_a_frame();
    test_hidden_presentation_is_deferred();
    test_hole_is_counted_and_repaired();
    test_resolve_owed_life();
    test_localized_marks_keep_their_rectangles();
    test_edge_mark_reaches_the_outsets();
    test_returning_subtree_damages_its_place();
    std::cout << "gui_forms_engines_tests: all tests passed\n";
    return EXIT_SUCCESS;
}
