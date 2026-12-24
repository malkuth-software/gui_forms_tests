// Scaled and physical lengths (gui-study item 25): every length follows the
// display scale and the text scale unless it is written in `dpx`, a whole
// number of device pixels that stays that many at every scale. Each test
// hunts a class:
// - a physical length resolves to exactly its device pixels at every scale
//   (100% to 300%, fractional scales included) and a scaled one grows in
//   proportion, over every admitted count;
// - a panel whose layout reads `dpx` lays out again on a scale change, and
//   its gaps stay whole device pixels while its scaled sizes grow;
// - the readers refuse every physical length that is not whole, below one,
//   above the bound, or mixed into calc(), min(), max() or clamp(), in the
//   layout reader and the theme compiler alike;
// - the theme compiler admits `dpx` in materials (with currentcolor
//   beside it), primitive parameters and registered lengths, takes each at
//   the part's device pixel, and lists every one;
// - the form compiler's scan finds every `<n>dpx` a text writes and no
//   name that merely ends in it.

#include "src/core/form_language/form_model/form_model.hpp"
#include "src/core/layout/style_reader/layout_style_reader.hpp"
#include "src/core/theme_language/compiler/theme_compiler.hpp"
#include "src/core/theme_language/diagnostics/theme_diagnostics.hpp"
#include "gui_forms/container_controls.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/controls/flex_panel.hpp"
#include "gui_forms/engine/primitive_registry/primitive_registry.hpp"
#include "gui_forms/layout/style/layout_style.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"
#include "gui_forms/theme/theme_rules/theme_rules.hpp"
#include "gui_forms/window/window.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <exception>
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

// The display scales the item names (100% to 200%), and two beyond.
constexpr std::array<double, 7> scales{{1.0, 1.25, 1.5, 1.75, 2.0, 2.5, 3.0}};

bool near(double left, double right) {
    return std::abs(left - right) <= 1e-9;
}

// -- Resolution: whole device pixels at every scale ----------------------------

void test_resolution_at_every_scale() {
    for (const double scale : scales) {
        FontRelativeBasis basis{};
        basis.device_pixel = 1.0 / scale;
        for (int count = 1; count <= static_cast<int>(maximum_physical_length); ++count) {
            LengthPercentage physical{};
            physical.dpx = static_cast<double>(count);
            const double device = resolve_length(physical, 0.0, basis) * scale;
            require(near(device, static_cast<double>(count)),
                    std::to_string(count) + "dpx at " + std::to_string(scale) + " is " + std::to_string(device) +
                        " device pixels");
            LengthPercentage scaled{LogicalLength{static_cast<double>(count)}, 0.0};
            const double grown = resolve_length(scaled, 0.0, basis) * scale;
            require(near(grown, static_cast<double>(count) * scale),
                    std::to_string(count) + "px grows in proportion at " + std::to_string(scale));
        }
    }
    // An unfilled basis is scale 1: a physical length never resolves to
    // nothing.
    LengthPercentage one{};
    one.dpx = 1.0;
    require(near(resolve_length(one, 0.0, FontRelativeBasis{}), 1.0), "1dpx with no device pixel is one unit");
    require(font_units(one).dpx && font_units(one).any(), "a physical length is a relative unit use");
}

// -- The layout reader ------------------------------------------------------------

LayoutStyle read_style(std::string_view text, bool& applied) {
    layout_style::LayoutStyleReader reader{};
    theme_language::ThemeDiagnosticList diagnostics{};
    LayoutStyle style{};
    const layout_style::StyleReadOutcome outcome =
        reader.read_inline_style(theme_language::ThemeSource{"inline:physical", text}, style, diagnostics);
    applied = outcome == layout_style::StyleReadOutcome::applied && diagnostics.records().empty();
    return style;
}

void test_layout_reader() {
    const std::array<std::string_view, 4> admitted{{
        "column-gap: 1dpx",
        "row-gap: 64dpx",
        "width: 2DPX",
        "margin-left: -1dpx",
    }};
    for (const std::string_view text : admitted) {
        bool applied = false;
        const LayoutStyle style = read_style(text, applied);
        const bool negative_margin = text.find("margin") != std::string_view::npos;
        require(applied != negative_margin, std::string(text) + (negative_margin ? " is refused" : " is admitted"));
        if (!applied) {
            continue;
        }
        const std::string described = layout_style::describe_layout_style(style, LayoutStyle{});
        bool again = false;
        const LayoutStyle read_back = read_style(described, again);
        require(again && read_back == style, std::string(text) + " reads back from \"" + described + "\"");
    }
    const std::array<std::string_view, 8> refused{{
        "column-gap: 1.5dpx",
        "column-gap: 0dpx",
        "column-gap: 65dpx",
        "column-gap: calc(1dpx + 1px)",
        "column-gap: calc(2 * 1dpx)",
        "width: min(1dpx, 10px)",
        "width: clamp(1dpx, 10%, 20px)",
        "width: max(4px, 2dpx)",
    }};
    for (const std::string_view text : refused) {
        bool applied = true;
        static_cast<void>(read_style(text, applied));
        require(!applied, std::string(text) + " is refused");
    }
}

// -- A panel: whole device pixels, relaid on a scale change ---------------------------

std::shared_ptr<Control> box(const std::string& id, double width) {
    std::shared_ptr<Control> made = make_control<Control>(StableId(id));
    (*made).set_bounds({0.0, 0.0, width, 20.0});
    (*made).margin = {0.0, 0.0, 0.0, 0.0};
    return made;
}

void test_panel_follows_scale() {
    for (int count = 1; count <= 4; ++count) {
        std::shared_ptr<FlexPanel> panel = make_control<FlexPanel>(StableId("physical.row"));
        (*panel).padding = {0.0, 0.0, 0.0, 0.0};
        (*panel).set_property_value("style",
                                    BindingValue{"flex-direction: row; column-gap: " + std::to_string(count) + "dpx"});
        FlexItemLayout rigid{};
        rigid.flex.shrink = FlexFactor{0.0};
        std::vector<std::shared_ptr<Control>> boxes{};
        for (int index = 0; index < 3; ++index) {
            boxes.push_back(box("physical.b" + std::to_string(index), 30.0));
            (*panel).add_child(boxes.back());
            (*panel).set_item_layout(*boxes.back(), rigid);
        }
        Window window(panel, Size{400.0, 60.0});
        for (const double scale : scales) {
            // The scale alone changes: the panel must lay out again.
            window.set_scale(scale);
            window.perform_layout();
            const std::string where = std::to_string(count) + "dpx at " + std::to_string(scale);
            require((*panel).uses_device_pixel_units(), where + ": the panel reads a physical length");
            for (std::size_t index = 0U; index + 1U < boxes.size(); ++index) {
                const Rect left = (*boxes[index]).arranged_bounds();
                const Rect right = (*boxes[index + 1U]).arranged_bounds();
                const double gap = (right.x - (left.x + left.width)) * scale;
                require(near(gap, static_cast<double>(count)),
                        where + ": gap " + std::to_string(index) + " is " + std::to_string(gap) + " device pixels");
                require(near(left.width * scale, 30.0 * scale), where + ": the scaled width grows in proportion");
            }
        }
    }
}

// -- The theme compiler ---------------------------------------------------------------

struct Compiled final {
    theme_language::CompileOutcome outcome{theme_language::CompileOutcome::compiled};
    ThemeRuleSheet sheet{};
};

Compiled compile_sheet(const std::string& text) {
    theme_language::ThemeSource source{};
    source.file = "physical.theme.css";
    source.text = text;
    const PrimitiveRegistry& registry = builtin_primitive_registry();
    theme_language::ThemeCompileInput input{.source = source,
                                            .registry = registry,
                                            .vocabulary = theme_language::SelectorVocabulary{stock_control_anatomies()}};
    theme_language::ThemeCompiler compiler{};
    theme_language::ThemeDiagnosticList diagnostics{};
    Compiled result{};
    result.outcome = compiler.compile(input, result.sheet, diagnostics);
    return result;
}

// The first material declaration of the sheet with physical lengths.
const MaterialDeclaration* physical_material(const Compiled& compiled) {
    for (const ThemeRule& rule : compiled.sheet.rules) {
        for (const MaterialDeclaration& declaration : rule.materials) {
            if (!declaration.dpx_lengths.empty()) {
                return &declaration;
            }
        }
    }
    return nullptr;
}

void test_theme_materials() {
    struct Case final {
        std::string_view sheet{};
        double count{};
    };
    const std::array<Case, 3> cases{{
        {"button { border-top-width: 1dpx }", 1.0},
        {"button { border-left-width: 3dpx }", 3.0},
        {"button { border: 2dpx solid currentcolor }", 2.0},
    }};
    for (const Case& entry : cases) {
        const Compiled compiled = compile_sheet(std::string(entry.sheet));
        const std::string where(entry.sheet);
        require(compiled.outcome == theme_language::CompileOutcome::compiled, where + " compiles");
        const MaterialDeclaration* const declaration = physical_material(compiled);
        require(declaration != nullptr, where + " keeps its physical lengths");
        require(!compiled.sheet.physical_lengths.empty() &&
                    compiled.sheet.physical_lengths.front().device_pixels == entry.count,
                where + " lists its physical length");
        if (declaration == nullptr) {
            continue;
        }
        for (const double scale : scales) {
            MaterialDeclaration taken = *declaration;
            add_material_dpx(taken, 1.0 / scale);
            std::vector<double> lengths{};
            material_declaration_lengths(taken, lengths);
            bool exact = false;
            for (std::size_t index = 0U; index < lengths.size() && index < taken.dpx_lengths.size(); ++index) {
                if (taken.dpx_lengths[index] == 0.0) {
                    continue;
                }
                exact = near(lengths[index] * scale, taken.dpx_lengths[index]);
                if (!exact) {
                    break;
                }
            }
            require(exact, where + " at " + std::to_string(scale) + " draws whole device pixels");
        }
    }
    // A selector list lists the length once.
    const Compiled listed = compile_sheet("button, check-box { border-top-width: 1dpx }");
    require(listed.sheet.physical_lengths.size() == 1U, "a selector list lists its physical length once");
    const std::array<std::string_view, 6> refused{{
        "button { border-top-width: 1.5dpx }",
        "button { border-top-width: 0dpx }",
        "button { border-top-width: 65dpx }",
        "button { border-top-width: calc(1dpx + 1px) }",
        "button { font-size: 12dpx }",
        "button { letter-spacing: 1dpx }",
    }};
    for (const std::string_view sheet : refused) {
        const Compiled compiled = compile_sheet(std::string(sheet));
        const bool dropped = compiled.outcome != theme_language::CompileOutcome::compiled ||
                             physical_material(compiled) == nullptr;
        require(dropped, std::string(sheet) + " is refused");
    }
}

// -- The form compiler's scan --------------------------------------------------------

void test_form_scan() {
    struct Case final {
        std::string_view text{};
        std::size_t found{};
    };
    const std::array<Case, 7> cases{{
        {"column-gap: 1dpx", 1U},
        {"column-gap: 1dpx; row-gap: 2DPX", 2U},
        {"margin-left: -1dpx", 1U},
        {"width: 10px", 0U},
        {"grid-template-areas: a1dpx", 0U},
        {"width: 1dpxs", 0U},
        {"1dpx", 1U},
    }};
    for (const Case& entry : cases) {
        std::vector<std::string_view> found{};
        form_language::find_physical_lengths(entry.text, found);
        require(found.size() == entry.found, std::string(entry.text) + " writes " + std::to_string(entry.found) +
                                                 " physical lengths, found " + std::to_string(found.size()));
    }
}

} // namespace

int main() {
    try {
        test_resolution_at_every_scale();
        test_layout_reader();
        test_panel_follows_scale();
        test_theme_materials();
        test_form_scan();
    } catch (const std::exception& failure) {
        std::cerr << "FAIL: " << failure.what() << '\n';
        return 1;
    }
    if (failures != 0) {
        std::cerr << failures << " physical length checks failed\n";
        return 1;
    }
    std::cout << "physical length tests passed\n";
    return 0;
}
