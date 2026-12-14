// Registered geometry (layout study 9.5, stage G1): wells, seams, folds,
// shelves and reliefs a form declares on a FlexPanel, GridPanel or
// BlockPanel. Each test hunts a class, not one case:
// - geometry follows the layout and nothing else: its resolution counter
//   moves on a layout that changes, never on pointer moves, hovering,
//   scrolling, an idle pass or a layout that comes out the same;
// - a theme sets no geometry length: every length property on every kind,
//   in the built-in sheet and in generated sheets, is refused, and no
//   sheet moves or sizes a shape;
// - geometry tracks the layout past the visible area: content at 100 to
//   200 per cent of the viewport, left to right and right to left,
//   scrolled or not, keeps every seam in its gap and every relief behind
//   its child;
// - the retired rule spellings, in any case and with any value, are
//   refused in a form's style and in a theme, naming the seam;
// - the form language admits exactly the placements a kind and its panel
//   admit, and refuses every authored coordinate (E822).

#include "src/core/form_language/form_model/form_model.hpp"
#include "src/core/theme_language/compiler/theme_compiler.hpp"
#include "src/core/theme_language/diagnostics/theme_diagnostics.hpp"
#include "gui_forms/container_controls.hpp"
#include "gui_forms/controls/block_panel.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/flex_panel.hpp"
#include "gui_forms/controls/grid_panel.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/engine/primitive_registry/primitive_registry.hpp"
#include "gui_forms/engine/theme_rules/theme_rules.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/layout/geometry/geometry.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"
#include "gui_forms/window/window.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace gui_forms;

namespace {

int failures = 0;

void require(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

bool near(double left, double right) {
    return std::fabs(left - right) <= 1e-6;
}

bool same_rect(const Rect& left, const Rect& right) {
    return near(left.x, right.x) && near(left.y, right.y) && near(left.width, right.width) &&
           near(left.height, right.height);
}

std::string describe(const Rect& rect) {
    return std::to_string(rect.x) + "," + std::to_string(rect.y) + " " + std::to_string(rect.width) + "x" +
           std::to_string(rect.height);
}

std::shared_ptr<Panel> box(const std::string& id, double width, double height) {
    std::shared_ptr<Panel> made = make_control<Panel>(StableId(id));
    (*made).set_bounds({0.0, 0.0, width, height});
    (*made).margin = {0.0, 0.0, 0.0, 0.0};
    return made;
}

void move_pointer(Window& window, Point position) {
    PointerEvent event{};
    event.action = PointerAction::move;
    event.position = position;
    static_cast<void>(window.dispatch_pointer(event));
}

GeometryDeclaration declared(GeometryKind kind, std::string name, GeometryPlacement placement) {
    GeometryDeclaration declaration{};
    declaration.kind = kind;
    declaration.name = std::move(name);
    declaration.placement = placement;
    return declaration;
}

// Every reading's shape, for comparing two passes.
bool same_readings(const std::vector<GeometryReading>& left, const std::vector<GeometryReading>& right) {
    if (left.size() != right.size()) {
        return false;
    }
    for (std::size_t index = 0U; index < left.size(); ++index) {
        const GeometryReading& one = left[index];
        const GeometryReading& other = right[index];
        if (one.placed != other.placed || !same_rect(one.bounds, other.bounds) || !near(one.width, other.width) ||
            !near(one.depth, other.depth) || one.segments.size() != other.segments.size()) {
            return false;
        }
        for (std::size_t segment = 0U; segment < one.segments.size(); ++segment) {
            if (!same_rect(one.segments[segment], other.segments[segment])) {
                return false;
            }
        }
    }
    return true;
}

// A flex row of boxes holding one object of each kind a flex panel admits.
struct Scene final {
    std::shared_ptr<FlexPanel> panel{};
    std::vector<std::shared_ptr<Panel>> boxes{};
    std::unique_ptr<Window> window{};
};

Scene flex_scene(const std::string& id, std::size_t count, double box_width, Size window_size, bool right_to_left) {
    Scene scene{};
    scene.panel = make_control<FlexPanel>(StableId(id));
    (*scene.panel).padding = {4.0, 4.0, 4.0, 4.0};
    (*scene.panel).auto_scroll = true;
    if (right_to_left) {
        (*scene.panel).layout_direction = LayoutDirection::right_to_left;
    }
    (*scene.panel).set_property_value("style", BindingValue{std::string{"column-gap: 6px; flex-wrap: nowrap"}});
    FlexItemLayout rigid{};
    rigid.flex.shrink = FlexFactor{0.0};
    for (std::size_t index = 0U; index < count; ++index) {
        scene.boxes.push_back(box(id + ".b" + std::to_string(index), box_width, 20.0));
        (*scene.panel).add_child(scene.boxes.back());
        (*scene.panel).set_item_layout(*scene.boxes.back(), rigid);
    }
    GeometryDeclaration well = declared(GeometryKind::well, "content", GeometryPlacement::fill);
    GeometryDeclaration gaps = declared(GeometryKind::seam, "gaps", GeometryPlacement::gaps);
    gaps.gaps = GeometryGaps::columns;
    gaps.width = LengthPercentage{LogicalLength{2.0}};
    GeometryDeclaration shelf = declared(GeometryKind::shelf, "line", GeometryPlacement::line);
    shelf.width = LengthPercentage{LogicalLength{3.0}};
    require((*scene.panel).define_geometry(well) == GeometryOutcome::applied, id + ": well");
    require((*scene.panel).define_geometry(gaps) == GeometryOutcome::applied, id + ": gap seam");
    require((*scene.panel).define_geometry(shelf) == GeometryOutcome::applied, id + ": shelf");
    for (std::size_t index = 0U; index < count; ++index) {
        const std::string child = id + ".b" + std::to_string(index);
        GeometryDeclaration relief = declared(GeometryKind::relief, "relief-" + std::to_string(index),
                                              GeometryPlacement::control);
        relief.references.push_back(child);
        relief.depth = LengthPercentage{LogicalLength{2.0}};
        require((*scene.panel).define_geometry(relief) == GeometryOutcome::applied, id + ": relief");
        if (index + 1U < count) {
            GeometryDeclaration between = declared(GeometryKind::seam, "between-" + std::to_string(index),
                                                   GeometryPlacement::between);
            between.references.push_back(child);
            between.references.push_back(id + ".b" + std::to_string(index + 1U));
            require((*scene.panel).define_geometry(between) == GeometryOutcome::applied, id + ": between seam");
        }
    }
    GeometryDeclaration fold = declared(GeometryKind::fold, "fold", GeometryPlacement::points);
    fold.from = GeometryPoint{id + ".b0", GeometryCorner::bottom_start, 50.0};
    fold.to = GeometryPoint{id + ".b" + std::to_string(count - 1U), GeometryCorner::top_end, 50.0};
    require((*scene.panel).define_geometry(fold) == GeometryOutcome::applied, id + ": fold");
    scene.window = std::make_unique<Window>(scene.panel, window_size);
    (*scene.window).perform_layout();
    return scene;
}

// -- Geometry follows the layout only -------------------------------------

void test_geometry_follows_layout_only() {
    Scene scene = flex_scene("follow", 4U, 60.0, Size{200.0, 60.0}, false);
    FlexPanel& panel = *scene.panel;
    Window& window = *scene.window;
    const std::uint64_t first = geometry_resolutions(panel);
    const std::vector<GeometryReading> laid = read_geometry(panel);
    require(first >= 1U, "a laid-out panel resolved its geometry");
    for (const GeometryReading& reading : laid) {
        require(reading.placed, "follow: " + reading.name + " is placed");
    }
    // Idle passes, pointer moves and hovering over every child.
    for (int pass = 0; pass < 8; ++pass) {
        window.perform_layout();
        for (double x = 0.0; x < 200.0; x += 7.0) {
            move_pointer(window, Point{x, 14.0 + static_cast<double>(pass)});
            window.perform_layout();
        }
    }
    require(geometry_resolutions(panel) == first, "pointer moves, hovering and idle passes resolve nothing");
    require(same_readings(read_geometry(panel), laid), "and change no shape");
    // A scroll translates the shapes with the children and resolves nothing.
    const Rect child_before = (*scene.boxes[1]).committed_arranged_bounds();
    const std::optional<GeometryReading> relief_before = read_geometry(panel, "relief-1");
    require(panel.scroll_to(Point{40.0, 0.0}), "the overflowing row scrolls");
    window.perform_layout();
    require(geometry_resolutions(panel) == first, "a scroll resolves no geometry");
    const Rect child_after = (*scene.boxes[1]).committed_arranged_bounds();
    const std::optional<GeometryReading> relief_after = read_geometry(panel, "relief-1");
    require(relief_before && relief_after &&
                near((*relief_after).bounds.x - (*relief_before).bounds.x, child_after.x - child_before.x),
            "a scrolled relief moves with its child");
    static_cast<void>(panel.scroll_to(Point{0.0, 0.0}));
    window.perform_layout();
    // A layout pass that comes out the same is skipped by the fingerprint.
    panel.set_property_value("style", BindingValue{std::string{"column-gap:6px;flex-wrap:nowrap"}});
    window.perform_layout();
    require(geometry_resolutions(panel) == first, "a layout that comes out the same resolves nothing");
    // A layout that changes resolves once and moves the seams.
    (*scene.boxes[0]).set_bounds({0.0, 0.0, 80.0, 20.0});
    window.perform_layout();
    require(geometry_resolutions(panel) == first + 1U, "a changed layout resolves once");
    const std::optional<GeometryReading> seam = read_geometry(panel, "between-0");
    const Rect left = (*scene.boxes[0]).committed_arranged_bounds();
    const Rect right = (*scene.boxes[1]).committed_arranged_bounds();
    require(seam && (*seam).bounds.x >= left.x + left.width - 1e-6 &&
                (*seam).bounds.x + (*seam).bounds.width <= right.x + 1e-6,
            "the seam follows into the new gap: " + (seam ? describe((*seam).bounds) : std::string{"none"}));
    // Declaring an object is a change; removing it is another.
    GeometryDeclaration edge = declared(GeometryKind::seam, "edge", GeometryPlacement::edge);
    edge.side = GeometrySide::bottom;
    require(panel.define_geometry(edge) == GeometryOutcome::applied, "an edge seam is declared");
    window.perform_layout();
    require(geometry_resolutions(panel) == first + 2U, "a declaration resolves once");
    require(panel.remove_geometry("edge") == GeometryOutcome::applied, "and removed");
    window.perform_layout();
    require(geometry_resolutions(panel) == first + 3U, "a removal resolves once");
    require(panel.remove_geometry("edge") == GeometryOutcome::not_found, "a second removal finds nothing");
}

// -- A theme sets no geometry length --------------------------------------

constexpr std::array<std::string_view, 5> kind_names{{"well", "seam", "fold", "shelf", "relief"}};
constexpr std::array<std::string_view, 12> length_properties{
    {"seat", "height", "min-width", "padding-inline", "gap", "margin-top", "margin-bottom", "taper", "flare",
     "stroke-width", "translate", "scale"}};
constexpr std::array<std::string_view, 4> paint_properties{{"color", "background", "opacity", "border-color"}};

struct SheetResult final {
    theme_language::CompileOutcome outcome{theme_language::CompileOutcome::compiled};
    std::size_t refused_lengths{};
    std::size_t refused_other{};
};

SheetResult compile_sheet(const std::string& text) {
    theme_language::ThemeSource source{};
    source.file = "geometry.theme.css";
    source.text = text;
    const PrimitiveRegistry& registry = builtin_primitive_registry();
    theme_language::ThemeCompileInput input{
        .source = source, .registry = registry, .vocabulary = theme_language::SelectorVocabulary{stock_control_anatomies()}};
    ThemeRuleSheet sheet{};
    theme_language::ThemeCompiler compiler{};
    theme_language::ThemeDiagnosticList diagnostics{};
    SheetResult result{};
    result.outcome = compiler.compile(input, sheet, diagnostics);
    for (const theme_language::ThemeDiagnostic& diagnostic : diagnostics.records()) {
        if (diagnostic.code != theme_language::DiagnosticCode::property_not_admitted) {
            continue;
        }
        if (diagnostic.detail.find("geometry object") != std::string::npos) {
            ++result.refused_lengths;
        } else {
            ++result.refused_other;
        }
    }
    return result;
}

// A small deterministic generator for the sheets.
struct Draw final {
    std::uint64_t state{0x9E3779B97F4A7C15ULL};
    std::size_t below(std::size_t bound) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<std::size_t>((state >> 33U) % bound);
    }
};

void test_theme_sets_no_geometry_length() {
    // Every length property on every kind, under every selector form.
    for (const std::string_view kind : kind_names) {
        for (const std::string_view property : length_properties) {
            const std::string value = property == "scale" ? "2" : (property == "translate" ? "3px 3px" : "3px");
            for (const std::string& selector :
                 {std::string(kind), "flex-panel " + std::string(kind), std::string(kind) + ".x",
                  std::string(kind) + "#name"}) {
                const SheetResult result = compile_sheet(selector + " { " + std::string(property) + ": " + value + " }");
                require(result.refused_lengths == 1U,
                        selector + " { " + std::string(property) + " } is refused as a geometry length");
            }
        }
        for (const std::string_view property : paint_properties) {
            const std::string value = property == "opacity" ? "0.5" : "#112233";
            const SheetResult result =
                compile_sheet("flex-panel " + std::string(kind) + " { " + std::string(property) + ": " + value + " }");
            require(result.refused_lengths == 0U, std::string(kind) + " takes paint: " + std::string(property));
        }
    }
    // Generated sheets on a live panel: the built-in sheet first, then each
    // generated one; no sheet changes a shape's place, width or depth.
    Scene scene = flex_scene("themed", 4U, 30.0, Size{240.0, 60.0}, false);
    FlexPanel& panel = *scene.panel;
    const std::vector<GeometryReading> stock = read_geometry(panel);
    Draw draw{};
    for (int sheet_index = 0; sheet_index < 64; ++sheet_index) {
        std::string sheet{};
        std::size_t lengths = 0U;
        const std::size_t rules = 1U + draw.below(4U);
        for (std::size_t rule = 0U; rule < rules; ++rule) {
            const std::string_view kind = kind_names[draw.below(kind_names.size())];
            sheet += "flex-panel " + std::string(kind) + (draw.below(2U) == 0U ? "" : ".x") + " { ";
            const std::size_t declarations = 1U + draw.below(3U);
            for (std::size_t declaration = 0U; declaration < declarations; ++declaration) {
                if (draw.below(2U) == 0U) {
                    const std::string_view property = length_properties[draw.below(length_properties.size())];
                    const std::string value =
                        property == "scale" ? "3" : (property == "translate" ? "9px 9px" : std::to_string(1U + draw.below(40U)) + "px");
                    sheet += std::string(property) + ": " + value + "; ";
                    ++lengths;
                } else {
                    sheet += "color: #" + std::to_string(100000U + draw.below(800000U)) + "; ";
                }
            }
            sheet += "}\n";
        }
        const SheetResult result = compile_sheet(sheet);
        require(result.refused_lengths == lengths, "generated sheet " + std::to_string(sheet_index) +
                                                       ": every geometry length is refused:\n" + sheet);
        static_cast<void>(panel.set_theme_sheet(sheet));
        (*scene.window).perform_layout();
        require(same_readings(read_geometry(panel), stock),
                "generated sheet " + std::to_string(sheet_index) + " moved or sized no shape");
    }
}

// -- Past the visible area --------------------------------------------------

void require_tracking(const Scene& scene, const std::string& where) {
    const FlexPanel& panel = *scene.panel;
    for (std::size_t index = 0U; index < scene.boxes.size(); ++index) {
        const Rect child = (*scene.boxes[index]).committed_arranged_bounds();
        const std::optional<GeometryReading> relief = read_geometry(panel, "relief-" + std::to_string(index));
        require(relief && (*relief).placed && same_rect((*relief).bounds, child),
                where + ": relief " + std::to_string(index) + " sits behind its child " + describe(child));
        if (index + 1U == scene.boxes.size()) {
            continue;
        }
        const Rect next = (*scene.boxes[index + 1U]).committed_arranged_bounds();
        const double gap_start = std::fmin(child.x + child.width, next.x + next.width);
        const double gap_end = std::fmax(child.x, next.x);
        const std::optional<GeometryReading> seam = read_geometry(panel, "between-" + std::to_string(index));
        require(seam && (*seam).placed && (*seam).bounds.x >= gap_start - 1e-6 &&
                    (*seam).bounds.x + (*seam).bounds.width <= gap_end + 1e-6,
                where + ": seam " + std::to_string(index) + " in its gap: " +
                    (seam ? describe((*seam).bounds) : std::string{"none"}));
    }
    const std::optional<GeometryReading> gaps = read_geometry(panel, "gaps");
    require(gaps && (*gaps).segments.size() + 1U == scene.boxes.size(),
            where + ": one gap segment between each pair");
}

void test_visible_area_overflow() {
    for (const bool right_to_left : {false, true}) {
        for (int percent = 100; percent <= 200; percent += 25) {
            const std::size_t count = 5U;
            const double viewport = 300.0;
            const double content = viewport * static_cast<double>(percent) / 100.0;
            const double width = (content - 8.0 - 6.0 * static_cast<double>(count - 1U)) / static_cast<double>(count);
            const std::string where =
                std::string(right_to_left ? "rtl " : "ltr ") + std::to_string(percent) + "%";
            Scene scene = flex_scene("overflow." + std::to_string(percent) + (right_to_left ? ".rtl" : ".ltr"),
                                     count, width, Size{viewport, 60.0}, right_to_left);
            require_tracking(scene, where);
            static_cast<void>((*scene.panel).scroll_to(Point{content, 0.0}));
            (*scene.window).perform_layout();
            require_tracking(scene, where + " scrolled to the end");
            static_cast<void>((*scene.panel).scroll_to(Point{content / 3.0, 0.0}));
            (*scene.window).perform_layout();
            require_tracking(scene, where + " scrolled part way");
        }
    }
}

// -- Retired rule spellings ------------------------------------------------

void test_retired_rule_spellings() {
    const std::array<std::string_view, 6> names{
        {"row-rule", "column-rule", "ROW-RULE", "Column-Rule", "row-RULE", "COLUMN-rule"}};
    const std::array<std::string_view, 4> values{{"1px solid", "none", "2px solid currentColor", "solid"}};
    for (const std::string_view name : names) {
        const bool rows = name.front() == 'r' || name.front() == 'R';
        const std::string seam = rows ? "<seam gaps=\"rows\"" : "<seam gaps=\"columns\"";
        for (const std::string_view value : values) {
            const std::string declaration = std::string(name) + ": " + std::string(value);
            const std::shared_ptr<FlexPanel> panel = make_control<FlexPanel>(StableId("retired"));
            bool refused = false;
            try {
                (*panel).set_property_value("style", BindingValue{"gap: 4px; " + declaration});
            } catch (const std::invalid_argument&) {
                refused = true;
            }
            require(refused, "a form's style refuses " + declaration);
            const SheetResult result = compile_sheet("flex-panel { " + declaration + " }");
            require(result.refused_other == 1U && result.refused_lengths == 0U,
                    "a theme refuses " + declaration);
            theme_language::ThemeSource source{};
            source.file = "retired.theme.css";
            const std::string text = "flex-panel { " + declaration + " }";
            source.text = text;
            const PrimitiveRegistry& registry = builtin_primitive_registry();
            theme_language::ThemeCompileInput input{
                .source = source, .registry = registry,
                .vocabulary = theme_language::SelectorVocabulary{stock_control_anatomies()}};
            ThemeRuleSheet sheet{};
            theme_language::ThemeCompiler compiler{};
            theme_language::ThemeDiagnosticList diagnostics{};
            static_cast<void>(compiler.compile(input, sheet, diagnostics));
            bool named = false;
            for (const theme_language::ThemeDiagnostic& diagnostic : diagnostics.records()) {
                named = named || diagnostic.detail.find(seam) != std::string::npos;
            }
            require(named, "the theme's refusal of " + declaration + " names " + seam);
        }
    }
}

// -- The form language -----------------------------------------------------

struct Attribute final {
    std::string_view name{};
    std::string_view value{};
    GeometryPlacement placement{GeometryPlacement::fill};
};

constexpr std::array<Attribute, 10> placement_attributes{{
    {"fill", "content", GeometryPlacement::fill},
    {"area", "main", GeometryPlacement::area},
    {"around", "a b", GeometryPlacement::around},
    {"between", "a b", GeometryPlacement::between},
    {"edge", "top", GeometryPlacement::edge},
    {"gaps", "rows", GeometryPlacement::gaps},
    {"line", "1", GeometryPlacement::line},
    {"under", "a", GeometryPlacement::under},
    {"for", "a", GeometryPlacement::control},
    {"from", "a:end", GeometryPlacement::points},
}};

constexpr std::array<std::string_view, 10> coordinate_attributes{
    {"x", "y", "left", "top", "right", "bottom", "bounds", "height", "points", "position"}};

struct Container final {
    std::string_view element{};
    GeometryPlacements placements{};
};

constexpr std::array<Container, 3> containers{{
    {"flex-panel", HoldsGeometry<FlexPanel>::placements},
    {"grid-panel", HoldsGeometry<GridPanel>::placements},
    {"block-panel", HoldsGeometry<BlockPanel>::placements},
}};

form_language::FormSchema geometry_schema() {
    form_language::FormSchema schema{};
    schema.types.push_back(form_language::form_control_type<FlexPanel>("flex_panel"));
    schema.types.push_back(form_language::form_control_type<GridPanel>("grid_panel"));
    schema.types.push_back(form_language::form_control_type<BlockPanel>("block_panel"));
    schema.types.push_back(form_language::form_control_type<Button>("button"));
    return schema;
}

struct Built final {
    form_language::FormModelOutcome outcome{form_language::FormModelOutcome::refused};
    form_language::FormModel model{};
    std::vector<theme_language::DiagnosticCode> codes{};
};

Built build(const form_language::FormSchema& schema, std::string_view container, const std::string& inside) {
    const std::string text = "<" + std::string(container) + " xmlns=\"urn:gui-forms:form:1\" id=\"root\">\n" +
                             "  <button id=\"a\"/>\n  <button id=\"b\"/>\n" + inside + "\n</" +
                             std::string(container) + ">\n";
    theme_language::ThemeSource source{};
    source.file = "geometry.form";
    source.text = text;
    form_language::FormSyntax syntax{};
    theme_language::ThemeDiagnosticList diagnostics{};
    Built built{};
    built.outcome = form_language::read_form_model(source, syntax, schema, built.model, diagnostics);
    for (const theme_language::ThemeDiagnostic& diagnostic : diagnostics.records()) {
        built.codes.push_back(diagnostic.code);
    }
    return built;
}

bool reported(const Built& built, theme_language::DiagnosticCode code) {
    for (const theme_language::DiagnosticCode each : built.codes) {
        if (each == code) {
            return true;
        }
    }
    return false;
}

void test_form_geometry_language() {
    const form_language::FormSchema schema = geometry_schema();
    for (const Container& container : containers) {
        for (const std::string_view kind_name : kind_names) {
            const GeometryKind kind = *geometry_kind_named(kind_name);
            const GeometryPlacements by_kind = geometry_kind_placements(kind);
            for (const Attribute& attribute : placement_attributes) {
                std::string element = "  <" + std::string(kind_name) + " " + std::string(attribute.name) + "=\"" +
                                      std::string(attribute.value) + "\"";
                if (attribute.placement == GeometryPlacement::points) {
                    element += " to=\"b:start 25%\"";
                }
                element += "/>";
                const Built built = build(schema, container.element, element);
                const GeometryPlacements bit = geometry_placement_bit(attribute.placement);
                const bool admitted = (by_kind & bit) != 0U && (container.placements & bit) != 0U;
                const std::string where = std::string(container.element) + " " + element;
                if (admitted) {
                    require(built.outcome == form_language::FormModelOutcome::model_built &&
                                built.model.geometry.size() == 1U &&
                                built.model.geometry.front().declaration.placement == attribute.placement &&
                                built.model.geometry.front().declaration.kind == kind,
                            where + " is admitted");
                } else {
                    require(built.outcome == form_language::FormModelOutcome::refused &&
                                reported(built, theme_language::DiagnosticCode::form_geometry_invalid),
                            where + " is refused with E822");
                }
            }
            for (const std::string_view coordinate : coordinate_attributes) {
                const std::string element =
                    "  <" + std::string(kind_name) + " " + std::string(coordinate) + "=\"10\"/>";
                const Built built = build(schema, container.element, element);
                require(built.outcome == form_language::FormModelOutcome::refused &&
                            reported(built, theme_language::DiagnosticCode::form_geometry_invalid),
                        std::string(container.element) + " " + element + ": an authored coordinate is E822");
            }
        }
        // A fold written as numbers, a reference to no child, content and
        // a repeated name.
        const std::array<std::string_view, 4> refused{{
            "  <fold from=\"10 20\" to=\"b:start\"/>",
            "  <seam between=\"a nobody\"/>",
            "  <relief for=\"a\"><button id=\"c\"/></relief>",
            "  <relief for=\"root\"/>",
        }};
        for (const std::string_view element : refused) {
            if (((container.placements & geometry_placement_bit(GeometryPlacement::between)) == 0U &&
                 element.find("between") != std::string_view::npos)) {
                continue;
            }
            const Built built = build(schema, container.element, std::string(element));
            require(built.outcome == form_language::FormModelOutcome::refused &&
                        reported(built, theme_language::DiagnosticCode::form_geometry_invalid),
                    std::string(container.element) + " " + std::string(element) + " is E822");
        }
        const Built twice =
            build(schema, container.element, "  <relief name=\"r\" for=\"a\"/>\n  <relief name=\"r\" for=\"b\"/>");
        require(twice.outcome == form_language::FormModelOutcome::refused &&
                    reported(twice, theme_language::DiagnosticCode::form_member_repeated),
                std::string(container.element) + ": a repeated geometry name is E806");
        // A well named by `around` before it is declared is no well yet.
        const Built wells = build(schema, container.element,
                                  "  <well name=\"inner\" around=\"a\"/>\n  <well name=\"outer\" around=\"inner b\"/>");
        require(wells.outcome == form_language::FormModelOutcome::model_built && wells.model.geometry.size() == 2U,
                std::string(container.element) + ": around names an earlier well");
        const Built early = build(schema, container.element,
                                  "  <well name=\"outer\" around=\"inner b\"/>\n  <well name=\"inner\" around=\"a\"/>");
        require(early.outcome == form_language::FormModelOutcome::refused,
                std::string(container.element) + ": around names no later well");
    }
    // A panel that holds no geometry refuses one.
    form_language::FormSchema plain = geometry_schema();
    plain.types.push_back(form_language::form_control_type<Panel>("panel"));
    const Built held = build(plain, "panel", "  <well fill=\"content\"/>");
    require(held.outcome == form_language::FormModelOutcome::refused &&
                reported(held, theme_language::DiagnosticCode::form_geometry_invalid),
            "a panel without geometry refuses a well");
}

} // namespace

int main() {
    try {
        test_geometry_follows_layout_only();
        test_theme_sets_no_geometry_length();
        test_visible_area_overflow();
        test_retired_rule_spellings();
        test_form_geometry_language();
    } catch (const std::exception& failure) {
        std::cerr << "FAIL: " << failure.what() << '\n';
        return 1;
    }
    if (failures != 0) {
        std::cerr << failures << " geometry checks failed\n";
        return 1;
    }
    std::cout << "geometry tests passed\n";
    return 0;
}
