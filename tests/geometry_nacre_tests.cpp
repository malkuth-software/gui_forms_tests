// Nacre's conformance to registered geometry (layout study 9.6, stage G3).
// Nacre styles the geometry kinds and one relation fact (a key inside a
// well), paint only; the form sets every length. Each check hunts a class:
// - the package compiles with no diagnostic, so no geometry rule of it is
//   a length or an arrangement;
// - under Nacre, the full solve runs only on a structural change: pointer
//   moves, hovering and idle passes resolve no geometry and lay out no
//   child, over every kind;
// - with the geometry from the form, Nacre draws it: a seam, a well, a
//   shelf and a relief paint behind the children, and the fact reaches the
//   key's states.

#include "gui_forms/container_controls.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"
#include "gui_forms/resources/image_registry/image_registry.hpp"
#include "nacre_fixture.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/flex_panel.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/layout/geometry/geometry.hpp"
#include "gui_forms/layout/geometry/geometry_facts.hpp"
#include "gui_forms/theme/familiar_themes/familiar_themes.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <optional>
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
class CountingButton final : public Button {
public:
    CountingButton(StableId id, std::string text) : Button(std::move(id), std::move(text)) {}

    Size measure(Size available) override {
        ++measure_calls;
        return Button::measure(available);
    }
    void arrange(Rect bounds) override {
        ++arrange_calls;
        Button::arrange(bounds);
    }

    std::uint64_t measure_calls{};
    std::uint64_t arrange_calls{};
};

// Records what a paint fills and strokes.
class Recording final : public Painter {
public:
    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    void fill_rect(Rect rect, Color) override { fills.push_back(rect); }
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point from, Point to, Color, double) override {
        lines.push_back(from);
        lines.push_back(to);
    }
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    void draw_image(ImageId, Rect, double) override {}

    std::vector<Rect> fills{};
    std::vector<Point> lines{};
};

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

struct Page final {
    std::shared_ptr<FlexPanel> panel{};
    std::vector<std::shared_ptr<CountingButton>> keys{};
    std::unique_ptr<Window> window{};
};

// The retired sheet remains the original geometry fixture. Compile it
// as a consumer package to keep testing the same rules and relations.
std::shared_ptr<const Theme> geometry_theme() {
    ImageRegistry images{};
    ThemeCompileOptions options{};
    options.controls = stock_control_anatomies();
    const ThemeCompileResult built = compile_theme_package(gui_forms_tests::nacre_fixture(), ThemeLibrary{}, images, options);
    require(built.diagnostics().empty() && built.succeeded(), "the geometry fixture compiles cleanly");
    return built.theme();
}

// Four keys in a wrapping row with one object of every kind.
Page nacre_page() {
    Page page{};
    page.panel = make_control<FlexPanel>(StableId("nacre"));
    (*page.panel).set_property_value("style", BindingValue{std::string{"flex-wrap: wrap; gap: 6px 8px"}});
    for (int index = 0; index < 4; ++index) {
        page.keys.push_back(make_control<CountingButton>(StableId("nacre.k" + std::to_string(index)),
                                                          "Key " + std::to_string(index)));
        (*page.panel).add_child(page.keys.back());
    }
    GeometryDeclaration well = declared(GeometryKind::well, "mix", GeometryPlacement::around);
    well.references = {"nacre.k0", "nacre.k1"};
    GeometryDeclaration seam = declared(GeometryKind::seam, "gaps", GeometryPlacement::gaps);
    seam.gaps = GeometryGaps::columns;
    seam.width = LengthPercentage{LogicalLength{2.0}};
    GeometryDeclaration shelf = declared(GeometryKind::shelf, "ledge", GeometryPlacement::line);
    shelf.width = LengthPercentage{LogicalLength{3.0}};
    GeometryDeclaration relief = declared(GeometryKind::relief, "raised", GeometryPlacement::control);
    relief.references = {"nacre.k3"};
    relief.depth = LengthPercentage{LogicalLength{2.0}};
    GeometryDeclaration fold = declared(GeometryKind::fold, "crease", GeometryPlacement::points);
    fold.from = GeometryPoint{"nacre.k2", GeometryCorner::top_start, 50.0};
    fold.to = GeometryPoint{"nacre.k3", GeometryCorner::bottom_end, 50.0};
    for (const GeometryDeclaration& declaration : {well, seam, shelf, relief, fold}) {
        require((*page.panel).define_geometry(declaration) == GeometryOutcome::applied,
                "nacre: " + declaration.name + " is declared");
    }
    page.window = std::make_unique<Window>(page.panel, Size{260.0, 140.0});
    (*page.window).set_theme_override(geometry_theme());
    (*page.window).perform_layout();
    return page;
}

std::uint64_t layout_calls(const Page& page) {
    std::uint64_t calls = 0U;
    for (const std::shared_ptr<CountingButton>& key : page.keys) {
        calls += (*key).measure_calls + (*key).arrange_calls;
    }
    return calls;
}

void test_package_compiles_clean() {
    const std::shared_ptr<const Theme> theme = geometry_theme();
    require(theme && (*theme).id() == "nacre", "the original Nacre package builds outside the registry");
}

void test_full_solve_only_on_structure() {
    Page page = nacre_page();
    Window& window = *page.window;
    const std::uint64_t resolved = geometry_resolutions(*page.panel);
    const std::uint64_t calls = layout_calls(page);
    require(resolved >= 1U, "the page resolved its geometry");
    for (int move = 0; move < 100; ++move) {
        const double x = static_cast<double>((move * 37) % 260);
        const double y = static_cast<double>((move * 23) % 140);
        move_pointer(window, Point{x, y});
        window.perform_layout();
    }
    window.perform_layout();
    require(geometry_resolutions(*page.panel) == resolved, "100 pointer moves and hovering resolve no geometry");
    require(layout_calls(page) == calls, "and lay out no key");
    // A structural change: a key added.
    page.keys.push_back(make_control<CountingButton>(StableId("nacre.k4"), "Key 4"));
    (*page.panel).add_child(page.keys.back());
    window.perform_layout();
    require(geometry_resolutions(*page.panel) == resolved + 1U, "a key added resolves the geometry once");
}

void test_geometry_renders() {
    Page page = nacre_page();
    Recording recording{};
    Control& painted = *page.panel;
    painted.on_paint(recording, Rect{0.0, 0.0, 260.0, 140.0});
    const std::vector<GeometryReading> readings = read_geometry(*page.panel);
    std::size_t placed = 0U;
    for (const GeometryReading& reading : readings) {
        placed += reading.placed ? 1U : 0U;
    }
    require(placed == readings.size() && readings.size() == 5U, "every object is placed");
    const std::optional<GeometryReading> seam = read_geometry(*page.panel, "gaps");
    bool seam_drawn = false;
    if (seam) {
        for (const Rect& fill : recording.fills) {
            for (const Rect& segment : (*seam).segments) {
                const bool same = fill.width == segment.width && fill.height == segment.height;
                seam_drawn = seam_drawn || same;
            }
        }
    }
    require(seam_drawn, "nacre draws the seams in the gaps");
    require(recording.lines.size() >= 2U, "nacre draws the fold");
    const GeometryFacts inside = read_geometry_facts(*page.keys[0]);
    const GeometryFacts outside = read_geometry_facts(*page.keys[2]);
    require(inside.within == 1U && outside.within == 0U, "the keys in the well know it");
    require(geometry_fact_states(inside).contains(AnatomyState::within_well),
            "and the fact reaches the key's states for nacre's rule");
}

} // namespace

int main() {
    try {
        test_package_compiles_clean();
        test_full_solve_only_on_structure();
        test_geometry_renders();
    } catch (const std::exception& failure) {
        std::cerr << "FAIL: " << failure.what() << '\n';
        return 1;
    }
    if (failures != 0) {
        std::cerr << failures << " nacre geometry checks failed\n";
        return 1;
    }
    std::cout << "nacre geometry tests passed\n";
    return 0;
}
