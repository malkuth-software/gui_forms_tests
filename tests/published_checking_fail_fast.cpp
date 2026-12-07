// Published checking's negative test (structure refactor S2-13): a test
// control answers paints_content differently after a segment has indexed it
// (its type constants were sampled at attach). With published checking on,
// the root's next read of that answer (paint_damage_bounds_of, at the
// settle of a paint mark) fails fast naming the control's type and the
// question. Run through cmake/expect_fail_fast.cmake:
//   plain    the answer changes, checking off: the root reads the sample
//            and the program ends normally ("published checking: ok");
//   shifted  the same with checking on: the fail-fast report, and never
//            "survived".
//   states   (stage B, SB-1) a panel whose anatomy_states answer changes on
//            every call, which no real type does, painted with checking on:
//            the first read of its published states in the paint pass
//            differs from a fresh answer and fails fast.
//   drawn    (stage C, SC-12) a panel whose declaration sets a drawn fact
//            on its first part and whose routine draws that part, keyed,
//            elsewhere, painted with checking on: the specification's entry
//            differs from the declaration and fails fast naming the part.
//   declared the same panel drawing the part where it declares: the program
//            ends normally ("published checking: ok").
//   astray   (SC fix) a panel that declares it paints its declared parts
//            (Control::paint_declared_parts) and sets no drawn fact draws
//            its first part, keyed, beside where it publishes it: fails
//            fast naming the part.
//   unkeyed  (SC fix) the same panel draws a part with no key: fails fast
//            naming the class.
//   outsets  (stage C, SC-1) a panel whose visual_outsets answer changes on
//            every call, painted with checking on: the first read of its
//            published outsets in the paint pass differs from a fresh
//            answer and fails fast.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/engine/part_painting/part_painting.hpp"
#include "gui_forms/tracker/segment/segment.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "support/clip_tracking_painter.hpp"

#include <cstdint>
#include <cstdio>
#include <memory>
#include <span>
#include <string_view>
#include <typeinfo>
#include <utility>

namespace {
using namespace gui_forms;

// A panel whose paints_content answer the test changes after it is indexed,
// which a real control type never does.
class ShiftingPanel final : public Panel {
public:
    explicit ShiftingPanel(StableId stable_id) : Panel(std::move(stable_id)) {}
    [[nodiscard]] bool paints_content() const noexcept override { return paints_; }
    void shift() noexcept { paints_ = !paints_; }

private:
    bool paints_{true};
};

// A panel whose states answer names a different custom state on every
// call: the sample taken at the settle is never what a later call answers
// (unless sixteen calls apart).
class RestlessPanel final : public Panel {
public:
    explicit RestlessPanel(StableId stable_id) : Panel(std::move(stable_id)) {}
    [[nodiscard]] AnatomyStateSet anatomy_states() const override {
        AnatomyStateSet states = Panel::anatomy_states();
        ++calls_;
        states.insert(CustomStateIndex{static_cast<std::uint8_t>(calls_ % maximum_custom_states)});
        return states;
    }

private:
    mutable std::uint64_t calls_{};
};

// A panel whose visual outsets grow on every call: the sample is never what
// a later call answers.
class SpreadingPanel final : public Panel {
public:
    explicit SpreadingPanel(StableId stable_id) : Panel(std::move(stable_id)) {}
    [[nodiscard]] Insets visual_outsets() const noexcept override {
        ++calls_;
        const double reach = static_cast<double>(calls_ % 8U);
        const Insets outsets{reach, reach, reach, reach};
        return outsets;
    }

private:
    mutable std::uint64_t calls_{};
};

// A panel whose first declared part is declared drawn at a rectangle of its
// own, with its control's states, and whose routine draws that part (keyed)
// there, or, when `astray`, beside it.
class DeclaringPanel final : public Panel {
public:
    DeclaringPanel(StableId stable_id, bool astray) : Panel(std::move(stable_id)), astray_(astray) {
        // The comparison's gate is the type constant alone.
        paint_declared_parts(typeid(DeclaringPanel));
    }

    void publish_part_geometry(std::span<PartGeometry> geometry) const override {
        Panel::publish_part_geometry(geometry);
        if (geometry.empty()) return;
        geometry[0].drawn.set(Rect{2.0, 2.0, 20.0, 10.0});
        geometry[0].drawn_states.set(anatomy_states());
    }

    void on_paint(Painter& painter, Rect) override {
        if (anatomy().parts.empty()) return;
        PartPaint part{};
        part.family = ControlVisualRole::panel;
        part.role = anatomy().parts[0].role;
        part.bounds = astray_ ? Rect{4.0, 2.0, 20.0, 10.0} : Rect{2.0, 2.0, 20.0, 10.0};
        part.states = anatomy_states();
        part.key.set(PartKey{anatomy().parts[0].name, {}, {}});
        paint_part(painter, *this, part);
    }

private:
    bool astray_{};
};

// A panel that declares it paints its declared parts and sets no drawn
// fact; its routine draws its first part keyed beside its published place
// (`keyed`) or with no key.
class PlainDeclaringPanel final : public Panel {
public:
    PlainDeclaringPanel(StableId stable_id, bool keyed) : Panel(std::move(stable_id)), keyed_(keyed) {
        paint_declared_parts(typeid(PlainDeclaringPanel));
    }

    void on_paint(Painter& painter, Rect) override {
        if (anatomy().parts.empty()) return;
        PartPaint part{};
        part.family = ControlVisualRole::panel;
        part.role = anatomy().parts[0].role;
        part.bounds = Rect{3.0, 3.0, 7.0, 5.0};
        part.states = anatomy_states();
        if (keyed_) part.key.set(PartKey{anatomy().parts[0].name, {}, {}});
        paint_part(painter, *this, part);
    }

private:
    bool keyed_{};
};

int run_plain_declaring(bool keyed) {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("checking.plain.root"));
    std::shared_ptr<PlainDeclaringPanel> declaring =
        make_control<PlainDeclaringPanel>(StableId("checking.plain.declaring"), keyed);
    (*declaring).set_bounds(Rect{10.0, 10.0, 40.0, 20.0});
    (*root).add_child(declaring);
    Window window(root, Size{100.0, 60.0});
    window.perform_layout();
    detail::set_published_checking(true);
    test_support::ClipTrackingPainter painter{};
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, 100.0, 60.0}));
    detail::set_published_checking(false);
    std::fputs("published checking: survived\n", stderr);
    return 1;
}

int run_drawn(bool astray) {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("checking.drawn.root"));
    std::shared_ptr<DeclaringPanel> declaring =
        make_control<DeclaringPanel>(StableId("checking.drawn.declaring"), astray);
    (*declaring).set_bounds(Rect{10.0, 10.0, 40.0, 20.0});
    (*root).add_child(declaring);
    Window window(root, Size{100.0, 60.0});
    window.perform_layout();
    detail::set_published_checking(true);
    test_support::ClipTrackingPainter painter{};
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, 100.0, 60.0}));
    detail::set_published_checking(false);
    if (astray) {
        std::fputs("published checking: survived\n", stderr);
        return 1;
    }
    std::fputs("published checking: ok\n", stdout);
    return 0;
}

int run_outsets() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("checking.outsets.root"));
    std::shared_ptr<SpreadingPanel> spreading = make_control<SpreadingPanel>(StableId("checking.outsets.spreading"));
    (*spreading).set_bounds(Rect{10.0, 10.0, 40.0, 20.0});
    (*root).add_child(spreading);
    Window window(root, Size{100.0, 60.0});
    window.perform_layout();
    detail::set_published_checking(true);
    test_support::ClipTrackingPainter painter{};
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, 100.0, 60.0}));
    detail::set_published_checking(false);
    std::fputs("published checking: survived\n", stderr);
    return 1;
}

// A control in view whose out_of_view bit is wrong: the engine defers its
// description, and the draw walk, reaching it, fails fast under checking.
int run_hole() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("checking.hole.root"));
    std::shared_ptr<Panel> inner = make_control<Panel>(StableId("checking.hole.inner"));
    (*inner).set_bounds(Rect{10.0, 10.0, 40.0, 20.0});
    (*root).add_child(inner);
    Window window(root, Size{100.0, 60.0});
    static_cast<void>(window.take_damage());
    detail::tracker::Segment& segment = const_cast<detail::tracker::Segment&>(window.segment());
    segment.set_shown_bit((*inner).surface_slot(), detail::tracker::ShownBit::out_of_view, true);
    (*inner).invalidate(Dirty::paint);
    detail::set_published_checking(true);
    test_support::ClipTrackingPainter painter{};
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, 100.0, 60.0}));
    detail::set_published_checking(false);
    std::fputs("published checking: survived\n", stderr);
    return 1;
}

int run_states() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("checking.states.root"));
    std::shared_ptr<RestlessPanel> restless = make_control<RestlessPanel>(StableId("checking.states.restless"));
    (*restless).set_bounds(Rect{4.0, 4.0, 40.0, 20.0});
    (*root).add_child(restless);
    Window window(root, Size{100.0, 60.0});
    window.perform_layout();
    detail::set_published_checking(true);
    test_support::ClipTrackingPainter painter{};
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, 100.0, 60.0}));
    detail::set_published_checking(false);
    std::fputs("published checking: survived\n", stderr);
    return 1;
}

int run(bool checking) {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("checking.fail.root"));
    std::shared_ptr<ShiftingPanel> shifting = make_control<ShiftingPanel>(StableId("checking.fail.shifting"));
    (*shifting).set_bounds(Rect{4.0, 4.0, 40.0, 20.0});
    (*root).add_child(shifting);
    Window window(root, Size{100.0, 60.0});
    window.perform_layout();
    static_cast<void>(window.take_damage());
    (*shifting).shift();
    detail::set_published_checking(checking);
    (*shifting).invalidate(Dirty::paint);
    static_cast<void>(window.take_damage());
    detail::set_published_checking(false);
    if (checking) {
        std::fputs("published checking: survived\n", stderr);
        return 1;
    }
    std::fputs("published checking: ok\n", stdout);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    const std::string_view mode = argc > 1 ? std::string_view{argv[1]} : std::string_view{"plain"};
    if (mode == "shifted") return run(true);
    // The paint-pass checks of states, drawn parts and keys read what only
    // retained presenting has (published samples, specifications): with it
    // off there is nothing to fail, and the mode says so and passes.
    const bool retained_only =
        mode == "states" || mode == "drawn" || mode == "astray" || mode == "unkeyed" || mode == "hole";
    if (retained_only && !detail::retained_presenting()) {
        std::fputs("published checking: skipped, the mode needs retained presenting\n", stdout);
        return 0;
    }
    if (mode == "states") return run_states();
    if (mode == "hole") return run_hole();
    if (mode == "outsets") return run_outsets();
    if (mode == "drawn") return run_drawn(true);
    if (mode == "declared") return run_drawn(false);
    if (mode == "astray") return run_plain_declaring(true);
    if (mode == "unkeyed") return run_plain_declaring(false);
    return run(false);
}
