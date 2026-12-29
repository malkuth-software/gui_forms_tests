#include "support.hpp"
#include "gui_forms/controls/callout.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/lookup_combo_box.hpp"
#include "gui_forms/controls/popup_container_box.hpp"
#include "gui_forms/controls/step_indicator.hpp"
#include "gui_forms/controls/wizard.hpp"
#include "gui_forms/controls/text_box.hpp"

namespace gallery_pages_tests {

// The guided-tasks page (roadmap row 2.5): the wizard's gate and steps, the
// lookups, and the buttons that open the callout, the modal layer and the
// About box.
void test_guided_tasks(gui_forms::Window& window) {
    select_page(window, "guided-tasks");
    require(window.find("gallery.guided-tasks.heading") != nullptr, "guided-tasks page shows its heading");
    const std::shared_ptr<Wizard> wizard = std::dynamic_pointer_cast<Wizard>(window.find("gallery.guided.wizard"));
    require(wizard && (*wizard).page_count() == 3U, "the wizard has three pages");
    require(!(*(*wizard).next_button()).enabled.read(), "Next waits for the terms");
    click(window, window.find("gallery.guided.wizard.agree"));
    window.perform_layout();
    require((*(*wizard).next_button()).enabled.read(), "accepting the terms enables Next");
    const std::shared_ptr<TextBox> name = std::dynamic_pointer_cast<TextBox>(window.find("gallery.guided.wizard.name"));
    require(name != nullptr, "the first page has a workspace name");
    (*name).text = "  ";
    require(!(*(*wizard).next_button()).enabled.read(), "a blank name still holds the gate");
    (*name).text = "Printing room";
    click(window, (*wizard).next_button());
    window.perform_layout();
    const std::shared_ptr<StepIndicator> steps =
        std::dynamic_pointer_cast<StepIndicator>(window.find("gallery.guided.steps"));
    require((*wizard).current_page.read() == 1U && steps && (*steps).current_step.read() == 1U,
            "Next moves the wizard and the step indicator");
    const std::shared_ptr<LookupComboBox> country =
        std::dynamic_pointer_cast<LookupComboBox>(window.find("gallery.guided.wizard.country"));
    require(country && (*country).shown_text() == "New Zealand", "the country lookup shows its display column");

    click(window, (*wizard).next_button());
    window.perform_layout();
    const std::shared_ptr<Label> review = std::dynamic_pointer_cast<Label>(window.find("gallery.guided.wizard.summary"));
    const std::shared_ptr<Label> region = std::dynamic_pointer_cast<Label>(window.find("gallery.guided.wizard.region"));
    require(review && (*review).text.read() == "Printing room" && region &&
                (*region).text.read().find("New Zealand") != std::string::npos && (*steps).current_step.read() == 2U,
            "Review uses the entered name and current lookup");
    click(window, (*wizard).back_button());
    window.perform_layout();
    require((*wizard).current_page.read() == 1U && (*name).text.read() == "Printing room",
            "Back keeps the workspace name and returns to Details");
    const Rect progress = (*steps).absolute_bounds();
    const Point first{progress.x + progress.width / 8.0, progress.y + 12.0};
    static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, first}));
    static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, first}));
    window.perform_layout();
    require((*wizard).current_page.read() == 0U && (*steps).current_step.read() == 0U &&
                (*name).text.read() == "Printing room",
            "the separate indicator can revisit completed pages without clearing the editor");
    click(window, window.find("gallery.guided.callout-target"));
    window.perform_layout();
    const std::shared_ptr<Callout> shown = std::dynamic_pointer_cast<Callout>(window.find("gallery.guided.callout"));
    require(shown && (*shown).is_shown(), "the button shows the callout");
    require(window.dispatch_key({KeyAction::down, PhysicalKey::escape}) && !(*shown).is_shown(),
            "Escape closes the callout");
    window.perform_layout();

    click(window, window.find("gallery.guided.open-modal"));
    window.perform_layout();
    require(window.find("gallery.guided.modal.ok") != nullptr, "the modal layer shows its content");
    click(window, window.find("gallery.guided.modal.ok"));
    window.perform_layout();
    require(window.find("gallery.guided.modal.ok") == nullptr, "OK closes the modal layer");

    click(window, window.find("gallery.guided.about"));
    window.perform_layout();
    require(window.find("gallery.guided.about-dialog") != nullptr, "the About box shows");
    require(window.dispatch_key({KeyAction::down, PhysicalKey::escape}), "Escape closes the About box");
    window.perform_layout();
    require(window.find("gallery.guided.about-dialog") == nullptr, "the About box closed");

    // The due date field: its popup is the calendar, and Escape leaves the
    // date unchanged.
    const std::shared_ptr<PopupContainerBox> due =
        std::dynamic_pointer_cast<PopupContainerBox>(window.find("gallery.guided.popup"));
    require(due && (*due).text.read() == "Choose a date" && (*due).popup_content() &&
                window.find("gallery.guided.popup.calendar") == nullptr,
            "the due date field holds its calendar, not shown");
    click(window, due);
    window.perform_layout();
    require((*due).popup_shown() && window.find("gallery.guided.popup.calendar") != nullptr,
            "a click on the field shows the calendar");
    require(window.dispatch_key({KeyAction::down, PhysicalKey::escape}) && !(*due).popup_shown(),
            "Escape closes the calendar");
    const std::shared_ptr<gui_forms::Label> result =
        std::dynamic_pointer_cast<gui_forms::Label>(window.find("gallery.guided.result"));
    require(result && (*result).text.read() == "Due date unchanged: Choose a date",
            "the page reports the unchanged date");
}

}  // namespace gallery_pages_tests
