// The hit partition (part_shape.hpp; the owner's rules of 2026-12-15),
// held to what does not depend on the touch scoring, which the owner is
// still settling. The classes hunted:
// - an invisible click: a click (or a pen, treated as one) owned by
//   anything but the topmost target drawing the point, or by anything
//   where nothing is drawn;
// - a touch that overrides a direct hit, or selects a hidden target or one
//   whose owned padding does not hold the point;
// - geometry that breaks its rules: a padded box other than the box grown
//   by owned_hit_padding, an assigned region that leaves the padded box or
//   the room, or misses the box;
// - a scorer that does not plug in: select_touch_target with another
//   scorer, or none, must still keep direct hits absolute.
// Random layouts are swept on a grid of points.

#include "gui_forms/engine/part_shape/part_shape.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <span>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}

// A fixed linear congruential sequence: the same layouts on every host.
struct Sequence final {
    std::uint64_t state{0x9e3779b97f4a7c15ULL};

    double next(double low, double high) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        const double unit = static_cast<double>(state >> 11U) / 9007199254740992.0;
        const double value = low + (high - low) * unit;
        return value;
    }
};

bool holds(Rect rect, Point point) {
    return point.x >= rect.x && point.x < rect.x + rect.width && point.y >= rect.y && point.y < rect.y + rect.height;
}

bool inside(Rect outer, Rect inner) {
    const double slack = 1e-9;
    return inner.x >= outer.x - slack && inner.y >= outer.y - slack &&
           inner.x + inner.width <= outer.x + outer.width + slack &&
           inner.y + inner.height <= outer.y + outer.height + slack;
}

Rect cut(Rect rect, Rect room) {
    const double left = std::max(rect.x, room.x);
    const double top = std::max(rect.y, room.y);
    const double right = std::max(left, std::min(rect.x + rect.width, room.x + room.width));
    const double bottom = std::max(top, std::min(rect.y + rect.height, room.y + room.height));
    return Rect{left, top, right - left, bottom - top};
}

const stxlib::Optional<std::size_t> nothing = stxlib::Optional<std::size_t>::none();

stxlib::Optional<double> no_score(const HitTarget&, const HitRegion&, Point) noexcept {
    return stxlib::Optional<double>::none();
}

// Every point of a grid over `room`, for a click, a pen and a touch.
void check_layout(std::span<const HitTarget> targets, Rect room) {
    std::vector<HitRegion> regions(targets.size());
    require(assign_hit_regions(targets, room, regions), "the regions are laid out");
    for (std::size_t index = 0U; index < targets.size(); ++index) {
        const HitRegion& region = regions[index];
        if (region.kind == HitRegionKind::hidden) continue;
        const Rect box = targets[index].bounds;
        const Size padding = owned_hit_padding(box);
        const Rect padded{box.x - padding.width, box.y - padding.height, box.width + padding.width * 2.0,
                          box.height + padding.height * 2.0};
        require(region.padded == padded, "the padded box is the box grown by owned_hit_padding");
        require(inside(cut(padded, room), region.effective), "the assigned region stays in the padding and the room");
        const Rect seen = cut(box, room);
        if (seen.width > 0.0 && seen.height > 0.0) {
            require(inside(region.effective, seen), "the assigned region holds the box");
        }
        require(region.kind == (hit_target_small(box) ? HitRegionKind::small : HitRegionKind::larger),
                "a target is small exactly when its box misses 24 on an axis");
    }
    for (double y = room.y; y < room.y + room.height; y += 1.5) {
        for (double x = room.x; x < room.x + room.width; x += 1.5) {
            const Point point{x, y};
            stxlib::Optional<std::size_t> painter = nothing;
            for (std::size_t index = 0U; index < targets.size(); ++index) {
                if (hit_target_paints(targets[index], point)) {
                    painter = stxlib::Optional<std::size_t>::of(index);
                    break;
                }
            }
            require(hit_region_at(targets, regions, point, PointerSource::mouse) == painter,
                    "a click belongs to its topmost painter, or to nothing");
            require(hit_region_at(targets, regions, point, PointerSource::pen) == painter,
                    "a pen hits what is drawn, as a click does");
            const stxlib::Optional<std::size_t> owner = hit_region_at(targets, regions, point, PointerSource::touch);
            require(partition_hit(targets, point, PointerSource::touch) == owner,
                    "the partition without laid-out regions agrees");
            if (painter.present()) {
                require(owner == painter, "a direct hit is absolute for a touch");
                continue;
            }
            const std::size_t* const owned = owner.value();
            if (owned == nullptr) {
                for (std::size_t index = 0U; index < targets.size(); ++index) {
                    require(regions[index].kind == HitRegionKind::hidden || !holds(regions[index].padded, point),
                            "a touch in a target's padding selects a target (the placeholder scores every one)");
                }
                continue;
            }
            require(regions[*owned].kind != HitRegionKind::hidden, "a hidden target is never touched");
            require(holds(regions[*owned].padded, point), "a touch selects only a target whose padding holds it");
            require(select_touch_target(targets, regions, point, nullptr).absent(),
                    "with no scorer only a direct hit is taken");
            require(select_touch_target(targets, regions, point, &no_score).absent(),
                    "a scorer that rules every target out leaves the padding unselected");
        }
    }
}

void random_layouts_obey_the_partition() {
    Sequence sequence{};
    const Rect room{0.0, 0.0, 160.0, 120.0};
    std::vector<HitTarget> targets{};
    for (std::size_t layout = 0U; layout < 64U; ++layout) {
        targets.clear();
        const std::size_t count = 2U + layout % 7U;
        for (std::size_t index = 0U; index < count; ++index) {
            HitTarget made{};
            made.bounds = Rect{sequence.next(0.0, 140.0), sequence.next(0.0, 100.0), sequence.next(4.0, 40.0),
                               sequence.next(4.0, 40.0)};
            if (index % 3U == 1U) {
                made.shape.kind = PartShapeKind::circle;
            }
            targets.push_back(made);
        }
        check_layout(targets, room);
    }
}

// The fixed cases: a small target beside a larger one, two small targets
// side by side, one at the room's edge. Only what holds for any scorer is
// asserted: what is drawn, and that the padding never reaches a click.
void fixed_layouts_obey_the_partition() {
    const std::array<HitTarget, 2> beside{{
        HitTarget{Rect{64.0, 4.0, 16.0, 24.0}, PartShape{}, 0.0},
        HitTarget{Rect{4.0, 4.0, 60.0, 24.0}, PartShape{}, 0.0},
    }};
    check_layout(beside, Rect{0.0, 0.0, 120.0, 32.0});
    const std::array<HitTarget, 2> side_by_side{{
        HitTarget{Rect{0.0, 0.0, 16.0, 16.0}, PartShape{}, 0.0},
        HitTarget{Rect{22.0, 0.0, 16.0, 16.0}, PartShape{}, 0.0},
    }};
    check_layout(side_by_side, Rect{-20.0, -20.0, 100.0, 100.0});
    const std::array<HitTarget, 1> at_edge{{HitTarget{Rect{84.0, 8.0, 16.0, 16.0}, PartShape{}, 0.0}}};
    check_layout(at_edge, Rect{0.0, 0.0, 100.0, 32.0});
    std::array<HitRegion, 2> regions{};
    require(assign_hit_regions(beside, Rect{0.0, 0.0, 120.0, 32.0}, regions), "laid out");
    require(hit_region_at(beside, regions, Point{82.0, 16.0}, PointerSource::mouse).absent(),
            "a click in a target's padding hits nothing");
    require(click_target_meets_minimum(beside, 1U), "a 60 x 24 target meets the click minimum");
    require(!click_target_meets_minimum(beside, 0U), "a 16-wide target against its neighbour fails it");
    require(!click_target_meets_minimum(beside, 9U), "an index out of range fails");
}

} // namespace

int main() {
    random_layouts_obey_the_partition();
    fixed_layouts_obey_the_partition();
    std::cout << "hit partition: clicks on what is drawn, direct touches, padding and regions passed\n";
    return 0;
}
