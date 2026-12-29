// The window's plan (drawing plan, sub-plans 2 and 5): every shown
// picture's list placed in drawing order with window device boxes, and per
// item its level, hidden mark and order key. Held here, without a window:
// - placement: a picture with no list places no item (R1 stage 3: the
//   whole legacy item is removed on purpose); a list's items are moved by
//   the picture's
//   device origin and cut to its clip; a covers placed at a fractional
//   origin keeps only the pixels it still holds whole; the draw order's
//   groups are a begin and an end, the end over its begin's box;
// - levels: one more than the highest level of an earlier item it overlaps
//   in whole device pixels (two boxes sharing a fractional pixel overlap),
//   across a grid cell's edge too; a cell crowded with small items (a
//   polygon filled row by row, as PlaySuite's shelf arrows are) keeps every
//   level and hidden mark the definition gives, and settle reads a few
//   items per item, not the crowded cell; small, large and wide boxes mixed
//   across a plane keep every level the definition gives;
// - hidden: a box inside a later item's covers in the same innermost group,
//   never across a group, never a scope's begin or end;
// - order: kind in the top byte, then colour (fills of one colour share a
//   key);
// - a replace places one entry again with another item count, the entries
//   after it moved, and the marks settled anew;
// - Gather reads only the grid cells under the region (a small region
//   touches few items), skips and counts hidden items, and brings in every
//   group around a selected item with both its ends;
// - a live placeholder has no covers and hides nothing.

#include "src/core/display/frame_plan/frame_plan.hpp"
#include "src/core/display/paint_list/paint_list.hpp"
#include "src/core/display/paint_list/paint_list_writer.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;
using namespace gui_forms::detail;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_frame_plan_tests: " << message << '\n';
    std::exit(1);
}

PaintPlacement at(double x, double y) {
    PaintPlacement placement{};
    placement.map = PaintMap::translation(x, y);
    return placement;
}

// A picture with no list (one a control drew nothing into).
PlanPicture unlisted(Rect box) {
    PlanPicture picture{};
    picture.kind = PlanPictureKind::picture;
    picture.box = box;
    picture.clip = box;
    picture.generation = 1U;
    return picture;
}

// The lists the boxed pictures below borrow; they outlive the plans.
using OwnedLists = std::vector<std::unique_ptr<PaintList>>;

// A picture whose list is one fill of `box`: opaque, so it covers its box,
// when `covers` is not empty (every caller's cover is its box), else
// translucent, covering nothing. R1 stage 3: these stood as whole legacy
// pictures carrying `covers`, a route removed on purpose; the fill gives
// the plan the same box and cover.
PlanPicture boxed(OwnedLists& lists, Rect box, Rect covers) {
    lists.push_back(std::make_unique<PaintList>());
    PaintList& list = *lists.back();
    {
        PaintListWriter writer(list, PaintPlane::control);
        const Color colour = covers.empty() ? Color{9, 9, 9, 128} : Color{9, 9, 9, 255};
        require(writer.emit_fill(PaintPlacement{}, box, colour), "the picture's fill");
        require(writer.finish(), "closed");
    }
    PlanPicture picture{};
    picture.kind = PlanPictureKind::picture;
    picture.list = &list;
    picture.box = box;
    picture.clip = box;
    picture.generation = 1U;
    return picture;
}

PlanPicture listed(const PaintList& list, Point origin, Rect clip) {
    PlanPicture picture{};
    picture.kind = PlanPictureKind::picture;
    picture.list = &list;
    picture.origin = origin;
    picture.clip = clip;
    picture.box = clip;
    picture.generation = 2U;
    return picture;
}

PlanPicture group_begin(Rect box, double reach) {
    PlanPicture picture{};
    picture.kind = PlanPictureKind::group_begin;
    picture.box = box;
    picture.reach = reach;
    return picture;
}

PlanPicture group_end() {
    PlanPicture picture{};
    picture.kind = PlanPictureKind::group_end;
    return picture;
}

constexpr Rect wide_clip{-1.0e6, -1.0e6, 2.0e6, 2.0e6};

void placement() {
    PaintList list;
    {
        PaintListWriter writer(list, PaintPlane::control);
        require(writer.emit_fill(at(0.0, 0.0), Rect{0.0, 0.0, 20.0, 20.0}, Color{9, 9, 9, 255}), "a fill");
        require(writer.emit_fill(at(0.0, 0.0), Rect{10.0, 10.0, 100.0, 5.0}, Color{9, 9, 9, 255}),
                "a fill past the clip");
        require(writer.finish(), "closed");
    }
    std::vector<PlanPicture> pictures;
    pictures.push_back(unlisted(Rect{0.0, 0.0, 50.0, 50.0}));
    pictures.push_back(listed(list, Point{100.5, 200.0}, Rect{100.0, 200.0, 40.0, 40.0}));
    pictures.push_back(PlanPicture{});
    FramePlanList plan;
    plan.rebuild(pictures, PaintPlane::control);
    plan.settle();
    require(plan.entry_count() == 3U, "every entry is placed");
    require(plan.items().size() == 2U, "two list items, none for a picture with no list or an empty entry");
    require(plan.entry_first(0U) == plan.entry_end(0U), "a picture with no list has no item");
    require(plan.entry_first(2U) == plan.entry_end(2U), "an entry with nothing has no item");
    const PlanItem& fill = plan.item(0U);
    require(fill.paint_index == 0U && fill.entry == 1U && fill.kind == PaintItemKind::fill, "the list's first item");
    require(fill.box == (Rect{100.5, 200.0, 20.0, 20.0}), "moved by the picture's device origin");
    require(fill.has_covers() && fill.covers == (Rect{101.0, 200.0, 19.0, 20.0}),
            "a covers at a fractional origin keeps its whole pixels");
    const PlanItem& cut = plan.item(1U);
    require(cut.box == (Rect{110.5, 210.0, 29.5, 5.0}), "cut to the picture's clip");
    require(plan.take_placed() == 2U && plan.take_placed() == 0U, "placed items are counted once");
}

void levels() {
    OwnedLists lists;
    std::vector<PlanPicture> pictures;
    pictures.push_back(boxed(lists, Rect{0.0, 0.0, 10.0, 10.0}, Rect{}));
    pictures.push_back(boxed(lists, Rect{20.0, 0.0, 10.0, 10.0}, Rect{}));
    pictures.push_back(boxed(lists, Rect{5.0, 5.0, 20.0, 2.0}, Rect{}));
    pictures.push_back(boxed(lists, Rect{10.5, 20.0, 5.0, 5.0}, Rect{}));
    pictures.push_back(boxed(lists, Rect{15.2, 20.0, 5.0, 5.0}, Rect{}));
    pictures.push_back(boxed(lists, Rect{40.0, 40.0, 5.0, 5.0}, Rect{}));
    FramePlanList plan;
    plan.rebuild(pictures, PaintPlane::control);
    plan.settle();
    require(plan.item(0U).level == 0U && plan.item(1U).level == 0U, "two apart are level 0");
    require(plan.item(2U).level == 1U, "one over both is one more");
    require(plan.item(3U).level == 0U, "an item apart is level 0");
    require(plan.item(4U).level == 1U, "a box sharing a fractional pixel overlaps");
    require(plan.item(5U).level == 0U, "far away is level 0");
    require(plan.level_count() == 2U, "two levels");
}

// Boxes that only touch, or lie one pixel apart, can both write the pixel
// between them (a kernel reaches one pixel past its box for antialiased
// edges), so they are never one level; two pixels apart they are.
void reaches_that_meet_are_levelled() {
    OwnedLists lists;
    std::vector<PlanPicture> pictures;
    pictures.push_back(boxed(lists, Rect{0.0, 0.0, 10.0, 10.0}, Rect{}));
    pictures.push_back(boxed(lists, Rect{10.0, 0.0, 10.0, 10.0}, Rect{}));
    pictures.push_back(boxed(lists, Rect{0.0, 30.0, 10.0, 10.0}, Rect{}));
    pictures.push_back(boxed(lists, Rect{11.0, 30.0, 10.0, 10.0}, Rect{}));
    pictures.push_back(boxed(lists, Rect{0.0, 60.0, 10.0, 10.0}, Rect{}));
    pictures.push_back(boxed(lists, Rect{12.0, 60.0, 10.0, 10.0}, Rect{}));
    FramePlanList plan;
    plan.rebuild(pictures, PaintPlane::control);
    plan.settle();
    require(plan.item(0U).level != plan.item(1U).level, "touching boxes are two levels");
    require(plan.item(2U).level != plan.item(3U).level, "boxes a pixel apart are two levels");
    require(plan.item(4U).level == plan.item(5U).level, "boxes two pixels apart share a level");
}

// The device pixels a box's kernel can write, as levels compare them: its
// whole pixels grown by one on every side.
Rect pixels_of(Rect box) {
    const double left = std::floor(box.x) - 1.0;
    const double top = std::floor(box.y) - 1.0;
    const Rect pixels{left, top, std::ceil(box.right()) + 1.0 - left, std::ceil(box.bottom()) + 1.0 - top};
    return pixels;
}

bool share_pixels(Rect first, Rect second) {
    if (first.empty() || second.empty()) return false;
    return !Rect::intersection(pixels_of(first), pixels_of(second)).empty();
}

void shared_pixel_across_a_cell_edge() {
    // The plan's grid starts at the first box's left edge, 0.5: a box ending
    // at 64.3 and one starting at 64.7 lie in two of its cells of 64 device
    // pixels, yet share pixel 64.
    OwnedLists lists;
    std::vector<PlanPicture> pictures;
    pictures.push_back(boxed(lists, Rect{0.5, 0.0, 63.8, 10.0}, Rect{}));
    pictures.push_back(boxed(lists, Rect{64.7, 0.0, 5.0, 10.0}, Rect{}));
    FramePlanList plan;
    plan.rebuild(pictures, PaintPlane::control);
    plan.settle();
    require(plan.item(0U).level == 0U, "the first is level 0");
    require(plan.item(1U).level == 1U, "a box sharing a pixel across a cell's edge overlaps");
}

void crowded_cell() {
    // Five translucent layers of a triangle filled row by row: rows one
    // pixel high at a fractional top (each shares pixels with the next),
    // an inner span and a pixel at each end, in one cell of the plan's
    // grid; then an opaque card over the lower rows.
    PaintList list;
    std::size_t count = 0U;
    {
        PaintListWriter writer(list, PaintPlane::control);
        for (int layer = 0; layer < 5; ++layer) {
            const Color colour{static_cast<unsigned char>(40 * layer), 9, 9, 128};
            for (int row = 0; row < 60; ++row) {
                const double top = 0.4 + static_cast<double>(row);
                const double half = 0.5 * static_cast<double>(row) + 0.3;
                const double inner_left = std::ceil(32.0 - half);
                const double inner_right = std::floor(32.0 + half);
                if (inner_right > inner_left) {
                    require(writer.emit_fill(at(0.0, 0.0), Rect{inner_left, top, inner_right - inner_left, 1.0},
                                             colour),
                            "a row's inner span");
                    ++count;
                }
                require(writer.emit_fill(at(0.0, 0.0), Rect{inner_left - 1.0, top, 1.0, 1.0}, colour),
                        "a row's left pixel");
                require(writer.emit_fill(at(0.0, 0.0), Rect{inner_right, top, 1.0, 1.0}, colour),
                        "a row's right pixel");
                count += 2U;
            }
        }
        require(writer.emit_fill(at(0.0, 0.0), Rect{0.0, 40.0, 64.0, 24.0}, Color{9, 9, 9, 255}), "the card");
        ++count;
        require(writer.finish(), "closed");
    }
    // The writer merges a pixel that continues the one above it in the same
    // column (PaintListWriter::emit_fill): the plan places the list's items.
    require(list.size() < count && list.size() > count / 4U, "the rows' spans are written, columns merged");
    count = list.size();
    std::vector<PlanPicture> pictures;
    pictures.push_back(listed(list, Point{0.0, 0.0}, wide_clip));
    FramePlanList plan;
    plan.rebuild(pictures, PaintPlane::control);
    plan.settle();
    require(plan.items().size() == count, "every row's spans are placed");
    // The definitions, pair by pair.
    std::vector<std::uint32_t> levels(count, 0U);
    std::uint32_t highest = 0U;
    std::size_t hidden = 0U;
    for (std::size_t index = 0U; index < count; ++index) {
        const PlanItem& item = plan.item(index);
        for (std::size_t earlier = 0U; earlier < index; ++earlier) {
            if (levels[earlier] + 1U > levels[index] && share_pixels(plan.item(earlier).box, item.box)) {
                levels[index] = levels[earlier] + 1U;
            }
        }
        highest = std::max(highest, levels[index] + 1U);
        require(item.level == levels[index], "each level is the definition's");
        bool covered = false;
        for (std::size_t later = index + 1U; later < count; ++later) {
            const PlanItem& cover = plan.item(later);
            if (cover.has_covers() && cover.covers.contains(item.box)) covered = true;
        }
        require(item.hidden() == covered, "each hidden mark is the definition's");
        if (covered) ++hidden;
    }
    require(plan.level_count() == highest, "the level count is the definition's");
    require(hidden > 0U && plan.hidden_count() == hidden, "the rows under the card are hidden");
    require(plan.settle_checks() < 20U * count, "settle reads a few items per item, not the crowded cell");
}

// A deterministic stream for the mixed plane below.
struct Stream final {
    std::uint64_t state{0x9e3779b97f4a7c15U};
    std::uint32_t next(std::uint32_t below) {
        state = state * 6364136223846793005U + 1442695040888963407U;
        return static_cast<std::uint32_t>((state >> 33U) % below);
    }
    double tenths(std::uint32_t below) { return 0.1 * static_cast<double>(next(below * 10U)); }
};

void mixed_sizes() {
    // Small, large and wide translucent boxes at fractional places across a
    // plane larger than both level grids' cells: whichever grid or shortcut
    // reads a box (a large cell held whole, a fine cell held whole, the
    // fine cells under a large box's edges, the wide list), every level is
    // the definition's.
    PaintList list;
    {
        PaintListWriter writer(list, PaintPlane::control);
        Stream stream{};
        for (int index = 0; index < 700; ++index) {
            const std::uint32_t size = stream.next(10U);
            double width = 1.0 + stream.tenths(12U);
            double height = 1.0 + stream.tenths(12U);
            if (size >= 7U) {
                width = 40.0 + stream.tenths(400U);
                height = 40.0 + stream.tenths(300U);
            }
            if (size == 9U && stream.next(4U) == 0U) {
                width = 1100.0 + stream.tenths(1400U);
                height = 1000.0 + stream.tenths(800U);
            }
            const Rect box{stream.tenths(2600U), stream.tenths(1800U), width, height};
            const Color colour{static_cast<unsigned char>(index % 251), 9, 9, 128};
            require(writer.emit_fill(at(0.0, 0.0), box, colour), "a box");
        }
        require(writer.finish(), "closed");
    }
    const std::size_t count = list.size();
    std::vector<PlanPicture> pictures;
    pictures.push_back(listed(list, Point{0.0, 0.0}, wide_clip));
    FramePlanList plan;
    plan.rebuild(pictures, PaintPlane::control);
    plan.settle();
    require(plan.items().size() == count, "every box is placed");
    std::vector<std::uint32_t> levels(count, 0U);
    std::uint32_t highest = 0U;
    for (std::size_t index = 0U; index < count; ++index) {
        const PlanItem& item = plan.item(index);
        for (std::size_t earlier = 0U; earlier < index; ++earlier) {
            if (levels[earlier] + 1U > levels[index] && share_pixels(plan.item(earlier).box, item.box)) {
                levels[index] = levels[earlier] + 1U;
            }
        }
        highest = std::max(highest, levels[index] + 1U);
        require(item.level == levels[index], "each mixed box's level is the definition's");
    }
    require(plan.level_count() == highest, "the mixed plane's level count is the definition's");
}

void hidden() {
    OwnedLists lists;
    std::vector<PlanPicture> pictures;
    // 0: under the cover; 1: a group's begin; 2: inside the group; 3: its
    // end; 4: the cover over all of them; 5: partly outside the cover.
    pictures.push_back(boxed(lists, Rect{10.0, 10.0, 10.0, 10.0}, Rect{}));
    pictures.push_back(group_begin(Rect{30.0, 10.0, 10.0, 10.0}, 2.0));
    pictures.push_back(boxed(lists, Rect{30.0, 10.0, 10.0, 10.0}, Rect{}));
    pictures.push_back(group_end());
    pictures.push_back(boxed(lists, Rect{0.0, 0.0, 100.0, 100.0}, Rect{0.0, 0.0, 100.0, 100.0}));
    pictures.push_back(boxed(lists, Rect{90.0, 90.0, 20.0, 20.0}, Rect{}));
    FramePlanList plan;
    plan.rebuild(pictures, PaintPlane::control);
    plan.settle();
    require(plan.has_window_groups() && plan.maximum_reach() == 2.0, "the group is known with its reach");
    require(plan.item(0U).hidden(), "an item inside a later cover is hidden");
    require(!plan.item(1U).hidden() && !plan.item(3U).hidden(), "a scope's ends are never hidden");
    require(!plan.item(2U).hidden(), "an item inside a group is not hidden by a cover outside it");
    require(plan.item(3U).partner == 1U && plan.item(1U).partner == 3U, "the group's ends name each other");
    require(plan.item(2U).group == 1U, "the item inside names its group");
    require(plan.item(3U).box == plan.item(1U).box, "the end lies over its begin's box");
    require(!plan.item(4U).hidden() && !plan.item(5U).hidden(), "the cover and an item partly outside it are not");
    require(plan.hidden_count() == 1U, "one hidden");
}

void order() {
    PaintList list;
    {
        PaintListWriter writer(list, PaintPlane::control);
        require(writer.emit_fill(at(0.0, 0.0), Rect{0.0, 0.0, 5.0, 5.0}, Color{1, 2, 3, 255}), "fill one");
        require(writer.emit_fill(at(0.0, 0.0), Rect{10.0, 0.0, 5.0, 5.0}, Color{1, 2, 3, 255}), "fill two");
        require(writer.emit_fill(at(0.0, 0.0), Rect{20.0, 0.0, 5.0, 5.0}, Color{3, 2, 1, 255}), "fill three");
        ShapePayload shape{};
        shape.geometry.rect = Rect{30.0, 0.0, 5.0, 5.0};
        shape.color = Color{1, 2, 3, 255};
        require(writer.emit_shape(at(0.0, 0.0), Rect{30.0, 0.0, 5.0, 5.0}, shape), "a shape");
        require(writer.finish(), "closed");
    }
    std::vector<PlanPicture> pictures;
    pictures.push_back(listed(list, Point{0.0, 0.0}, wide_clip));
    FramePlanList plan;
    plan.rebuild(pictures, PaintPlane::control);
    plan.settle();
    require(plan.item(0U).order == plan.item(1U).order, "fills of one colour share a key");
    require(plan.item(0U).order != plan.item(2U).order, "another colour has another");
    require((plan.item(3U).order >> 24U) == static_cast<std::uint32_t>(PaintItemKind::shape),
            "the kind leads the key");
    require(plan.item(0U).order < plan.item(3U).order, "a fill before a shape in one level");
    require(plan.item(0U).order == plan_order_key(list, list.item(0U)), "the key is plan_order_key's");
}

void replace() {
    PaintList two;
    PaintList three;
    {
        PaintListWriter writer(two, PaintPlane::control);
        require(writer.emit_fill(at(0.0, 0.0), Rect{0.0, 0.0, 5.0, 5.0}, Color{1, 1, 1, 255}), "a");
        require(writer.emit_fill(at(0.0, 0.0), Rect{0.0, 0.0, 6.0, 6.0}, Color{1, 1, 1, 255}), "b");
        require(writer.finish(), "closed");
    }
    {
        PaintListWriter writer(three, PaintPlane::control);
        for (int index = 0; index < 3; ++index) {
            require(writer.emit_fill(at(0.0, 0.0), Rect{0.0, 0.0, 4.0, 4.0}, Color{2, 2, 2, 255}), "c");
        }
        require(writer.finish(), "closed");
    }
    OwnedLists lists;
    std::vector<PlanPicture> pictures;
    pictures.push_back(listed(two, Point{0.0, 0.0}, wide_clip));
    pictures.push_back(boxed(lists, Rect{50.0, 50.0, 10.0, 10.0}, Rect{}));
    pictures.push_back(boxed(lists, Rect{0.0, 0.0, 100.0, 100.0}, Rect{}));
    FramePlanList plan;
    plan.rebuild(pictures, PaintPlane::control);
    plan.settle();
    static_cast<void>(plan.take_placed());
    require(plan.items().size() == 4U, "two, one and one");
    std::vector<PlanPicture> again;
    again.push_back(listed(three, Point{0.0, 0.0}, wide_clip));
    require(plan.replace(0U, again, PaintPlane::control), "the first entry is placed again");
    require(!plan.settled(), "a replace owes a settle");
    plan.settle();
    require(plan.items().size() == 5U && plan.entry_first(1U) == 3U && plan.entry_first(2U) == 4U,
            "the entries after it moved by the new count");
    require(plan.item(3U).entry == 1U && plan.item(4U).entry == 2U, "they keep their entries");
    require(plan.item(4U).level == 3U, "levels settled anew over the new items");
    require(plan.take_placed() == 3U, "only the replaced items are counted placed");
    std::vector<PlanPicture> beyond;
    beyond.push_back(PlanPicture{});
    beyond.push_back(PlanPicture{});
    require(!plan.replace(2U, beyond, PaintPlane::control), "a range past the entries is refused");
}

void gather() {
    // A grid of 20 by 20 tiles of 40 device pixels, a group around one
    // picture beyond them, and a cover over the first row.
    OwnedLists lists;
    std::vector<PlanPicture> pictures;
    for (int row = 0; row < 20; ++row) {
        for (int column = 0; column < 20; ++column) {
            const Rect tile{column * 40.0, row * 40.0, 40.0, 40.0};
            pictures.push_back(boxed(lists, tile, Rect{}));
        }
    }
    pictures.push_back(group_begin(Rect{900.0, 900.0, 40.0, 40.0}, 0.0));
    pictures.push_back(boxed(lists, Rect{900.0, 900.0, 40.0, 40.0}, Rect{}));
    pictures.push_back(group_end());
    pictures.push_back(boxed(lists, Rect{0.0, 0.0, 800.0, 40.0}, Rect{0.0, 0.0, 800.0, 40.0}));
    FramePlanList plan;
    plan.rebuild(pictures, PaintPlane::control);
    plan.settle();
    std::vector<std::uint32_t> selected;
    PlanGatherCounts counts{};
    const std::vector<Rect> hover{Rect{205.0, 205.0, 10.0, 10.0}};
    plan.gather(hover, selected, counts);
    require(selected.size() == 1U && plan.item(selected[0]).entry == 5U * 20U + 5U, "the tile under the hover");
    require(counts.touched < 20U, "the hover reads only the cells under it");
    require(counts.hidden == 0U, "nothing hidden there");
    counts = PlanGatherCounts{};
    const std::vector<Rect> top_row{Rect{0.0, 0.0, 800.0, 40.0}};
    plan.gather(top_row, selected, counts);
    require(counts.hidden == 20U, "the first row's tiles are hidden and counted");
    if (counts.hidden_area != 20.0 * 1600.0) {
        std::cerr << "frame gather: hidden area " << counts.hidden_area << ", expected " << 20.0 * 1600.0 << '\n';
    }
    require(counts.hidden_area == 20.0 * 1600.0, "with their area");
    require(selected.size() == 1U && plan.item(selected[0]).entry == 403U, "only the cover is handed on");
    counts = PlanGatherCounts{};
    const std::vector<Rect> inside{Rect{910.0, 910.0, 5.0, 5.0}};
    plan.gather(inside, selected, counts);
    require(selected.size() == 3U, "a tile inside a group brings the group's ends");
    require(plan.item(selected[0]).kind == PaintItemKind::begin_group &&
                plan.item(selected[2]).kind == PaintItemKind::end_group,
            "in drawing order");
}

void live_placeholder() {
    PaintList list;
    {
        PaintListWriter writer(list, PaintPlane::control);
        require(writer.emit_fill(at(0.0, 0.0), Rect{0.0, 0.0, 10.0, 10.0}, Color{1, 1, 1, 255}), "a fill");
        LivePayload live{};
        live.destination = Rect{0.0, 0.0, 50.0, 50.0};
        require(writer.emit_live(at(0.0, 0.0), live), "a live placeholder");
        require(writer.finish(), "closed");
    }
    require(list.count_of(PaintItemKind::live) == 1U, "the live kind is counted");
    const PaintItem& live = list.item(1U);
    require(!live.solid() && !live.replaces() && !live.has_covers(), "a placeholder promises nothing when written");
    std::vector<PlanPicture> pictures;
    pictures.push_back(listed(list, Point{0.0, 0.0}, wide_clip));
    FramePlanList plan;
    plan.rebuild(pictures, PaintPlane::control);
    plan.settle();
    require(!plan.item(0U).hidden(), "a live placeholder hides nothing");
    require(plan.item(1U).box == (Rect{0.0, 0.0, 50.0, 50.0}), "it keeps its box");
}

} // namespace

int main() {
    placement();
    levels();
    reaches_that_meet_are_levelled();
    shared_pixel_across_a_cell_edge();
    crowded_cell();
    mixed_sizes();
    hidden();
    order();
    replace();
    gather();
    live_placeholder();
    return 0;
}
