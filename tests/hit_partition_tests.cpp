// The hit-region partition (gui-study item 33, owner ruling of 2026-12-15):
// 24 x 24 targets or the 24-unit circle rule; regions grow past painted
// bounds only into space no target paints; painted bounds always win; the
// midline splits two grown regions. The class hunted is an overlapping
// claim: a point owned by a target that does not paint it while another
// does, a grown region reaching past a nearer one, or a point owned twice
// as the pointer moves. Each layout is swept on a grid of points and every
// point's owner is checked against the rule's three invariants.

#include "gui_forms/engine/part_shape/part_shape.hpp"

#include <array>
#include <cmath>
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

double distance_to(Rect rect, Point point) {
    const double across = std::max({rect.x - point.x, 0.0, point.x - (rect.x + rect.width)});
    const double down = std::max({rect.y - point.y, 0.0, point.y - (rect.y + rect.height)});
    const double distance = std::sqrt(across * across + down * down);
    return distance;
}

// Every point of a grid over `room`: its owner obeys the three invariants.
void check_layout(std::span<const HitTarget> targets, Rect room) {
    for (double y = room.y; y < room.y + room.height; y += 1.5) {
        for (double x = room.x; x < room.x + room.width; x += 1.5) {
            const Point point{x, y};
            const stxlib::Optional<std::size_t> owner = partition_hit(targets, room, point);
            // 1. Painted bounds win: the topmost painter owns the point.
            stxlib::Optional<std::size_t> painter = stxlib::Optional<std::size_t>::none();
            for (std::size_t index = 0U; index < targets.size(); ++index) {
                if (hit_target_paints(targets[index], point)) {
                    painter = stxlib::Optional<std::size_t>::of(index);
                    break;
                }
            }
            if (painter.present()) {
                require(owner == painter, "a painted point belongs to its topmost painter");
                continue;
            }
            // 2. No owner where no grown region reaches.
            bool reached = false;
            for (const HitTarget& target : targets) {
                reached = reached || hit_target_reach(target, room, point).present();
            }
            if (!reached) {
                require(owner.absent(), "a point no region reaches belongs to no target");
                continue;
            }
            // 3. The owner's region reaches the point and no reaching region
            // is strictly nearer: the midline.
            const std::size_t* const owned = owner.value();
            require(owned != nullptr, "a reached point has an owner");
            const double own = distance_to(targets[*owned].bounds, point);
            require(hit_target_reach(targets[*owned], room, point).present(), "the owner's region reaches the point");
            for (const HitTarget& target : targets) {
                if (!hit_target_reach(target, room, point).present()) {
                    continue;
                }
                require(distance_to(target.bounds, point) >= own, "no reaching region is nearer than the owner");
            }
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
            HitTarget target{};
            target.bounds = Rect{sequence.next(0.0, 140.0), sequence.next(0.0, 100.0), sequence.next(4.0, 30.0),
                                 sequence.next(4.0, 30.0)};
            if (index % 3U == 1U) {
                target.shape.kind = PartShapeKind::circle;
            }
            if (index % 4U == 2U) {
                target.reach = sequence.next(0.0, 6.0);
            }
            targets.push_back(target);
        }
        check_layout(targets, room);
    }
}

// The owner's case: a list row beside a scroll bar. The bar's drawn area is
// the bar's; the row, wider than the minimum, does not grow along its
// length, so the gap beside it is the narrow bar's growth.
void the_scroll_bar_keeps_its_drawn_area() {
    const std::array<HitTarget, 2> targets{{
        HitTarget{Rect{0.0, 0.0, 100.0, 16.0}, PartShape{}, 0.0},
        HitTarget{Rect{104.0, 0.0, 8.0, 120.0}, PartShape{}, 0.0},
    }};
    const Rect room{0.0, 0.0, 112.0, 120.0};
    const stxlib::Optional<std::size_t> on_bar = partition_hit(targets, room, Point{106.0, 8.0});
    require(on_bar == stxlib::Optional<std::size_t>::of(1U), "the bar's drawn area is the bar's");
    const stxlib::Optional<std::size_t> in_gap = partition_hit(targets, room, Point{101.0, 8.0});
    require(in_gap == stxlib::Optional<std::size_t>::of(1U), "the gap is the narrow bar's growth");
    check_layout(targets, room);
}

// Two narrow keys with a gap between their grown regions' overlap: the
// midline splits it.
void the_midline_splits_two_growths() {
    const std::array<HitTarget, 2> targets{{
        HitTarget{Rect{0.0, 0.0, 8.0, 24.0}, PartShape{}, 0.0},
        HitTarget{Rect{20.0, 0.0, 8.0, 24.0}, PartShape{}, 0.0},
    }};
    const Rect room{-20.0, 0.0, 70.0, 24.0};
    const stxlib::Optional<std::size_t> near_first = partition_hit(targets, room, Point{13.0, 8.0});
    require(near_first == stxlib::Optional<std::size_t>::of(0U), "the near side of the midline is the first key's");
    const stxlib::Optional<std::size_t> near_second = partition_hit(targets, room, Point{15.0, 8.0});
    require(near_second == stxlib::Optional<std::size_t>::of(1U), "the far side of the midline is the second key's");
    const stxlib::Optional<std::size_t> outside = partition_hit(targets, room, Point{-12.0, 8.0});
    require(outside.absent(), "beyond every growth no key is hit");
    check_layout(targets, room);
}

void the_minimum_is_24_or_the_circle() {
    const std::array<HitTarget, 1> alone{{HitTarget{Rect{0.0, 0.0, 24.0, 24.0}, PartShape{}, 0.0}}};
    require(hit_target_meets_minimum(alone, 0U), "a 24 x 24 target meets the minimum");
    const std::array<HitTarget, 2> spaced{{
        HitTarget{Rect{0.0, 0.0, 16.0, 16.0}, PartShape{}, 0.0},
        HitTarget{Rect{40.0, 0.0, 16.0, 16.0}, PartShape{}, 0.0},
    }};
    require(hit_target_meets_minimum(spaced, 0U), "a small target with room around it meets the minimum");
    const std::array<HitTarget, 2> crowded{{
        HitTarget{Rect{0.0, 0.0, 16.0, 16.0}, PartShape{}, 0.0},
        HitTarget{Rect{18.0, 0.0, 16.0, 16.0}, PartShape{}, 0.0},
    }};
    require(!hit_target_meets_minimum(crowded, 0U), "a small target crowded by another fails the minimum");
    require(!hit_target_meets_minimum(crowded, 5U), "an index out of range fails");
    const HitTarget small{Rect{10.0, 10.0, 8.0, 8.0}, PartShape{}, 0.0};
    const Rect grown = grown_hit_bounds(small);
    require(grown.width == minimum_hit_target && grown.height == minimum_hit_target,
            "a small target grows to the minimum");
    require(grown.x == 2.0 && grown.y == 2.0, "the growth is centred on the target");
}

} // namespace

int main() {
    random_layouts_obey_the_partition();
    the_scroll_bar_keeps_its_drawn_area();
    the_midline_splits_two_growths();
    the_minimum_is_24_or_the_circle();
    std::cout << "hit partition: painted bounds, growth, midline and the minimum passed\n";
    return 0;
}
