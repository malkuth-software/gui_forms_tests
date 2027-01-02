// Theme bakes (opt-in FIXED_THEME and compiled inline styles, owner ruling
// 2026-12-25): a theme compiled at build time is written as a bake and
// loaded with no theme language, so a bake that drops or changes any field
// of a theme's definition shows a different theme with no error. These tests
// hunt that class over every built-in theme and both GUI.Theme modes, not a
// single field:
//   - every built-in theme, written and read back, equals the definition it
//     was written from (ThemeDefinition's operator==), and a theme made from
//     the bake equals the theme made from the definition;
//   - the negative control: for fields sampled across the whole walk, a
//     writer that writes that one field as its default (write_theme_bake's
//     default_field) makes a bake that reads back unequal, so the equality
//     above would see a field the encoder lost;
//   - an inline style's rule sheet survives the same trip, and
//     Control::set_inline_style(CompiledInlineStyle) applies the same rules
//     as the text does;
//   - a bake from another engine version, a truncated bake and a bake of the
//     other kind are refused, never read as a theme.

#include "src/core/engine/theme_compiler/theme_compiler_seam.hpp"
#include "src/core/theme/theme_bake/theme_bake.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/engine/theme_rules/theme_rules.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/theme/compiled_inline_style/compiled_inline_style.hpp"
#include "gui_forms/theme/familiar_themes/familiar_themes.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"
#include "gui_forms/theme/theme/theme.hpp"
#include "gui_forms/theme/types/theme_types.hpp"
#include <cstddef>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using gui_forms::ThemeDefinition;
using gui_forms::detail::ThemeBakeWrite;

int failures = 0;

void require(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

// The theme bakes carry: GUI.Theme in each mode as theme_check --bake makes
// it, and every other built-in theme as it is.
struct BakeSubject final {
    std::string name{};
    std::shared_ptr<const gui_forms::Theme> theme{};
};

std::vector<BakeSubject> subjects() {
    std::vector<BakeSubject> made{};
    for (const gui_forms::GuiThemeMode mode : {gui_forms::GuiThemeMode::depth, gui_forms::GuiThemeMode::color}) {
        gui_forms::GuiThemeSeed seed{};
        seed.follows_host = false;
        seed.mode = mode;
        made.push_back(BakeSubject{gui_forms::detail::built_in_theme_bake_key("gui-theme", mode),
                                   gui_forms::build_gui_theme(seed).build.theme});
    }
    for (const gui_forms::BuiltInTheme& entry : gui_forms::built_in_themes()) {
        if (entry.id == "gui-theme") {
            continue;
        }
        made.push_back(BakeSubject{std::string(entry.id), gui_forms::built_in_theme(entry.id)});
    }
    return made;
}

ThemeDefinition bakeable(const gui_forms::Theme& theme) {
    ThemeDefinition definition = theme.definition();
    definition.accent_seeding.follows_host = false;
    return definition;
}

void test_every_theme_survives_its_bake() {
    for (const BakeSubject& subject : subjects()) {
        require(subject.theme != nullptr, subject.name + ": builds");
        if (subject.theme == nullptr) {
            continue;
        }
        const ThemeDefinition definition = bakeable(*subject.theme);
        const ThemeBakeWrite written = gui_forms::detail::write_theme_bake(definition);
        // A theme that cannot be baked (an application font family, a
        // program's primitives) is refused by name, never written short.
        if (!written.refusal.empty()) {
            std::cout << subject.name << ": not bakeable: " << written.refusal << '\n';
            continue;
        }
        require(written.fields > 0U, subject.name + ": the walk wrote fields");
        ThemeDefinition read{};
        require(gui_forms::detail::read_theme_bake(written.bytes, read), subject.name + ": its bake reads");
        require(read == definition, subject.name + ": its bake reads back as the definition written");
        // The theme made from the bake equals the theme made from the
        // definition: validation re-derives the same records from both.
        const std::shared_ptr<const gui_forms::Theme> from_bake = gui_forms::Theme::create(read);
        const std::shared_ptr<const gui_forms::Theme> from_definition = gui_forms::Theme::create(definition);
        require((*from_bake).definition() == (*from_definition).definition(),
                subject.name + ": the theme made from the bake is the theme made from the definition");
    }
}

// The negative control: the equality above would see any one field the
// writer lost. Sampled across the walk (every field of the smaller themes,
// a spread of the larger), a field already at its default writes the same
// bytes and proves nothing, so it is skipped. So is a field the value's
// equality leaves out by design (the writer marks it: a rule's provenance,
// an entry past a bounded array's live count), which reads back equal.
void test_a_dropped_field_is_seen() {
    for (const BakeSubject& subject : subjects()) {
        if (subject.theme == nullptr) {
            continue;
        }
        const ThemeDefinition definition = bakeable(*subject.theme);
        const ThemeBakeWrite whole = gui_forms::detail::write_theme_bake(definition);
        if (!whole.refusal.empty() || whole.fields == 0U) {
            continue;
        }
        constexpr std::size_t samples = 257U;
        const std::size_t step = whole.fields <= samples ? 1U : whole.fields / samples;
        std::size_t seen = 0U;
        for (std::size_t field = 0U; field < whole.fields; field += step) {
            const ThemeBakeWrite dropped = gui_forms::detail::write_theme_bake(definition, field);
            if (dropped.bytes == whole.bytes || dropped.dropped_uncompared) {
                continue;
            }
            ++seen;
            ThemeDefinition read{};
            const bool reads = gui_forms::detail::read_theme_bake(dropped.bytes, read);
            require(!reads || !(read == definition),
                    subject.name + ": a bake dropping field " + std::to_string(field) + " reads back unequal");
        }
        require(seen > 0U, subject.name + ": the negative control changed at least one field");
    }
}

void test_foreign_bakes_are_refused() {
    gui_forms::GuiThemeSeed seed{};
    seed.follows_host = false;
    const ThemeDefinition definition = bakeable(*gui_forms::build_gui_theme(seed).build.theme);
    const ThemeBakeWrite written = gui_forms::detail::write_theme_bake(definition);
    require(written.refusal.empty() && written.bytes.size() > 8U, "GUI.Theme bakes");
    ThemeDefinition read{};
    // Truncated anywhere.
    for (std::size_t length = 0U; length < written.bytes.size(); length += 1U + written.bytes.size() / 61U) {
        const std::span<const std::byte> part(written.bytes.data(), length);
        require(!gui_forms::detail::read_theme_bake(part, read),
                "a bake cut at " + std::to_string(length) + " bytes is refused");
    }
    // Another engine version: the header's minor version (after the magic,
    // the kind and the encoding version) changed.
    std::vector<std::byte> other = written.bytes;
    other[7] = static_cast<std::byte>(static_cast<unsigned>(other[7]) + 1U);
    require(!gui_forms::detail::read_theme_bake(other, read), "a bake for another engine version is refused");
    // The other kind.
    gui_forms::ThemeRuleSheet sheet{};
    require(!gui_forms::detail::read_rule_sheet_bake(written.bytes, sheet), "a theme bake is no rule sheet bake");
    // Trailing bytes.
    std::vector<std::byte> longer = written.bytes;
    longer.push_back(std::byte{0});
    require(!gui_forms::detail::read_theme_bake(longer, read), "a bake with bytes after it is refused");
}

// An inline style compiled at build time (theme_check --inline-style) and
// applied with no compiler holds the rules the text compiles to.
void test_inline_style_survives_its_bake() {
    constexpr std::string_view styles[] = {
        "::part(well) { background: #ffffff; border: 1px solid #D1D3DA; border-radius: 8px; }\n"
        ":focus::part(well) { border-color: #0F6CBD; box-shadow: 0 0 0 3px rgba(15,108,189,.18); }\n",
        "--field-edge: #c00; ::part(well) { border: 1px solid var(--field-edge); }\n",
    };
    const std::shared_ptr<const gui_forms::Theme> theme = gui_forms::default_theme();
    const gui_forms::ControlAnatomy* anatomy = nullptr;
    for (const gui_forms::ControlAnatomy& candidate : gui_forms::stock_control_anatomies()) {
        if (candidate.control_id == "text_box") {
            anatomy = &candidate;
        }
    }
    require(anatomy != nullptr, "the text box's anatomy");
    if (anatomy == nullptr) {
        return;
    }
    for (const std::string_view text : styles) {
        std::vector<gui_forms::ThemeCompileDiagnostic> diagnostics{};
        gui_forms::ThemeRuleSheet sheet{};
        bool bound = false;
        require(gui_forms::detail::compile_inline_style_sheet(text, *anatomy, "field", "inline:field", *theme,
                                                              diagnostics, sheet, bound),
                "the style compiles");
        const ThemeBakeWrite written = gui_forms::detail::write_rule_sheet_bake(sheet);
        require(written.refusal.empty(), "the style's sheet bakes");
        gui_forms::ThemeRuleSheet read{};
        require(gui_forms::detail::read_rule_sheet_bake(written.bytes, read) && read == sheet,
                "the style's sheet reads back as written");
        std::vector<unsigned char> storage(written.bytes.size());
        for (std::size_t index = 0U; index < storage.size(); ++index) {
            storage[index] = static_cast<unsigned char>(written.bytes[index]);
        }
        const gui_forms::CompiledInlineStyle compiled{text, storage, bound};
        const std::shared_ptr<gui_forms::TextBox> from_text =
            gui_forms::make_control<gui_forms::TextBox>(gui_forms::StableId("field"));
        const std::shared_ptr<gui_forms::TextBox> from_bake =
            gui_forms::make_control<gui_forms::TextBox>(gui_forms::StableId("field"));
        require((*from_text).set_inline_style(text).succeeded(), "the text applies");
        require((*from_bake).set_inline_style(compiled).succeeded(), "the bake applies");
        require((*from_bake).inline_style() == text, "the bake reports the style's text");
        // The sheets are equal (above) and both lower through
        // CompiledThemeRules::compile_inline; what the lowering reports
        // agrees.
        const gui_forms::CompiledThemeRules* const text_rules = (*from_text).inline_style_rules();
        const gui_forms::CompiledThemeRules* const bake_rules = (*from_bake).inline_style_rules();
        require(text_rules != nullptr && bake_rules != nullptr, "both hold rules");
        if (text_rules != nullptr && bake_rules != nullptr) {
            require((*text_rules).inline_style() && (*bake_rules).inline_style(), "both are inline rules");
            require((*text_rules).read_name_count() == (*bake_rules).read_name_count() &&
                        (*text_rules).ancestor_rule_count() == (*bake_rules).ancestor_rule_count() &&
                        (*text_rules).theme_serial() == (*bake_rules).theme_serial(),
                    "the bake's rules are lowered as the text's");
        }
    }
}

} // namespace

int main() {
    test_every_theme_survives_its_bake();
    test_a_dropped_field_is_seen();
    test_foreign_bakes_are_refused();
    test_inline_style_survives_its_bake();
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "theme bake tests passed\n";
    return 0;
}
