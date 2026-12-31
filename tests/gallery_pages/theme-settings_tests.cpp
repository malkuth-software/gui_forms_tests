#include "page_tests.hpp"
#include "gui_forms/host/compositor/window_backdrop.hpp"
#include "gui_forms/theme/gui_forms_theme/gui_forms_theme.hpp"
#include "gui_forms/controls/combo_box.hpp"
#include "gui_forms/controls/check_box.hpp"
#include "gui_forms/controls/color_value_editor.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/controls/list_box.hpp"
#include "gui_forms/controls/radio_button.hpp"
#include "gui_forms/theme/familiar_themes/familiar_themes.hpp"
#include "gui_forms/semantics/guidelines/window_guidelines.hpp"

#include <algorithm>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace gallery_pages_tests {

// The row of the list that offers `id`.
std::size_t row_of(std::span<const std::string> offered, std::string_view id) {
    for (std::size_t index = 0U; index < offered.size(); ++index) {
        if (offered[index] == id) {
            return index;
        }
    }
    const std::string missing = "the list offers " + std::string(id);
    require(false, missing.c_str());
    return offered.size();
}

// Startup staging installs a theme after the shell has been built.
// Restore must return the input picker and the visible theme together.
void test_restore_staged_theme() {
    const std::unique_ptr<Window> owned = gallery::make_gallery(gallery::GalleryProgram::controls);
    Window& window = *owned;
    const Color original = Color::rgba(50U, 108U, 180U);
    const PerceptualThemeBuild staged =
        build_gui_theme({.accent = original, .follows_host = false, .mode = GuiThemeMode::color});
    (*window.resources()).set_theme(staged.build.theme);
    select_page(window, "theme-settings");
    const std::shared_ptr<ComboBox> presets = std::dynamic_pointer_cast<ComboBox>(window.find("gallery.command.accent"));
    const std::shared_ptr<ColorValueEditor> colour =
        std::dynamic_pointer_cast<ColorValueEditor>(window.find("gallery.command.colour"));
    require(presets && colour && (*colour).value.read() == original, "the staged accent is offered");
    (*presets).selected_index = stxlib::Optional<std::size_t>::of(5U);
    require((*colour).value.read() != original, "the preset changed the original hint");
    window.perform_layout();
    click(window, window.find("gallery.theme-settings.restore"));
    require(window.theme().id() == "gui-theme" && (*presets).selected_text() == "Theme colour" &&
                (*colour).value.read() == original,
            "Restore synchronizes the original theme, preset and swatch");
}

// A theme change must not shrink targets in forced colours. Use the
// same checks as the Gallery-wide audit, including the navigation list.
void test_concentration_targets(Window& window, ComboBox& appearance, ComboBox& schemes) {
    std::vector<WindowGuidelineFinding> findings{};
    for (const std::size_t treatment : {1U, 0U}) {
        appearance.selected_index = stxlib::Optional<std::size_t>::of(treatment);
        for (std::size_t scheme = 0U; scheme < 3U; ++scheme) {
            schemes.selected_index = stxlib::Optional<std::size_t>::of(scheme);
            for (const std::string_view page : {"theme-settings", "text-and-input", "collections-and-overlays",
                                                "checked-collections", "commands-and-menus", "values-and-spinners",
                                                "dates-and-calendar"}) {
                select_page(window, page);
                window.perform_layout();
                const SemanticSnapshot snapshot = window.semantic_snapshot();
                findings.clear();
                check_target_sizes(snapshot, findings);
                check_touch_target_sizes(snapshot, findings);
                check_named_actions(snapshot, findings);
                if (!findings.empty()) {
                    const std::string failure = std::string(page) + " " + window_guideline_finding_text(findings.front());
                    require(false, failure.c_str());
                }
            }
        }
    }
    schemes.selected_index = stxlib::Optional<std::size_t>::of(0U);
}

// The realized row of `rows` at item index `index`.
const ListBox::Item& row_at(const std::vector<ListBox::Item>& rows, std::size_t index) {
    for (const ListBox::Item& row : rows) {
        if (row.index == index) return row;
    }
    throw std::runtime_error("the list shows the row at index " + std::to_string(index));
}

const ListBox::Item& row_at(const std::vector<ListBox::Item>&& rows, std::size_t index) = delete;

// In each treatment the chosen row keeps its selection while another row
// alone carries the pointer, and leaving the list clears only the pointer.
void test_row_states_over_treatments(Window& window, ComboBox& appearance, ListBox& list) {
    constexpr std::size_t chosen = 3U;
    constexpr std::size_t under_pointer = 5U;
    list.select_index(chosen);
    for (const std::size_t treatment : {0U, 1U}) {
        appearance.selected_index = stxlib::Optional<std::size_t>::of(treatment);
        window.perform_layout();
        const Rect bounds = list.absolute_bounds();
        const std::vector<ListBox::Item> rows = list.realized_items();
        const Rect target = list.rectangle_to_window(row_at(rows, under_pointer).parts.row.bounds);
        const Point inside{target.x + 8.0, target.y + target.height * 0.5};
        static_cast<void>(window.dispatch_pointer({PointerAction::move, PointerButton::none, inside}));
        const std::vector<ListBox::Item> under = list.realized_items();
        const ListBox::Item& selected = row_at(under, chosen);
        const ListBox::Item& hot = row_at(under, under_pointer);
        require(selected.states.selected && hot.states.hot &&
                    selected.parts.label.drawn_state_set().contains(AnatomyState::selected) &&
                    selected.parts.row.drawn_state_set().contains(AnatomyState::selected) &&
                    !selected.parts.row.drawn_state_set().contains(AnatomyState::hot) &&
                    !hot.parts.row.drawn_state_set().contains(AnatomyState::selected) &&
                    hot.parts.row.drawn_state_set().contains(AnatomyState::hot),
                "the chosen row keeps its selection while the row under the pointer alone is hot");
        const Point outside{bounds.right() + 2.0, bounds.y + 1.0};
        static_cast<void>(window.dispatch_pointer({PointerAction::move, PointerButton::none, outside}));
        const std::vector<ListBox::Item> left_list = list.realized_items();
        const ListBox::Item& still_selected = row_at(left_list, chosen);
        require(still_selected.states.selected && !row_at(left_list, under_pointer).states.hot &&
                    still_selected.parts.row.drawn_state_set().contains(AnatomyState::selected),
                "leaving clears the candidate and retains the same choice");
    }
    appearance.selected_index = stxlib::Optional<std::size_t>::of(0U);
}

// Exercise the same controls a user sees, including theme changes
// while a selection and edited channel value are live.
void test_concentrations(Window& window) {
    test_restore_staged_theme();
    // The window itself owns the gaps between transparent controls.
    // Its first damage after each switch must include those gaps.
    {
        const std::unique_ptr<Window> other = gallery::make_gallery(gallery::GalleryProgram::controls);
        Window& staged = *other;
        const PerceptualThemeBuild build = build_gui_theme({});
        (*staged.resources()).set_theme(build.build.theme);
        select_page(staged, "theme-settings");
        const Size size = staged.client_size();
        const Rect client{0.0, 0.0, size.width, size.height};
        CountingPainter painter;
        staged.perform_layout();
        static_cast<void>(staged.take_damage());
        static_cast<void>(staged.paint(painter, client));
        for (const std::string_view id : {"gallery.theme-settings.scheme.dark", "gallery.theme-settings.scheme.light"}) {
            click(staged, staged.find(id));
            staged.perform_layout();
            const DamageRegion damage = staged.take_damage();
            require(damage.rectangle_count() == 1U && damage.bounds() == client,
                    "the first scheme repaint includes the window between controls");
            static_cast<void>(staged.paint(painter, damage.rectangles()));
        }
    }

    const std::shared_ptr<ComboBox> themes =
        std::dynamic_pointer_cast<ComboBox>(window.find("gallery.command.theme"));
    const std::shared_ptr<ComboBox> accents =
        std::dynamic_pointer_cast<ComboBox>(window.find("gallery.command.accent"));
    require(themes && accents, "the command strip carries the theme and accent selectors");
    const std::span<const std::string> offered = unchecked_view((*themes).items.read());
    const std::size_t merged = row_of(offered, "GUI.Theme");
    const std::shared_ptr<ComboBox> appearance =
        std::dynamic_pointer_cast<ComboBox>(window.find("gallery.command.appearance"));
    require(appearance && offered.size() == built_in_themes().size() && merged < offered.size() &&
                (*appearance).items.read().size() == 2U,
            "the two appearances are choices inside the merged theme");
    select_page(window, "collections-and-overlays");
    (*themes).selected_index = stxlib::Optional<std::size_t>::of(merged);
    window.perform_layout();
    require(window.theme().id() == "gallery" && window.theme().definition().accent_seeding.derivation == ThemeAccentDerivation::gui_theme,
            "the Gallery keeps its content sheet on GUI.Theme");
    require(!(*accents).effectively_visible() && !(*accents).effectively_enabled(),
            "Depth has no accent choice");
    // A list and its choice, which every switch below must leave alone.
    const std::shared_ptr<ListBox> places =
        std::dynamic_pointer_cast<ListBox>(window.find("gallery.collections.single.list"));
    require(places != nullptr, "the page has its single-selection list");
    const stxlib::Optional<std::size_t> choice = stxlib::Optional<std::size_t>::of(4U);
    (*places).select_index(4U);
    window.perform_layout();
    const Rect original_places = (*places).absolute_bounds();
    (*appearance).selected_index = stxlib::Optional<std::size_t>::of(1U);
    (*accents).selected_index = stxlib::Optional<std::size_t>::of(5U);
    window.perform_layout();
    require(window.theme().id() == "gallery" && (*places).selected_index() == choice,
            "Color and a manual accent preserve the selection");
    require(window.theme().definition().accent_seeding.mode == GuiThemeMode::color &&
                !window.theme().definition().accent_seeding.follows_host,
            "Color with a manual accent ignores further host changes");
    const Rect switched_places = (*places).absolute_bounds();
    if (switched_places != original_places) {
        const std::string details = "the list should stay in place across treatments, original " +
            std::to_string(original_places.x) + ", " + std::to_string(original_places.y) + " to " +
            std::to_string(switched_places.x) + ", " + std::to_string(switched_places.y);
        require(false, details.c_str());
    }
    const std::shared_ptr<ComboBox> schemes = std::dynamic_pointer_cast<ComboBox>(window.find("gallery.command.scheme"));
    const std::shared_ptr<ColorValueEditor> colour =
        std::dynamic_pointer_cast<ColorValueEditor>(window.find("gallery.command.colour"));
    require(schemes && colour && (*colour).effectively_visible(), "the strip offers presentation and a custom swatch");
    (*accents).dropped_down = true;
    window.perform_layout();
    require(window.perform_semantic_action("gallery.command.accent.overlay.list.item.13", SemanticAction::press),
            "Custom commits from the open accent list");
    require(!(*accents).dropped_down.read() && (*colour).picker_open(),
            "the list yields its focus scope before the picker opens");
    (*colour).close_picker();
    require(window.focus_scope_depth() == 0U, "closing the picker releases its focus scope");
    (*schemes).selected_index = stxlib::Optional<std::size_t>::of(1U);
    require(window.presentation_settings().colour_scheme == ColourScheme::dark, "dark reaches the window");
    (*schemes).selected_index = stxlib::Optional<std::size_t>::of(2U);
    require(window.presentation_settings().high_contrast, "forced colours reach the window");
    (*schemes).selected_index = stxlib::Optional<std::size_t>::of(0U);
    require(!window.presentation_settings().high_contrast &&
                window.presentation_settings().colour_scheme == ColourScheme::light,
            "light clears forced colours");
    window.perform_layout();
    const std::shared_ptr<TextBox> editor = (*colour).editor();
    require(editor && window.request_focus(editor), "the swatch field takes focus");
    (*editor).text = "#d14475";
    require(window.dispatch_key({KeyAction::down, PhysicalKey::enter}), "Enter commits the custom colour");
    static_cast<void>(window.dispatch_key({KeyAction::up, PhysicalKey::enter}));
    require((*accents).selected_text() == "Custom", "the swatch and preset agree");
    const std::string current_page(gallery::selected_gallery_page(window));
    (*accents).selected_index = stxlib::Optional<std::size_t>::of(1U);
    require(window.theme().definition().accent_seeding.follows_host, "system tracking is opt-in");
    const SystemColourHints original_hints = (*window.resources()).system_colour_hints();
    SystemColourHints hints = original_hints;
    hints.accent.set(Color::rgba(49U, 133U, 84U));
    CompositorState host{};
    host.generation = CompositorGeneration{1U};
    host.system_colours = hints;
    window.set_compositor_state(host, true);
    const stxlib::Optional<ThemeRoleColours> family_colour = window.theme().application_role("accent-family", {});
    require(window.theme().id() == "gallery" && family_colour.present() &&
                (*family_colour.value()).foreground == *hints.accent.value() &&
                window.theme().application_role("enamel-ink", {}).present(),
            "the host change keeps application content above the new colour");
    host.system_colours = original_hints;
    host.generation = CompositorGeneration{2U};
    window.set_compositor_state(host, true);
    (*accents).selected_index = stxlib::Optional<std::size_t>::of(5U);
    require(gallery::selected_gallery_page(window) == current_page && (*places).selected_index() == choice,
            "a window override keeps the page and its selection");
    require((*appearance).selected_text() == "Color", "the window keeps its interaction treatment");
    (*appearance).selected_index = stxlib::Optional<std::size_t>::of(0U);
    window.perform_layout();
    require((*places).selected_index() == choice, "Depth keeps the selection");
    require(!(*accents).effectively_visible() && !(*colour).effectively_visible() &&
                !window.theme().definition().accent_seeding.follows_host,
            "Depth suppresses both accent inputs and system tracking");
    (*appearance).selected_index = stxlib::Optional<std::size_t>::of(1U);
    require((*accents).selected_text() == "Rose" && (*accents).effectively_visible(),
            "Color recalls its last accent after Depth");
    (*appearance).selected_index = stxlib::Optional<std::size_t>::of(0U);
    test_row_states_over_treatments(window, *appearance, *places);
    test_concentration_targets(window, *appearance, *schemes);
    (*themes).selected_index = stxlib::Optional<std::size_t>::of(merged);
    select_page(window, "perceptual-depth");
    window.perform_layout();
    const std::shared_ptr<Label> first = std::dynamic_pointer_cast<Label>(window.find("gallery.depth.accent.first.name"));
    const std::shared_ptr<Label> family = std::dynamic_pointer_cast<Label>(window.find("gallery.depth.accent.family.value"));
    const std::shared_ptr<Label> middle = std::dynamic_pointer_cast<Label>(window.find("gallery.depth.accent.third.value"));
    require(first && family && middle && (*first).effectively_visible() && (*first).text.read() == "Gold face",
            "Depth exposes the fixed command palette");
    (*appearance).selected_index = stxlib::Optional<std::size_t>::of(1U);
    window.perform_layout();
    require((*first).text.read() == "Mark", "Color exposes the calibrated mark");
    const std::shared_ptr<Label> rail = std::dynamic_pointer_cast<Label>(window.find("gallery.depth.accent.second.value"));
    require(rail != nullptr, "the command rail has a colour reading");
    const std::string rail_before((*rail).text.read());
    const std::string before((*middle).text.read());
    (*accents).selected_index = stxlib::Optional<std::size_t>::of(2U);
    window.perform_layout();
    require((*family).text.read().find("#326cb4") != std::string::npos &&
                rail_before != (*rail).text.read() && before == (*middle).text.read(),
            "the preset updates the sample and command rail while leaving the work area neutral");
    (*appearance).selected_index = stxlib::Optional<std::size_t>::of(0U);
    window.perform_layout();
    require((*first).text.read() == "Gold face" && (*rail).text.read().find("#93add0") != std::string::npos,
            "Depth restores its fixed rail after a manual colour");
    const std::shared_ptr<const Theme> saved = (*window.resources()).program_theme_ptr();
    (*window.resources()).set_theme(gui_forms_theme());
    window.perform_layout();
    require(!(*first).effectively_visible(), "the chart hides when a theme supplies no roles");
    (*window.resources()).set_theme(saved);
}

// The theme-settings page applies its choices to the running Gallery: a
// theme for every window, for this window alone (the window's override,
// leaving the resources' theme), or for the preview (a control override);
// dark is offered only for a theme with a dark variant; the scheme radios
// write this window's presentation overrides; Restore returns everything.
void test_theme_settings(gui_forms::Window& window) {
    select_page(window, "theme-settings");
    const std::shared_ptr<ListBox> themes =
        std::dynamic_pointer_cast<ListBox>(window.find("gallery.theme-settings.themes"));
    const std::shared_ptr<RadioButton> light =
        std::dynamic_pointer_cast<RadioButton>(window.find("gallery.theme-settings.scheme.light"));
    const std::shared_ptr<RadioButton> dark =
        std::dynamic_pointer_cast<RadioButton>(window.find("gallery.theme-settings.scheme.dark"));
    const Control::Ptr high_contrast = window.find("gallery.theme-settings.scheme.high-contrast");
    const Control::Ptr this_window = window.find("gallery.theme-settings.scope.this-window");
    const Control::Ptr preview_scope = window.find("gallery.theme-settings.scope.preview");
    const Control::Ptr preview = window.find("gallery.theme-settings.preview");
    const Control::Ptr restore = window.find("gallery.theme-settings.restore");
    require(themes && light && dark && high_contrast && this_window && preview_scope && preview && restore,
            "the theme-settings page publishes its choices by stable id");
    const std::span<const std::string> offered = gui_forms::unchecked_view((*themes).items.read());
    const std::span<const BuiltInTheme> registry = built_in_themes();
    require(offered.size() == registry.size(), "the settings list offers every current theme");
    for (std::size_t index = 0U; index < registry.size(); ++index) {
        require(offered[index] == registry[index].title && row_of(offered, registry[index].title) == index,
                "the settings list contains each current title once, in the registry's order");
    }
    const std::string original((*window.resources()).program_theme().id());
    const std::shared_ptr<CheckBox> outline =
        std::dynamic_pointer_cast<CheckBox>(window.find("gallery.theme-settings.show-diagnostics"));
    const std::shared_ptr<CheckBox> mirror =
        std::dynamic_pointer_cast<CheckBox>(window.find("gallery.diagnostics.outlines"));
    require(outline && mirror && !(*outline).checked.read(), "layout outlines start off");
    const Rect theme_bounds = (*themes).absolute_bounds();
    (*outline).checked = true;
    window.perform_layout();
    require(window.presentation_settings().show_diagnostics.value_or(false) && (*mirror).checked.read() &&
                (*themes).absolute_bounds() == theme_bounds,
            "outlines are a paint mask shared with Diagnostics");
    (*mirror).checked = false;
    window.perform_layout();
    require(!(*outline).checked.read(), "both outline switches follow the same window");

    // A theme without a seed applies as the registry builds it, and offers
    // no treatment to choose.
    const std::size_t classic = row_of(offered, "Classic");
    require(classic < offered.size(), "Classic is a current theme");
    (*themes).select_index(classic);
    const std::shared_ptr<ComboBox> treatment =
        std::dynamic_pointer_cast<ComboBox>(window.find("gallery.theme-settings.appearance"));
    require((*window.resources()).program_theme().id() == "classic" && window.theme().id() == "classic",
            "Classic applies to all windows sharing these resources");
    require(treatment && !(*treatment).enabled.read(), "Classic has no treatment to choose");

    // Every window follows the chosen stock theme.
    (*themes).select_index(row_of(offered, "GUI.Theme"));
    require(window.theme().id() == "gallery" && (*window.resources()).program_theme().id() == "gallery",
            "GUI.Theme applies to all windows sharing these resources");
    require((*dark).effectively_enabled(), "the merged theme has a dark scheme");
    click(window, dark);
    const PresentationOverrides* overrides = window.presentation_overrides();
    require(overrides != nullptr &&
                (*overrides).colour_scheme == stxlib::Optional<ColourScheme>::of(ColourScheme::dark),
            "the dark radio writes this window's colour-scheme override");
    click(window, light);
    overrides = window.presentation_overrides();
    require(overrides != nullptr && (*overrides).colour_scheme == stxlib::Optional<ColourScheme>::of(ColourScheme::light),
            "the light radio writes the light override");

    click(window, this_window);
    const std::shared_ptr<ComboBox> choice =
        std::dynamic_pointer_cast<ComboBox>(window.find("gallery.theme-settings.appearance"));
    require(choice && (*choice).enabled.read(), "the window can choose a treatment");
    (*choice).selected_index = stxlib::Optional<std::size_t>::of(1U);
    require(window.theme().definition().accent_seeding.mode == GuiThemeMode::color &&
                (*window.resources()).program_theme().definition().accent_seeding.mode == GuiThemeMode::depth,
            "a window's Color override leaves shared resources on Depth");
    click(window, preview_scope);
    (*choice).selected_index = stxlib::Optional<std::size_t>::of(0U);
    const std::shared_ptr<const Theme> preview_theme = (*preview).theme_override();
    require(preview_theme && (*preview_theme).id() == "gallery" &&
                (*preview_theme).definition().accent_seeding.mode == GuiThemeMode::depth,
            "the preview alone shows Depth");
    require(window.theme().definition().accent_seeding.mode == GuiThemeMode::color, "the window keeps its override");

    click(window, high_contrast);
    overrides = window.presentation_overrides();
    require(overrides != nullptr && (*overrides).high_contrast == stxlib::Optional<bool>::of(true),
            "the high-contrast radio writes the window's high-contrast override");

    // Restore: the Gallery's own theme everywhere, no override left.
    click(window, restore);
    require((*window.resources()).program_theme().id() == original && window.theme().id() == original,
            "Restore returns every window to the theme the Gallery started with");
    require(!(*preview).theme_override(), "Restore clears the preview's override");
    overrides = window.presentation_overrides();
    require(overrides == nullptr || ((*overrides).colour_scheme.absent() && (*overrides).high_contrast.absent()),
            "Restore clears the scheme overrides the page set");
    require((*light).checked.read(), "Restore checks Light again");
}

} // namespace gallery_pages_tests
