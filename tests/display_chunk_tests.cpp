#include "gui_forms/anatomy/types/anatomy_types.hpp"
#include "gui_forms/binding/property_type/property_type.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/engine/types/engine_types.hpp"
#include "gui_forms/display/types/display_types.hpp"
#include "gui_forms/live_surface/surface/live_surface.hpp"
#include "gui_forms/live_surface/types/live_surface_types.hpp"
#include "gui_forms/metrics/types/metrics_types.hpp"
#include "gui_forms/plots/series_column/series_column.hpp"
#include "gui_forms/surface_material/painting/surface_material_painting.hpp"
#include "gui_forms/theme/part_painting/part_painting.hpp"
#include "gui_forms/theme/theme/theme.hpp"
#include "gui_forms/theme/theme_compiler/theme_compiler.hpp"
#include "gui_forms/theme/types/theme_types.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"
#include "src/core/display/recording_painter/recording_painter.hpp"
#include "src/core/display/replay/replay_display_chunk.hpp"
#include "src/core/surface_root/access/surface_tree_access.hpp"

#include <array>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>
#include <optional>
#include <stxlib/optional.hpp>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace gui_forms;

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

class OrderPainter final : public Painter {
public:
    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    void fill_rect(Rect, Color) override {}
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point,
                        std::string_view text,
                        FontSpec,
                        Color) override {
        order.emplace_back(text);
    }
    void draw_image(ImageId, Rect, double) override {}

    std::vector<std::string> order;
};

class ChunkControl final : public Control {
public:
    ChunkControl(StableId id, std::string label)
        : Control(std::move(id)), label_(std::move(label)) {}

    // Its text's blue alternates with each description, so every paint mark
    // changes what it draws: a mark that changes nothing drawn collects no
    // region (structure refactor E-3).
    void on_paint(Painter& painter, Rect) override {
        ++paint_callbacks;
        const std::uint8_t blue = static_cast<std::uint8_t>(40U + (paint_callbacks % 2U));
        painter.draw_text_utf8({2.0, 12.0}, label_, {}, Color::rgba(20, 30, blue));
    }

    std::uint64_t paint_callbacks{};

private:
    std::string label_;
};

struct Fixture {
    Fixture() {
        (*root).set_paint_plane(PaintPlane::backplane);
        (*root).set_requested_bounds({0.0, 0.0, 200.0, 120.0});
        (*overlay).set_paint_plane(PaintPlane::overlay);
        (*overlay).set_requested_bounds({0.0, 0.0, 200.0, 120.0});
        (*control).set_requested_bounds({10.0, 10.0, 80.0, 40.0});

        // Overlay precedes the ordinary child in tree order. Plane ordering,
        // not insertion order, must still place it last.
        (*root).add_child(overlay);
        (*root).add_child(control);
        window = std::make_unique<Window>(root, Size{200.0, 120.0});
        (*window).perform_layout();
        static_cast<void>((*window).take_damage());
        (*window).paint(painter, {0.0, 0.0, 200.0, 120.0});
        (*window).reset_activity_metrics();
        painter.order.clear();
    }

    std::shared_ptr<ChunkControl> root =
        make_control<ChunkControl>(StableId("chunk.root"), "backplane");
    std::shared_ptr<ChunkControl> overlay =
        make_control<ChunkControl>(StableId("chunk.overlay"), "overlay");
    std::shared_ptr<ChunkControl> control =
        make_control<ChunkControl>(StableId("chunk.control"), "control");
    std::unique_ptr<Window> window;
    OrderPainter painter;
};

void test_plane_order_and_exposure_reuse() {
    Fixture fixture;
    const std::uint64_t root_callbacks = (*fixture.root).paint_callbacks;
    const std::uint64_t control_callbacks = (*fixture.control).paint_callbacks;
    const std::uint64_t overlay_callbacks = (*fixture.overlay).paint_callbacks;

    (*fixture.window).paint(fixture.painter, {0.0, 0.0, 200.0, 120.0});
    require(fixture.painter.order ==
                std::vector<std::string>{"backplane", "control", "overlay"},
            "display replay must order backplane, controls, then overlays");
    require((*fixture.root).paint_callbacks == root_callbacks &&
                (*fixture.control).paint_callbacks == control_callbacks &&
                (*fixture.overlay).paint_callbacks == overlay_callbacks,
            "exposure paint must replay chunks without invoking control paint callbacks");
    const MetricsSnapshot metrics = (*fixture.window).metrics_snapshot();
    require(metrics.display_chunks_rebuilt == 0 && metrics.display_chunks_reused == 3 &&
                metrics.display_commands_replayed == 3,
            "exposure metrics must report three reused one-command chunks");
}

void test_local_rebuild_and_generation() {
    Fixture fixture;
    const stxlib::Optional<DisplayChunkInfo> root_before = (*fixture.root).display_chunk_info();
    const stxlib::Optional<DisplayChunkInfo> control_before = (*fixture.control).display_chunk_info();
    const stxlib::Optional<DisplayChunkInfo> overlay_before = (*fixture.overlay).display_chunk_info();
    require(root_before.present() && control_before.present() && overlay_before.present(),
            "initial paint must populate every display chunk");

    (*fixture.control).invalidate(invalidation::paint_only);
    require((*fixture.window).take_damage(PaintPlane::backplane).empty() &&
                (*fixture.window).take_damage(PaintPlane::overlay).empty(),
            "control invalidation must not damage backplane or overlay planes");
    DamageRegion damage = (*fixture.window).take_damage(PaintPlane::control);
    require(!damage.empty(), "control invalidation must damage the control plane");
    (*fixture.window).paint(fixture.painter, damage.bounds());

    const stxlib::Optional<DisplayChunkInfo> root_after = (*fixture.root).display_chunk_info();
    const stxlib::Optional<DisplayChunkInfo> control_after = (*fixture.control).display_chunk_info();
    const stxlib::Optional<DisplayChunkInfo> overlay_after = (*fixture.overlay).display_chunk_info();
    require(root_after.present() && control_after.present() && overlay_after.present(),
            "every chunk is kept through the paint");
    require((*root_after.value()).generation == (*root_before.value()).generation &&
                (*overlay_after.value()).generation == (*overlay_before.value()).generation &&
                (*control_after.value()).generation > (*control_before.value()).generation,
            "only the invalidated control chunk may advance generation");
    const MetricsSnapshot metrics = (*fixture.window).metrics_snapshot();
    require(metrics.display_chunks_rebuilt == 1 && metrics.display_chunks_reused == 2 &&
                metrics.paint_invalidations_consumed == 1,
            "localized paint must rebuild one chunk and reuse two plane peers");
}

void test_plane_migration_damages_old_and_new_planes() {
    Fixture fixture;
    (*fixture.control).set_paint_plane(PaintPlane::overlay);
    require(!(*fixture.window).take_damage(PaintPlane::control).empty(),
            "paint-plane migration must clear the old plane");
    require(!(*fixture.window).take_damage(PaintPlane::overlay).empty(),
            "paint-plane migration must damage the new plane");
    // take_damage prepares the frame (E-3): the control is described again
    // there, on its new plane, so the chunk it holds is the new plane's, not
    // the incompatible cached one (which the old route left absent until the
    // next paint).
    const stxlib::Optional<DisplayChunkInfo> migrated = (*fixture.control).display_chunk_info();
    require(migrated.absent() || (*migrated.value()).plane == PaintPlane::overlay,
            "paint-plane migration must discard an incompatible cached chunk");
}

void test_arrangement_recomposes_every_plane() {
    Fixture fixture;
    (*fixture.control).set_requested_bounds({30.0, 20.0, 80.0, 40.0});
    (*fixture.window).perform_layout();
    require(!(*fixture.window).take_damage(PaintPlane::backplane).empty(),
            "moved control must expose and redraw its backplane");
    require(!(*fixture.window).take_damage(PaintPlane::control).empty(),
            "moved control must redraw its control plane");
    require(!(*fixture.window).take_damage(PaintPlane::overlay).empty(),
            "moved control must recompose overlays crossing its old or new bounds");
}

void test_invalid_plane_rejection_preserves_state() {
    Fixture fixture;
    const stxlib::Optional<DisplayChunkInfo> before = (*fixture.control).display_chunk_info();
    bool setter_rejected = false;
    try {
        (*fixture.control).set_paint_plane(static_cast<PaintPlane>(99));
    } catch (const std::invalid_argument&) {
        setter_rejected = true;
    }
    const stxlib::Optional<DisplayChunkInfo> after = (*fixture.control).display_chunk_info();
    require(setter_rejected && (*fixture.control).paint_plane() == PaintPlane::control && before.present() &&
                after.present() && (*after.value()).generation == (*before.value()).generation,
            "invalid paint-plane mutation must be rejected without changing cache state");

    (*fixture.control).invalidate(invalidation::paint_only);
    bool damage_rejected = false;
    try {
        static_cast<void>((*fixture.window).take_damage(static_cast<PaintPlane>(99)));
    } catch (const std::invalid_argument&) {
        damage_rejected = true;
    }
    require(damage_rejected &&
                !(*fixture.window).take_damage(PaintPlane::control).empty(),
            "invalid damage-plane access must not consume valid pending damage");
}

void test_disposal_removes_cache_entry_and_returns_idle() {
    Fixture fixture;
    (*fixture.control).dispose();
    DamageRegion damage = (*fixture.window).take_damage();
    require(!damage.empty(), "disposing a cached control must damage its old pixels");
    (*fixture.window).paint(fixture.painter, damage.bounds());
    (*fixture.window).reset_activity_metrics();
    require((*fixture.window).metrics_snapshot().display_cache_entries == 2,
            "disposed control must leave exactly two retained cache entries");
    require(!(*fixture.window).needs_frame() && (*fixture.window).next_wake().absent(),
            "completed disposal paint must return the window to idle");
}

// Records every fill with its rectangle and colour, in replay order.
class FillPainter final : public Painter {
public:
    struct Fill final {
        Rect rect;
        Color color;
    };

    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    void fill_rect(Rect rect, Color color) override { fills.push_back({rect, color}); }
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    void draw_image(ImageId, Rect, double) override {}

    // Fills of the whole window in a colour other than `face`: the backplane's.
    [[nodiscard]] std::size_t backplane_fills(Rect window, Color face) const {
        std::size_t count = 0;
        for (const Fill& fill : fills) {
            if (fill.rect == window && !(fill.color == face)) ++count;
        }
        return count;
    }

    std::vector<Fill> fills;
};

// Paints only text: it never reports a cover, though Panel's background is set.
class TextPanel final : public Panel {
public:
    using Panel::Panel;
    void on_paint(Painter& painter, Rect) override {
        painter.draw_text_utf8({2.0, 12.0}, "text", {}, Color::rgba(20, 30, 40));
    }
};

// Invalidates `target` from its first paint callback. Observing: the
// target is its ancestor, which owns it.
class InvalidatingControl final : public Control {
public:
    using Control::Control;
    void on_paint(Painter&, Rect) override {
        const Control::Ptr observed = target.lock();
        if (observed && !invalidated) {
            invalidated = true;
            (*observed).invalidate(invalidation::paint_only);
        }
    }
    std::weak_ptr<Control> target;
    bool invalidated{};
};

constexpr Color face_color = Color::rgba(1, 2, 3);
constexpr Rect window_rect{0.0, 0.0, 200.0, 120.0};

// Paints its whole bounds as one engine face of `role`, in an authored
// colour: an opaque engine face reports its cover (owner, 2026-11-05).
class FacePanel final : public Panel {
public:
    using Panel::Panel;
    void on_paint(Painter& painter, Rect) override {
        PartPaint part{};
        part.role = role;
        part.bounds = local_bounds();
        part.family = ControlVisualRole::panel;
        part.authored_background.set(colour);
        part.corner_radius.set(0.0);
        paint_part(painter, *this, part);
    }
    PartRole role{PartRole::well};
    Color colour{face_color};
};

struct PanelFixture {
    explicit PanelFixture(std::shared_ptr<Panel> panel) : root(std::move(panel)) {
        (*root).set_requested_bounds(window_rect);
        window = std::make_unique<Window>(root, Size{window_rect.width, window_rect.height});
        (*window).perform_layout();
        static_cast<void>((*window).take_damage());
    }

    // Paints the whole window twice: the second replays current chunks,
    // which is when a cover is known.
    FillPainter paint_twice() {
        FillPainter first;
        (*window).paint(first, window_rect);
        FillPainter second;
        (*window).paint(second, window_rect);
        return second;
    }

    std::shared_ptr<Panel> root;
    std::unique_ptr<Window> window;
};

void test_opaque_root_panel_skips_the_backplane() {
    PanelFixture fixture(make_control<Panel>(StableId("cover.root")));
    (*fixture.root).set_background(face_color);
    const FillPainter painted = fixture.paint_twice();
    require(painted.backplane_fills(window_rect, face_color) == 0U && !painted.fills.empty() &&
                painted.fills.front().color == face_color,
            "an opaque root panel must start the paint at its own face");
}

// Declared clarity (`background: transparent`, owner decision 2026-11-04):
// a panel declared clear reports no cover, so the backplane (where a
// window's backdrop lies) is still drawn beneath it, though its own face is
// opaque (W405 is written once); without the declaration the face covers.
void test_clear_panel_keeps_the_backplane() {
    PanelFixture clear(make_control<Panel>(StableId("cover.clear")));
    (*clear.root).set_background(face_color);
    const InlineStyleResult styled = (*clear.root).set_inline_style("background: transparent");
    require(styled.succeeded() && (*clear.root).declares_clarity(), "background: transparent declares the panel clear");
    require(clear.paint_twice().backplane_fills(window_rect, face_color) == 1U,
            "a clear panel must keep the backplane beneath its face");
    const InlineStyleResult colour_only = (*clear.root).set_inline_style("background-color: transparent");
    require(colour_only.succeeded() && !(*clear.root).declares_clarity(),
            "a transparent colour over the floor's layers is not clear");
    const InlineStyleResult removed = (*clear.root).set_inline_style("");
    require(removed.succeeded() && !(*clear.root).declares_clarity(), "without a style the panel is not clear");
    require(clear.paint_twice().backplane_fills(window_rect, face_color) == 0U,
            "then its opaque face covers the backplane again");
}

void test_translucent_or_overridden_panels_keep_the_backplane() {
    PanelFixture translucent(make_control<Panel>(StableId("cover.translucent")));
    (*translucent.root).set_background(Color::rgba(1, 2, 3, 128));
    require(translucent.paint_twice().backplane_fills(window_rect, Color::rgba(1, 2, 3, 128)) == 1U,
            "a translucent panel must keep the backplane beneath it");
    PanelFixture text(make_control<TextPanel>(StableId("cover.text")));
    (*text.root).set_background(face_color);
    require(text.paint_twice().backplane_fills(window_rect, face_color) == 1U,
            "a panel subclass that paints its own way must keep the backplane");
}

void test_opaque_engine_faces_report_their_cover() {
    PanelFixture opaque(make_control<FacePanel>(StableId("cover.face")));
    require(opaque.paint_twice().backplane_fills(window_rect, face_color) == 0U,
            "an opaque square engine face must start the paint at itself");
    std::shared_ptr<FacePanel> translucent_face = make_control<FacePanel>(StableId("cover.face.translucent"));
    (*translucent_face).colour = Color::rgba(1, 2, 3, 128);
    PanelFixture translucent(translucent_face);
    require(translucent.paint_twice().backplane_fills(window_rect, Color::rgba(1, 2, 3, 128)) == 1U,
            "a translucent engine face must keep the backplane beneath it");
    std::shared_ptr<FacePanel> rule = make_control<FacePanel>(StableId("cover.face.rule"));
    (*rule).role = PartRole::divider;
    PanelFixture divider(rule);
    require(divider.paint_twice().backplane_fills(window_rect, face_color) == 1U,
            "a part that fills no surface must keep the backplane beneath it");
}

// The backplane fills of one paint of `rectangles` in which a child,
// recorded in the root panel's plane, invalidates the root (its explicit
// cover) from its paint callback. Automatic covers are off, so only the
// root's report counts.
std::size_t backplanes_when_a_child_invalidates_the_root(const std::span<const Rect> rectangles, bool& invalidated) {
    PanelFixture fixture(make_control<Panel>(StableId("cover.lost")));
    detail::SurfaceTreeAccess::set_automatic_covers(*fixture.window, false);
    (*fixture.root).set_background(face_color);
    const std::shared_ptr<InvalidatingControl> child =
        make_control<InvalidatingControl>(StableId("cover.lost.child"));
    (*child).set_requested_bounds({0.0, 0.0, 40.0, 40.0});
    (*child).set_paint_plane((*fixture.root).paint_plane());
    (*fixture.root).add_child(child);
    (*fixture.window).perform_layout();
    static_cast<void>(fixture.paint_twice());
    (*child).target = fixture.root;
    (*child).invalidate(invalidation::paint_only);
    FillPainter painted;
    (*fixture.window).paint(painted, rectangles);
    invalidated = (*child).invalidated;
    std::size_t backplane = 0;
    for (const FillPainter::Fill& fill : painted.fills) {
        if (fill.rect == window_rect && !(fill.color == face_color)) ++backplane;
    }
    return backplane;
}

// A frame records its dirty chunks before it decides its covers, and a
// cover is taken only from a chunk current then. The child's recording
// invalidates the root from its routine: a mark made while the engines
// describe waits for the next frame (E-3, describe_next), so however many
// rectangles the frame paints, the root is still marked when covers are
// decided, covers nothing in that frame, and the backplane is painted.
void test_a_cover_lost_during_paint_restores_what_it_skipped() {
    bool invalidated = false;
    const std::array<Rect, 2> two{Rect{0.0, 0.0, 40.0, 40.0}, Rect{100.0, 60.0, 50.0, 40.0}};
    require(backplanes_when_a_child_invalidates_the_root(two, invalidated) >= 1U && invalidated,
            "a root marked from a routine is not recorded again in that frame: the backplane is painted");
    const std::array<Rect, 1> one{Rect{0.0, 0.0, 40.0, 40.0}};
    invalidated = false;
    require(backplanes_when_a_child_invalidates_the_root(one, invalidated) == 1U && invalidated,
            "a root marked again after its recording covers nothing in that frame: the backplane is painted");
}

// The opaque cover the chunk `recorder` finishes keeps.
std::optional<Rect> finished_cover(detail::RecordingPainter& recorder, const Rect bounds) {
    const std::shared_ptr<const detail::DisplayChunk> chunk = recorder.finish(1U, PaintPlane::control, bounds);
    const std::optional<Rect> cover = (*chunk).opaque_cover();
    return cover;
}

// Records fills and text in replay order.
class SequencePainter final : public Painter {
public:
    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    void fill_rect(Rect, Color color) override {
        sequence.push_back("fill " + std::to_string(color.red) + "," + std::to_string(color.green));
    }
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view text, FontSpec, Color) override { sequence.emplace_back(text); }
    void draw_image(ImageId, Rect, double) override {}

    std::vector<std::string> sequence;
};

void test_a_nested_cover_starts_the_paint_and_later_siblings_follow() {
    PanelFixture fixture(make_control<Panel>(StableId("nested.root")));
    (*fixture.root).set_background(Color::rgba(10, 11, 12));
    const std::shared_ptr<ChunkControl> before = make_control<ChunkControl>(StableId("nested.before"), "before");
    const std::shared_ptr<Panel> face = make_control<Panel>(StableId("nested.face"));
    const std::shared_ptr<ChunkControl> after = make_control<ChunkControl>(StableId("nested.after"), "after");
    (*before).set_requested_bounds({20.0, 20.0, 60.0, 30.0});
    (*face).set_requested_bounds({10.0, 10.0, 120.0, 80.0});
    (*face).set_background(Color::rgba(20, 21, 22));
    (*after).set_requested_bounds({30.0, 30.0, 60.0, 30.0});
    // All in the root panel's plane, so that tree order alone decides.
    (*before).set_paint_plane((*fixture.root).paint_plane());
    (*face).set_paint_plane((*fixture.root).paint_plane());
    (*after).set_paint_plane((*fixture.root).paint_plane());
    (*fixture.root).add_child(before);
    (*fixture.root).add_child(face);
    (*fixture.root).add_child(after);
    (*fixture.window).perform_layout();
    static_cast<void>(fixture.paint_twice());
    SequencePainter painted;
    (*fixture.window).paint(painted, Rect{40.0, 40.0, 20.0, 10.0});
    require(painted.sequence == std::vector<std::string>{"fill 20,21", "after"},
            "a covered rectangle must start at the covering panel and still paint what follows it");
    SequencePainter outside;
    (*fixture.window).paint(outside, Rect{140.0, 95.0, 20.0, 10.0});
    require(outside.sequence == std::vector<std::string>{"fill 10,11"},
            "a rectangle outside the nested panel must start at the root");
}

void test_recorded_covers_follow_the_painter_state() {
    using detail::RecordingPainter;
    const Rect face{0.0, 0.0, 20.0, 10.0};
    RecordingPainter plain;
    plain.fill_rect(face, face_color);
    plain.mark_opaque_cover(face);
    PaintGroup over{};
    over.bounds = face;
    plain.begin_group(over);
    plain.end_group();
    require(finished_cover(plain, face) == std::optional<Rect>{face}, "a top-level mark must be kept");

    RecordingPainter saved;
    saved.save();
    saved.mark_opaque_cover(face);
    saved.restore();
    RecordingPainter clipped;
    clipped.clip_rect(face);
    clipped.mark_opaque_cover(face);
    RecordingPainter moved;
    moved.translate({1.0, 0.0});
    moved.mark_opaque_cover(face);
    RecordingPainter copied;
    copied.mark_opaque_cover(face);
    PaintGroup copy{};
    copy.bounds = face;
    copy.composite = PaintGroupComposite::copy;
    copied.begin_group(copy);
    copied.end_group();
    require(!finished_cover(saved, face) && !finished_cover(clipped, face) && !finished_cover(moved, face) && !finished_cover(copied, face),
            "a mark inside a save, under a clip or translation, or before a copy group must be dropped");
}

// The chunk `recorder` finishes over `bounds`.
std::shared_ptr<const detail::DisplayChunk> finished_chunk(detail::RecordingPainter& recorder, const Rect bounds) {
    return recorder.finish(1U, PaintPlane::control, bounds);
}

// A recording with automatic covers on, at `scale`.
std::unique_ptr<detail::RecordingPainter> automatic_recorder(double scale) {
    std::unique_ptr<detail::RecordingPainter> recorder =
        std::make_unique<detail::RecordingPainter>(nullptr, DeviceScale{scale});
    (*recorder).set_automatic_cover(true);
    return recorder;
}

// Automatic covers (owner, 2026-12-01): opaque fills at the recording's top
// level that hold or tile its bounds cover them; anything uncertain does not.
void test_automatic_covers_follow_the_fills() {
    const Rect bounds{0.0, 0.0, 40.0, 20.0};
    const std::optional<Rect> whole{bounds};
    std::unique_ptr<detail::RecordingPainter> full = automatic_recorder(1.0);
    (*full).fill_rect(Rect{-2.0, -2.0, 44.0, 24.0}, face_color);
    (*full).draw_text_utf8({2.0, 12.0}, "over", {}, Color::rgba(20, 30, 40));
    const std::shared_ptr<const detail::DisplayChunk> held = finished_chunk(*full, bounds);
    require((*held).opaque_cover() == whole && !(*held).opaque_cover_seamed(),
            "an opaque fill holding the bounds covers them, whatever is drawn over it");

    detail::RecordingPainter off(nullptr, DeviceScale{1.0});
    off.fill_rect(bounds, face_color);
    require(!(*finished_chunk(off, bounds)).opaque_cover(), "automatic covers are off unless turned on");

    std::unique_ptr<detail::RecordingPainter> translucent = automatic_recorder(1.0);
    (*translucent).fill_rect(bounds, Color::rgba(1, 2, 3, 254));
    std::unique_ptr<detail::RecordingPainter> partial = automatic_recorder(1.0);
    (*partial).fill_rect(Rect{0.0, 0.0, 40.0, 19.0}, face_color);
    std::unique_ptr<detail::RecordingPainter> saved = automatic_recorder(1.0);
    (*saved).save();
    (*saved).fill_rect(bounds, face_color);
    (*saved).restore();
    std::unique_ptr<detail::RecordingPainter> clipped = automatic_recorder(1.0);
    (*clipped).clip_rect(bounds);
    (*clipped).fill_rect(bounds, face_color);
    std::unique_ptr<detail::RecordingPainter> moved = automatic_recorder(1.0);
    (*moved).translate({1.0, 0.0});
    (*moved).fill_rect(bounds, face_color);
    std::unique_ptr<detail::RecordingPainter> copied = automatic_recorder(1.0);
    (*copied).fill_rect(bounds, face_color);
    PaintGroup copy{};
    copy.bounds = bounds;
    copy.composite = PaintGroupComposite::copy;
    (*copied).begin_group(copy);
    (*copied).end_group();
    require(!(*finished_chunk(*translucent, bounds)).opaque_cover() &&
                !(*finished_chunk(*partial, bounds)).opaque_cover() &&
                !(*finished_chunk(*saved, bounds)).opaque_cover() &&
                !(*finished_chunk(*clipped, bounds)).opaque_cover() &&
                !(*finished_chunk(*moved, bounds)).opaque_cover() &&
                !(*finished_chunk(*copied, bounds)).opaque_cover(),
            "a translucent or partial fill, one inside a save, clip or translation, or before a copy group "
            "covers nothing");

    std::unique_ptr<detail::RecordingPainter> rows = automatic_recorder(1.0);
    (*rows).fill_rect(Rect{0.0, 0.0, 40.0, 10.0}, face_color);
    (*rows).fill_rect(Rect{0.0, 10.0, 40.0, 10.0}, Color::rgba(4, 5, 6));
    const std::shared_ptr<const detail::DisplayChunk> tiled = finished_chunk(*rows, bounds);
    require((*tiled).opaque_cover() == whole && (*tiled).opaque_cover_seamed(),
            "row bands meeting on a whole device pixel tile the bounds, with a seam");
    std::unique_ptr<detail::RecordingPainter> half = automatic_recorder(1.0);
    (*half).fill_rect(Rect{0.0, 0.0, 40.0, 10.5}, face_color);
    (*half).fill_rect(Rect{0.0, 10.5, 40.0, 9.5}, face_color);
    std::unique_ptr<detail::RecordingPainter> doubled = automatic_recorder(2.0);
    (*doubled).fill_rect(Rect{0.0, 0.0, 40.0, 10.5}, face_color);
    (*doubled).fill_rect(Rect{0.0, 10.5, 40.0, 9.5}, face_color);
    require(!(*finished_chunk(*half, bounds)).opaque_cover() && (*finished_chunk(*doubled, bounds)).opaque_cover() == whole,
            "bands meeting between device pixels cover nothing; at scale 2 the same seam is whole");
    std::unique_ptr<detail::RecordingPainter> overlapping = automatic_recorder(1.0);
    (*overlapping).fill_rect(Rect{0.0, 0.0, 40.0, 10.7}, face_color);
    (*overlapping).fill_rect(Rect{0.0, 10.3, 40.0, 9.7}, face_color);
    const std::shared_ptr<const detail::DisplayChunk> lapped = finished_chunk(*overlapping, bounds);
    require((*lapped).opaque_cover() == whole && !(*lapped).opaque_cover_seamed(),
            "bands that overlap leave no seam, wherever their edges fall");
    std::unique_ptr<detail::RecordingPainter> gap = automatic_recorder(1.0);
    (*gap).fill_rect(Rect{0.0, 0.0, 40.0, 9.0}, face_color);
    (*gap).fill_rect(Rect{0.0, 10.0, 40.0, 10.0}, face_color);
    require(!(*finished_chunk(*gap, bounds)).opaque_cover(), "bands with a gap between them cover nothing");

    std::unique_ptr<detail::RecordingPainter> rounded = automatic_recorder(1.0);
    (*rounded).fill_rounded_rect(bounds, 4.0, face_color);
    std::unique_ptr<detail::RecordingPainter> cornered = automatic_recorder(1.0);
    (*cornered).fill_rounded_rect(bounds, 4.0, face_color);
    (*cornered).fill_rect(Rect{0.0, 0.0, 4.0, 4.0}, face_color);
    (*cornered).fill_rect(Rect{36.0, 0.0, 4.0, 4.0}, face_color);
    (*cornered).fill_rect(Rect{0.0, 16.0, 4.0, 4.0}, face_color);
    (*cornered).fill_rect(Rect{36.0, 16.0, 4.0, 4.0}, face_color);
    const std::shared_ptr<const detail::DisplayChunk> squared = finished_chunk(*cornered, bounds);
    require(!(*finished_chunk(*rounded, bounds)).opaque_cover() && (*squared).opaque_cover() == whole &&
                (*squared).opaque_cover_seamed(),
            "a rounded fill alone leaves its corners; with them filled square it covers, at a device-aligned "
            "placement only (its arcs are antialiased)");
    // The renderer keeps a rounded fill's corners antialiased in device
    // pixels of the radius: a fractional radius, or bounds off the device
    // grid, leave partly covered pixels where an arc meets a straight edge,
    // so the cross counts for nothing however the corners are filled.
    std::unique_ptr<detail::RecordingPainter> fractional = automatic_recorder(1.0);
    (*fractional).fill_rounded_rect(bounds, 4.5, face_color);
    (*fractional).fill_rect(Rect{0.0, 0.0, 4.0, 4.0}, face_color);
    (*fractional).fill_rect(Rect{36.0, 0.0, 4.0, 4.0}, face_color);
    (*fractional).fill_rect(Rect{0.0, 16.0, 4.0, 4.0}, face_color);
    (*fractional).fill_rect(Rect{36.0, 16.0, 4.0, 4.0}, face_color);
    std::unique_ptr<detail::RecordingPainter> offgrid = automatic_recorder(1.0);
    (*offgrid).fill_rounded_rect(Rect{-0.5, -0.5, 41.0, 21.0}, 4.0, face_color);
    (*offgrid).fill_rect(Rect{-0.5, -0.5, 5.0, 5.0}, face_color);
    (*offgrid).fill_rect(Rect{35.5, -0.5, 5.0, 5.0}, face_color);
    (*offgrid).fill_rect(Rect{-0.5, 15.5, 5.0, 5.0}, face_color);
    (*offgrid).fill_rect(Rect{35.5, 15.5, 5.0, 5.0}, face_color);
    std::unique_ptr<detail::RecordingPainter> doubled_round = automatic_recorder(2.0);
    (*doubled_round).fill_rounded_rect(bounds, 4.5, face_color);
    (*doubled_round).fill_rect(Rect{0.0, 0.0, 4.5, 4.5}, face_color);
    (*doubled_round).fill_rect(Rect{35.5, 0.0, 4.5, 4.5}, face_color);
    (*doubled_round).fill_rect(Rect{0.0, 15.5, 4.5, 4.5}, face_color);
    (*doubled_round).fill_rect(Rect{35.5, 15.5, 4.5, 4.5}, face_color);
    require(!(*finished_chunk(*fractional, bounds)).opaque_cover() &&
                !(*finished_chunk(*offgrid, bounds)).opaque_cover() &&
                (*finished_chunk(*doubled_round, bounds)).opaque_cover() == whole,
            "a rounded fill's cross counts only when its bounds and radius are whole device pixels (4.5 is, at "
            "scale 2)");

    std::unique_ptr<detail::RecordingPainter> columns = automatic_recorder(1.0);
    for (std::size_t column = 0U; column < 40U; ++column) {
        (*columns).fill_rect(Rect{static_cast<double>(column), 0.0, 1.0, 20.0}, face_color);
    }
    require(!(*finished_chunk(*columns, bounds)).opaque_cover(),
            "a tiling of more fills than the limit gives no automatic cover");
    std::unique_ptr<detail::RecordingPainter> busy = automatic_recorder(1.0);
    (*busy).fill_rect(bounds, face_color);
    for (std::size_t column = 0U; column < 40U; ++column) {
        (*busy).fill_rect(Rect{static_cast<double>(column), 2.0, 0.5, 4.0}, Color::rgba(9, 9, 9));
    }
    require((*finished_chunk(*busy, bounds)).opaque_cover() == whole,
            "one fill holding the bounds covers them however many elements are drawn over it");
}

// Paints its bounds, or part of them, in one colour; counts its paints.
class FillControl final : public Control {
public:
    using Control::Control;
    void on_paint(Painter& painter, Rect) override {
        ++paints;
        const Rect bounds = client_rectangle();
        painter.fill_rect(Rect{bounds.x, bounds.y, bounds.width * share, bounds.height}, colour);
    }
    Color colour{Color::rgba(40, 50, 60)};
    double share{1.0};
    std::uint64_t paints{};
};

// A root panel with a face of its own and a child that fills its bounds.
struct FillFixture {
    FillFixture() {
        (*fixture.root).set_background(face_color);
        (*child).set_requested_bounds({10.0, 10.0, 80.0, 40.0});
        (*child).set_paint_plane((*fixture.root).paint_plane());
        (*fixture.root).add_child(child);
        (*fixture.window).perform_layout();
        static_cast<void>(fixture.paint_twice());
    }
    // The fills of a paint of `damage`.
    std::vector<FillPainter::Fill> paint(Rect damage) {
        FillPainter painted;
        (*fixture.window).paint(painted, damage);
        return painted.fills;
    }
    PanelFixture fixture{make_control<Panel>(StableId("fill.root"))};
    std::shared_ptr<FillControl> child = make_control<FillControl>(StableId("fill.child"));
};

bool holds_colour(const std::vector<FillPainter::Fill>& fills, Color colour) {
    for (const FillPainter::Fill& fill : fills) {
        if (fill.color == colour) return true;
    }
    return false;
}

// A sunken panel draws its face as the editor's well (Panel::face_part), so
// its explicit cover follows that material, not its own role's: a rounded
// well leaves its corners to what lies beneath, and the root's face is
// painted under the panel (a FlagsValueEditor reported a cover its rounded
// well did not give). Automatic covers are off, so only the report counts.
void test_a_sunken_panel_covers_as_its_well() {
    PanelFixture fixture(make_control<Panel>(StableId("cover.well.root")));
    (*fixture.root).set_background(face_color);
    std::shared_ptr<Panel> sunken = make_control<Panel>(StableId("cover.well"));
    (*sunken).border_style = BorderStyle::sunken;
    (*sunken).set_requested_bounds({10.0, 10.0, 80.0, 40.0});
    (*fixture.root).add_child(sunken);
    detail::SurfaceTreeAccess::set_automatic_covers(*fixture.window, false);
    (*fixture.window).perform_layout();
    static_cast<void>(fixture.paint_twice());
    const Theme& theme = (*sunken).effective_theme();
    const bool well_opaque = surface_material_opaque(
        theme.resolve(ControlVisualRole::editor, (*sunken).visual_context()).material);
    require(!well_opaque, "the stock editor's well is not an opaque square (it is rounded)");
    FillPainter painted;
    (*fixture.window).paint(painted, Rect{20.0, 20.0, 10.0, 10.0});
    require(holds_colour(painted.fills, face_color),
            "a sunken panel whose well is not opaque covers nothing: the root's face is painted beneath it");
}

// A control whose paint fills its bounds opaquely covers them with no
// report: the backplane and its parent's face are not painted beneath it;
// a partial or translucent fill, or a control declared clear, keeps them.
void test_an_opaque_fill_covers_without_a_report() {
    const Rect inside{20.0, 20.0, 10.0, 10.0};
    FillFixture opaque;
    const std::vector<FillPainter::Fill> covered = opaque.paint(inside);
    require(covered.size() == 1U && covered.front().color == (*opaque.child).colour,
            "an opaque full fill covers the backplane and the parent's face in its damage");
    // The owner's case (2026-12-02): a control repainting every frame
    // covers in that frame, since its new chunk is recorded before covers
    // are decided.
    (*opaque.child).invalidate(invalidation::paint_only);
    const std::uint64_t before = (*opaque.child).paints;
    const std::vector<FillPainter::Fill> repainted = opaque.paint(inside);
    require((*opaque.child).paints == before + 1U && repainted.size() == 1U &&
                repainted.front().color == (*opaque.child).colour,
            "a control repainting covers in that frame: nothing is painted beneath it");
    const std::vector<FillPainter::Fill> settled = opaque.paint(inside);
    require((*opaque.child).paints == before + 1U && settled.size() == 1U &&
                settled.front().color == (*opaque.child).colour,
            "and its replayed chunk keeps covering");

    FillFixture partial;
    (*partial.child).share = 0.5;
    (*partial.child).invalidate(invalidation::paint_only);
    static_cast<void>(partial.fixture.paint_twice());
    require(holds_colour(partial.paint(inside), face_color), "a partial fill keeps the parent's face beneath");

    FillFixture translucent;
    (*translucent.child).colour = Color::rgba(40, 50, 60, 128);
    (*translucent.child).invalidate(invalidation::paint_only);
    static_cast<void>(translucent.fixture.paint_twice());
    require(holds_colour(translucent.paint(inside), face_color), "a translucent fill keeps the parent's face beneath");

    FillFixture clear;
    const InlineStyleResult styled = (*clear.child).set_inline_style("background: transparent");
    require(styled.succeeded() && (*clear.child).declares_clarity(), "background: transparent declares the child clear");
    (*clear.child).invalidate(invalidation::paint_only);
    static_cast<void>(clear.fixture.paint_twice());
    require(holds_colour(clear.paint(inside), face_color), "a control declared clear covers nothing");

    FillFixture without;
    detail::SurfaceTreeAccess::set_automatic_covers(*without.fixture.window, false);
    (*without.child).invalidate(invalidation::paint_only);
    static_cast<void>(without.fixture.paint_twice());
    require(holds_colour(without.paint(inside), face_color), "without automatic covers the parent's face is painted");
}

// Covers are decided from the frame's own recordings: a control that
// covered and repaints translucent is not taken at the cover it had, so
// its parent's face and the child are each painted once, in order.
void test_a_control_repainted_translucent_stops_covering_in_its_frame() {
    const Rect inside{20.0, 20.0, 10.0, 10.0};
    FillFixture fixture;
    (*fixture.child).colour = Color::rgba(40, 50, 60, 128);
    (*fixture.child).invalidate(invalidation::paint_only);
    const std::vector<FillPainter::Fill> fills = fixture.paint(inside);
    std::size_t backplanes = 0U;
    std::size_t faces = 0U;
    std::size_t children = 0U;
    for (const FillPainter::Fill& fill : fills) {
        if (fill.rect == window_rect && !(fill.color == face_color)) ++backplanes;
        if (fill.color == face_color) ++faces;
        if (fill.color == (*fixture.child).colour) ++children;
    }
    require(backplanes <= 1U && faces == 1U && children == 1U && fills.back().color == (*fixture.child).colour,
            "a lost cover paints the parent's face and the child once each, in order, and nothing twice");
}

// Keeps the per-corner rounded clips it is given.
class CornerClipPainter final : public Painter {
public:
    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    void clip_rounded_rect_corners(Rect rect, PaintCornerRadii radii) override {
        boxes.push_back(rect);
        corners.push_back(radii);
    }
    void fill_rect(Rect, Color) override {}
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    void draw_image(ImageId, Rect, double) override {}

    std::vector<Rect> boxes;
    std::vector<PaintCornerRadii> corners;
};

void test_a_per_corner_clip_replays_its_radii() {
    detail::RecordingPainter recorder;
    const Rect box{1.0, 2.0, 30.0, 12.0};
    const PaintCornerRadii radii{1.0, 2.0, 3.0, 4.0};
    recorder.save();
    recorder.clip_rounded_rect_corners(box, radii);
    recorder.fill_rect(box, face_color);
    recorder.restore();
    const std::shared_ptr<const detail::DisplayChunk> chunk = recorder.finish(1U, PaintPlane::control, box);
    CornerClipPainter replayed;
    static_cast<void>(detail::replay_display_chunk(*chunk, replayed));
    require(replayed.boxes == std::vector<Rect>{box} && replayed.corners == std::vector<PaintCornerRadii>{radii},
            "a per-corner rounded clip must replay with each corner's radius in place");
}

// Occluded replay (replay_display_chunk_occluded). The live surface's
// pixels never matter here: the painter answers whether it covers.
std::shared_ptr<LiveSurface> occluder_surface() {
    LiveSurfaceDescription description{};
    description.width = 4U;
    description.height = 4U;
    description.opaque = true;
    return LiveSurface::create(description);
}

void test_a_chunk_finds_its_occluding_surface() {
    const std::shared_ptr<LiveSurface> surface = occluder_surface();
    const Rect sheet{10.0, 10.0, 50.0, 40.0};
    const Rect area{0.0, 0.0, 100.0, 80.0};
    {
        detail::RecordingPainter recorder;
        recorder.fill_rect(area, face_color);
        recorder.draw_live_surface(surface, sheet, 1.0);
        recorder.fill_rect({0.0, 0.0, 4.0, 4.0}, face_color);
        const std::shared_ptr<const detail::DisplayChunk> chunk = recorder.finish(1U, PaintPlane::control, area);
        const std::optional<detail::DisplayOccluder>& found = (*chunk).occluder();
        require(found && (*found).group_start == 1U && (*found).command == 1U && !(*found).clipped,
                "a top-level surface must be the chunk's occluder, hiding what precedes it");
    }
    {
        detail::RecordingPainter recorder;
        recorder.fill_rect(area, face_color);
        recorder.save();
        recorder.clip_rect({20.0, 0.0, 30.0, 80.0});
        recorder.clip_rect({0.0, 15.0, 100.0, 20.0});
        recorder.draw_live_surface(surface, sheet, 1.0);
        recorder.restore();
        const std::shared_ptr<const detail::DisplayChunk> chunk = recorder.finish(1U, PaintPlane::control, area);
        const std::optional<detail::DisplayOccluder>& found = (*chunk).occluder();
        require(found && (*found).group_start == 1U && (*found).command == 4U && (*found).clipped &&
                    (*found).clip == Rect{20.0, 15.0, 30.0, 20.0},
                "a surface in a clipped save must hide from the save on, within its clips");
    }
    {
        detail::RecordingPainter recorder;
        recorder.clip_rect({0.0, 0.0, 50.0, 50.0});
        recorder.fill_rect(area, face_color);
        recorder.draw_live_surface(surface, sheet, 1.0);
        const std::shared_ptr<const detail::DisplayChunk> chunk = recorder.finish(1U, PaintPlane::control, area);
        require(!(*chunk).occluder(), "a surface after a top-level clip must not occlude");
    }
    {
        detail::RecordingPainter recorder;
        recorder.fill_rect(area, face_color);
        recorder.draw_live_surface(surface, sheet, 1.0);
        recorder.translate({5.0, 5.0});
        recorder.draw_live_surface(surface, sheet, 1.0);
        const std::shared_ptr<const detail::DisplayChunk> chunk = recorder.finish(1U, PaintPlane::control, area);
        const std::optional<detail::DisplayOccluder>& found = (*chunk).occluder();
        require(found && (*found).command == 1U,
                "a surface after a top-level translation must not occlude; the one before it still does");
    }
    {
        detail::RecordingPainter recorder;
        recorder.fill_rect(area, face_color);
        recorder.save();
        recorder.clip_rounded_rect(sheet, 4.0);
        recorder.draw_live_surface(surface, sheet, 1.0);
        recorder.restore();
        PaintGroup group{};
        group.bounds = area;
        group.opacity = 0.5;
        recorder.begin_group(group);
        recorder.draw_live_surface(surface, sheet, 1.0);
        recorder.end_group();
        const std::shared_ptr<const detail::DisplayChunk> chunk = recorder.finish(1U, PaintPlane::control, area);
        require(!(*chunk).occluder(), "a surface under a rounded clip or in a paint group must not occlude");
    }
}

// Records what replay asks of it and answers a fixed cover.
class CoverPainter final : public Painter {
public:
    Rect cover{};
    std::vector<std::string> calls;
    std::vector<Rect> clips;

    void save() override { calls.emplace_back("save"); }
    void restore() override { calls.emplace_back("restore"); }
    void translate(Point) override { calls.emplace_back("translate"); }
    void clip_rect(Rect rect) override {
        calls.emplace_back("clip");
        clips.push_back(rect);
    }
    void fill_rect(Rect, Color) override { calls.emplace_back("fill"); }
    void stroke_rect(Rect, Color, double) override { calls.emplace_back("stroke"); }
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    void draw_image(ImageId, Rect, double) override {}
    void draw_live_surface(std::shared_ptr<LiveSurface>, Rect, double) override { calls.emplace_back("surface"); }
    Rect opaque_live_surface_cover(const std::shared_ptr<LiveSurface>&, Rect, double) override { return cover; }
};

void test_occluded_replay_paints_beneath_only_where_it_shows() {
    const std::shared_ptr<LiveSurface> surface = occluder_surface();
    const Rect area{0.0, 0.0, 100.0, 100.0};
    detail::RecordingPainter recorder;
    recorder.fill_rect(area, face_color);
    recorder.stroke_rect(area, face_color, 1.0);
    recorder.draw_live_surface(surface, {20.0, 30.0, 50.0, 40.0}, 1.0);
    const std::shared_ptr<const detail::DisplayChunk> chunk = recorder.finish(1U, PaintPlane::control, area);

    CoverPainter partial;
    partial.cover = {20.0, 30.0, 50.0, 40.0};
    const std::uint64_t replayed = detail::replay_display_chunk_occluded(*chunk, partial, area);
    const std::vector<std::string> band{"save", "clip", "fill", "stroke", "restore"};
    std::vector<std::string> expected;
    for (int index = 0; index < 4; ++index) expected.insert(expected.end(), band.begin(), band.end());
    expected.emplace_back("surface");
    require(partial.calls == expected && replayed == 9U,
            "what lies beneath a partial cover must replay once in each band around it, then the surface");
    const std::vector<Rect> bands{{0.0, 0.0, 100.0, 30.0}, {0.0, 70.0, 100.0, 30.0},
                                  {0.0, 30.0, 20.0, 40.0}, {70.0, 30.0, 30.0, 40.0}};
    require(partial.clips == bands, "the bands must be the clip less the hidden rectangle");

    CoverPainter whole;
    whole.cover = {-10.0, -10.0, 200.0, 200.0};
    require(detail::replay_display_chunk_occluded(*chunk, whole, area) == 1U &&
                whole.calls == std::vector<std::string>{"surface"},
            "nothing beneath a surface covering the clip may replay");

    CoverPainter none;
    require(detail::replay_display_chunk_occluded(*chunk, none, area) == 3U &&
                none.calls == std::vector<std::string>{"fill", "stroke", "surface"},
            "a painter that promises no cover must replay the chunk whole");

    CoverPainter outside;
    outside.cover = {200.0, 200.0, 10.0, 10.0};
    require(detail::replay_display_chunk_occluded(*chunk, outside, area) == 3U,
            "a cover outside the clip must replay the chunk whole");
}

// A box shadow that moved keeps its renderer cache; one that changed size
// does not.
void test_a_moved_shadow_keeps_its_cache() {
    const Rect area{0.0, 0.0, 200.0, 200.0};
    detail::RecordingPainter first;
    first.draw_box_shadow({10.0, 10.0, 80.0, 60.0}, 0.0, {1.5, 2.5}, 6.0, 0.0, face_color);
    const std::shared_ptr<const detail::DisplayChunk> before = first.finish(1U, PaintPlane::control, area);
    const std::shared_ptr<RetainedDrawCache> cache = (*before).commands()[0].retained_cache;
    require(static_cast<bool>(cache), "a recorded shadow must own a cache");

    detail::RecordingPainter moved;
    moved.inherit_caches(before);
    moved.draw_box_shadow({18.0, 4.0, 80.0, 60.0}, 0.0, {1.5, 2.5}, 6.0, 0.0, face_color);
    const std::shared_ptr<const detail::DisplayChunk> after = moved.finish(2U, PaintPlane::control, area);
    require((*after).commands()[0].retained_cache == cache, "a shadow that only moved must keep its cache");

    detail::RecordingPainter resized;
    resized.inherit_caches(after);
    resized.draw_box_shadow({18.0, 4.0, 81.0, 60.0}, 0.0, {1.5, 2.5}, 6.0, 0.0, face_color);
    const std::shared_ptr<const detail::DisplayChunk> grown = resized.finish(3U, PaintPlane::control, area);
    require((*grown).commands()[0].retained_cache != cache, "a shadow that changed size must not keep its cache");
}

// A surface inside a translated, clipped save (as a window's frame records
// each control): the cover is asked in the chunk's coordinates, the bands
// close the save they leave open, and the save is reopened without drawing
// before the surface.
class OffsetCoverPainter final : public Painter {
public:
    Rect cover{};
    Rect asked{};
    std::vector<std::string> calls;

    void save() override { calls.emplace_back("save"); }
    void restore() override { calls.emplace_back("restore"); }
    void translate(Point) override { calls.emplace_back("translate"); }
    void clip_rect(Rect) override { calls.emplace_back("clip"); }
    void fill_rect(Rect, Color) override { calls.emplace_back("fill"); }
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    void draw_image(ImageId, Rect, double) override {}
    void draw_live_surface(std::shared_ptr<LiveSurface>, Rect, double) override { calls.emplace_back("surface"); }
    Rect opaque_live_surface_cover(const std::shared_ptr<LiveSurface>&, Rect destination, double) override {
        asked = destination;
        return cover;
    }
};

void test_a_nested_occluder_reopens_its_saves() {
    const std::shared_ptr<LiveSurface> surface = occluder_surface();
    const Rect area{0.0, 0.0, 100.0, 100.0};
    detail::RecordingPainter recorder;
    recorder.fill_rect(area, face_color);
    recorder.save();
    recorder.translate({10.0, 10.0});
    recorder.clip_rect({0.0, 0.0, 50.0, 50.0});
    recorder.fill_rect({0.0, 0.0, 50.0, 50.0}, face_color);
    recorder.draw_live_surface(surface, {5.0, 5.0, 20.0, 20.0}, 1.0);
    recorder.restore();
    const std::shared_ptr<const detail::DisplayChunk> chunk = recorder.finish(1U, PaintPlane::control, area);
    const std::optional<detail::DisplayOccluder>& found = (*chunk).occluder();
    require(found && (*found).command == 5U && (*found).group_start == 1U && (*found).open_saves == 1U &&
                (*found).offset == Point{10.0, 10.0} && (*found).clipped &&
                (*found).clip == Rect{10.0, 10.0, 50.0, 50.0},
            "a surface in a translated save must carry the translation and its clip in the chunk's coordinates");

    OffsetCoverPainter painter;
    painter.cover = {15.0, 15.0, 20.0, 20.0};
    const std::uint64_t replayed = detail::replay_display_chunk_occluded(*chunk, painter, area);
    require(painter.asked == Rect{15.0, 15.0, 20.0, 20.0}, "the cover must be asked in the chunk's coordinates");
    const std::vector<std::string> band{"save", "clip", "fill", "save", "translate", "clip", "fill", "restore",
                                        "restore"};
    std::vector<std::string> expected;
    for (int index = 0; index < 4; ++index) expected.insert(expected.end(), band.begin(), band.end());
    const std::vector<std::string> tail{"save", "translate", "clip", "surface", "restore"};
    expected.insert(expected.end(), tail.begin(), tail.end());
    require(painter.calls == expected && replayed == 25U,
            "bands must close the save open at the surface, which is then reopened without drawing");
}

void test_painters_sharing_a_provider_share_its_measurement_identity() {
    // Each frame records with a fresh RecordingPainter over the window's provider, so a
    // measurement cache keyed on measurement_identity() must survive across frames, while a
    // painter over another provider, or measuring by estimate, must not match it.
    using detail::RecordingPainter;
    RecordingPainter provider;
    RecordingPainter other_provider;
    RecordingPainter first_frame(&provider);
    RecordingPainter second_frame(&provider);
    RecordingPainter elsewhere(&other_provider);
    RecordingPainter estimating;
    require(first_frame.measurement_identity() == second_frame.measurement_identity(),
            "painters over one provider must share its measurement identity");
    require(first_frame.measurement_identity() == provider.measurement_identity(),
            "a painter must report its provider's measurement identity");
    require(elsewhere.measurement_identity() != first_frame.measurement_identity(),
            "painters over different providers must differ");
    require(estimating.measurement_identity() != first_frame.measurement_identity(),
            "an estimating painter must not match a provider");
}

} // namespace

int main() {
    try {
        test_plane_order_and_exposure_reuse();
        test_local_rebuild_and_generation();
        test_plane_migration_damages_old_and_new_planes();
        test_arrangement_recomposes_every_plane();
        test_invalid_plane_rejection_preserves_state();
        test_disposal_removes_cache_entry_and_returns_idle();
        test_opaque_root_panel_skips_the_backplane();
        test_clear_panel_keeps_the_backplane();
        test_translucent_or_overridden_panels_keep_the_backplane();
        test_opaque_engine_faces_report_their_cover();
        test_a_cover_lost_during_paint_restores_what_it_skipped();
        test_a_nested_cover_starts_the_paint_and_later_siblings_follow();
        test_recorded_covers_follow_the_painter_state();
        test_automatic_covers_follow_the_fills();
        test_an_opaque_fill_covers_without_a_report();
        test_a_control_repainted_translucent_stops_covering_in_its_frame();
        test_a_sunken_panel_covers_as_its_well();
        test_a_per_corner_clip_replays_its_radii();
        test_a_chunk_finds_its_occluding_surface();
        test_occluded_replay_paints_beneath_only_where_it_shows();
        test_a_moved_shadow_keeps_its_cache();
        test_a_nested_occluder_reopens_its_saves();
        test_painters_sharing_a_provider_share_its_measurement_identity();
        std::cout << "gui_forms_display_chunk_tests: all tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "gui_forms_display_chunk_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
