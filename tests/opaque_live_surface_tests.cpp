#include "gui_forms/live_surface.hpp"
#include "gui_forms/window.hpp"
#include "src/host/macos/application/front_reuse.hpp"
#include "src/host/macos/application/live_surface_damage.hpp"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <vector>

namespace {
using namespace gui_forms;

void require(const bool condition, const char* message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}

void description_and_frame_lifetime() {
    const LiveSurfaceDescription defaults{};
    require(!defaults.opaque, "opaque defaults false");
    const std::shared_ptr<LiveSurface> surface = LiveSurface::create(
        {.width = 2U, .height = 2U, .opaque = true});
    require(surface && (*surface).snapshot().description.opaque, "create preserves opaque");
    LiveSurfaceWriteLease write = (*surface).try_acquire_write();
    require(static_cast<bool>(write), "write lease acquired");
    for (std::byte& pixel : write.pixels()) pixel = std::byte{255};
    require(write.publish() != 0U, "opaque frame published");
    const LiveSurfaceFrame old_frame = (*surface).acquire_latest();
    require(old_frame.opaque(), "frame holds opaque promise");
    require(!(*surface).reconfigure({.opaque = false}), "invalid reconfigure refused");
    require((*surface).snapshot().description.opaque, "refusal preserves promise");
    require((*surface).reconfigure({.width = 3U, .height = 2U}), "reconfigure to translucent");
    require(!(*surface).snapshot().description.opaque, "snapshot follows reconfigure");
    require(old_frame.opaque() && old_frame.width() == 2U, "old frame keeps its own description");
    write = (*surface).try_acquire_write();
    require(static_cast<bool>(write), "replacement write lease acquired");
    require(write.publish() != 0U, "translucent frame published");
    const LiveSurfaceFrame new_frame = (*surface).acquire_latest();
    require(!new_frame.opaque(), "replacement frame is translucent");
    require((*surface).reconfigure({.width = 2U, .height = 3U, .opaque = true}), "reconfigure to opaque");
    require((*surface).snapshot().description.opaque, "reconfigure preserves true");
    const LiveSurfaceFrame empty{};
    require(!empty.opaque(), "empty frame grants no coverage");
}

void format_and_frame_lifetime() {
    // One format on every host (SK2): premultiplied BGRA8.
    constexpr LiveSurfacePixelFormat format = LiveSurfacePixelFormat::bgra32_premultiplied_srgb;
    const LiveSurfaceDescription defaults{};
    require(defaults.pixel_format == format, "BGRA is the default");
    require(native_live_surface_pixel_format() == format, "native query before attachment");
    const std::shared_ptr<LiveSurface> surface = LiveSurface::create(
        {.width = 2U, .height = 2U, .pixel_format = format, .opaque = true});
    require(surface && (*surface).snapshot().description.pixel_format == format, "create round trips format");
    LiveSurfaceWriteLease write = (*surface).try_acquire_write();
    require(static_cast<bool>(write), "format write acquired");
    const LiveSurfaceDescription next{.width = 2U, .height = 2U, .pixel_format = format};
    require(!(*surface).reconfigure(next), "active writer prevents redescribing");
    for (std::byte& value : write.pixels()) value = std::byte{255};
    require(write.publish() != 0U, "format frame published");
    const LiveSurfaceFrame old = (*surface).acquire_latest();
    require(old.pixel_format() == format, "frame has producer format");
    require((*surface).reconfigure(next), "same size description change accepted");
    require(old.pixel_format() == format && old.opaque(), "old lease keeps format and alpha promise");
    write = (*surface).try_acquire_write();
    require(static_cast<bool>(write), "replacement write acquired");
    require(write.publish() != 0U, "replacement published");
    const LiveSurfaceFrame current = (*surface).acquire_latest();
    require(current.pixel_format() == format && !current.opaque(), "new frame has new description");
    const LiveSurfaceDescription invalid{.width = 2U, .height = 2U,
        .pixel_format = static_cast<LiveSurfacePixelFormat>(1)};
    require(!LiveSurface::create(invalid) && !(*surface).reconfigure(invalid),
            "the former RGBA value and any other unknown format are rejected");
    require((*surface).snapshot().description.pixel_format == format && !(*surface).snapshot().description.opaque,
            "invalid format preserves state");
    const std::shared_ptr<Control> root = make_control<Control>(StableId("native-query"));
    Window window(root, {2.0, 2.0});
    window.perform_layout();
    require(window.queue_live_surface_presentation(root, surface), "format surface attached");
    require(native_live_surface_pixel_format() == format, "native query after attachment");
}

void damage_coverage() {
    const Rect dirty{0.0, 0.0, 10.0, 8.0};
    const std::array<Rect, 2> adjacent{{{0.0, 0.0, 4.0, 8.0}, {4.0, 0.0, 6.0, 8.0}}};
    require(detail::opaque_live_damage_covers(dirty, 1.0, adjacent, true, false), "union covers live-only damage");
    require(!detail::opaque_live_damage_covers(dirty, 1.0, adjacent, true, true), "retained damage requires paint");
    require(!detail::opaque_live_damage_covers(dirty, 1.0, adjacent, false, false), "first frame/resize/recovery requires paint");
    require(!detail::opaque_live_damage_covers(dirty, 1.0, {}, true, false), "translucent/absent frames cannot cover damage");
    const std::array<Rect, 4> hole{{{0.0, 0.0, 10.0, 2.0}, {0.0, 6.0, 10.0, 2.0},
                                  {0.0, 2.0, 2.0, 4.0}, {8.0, 2.0, 2.0, 4.0}}};
    require(!detail::opaque_live_damage_covers(dirty, 1.0, hole, true, false), "overlay hole is not bounding-box coverage");
    require(detail::opaque_live_damage_covers({0.0, 0.0, 10.0, 2.0}, 1.0, hole, true, false), "damage outside overlay remains covered");
    const std::array<Rect, 3> overlapping{{{0.0, 0.0, 6.0, 8.0}, {3.0, 0.0, 7.0, 4.0}, {3.0, 4.0, 7.0, 4.0}}};
    require(detail::opaque_live_damage_covers(dirty, 1.0, overlapping, true, false), "overlap and vertical union cover");
    const double scale = 1.25;
    const Rect fraction{0.1, 0.1, 7.8, 7.8};
    const std::array<Rect, 1> insufficient{{detail::opaque_live_clip(fraction, scale)}};
    require(!detail::opaque_live_damage_covers(fraction, scale, insufficient, true, false), "fractional boundary cannot promise outward pixels");
    const std::array<Rect, 1> complete{{detail::opaque_live_clip({0.0, 0.0, 8.0, 8.0}, scale)}};
    require(detail::opaque_live_damage_covers(fraction, scale, complete, true, false), "fractional damage rounds outward to covered device pixels");
    const std::array<Rect, 2> fractional_gap{{detail::opaque_live_clip({0.0, 0.0, 3.9, 8.0}, scale),
                                           detail::opaque_live_clip({4.1, 0.0, 3.9, 8.0}, scale)}};
    require(!detail::opaque_live_damage_covers({0.0, 0.0, 8.0, 8.0}, scale, fractional_gap, true, false), "subpixel overlay gap is not rounded away");
    require(!detail::opaque_live_damage_covers(dirty, 0.0, adjacent, true, false), "invalid scale refused");
    require(detail::opaque_live_clip(dirty, std::numeric_limits<double>::infinity()).empty(), "nonfinite scale refused");
}

void refreshed_presentations(const LiveSurfacePixelFormat format) {
    const std::shared_ptr<Control> root = make_control<Control>(StableId("root"));
    const std::shared_ptr<Control> first = make_control<Control>(StableId("first"));
    const std::shared_ptr<Control> second = make_control<Control>(StableId("second"));
    const std::shared_ptr<Control> overlay = make_control<Control>(StableId("overlay"));
    (*first).set_requested_bounds({0.0, 0.0, 4.0, 8.0});
    (*second).set_requested_bounds({4.0, 0.0, 4.0, 8.0});
    (*overlay).set_requested_bounds({0.0, 0.0, 4.0, 8.0});
    (*overlay).set_paint_plane(PaintPlane::overlay);
    (*overlay).visible = false;
    (*root).add_child(first);
    (*root).add_child(second);
    (*root).add_child(overlay);
    Window window(root, {8.0, 8.0});
    window.perform_layout();
    const std::shared_ptr<LiveSurface> surface_a = LiveSurface::create({.width = 4U, .height = 8U, .pixel_format = format, .opaque = true});
    const std::shared_ptr<LiveSurface> surface_b = LiveSurface::create({.width = 4U, .height = 8U, .pixel_format = format, .opaque = true});
    require(surface_a && surface_b, "retry surfaces created");
    LiveSurfaceWriteLease write_a = (*surface_a).try_acquire_write();
    LiveSurfaceWriteLease write_b = (*surface_b).try_acquire_write();
    require(write_a && write_b, "retry write leases acquired");
    for (std::byte& value : write_a.pixels()) value = std::byte{255};
    for (std::byte& value : write_b.pixels()) value = std::byte{255};
    const std::uint64_t generation_a = write_a.publish();
    const std::uint64_t generation_b = write_b.publish();
    require(generation_a != 0U && generation_b != 0U, "initial generations published");
    require(window.queue_live_surface_presentation(first, surface_a), "first registered");
    require(window.queue_live_surface_presentation(second, surface_b), "second registered");
    require(window.take_live_surface_presentations().size() == 2U, "initial batch sampled");
    require(window.take_live_surface_presentations().empty(), "unchanged drain stays empty by default");
    // A failed to present; only B changes before the retry.
    write_b = (*surface_b).try_acquire_write(true);
    require(static_cast<bool>(write_b), "second replacement acquired");
    require(write_b.publish() != 0U, "only second advances");
    const std::vector<LiveSurfacePresentation> retry = window.take_live_surface_presentations(true);
    require(retry.size() == 2U, "refresh retains unchanged failed surface A");
    (*overlay).visible = true;
    (*second).visible = false;
    window.perform_layout();
    require(window.take_live_surface_presentations(true).empty(), "refresh discards newly covered and hidden surfaces");
}
void publish_damage(LiveSurface& surface, const Rect damage) {
    LiveSurfaceWriteLease write = surface.try_acquire_write(true);
    require(static_cast<bool>(write), "damage write acquired");
    require(write.publish(damage) != 0U, "damage published");
}

void presentation_region() {
    const std::shared_ptr<LiveSurface> surface = LiveSurface::create(
        {.width = 100U, .height = 50U, .opaque = true});
    require(static_cast<bool>(surface), "region surface created");
    const Rect full{0.0, 0.0, 100.0, 50.0};
    const int presenter{};
    const int other{};
    publish_damage(*surface, {10.0, 10.0, 5.0, 5.0});
    require((*surface).acquire_for_presentation(&presenter).damage() == full, "first take is the whole surface");
    require((*surface).acquire_for_presentation(&presenter).damage().empty(), "nothing published since the take");

    publish_damage(*surface, {10.0, 10.0, 5.0, 5.0});
    publish_damage(*surface, {40.0, 20.0, 2.0, 3.0});
    require((*surface).acquire_latest().damage() == Rect(40.0, 20.0, 2.0, 3.0), "acquire_latest reads the newest publication");
    require((*surface).acquire_latest().damage() == Rect(40.0, 20.0, 2.0, 3.0), "acquire_latest never consumes");
    const LiveSurfaceFrame merged = (*surface).acquire_for_presentation(&presenter);
    require(merged.damage() == Rect(10.0, 10.0, 32.0, 13.0), "unpresented publications merge into one region");
    require(merged.generation() == 3U, "region and frame are taken together");
    require((*surface).acquire_for_presentation(&presenter).damage().empty(), "taking validates the region");

    publish_damage(*surface, {1.0, 1.0, 1.0, 1.0});
    require((*surface).acquire_for_presentation(&other).damage() == full, "another presenter copies everything");
    require((*surface).acquire_for_presentation(&presenter).damage() == full, "so does the presenter it displaced");
    publish_damage(*surface, {200.0, 0.0, 5.0, 5.0});
    require((*surface).acquire_for_presentation(&presenter).damage() == full, "outside damage is the whole surface");

    // The same description again changes nothing: the buffers, the frame,
    // its generation and the epoch stay, and the presenter's region is the
    // one published since its last tick.
    const LiveSurfaceSnapshot before = (*surface).snapshot();
    publish_damage(*surface, {20.0, 20.0, 5.0, 5.0});
    const LiveSurfaceSnapshot published = (*surface).snapshot();
    require((*surface).reconfigure({.width = 100U, .height = 50U, .opaque = true}),
            "an unchanged description is accepted");
    const LiveSurfaceSnapshot unchanged = (*surface).snapshot();
    require(unchanged.epoch == before.epoch && unchanged.published_generation == published.published_generation &&
                unchanged.publishes == published.publishes && !unchanged.carries_previous_frame &&
                unchanged.free_buffers == published.free_buffers,
            "an unchanged description keeps the epoch, the generation and the buffers");
    const LiveSurfaceFrame kept = (*surface).acquire_for_presentation(&presenter);
    require(kept && kept.generation() == published.published_generation &&
                kept.damage() == Rect{20.0, 20.0, 5.0, 5.0},
            "the presenter still takes only what was published since its last tick");
    // A real change (two buffers instead of the default) replaces them.
    require((*surface).reconfigure({.width = 100U, .height = 50U, .buffer_count = 2U, .opaque = true}),
            "reconfigured");
    require((*surface).snapshot().epoch == before.epoch + 1U, "a changed description starts a new epoch");
    // The previous epoch's frame carries over, whole, until the new epoch
    // publishes; a presenter scales it rather than showing nothing.
    const LiveSurfaceFrame carried = (*surface).acquire_for_presentation(&presenter);
    require(carried && carried.damage() == full && (*surface).snapshot().carries_previous_frame,
            "the previous frame carries over whole before the new epoch publishes");
    publish_damage(*surface, {1.0, 1.0, 1.0, 1.0});
    require((*surface).acquire_for_presentation(&presenter).damage() == full, "reconfigured surface is whole");
}

bool all_damage_limited(const std::vector<LiveSurfacePresentation>& presentations, const bool expected) {
    for (const LiveSurfacePresentation& presentation : presentations) {
        if (presentation.damage_limited != expected) return false;
    }
    return !presentations.empty();
}

void overlay_presentations() {
    const std::shared_ptr<Control> root = make_control<Control>(StableId("scene.root"));
    const std::shared_ptr<Control> scene = make_control<Control>(StableId("scene"));
    const std::shared_ptr<Control> capsule = make_control<Control>(StableId("capsule"));
    (*scene).set_requested_bounds({0.0, 0.0, 100.0, 80.0});
    (*capsule).set_requested_bounds({10.0, 10.0, 20.0, 10.0});
    (*capsule).set_paint_plane(PaintPlane::overlay);
    (*root).add_child(scene);
    (*root).add_child(capsule);
    Window window(root, {100.0, 80.0});
    window.perform_layout();
    const std::shared_ptr<LiveSurface> surface = LiveSurface::create(
        {.width = 100U, .height = 80U, .opaque = true});
    require(static_cast<bool>(surface), "scene surface created");
    publish_damage(*surface, {});
    require(window.queue_live_surface_presentation(scene, surface), "scene registered");

    const std::vector<LiveSurfacePresentation> placed = window.take_live_surface_presentations();
    require(placed.size() == 4U && all_damage_limited(placed, false), "first placement copies complete fragments");
    require(window.take_live_surface_presentations().empty(), "a static overlay does not re-present an unchanged surface");

    publish_damage(*surface, {50.0, 50.0, 5.0, 5.0});
    const std::vector<LiveSurfacePresentation> changed = window.take_live_surface_presentations();
    require(changed.size() == 4U && all_damage_limited(changed, true), "same placement permits region copies");

    (*capsule).set_requested_bounds({30.0, 10.0, 20.0, 10.0});
    window.perform_layout();
    // The raster keeps the unchanged frame around the overlay and the
    // overlay paints where it went: the frame is offered once, for the clip
    // the overlay left, and copied there only.
    const std::vector<LiveSurfacePresentation> moved = window.take_live_surface_presentations();
    require(moved.size() == 1U && all_damage_limited(moved, true) &&
                moved.front().clip == Rect(0.0, 10.0, 30.0, 10.0) &&
                moved.front().uncovered == Rect(10.0, 10.0, 20.0, 10.0) &&
                moved.front().copy_region({}) == Rect(10.0, 10.0, 20.0, 10.0),
            "a moved overlay re-presents only the area it left");
    require(window.take_live_surface_presentations().empty(), "the moved overlay settles");
    require(all_damage_limited(window.take_live_surface_presentations(true), false), "retries copy complete clips");

    (*capsule).visible = false;
    window.perform_layout();
    const std::vector<LiveSurfacePresentation> uncovered = window.take_live_surface_presentations();
    require(uncovered.size() == 1U && all_damage_limited(uncovered, true) &&
                uncovered.front().clip == Rect(0.0, 0.0, 100.0, 80.0) &&
                uncovered.front().uncovered == Rect(30.0, 10.0, 20.0, 10.0),
            "a removed overlay is offered once, for the area it left");

    (*scene).visible = false;
    require(window.take_live_surface_presentations().empty(), "hidden surface is not presented");
    (*scene).visible = true;
    const std::vector<LiveSurfacePresentation> shown = window.take_live_surface_presentations();
    require(shown.size() == 1U && all_damage_limited(shown, false), "a re-shown surface copies completely");
}

// The live lane never draws beneath an overlay, so each new frame must leave
// the share of the overlay it changed as retained damage, and nothing more.
void overlay_share_of_new_frames() {
    const std::shared_ptr<Control> root = make_control<Control>(StableId("tank.root"));
    const std::shared_ptr<Control> scene = make_control<Control>(StableId("tank"));
    const std::shared_ptr<Control> capsule = make_control<Control>(StableId("tank.capsule"));
    (*scene).set_requested_bounds({0.0, 0.0, 100.0, 80.0});
    (*capsule).set_requested_bounds({10.0, 10.0, 20.0, 10.0});
    (*capsule).set_paint_plane(PaintPlane::overlay);
    (*root).add_child(scene);
    (*root).add_child(capsule);
    Window window(root, {100.0, 80.0});
    window.perform_layout();
    static_cast<void>(window.take_damage());
    // One surface pixel per window point.
    const std::shared_ptr<LiveSurface> surface = LiveSurface::create(
        {.width = 100U, .height = 80U, .opaque = true});
    require(static_cast<bool>(surface), "tank surface created");
    publish_damage(*surface, {});
    require(window.queue_live_surface_presentation(scene, surface), "tank registered");

    require(!window.take_live_surface_presentations().empty(), "first frame presented");
    require(window.take_damage().bounds() == Rect(10.0, 10.0, 20.0, 10.0),
            "a first frame damages the whole share beneath the overlay");

    publish_damage(*surface, {50.0, 50.0, 5.0, 5.0});
    require(!window.take_live_surface_presentations().empty(), "distant change presented");
    require(window.take_damage().empty(), "a change away from the overlay leaves it retained");

    publish_damage(*surface, {12.0, 12.0, 4.0, 3.0});
    require(!window.take_live_surface_presentations().empty(), "change beneath presented");
    require(window.take_damage().bounds() == Rect(11.0, 11.0, 6.0, 5.0),
            "a change beneath the overlay damages that share, widened one pixel");

    // A skipped generation's damage is folded into the next (the surface
    // keeps the window's rectangle round every change until the window
    // takes it), so it is known: skipped changes away from the overlay
    // leave it retained, and changes beneath it damage the share their
    // rectangle reaches.
    publish_damage(*surface, {50.0, 50.0, 5.0, 5.0});
    publish_damage(*surface, {60.0, 60.0, 5.0, 5.0});
    require(!window.take_live_surface_presentations().empty(), "skipped generation presented");
    require(window.take_damage().empty(), "skipped changes away from the overlay leave it retained");

    publish_damage(*surface, {12.0, 12.0, 4.0, 3.0});
    publish_damage(*surface, {14.0, 13.0, 4.0, 3.0});
    require(!window.take_live_surface_presentations().empty(), "skipped change beneath presented");
    require(window.take_damage().bounds() == Rect(11.0, 11.0, 8.0, 6.0),
            "skipped changes beneath the overlay damage their folded share, widened one pixel");

    require(window.take_live_surface_presentations().empty(), "an unchanged frame is not presented");
    require(window.take_damage().empty(), "an unchanged frame damages nothing");
}

void host_region_helpers() {
    // 1:1 at scale 2: a 400-pixel surface in a 200-point destination.
    const Rect destination{10.0, 20.0, 200.0, 100.0};
    require(detail::live_damage_in_window({100.0, 50.0, 10.0, 4.0}, destination, 400U, 200U, 2.0) ==
                Rect(59.5, 44.5, 6.0, 3.0), "region maps through destination with one-pixel widening");
    require(detail::live_damage_in_window({0.0, 0.0, 400.0, 200.0}, destination, 400U, 200U, 2.0) == destination,
            "whole region is clamped to the destination");
    require(detail::live_damage_in_window({}, destination, 400U, 200U, 2.0).empty(), "empty region maps to nothing");

    // Live fragments around an overlay leave exactly the overlay uncovered.
    const std::array<Rect, 4> fragments{{{0.0, 0.0, 10.0, 2.0}, {0.0, 6.0, 10.0, 2.0},
                                         {0.0, 2.0, 2.0, 4.0}, {8.0, 2.0, 2.0, 4.0}}};
    std::vector<Rect> uncovered;
    detail::append_uncovered_live_damage({0.0, 0.0, 10.0, 8.0}, 1.0, fragments, uncovered);
    require(uncovered.size() == 1U && uncovered[0] == Rect(2.0, 2.0, 6.0, 4.0), "bounding box retains only the overlay");
    uncovered.clear();
    detail::append_uncovered_live_damage({0.0, 0.0, 10.0, 2.0}, 1.0, fragments, uncovered);
    require(uncovered.empty(), "covered dirty rectangle needs no retained painting");
    detail::append_uncovered_live_damage({0.0, 0.0, 3.0, 3.0}, 1.0, {}, uncovered);
    require(uncovered.size() == 1U && uncovered[0] == Rect(0.0, 0.0, 3.0, 3.0), "no live clips leave everything");
    std::vector<Rect> scattered;
    for (int index = 0; index < 40; ++index) {
        const double offset = static_cast<double>(index * 2 + 1);
        scattered.push_back({offset, offset, 1.0, 1.0});
    }
    uncovered.clear();
    detail::append_uncovered_live_damage({0.0, 0.0, 100.0, 100.0}, 1.0, scattered, uncovered);
    require(uncovered.size() == 1U && uncovered[0] == Rect(0.0, 0.0, 100.0, 100.0),
            "fragment overflow falls back to the whole dirty rectangle");
    // AppKit's one coalesced rectangle over two distant changes: on a reusable
    // raster only the parts beneath live surfaces stay retained damage.
    const std::array<Rect, 1> coalesced{{{10.0, 10.0, 370.0, 270.0}}};
    std::vector<Rect> kept;
    detail::append_within_live_destinations(coalesced, {}, kept);
    require(kept.empty(), "without live surfaces AppKit's request is a copy only");
    const std::array<Rect, 2> destinations{{{0.0, 0.0, 100.0, 80.0}, {500.0, 500.0, 10.0, 10.0}}};
    detail::append_within_live_destinations(coalesced, destinations, kept);
    require(kept.size() == 1U && kept[0] == Rect(10.0, 10.0, 90.0, 70.0),
            "the request is kept only beneath a live surface");
}
// One present carries one frame (the class: a presenter flushes less than the
// region its draw copies, so the screen shows a new frame inside the flush
// beside an older one outside it). A model presenter, as the macOS view
// works: its display-link tick asks the flush for a region, its draw takes
// the frame (acquire_for_presentation), copies the frame's changed region
// into its raster when the flush covers it whole (live_region_flushed) and
// otherwise gives the frame back (decline_presentation), and the flush
// copies the raster to the screen inside the requested region only. Each
// surface pixel records the generation that last wrote it; after every
// present the screen must equal one published frame.
struct GenerationModel final {
    static constexpr std::uint32_t width = 16U;
    static constexpr std::uint32_t height = 8U;
    std::shared_ptr<LiveSurface> surface;
    std::vector<std::uint64_t> content = std::vector<std::uint64_t>(width * height, 0U);
    std::vector<std::vector<std::uint64_t>> frames = std::vector<std::vector<std::uint64_t>>(1U, content);
    std::vector<std::uint64_t> raster = content;
    std::vector<std::uint64_t> screen = content;
    std::uint64_t shown{};
    int presenter{};
    const Rect destination{0.0, 0.0, static_cast<double>(width), static_cast<double>(height)};

    static bool inside(const Rect rect, const std::uint32_t x, const std::uint32_t y) {
        const double cx = static_cast<double>(x) + 0.5;
        const double cy = static_cast<double>(y) + 0.5;
        const bool result = cx > rect.x && cx < rect.right() && cy > rect.y && cy < rect.bottom();
        return result;
    }

    std::uint64_t publish(const Rect damage) {
        LiveSurfaceWriteLease write = (*surface).try_acquire_write(true);
        require(static_cast<bool>(write), "a model frame is written");
        const std::uint64_t generation = write.publish(damage);
        require(generation == frames.size(), "generations count publications");
        for (std::uint32_t y = 0U; y < height; ++y) {
            for (std::uint32_t x = 0U; x < width; ++x) {
                if (inside(damage, x, y)) content[y * width + x] = generation;
            }
        }
        frames.push_back(content);
        return generation;
    }

    // The tick's request: the folded damage, read without taking it.
    [[nodiscard]] Rect request() const {
        const Rect folded = (*surface).pending_presentation_damage(&presenter);
        const Rect changed = detail::live_damage_in_window(folded, destination, width, height, 1.0);
        const Rect result = changed.empty() ? destination : Rect::intersection(destination, changed);
        return result;
    }

    // The draw and its flush; a publication may land between the tick and
    // the draw (`landing`). Returns whether the frame taken was shown.
    bool present(const Rect requested, const Rect landing = {}) {
        if (!landing.empty()) static_cast<void>(publish(landing));
        LiveSurfaceFrame frame = (*surface).acquire_for_presentation(&presenter);
        if (!frame) return false;
        const Rect changed = Rect::intersection(
            destination, detail::live_damage_in_window(frame.damage(), destination, width, height, 1.0));
        const std::array<Rect, 1> flushed{requested};
        if (!detail::live_region_flushed(changed, flushed)) {
            (*surface).decline_presentation(&presenter, frame);
            return false;
        }
        const std::vector<std::uint64_t>& pixels = frames[frame.generation()];
        for (std::uint32_t y = 0U; y < height; ++y) {
            for (std::uint32_t x = 0U; x < width; ++x) {
                if (inside(changed, x, y)) raster[y * width + x] = pixels[y * width + x];
                if (inside(requested, x, y)) screen[y * width + x] = raster[y * width + x];
            }
        }
        shown = frame.generation();
        return true;
    }

    [[nodiscard]] bool screen_is_one_frame() const {
        const bool result = screen == frames[shown];
        return result;
    }
};

void one_present_carries_one_frame() {
    GenerationModel model;
    model.surface = LiveSurface::create({.width = GenerationModel::width, .height = GenerationModel::height,
                                         .buffer_count = 4U, .opaque = true});
    require(static_cast<bool>(model.surface), "model surface created");
    static_cast<void>(model.publish(model.destination));
    require(model.present(model.request()) && model.screen_is_one_frame(), "the first frame is shown whole");

    // A frame skipped between two presents: generation 2 changes the left
    // columns, generation 3 only the right ones. The newest frame's own
    // damage does not reach the left columns the draw copies.
    static_cast<void>(model.publish({0.0, 0.0, 4.0, 8.0}));
    static_cast<void>(model.publish({12.0, 0.0, 4.0, 8.0}));
    const Rect newest_only = Rect::intersection(
        model.destination, detail::live_damage_in_window((*model.surface).acquire_latest().damage(),
                                                         model.destination, GenerationModel::width,
                                                         GenerationModel::height, 1.0));
    const Rect folded = model.request();
    require(!detail::live_region_flushed(folded, std::array<Rect, 1>{newest_only}),
            "the newest frame's own damage would flush only part of the copied region");
    require(model.present(folded) && model.shown == 3U && model.screen_is_one_frame(),
            "the folded request shows the frame after a skipped one whole");
    require((*model.surface).pending_presentation_damage(&model.presenter).empty(), "and the region is taken");

    // A publication lands between the tick's request and the draw: the frame
    // reaches outside the flush, is given back and shown whole next time.
    static_cast<void>(model.publish({0.0, 0.0, 2.0, 2.0}));
    const Rect early = model.request();
    require(!model.present(early, {10.0, 4.0, 3.0, 3.0}) && model.shown == 3U && model.screen_is_one_frame(),
            "a frame the flush cannot cover whole is not shown in it");
    const Rect again = model.request();
    require(again.contains(Rect{0.0, 0.0, 2.0, 2.0}) && again.contains(Rect{10.0, 4.0, 3.0, 3.0}),
            "the declined region is taken again with what landed");
    require(model.present(again) && model.shown == 5U && model.screen_is_one_frame(),
            "and the next flush shows the newest frame whole");

    // Many presents, each after a run of skipped frames in different places.
    for (std::uint32_t round = 0U; round < 24U; ++round) {
        const double column = static_cast<double>((round * 5U) % 14U);
        static_cast<void>(model.publish({column, 0.0, 2.0, 3.0}));
        static_cast<void>(model.publish({13.0 - column, 5.0, 3.0, 3.0}));
        require(model.present(model.request()) && model.screen_is_one_frame(),
                "every present after skipped frames shows a single generation");
    }
}

} // namespace

// The macOS host's copy-only draw (a reveal or exposure with nothing owed)
// needs the front it copies to be the last presentation at the view's size
// and scale in the model's current epoch, with nothing pending.
void front_reuse_rule() {
    detail::FrontReuse held{};
    held.raster_has_content = true;
    held.front_matches_extent = true;
    held.front_surface_epoch = 3U;
    held.surface_epoch = 3U;
    held.lease_clean = true;
    require(detail::front_held(held), "a presented front at the view's extent is held");
    require(detail::copy_only_draw(held, false, false), "with nothing pending a draw is a copy");
    require(!detail::copy_only_draw(held, true, false),
            "pending damage (a failed or discarded candidate keeps it) repaints");
    require(!detail::copy_only_draw(held, false, true), "a pending live frame composes");
    detail::FrontReuse lost = held;
    lost.live_region_lost = true;
    require(detail::front_held(lost) && !detail::copy_only_draw(lost, false, false),
            "a lost live region is not copied as it stands");
    detail::FrontReuse resized = held;
    resized.front_matches_extent = false;
    require(!detail::front_held(resized) && !detail::copy_only_draw(resized, false, false),
            "a front of another size or scale repaints");
    detail::FrontReuse epoch = held;
    epoch.surface_epoch = 4U;
    require(!detail::front_held(epoch) && !detail::copy_only_draw(epoch, false, false),
            "a front of an earlier surface epoch repaints");
    detail::FrontReuse unpresented = held;
    unpresented.front_surface_epoch = 0U;
    unpresented.surface_epoch = 0U;
    require(!detail::front_held(unpresented), "a front with no presented receipt is not held");
    detail::FrontReuse empty = held;
    empty.raster_has_content = false;
    require(!detail::front_held(empty), "a reallocated backing is not held");

    // The invalidation overlay's fade: a draw inside the areas its tick
    // asked for presents the overlay again and paints nothing, even while
    // the model owes damage elsewhere (that damage asks for its own draw).
    detail::FrontReuse owing = held;
    owing.lease_clean = false;
    require(!detail::copy_only_draw(owing, false, false), "a front with damage owed is no plain copy");
    require(detail::overlay_fade_draw(owing, false, false, true),
            "a draw the overlay's fade asked for paints nothing while the front is held");
    require(!detail::overlay_fade_draw(owing, false, false, false), "a draw outside the fade's areas is no fade");
    require(!detail::overlay_fade_draw(owing, true, false, true), "the host's own pending damage repaints");
    require(!detail::overlay_fade_draw(owing, false, true, true), "a pending live frame composes");
    require(!detail::overlay_fade_draw(resized, false, false, true) && !detail::overlay_fade_draw(epoch, false, false, true) &&
                !detail::overlay_fade_draw(empty, false, false, true) && !detail::overlay_fade_draw(lost, false, false, true),
            "a fade draw over a front that is not held, or with a lost live region, repaints");
    const std::array<Rect, 2> bands{Rect{10.0, 10.0, 100.0, 2.0}, Rect{10.0, 12.0, 2.0, 40.0}};
    require(detail::inside_overlay_fade(Rect{10.0, 10.0, 100.0, 2.0}, bands), "a requested band is inside the fade");
    require(detail::inside_overlay_fade(Rect{10.0, 10.0, 2.0, 42.0}, bands),
            "AppKit's coalesced rectangle over two bands is inside the fade");
    require(!detail::inside_overlay_fade(Rect{10.0, 10.0, 100.0, 42.0}, bands),
            "a rectangle reaching past the bands is no fade");
    detail::FrontReuse owed = held;
    owed.lease_clean = false;
    require(!detail::front_held(owed) && !detail::copy_only_draw(owed, false, false),
            "damage the model still owes repaints");

    // A presented paint settles the host's kept damage when the model takes
    // its receipt, or when the receipt repaints the revision already
    // presented in the current epoch (the model refuses the repeat; kept,
    // the damage repainted on every overlay fade tick and the window never
    // rested).
    require(detail::presented_paint_settles(true, 7U, 3U, 7U, 3U), "an accepted receipt settles the damage");
    require(detail::presented_paint_settles(false, 7U, 3U, 7U, 3U),
            "a refused repaint of the presented revision settles the damage");
    require(!detail::presented_paint_settles(false, 6U, 3U, 7U, 3U), "an older refused receipt settles nothing");
    require(!detail::presented_paint_settles(false, 7U, 2U, 7U, 3U),
            "a refused receipt of an earlier epoch settles nothing");
    require(!detail::presented_paint_settles(false, 0U, 3U, 0U, 3U), "an empty receipt settles nothing");
}

int main() {
    description_and_frame_lifetime();
    front_reuse_rule();
    presentation_region();
    one_present_carries_one_frame();
    overlay_presentations();
    overlay_share_of_new_frames();
    host_region_helpers();
    format_and_frame_lifetime();
    damage_coverage();
    refreshed_presentations(LiveSurfacePixelFormat::bgra32_premultiplied_srgb);
    return 0;
}
