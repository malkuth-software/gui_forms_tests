#include "page_tests.hpp"
#include "gui_forms/host/compositor/window_backdrop.hpp"
#include "gui_forms/theme/gui_forms_theme/gui_forms_theme.hpp"
#include "gui_forms/controls/combo_box.hpp"
#include "gui_forms/controls/check_box.hpp"
#include "gui_forms/controls/color_value_editor.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/numeric_up_down.hpp"
#include "gui_forms/controls/picture_box.hpp"
#include "gui_forms/controls/progress_bar.hpp"
#include "gui_forms/controls/ribbon.hpp"
#include "gui_forms/controls/track_bar.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/controls/list_box.hpp"
#include "gui_forms/controls/radio_button.hpp"
#include "gui_forms/theme/familiar_themes/familiar_themes.hpp"
#include "gui_forms/semantics/guidelines/window_guidelines.hpp"

#include <algorithm>
#include <span>
#include <string_view>
#include <string>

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
    const std::unique_ptr<Window> owned = gallery::make_gallery();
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
            for (const std::string_view page : {"snapshot-studio", "playback-desk", "print-workshop",
                                                "open-file", "mail-desk", "picture-properties", "editor-preferences"}) {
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

void test_open_file(Window& window) {
    select_page(window, "open-file");
    const std::shared_ptr<ListView> files = std::dynamic_pointer_cast<ListView>(window.find("gallery.open.files"));
    const std::shared_ptr<ComboBox> place = std::dynamic_pointer_cast<ComboBox>(window.find("gallery.open.path"));
    const std::shared_ptr<ComboBox> type = std::dynamic_pointer_cast<ComboBox>(window.find("gallery.open.kind"));
    const std::shared_ptr<TextBox> search = std::dynamic_pointer_cast<TextBox>(window.find("gallery.open.search"));
    const std::shared_ptr<TextBox> name = std::dynamic_pointer_cast<TextBox>(window.find("gallery.open.filename"));
    const Control::Ptr accept = window.find("gallery.open.accept");
    require(files && place && type && search && name && accept, "the sample library has its browser and editor");
    require((*files).item_count() == 15U && (*name).text.read() == "North Shore.png", "the first file is a picture");
    (*place).selected_index = stxlib::Optional<std::size_t>::of(4U);
    require((*files).item_count() == 4U, "Notes contains four documents");
    (*type).selected_index = stxlib::Optional<std::size_t>::of(1U);
    require((*files).item_count() == 0U && !(*accept).enabled.read(), "there are no pictures in Notes");
    (*type).selected_index = stxlib::Optional<std::size_t>::of(0U);
    (*search).text = "COvEr";
    require((*files).item_count() == 1U && (*name).text.read() == "Cover copy.txt", "filtering ignores case");
    (*name).text = "missing.txt";
    require(!(*accept).enabled.read(), "the sample reader refuses names outside the visible library");
    (*name).text = "Cover copy.txt";
    window.perform_layout();
    click(window, accept);
    window.perform_layout();
    require((*window.find("gallery.open.reader")).effectively_visible() && !(*files).effectively_visible() &&
                !(*window.find("gallery.open.proof")).effectively_visible(), "a note opens without a picture");
    click(window, window.find("gallery.open.close"));
    window.perform_layout();
    click(window, window.find("gallery.open.back"));
    require((*files).item_count() == 15U && (*search).text.read().empty(), "Back returns to the whole library");
    click(window, window.find("gallery.open.forward"));
    require((*files).item_count() == 4U, "forward navigation follows the same history");
    for (std::size_t step = 0U; step < 26U; ++step) {
        (*place).selected_index = stxlib::Optional<std::size_t>::of(step % 2U);
    }
    click(window, window.find("gallery.open.back"));
    require((*place).selected_text() == "North Shore", "history keeps the latest visit after it fills");
    click(window, window.find("gallery.open.cancel"));
    require((*name).text.read().empty() && !(*accept).enabled.read(), "Cancel clears the active file");
}

void test_mail_desk(Window& window) {
    select_page(window, "mail-desk");
    const std::shared_ptr<ListBox> folders = std::dynamic_pointer_cast<ListBox>(window.find("gallery.mail.folder"));
    const std::shared_ptr<ListView> messages = std::dynamic_pointer_cast<ListView>(window.find("gallery.mail.list"));
    const std::shared_ptr<TextBox> reply = std::dynamic_pointer_cast<TextBox>(window.find("gallery.mail.reply"));
    const std::shared_ptr<TextBox> search = std::dynamic_pointer_cast<TextBox>(window.find("gallery.mail.search"));
    require(folders && messages && reply && search && (*messages).item_count() == 14U, "the inbox is populated");
    (*reply).text = "Keep the maple frame.";
    (*search).text = "Tan";
    require((*messages).item_count() == 3U, "sender search filters the inbox");
    (*folders).select_index(2U);
    require((*messages).item_count() == 1U && (*reply).text.read() == "Keep the maple frame.",
            "an edit follows its message across a filter and folder change");
    click(window, window.find("gallery.mail.save"));
    (*folders).select_index(0U);
    window.perform_layout();
    click(window, window.find("gallery.mail.archive"));
    require((*messages).item_count() == 13U, "Archive moves one conversation");
    (*folders).select_index(3U);
    require((*messages).item_count() == 3U && (*reply).text.read() == "Keep the maple frame.",
            "the archived message keeps its saved reply");
    (*folders).select_index(2U);
    window.perform_layout();
    click(window, window.find("gallery.mail.discard"));
    require((*messages).item_count() == 0U && !(*reply).enabled.read(), "discarding the last draft clears the editor");
}

void test_picture_properties(Window& window) {
    select_page(window, "picture-properties");
    const std::shared_ptr<TrackBar> slider = std::dynamic_pointer_cast<TrackBar>(window.find("gallery.proof.scale"));
    const std::shared_ptr<NumericUpDown> width =
        std::dynamic_pointer_cast<NumericUpDown>(window.find("gallery.proof.width"));
    const std::shared_ptr<NumericUpDown> height =
        std::dynamic_pointer_cast<NumericUpDown>(window.find("gallery.proof.height"));
    const std::shared_ptr<PictureBox> proof =
        std::dynamic_pointer_cast<PictureBox>(window.find("gallery.proof.image"));
    require(width && height && slider && proof && (*proof).has_valid_image(), "the picture has its output controls");
    const double initial = (*proof).arranged_bounds().width;
    (*slider).value = 50.0;
    window.perform_layout();
    require((*width).value.read() == 800.0 && (*height).value.read() == 500.0 &&
                (*proof).arranged_bounds().width < initial, "the wedge resizes the actual proof");
    click(window, window.find("gallery.proof.ratio"));
    (*height).value = 420.0;
    require((*width).value.read() == 800.0, "unlocked dimensions can be edited independently");
    click(window, window.find("gallery.proof.save"));
    (*width).value = 512.0;
    click(window, window.find("gallery.proof.next"));
    require((*width).value.read() == 1280.0, "the next picture has its own size");
    click(window, window.find("gallery.proof.prev"));
    require((*width).value.read() == 512.0, "an unfinished edit is retained");
    click(window, window.find("gallery.proof.reset"));
    require((*width).value.read() == 800.0 && (*height).value.read() == 420.0, "Revert restores the saved pair");
}

void test_editor_preferences(Window& window) {
    select_page(window, "editor-preferences");
    const std::shared_ptr<TextBox> sample = std::dynamic_pointer_cast<TextBox>(window.find("gallery.editor.sample"));
    const std::shared_ptr<NumericUpDown> size =
        std::dynamic_pointer_cast<NumericUpDown>(window.find("gallery.editor.size"));
    require(sample && size && (*sample).word_wrap.read(), "the editor starts wrapped");
    (*sample).text = "One line\nAnother line";
    (*size).value = 21.0;
    click(window, window.find("gallery.editor.wrap"));
    click(window, window.find("gallery.editor.lock"));
    require((*sample).read_only.read() && !(*sample).word_wrap.read() && (*sample).font.read().size == 21.0,
            "the editing controls change the live document");
    click(window, window.find("gallery.editor.apply"));
    click(window, window.find("gallery.editor.defaults"));
    require((*sample).word_wrap.read() && !(*sample).read_only.read(), "defaults are available for preview");
    click(window, window.find("gallery.editor.revert"));
    require((*sample).read_only.read() && (*sample).text.read() == "One line\nAnother line",
            "Revert recalls the applied settings without discarding the text");
}


// Exercise the same controls a user sees, including theme changes
// while a selection and edited channel value are live.
void test_concentrations(Window& window) {
    test_restore_staged_theme();
    // The window itself owns the gaps between transparent controls.
    // Its first damage after each switch must include those gaps.
    {
        const std::unique_ptr<Window> other = gallery::make_gallery();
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
    require(appearance && offered.size() == 1U && (*appearance).items.read().size() == 2U,
            "the two appearances are choices inside the merged theme");
    select_page(window, "snapshot-studio");
    (*themes).selected_index = stxlib::Optional<std::size_t>::of(merged);
    window.perform_layout();
    require(window.theme().id() == "gallery" && window.theme().definition().accent_seeding.derivation == ThemeAccentDerivation::gui_theme,
            "the Gallery keeps its content sheet on GUI.Theme");
    require(!(*accents).effectively_visible() && !(*accents).effectively_enabled(),
            "Depth has no accent choice");
    const std::shared_ptr<ListView> versions = std::dynamic_pointer_cast<ListView>(window.find("gallery.snap.list"));
    const std::shared_ptr<PictureBox> preview = std::dynamic_pointer_cast<PictureBox>(window.find("gallery.snap.picture"));
    require(versions && preview && (*versions).item_count() == 11U && (*versions).is_selected(1U),
            "the selected version is the warm proof");
    require((*versions).focused_index().value_or(0U) == 1U && !(*versions).is_selected(0U),
            "history has one current selection and one keyboard target");
    const ImageId image = (*preview).image.read();
    require(image.value != 0U && (*preview).has_valid_image(), "the proof belongs to the window registry");
    click(window, window.find("gallery.snap.back"));
    require((*versions).is_selected(2U) && (*preview).image.read() != image, "an older version changes the proof");
    window.perform_layout();
    const Rect original_picture = (*preview).absolute_bounds();
    (*appearance).selected_index = stxlib::Optional<std::size_t>::of(1U);
    (*accents).selected_index = stxlib::Optional<std::size_t>::of(5U);
    window.perform_layout();
    require(window.theme().id() == "gallery" && (*versions).is_selected(2U),
            "Color and a manual accent preserve the selected version");
    require(window.theme().definition().accent_seeding.mode == GuiThemeMode::color &&
                !window.theme().definition().accent_seeding.follows_host,
            "Color with a manual accent ignores further host changes");
    const Rect switched_picture = (*preview).absolute_bounds();
    if (switched_picture != original_picture) {
        const std::string details = "the image should stay in place across treatments, original " +
            std::to_string(original_picture.x) + ", " + std::to_string(original_picture.y) + " to " +
            std::to_string(switched_picture.x) + ", " + std::to_string(switched_picture.y);
        require(false, details.c_str());
    }
    require(!window.find("gallery.snap.sheet") && !window.find("gallery.snap.board"),
            "the picture needs no decorative containers");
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
    require(gallery::selected_gallery_page(window) == current_page && (*versions).is_selected(2U),
            "a window override keeps the page and its selection");
    window.perform_layout();
    click(window, window.find("gallery.snap.restore"));
    require((*versions).item_count() == 12U && (*versions).is_selected(0U),
            "Restore saves a copy before replacing the fixture");
    const std::shared_ptr<Ribbon> ribbon = std::dynamic_pointer_cast<Ribbon>(window.find("gallery.snap.ribbon"));
    require(ribbon != nullptr && (*ribbon).parts().help_button.present, "the ribbon has a Help key");
    const std::shared_ptr<Label> help = std::dynamic_pointer_cast<Label>(window.find("gallery.snap.message"));
    require(help && window.perform_semantic_action("gallery.snap.ribbon.help", SemanticAction::press) &&
                (*help).text.read().find("Side by side") != std::string::npos,
            "Help explains the current tab through the ribbon control");
    const std::shared_ptr<TextBox> search = (*ribbon).text_box("snap.search");
    require(search != nullptr, "a search field lives inside the ribbon");
    (*search).text = "wARM";
    require((*versions).item_count() == 1U && (*preview).image.read() == image,
            "a search maps its first visible row to the matching version");
    (*search).text = "unmatched";
    require((*versions).item_count() == 0U && !(*preview).has_valid_image(),
            "a search with no hits clears the preview");
    (*search).text = "";
    require((*versions).item_count() == 12U && (*preview).has_valid_image(), "clearing search recovers the proof");
    select_page(window, "playback-desk");
    const std::shared_ptr<NumericUpDown> gain = std::dynamic_pointer_cast<NumericUpDown>(window.find("gallery.mix.numeric"));
    const std::shared_ptr<TrackBar> slider = std::dynamic_pointer_cast<TrackBar>(window.find("gallery.mix.gain"));
    const std::shared_ptr<ProgressBar> left = std::dynamic_pointer_cast<ProgressBar>(window.find("gallery.mix.left"));
    require(gain && slider && left, "the playback desk exposes the linked gain and meter");
    (*gain).value = 43.0;
    require((*slider).value.read() == 43.0 && (*left).value.read() == 43.0, "the meter follows gain");
    require((*appearance).selected_text() == "Color", "the mix retains its interaction treatment");
    (*appearance).selected_index = stxlib::Optional<std::size_t>::of(0U);
    window.perform_layout();
    require((*gain).value.read() == 43.0, "Depth keeps the mix");
    require(!(*accents).effectively_visible() && !(*colour).effectively_visible() &&
                !window.theme().definition().accent_seeding.follows_host,
            "Depth suppresses both accent inputs and system tracking");
    (*appearance).selected_index = stxlib::Optional<std::size_t>::of(1U);
    require((*accents).selected_text() == "Rose" && (*accents).effectively_visible(),
            "Color recalls its last accent after Depth");
    (*appearance).selected_index = stxlib::Optional<std::size_t>::of(0U);
    click(window, window.find("gallery.mix.mute"));
    require((*left).value.read() == 0.0 && (*gain).value.read() == 43.0, "mute silences output and retains gain");
    const std::shared_ptr<ListBox> channels = std::dynamic_pointer_cast<ListBox>(window.find("gallery.mix.list"));
    require(channels != nullptr, "channel list exists");
    const std::vector<ListBox::Item> rows = (*channels).realized_items();
    require(rows.size() == 12U && rows.front().index == 0U && rows.back().index == 11U,
            "the whole channel bank is in view at ordinary text size");
    (*channels).select_index(3U);
    for (const std::size_t treatment : {0U, 1U}) {
        (*appearance).selected_index = stxlib::Optional<std::size_t>::of(treatment);
        window.perform_layout();
        const Rect bounds = (*channels).absolute_bounds();
        const Rect drums = (*channels).rectangle_to_window(rows[5].parts.row.bounds);
        const Point inside{drums.x + 8.0, drums.y + drums.height * 0.5};
        static_cast<void>(window.dispatch_pointer({PointerAction::move, PointerButton::none, inside}));
        const std::vector<ListBox::Item> under = (*channels).realized_items();
        require(under.size() == 12U && under[3].states.selected && under[5].states.hot &&
                    under[3].parts.label.drawn_state_set().contains(AnatomyState::selected) &&
                    under[3].parts.row.drawn_state_set().contains(AnatomyState::selected) &&
                    !under[3].parts.row.drawn_state_set().contains(AnatomyState::hot) &&
                    !under[5].parts.row.drawn_state_set().contains(AnatomyState::selected) &&
                    under[5].parts.row.drawn_state_set().contains(AnatomyState::hot),
                "Bass retains its name and selection while Drums alone carries the pointer field");
        const Point outside{bounds.right() + 2.0, bounds.y + 1.0};
        static_cast<void>(window.dispatch_pointer({PointerAction::move, PointerButton::none, outside}));
        const std::vector<ListBox::Item> left_list = (*channels).realized_items();
        require(left_list.size() == 12U && left_list[3].states.selected && !left_list[5].states.hot &&
                    left_list[3].parts.row.drawn_state_set().contains(AnatomyState::selected),
                "leaving clears the candidate and retains the same choice");
    }
    (*appearance).selected_index = stxlib::Optional<std::size_t>::of(0U);
    (*channels).select_index(1U);
    require((*gain).value.read() == 43.0 && (*left).value.read() == 43.0,
            "a pair shares its level and keeps its own mute");
    click(window, window.find("gallery.mix.link"));
    (*gain).value = 85.0;
    (*channels).select_index(0U);
    require((*gain).value.read() == 43.0 && (*left).value.read() == 0.0,
            "independent channels recall their gain and mute");
    select_page(window, "print-workshop");
    const std::shared_ptr<NumericUpDown> copies =
        std::dynamic_pointer_cast<NumericUpDown>(window.find("gallery.print.copies"));
    const std::shared_ptr<Label> summary =
        std::dynamic_pointer_cast<Label>(window.find("gallery.print.summary"));
    require(copies && summary, "the print workshop exposes its job controls");
    (*copies).value = 3.0;
    require((*summary).text.read().find("9 sheets") != std::string::npos, "three double-sided booklets use nine sheets");
    click(window, window.find("gallery.print.single"));
    require((*summary).text.read().find("18 sheets") != std::string::npos, "switching to individual pages doubles the paper");
    const std::shared_ptr<PictureBox> proof =
        std::dynamic_pointer_cast<PictureBox>(window.find("gallery.print.picture"));
    const std::shared_ptr<ComboBox> paper = std::dynamic_pointer_cast<ComboBox>(window.find("gallery.print.paper"));
    const std::shared_ptr<ComboBox> range = std::dynamic_pointer_cast<ComboBox>(window.find("gallery.print.range"));
    const std::shared_ptr<Label> position = std::dynamic_pointer_cast<Label>(window.find("gallery.print.page"));
    require(proof && paper && range && position, "the proof has a paper size and page selector");
    window.perform_layout();
    const double full_width = (*proof).arranged_bounds().width;
    (*paper).selected_index = stxlib::Optional<std::size_t>::of(2U);
    window.perform_layout();
    require((*proof).arranged_bounds().width < full_width, "A5 uses less of the same working area");
    const ImageId cover = (*proof).image.read();
    (*range).selected_index = stxlib::Optional<std::size_t>::of(3U);
    window.perform_layout();
    require((*position).text.read() == "Page 2 of 12" && (*proof).image.read() != cover,
            "the even-page range starts at the next photograph");
    click(window, window.find("gallery.print.next"));
    require((*position).text.read() == "Page 4 of 12", "a page turn respects the range");
    select_page(window, "snapshot-studio");
    click(window, window.find("gallery.snap.back"));
    const ImageId transfer = (*preview).image.read();
    require(window.perform_semantic_action("gallery.snap.ribbon.command.snap.output", SemanticAction::press),
            "the selected version can be sent to the print proof");
    window.perform_layout();
    require(gallery::selected_gallery_page(window) == "print-workshop" && (*position).text.read() == "Page 1 of 12" &&
                (*proof).image.read() == transfer && (*copies).value.read() == 3.0,
            "a new proof shows the chosen image on its cover and keeps the job settings");
    test_concentration_targets(window, *appearance, *schemes);
    test_open_file(window);
    test_mail_desk(window);
    test_picture_properties(window);
    test_editor_preferences(window);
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
    require(offered.size() == registry.size() && offered.size() == 1U && offered.front() == registry.front().title,
            "the settings list contains each current title once");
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
