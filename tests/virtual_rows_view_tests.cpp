// VirtualRowsView (CHAT_STRESS_SPEC section 4.6): owner-drawn rows of
// varying height over the height index. Refinement invariants (the total
// height is every measured height plus the estimate for the rest, and only
// rows near the viewport are measured), anchor stability through
// refinement, edits, insertions, erasures and a width change, scrolling to
// an index in every alignment, a million rows with bounded work per settle
// and per paint (counted, not timed), the keyboard, accessibility, right to
// left, refusals, following the tail, the coalesced announcement of
// appended rows, the measured-row budget, extended selection, the scrolled
// event, row invalidation and the column model (F4: layout, gestures,
// right to left, owner-drawn cells and header semantics). Heights are whole numbers so every sum is exact.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/virtual_rows_view.hpp"
#include "gui_forms/delegate.hpp"
#include "gui_forms/event/subscription_token/subscription_token.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/layout/types/layout_types.hpp"
#include "gui_forms/semantics/types/semantic_types.hpp"
#include "gui_forms/theme/owner_draw/owner_draw.hpp"
#include "gui_forms/theme/theme/theme.hpp"
#include "gui_forms/theme/types/control_visual_types.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <stxlib/optional.hpp>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;

// D15 Q3: a setter keeps its deprecated std::optional form for one stage;
// a plain value or {} must not reach it silently. Each plain call below is
// refused (a deleted overload or an ambiguity), and the stxlib form is
// accepted.
template <typename View>
concept takes_plain_selected_row = requires(View& view) { view.set_selected_row(VirtualRowIndex{1U}); };
template <typename View>
concept takes_empty_selected_row = requires(View& view) { view.set_selected_row({}); };
template <typename View>
concept takes_plain_sort = requires(View& view) { view.set_sort(std::size_t{1U}, VirtualRowsSort::ascending); };
template <typename View>
concept takes_empty_sort = requires(View& view) { view.set_sort({}, VirtualRowsSort::ascending); };
template <typename View>
concept takes_plain_budget = requires(View& view) { view.set_measured_row_budget(std::size_t{10U}); };
template <typename View>
concept takes_optional_row = requires(View& view) {
    view.set_selected_row(stxlib::Optional<VirtualRowIndex>::of(VirtualRowIndex{1U}));
    view.set_sort(stxlib::Optional<std::size_t>::none(), VirtualRowsSort::none);
    view.set_measured_row_budget(stxlib::Optional<std::size_t>::of(10U));
};
static_assert(!takes_plain_selected_row<VirtualRowsView> && !takes_empty_selected_row<VirtualRowsView>);
static_assert(!takes_plain_sort<VirtualRowsView> && !takes_empty_sort<VirtualRowsView>);
static_assert(!takes_plain_budget<VirtualRowsView> && takes_optional_row<VirtualRowsView>);

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}

class RecordingPainter final : public Painter {
public:
    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    void fill_rect(Rect, Color color) override { fills.push_back(color); }
    void fill_rounded_rect(Rect, double, Color color) override { fills.push_back(color); }
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view text, FontSpec font, Color) override {
        texts.emplace_back(text);
        text_fonts.push_back(font);
    }
    void draw_image(ImageId, Rect, double) override {}

    // Every fill's colour, in order (the background test reads them).
    std::vector<Color> fills;
    // Every text run and its font, in order (the theme font test reads them).
    std::vector<std::string> texts;
    std::vector<FontSpec> text_fonts;
};

bool contains_colour(const std::vector<Color>& colours, Color wanted) {
    for (const Color& colour : colours) {
        if (colour == wanted) return true;
    }
    return false;
}

// A fixed linear congruential sequence, so a failure reproduces.
struct Sequence final {
    std::uint64_t state{0x9E3779B97F4A7C15ULL};

    std::size_t next(std::size_t bound) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        const std::uint64_t high = state >> 33U;
        const std::size_t value = static_cast<std::size_t>(high % static_cast<std::uint64_t>(bound));
        return value;
    }
};

constexpr double estimate = 30.0;
constexpr double narrow_extra = 4.0;
constexpr double narrow_width = 450.0;

// The application's rows: heights from the row number and the width (a
// narrower column wraps into taller rows), a counted paint and a description.
class SyntheticRows final {
public:
    // 10 to 34 units, plus 4 below 450 units of width, plus `shift`.
    [[nodiscard]] double height_for(std::size_t row, double width) const {
        const double base = 10.0 + static_cast<double>((row * 7U) % 5U) * 6.0;
        const double wrapped = width < narrow_width ? base + narrow_extra : base;
        const double height = wrapped + shift;
        return height;
    }

    void measure(VirtualRowMeasure& request) {
        ++measured;
        request.height = height_for(request.row.value, request.width);
    }

    void paint(VirtualRowPaint& request) {
        ++painted;
        if (request.painter == nullptr || request.view != view) null_painter = true;
        if (request.selected != request.states.contains(AnatomyState::selected)) states_disagree = true;
        if (request.mirrored) mirrored_seen = true;
        if (!(request.foreground ==
              item_content_text(*request.view, ControlVisualRole::selection, request.states))) {
            foreground_disagrees = true;
        }
        if (try_reentry && view != nullptr) {
            try {
                (*view).reset_rows(3U);
            } catch (const std::logic_error&) {
                reentry_refused = true;
            }
        }
    }

    void describe(VirtualRowDescription& request) {
        ++described;
        request.name.append("Row ");
        request.name.append(std::to_string(request.row.value));
        request.value.append("Message text of row ");
        request.value.append(std::to_string(request.row.value));
    }

    [[nodiscard]] VirtualRowsCallbacks callbacks() {
        VirtualRowsCallbacks bound{};
        bound.measure = Delegate<VirtualRowMeasure&>::bind<SyntheticRows, &SyntheticRows::measure>(*this);
        bound.paint = Delegate<VirtualRowPaint&>::bind<SyntheticRows, &SyntheticRows::paint>(*this);
        bound.describe = Delegate<VirtualRowDescription&>::bind<SyntheticRows, &SyntheticRows::describe>(*this);
        return bound;
    }

    double shift{};
    std::size_t measured{};
    std::size_t painted{};
    std::size_t described{};
    bool null_painter{};
    bool states_disagree{};
    bool foreground_disagrees{};
    bool mirrored_seen{};
    bool try_reentry{};
    bool reentry_refused{};
    VirtualRowsView* view{};
};

struct RecordSelection final {
    std::vector<stxlib::Optional<std::size_t>>* seen{};
    void operator()(const VirtualRowSelection& change) const {
        stxlib::Optional<std::size_t> current{};
        if (change.current.present()) current.set((*change.current.value()).value);
        (*seen).push_back(current);
    }
};

struct RecordActivation final {
    std::vector<std::size_t>* seen{};
    void operator()(VirtualRowIndex row) const { (*seen).push_back(row.value); }
};

struct RecordSelectedCount final {
    std::vector<std::size_t>* seen{};
    void operator()(const VirtualRowSelection& change) const { (*seen).push_back(change.selected_count); }
};

struct RecordScroll final {
    std::vector<VirtualRowScroll>* seen{};
    void operator()(const VirtualRowScroll& change) const { (*seen).push_back(change); }
};

std::shared_ptr<VirtualRowsView> make_view(SyntheticRows& rows, std::size_t count) {
    std::shared_ptr<VirtualRowsView> view = make_control<VirtualRowsView>(StableId("rows"));
    (*view).set_estimated_row_height(estimate);
    (*view).set_row_callbacks(rows.callbacks());
    (*view).reset_rows(count);
    rows.view = view.get();
    return view;
}

stxlib::Optional<VirtualRowIndex> some_row(std::size_t value) {
    const stxlib::Optional<VirtualRowIndex> row = stxlib::Optional<VirtualRowIndex>::of(VirtualRowIndex{value});
    return row;
}

bool key(Window& window, std::uint32_t physical) {
    KeyEvent event{KeyAction::down, physical};
    const bool handled = window.dispatch_key(event);
    return handled;
}

bool key_with(Window& window, std::uint32_t physical, Modifier modifiers) {
    KeyEvent event{KeyAction::down, physical};
    event.modifiers = modifiers;
    const bool handled = window.dispatch_key(event);
    return handled;
}

// The middle of a row, in window coordinates (the view is the root at the
// origin).
Point row_middle(const VirtualRowsView& view, std::size_t row) {
    const Rect bounds = view.row_bounds(VirtualRowIndex{row});
    const Point middle{bounds.x + bounds.width / 2.0, bounds.y + bounds.height / 2.0};
    return middle;
}

void press_at(Window& window, Point point, Modifier modifiers) {
    PointerEvent down{};
    down.action = PointerAction::down;
    down.button = PointerButton::primary;
    down.position = point;
    down.modifiers = modifiers;
    static_cast<void>(window.dispatch_pointer(down));
}

void release_at(Window& window, Point point) {
    PointerEvent up{};
    up.action = PointerAction::up;
    up.button = PointerButton::primary;
    up.position = point;
    static_cast<void>(window.dispatch_pointer(up));
}

void move_to(Window& window, Point point) {
    PointerEvent move{};
    move.action = PointerAction::move;
    move.position = point;
    static_cast<void>(window.dispatch_pointer(move));
}

void click_row(Window& window, const VirtualRowsView& view, std::size_t row, Modifier modifiers) {
    const Point point = row_middle(view, row);
    press_at(window, point, modifiers);
    release_at(window, point);
}

bool ranges_are(const VirtualRowsView& view, const std::vector<VirtualRowRange>& expected) {
    const std::span<const VirtualRowRange> ranges = view.selected_ranges();
    if (ranges.size() != expected.size()) return false;
    for (std::size_t index = 0U; index < ranges.size(); ++index) {
        if (ranges[index] != expected[index]) return false;
    }
    return true;
}

VirtualRowRange rows_from(std::size_t first, std::size_t count) {
    const VirtualRowRange range{VirtualRowIndex{first}, count};
    return range;
}

bool wheel(Window& window, double lines) {
    PointerEvent event{};
    event.action = PointerAction::wheel;
    event.position = {100.0, 100.0};
    event.wheel_delta = {0.0, lines};
    const bool handled = window.dispatch_pointer(event);
    return handled;
}

// The total height every row contributes: measured rows their own height
// at the current width, the rest the estimate.
double expected_total(const VirtualRowsView& view, const SyntheticRows& rows, std::size_t& measured_rows) {
    const double width = view.viewport_bounds().width;
    double total = 0.0;
    measured_rows = 0U;
    for (std::size_t row = 0; row < view.row_count(); ++row) {
        if (view.row_measured(VirtualRowIndex{row})) {
            ++measured_rows;
            total += rows.height_for(row, width);
        } else {
            total += estimate;
        }
    }
    return total;
}

void refinement_invariants() {
    SyntheticRows rows;
    std::shared_ptr<VirtualRowsView> view = make_view(rows, 20'000U);
    Window window(view, {400.0, 300.0});
    window.perform_layout();
    require((*view).viewport_bounds().width == 383.0 && (*view).viewport_bounds().height == 300.0,
            "the viewport is the client less the scroll bar's column");
    std::size_t measured_rows = 0U;
    double total = expected_total(*view, rows, measured_rows);
    require((*view).content_height() == total, "the total is the measured heights plus the estimate for the rest");
    require(measured_rows == rows.measured && measured_rows > 0U && measured_rows <= 100U,
            "startup measures only the rows near the viewport, each once");
    require((*view).row_measured(VirtualRowIndex{0U}) && !(*view).row_measured(VirtualRowIndex{1'000U}),
            "rows never shown stay estimated");
    (*view).scroll_to_offset((*view).scroll_offset());
    require((*view).statistics().last_settle_measured == 0U && rows.measured == measured_rows,
            "a settle with nothing new measures nothing");

    Sequence sequence;
    for (std::size_t step = 0; step < 40U; ++step) {
        const double target = static_cast<double>(sequence.next(500'000U));
        (*view).scroll_to_offset(target);
        total = expected_total(*view, rows, measured_rows);
        require((*view).content_height() == total, "every refinement keeps the total exact");
        require(measured_rows == rows.measured, "no row is measured twice at one width");
        const VirtualRowIndex first = (*view).first_visible_row();
        const VirtualRowIndex end = (*view).end_visible_row();
        require(first < end && (*view).row_measured(first) &&
                    (*view).row_measured(VirtualRowIndex{end.value - 1U}),
                "every visible row is measured");
        const Rect top = (*view).row_bounds(first);
        require(top.y <= 0.0 && top.y + top.height > 0.0, "the first visible row meets the viewport's top");
    }
}

void anchor_stability() {
    SyntheticRows rows;
    std::shared_ptr<VirtualRowsView> view = make_view(rows, 100'000U);
    Window window(view, {400.0, 300.0});
    window.perform_layout();
    const std::uint64_t corrections = (*view).statistics().anchor_corrections;
    (*view).scroll_to_row(VirtualRowIndex{50'000U}, VirtualRowAlignment::start);
    require((*view).row_bounds(VirtualRowIndex{50'000U}).y == 0.0,
            "a jumped-to row lands at the top though the rows above it were refined");
    require((*view).row_measured(VirtualRowIndex{49'999U}) &&
                (*view).statistics().anchor_corrections > corrections,
            "the overscan above the anchor was measured and the offset corrected");

    // An edit of measured rows above the viewport: they are measured again
    // with new heights, and the anchor stays put.
    rows.shift = 7.0;
    // Rows 49,997 to 49,999 are at most 45 units tall each: all three lie in
    // the 150-unit overscan above the anchor.
    (*view).refresh_rows(VirtualRowIndex{49'997U}, 3U);
    window.perform_layout();
    require((*view).row_measured(VirtualRowIndex{49'998U}) &&
                (*view).row_bounds(VirtualRowIndex{49'998U}).height ==
                    rows.height_for(49'998U, (*view).viewport_bounds().width),
            "refreshed rows in the overscan are measured again");
    require((*view).row_bounds(VirtualRowIndex{50'000U}).y == 0.0, "an edit above the anchor does not move it");
    rows.shift = 0.0;

    // Insertions and erasures above the anchor move its index, not its place.
    (*view).insert_rows(VirtualRowIndex{0U}, 1'000U);
    window.perform_layout();
    require((*view).row_count() == 101'000U && (*view).row_bounds(VirtualRowIndex{51'000U}).y == 0.0,
            "rows inserted above keep the anchor where it was");
    (*view).erase_rows(VirtualRowIndex{10U}, 500U);
    window.perform_layout();
    require((*view).row_bounds(VirtualRowIndex{50'500U}).y == 0.0, "rows erased above keep the anchor where it was");
    // Erasing the anchor row itself: the next row takes its place.
    (*view).erase_rows(VirtualRowIndex{50'500U}, 3U);
    window.perform_layout();
    require((*view).row_bounds(VirtualRowIndex{50'500U}).y == 0.0, "the row after an erased anchor takes its place");

    // A wider column forgets every measured height (the rows rewrap) and
    // measures again around the anchor.
    const std::size_t before = rows.measured;
    window.resize({500.0, 300.0});
    window.perform_layout();
    require((*view).viewport_bounds().width == 483.0 && rows.measured > before,
            "a new width measures the rows in view again");
    require((*view).row_bounds(VirtualRowIndex{50'500U}).y == 0.0 &&
                (*view).row_bounds(VirtualRowIndex{50'500U}).height == rows.height_for(50'500U, 483.0),
            "the anchor keeps its place across a width change, at its new height");
    require(!(*view).row_measured(VirtualRowIndex{10'000U}), "heights measured at the old width are forgotten");

    // Following the tail, at the end the anchor is the end: appended rows
    // keep the view at the bottom.
    (*view).set_follow_tail(true);
    const std::size_t last = (*view).row_count() - 1U;
    (*view).scroll_to_row(VirtualRowIndex{last}, VirtualRowAlignment::end);
    require((*view).scroll_offset() == (*view).content_height() - 300.0, "the last row's bottom is at the bottom");
    (*view).insert_rows(VirtualRowIndex{(*view).row_count()}, 10U);
    window.perform_layout();
    require((*view).scroll_offset() == (*view).content_height() - 300.0 &&
                (*view).row_measured(VirtualRowIndex{(*view).row_count() - 1U}),
            "appended rows are measured and the view follows the end");
}

void scroll_to_index() {
    SyntheticRows rows;
    std::shared_ptr<VirtualRowsView> view = make_view(rows, 10'000U);
    Window window(view, {400.0, 300.0});
    window.perform_layout();
    const VirtualRowIndex target{777U};
    (*view).scroll_to_row(target, VirtualRowAlignment::start);
    Rect bounds = (*view).row_bounds(target);
    require(bounds.y == 0.0 && (*view).row_measured(target), "start puts the row's top at the top");
    (*view).scroll_to_row(target, VirtualRowAlignment::center);
    bounds = (*view).row_bounds(target);
    require(bounds.y == (300.0 - bounds.height) / 2.0, "center puts the row's middle at the middle");
    (*view).scroll_to_row(target, VirtualRowAlignment::end);
    bounds = (*view).row_bounds(target);
    require(bounds.y + bounds.height == 300.0, "end puts the row's bottom at the bottom");
    const double offset = (*view).scroll_offset();
    (*view).scroll_to_row(target, VirtualRowAlignment::nearest);
    require((*view).scroll_offset() == offset, "nearest leaves a row in view where it is");
    (*view).scroll_to_row(VirtualRowIndex{5'000U}, VirtualRowAlignment::nearest);
    bounds = (*view).row_bounds(VirtualRowIndex{5'000U});
    require(bounds.y + bounds.height == 300.0, "nearest brings a row from below to the bottom");
    (*view).scroll_to_row(VirtualRowIndex{4'000U}, VirtualRowAlignment::nearest);
    require((*view).row_bounds(VirtualRowIndex{4'000U}).y == 0.0, "nearest brings a row from above to the top");
    (*view).scroll_to_row(VirtualRowIndex{0U}, VirtualRowAlignment::end);
    require((*view).scroll_offset() == 0.0, "the first row clamps to the top");
    bool threw = false;
    try {
        (*view).scroll_to_row(VirtualRowIndex{10'000U}, VirtualRowAlignment::start);
    } catch (const std::out_of_range&) {
        threw = true;
    }
    require(threw, "a row past the end is refused");
    // A jump before the first layout lands once the view is laid out.
    SyntheticRows early_rows;
    std::shared_ptr<VirtualRowsView> early = make_view(early_rows, 10'000U);
    (*early).scroll_to_row(VirtualRowIndex{6'000U}, VirtualRowAlignment::start);
    Window early_window(early, {400.0, 300.0});
    early_window.perform_layout();
    require((*early).row_bounds(VirtualRowIndex{6'000U}).y == 0.0, "a jump before layout is kept by the anchor");
}

// A million rows: each settle and each paint does work bounded by the
// viewport, whatever the row count. Counted: rows measured per settle, rows
// painted per paint, the index's runs and depth.
void million_rows_bounded_work() {
    SyntheticRows rows;
    std::shared_ptr<VirtualRowsView> view = make_view(rows, 1'000'000U);
    Window window(view, {400.0, 300.0});
    window.perform_layout();
    // Rows are at least 14 units tall at this width: a band of 600 units
    // holds at most 44 rows; refinement passes may measure rows a pass's
    // band met before the offset settled, so the bound allows twice that.
    constexpr std::size_t settle_bound = 100U;
    constexpr std::size_t paint_bound = 300U / 14U + 2U;
    require(rows.measured > 0U && rows.measured <= settle_bound && (*view).statistics().rows_measured == rows.measured,
            "startup measures a viewport's rows, not a million");
    require((*view).statistics().index_runs <= 2U * rows.measured + 1U, "the index holds runs, not rows");
    RecordingPainter painter;
    std::size_t painted = rows.painted;
    static_cast<void>(window.paint(painter, {0.0, 0.0, 400.0, 300.0}));
    require(rows.painted > painted && rows.painted - painted <= paint_bound && !rows.null_painter && !rows.states_disagree,
            "a paint draws only the visible rows");
    require(!rows.foreground_disagrees, "each row's foreground is the theme's text for its states");

    Sequence sequence;
    std::size_t operations = 0U;
    for (std::size_t step = 0; step < 300U; ++step) {
        const std::size_t kind = step % 3U;
        if (kind == 0U) {
            const VirtualRowIndex target{sequence.next(1'000'000U)};
            (*view).scroll_to_row(target, VirtualRowAlignment::start);
            require((*view).row_bounds(target).y == 0.0, "every jump lands on its row");
        } else if (kind == 1U) {
            require(wheel(window, -2.0), "the wheel scrolls the view");
        } else {
            (*view).scroll_to_offset((*view).scroll_offset() + 2'500.0);
        }
        ++operations;
        window.perform_layout();
        const VirtualRowsStatistics counted = (*view).statistics();
        require(counted.last_settle_measured <= settle_bound &&
                    counted.last_settle_passes <= VirtualRowsView::maximum_settle_passes,
                "each settle measures a bounded number of rows");
        painted = rows.painted;
        static_cast<void>(window.paint(painter, {0.0, 0.0, 400.0, 300.0}));
        require(rows.painted - painted <= paint_bound, "each paint draws a bounded number of rows");
        require(counted.index_depth <= 17U, "the index stays within its depth bound");
    }
    const VirtualRowsStatistics counted = (*view).statistics();
    require(rows.measured <= settle_bound * (operations + 1U) && counted.rows_measured == rows.measured,
            "the whole walk measured at most a bounded number of rows per operation");
    require(counted.index_runs <= 2U * rows.measured + 1U, "the index's runs grow only with the measured rows");
    (*view).scroll_to_row(VirtualRowIndex{999'999U}, VirtualRowAlignment::end);
    require((*view).end_visible_row().value == 1'000'000U, "the last of a million rows is reachable");
}

void keyboard_and_activation() {
    SyntheticRows rows;
    std::shared_ptr<VirtualRowsView> view = make_view(rows, 5'000U);
    Window window(view, {400.0, 300.0});
    window.perform_layout();
    std::vector<stxlib::Optional<std::size_t>> selections;
    std::vector<std::size_t> activations;
    SubscriptionToken selected = (*view).selection_changed().subscribe(RecordSelection{&selections});
    SubscriptionToken activated = (*view).row_activated().subscribe(RecordActivation{&activations});
    require(window.request_focus(view), "the view takes focus");
    require(key(window, PhysicalKey::down) && (*view).selected_row() == some_row(0U),
            "Down with no selection selects the first visible row");
    require(key(window, PhysicalKey::down) && (*view).selected_row() == some_row(1U),
            "Down moves the selection a row");
    const bool paged_down = key(window, PhysicalKey::page_down);
    const stxlib::Optional<VirtualRowIndex> after_page_down = (*view).selected_row();
    require(paged_down && after_page_down.present() && (*after_page_down.value()).value > 5U,
            "Page Down moves the selection by a viewport");
    require(key(window, PhysicalKey::end) && (*view).selected_row() == some_row(4'999U) &&
                (*view).end_visible_row().value == 5'000U,
            "End selects and reveals the last row");
    require(key(window, PhysicalKey::up) && (*view).selected_row() == some_row(4'998U),
            "Up moves the selection back a row");
    require(key(window, PhysicalKey::home) && (*view).selected_row() == some_row(0U) &&
                (*view).scroll_offset() == 0.0,
            "Home selects and reveals the first row");
    require(key(window, PhysicalKey::enter) && activations == std::vector<std::size_t>({0U}),
            "Enter activates the selected row");
    require(selections.size() == 6U && selections.back() == stxlib::Optional<std::size_t>::of(0U),
            "every selection change is raised once");

    // The selection follows its row through insertions and is dropped with
    // it by an erasure.
    (*view).set_selected_row(stxlib::Optional<VirtualRowIndex>::of(VirtualRowIndex{10U}));
    (*view).insert_rows(VirtualRowIndex{0U}, 5U);
    require((*view).selected_row() == some_row(15U), "an insertion above moves the selection");
    const std::size_t raised = selections.size();
    (*view).erase_rows(VirtualRowIndex{14U}, 3U);
    require((*view).selected_row().absent() && selections.size() == raised + 1U &&
                selections.back().absent(),
            "erasing the selected row unselects it and says so");
    static_cast<void>(selected);
    static_cast<void>(activated);
}

void accessibility() {
    SyntheticRows rows;
    std::shared_ptr<VirtualRowsView> view = make_view(rows, 1'000'000U);
    (*view).accessible_name = "Messages";
    Window window(view, {400.0, 300.0});
    window.perform_layout();
    (*view).set_selected_row(stxlib::Optional<VirtualRowIndex>::of(VirtualRowIndex{2U}));
    const SemanticDescriptor descriptor = (*view).semantic_descriptor();
    require(descriptor.role == SemanticRole::list && descriptor.name == "Messages" &&
                descriptor.row_count == stxlib::Optional<std::size_t>::of(1'000'000U) && descriptor.value == "Row 2",
            "the view is a named list sized by every row, its value the selected row's name");
    std::vector<SemanticNode> children = (*view).semantic_virtual_children();
    const std::size_t realized = (*view).end_visible_row().value - (*view).first_visible_row().value;
    require(children.size() == realized + 1U && realized > 0U && realized <= 300U / 14U + 2U,
            "only the realized rows are children, with the live region after them");
    require(children.back().role == SemanticRole::live_region && children.back().stable_id == "rows.announcements" &&
                children.back().name.empty(),
            "the live region is present, silent before any announcement");
    require(children[0].role == SemanticRole::list_item && children[0].stable_id == "rows.row-0" &&
                children[0].name == "Row 0" && children[0].value == "Message text of row 0" &&
                children[0].position_in_set == stxlib::Optional<std::size_t>::of(1U) &&
                children[0].set_size == stxlib::Optional<std::size_t>::of(1'000'000U),
            "a row is a list item named by the describe target, placed in the whole set");
    require(has_semantic_state(children[2].states, SemanticState::selected) &&
                !has_semantic_state(children[1].states, SemanticState::selected),
            "the selected row says so");
    require((*view).realized_item_count() == realized && (*view).realized_item_stable_id(1U) == "rows.row-1",
            "the realized items match the semantic children");
    std::vector<std::size_t> activations;
    SubscriptionToken activated = (*view).row_activated().subscribe(RecordActivation{&activations});
    require((*view).on_semantic_child_action("rows.row-4", SemanticAction::select, {}) &&
                (*view).selected_row() == some_row(4U),
            "the select action selects the row");
    require((*view).on_semantic_child_action("rows.row-5", SemanticAction::press, {}) &&
                activations == std::vector<std::size_t>({5U}),
            "the press action activates the row");
    require(!(*view).on_semantic_child_action("rows.row-05", SemanticAction::select, {}) &&
                !(*view).on_semantic_child_action("rows.row-1000000", SemanticAction::select, {}) &&
                !(*view).on_semantic_child_action("rows.row-", SemanticAction::select, {}) &&
                !(*view).on_semantic_child_action("other.row-1", SemanticAction::select, {}) &&
                !(*view).on_semantic_child_action("rows.row-6", SemanticAction::expand, {}),
            "malformed, unknown and unsupported child actions are refused");
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    require(snapshot.node_count > realized, "the window publishes the rows in its snapshot");
    (*view).scroll_to_row(VirtualRowIndex{777'777U}, VirtualRowAlignment::start);
    children = (*view).semantic_virtual_children();
    require(!children.empty() && children[0].stable_id == "rows.row-777777" &&
                children[0].position_in_set == stxlib::Optional<std::size_t>::of(777'778U),
            "after a jump the children are the rows in view");
    static_cast<void>(activated);
}

void right_to_left() {
    SyntheticRows rows;
    std::shared_ptr<VirtualRowsView> view = make_view(rows, 1'000U);
    (*view).layout_direction = LayoutDirection::right_to_left;
    Window window(view, {400.0, 300.0});
    window.perform_layout();
    const VirtualRowsView::Parts parts = (*view).parts();
    require(parts.vertical_scroll_bar.present && parts.vertical_scroll_bar.bounds.x == 0.0 &&
                (*view).viewport_bounds().x == 17.0,
            "right to left the scroll bar is at the left edge");
    require((*view).row_bounds(VirtualRowIndex{0U}).x == 17.0, "rows fill the viewport");
    RecordingPainter painter;
    static_cast<void>(window.paint(painter, {0.0, 0.0, 400.0, 300.0}));
    require(rows.mirrored_seen, "the paint target is told the rows are mirrored");
}

void refusals_and_reentrancy() {
    SyntheticRows rows;
    std::shared_ptr<VirtualRowsView> view = make_view(rows, 100U);
    Window window(view, {400.0, 300.0});
    window.perform_layout();
    bool threw = false;
    try {
        (*view).reset_rows(VirtualRowsView::maximum_rows + 1U);
    } catch (const std::length_error&) {
        threw = true;
    }
    require(threw && (*view).row_count() == 100U, "too many rows are refused and nothing changes");
    threw = false;
    try {
        (*view).erase_rows(VirtualRowIndex{90U}, 11U);
    } catch (const std::out_of_range&) {
        threw = true;
    }
    require(threw && (*view).row_count() == 100U, "an erasure past the end is refused");
    threw = false;
    try {
        (*view).set_estimated_row_height(0.0);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    require(threw && (*view).estimated_row_height() == estimate, "an estimate below the minimum is refused");
    threw = false;
    try {
        (*view).scroll_to_offset(std::numeric_limits<double>::quiet_NaN());
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    require(threw, "a scroll offset that is not finite is refused");
    rows.try_reentry = true;
    RecordingPainter painter;
    static_cast<void>(window.paint(painter, {0.0, 0.0, 400.0, 300.0}));
    require(rows.reentry_refused && (*view).row_count() == 100U,
            "a target cannot change the rows while the view calls it");
    rows.try_reentry = false;
    // Empty targets: rows stay at the estimate and are named by position.
    (*view).set_row_callbacks(VirtualRowsCallbacks{});
    (*view).reset_rows(50U);
    window.perform_layout();
    require((*view).row_bounds(VirtualRowIndex{3U}).height == estimate, "without a measure target rows keep the estimate");
    const std::vector<SemanticNode> children = (*view).semantic_virtual_children();
    require(!children.empty() && children[0].name == "1", "without a describe target rows are named by position");
}

// The background is the theme's well for the view's surface, painted
// through the theme engine, with back_color as the per-control override of
// its ground (published on the well part and painted there).
void themed_background() {
    SyntheticRows rows;
    std::shared_ptr<VirtualRowsView> view = make_view(rows, 100U);
    Window window(view, {400.0, 300.0});
    window.perform_layout();
    require(!(*view).parts().well.authored_background.present(), "without back_color the theme's ground stands");
    const Color override_colour = Color::rgba(12, 34, 56);
    (*view).back_color = stxlib::Optional<Color>::of(override_colour);
    window.perform_layout();
    RecordingPainter painter;
    (*view).on_paint(painter, (*view).client_rectangle());
    require((*view).parts().well.authored_background == stxlib::Optional<Color>::of(override_colour) &&
                contains_colour(painter.fills, override_colour),
            "back_color overrides the well's ground and is painted through it");
}

// Follow tail: at the end, appended rows keep the view at the end; a scroll
// away stops following, so appended rows leave the content still, and a
// return to the end resumes. Without follow_tail a view at the end keeps
// its bottom row anchored.
void follow_tail() {
    SyntheticRows rows;
    std::shared_ptr<VirtualRowsView> view = make_view(rows, 1'000U);
    Window window(view, {400.0, 300.0});
    window.perform_layout();

    (*view).scroll_to_offset((*view).content_height());
    const double still = (*view).scroll_offset();
    require(!(*view).follow_tail() && !(*view).following_tail(), "follow_tail is off by default");
    (*view).insert_rows(VirtualRowIndex{(*view).row_count()}, 5U);
    window.perform_layout();
    require((*view).scroll_offset() == still && (*view).scroll_offset() < (*view).content_height() - 300.0,
            "without follow_tail appended rows arrive below the viewport");

    (*view).set_follow_tail(true);
    require(!(*view).following_tail(), "turning it on away from the end does not follow");
    (*view).scroll_to_offset((*view).content_height());
    require((*view).following_tail(), "reaching the end follows");
    for (std::size_t burst = 0; burst < 3U; ++burst) {
        (*view).insert_rows(VirtualRowIndex{(*view).row_count()}, 4U);
        window.perform_layout();
        require((*view).following_tail() && (*view).scroll_offset() == (*view).content_height() - 300.0,
                "appended rows keep a following view at the end, measured");
    }

    // A user scroll away (one wheel notch up) stops following.
    require(wheel(window, 1.0), "the wheel scrolls up");
    require(!(*view).following_tail(), "a scroll away from the end stops following");
    const double away = (*view).scroll_offset();
    const VirtualRowIndex top_row = (*view).first_visible_row();
    const double top_y = (*view).row_bounds(top_row).y;
    (*view).insert_rows(VirtualRowIndex{(*view).row_count()}, 20U);
    window.perform_layout();
    require((*view).scroll_offset() == away && (*view).row_bounds(top_row).y == top_y && !(*view).following_tail(),
            "while not following appended rows leave the content still");

    // The program's scroll to the last row returns to the end and resumes.
    (*view).scroll_to_row(VirtualRowIndex{(*view).row_count() - 1U}, VirtualRowAlignment::end);
    require((*view).following_tail(), "returning to the end resumes following");
    (*view).insert_rows(VirtualRowIndex{(*view).row_count()}, 2U);
    window.perform_layout();
    require((*view).scroll_offset() == (*view).content_height() - 300.0, "following again after the return");

    // Erasing rows at the end while following keeps the view at the end.
    (*view).erase_rows(VirtualRowIndex{(*view).row_count() - 3U}, 3U);
    window.perform_layout();
    require((*view).following_tail() && (*view).scroll_offset() == (*view).content_height() - 300.0,
            "erasing the last rows keeps a following view at the end");

    (*view).set_follow_tail(false);
    require(!(*view).following_tail(), "turning it off stops following at once");
}

// Appended rows are announced once per layout through the live region,
// coalesced, with the new total; insertions before the end and resets are
// not announced, and announces_appends turns it off.
void append_announcements() {
    SyntheticRows rows;
    std::shared_ptr<VirtualRowsView> view = make_view(rows, 100U);
    Window window(view, {400.0, 300.0});
    window.perform_layout();
    require((*view).announces_appends() && (*view).announcement().empty(), "nothing is announced at first");

    std::vector<SemanticNode> before = (*view).semantic_virtual_children();
    (*view).insert_rows(VirtualRowIndex{100U}, 3U);
    (*view).insert_rows(VirtualRowIndex{103U}, 1U);
    (*view).insert_rows(VirtualRowIndex{104U}, 2U);
    require((*view).announcement().empty(), "appends wait for the layout");
    window.perform_layout();
    require((*view).announcement() == "6 new rows, 106 in all", "three appends make one announcement");
    std::vector<SemanticNode> after = (*view).semantic_virtual_children();
    require(after.back().role == SemanticRole::live_region && after.back().name == "6 new rows, 106 in all" &&
                semantic_announcement_due(&before.back(), after.back()),
            "the live region is renamed, so hosts announce it politely");

    // A layout with nothing appended leaves the region alone.
    window.perform_layout();
    std::vector<SemanticNode> again = (*view).semantic_virtual_children();
    require(!semantic_announcement_due(&after.back(), again.back()), "no append, no announcement");

    // One row is singular; an equal count still renames by its total.
    (*view).insert_rows(VirtualRowIndex{106U}, 1U);
    window.perform_layout();
    require((*view).announcement() == "1 new row, 107 in all", "one appended row");

    // Insertions before the end are not announced.
    (*view).insert_rows(VirtualRowIndex{10U}, 5U);
    window.perform_layout();
    require((*view).announcement() == "1 new row, 107 in all", "an insertion before the end is not announced");

    // A reset drops a pending count.
    (*view).insert_rows(VirtualRowIndex{(*view).row_count()}, 9U);
    (*view).reset_rows(50U);
    window.perform_layout();
    require((*view).announcement() == "1 new row, 107 in all", "a reset is not announced");

    // Turned off, appends are not counted.
    (*view).set_announces_appends(false);
    (*view).insert_rows(VirtualRowIndex{50U}, 4U);
    window.perform_layout();
    require((*view).announcement() == "1 new row, 107 in all", "announces_appends off is silent");
    (*view).set_announces_appends(true);
    (*view).insert_rows(VirtualRowIndex{54U}, 2U);
    window.perform_layout();
    require((*view).announcement() == "2 new rows, 56 in all", "announcing again once turned back on");
}

// The measured-row budget: a long scroll keeps the measured rows (and so
// the index's bytes) bounded, forgetting rows far from the view, and the
// rows on screen keep their place when the budget forgets rows above them.
void measured_row_budget() {
    constexpr std::size_t budget = 2'000U;
    // The band: the viewport and half a viewport above and below, over the
    // shortest row (14 units), plus the straddling rows.
    constexpr std::size_t band_rows = 600U / 14U + 2U;
    SyntheticRows rows;
    std::shared_ptr<VirtualRowsView> view = make_view(rows, 1'000'000U);
    Window window(view, {400.0, 300.0});
    window.perform_layout();
    SyntheticRows open_rows;
    std::shared_ptr<VirtualRowsView> open = make_view(open_rows, 1'000'000U);
    Window open_window(open, {400.0, 300.0});
    open_window.perform_layout();
    require((*view).measured_row_budget().absent(), "no budget by default");
    (*view).set_measured_row_budget(stxlib::Optional<std::size_t>::of(budget));
    for (std::size_t step = 0U; step < 400U; ++step) {
        (*view).scroll_to_offset((*view).scroll_offset() + 2'500.0);
        (*open).scroll_to_offset((*open).scroll_offset() + 2'500.0);
        require((*view).statistics().index_measured <= budget + 1U + band_rows,
                "the measured rows stay within the budget and the band");
        require((*view).row_measured((*view).first_visible_row()), "the rows in view stay measured");
    }
    const VirtualRowsStatistics bounded = (*view).statistics();
    const VirtualRowsStatistics unbounded = (*open).statistics();
    require(unbounded.index_measured > 3U * budget && unbounded.budget_compactions == 0U,
            "without a budget every measured row is kept");
    require(bounded.rows_forgotten > 0U && bounded.budget_compactions > 0U &&
                bounded.index_bytes < unbounded.index_bytes && bounded.index_runs < unbounded.index_runs,
            "the budget forgets far rows and holds fewer bytes");

    // A smaller budget forgets rows above the viewport at once; the anchor
    // keeps the rows on screen still.
    const VirtualRowIndex top = (*view).first_visible_row();
    const double top_y = (*view).row_bounds(top).y;
    (*view).set_measured_row_budget(stxlib::Optional<std::size_t>::of(200U));
    require((*view).statistics().index_measured <= 201U + band_rows && (*view).first_visible_row() == top &&
                (*view).row_bounds(top).y == top_y,
            "forgetting rows above the view does not move the rows on screen");
    (*view).set_measured_row_budget(stxlib::Optional<std::size_t>::none());
    require((*view).measured_row_budget().absent(), "the budget can be lifted");
}

// Extended selection with ListBox's conventions: a press, Shift and Ctrl
// presses, Shift with a key, Ctrl+Space, a drag past the viewport's edge,
// insertions and erasures, the single mode, and the programmatic calls.
void extended_selection() {
    SyntheticRows rows;
    std::shared_ptr<VirtualRowsView> view = make_view(rows, 5'000U);
    Window window(view, {400.0, 300.0});
    window.perform_layout();
    std::vector<std::size_t> counts;
    SubscriptionToken counted = (*view).selection_changed().subscribe(RecordSelectedCount{&counts});
    (*view).set_selection_mode(ListSelectionMode::multiple_extended);
    require(has_semantic_state((*view).semantic_descriptor().states, SemanticState::multiselectable),
            "the extended mode is multiselectable");

    click_row(window, *view, 2U, Modifier::none);
    require(ranges_are(*view, {rows_from(2U, 1U)}) && (*view).selected_row() == some_row(2U),
            "a press selects its row alone");
    click_row(window, *view, 5U, Modifier::shift);
    require(ranges_are(*view, {rows_from(2U, 4U)}) && (*view).selected_row() == some_row(5U) &&
                (*view).selected_row_count() == 4U && counts.back() == 4U,
            "Shift with a press selects from the anchor");
    click_row(window, *view, 3U, Modifier::control);
    require(ranges_are(*view, {rows_from(2U, 1U), rows_from(4U, 2U)}) &&
                !(*view).row_selected(VirtualRowIndex{3U}) && (*view).selected_row() == some_row(3U),
            "Ctrl with a press toggles its row off, splitting the range");
    click_row(window, *view, 3U, Modifier::control);
    require(ranges_are(*view, {rows_from(2U, 4U)}), "toggling it back on joins the ranges");
    require(key_with(window, PhysicalKey::down, Modifier::shift) && ranges_are(*view, {rows_from(3U, 2U)}) &&
                (*view).selected_row() == some_row(4U),
            "Shift+Down extends from the anchor the last Ctrl press set");
    require(key_with(window, PhysicalKey::space, Modifier::control) && ranges_are(*view, {rows_from(3U, 1U)}) &&
                (*view).selected_row() == some_row(4U),
            "Ctrl+Space toggles the current row");
    std::vector<SemanticNode> children = (*view).semantic_virtual_children();
    require(has_semantic_state(children[3].states, SemanticState::selected) &&
                !has_semantic_state(children[4].states, SemanticState::selected) &&
                has_semantic_state(children[4].states, SemanticState::focused),
            "the semantic rows show the ranges and the current row");

    // A drag extends from the press to the row under the pointer, and past
    // the viewport's bottom to the row just below it, which scrolls in.
    press_at(window, row_middle(*view, 1U), Modifier::none);
    move_to(window, row_middle(*view, 4U));
    require(ranges_are(*view, {rows_from(1U, 4U)}), "a drag extends the range to the row under the pointer");
    const std::size_t below = (*view).end_visible_row().value;
    move_to(window, Point{100.0, 320.0});
    const Rect revealed = (*view).row_bounds(VirtualRowIndex{below});
    require(ranges_are(*view, {rows_from(1U, below)}) && (*view).selected_row() == some_row(below) &&
                revealed.y + revealed.height == 300.0,
            "past the bottom the drag takes the next row and scrolls it in");
    release_at(window, Point{100.0, 320.0});
    move_to(window, Point{100.0, 150.0});
    require(ranges_are(*view, {rows_from(1U, below)}), "after the release a move does not select");

    // Inserted rows are unselected; an erasure joins what it brings
    // together and says so.
    (*view).insert_rows(VirtualRowIndex{5U}, 2U);
    require(ranges_are(*view, {rows_from(1U, 4U), rows_from(7U, below - 4U)}),
            "rows inserted inside a range split it");
    const std::size_t raised = counts.size();
    (*view).erase_rows(VirtualRowIndex{3U}, 6U);
    require(ranges_are(*view, {rows_from(1U, below - 4U)}) && counts.size() == raised + 1U &&
                counts.back() == below - 4U,
            "an erasure removes its rows from the ranges and joins the rest");

    (*view).set_selection_mode(ListSelectionMode::one);
    const stxlib::Optional<VirtualRowIndex> selected_now = (*view).selected_row();
    require(selected_now.present(), "a row is selected before the mode changes");
    const std::size_t current = (*selected_now.value()).value;
    require(ranges_are(*view, {rows_from(current, 1U)}) &&
                !has_semantic_state((*view).semantic_descriptor().states, SemanticState::multiselectable),
            "the single mode keeps the current row alone");
    bool refused = false;
    try {
        (*view).select_range(VirtualRowIndex{0U}, VirtualRowIndex{2U});
    } catch (const std::logic_error&) {
        refused = true;
    }
    require(refused, "select_range is refused in the single mode");
    (*view).set_selection_mode(ListSelectionMode::multiple_extended);
    (*view).select_range(VirtualRowIndex{2U}, VirtualRowIndex{0U});
    require(ranges_are(*view, {rows_from(0U, 3U)}) && (*view).selected_row() == some_row(0U),
            "select_range selects between the anchor and the current row");
    (*view).clear_selection();
    require((*view).selected_ranges().empty() && (*view).selected_row() == some_row(0U) && counts.back() == 0U,
            "clear_selection unselects every row and keeps the current one");
    static_cast<void>(counted);
}

// scrolled: once per settled move of the offset or the first visible row,
// with the tail state current; nothing for a scroll that moves nothing.
void scrolled_event() {
    SyntheticRows rows;
    std::shared_ptr<VirtualRowsView> view = make_view(rows, 10'000U);
    Window window(view, {400.0, 300.0});
    window.perform_layout();
    std::vector<VirtualRowScroll> scrolls;
    SubscriptionToken token = (*view).scrolled().subscribe(RecordScroll{&scrolls});
    (*view).scroll_to_offset(500.0);
    require(scrolls.size() == 1U && scrolls[0].offset == (*view).scroll_offset() &&
                scrolls[0].first_visible == (*view).first_visible_row() && !scrolls[0].following_tail,
            "a scroll is reported once, settled");
    (*view).scroll_to_offset((*view).scroll_offset());
    require(scrolls.size() == 1U, "a scroll that moves nothing is not reported");
    (*view).set_follow_tail(true);
    (*view).scroll_to_offset((*view).content_height());
    require(scrolls.size() == 2U && scrolls.back().following_tail, "reaching the end reports following");
    (*view).insert_rows(VirtualRowIndex{(*view).row_count()}, 5U);
    require(scrolls.size() == 3U && scrolls.back().following_tail &&
                scrolls.back().offset == (*view).scroll_offset(),
            "appended rows that move a following view are reported");
    require(wheel(window, 1.0) && scrolls.size() == 4U && !scrolls.back().following_tail,
            "a scroll away from the end reports that following stopped");
    static_cast<void>(token);
}

// invalidate_rows: measured again at once and repainted, only their
// rectangles when nothing moved; rows above the view keep it still.
void row_invalidation() {
    SyntheticRows rows;
    std::shared_ptr<VirtualRowsView> view = make_view(rows, 1'000U);
    Window window(view, {400.0, 300.0});
    window.perform_layout();
    const std::size_t measured = rows.measured;
    const Rect before = (*view).row_bounds(VirtualRowIndex{3U});
    (*view).invalidate_rows(VirtualRowIndex{2U}, 3U);
    require(rows.measured == measured + 3U && (*view).row_measured(VirtualRowIndex{3U}) &&
                (*view).row_bounds(VirtualRowIndex{3U}).y == before.y && (*view).statistics().partial_repaints == 1U,
            "unchanged rows are measured again at once and only their rectangles repainted");

    rows.shift = 7.0;
    const Rect first = (*view).row_bounds(VirtualRowIndex{0U});
    (*view).invalidate_rows(VirtualRowIndex{1U}, 1U);
    require((*view).row_bounds(VirtualRowIndex{1U}).height == rows.height_for(1U, (*view).viewport_bounds().width) &&
                (*view).row_bounds(VirtualRowIndex{0U}).y == first.y && (*view).statistics().partial_repaints == 1U,
            "a row that changed height is measured again and the viewport repainted, the anchor kept");

    (*view).scroll_to_row(VirtualRowIndex{500U}, VirtualRowAlignment::start);
    (*view).invalidate_rows(VirtualRowIndex{0U}, 400U);
    require((*view).row_bounds(VirtualRowIndex{500U}).y == 0.0 && (*view).statistics().partial_repaints == 1U,
            "rows above the view change nothing on screen");
    bool refused = false;
    try {
        (*view).invalidate_rows(VirtualRowIndex{999U}, 2U);
    } catch (const std::out_of_range&) {
        refused = true;
    }
    require(refused, "a range past the end is refused");
    rows.shift = 0.0;
}

// -- columns (F4) -----------------------------------------------------------------------

struct RecordHeaderClick final {
    std::vector<std::size_t>* seen{};
    void operator()(const VirtualRowsHeaderClick& click) const { (*seen).push_back(click.column); }
};

struct RecordColumnIndex final {
    std::vector<std::size_t>* seen{};
    void operator()(std::size_t column) const { (*seen).push_back(column); }
};

struct RecordColumnMove final {
    std::vector<VirtualRowsColumnMove>* seen{};
    void operator()(const VirtualRowsColumnMove& change) const { (*seen).push_back(change); }
};

struct SeenCell final {
    std::size_t row{};
    std::size_t column{};
    std::string stable_id;
    Rect content{};
    FontSpec font{};
};

struct RecordCells final {
    std::vector<SeenCell>* seen{};
    void operator()(ItemContentPaint& item) const {
        SeenCell cell{};
        cell.row = item.index;
        cell.column = item.column;
        cell.stable_id.assign(item.stable_id);
        cell.content = item.content;
        cell.font = item.font;
        (*seen).push_back(cell);
    }
};

VirtualRowsColumn column_of(std::string_view id, std::string_view header, double width) {
    VirtualRowsColumn column{};
    column.id.assign(id);
    column.header.assign(header);
    column.width = width;
    return column;
}

// Three columns: a (100), b (80) and c (60, not sortable).
std::vector<VirtualRowsColumn> three_columns() {
    std::vector<VirtualRowsColumn> columns{};
    columns.push_back(column_of("a", "Name", 100.0));
    columns.push_back(column_of("b", "Self", 80.0));
    columns.push_back(column_of("c", "Total", 60.0));
    columns[2].sortable = false;
    return columns;
}

bool refuses_columns(VirtualRowsView& view, const std::vector<VirtualRowsColumn>& columns) {
    try {
        view.set_columns(columns);
    } catch (const std::invalid_argument&) {
        return view.columns().empty();
    }
    return false;
}

std::vector<std::string_view> column_ids(const VirtualRowsView& view) {
    std::vector<std::string_view> ids{};
    for (const VirtualRowsColumn& column : view.columns()) ids.push_back(column.id);
    return ids;
}

void column_model() {
    SyntheticRows rows;
    std::shared_ptr<VirtualRowsView> view = make_view(rows, 1'000U);
    Window window(view, {400.0, 300.0});
    window.perform_layout();
    require((*view).column_header_bounds().empty() && (*view).viewport_bounds().y == 0.0 &&
                !(*view).parts().column_headers.present,
            "without columns there is no header strip and the viewport is as before");
    const std::size_t rows_only = (*view).realized_item_count();

    std::vector<VirtualRowsColumn> bad = three_columns();
    bad[1].id.clear();
    require(refuses_columns(*view, bad), "an empty column id is refused and nothing changes");
    bad = three_columns();
    bad[2].id = "a";
    require(refuses_columns(*view, bad), "a repeated column id is refused");
    bad = three_columns();
    bad[0].width = 10.0;
    require(refuses_columns(*view, bad), "a width below the column's minimum is refused");
    bad = three_columns();
    bad[0].width = std::numeric_limits<double>::quiet_NaN();
    require(refuses_columns(*view, bad), "a non-finite width is refused");
    bad = three_columns();
    bad[0].header = "\xFF";
    require(refuses_columns(*view, bad), "a header that is not UTF-8 is refused");
    bool too_many = false;
    try {
        std::vector<VirtualRowsColumn> many(VirtualRowsView::maximum_columns + 1U, column_of("x", "", 20.0));
        (*view).set_columns(many);
    } catch (const std::invalid_argument&) {
        too_many = (*view).columns().empty();
    }
    require(too_many, "more than maximum_columns columns are refused");

    (*view).set_columns(three_columns());
    window.perform_layout();
    const Rect header = (*view).column_header_bounds();
    require(header.x == 0.0 && header.y == 0.0 && header.width == 383.0 &&
                header.height == VirtualRowsView::column_header_height,
            "the header strip spans the viewport's width at its top");
    require((*view).viewport_bounds().y == 24.0 && (*view).row_bounds(VirtualRowIndex{0U}).y == 24.0 &&
                (*view).parts().column_headers.present,
            "the rows start below the header strip");
    const Rect row = (*view).row_bounds(VirtualRowIndex{0U});
    const Rect cell = (*view).column_cell(1U, row);
    require(cell.x == 100.0 && cell.width == 80.0 && cell.y == row.y && cell.height == row.height,
            "a cell is its column's extent across the row");
    require((*view).column_at({150.0, 10.0}) == stxlib::Optional<std::size_t>::of(1U) &&
                (*view).column_at({300.0, 10.0}).absent(),
            "column_at finds the column under a point, and none past the last");

    std::vector<std::size_t> resized;
    SubscriptionToken resize_token = (*view).column_resized().subscribe(RecordColumnIndex{&resized});
    (*view).set_column_width(0U, 120.0);
    require(resized == std::vector<std::size_t>({0U}) && (*view).column_cell(1U, row).x == 120.0,
            "set_column_width moves the later columns and raises column_resized");
    bool narrow = false;
    try {
        (*view).set_column_width(0U, 5.0);
    } catch (const std::invalid_argument&) {
        narrow = (*view).columns()[0].width == 120.0;
    }
    require(narrow, "a width below the minimum is refused and nothing changes");

    std::vector<VirtualRowsColumnMove> moves;
    SubscriptionToken move_token = (*view).column_moved().subscribe(RecordColumnMove{&moves});
    (*view).set_sort(stxlib::Optional<std::size_t>::of(2U), VirtualRowsSort::ascending);
    (*view).move_column(2U, 0U);
    require(column_ids(*view) == std::vector<std::string_view>({"c", "a", "b"}) && moves.size() == 1U &&
                moves[0].from == 2U && moves[0].to == 0U,
            "move_column reorders and raises column_moved");
    require((*view).sort_column() == stxlib::Optional<std::size_t>::of(0U) &&
                (*view).sort_direction() == VirtualRowsSort::ascending,
            "the sort column follows its column");
    (*view).move_column(0U, 2U);
    require((*view).sort_column() == stxlib::Optional<std::size_t>::of(2U), "and follows it back");
    (*view).move_column(0U, 1U);
    require(column_ids(*view) == std::vector<std::string_view>({"b", "a", "c"}) &&
                (*view).sort_column() == stxlib::Optional<std::size_t>::of(2U),
            "a move that does not cross the sort column leaves it in place");

    window.perform_layout();
    const std::size_t items = (*view).realized_item_count();
    require(items == rows_only + 3U && (*view).realized_item_stable_id(rows_only) == "rows.column-b" &&
                (*view).realized_item_stable_id(rows_only + 2U) == "rows.column-c",
            "the column headers are realized items after the rows");
    require((*view).realized_item_anatomy_states(rows_only + 2U).contains(AnatomyState::selected) &&
                !(*view).realized_item_anatomy_states(rows_only).contains(AnatomyState::selected),
            "the sort column's header is selected, so its sort indicator shows");
    (*view).set_sort(stxlib::Optional<std::size_t>::of(2U), VirtualRowsSort::none);
    require((*view).sort_column().absent(), "a sort with no direction clears the sort");
    (*view).set_sort(stxlib::Optional<std::size_t>::of(1U), VirtualRowsSort::descending);
    (*view).set_columns(three_columns());
    require((*view).sort_column().absent() && column_ids(*view) == std::vector<std::string_view>({"a", "b", "c"}),
            "new columns clear the sort");
    RecordingPainter painter;
    static_cast<void>(window.paint(painter, {0.0, 0.0, 400.0, 300.0}));
    (*view).set_columns({});
    window.perform_layout();
    require((*view).column_header_bounds().empty() && (*view).viewport_bounds().y == 0.0 &&
                (*view).realized_item_count() == rows_only,
            "removing the columns gives the viewport back");
    static_cast<void>(resize_token);
    static_cast<void>(move_token);
}

void column_pointer() {
    SyntheticRows rows;
    std::shared_ptr<VirtualRowsView> view = make_view(rows, 1'000U);
    Window window(view, {400.0, 300.0});
    (*view).set_columns(three_columns());
    window.perform_layout();
    std::vector<std::size_t> clicks;
    std::vector<std::size_t> resized;
    std::vector<VirtualRowsColumnMove> moves;
    SubscriptionToken click_token = (*view).header_clicked().subscribe(RecordHeaderClick{&clicks});
    SubscriptionToken resize_token = (*view).column_resized().subscribe(RecordColumnIndex{&resized});
    SubscriptionToken move_token = (*view).column_moved().subscribe(RecordColumnMove{&moves});

    press_at(window, {140.0, 12.0}, Modifier::none);
    release_at(window, {141.0, 12.0});
    require(clicks == std::vector<std::size_t>({1U}) && (*view).selected_row().absent(),
            "a click on a sortable header raises header_clicked and selects no row");
    press_at(window, {210.0, 12.0}, Modifier::none);
    release_at(window, {210.0, 12.0});
    require(clicks.size() == 1U, "a click on a column that is not sortable raises nothing");

    press_at(window, {101.0, 12.0}, Modifier::none);
    move_to(window, {120.0, 12.0});
    require((*view).columns()[0].width == 119.0 && resized.empty(),
            "a divider drag resizes live, announcing nothing until the release");
    move_to(window, {-50.0, 12.0});
    require((*view).columns()[0].width == (*view).columns()[0].minimum_width, "the drag stops at the minimum");
    move_to(window, {131.0, 12.0});
    release_at(window, {131.0, 12.0});
    require((*view).columns()[0].width == 130.0 && resized == std::vector<std::size_t>({0U}) && clicks.size() == 1U,
            "the release raises column_resized once, and no click");

    press_at(window, {150.0, 12.0}, Modifier::none);
    move_to(window, {148.0, 12.0});
    require(moves.empty(), "a move under the threshold is still a click");
    move_to(window, {20.0, 12.0});
    release_at(window, {20.0, 12.0});
    require(moves.size() == 1U && moves[0].from == 1U && moves[0].to == 0U &&
                column_ids(*view) == std::vector<std::string_view>({"b", "a", "c"}) && clicks.size() == 1U,
            "a reorder drag moves the column to the place under the release, and is no click");

    std::vector<VirtualRowsColumn> fixed = three_columns();
    fixed[0].reorderable = false;
    fixed[0].resizable = false;
    (*view).set_columns(fixed);
    window.perform_layout();
    press_at(window, {100.0, 12.0}, Modifier::none);
    move_to(window, {140.0, 12.0});
    release_at(window, {140.0, 12.0});
    require((*view).columns()[0].width == 100.0, "a column that is not resizable has no divider grip");
    press_at(window, {50.0, 12.0}, Modifier::none);
    move_to(window, {150.0, 12.0});
    release_at(window, {150.0, 12.0});
    require(column_ids(*view) == std::vector<std::string_view>({"a", "b", "c"}) && moves.size() == 1U,
            "a column that is not reorderable stays in place");
    static_cast<void>(click_token);
    static_cast<void>(resize_token);
    static_cast<void>(move_token);
}

void column_right_to_left() {
    SyntheticRows rows;
    std::shared_ptr<VirtualRowsView> view = make_view(rows, 1'000U);
    (*view).layout_direction = LayoutDirection::right_to_left;
    Window window(view, {400.0, 300.0});
    (*view).set_columns(three_columns());
    window.perform_layout();
    const Rect row = (*view).row_bounds(VirtualRowIndex{0U});
    require((*view).column_header_bounds().x == 17.0 && (*view).column_cell(0U, row).x == 300.0 &&
                (*view).column_cell(1U, row).x == 220.0,
            "right to left the columns run from the right edge");
    require((*view).column_at({350.0, 10.0}) == stxlib::Optional<std::size_t>::of(0U), "column_at is mirrored too");
    // The first column's divider is at its left edge: dragging it left
    // widens the column.
    press_at(window, {300.0, 12.0}, Modifier::none);
    move_to(window, {280.0, 12.0});
    release_at(window, {280.0, 12.0});
    require((*view).columns()[0].width == 120.0, "right to left a divider drag towards the reading end widens");
}

void column_owner_draw() {
    SyntheticRows rows;
    std::shared_ptr<VirtualRowsView> view = make_view(rows, 1'000U);
    Window window(view, {400.0, 300.0});
    std::vector<VirtualRowsColumn> columns = three_columns();
    columns[1].draw_mode = ItemDrawMode::owner_draw;
    (*view).set_columns(columns);
    window.perform_layout();
    std::vector<SeenCell> cells;
    SubscriptionToken token = (*view).cell_content_paint().subscribe(RecordCells{&cells});
    RecordingPainter painter;
    const std::size_t painted_before = rows.painted;
    static_cast<void>(window.paint(painter, {0.0, 0.0, 400.0, 300.0}));
    const std::size_t painted = rows.painted - painted_before;
    require(painted > 0U && cells.size() == painted, "each painted row raises one cell for the owner-drawn column");
    bool ordered = true;
    for (std::size_t index = 0U; index < cells.size(); ++index) {
        const std::size_t expected = (*view).first_visible_row().value + index;
        const Rect row = (*view).row_bounds(VirtualRowIndex{expected});
        const Rect shown = Rect::intersection(row, (*view).viewport_bounds());
        const bool right = cells[index].row == expected && cells[index].column == 1U &&
                           cells[index].stable_id == "rows.row-" + std::to_string(expected) &&
                           cells[index].content.x == 100.0 && cells[index].content.width == 80.0 &&
                           cells[index].content.y == shown.y && cells[index].content.height == shown.height;
        if (!right) ordered = false;
    }
    require(ordered, "the cells come in row order, clipped to the cell and the viewport");
    // The view has no font property (cp32 ruling): the owner-drawn cell and
    // the header labels take the theme's control font through their parts,
    // scaled with the text. The stock theme (GUI.Theme) styles neither part's
    // font, only every control's (`* { font-family: Selawik; font-size }`).
    const FontSpec themed = (*view).text_font((*view).effective_theme().structure().typography.control);
    bool cell_fonts = true;
    for (const SeenCell& cell : cells) {
        if (!(cell.font == themed)) cell_fonts = false;
    }
    require(cell_fonts, "an owner-drawn cell is offered the theme's control font");
    bool header_found = false;
    bool header_font = true;
    for (std::size_t index = 0U; index < painter.texts.size(); ++index) {
        if (painter.texts[index] != "Name") continue;
        header_found = true;
        if (!(painter.text_fonts[index] == themed)) header_font = false;
    }
    require(header_found && header_font, "a header label is drawn in the theme's control font");
    static_cast<void>(token);
}

void column_semantics() {
    SyntheticRows rows;
    std::shared_ptr<VirtualRowsView> view = make_view(rows, 1'000U);
    Window window(view, {400.0, 300.0});
    (*view).set_columns(three_columns());
    (*view).set_sort(stxlib::Optional<std::size_t>::of(1U), VirtualRowsSort::descending);
    window.perform_layout();
    const std::vector<SemanticNode> children = (*view).semantic_virtual_children();
    std::vector<const SemanticNode*> headers{};
    for (const SemanticNode& node : children) {
        if (node.role == SemanticRole::column_header) headers.push_back(&node);
    }
    require(headers.size() == 3U && children.back().role == SemanticRole::live_region,
            "each column is a header child, before the live region");
    const SemanticNode& name = *headers[0];
    const SemanticNode& self = *headers[1];
    const SemanticNode& total = *headers[2];
    require(name.stable_id == "rows.column-a" && name.name == "Name" &&
                name.column_index == stxlib::Optional<std::size_t>::of(1U) && name.value.empty() &&
                name.bounds.x == 0.0 && name.bounds.width == 100.0 && name.bounds.height == 24.0,
            "a header is named by its column, placed by its index and bounds");
    require(self.value == "descending" && total.actions.empty() && self.actions.size() == 1U &&
                self.actions[0] == SemanticAction::press,
            "the sort column says its direction; only sortable headers can be pressed");
    std::vector<std::size_t> clicks;
    SubscriptionToken token = (*view).header_clicked().subscribe(RecordHeaderClick{&clicks});
    require((*view).on_semantic_child_action("rows.column-a", SemanticAction::press, {}) &&
                clicks == std::vector<std::size_t>({0U}),
            "the press action clicks the header");
    require(!(*view).on_semantic_child_action("rows.column-c", SemanticAction::press, {}) &&
                !(*view).on_semantic_child_action("rows.column-a", SemanticAction::select, {}) &&
                !(*view).on_semantic_child_action("rows.column-z", SemanticAction::press, {}) &&
                !(*view).on_semantic_child_action("rows.column-", SemanticAction::press, {}) &&
                clicks.size() == 1U,
            "unsortable, unsupported and unknown header actions are refused");
    static_cast<void>(token);
}

} // namespace

// Cuts the view to three rows when it takes focus, once, as a handler that
// reloads its list on focus does.
struct ResetOnFocus final {
    VirtualRowsView* view{};
    bool* reset{};
    void operator()(bool focused) const {
        if (!focused || *reset) return;
        *reset = true;
        (*view).reset_rows(3U);
    }
};

// A-gf-controls-14-F3: a semantic select or press of row 10 whose focus
// request cuts the view to three rows selects and activates nothing, and
// leaves no selection past the rows.
void focus_handler_resets_the_rows() {
    for (std::size_t round = 0U; round < 2U; ++round) {
        SyntheticRows rows;
        std::shared_ptr<VirtualRowsView> view = make_view(rows, 20U);
        Window window(view, {400.0, 300.0});
        window.perform_layout();
        std::vector<std::size_t> activations;
        SubscriptionToken activated = (*view).row_activated().subscribe(RecordActivation{&activations});
        bool reset = false;
        SubscriptionToken token = (*view).focus_observed().subscribe(ResetOnFocus{view.get(), &reset});
        const SemanticAction action = round == 0U ? SemanticAction::select : SemanticAction::press;
        const bool handled = (*view).on_semantic_child_action("rows.row-10", action, {});
        require(reset && (*view).row_count() == 3U && !handled, "the focus handler cut the rows; row 10 is gone");
        require((*view).selected_row().absent() && (*view).selected_row_count() == 0U && activations.empty(),
                "nothing past the rows is selected or activated");
        static_cast<void>(activated);
        static_cast<void>(token);
    }
}

int main() {
    refinement_invariants();
    anchor_stability();
    scroll_to_index();
    million_rows_bounded_work();
    keyboard_and_activation();
    accessibility();
    right_to_left();
    refusals_and_reentrancy();
    themed_background();
    follow_tail();
    append_announcements();
    measured_row_budget();
    extended_selection();
    scrolled_event();
    row_invalidation();
    column_model();
    column_pointer();
    column_right_to_left();
    column_owner_draw();
    column_semantics();
    focus_handler_resets_the_rows();
    std::cout << "VirtualRowsView: refinement invariants, anchor stability, scrolling to an index, a million rows "
                 "with bounded work, keyboard, accessibility, right to left, refusals, the themed background, follow tail, append announcements, the measured-row budget, extended selection, scrolled, row invalidation and columns passed\n";
    return 0;
}
