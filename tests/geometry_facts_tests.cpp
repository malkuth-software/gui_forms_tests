// Relation facts (layout study 9.5, stage G2): the record a geometry panel
// writes for each child after its geometry resolves, and the theme's fact
// selectors. Each test hunts a class:
// - no feedback into layout: over generated forms and sheets, a fact
//   change adds no measure or arrange to any child, and a sheet with fact
//   selectors lays out exactly what one without them does;
// - facts are deterministic: settling twice, and building the same layout
//   from any insertion order, gives byte-identical records;
// - the vocabulary is covered: each fact holds in one fixture and not in
//   another; joined at gap 0 and not at gap epsilon, under both
//   directions and both flex axes;
// - the fact selectors lower to states, refuse a bad argument and refuse a
//   font in a fact rule.

#include "src/core/theme_language/compiler/theme_compiler.hpp"
#include "src/core/theme_language/diagnostics/theme_diagnostics.hpp"
#include "gui_forms/container_controls.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/controls/flex_panel.hpp"
#include "gui_forms/engine/primitive_registry/primitive_registry.hpp"
#include "gui_forms/engine/theme_rules/theme_rules.hpp"
#include "gui_forms/layout/geometry/geometry.hpp"
#include "gui_forms/layout/geometry/geometry_facts.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"
#include "gui_forms/window/window.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <initializer_list>
#include <iostream>
#include <memory>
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

// Counts its layout callbacks.
class CountingBox final : public Control {
public:
    explicit CountingBox(StableId id) : Control(std::move(id)) {}

    Size measure(Size available) override {
        ++measure_calls;
        return Control::measure(available);
    }
    void arrange(Rect bounds) override {
        ++arrange_calls;
        Control::arrange(bounds);
    }

    std::uint64_t measure_calls{};
    std::uint64_t arrange_calls{};
};

std::shared_ptr<CountingBox> counting(const std::string& id, double width, double height) {
    std::shared_ptr<CountingBox> made = make_control<CountingBox>(StableId(id));
    (*made).set_bounds({0.0, 0.0, width, height});
    (*made).margin = {0.0, 0.0, 0.0, 0.0};
    return made;
}

GeometryDeclaration declared(GeometryKind kind, std::string name, GeometryPlacement placement) {
    GeometryDeclaration declaration{};
    declaration.kind = kind;
    declaration.name = std::move(name);
    declaration.placement = placement;
    return declaration;
}

GeometryDeclaration around(std::string name, std::vector<std::string> references) {
    GeometryDeclaration well = declared(GeometryKind::well, std::move(name), GeometryPlacement::around);
    well.references = std::move(references);
    return well;
}

struct Row final {
    std::shared_ptr<FlexPanel> panel{};
    std::vector<std::shared_ptr<CountingBox>> boxes{};
    std::unique_ptr<Window> window{};
};

// A flex panel of `count` boxes, `gap` apart, in a direction and an axis.
Row row(const std::string& id, std::size_t count, double gap, bool right_to_left, bool column) {
    Row made{};
    made.panel = make_control<FlexPanel>(StableId(id));
    (*made.panel).padding = {0.0, 0.0, 0.0, 0.0};
    if (right_to_left) {
        (*made.panel).layout_direction = LayoutDirection::right_to_left;
    }
    const std::string direction = column ? "column" : "row";
    (*made.panel).set_property_value(
        "style", BindingValue{"flex-direction: " + direction + "; gap: " + std::to_string(gap) + "px"});
    FlexItemLayout rigid{};
    rigid.flex.shrink = FlexFactor{0.0};
    for (std::size_t index = 0U; index < count; ++index) {
        made.boxes.push_back(counting(id + ".b" + std::to_string(index), 40.0, 20.0));
        (*made.panel).add_child(made.boxes.back());
        (*made.panel).set_item_layout(*made.boxes.back(), rigid);
    }
    return made;
}

void settle(Row& made, Size size) {
    if (!made.window) {
        made.window = std::make_unique<Window>(made.panel, size);
    }
    (*made.window).perform_layout();
}

GeometryFacts facts_of(const Row& made, std::size_t index) {
    return read_geometry_facts(*made.boxes[index]);
}

std::string edge_text(GeometryEdge edge) {
    switch (edge) {
    case GeometryEdge::free: return "free";
    case GeometryEdge::seam: return "seam";
    case GeometryEdge::well: return "well";
    case GeometryEdge::joined: return "joined";
    }
    return "?";
}

// -- The vocabulary ----------------------------------------------------------

void test_within_and_depth() {
    Row made = row("within", 3U, 6.0, false, false);
    require((*made.panel).define_geometry(around("inner", {"within.b0"})) == GeometryOutcome::applied, "inner");
    require((*made.panel).define_geometry(around("outer", {"inner", "within.b1"})) == GeometryOutcome::applied,
            "outer");
    settle(made, Size{300.0, 60.0});
    const GeometryFacts first = facts_of(made, 0U);
    const GeometryFacts second = facts_of(made, 1U);
    const GeometryFacts third = facts_of(made, 2U);
    require(first.within == 1U && first.depth == 2U, "b0 sits in the inner well, two deep");
    require(second.within == 2U && second.depth == 1U, "b1 sits in the outer well only");
    require(third.within == 0U && third.depth == 0U, "b2 sits in no well");
    require(geometry_fact_states(first).contains(AnatomyState::within_well) &&
                geometry_fact_states(first).contains(AnatomyState::depth_2) &&
                !geometry_fact_states(third).contains(AnatomyState::within_well),
            "within and depth reach the theme as states");
    // Deeper than four saturates.
    Row deep = row("deep", 1U, 0.0, false, false);
    std::string inner = "deep.b0";
    for (int level = 0; level < 6; ++level) {
        const std::string name = "w" + std::to_string(level);
        require((*deep.panel).define_geometry(around(name, {inner})) == GeometryOutcome::applied, "nested well");
        inner = name;
    }
    settle(deep, Size{100.0, 40.0});
    require(facts_of(deep, 0U).depth == maximum_geometry_depth &&
                geometry_fact_states(facts_of(deep, 0U)).contains(AnatomyState::depth_4),
            "depth saturates at 4");
}

// Joined at gap 0 and not at epsilon, both directions, both axes; the
// logical sides follow the direction.
void test_joined_edges() {
    for (const bool column : {false, true}) {
        for (const bool right_to_left : {false, true}) {
            for (const double gap : {0.0, 1e-3}) {
                const std::string where = std::string(column ? "column" : "row") +
                                          (right_to_left ? " rtl" : " ltr") + " gap " + std::to_string(gap);
                Row made = row("joined", 3U, gap, right_to_left, column);
                settle(made, Size{300.0, 120.0});
                const GeometrySide after = column ? GeometrySide::bottom : GeometrySide::end;
                const GeometrySide before = column ? GeometrySide::top : GeometrySide::start;
                const GeometrySide beside = column ? GeometrySide::end : GeometrySide::top;
                const GeometryEdge expected = gap == 0.0 ? GeometryEdge::joined : GeometryEdge::free;
                require(geometry_edge(facts_of(made, 0U), after) == expected,
                        where + ": b0's following edge is " + edge_text(expected) + ", found " +
                            edge_text(geometry_edge(facts_of(made, 0U), after)));
                require(geometry_edge(facts_of(made, 1U), before) == expected &&
                            geometry_edge(facts_of(made, 1U), after) == expected,
                        where + ": b1 on both sides");
                require(geometry_edge(facts_of(made, 0U), before) == GeometryEdge::free &&
                            geometry_edge(facts_of(made, 2U), after) == GeometryEdge::free,
                        where + ": the outer edges are free");
                require(geometry_edge(facts_of(made, 1U), beside) == GeometryEdge::free,
                        where + ": an edge across the axis is free");
            }
        }
    }
}

void test_seam_and_well_edges() {
    Row made = row("seams", 3U, 6.0, false, false);
    GeometryDeclaration between = declared(GeometryKind::seam, "between", GeometryPlacement::between);
    between.references = {"seams.b0", "seams.b1"};
    require((*made.panel).define_geometry(between) == GeometryOutcome::applied, "between seam");
    require((*made.panel).define_geometry(around("box", {"seams.b2"})) == GeometryOutcome::applied, "well");
    settle(made, Size{300.0, 60.0});
    require(geometry_edge(facts_of(made, 0U), GeometrySide::end) == GeometryEdge::seam &&
                geometry_edge(facts_of(made, 1U), GeometrySide::start) == GeometryEdge::seam,
            "both sides of a between seam meet it");
    require(geometry_edge(facts_of(made, 1U), GeometrySide::end) == GeometryEdge::well,
            "b1's end meets the well around b2");
    require(geometry_edge(facts_of(made, 0U), GeometrySide::start) == GeometryEdge::free,
            "b0's start meets nothing");
    require(geometry_edge(facts_of(made, 2U), GeometrySide::top) == GeometryEdge::well,
            "b2 meets its own well's boundary");
    const AnatomyStateSet states = geometry_fact_states(facts_of(made, 0U));
    require(states.contains(AnatomyState::edge_end_seam) && states.contains(AnatomyState::edge_start_free) &&
                !states.contains(AnatomyState::edge_end_free),
            "one edge state per side");
}

void test_on_and_near() {
    Row made = row("shelf", 4U, 4.0, false, false);
    (*made.panel).set_property_value("style", BindingValue{std::string{"flex-wrap: wrap; gap: 4px"}});
    require((*made.panel).define_geometry(declared(GeometryKind::shelf, "first", GeometryPlacement::line)) ==
                GeometryOutcome::applied,
            "line shelf");
    GeometryDeclaration under = declared(GeometryKind::shelf, "under", GeometryPlacement::under);
    under.references = {"shelf.b3"};
    require((*made.panel).define_geometry(under) == GeometryOutcome::applied, "under shelf");
    GeometryDeclaration fold = declared(GeometryKind::fold, "fold", GeometryPlacement::points);
    fold.from = GeometryPoint{"shelf.b0", GeometryCorner::center, 50.0};
    fold.to = GeometryPoint{"shelf.b1", GeometryCorner::center, 50.0};
    require((*made.panel).define_geometry(fold) == GeometryOutcome::applied, "fold");
    // Two per line: b0 and b1 on the first line.
    settle(made, Size{90.0, 80.0});
    require(facts_of(made, 0U).on == 1U && facts_of(made, 1U).on == 1U, "the first line sits on its shelf");
    require(facts_of(made, 2U).on == 0U, "the second line's first item sits on none");
    require(facts_of(made, 3U).on == 2U, "an item a shelf names sits on it");
    require(facts_of(made, 0U).near == 3U && facts_of(made, 1U).near == 3U, "the fold's ends are near it");
    require(facts_of(made, 2U).near == 0U && facts_of(made, 3U).near == 0U, "items off its path are not");
    require(geometry_fact_states(facts_of(made, 0U)).contains(AnatomyState::on_shelf) &&
                geometry_fact_states(facts_of(made, 0U)).contains(AnatomyState::near_fold) &&
                !geometry_fact_states(facts_of(made, 2U)).contains(AnatomyState::near_fold),
            "on and near reach the theme as states");
    // A control taken out of the panel keeps no facts.
    const std::shared_ptr<CountingBox> taken = made.boxes[0];
    static_cast<void>((*made.panel).remove_child((*taken).runtime_id()));
    const GeometryFacts none{};
    require(read_geometry_facts(*taken) == none, "a removed child reads no facts");
}

// -- Determinism -------------------------------------------------------------

std::vector<GeometryFacts> facts_in_order(const Row& made, std::size_t count, const std::string& id) {
    std::vector<GeometryFacts> facts(count);
    for (const std::shared_ptr<CountingBox>& box : made.boxes) {
        const std::string_view name = (*box).stable_id().value();
        for (std::size_t index = 0U; index < count; ++index) {
            if (name == id + ".b" + std::to_string(index)) {
                facts[index] = read_geometry_facts(*box);
            }
        }
    }
    return facts;
}

void test_facts_are_deterministic() {
    const std::size_t count = 5U;
    const std::vector<std::size_t> identity{0U, 1U, 2U, 3U, 4U};
    std::vector<std::size_t> insertion = identity;
    std::vector<GeometryFacts> first{};
    int permutation = 0;
    do {
        // The same layout from any insertion order: each box's `order` is
        // its index.
        Row made{};
        made.panel = make_control<FlexPanel>(StableId("order"));
        (*made.panel).padding = {0.0, 0.0, 0.0, 0.0};
        (*made.panel).set_property_value("style", BindingValue{std::string{"flex-wrap: wrap; gap: 0px 3px"}});
        for (const std::size_t index : insertion) {
            made.boxes.push_back(counting("order.b" + std::to_string(index), 30.0 + 5.0 * static_cast<double>(index), 20.0));
            (*made.panel).add_child(made.boxes.back());
            (*made.panel).set_child_property_value(*made.boxes.back(), "item_style",
                                                   BindingValue{"order: " + std::to_string(index)});
        }
        require((*made.panel).define_geometry(around("pair", {"order.b1", "order.b2"})) == GeometryOutcome::applied,
                "pair well");
        GeometryDeclaration seam = declared(GeometryKind::seam, "gaps", GeometryPlacement::gaps);
        require((*made.panel).define_geometry(seam) == GeometryOutcome::applied, "gap seams");
        require((*made.panel).define_geometry(declared(GeometryKind::shelf, "line", GeometryPlacement::line)) ==
                    GeometryOutcome::applied,
                "shelf");
        settle(made, Size{120.0, 80.0});
        const std::vector<GeometryFacts> settled = facts_in_order(made, count, "order");
        (*made.window).perform_layout();
        require(facts_in_order(made, count, "order") == settled, "settling twice writes the same facts");
        if (first.empty()) {
            first = settled;
        } else {
            require(settled == first, "insertion order " + std::to_string(permutation) + " gives the same facts");
        }
        permutation = permutation + 1;
    } while (std::next_permutation(insertion.begin(), insertion.end()) && permutation < 40);
}

// -- No feedback into layout --------------------------------------------------

struct Draw final {
    std::uint64_t state{0x2545F4914F6CDD1DULL};
    std::size_t below(std::size_t bound) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<std::size_t>((state >> 33U) % bound);
    }
};

std::uint64_t layout_calls(const Row& made) {
    std::uint64_t calls = 0U;
    for (const std::shared_ptr<CountingBox>& box : made.boxes) {
        calls += (*box).measure_calls + (*box).arrange_calls;
    }
    return calls;
}

constexpr std::array<std::string_view, 6> fact_rules{{
    "flex-panel :within(well) { background: #203040 }",
    "flex-panel :depth(2) { background: #304050 }",
    "flex-panel :edge(end, joined) { opacity: 0.9 }",
    "flex-panel :edge(top, seam) { background: #405060 }",
    "flex-panel :on(shelf) { background: #506070 }",
    "flex-panel :near(fold) { opacity: 0.8 }",
}};

// A generated form; `facts_sheet` gives it the fact rules, else the same
// declarations under a class nothing carries, so that both apply a sheet.
Row generated(int seed, bool facts_sheet) {
    const std::string id = "random" + std::to_string(seed);
    Draw local{0x2545F4914F6CDD1DULL + static_cast<std::uint64_t>(seed) * 0x9E3779B97F4A7C15ULL};
    const std::size_t count = 2U + local.below(9U);
    const double gap = static_cast<double>(local.below(3U));
    const bool right_to_left = local.below(2U) == 0U;
    const bool column = local.below(2U) == 0U;
    Row made = row(id, count, gap, right_to_left, column);
    if (local.below(2U) == 0U) {
        const std::string direction = column ? "column" : "row";
        (*made.panel).set_property_value(
            "style", BindingValue{"flex-direction: " + direction + "; flex-wrap: wrap; gap: 2px"});
    }
    const std::size_t objects = 1U + local.below(5U);
    for (std::size_t object = 0U; object < objects; ++object) {
        const std::string first = id + ".b" + std::to_string(local.below(count));
        const std::string second = id + ".b" + std::to_string(local.below(count));
        const std::string name = "g" + std::to_string(object);
        GeometryDeclaration declaration{};
        switch (local.below(5U)) {
        case 0U: declaration = around(name, {first}); break;
        case 1U: declaration = declared(GeometryKind::seam, name, GeometryPlacement::gaps); break;
        case 2U:
            declaration = declared(GeometryKind::fold, name, GeometryPlacement::points);
            declaration.from = GeometryPoint{first, GeometryCorner::center, 50.0};
            declaration.to = GeometryPoint{second, GeometryCorner::top_end, 50.0};
            break;
        case 3U: declaration = declared(GeometryKind::shelf, name, GeometryPlacement::line); break;
        default:
            declaration = declared(GeometryKind::relief, name, GeometryPlacement::control);
            declaration.references = {first};
            break;
        }
        static_cast<void>((*made.panel).define_geometry(declaration));
    }
    std::string sheet{};
    for (const std::string_view rule : fact_rules) {
        std::string written(rule);
        if (!facts_sheet) {
            // The same declarations under a class: no fact is read.
            const std::size_t colon = written.find(':');
            const std::size_t brace = written.find('{');
            written = written.substr(0U, colon) + ".carried-by-none " + written.substr(brace);
        }
        sheet += written + "\n";
    }
    static_cast<void>((*made.panel).set_theme_sheet(sheet));
    settle(made, Size{static_cast<double>(80U + local.below(200U)), 120.0});
    return made;
}

void test_no_feedback_into_layout() {
    for (int seed = 0; seed < 48; ++seed) {
        Row with_facts = generated(seed, true);
        Row without = generated(seed, false);
        require(layout_calls(with_facts) == layout_calls(without),
                "form " + std::to_string(seed) + ": a sheet with fact selectors lays out the same");
        // A settled form lays out nothing more.
        const std::uint64_t settled = layout_calls(with_facts);
        (*with_facts.window).perform_layout();
        require(layout_calls(with_facts) == settled, "form " + std::to_string(seed) + ": settled");
    }
    // A geometry change that changes a child's facts costs that child the
    // same layout work as one that changes none.
    Row made = row("feedback", 3U, 4.0, false, false);
    settle(made, Size{300.0, 60.0});
    const std::uint64_t before = layout_calls(made);
    const GeometryFacts was = facts_of(made, 0U);
    const GeometryFacts others = facts_of(made, 2U);
    GeometryDeclaration relief = declared(GeometryKind::relief, "relief", GeometryPlacement::control);
    relief.references = {"feedback.b2"};
    require((*made.panel).define_geometry(relief) == GeometryOutcome::applied, "a relief");
    (*made.window).perform_layout();
    require(facts_of(made, 0U) == was && facts_of(made, 2U) == others, "a relief changes no facts");
    const std::uint64_t unchanged_cost = layout_calls(made) - before;
    const std::uint64_t middle = layout_calls(made);
    require((*made.panel).define_geometry(around("near", {"feedback.b0"})) == GeometryOutcome::applied, "near well");
    (*made.window).perform_layout();
    require(!(facts_of(made, 0U) == was), "the second well changes b0's facts");
    require(layout_calls(made) - middle == unchanged_cost, "and costs no more layout than the first");
}

// -- Fact selectors ----------------------------------------------------------

struct Compiled final {
    theme_language::CompileOutcome outcome{theme_language::CompileOutcome::compiled};
    ThemeRuleSheet sheet{};
    std::vector<theme_language::ThemeDiagnostic> diagnostics{};
};

Compiled compile_sheet(const std::string& text) {
    theme_language::ThemeSource source{};
    source.file = "facts.theme.css";
    source.text = text;
    const PrimitiveRegistry& registry = builtin_primitive_registry();
    theme_language::ThemeCompileInput input{
        .source = source, .registry = registry, .vocabulary = theme_language::SelectorVocabulary{stock_control_anatomies()}};
    theme_language::ThemeCompiler compiler{};
    theme_language::ThemeDiagnosticList diagnostics{};
    Compiled result{};
    result.outcome = compiler.compile(input, result.sheet, diagnostics);
    for (const theme_language::ThemeDiagnostic& diagnostic : diagnostics.records()) {
        result.diagnostics.push_back(diagnostic);
    }
    return result;
}

bool selects(const Compiled& compiled, AnatomyState state) {
    for (const ThemeRule& rule : compiled.sheet.rules) {
        for (const AnatomyState each : rule.selector.states) {
            if (each == state) {
                return true;
            }
        }
    }
    return false;
}

void test_fact_selectors() {
    struct Lowered final {
        std::string_view selector{};
        AnatomyState state{AnatomyState::normal};
    };
    const std::array<Lowered, 9> lowered{{
        {"button:within(well)", AnatomyState::within_well},
        {"button:depth(1)", AnatomyState::depth_1},
        {"button:depth(4)", AnatomyState::depth_4},
        {"button:edge(top, free)", AnatomyState::edge_top_free},
        {"button:edge(end,joined)", AnatomyState::edge_end_joined},
        {"button:edge(START, Seam)", AnatomyState::edge_start_seam},
        {"button:edge(bottom, well)", AnatomyState::edge_bottom_well},
        {"button:on(shelf)", AnatomyState::on_shelf},
        {"button:near(fold)", AnatomyState::near_fold},
    }};
    for (const Lowered& entry : lowered) {
        const Compiled compiled = compile_sheet(std::string(entry.selector) + " { opacity: 0.5 }");
        require(compiled.outcome == theme_language::CompileOutcome::compiled && selects(compiled, entry.state),
                std::string(entry.selector) + " lowers to " + std::string(anatomy_state_name(entry.state)));
    }
    const std::array<std::string_view, 10> refused{{
        "button:within(seam)", "button:within(#mix)", "button:depth(0)", "button:depth(5)", "button:edge(top)",
        "button:edge(top, near)", "button:edge(left, free)", "button:on(well)", "button:near()", "button:within",
    }};
    for (const std::string_view selector : refused) {
        const Compiled compiled = compile_sheet(std::string(selector) + " { opacity: 0.5 }");
        require(compiled.outcome != theme_language::CompileOutcome::compiled || compiled.sheet.rules.empty(),
                std::string(selector) + " is refused");
    }
    for (const std::string_view selector : {std::string_view{"button:within(well)"},
                                            std::string_view{"button:within(well)::part(label)"}}) {
        const Compiled compiled = compile_sheet(std::string(selector) + " { font-weight: 700 }");
        bool font_refused = false;
        for (const theme_language::ThemeDiagnostic& diagnostic : compiled.diagnostics) {
            font_refused = font_refused || diagnostic.code == theme_language::DiagnosticCode::property_not_admitted;
        }
        require(font_refused, std::string(selector) + ": a font in a fact rule is refused");
    }
}

} // namespace

int main() {
    try {
        test_within_and_depth();
        test_joined_edges();
        test_seam_and_well_edges();
        test_on_and_near();
        test_facts_are_deterministic();
        test_no_feedback_into_layout();
        test_fact_selectors();
    } catch (const std::exception& failure) {
        std::cerr << "FAIL: " << failure.what() << '\n';
        return 1;
    }
    if (failures != 0) {
        std::cerr << failures << " relation fact checks failed\n";
        return 1;
    }
    std::cout << "relation fact tests passed\n";
    return 0;
}
