// The hit partition (part_shape.hpp; the owner's rules and grown-size law
// of 2026-12-15). The classes hunted:
// - an invisible click: a click (or a pen, treated as one) owned by
//   anything but the topmost target drawing the point, or by anything
//   where nothing is drawn;
// - a touch that departs from the law: owned padding other than
//   max(4, (24 - size) / 2) per axis, a candidate outside its padding, a
//   pull other than (24 / g)^2, a tie not going to the nearer box, then the
//   smaller box, then the topmost, a point one candidate covers not going to it;
// - geometry that breaks its rules: an assigned region that leaves the
//   padded box or the room, or misses the box;
// - a scorer that does not plug in: select_touch_target with another
//   scorer, or none.
// Random layouts are swept on a grid of points against a reference of the
// law written here; the fixed cases are those of the parts spec sheet
// (work/gui-study/target-support/parts-spec-sheet.html, pulls and ownerAt).

#include "gui_forms/engine/part_shape/part_shape.hpp"

#include <algorithm>
#include <cmath>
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

// The law, written apart from the library: candidates within their padding
// on both axes (edges included), the smallest grown size g in 1/1024 u, a
// tie to the nearer box (squared distance, 0 inside), then the smaller box,
// then the topmost.
stxlib::Optional<std::size_t> law_owner(std::span<const HitTarget> targets, std::span<const HitRegion> regions,
                                        Point point) {
    stxlib::Optional<std::size_t> owner = nothing;
    double best_g = 0.0;
    double best_distance = 0.0;
    double best_area = 0.0;
    for (std::size_t index = 0U; index < targets.size(); ++index) {
        if (regions[index].kind == HitRegionKind::hidden) continue;
        const Rect box = targets[index].bounds;
        const double pad_x = std::max(4.0, (24.0 - box.width) / 2.0);
        const double pad_y = std::max(4.0, (24.0 - box.height) / 2.0);
        const double dx = std::max({0.0, box.x - point.x, point.x - (box.x + box.width)});
        const double dy = std::max({0.0, box.y - point.y, point.y - (box.y + box.height)});
        if (dx > pad_x || dy > pad_y) continue;
        const double g = std::round(std::min(box.width + 2.0 * dx, box.height + 2.0 * dy) * 1024.0);
        const double distance = dx * dx + dy * dy;
        const double area = box.width * box.height;
        const bool tied = g == best_g;
        if (owner.absent() || g < best_g ||
            (tied && (distance < best_distance || (distance == best_distance && area < best_area)))) {
            owner = stxlib::Optional<std::size_t>::of(index);
            best_g = g;
            best_distance = distance;
            best_area = area;
        }
    }
    return owner;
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
            require(owner == law_owner(targets, regions, point), "a touch goes where the grown-size law sends it");
            const TouchSelection weighed = weigh_touch(targets, regions, point, touch_scorer);
            require(weighed.target == owner, "the weighed selection is the selection");
            require(owner.absent() || (weighed.share > 0.0 && weighed.share <= 1.0), "a share is a fraction");
            require(weighed.candidates != 1U || weighed.share == 1.0, "a lone candidate holds the whole share");
            const std::size_t* const owned = owner.value();
            if (owned == nullptr) {
                continue;
            }
            require(regions[*owned].kind != HitRegionKind::hidden, "a hidden target is never touched");
            require(select_touch_target(targets, regions, point, nullptr) == painter,
                    "with no scorer a touch takes the topmost painter");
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
// side by side, one at the room's edge, swept as the random ones; and that
// the padding never reaches a click.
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

stxlib::Optional<std::size_t> touch_at(std::span<const HitTarget> targets, Point point) {
    return partition_hit(targets, point, PointerSource::touch);
}

const stxlib::Optional<std::size_t> first = stxlib::Optional<std::size_t>::of(0U);
const stxlib::Optional<std::size_t> second = stxlib::Optional<std::size_t>::of(1U);

// The spec sheet's results.
void spec_sheet_cases() {
    require(owned_hit_padding(Rect{0.0, 0.0, 14.0, 14.0}) == Size{5.0, 5.0}, "a 14 x 14 part owns 5 a side");
    require(owned_hit_padding(Rect{0.0, 0.0, 12.0, 40.0}) == Size{6.0, 4.0}, "the padding is per axis, at least 4");
    require(owned_hit_padding(Rect{0.0, 0.0, 60.0, 24.0}) == Size{4.0, 4.0}, "a part of 24 or more owns 4");
    // 1. A 14 x 14 close button inside a 24-high tab, listed topmost first.
    const std::array<HitTarget, 2> tab{{
        HitTarget{Rect{80.0, 5.0, 14.0, 14.0}, PartShape{}, 0.0},
        HitTarget{Rect{0.0, 0.0, 100.0, 24.0}, PartShape{}, 0.0},
    }};
    for (double d = 0.0; d <= 5.0; d += 0.5) {
        require(touch_at(tab, Point{94.0 + d, 12.0}) == first, "the close wins out to 5 u right");
        require(touch_at(tab, Point{80.0 - d, 12.0}) == first, "the close wins out to 5 u left");
        require(touch_at(tab, Point{87.0, 5.0 - d}) == first, "the close wins out to 5 u above");
        require(touch_at(tab, Point{87.0, 19.0 + d}) == first, "the close wins out to 5 u below");
        if (d < 5.0) {
            require(touch_at(tab, Point{80.0 - d, 5.0 - d}) == first, "the close wins short of 5 u at a corner");
        }
    }
    // At the corner 5 u out on both axes the grown sizes tie at 24, and the
    // tab, whose box holds the point, is the nearer.
    require(touch_at(tab, Point{75.0, 0.0}) == second, "a tie at the corner goes to the nearer box");
    require(touch_at(tab, Point{74.5, 12.0}) == second && touch_at(tab, Point{87.0, 25.0}) == second,
            "the tab wins beyond the close's padding");
    // 2. Two equal neighbours, 16 x 24, 6 apart: they split at the midline
    // (x = 19); the midline itself, a tie of equal boxes, goes to the topmost.
    const std::array<HitTarget, 2> pair{{
        HitTarget{Rect{0.0, 0.0, 16.0, 24.0}, PartShape{}, 0.0},
        HitTarget{Rect{22.0, 0.0, 16.0, 24.0}, PartShape{}, 0.0},
    }};
    require(touch_at(pair, Point{18.75, 12.0}) == first && touch_at(pair, Point{19.25, 12.0}) == second,
            "equal neighbours split at the midline");
    require(touch_at(pair, Point{19.0, 12.0}) == first, "the midline goes to the topmost");
    // 3. A 12 u part 8 from a 16 u part: the smaller wins its whole padding
    // (6 u), past the midline (4 u).
    const std::array<HitTarget, 2> unequal{{
        HitTarget{Rect{0.0, 2.0, 12.0, 12.0}, PartShape{}, 0.0},
        HitTarget{Rect{20.0, 0.0, 16.0, 16.0}, PartShape{}, 0.0},
    }};
    require(touch_at(unequal, Point{17.0, 8.0}) == first, "the 12 u part wins 5 u into the 8 u gap");
    require(touch_at(unequal, Point{18.0, 8.0}) == first, "and 6 u, its padding's edge");
    require(touch_at(unequal, Point{18.5, 8.0}) == second, "the 16 u part wins beyond it");
    // 2b. Two equal touching 24 x 21 parts: the shorter axis sets g for both,
    // so their pulls tie over the shared padding; the nearer box wins, and
    // they meet at the shared edge (x = 24) with neither reaching into the
    // other's box. The edge itself, equally near and equally large, goes to
    // the topmost.
    const std::array<HitTarget, 2> touching{{
        HitTarget{Rect{0.0, 0.0, 24.0, 21.0}, PartShape{}, 0.0},
        HitTarget{Rect{24.0, 0.0, 24.0, 21.0}, PartShape{}, 0.0},
    }};
    for (double d = 0.25; d <= 4.0; d += 0.25) {
        require(touch_at(touching, Point{24.0 - d, 10.0}) == first, "the left part keeps its own box");
        require(touch_at(touching, Point{24.0 + d, 10.0}) == second, "the right part keeps its own box");
    }
    require(touch_at(touching, Point{24.0, 10.0}) == first, "the shared edge goes to the topmost");
    // 4. Nothing outside the paddings.
    require(touch_at(tab, Point{104.5, 12.0}).absent() && touch_at(unequal, Point{-6.5, 8.0}).absent() &&
                touch_at(pair, Point{19.0, 28.5}).absent(),
            "nothing outside the paddings is chosen");
    // 5. A mouse press at the same points hits only visible boxes.
    require(partition_hit(tab, Point{96.0, 12.0}, PointerSource::mouse) == second,
            "a click beside the close hits the tab");
    require(partition_hit(tab, Point{87.0, 12.0}, PointerSource::mouse) == first, "a click on the close hits it");
    require(partition_hit(pair, Point{18.75, 12.0}, PointerSource::mouse).absent() &&
                partition_hit(unequal, Point{17.0, 8.0}, PointerSource::mouse).absent(),
            "a click in a gap hits nothing");
    require(partition_hit(pair, Point{18.75, 12.0}, PointerSource::pen).absent(), "a pen is a click");
    // The share: the close's pull over the tab's at the close's edge.
    std::array<HitRegion, 2> regions{};
    require(assign_hit_regions(tab, Rect{0.0, 0.0, 100.0, 24.0}, regions), "laid out");
    const TouchSelection weighed = weigh_touch(tab, regions, Point{94.0, 12.0}, touch_scorer);
    const double close_pull = (24.0 / 14.0) * (24.0 / 14.0);
    require(weighed.candidates == 2U && std::abs(weighed.share - close_pull / (close_pull + 1.0)) < 1e-9,
            "the share is the winner's pull over the sum");
}

} // namespace

int main() {
    random_layouts_obey_the_partition();
    fixed_layouts_obey_the_partition();
    spec_sheet_cases();
    std::cout << "hit partition: clicks on what is drawn, the grown-size law, padding and regions passed\n";
    return 0;
}
