// Layout study, stage A: leaves and baselines. Each test hunts a class of
// defect, not one case:
//   - every form-usable registry control placed in a CSS container with no
//     bounds takes a natural size, so a new control without one fails here
//     unless the exemption list below names it with its reason;
//   - every stock text-bearing control answers a first baseline, and a row
//     with align-items: baseline lines all of them up, through nested
//     FlexPanel, GridPanel and BlockPanel items;
//   - a window resize measures again only what the resize changed;
//   - the text fields' natural sizes follow their columns and rows hints
//     (HTML's size, cols and rows), with field-sizing: content following
//     the text;
//   - a multi-line TextBox fills what its container assigns (a flex column's
//     remaining height, a grid cell) and falls back to its hint floor where
//     the container has no definite size (owner, 2026-12-13).
// The metrics provider is a fixed one with Carlito's design proportions, so
// the expected values are exact arithmetic from the boxes' own measurements.

#include "src/controls/form_catalog/form_catalog.hpp"
#include "src/core/form_language/form_model/form_model.hpp"

#include "gui_forms/basic_controls.hpp"
#include "gui_forms/container_controls.hpp"
#include "gui_forms/controls/combo_box.hpp"
#include "gui_forms/controls/date_time_picker.hpp"
#include "gui_forms/controls/domain_up_down.hpp"
#include "gui_forms/controls/link_label.hpp"
#include "gui_forms/controls/masked_text_box.hpp"
#include "gui_forms/controls/numeric_up_down.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/window.hpp"

#include <stxlib/optional.hpp>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace gui_forms;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

bool near(double left, double right) {
    return std::abs(left - right) <= 1.0e-6;
}

void require_near(double actual, double expected, const std::string& what) {
    require(near(actual, expected), what + ": got " + std::to_string(actual) + ", expected " +
                                        std::to_string(expected));
}

double present(const stxlib::Optional<double>& value, const std::string& what) {
    require(value.present(), what + ": a baseline");
    const double read = *value.value();
    return read;
}

// Seven logical px per byte at 13 px, scaling with the size; Carlito's
// ascender and descender (1950 and 550 of 2048 units) and no line gap.
class CarlitoProportions final : public TextMetricsProvider {
public:
    ResolvedTextLayout resolve_text_layout_utf8(std::string_view utf8, FontSpec font) override {
        ResolvedTextLayout layout{};
        layout.effective_font = font;
        const double advance = 7.0 * font.size / 13.0;
        layout.logical_size = Size{advance * static_cast<double>(utf8.size()), font.size * 1.25};
        FontVerticalMetrics design{};
        design.ascent = 1950.0 / 2048.0 * font.size;
        design.descent = 550.0 / 2048.0 * font.size;
        design.x_height = 0.5 * font.size;
        layout.design_metrics.set(design);
        layout.ascent = std::ceil(design.ascent);
        layout.descent = std::ceil(design.descent);
        layout.status = TextResolutionStatus::exact;
        return layout;
    }
};

// A window over `root` with the fixed metrics, laid out.
std::unique_ptr<Window> laid_window(const Control::Ptr& root, CarlitoProportions& metrics, Size size) {
    std::unique_ptr<Window> window = std::make_unique<Window>(root, size);
    (*window).set_text_metrics_provider(&metrics);
    (*window).perform_layout();
    return window;
}

constexpr LayoutConstraint natural_query{AvailableExtent{AvailableExtentKind::max_content, LogicalLength{}},
                                         AvailableExtent{AvailableExtentKind::max_content, LogicalLength{}}};
constexpr LayoutConstraint narrowest_query{AvailableExtent{AvailableExtentKind::min_content, LogicalLength{}},
                                           AvailableExtent{AvailableExtentKind::max_content, LogicalLength{}}};

// The registry types the natural-size test does not ask, each with its
// reason. A type not named here must have a natural size; a name here that
// is no registry type fails, so the list cannot go stale.
struct Exemption final {
    std::string_view name;
    std::string_view reason;
};

constexpr std::string_view sized_by_children = "a container: its size is its children's, nothing when empty";
constexpr std::string_view fills_its_host = "a layer or surface: it takes the space it is given";
constexpr std::string_view spans_an_edge = "a bar or rail that spans its container's edge by design";
constexpr std::string_view part_of_parent = "a part of its parent control, with no box of its own";
constexpr std::string_view abstract_base = "a base class made alone, with no presentation of its own";
constexpr std::string_view no_source = "a replaced element without a source measures nothing, as an empty img";
constexpr std::string_view empty_text_leaf = "an empty CSS text leaf has no width, as empty inline content";
constexpr std::string_view empty_until_content =
    "shows nothing until it has content (a zero count, no title or text): a layout closes up around it";
constexpr std::string_view backlog = "natural size not yet given (layout study stage A backlog)";

const std::vector<Exemption>& exemptions() {
    static const std::vector<Exemption> list{
        {"panel", sized_by_children},
        {"group_box", sized_by_children},
        {"scaled_group_box", sized_by_children},
        {"material_panel", sized_by_children},
        {"card", sized_by_children},
        {"expandable_sections", sized_by_children},
        {"container_control", sized_by_children},
        {"user_control", sized_by_children},
        {"tab_control", sized_by_children},
        {"tab_page", sized_by_children},
        {"flex_panel", sized_by_children},
        {"grid_panel", sized_by_children},
        {"block_panel", sized_by_children},
        {"flow_layout_panel_compat", sized_by_children},
        {"table_layout_panel_compat", sized_by_children},
        {"responsive_track_panel", sized_by_children},
        {"form_layout", sized_by_children},
        {"scaled_panel", sized_by_children},
        {"split_container", sized_by_children},
        {"splitter_panel", sized_by_children},
        {"command_overflow_panel", sized_by_children},
        {"master_detail_view", sized_by_children},
        {"scrollable_control", sized_by_children},
        {"wizard_page", sized_by_children},
        {"tool_strip_container", sized_by_children},
        {"tool_strip_panel", sized_by_children},
        {"page_view", sized_by_children},
        {"backstage_view", fills_its_host},
        {"modal_layer", fills_its_host},
        {"drawing_surface", fills_its_host},
        {"raster_canvas", fills_its_host},
        {"node_canvas", fills_its_host},
        {"sub_surface_host", fills_its_host},
        {"content_surface", fills_its_host},
        {"hosted_document", fills_its_host},
        {"property_grid", fills_its_host},
        {"menu_strip", spans_an_edge},
        {"tool_strip", spans_an_edge},
        {"status_strip", spans_an_edge},
        {"quick_access_toolbar", spans_an_edge},
        {"binding_navigator", spans_an_edge},
        {"ribbon", spans_an_edge},
        {"navigation_pane", spans_an_edge},
        {"plot_axis_item", part_of_parent},
        {"plot_series_item", part_of_parent},
        {"plot_annotation_item", part_of_parent},
        {"range_control", abstract_base},
        {"picture_box", no_source},
        {"svg_item", no_source},
        {"text_block", empty_text_leaf},
        {"badge", empty_until_content},
        {"empty_state", empty_until_content},
        {"command_bar", backlog},
        {"choice_group", backlog},
        {"breadcrumb_trail", backlog},
        {"flags_value_editor", backlog},
        {"font_dialog", backlog},
        {"metrics_view", backlog},
        {"splitter", backlog},
        {"token_box", backlog},
        {"color_value_editor", backlog},
        {"property_list", backlog},
        {"info_banner", backlog},
        {"content_text_editor", backlog},
    };
    return list;
}

bool exempt(std::string_view name) {
    for (const Exemption& entry : exemptions()) {
        if (entry.name == name) return true;
    }
    return false;
}

// Every form-usable registry control, alone in a flex row that does not
// stretch it, answers a natural size: positive and below the practical
// unbounded extent on both axes (a "take what is given" answer is not a
// natural size), a min-content width no wider than its max-content width,
// and any baseline inside its border box.
void test_every_registry_control_has_a_natural_size() {
    const form_language::FormSchema& schema = form_catalog::process_registry_schema();
    std::vector<std::string> registered{};
    std::vector<std::string> failures{};
    std::size_t asked = 0U;
    for (const form_language::FormSchemaType& type : schema.types) {
        registered.push_back(type.name);
        if (type.create == nullptr || exempt(type.name)) continue;
        try {
            // Stable IDs take no underscores; the registry's names do.
            std::string dashed = type.name;
            std::replace(dashed.begin(), dashed.end(), '_', '-');
            const Component::Ptr made = (*type.create)(StableId("natural." + dashed));
            const Control::Ptr control = std::dynamic_pointer_cast<Control>(made);
            if (!control) continue;
            ++asked;
            std::shared_ptr<FlexPanel> row = make_control<FlexPanel>(StableId("natural.row." + dashed));
            (*row).align_items = LayoutAlignment::flex_start;
            (*row).add_child(control);
            CarlitoProportions metrics;
            const std::unique_ptr<Window> window = laid_window(row, metrics, Size{1200.0, 900.0});
            const Size natural = (*control).measure_for_layout(natural_query);
            const Size narrowest = (*control).measure_for_layout(narrowest_query);
            const double limit = practical_unbounded_extent * 0.5;
            const bool sized = natural.width > 0.0 && natural.height > 0.0 && natural.width < limit &&
                               natural.height < limit;
            if (!sized) {
                failures.push_back(type.name + " measures " + std::to_string(natural.width) + " x " +
                                   std::to_string(natural.height));
                continue;
            }
            if (narrowest.width > natural.width + 1.0e-6) {
                failures.push_back(type.name + ": min-content " + std::to_string(narrowest.width) +
                                   " is wider than max-content " + std::to_string(natural.width));
            }
            const stxlib::Optional<double> baseline = (*control).first_baseline(natural.width);
            if (baseline.present() && (*baseline.value() < 0.0 || *baseline.value() > natural.height + 1.0e-6)) {
                failures.push_back(type.name + ": baseline " + std::to_string(*baseline.value()) +
                                   " outside its height " + std::to_string(natural.height));
            }
        } catch (const std::exception& error) {
            failures.push_back(type.name + " threw: " + error.what());
        }
    }
    for (const Exemption& entry : exemptions()) {
        bool found = false;
        for (const std::string& name : registered) {
            if (name == entry.name) found = true;
        }
        if (!found) failures.push_back("exemption names no registry type: " + std::string(entry.name));
    }
    require(asked > 40U, "the registry yields the stock controls, got " + std::to_string(asked));
    std::string report{};
    for (const std::string& failure : failures) report += "\n  " + failure;
    require(failures.empty(), "controls without a natural size:" + report);
}

// One of each stock text-bearing control, and a nested FlexPanel, GridPanel
// and BlockPanel each holding one, in a row aligned by baseline: every
// control answers a baseline, and all of them, the nested ones through
// their panels, sit on one line.
void test_text_controls_share_a_baseline() {
    std::shared_ptr<FlexPanel> row = make_control<FlexPanel>(StableId("baseline.row"));
    (*row).align_items = LayoutAlignment::baseline;
    std::vector<Control::Ptr> direct{};
    std::shared_ptr<Label> label = make_control<Label>(StableId("baseline.label"));
    (*label).text = "Name";
    direct.push_back(label);
    std::shared_ptr<Button> button = make_control<Button>(StableId("baseline.button"));
    (*button).text = "Apply";
    direct.push_back(button);
    std::shared_ptr<CheckBox> check = make_control<CheckBox>(StableId("baseline.check"));
    (*check).text = "Enabled";
    direct.push_back(check);
    std::shared_ptr<RadioButton> radio = make_control<RadioButton>(StableId("baseline.radio"));
    (*radio).text = "First";
    direct.push_back(radio);
    std::shared_ptr<LinkLabel> link = make_control<LinkLabel>(StableId("baseline.link"));
    (*link).text = "More";
    direct.push_back(link);
    direct.push_back(make_control<TextBox>(StableId("baseline.text-box")));
    direct.push_back(make_control<MaskedTextBox>(StableId("baseline.masked")));
    direct.push_back(make_control<ComboBox>(StableId("baseline.combo")));
    direct.push_back(make_control<NumericUpDown>(StableId("baseline.numeric")));
    direct.push_back(make_control<DomainUpDown>(StableId("baseline.domain")));
    direct.push_back(make_control<DateTimePicker>(StableId("baseline.date")));
    for (const Control::Ptr& control : direct) (*row).add_child(control);

    std::shared_ptr<FlexPanel> nested_flex = make_control<FlexPanel>(StableId("baseline.nested-flex"));
    std::shared_ptr<Label> flex_label = make_control<Label>(StableId("baseline.nested-flex.label"));
    (*flex_label).text = "In a flex panel";
    (*nested_flex).padding = Insets{3.0, 5.0, 3.0, 7.0};
    (*nested_flex).add_child(flex_label);
    (*row).add_child(nested_flex);
    std::shared_ptr<GridPanel> nested_grid = make_control<GridPanel>(StableId("baseline.nested-grid"));
    std::shared_ptr<Button> grid_button = make_control<Button>(StableId("baseline.nested-grid.button"));
    (*grid_button).text = "In a grid";
    (*nested_grid).add_child(grid_button);
    (*row).add_child(nested_grid);
    std::shared_ptr<BlockPanel> nested_block = make_control<BlockPanel>(StableId("baseline.nested-block"));
    std::shared_ptr<Label> block_label = make_control<Label>(StableId("baseline.nested-block.label"));
    (*block_label).text = "In a block";
    (*nested_block).padding = Insets{2.0, 0.0, 2.0, 9.0};
    (*nested_block).add_child(block_label);
    (*row).add_child(nested_block);

    CarlitoProportions metrics;
    const std::unique_ptr<Window> window = laid_window(row, metrics, Size{2400.0, 400.0});
    const Rect first_bounds = (*direct.front()).arranged_bounds();
    const double shared = first_bounds.y + present((*direct.front()).first_baseline(first_bounds.width), "label");
    for (const Control::Ptr& control : direct) {
        const Rect bounds = (*control).arranged_bounds();
        const std::string what = std::string((*control).stable_id().value());
        const double baseline = bounds.y + present((*control).first_baseline(bounds.width), what);
        require_near(baseline, shared, what + " sits on the row's baseline");
    }
    const std::vector<std::pair<Control::Ptr, Control::Ptr>> nests{
        {nested_flex, flex_label}, {nested_grid, grid_button}, {nested_block, block_label}};
    for (const std::pair<Control::Ptr, Control::Ptr>& nest : nests) {
        const Rect outer = (*nest.first).arranged_bounds();
        const Rect inner = (*nest.second).arranged_bounds();
        const std::string what = std::string((*nest.first).stable_id().value());
        const double through = outer.y + inner.y + present((*nest.second).first_baseline(inner.width), what);
        require_near(through, shared, what + "'s item sits on the row's baseline");
        require_near(present((*nest.first).first_baseline(outer.width), what), inner.y +
                         present((*nest.second).first_baseline(inner.width), what),
                     what + " answers its item's baseline");
    }
}

class CountingLabel final : public Label {
public:
    explicit CountingLabel(StableId id) : Label(std::move(id)) {}

    std::uint64_t callbacks{};

protected:
    Size measure_intrinsic(const LayoutConstraint& constraint) override {
        ++callbacks;
        const Size measured = Label::measure_intrinsic(constraint);
        return measured;
    }
};

std::uint64_t total_callbacks(const std::vector<std::shared_ptr<CountingLabel>>& labels) {
    std::uint64_t total = 0U;
    for (const std::shared_ptr<CountingLabel>& label : labels) total += (*label).callbacks;
    return total;
}

// A window whose root is a flex row of labels. Widening the window changes
// no rigid item's constraint, so no label measures again; when the items
// grow, every item's width changes, so every one does.
void test_resize_measures_only_what_changed() {
    constexpr std::size_t count = 40U;
    for (int growing = 0; growing < 2; ++growing) {
        std::shared_ptr<FlexPanel> row = make_control<FlexPanel>(StableId("resize.row"));
        (*row).align_items = LayoutAlignment::flex_start;
        FlexItemLayout item{};
        item.flex.shrink = FlexFactor{0.0};
        item.flex.grow = FlexFactor{growing == 1 ? 1.0 : 0.0};
        std::vector<std::shared_ptr<CountingLabel>> labels{};
        for (std::size_t index = 0U; index < count; ++index) {
            std::shared_ptr<CountingLabel> label =
                make_control<CountingLabel>(StableId("resize.label." + std::to_string(index)));
            (*label).text = "L" + std::to_string(index);
            (*row).add_child(label);
            (*row).set_item_layout(*label, item);
            labels.push_back(std::move(label));
        }
        CarlitoProportions metrics;
        const std::unique_ptr<Window> window = laid_window(row, metrics, Size{1600.0, 300.0});
        for (const std::shared_ptr<CountingLabel>& label : labels) (*label).callbacks = 0U;
        (*window).resize(Size{1900.0, 300.0});
        (*window).perform_layout();
        const std::uint64_t callbacks = total_callbacks(labels);
        if (growing == 0) {
            require(callbacks == 0U, "a width-only resize measures no rigid item again, got " +
                                         std::to_string(callbacks));
        } else {
            require(callbacks >= count, "a resize that changes every item's width measures each again, got " +
                                            std::to_string(callbacks));
        }
        require_near((*row).arranged_bounds().width, 1900.0, "the row took the window's new width");
    }
}

struct FieldMetrics final {
    double advance{};
    double line{};
    double ascent{};
};

// The rule the fields size by, read through the box's own measurement.
FieldMetrics field_metrics(const TextBox& box) {
    const FontSpec face = box.text_font(box.font.read());
    const TextExtent zero = box.measure_text_extent_utf8("0", face);
    const TextExtent line = box.measure_text_extent_utf8("Mg", face);
    FieldMetrics metrics{};
    metrics.advance = zero.logical_size.width;
    metrics.line = std::max(line.logical_size.height, line.ascent + line.descent + line.line_gap);
    metrics.ascent = line.ascent;
    return metrics;
}

constexpr double field_horizontal_insets = 10.0;
constexpr double field_vertical_insets = 8.0;
constexpr double scroll_bar = 16.0;

// Single-line and multi-line natural sizes follow columns and rows, and
// field-sizing: content follows the text instead.
void test_text_box_sizes_follow_columns_and_rows() {
    std::shared_ptr<FlexPanel> row = make_control<FlexPanel>(StableId("columns.row"));
    (*row).align_items = LayoutAlignment::flex_start;
    std::shared_ptr<TextBox> single = make_control<TextBox>(StableId("columns.single"));
    std::shared_ptr<TextBox> many = make_control<TextBox>(StableId("columns.many"));
    (*many).multiline = true;
    (*row).add_child(single);
    (*row).add_child(many);
    CarlitoProportions metrics;
    const std::unique_ptr<Window> window = laid_window(row, metrics, Size{2000.0, 800.0});
    const FieldMetrics field = field_metrics(*single);
    require(field.advance > 0.0 && field.line > 0.0, "the font measures a ch advance and a line");

    Size natural = (*single).measure_for_layout(natural_query);
    require_near(natural.width, 20.0 * field.advance + field_horizontal_insets, "20 columns by default");
    require_near(natural.height, field.line + field_vertical_insets, "one line");
    require_near((*single).measure_for_layout(narrowest_query).width, natural.width,
                 "a single-line box's min-content is its max-content");
    require_near((*single).arranged_bounds().width, natural.width, "an unstretched box is its natural width");
    (*single).columns = 40U;
    (*window).perform_layout();
    natural = (*single).measure_for_layout(natural_query);
    require_near(natural.width, 40.0 * field.advance + field_horizontal_insets, "40 columns");
    require_near((*single).arranged_bounds().width, natural.width, "the arranged width follows columns");

    // Typed text leaves a fixed field as it is; a content-sized one fits it.
    (*single).text = "abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnop";
    (*window).perform_layout();
    require_near((*single).measure_for_layout(natural_query).width, natural.width, "text does not resize a fixed field");
    (*single).field_sizing = FieldSizing::content;
    (*single).text = "abc";
    (*window).perform_layout();
    const FontSpec face = (*single).text_font((*single).font.read());
    const double typed = (*single).measure_text_extent_utf8("abc", face).logical_size.width;
    require_near((*single).measure_for_layout(natural_query).width, typed + 1.0 + field_horizontal_insets,
                 "a content-sized field fits its text and the caret");

    const double bar = (*many).auto_scroll.read() ? scroll_bar : 0.0;
    natural = (*many).measure_for_layout(natural_query);
    require_near(natural.width, 20.0 * field.advance + field_horizontal_insets + bar, "a text area's 20 columns");
    require_near(natural.height, 2.0 * field.line + field_vertical_insets, "a text area's 2 rows");
    (*many).columns = 30U;
    (*many).rows = 6U;
    (*window).perform_layout();
    natural = (*many).measure_for_layout(natural_query);
    require_near(natural.width, 30.0 * field.advance + field_horizontal_insets + bar, "30 columns");
    require_near(natural.height, 6.0 * field.line + field_vertical_insets, "6 rows");
    const Size floor = (*many).measure_for_layout(narrowest_query);
    require_near(floor.width, field.advance + field_horizontal_insets + bar, "the text area's min-content floor");
    require(floor.width > 0.0, "a text area never collapses to nothing");
    require_near(present((*many).first_baseline(natural.width), "text area"), 4.0 + field.ascent,
                 "a text area's first line sits below its top inset");
}

// A multi-line TextBox fills what its container assigns: the rest of a flex
// column, a grid cell, and, where nothing gives it a definite size, its
// hint floor.
void test_multiline_text_box_fills_its_slot() {
    {
        std::shared_ptr<FlexPanel> column = make_control<FlexPanel>(StableId("fill.column"));
        (*column).flex_direction = FlexDirection::column;
        (*column).align_items = LayoutAlignment::flex_start;
        std::shared_ptr<Label> caption = make_control<Label>(StableId("fill.column.caption"));
        (*caption).text = "Notes";
        (*caption).margin = Insets{0.0, 0.0, 0.0, 0.0};
        std::shared_ptr<TextBox> notes = make_control<TextBox>(StableId("fill.column.notes"));
        (*notes).multiline = true;
        (*notes).margin = Insets{0.0, 0.0, 0.0, 0.0};
        (*column).add_child(caption);
        (*column).add_child(notes);
        CarlitoProportions metrics;
        const std::unique_ptr<Window> window = laid_window(column, metrics, Size{400.0, 300.0});
        const Rect above = (*caption).arranged_bounds();
        const Rect area = (*notes).arranged_bounds();
        require_near(area.y, above.y + above.height, "the text area follows the caption");
        require_near(area.height, 300.0 - above.height, "a text area takes the column's remaining height");
        require_near(area.width, 400.0, "a text area stretches across the column");
    }
    {
        std::shared_ptr<GridPanel> grid = make_control<GridPanel>(StableId("fill.grid"));
        GridTrackSize fraction{};
        fraction.maximum = TrackBreadth{TrackBreadthKind::fraction, {}, FractionFactor{1.0}};
        GridTrackSize fixed{};
        fixed.minimum = TrackBreadth{TrackBreadthKind::length_percentage, LengthPercentage{LogicalLength{40.0}, 0.0},
                                     FractionFactor{}};
        fixed.maximum = fixed.minimum;
        GridTrackList columns{};
        columns.tracks = {fraction};
        GridTrackList rows{};
        rows.tracks = {fixed, fraction};
        (*grid).template_columns = columns;
        (*grid).template_rows = rows;
        (*grid).justify_items = LayoutAlignment::start;
        (*grid).align_items = LayoutAlignment::start;
        std::shared_ptr<Label> caption = make_control<Label>(StableId("fill.grid.caption"));
        (*caption).text = "Notes";
        std::shared_ptr<TextBox> notes = make_control<TextBox>(StableId("fill.grid.notes"));
        (*notes).multiline = true;
        (*notes).margin = Insets{0.0, 0.0, 0.0, 0.0};
        (*grid).add_child(caption);
        (*grid).add_child(notes);
        CarlitoProportions metrics;
        const std::unique_ptr<Window> window = laid_window(grid, metrics, Size{400.0, 300.0});
        const Rect area = (*notes).arranged_bounds();
        require_near(area.y, 40.0, "the text area takes the second row");
        require_near(area.width, 400.0, "a text area fills its cell's width, whatever justify-items");
        require_near(area.height, 260.0, "a text area fills its cell's height, whatever align-items");
    }
    {
        // An unstretched column that sizes to its content: nothing gives the
        // text area a definite size, so it is its columns-by-rows floor.
        std::shared_ptr<FlexPanel> row = make_control<FlexPanel>(StableId("floor.row"));
        (*row).align_items = LayoutAlignment::flex_start;
        std::shared_ptr<FlexPanel> column = make_control<FlexPanel>(StableId("floor.column"));
        (*column).flex_direction = FlexDirection::column;
        (*column).margin = Insets{0.0, 0.0, 0.0, 0.0};
        std::shared_ptr<TextBox> notes = make_control<TextBox>(StableId("floor.notes"));
        (*notes).multiline = true;
        (*notes).margin = Insets{0.0, 0.0, 0.0, 0.0};
        (*notes).columns = 24U;
        (*notes).rows = 3U;
        (*column).add_child(notes);
        (*row).add_child(column);
        CarlitoProportions metrics;
        const std::unique_ptr<Window> window = laid_window(row, metrics, Size{1000.0, 700.0});
        const FieldMetrics field = field_metrics(*notes);
        const double bar = (*notes).auto_scroll.read() ? scroll_bar : 0.0;
        const Rect area = (*notes).arranged_bounds();
        require_near(area.width, 24.0 * field.advance + field_horizontal_insets + bar, "the floor's 24 columns");
        require_near(area.height, 3.0 * field.line + field_vertical_insets, "the floor's 3 rows");
    }
}

} // namespace

int main() {
    try {
        test_every_registry_control_has_a_natural_size();
        test_text_controls_share_a_baseline();
        test_resize_measures_only_what_changed();
        test_text_box_sizes_follow_columns_and_rows();
        test_multiline_text_box_fills_its_slot();
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n";
        return 1;
    }
    std::cout << "intrinsic size and baseline tests passed\n";
    return 0;
}
