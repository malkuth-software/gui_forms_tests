// The chunk's extent and chunk equality (structure refactor E-2).
// - A recording's extent is the union of what it draws, placed by the
//   translations in force and cut by the clips: a fill, a stroke grown by
//   its half width and a pixel, a box shadow grown by its blur, spread and
//   offset; a translated fill moves; a clipped one is cut; nothing drawn is
//   an empty extent.
// - A transform group bounds what it draws by its mapped bounds.
// - Equality: two recordings of the same calls draw the same; a changed
//   colour, a changed rectangle or a missing command does not; the plane
//   and the logical bounds count.
// - A reset recorder is a fresh one.

#include "gui_forms/display/types/display_types.hpp"
#include "gui_forms/types/engine_types/engine_types.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "src/core/display/chunk/display_chunk.hpp"
#include "src/core/display/recording_painter/recording_painter.hpp"

#include "gui_forms/types/paint_path/paint_path.hpp"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <string_view>

namespace {
using namespace gui_forms;
using detail::DisplayChunk;
using detail::RecordingPainter;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_display_extent_tests: " << message << '\n';
    std::exit(1);
}

std::shared_ptr<const DisplayChunk> finish(RecordingPainter& recorder) {
    return recorder.finish(1U, PaintPlane::control, Rect{0.0, 0.0, 200.0, 100.0});
}

bool extent_is(const DisplayChunk& chunk, Rect expected) {
    const std::optional<Rect>& extent = chunk.extent();
    return extent.has_value() && *extent == expected;
}

void test_extent_follows_the_drawing() {
    const Color red{200, 0, 0, 255};
    {
        RecordingPainter recorder;
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        require(extent_is(*chunk, Rect{}), "nothing drawn is an empty extent");
    }
    {
        RecordingPainter recorder;
        recorder.fill_rect(Rect{10.0, 10.0, 20.0, 10.0}, red);
        recorder.stroke_rect(Rect{50.0, 50.0, 10.0, 10.0}, red, 2.0);
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        require(extent_is(*chunk, Rect{10.0, 10.0, 52.0, 52.0}),
                "a fill and a stroke grown by its half width and a pixel");
    }
    {
        RecordingPainter recorder;
        recorder.save();
        recorder.translate(Point{100.0, 5.0});
        recorder.clip_rect(Rect{0.0, 0.0, 10.0, 10.0});
        recorder.fill_rect(Rect{-5.0, -5.0, 50.0, 50.0}, red);
        recorder.restore();
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        require(extent_is(*chunk, Rect{100.0, 5.0, 10.0, 10.0}), "a translated, clipped fill is moved and cut");
    }
    {
        RecordingPainter recorder;
        PaintTransformGroup group{};
        group.bounds = Rect{0.0, 0.0, 10.0, 10.0};
        group.transform = PaintTransform{2.0, 0.0, 0.0, 2.0, 30.0, 40.0};
        recorder.begin_transform(group);
        recorder.fill_rect(Rect{0.0, 0.0, 10.0, 10.0}, red);
        recorder.end_transform();
        const std::shared_ptr<const DisplayChunk> chunk = finish(recorder);
        require(extent_is(*chunk, Rect{29.0, 39.0, 22.0, 22.0}),
                "a transform group bounds what it draws by its mapped bounds and a pixel");
    }
}

void test_arc_extent() {
    PaintPath ring;
    ring.arc_to(Point{60, 40}, Size{24, 15}, -90, 360);
    ring.close();
    RecordingPainter stroke;
    StrokeStyle pen{};
    pen.width = 6;
    pen.color = Color::rgba(10, 20, 30);
    stroke.stroke_path(ring.view(), pen);
    require(extent_is(*finish(stroke), Rect{32, 21, 56, 38}), "a stroke expands the ellipse, not its angle slots");
    RecordingPainter fill;
    fill.fill_path(ring.view(), pen.color, PolygonFillRule::nonzero);
    require(extent_is(*finish(fill), Rect{35, 24, 50, 32}), "a fill covers both radii and one antialias pixel");
}

void test_equality() {
    const Color red{200, 0, 0, 255};
    const Color blue{0, 0, 200, 255};
    RecordingPainter first;
    first.fill_rect(Rect{10.0, 10.0, 20.0, 10.0}, red);
    first.fill_rect(Rect{40.0, 10.0, 20.0, 10.0}, blue);
    RecordingPainter second;
    second.fill_rect(Rect{10.0, 10.0, 20.0, 10.0}, red);
    second.fill_rect(Rect{40.0, 10.0, 20.0, 10.0}, blue);
    RecordingPainter recoloured;
    recoloured.fill_rect(Rect{10.0, 10.0, 20.0, 10.0}, red);
    recoloured.fill_rect(Rect{40.0, 10.0, 20.0, 10.0}, red);
    RecordingPainter moved;
    moved.fill_rect(Rect{10.0, 10.0, 20.0, 10.0}, red);
    moved.fill_rect(Rect{41.0, 10.0, 20.0, 10.0}, blue);
    RecordingPainter shorter;
    shorter.fill_rect(Rect{10.0, 10.0, 20.0, 10.0}, red);
    RecordingPainter elsewhere;
    elsewhere.fill_rect(Rect{10.0, 10.0, 20.0, 10.0}, red);
    elsewhere.fill_rect(Rect{40.0, 10.0, 20.0, 10.0}, blue);
    const std::shared_ptr<const DisplayChunk> a = finish(first);
    const std::shared_ptr<const DisplayChunk> b = finish(second);
    const std::shared_ptr<const DisplayChunk> c = finish(recoloured);
    const std::shared_ptr<const DisplayChunk> d = finish(moved);
    const std::shared_ptr<const DisplayChunk> e = finish(shorter);
    const std::shared_ptr<const DisplayChunk> f =
        elsewhere.finish(1U, PaintPlane::overlay, Rect{0.0, 0.0, 200.0, 100.0});
    require((*a).draws_same_as(*b), "two recordings of the same calls draw the same");
    require(!(*a).draws_same_as(*c), "a changed colour differs");
    require(!(*a).draws_same_as(*d), "a changed rectangle differs");
    require(!(*a).draws_same_as(*e), "a missing command differs");
    require(!(*a).draws_same_as(*f), "another plane differs");
}

// E-3 fix 4: a reset recorder is a fresh one: after a recording with saves,
// a translation, a clip, a cover and a refused group, a reset recorder's
// empty recording equals a fresh recorder's, its origin is zero and its
// counts are zero.
void test_reset_is_fresh() {
    const Color red{200, 0, 0, 255};
    RecordingPainter used;
    used.set_automatic_cover(true);
    used.save();
    used.translate(Point{7.0, 9.0});
    used.clip_rect(Rect{0.0, 0.0, 30.0, 30.0});
    used.fill_rect(Rect{0.0, 0.0, 30.0, 30.0}, red);
    used.restore();
    used.fill_rect(Rect{0.0, 0.0, 200.0, 100.0}, red);
    used.mark_opaque_cover(Rect{0.0, 0.0, 200.0, 100.0});
    static_cast<void>(finish(used));
    used.save();
    used.translate(Point{3.0, 3.0});
    used.reset(nullptr, DeviceScale{});
    RecordingPainter fresh(nullptr, DeviceScale{});
    require(used.origin() == Point{} && used.command_count() == 0U && used.group_refusals() == 0U &&
                used.stale_image_draws() == 0U && used.deferred_materials() == 0U,
            "a reset recorder starts at the origin with no commands or counts");
    const std::shared_ptr<const DisplayChunk> after_reset = finish(used);
    const std::shared_ptr<const DisplayChunk> from_fresh = finish(fresh);
    require((*after_reset).draws_same_as(*from_fresh) && (*after_reset).opaque_cover() == (*from_fresh).opaque_cover() &&
                (*after_reset).extent() == (*from_fresh).extent(),
            "a reset recorder's empty recording is a fresh one's");
}

} // namespace

int main() {
    test_extent_follows_the_drawing();
    test_arc_extent();
    test_equality();
    test_reset_is_fresh();
    std::cout << "gui_forms_display_extent_tests: all tests passed\n";
    return EXIT_SUCCESS;
}
