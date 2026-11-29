// TaskDialog (stage W): page validation, the in-window modal presentation,
// published parts, buttons that close and buttons that do not, the default
// button, Escape, radio buttons, the verification check box, the expander,
// the progress bar, navigation to another page, semantics and disposal; the
// input field and the input box built on it.

#include "gui_forms/anatomy/types/anatomy_types.hpp"
#include "gui_forms/binding/property_type/property_type.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/button_base.hpp"
#include "gui_forms/controls/input_box.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/task_dialog.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/controls/wizard.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/resources/stock_icons/stock_icons.hpp"
#include "gui_forms/event/delegate/delegate.hpp"
#include "gui_forms/event/subscription_token/subscription_token.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/rules/rule/rule.hpp"
#include "gui_forms/semantics/types/semantic_types.hpp"
#include "gui_forms/text/markdown/markdown.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"

#include <stxlib/optional.hpp>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}

class CountingPainter final : public Painter {
public:
    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    void fill_rect(Rect, Color) override {}
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view text, FontSpec, Color) override { texts.emplace_back(text); }
    void draw_image(ImageId, Rect, double) override {}
    // A stock icon on an attached control is drawn as its baked raster.
    void draw_part_raster(const std::shared_ptr<const PartRaster>& raster, Point origin, double) override {
        if (raster) raster_origins.push_back(origin);
    }

    std::vector<std::string> texts;
    std::vector<Point> raster_origins;
};

struct Recorder final {
    std::vector<std::string> clicks;
    std::vector<TaskDialogResult> results;
    std::vector<bool> expansions;
    std::vector<bool> verifications;
    std::vector<std::string> radios;
    int navigations{};

    void on_click(TaskDialogButtonClick& click) { clicks.push_back(click.button_id); }
    void on_closed(const TaskDialogResult& result) { results.push_back(result); }
    void on_expanded(bool expanded) { expansions.push_back(expanded); }
    void on_verification(bool checked) { verifications.push_back(checked); }
    void on_radio(const std::string& radio) { radios.push_back(radio); }
    void on_navigated() { ++navigations; }
};

// Navigates to the second page when "next" is clicked.
struct Wizard final {
    TaskDialog* dialog{};
    TaskDialogPage next_page{};
    void on_click(TaskDialogButtonClick& click) {
        if (click.button_id != "next") return;
        click.keep_open = true;
        (*dialog).set_page(next_page);
    }
};

struct CountClicks final {
    int* count{};
    void operator()(ButtonBase&) const { ++*count; }
};

void subscribe(TaskDialog& dialog, Recorder& recorder, std::vector<SubscriptionToken>& tokens) {
    tokens.push_back(dialog.button_clicked().subscribe(
        Delegate<TaskDialogButtonClick&>::bind<Recorder, &Recorder::on_click>(recorder)));
    tokens.push_back(dialog.closed().subscribe(
        Delegate<const TaskDialogResult&>::bind<Recorder, &Recorder::on_closed>(recorder)));
    tokens.push_back(
        dialog.expanded_changed().subscribe(Delegate<bool>::bind<Recorder, &Recorder::on_expanded>(recorder)));
    tokens.push_back(
        dialog.verification_changed().subscribe(Delegate<bool>::bind<Recorder, &Recorder::on_verification>(recorder)));
    tokens.push_back(dialog.radio_button_changed().subscribe(
        Delegate<const std::string&>::bind<Recorder, &Recorder::on_radio>(recorder)));
    tokens.push_back(dialog.navigated().subscribe(Delegate<>::bind<Recorder, &Recorder::on_navigated>(recorder)));
}

TaskDialogPage full_page() {
    TaskDialogPage page;
    page.caption = "Station scan";
    page.heading = "Replace the saved stations?";
    page.text = "The scan found 42 stations. Replacing the list removes the stations you saved by hand.";
    page.icon = TaskDialogIcon::warning;
    page.buttons = {{.standard = TaskDialogStandardButton::yes},
                    {.standard = TaskDialogStandardButton::no},
                    {.stable_id = "preview", .text = "Preview", .allow_close = false}};
    page.default_button = "no";
    page.radio_buttons = {{.stable_id = "fm", .text = "FM only", .checked = true},
                          {.stable_id = "all", .text = "Every band"}};
    page.verification_text = "Do not ask again";
    page.expander = TaskDialogExpander{.text = "Hand-saved stations: 7. Scanned: 42."};
    page.footnote = "The previous list is kept as a backup.";
    page.footnote_icon = TaskDialogIcon::information;
    page.progress_bar.set(TaskDialogProgressBar{.value = 40.0});
    return page;
}

Point centre(const Control& control) {
    const Rect bounds = control.absolute_bounds();
    const Point point{bounds.x + bounds.width * 0.5, bounds.y + bounds.height * 0.5};
    return point;
}

void click_at(Window& window, Point point) {
    static_cast<void>(window.dispatch_pointer({PointerAction::down, PointerButton::primary, point}));
    static_cast<void>(window.dispatch_pointer({PointerAction::up, PointerButton::primary, point}));
}

std::shared_ptr<Control> as_control(const std::shared_ptr<Button>& button) {
    const std::shared_ptr<Control> control = button;
    return control;
}

struct SetPage final {
    TaskDialog* dialog{};
    TaskDialogPage page{};
    void operator()() const { (*dialog).set_page(page); }
};

template <typename Action>
bool throws_invalid(Action action) {
    try {
        action();
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

void validation() {
    std::shared_ptr<TaskDialog> dialog = make_control<TaskDialog>(StableId("dialog.check"));
    const ControlAnatomy& anatomy = (*dialog).anatomy();
    require(validate_control_anatomy(anatomy).defect == AnatomyDefect::none && anatomy.control_id == "task_dialog",
            "TaskDialog publishes a valid anatomy");
    TaskDialogPage repeated;
    repeated.buttons = {{.standard = TaskDialogStandardButton::ok}, {.stable_id = "ok", .text = "Also OK"}};
    require(throws_invalid(SetPage{dialog.get(), repeated}), "a repeated button ID is refused");
    TaskDialogPage radios;
    radios.radio_buttons = {{.stable_id = "a", .checked = true}, {.stable_id = "b", .checked = true}};
    require(throws_invalid(SetPage{dialog.get(), radios}), "two checked radio buttons are refused");
    TaskDialogPage missing;
    missing.default_button = "nowhere";
    require(throws_invalid(SetPage{dialog.get(), missing}), "a default button the page lacks is refused");
    TaskDialogPage progress;
    progress.progress_bar.set(TaskDialogProgressBar{.minimum = 5.0, .maximum = 5.0});
    require(throws_invalid(SetPage{dialog.get(), progress}), "empty progress bounds are refused");
    TaskDialogPage done;
    done.heading = "Done";
    (*dialog).set_page(done);
    require((*dialog).page().buttons.size() == 1U && (*dialog).page().buttons[0].stable_id == "ok" &&
                (*dialog).page().buttons[0].text == "OK",
            "a page without buttons gets an OK button");
    // A-gf-controls-13-F1: the standard Try Again button builds (its result
    // name stays "try_again"; its control segment is "try-again"), and an ID
    // that is not a stable-ID segment is refused before the page changes.
    TaskDialogPage retry;
    retry.buttons = {{.standard = TaskDialogStandardButton::try_again}, {.standard = TaskDialogStandardButton::cancel}};
    (*dialog).set_page(retry);
    require((*dialog).page().buttons.size() == 2U && (*dialog).page().buttons[0].stable_id == "try_again" &&
                (*dialog).button("try_again") != nullptr && (*dialog).button("cancel") != nullptr &&
                (*(*dialog).button("try_again")).stable_id().value() == "dialog.check.button.try-again",
            "the standard Try Again button is built with a stable-ID segment");
    TaskDialogPage spaced;
    spaced.buttons = {{.stable_id = "Save", .text = "Save"}, {.stable_id = "dont save", .text = "Don't Save"}};
    require(throws_invalid(SetPage{dialog.get(), spaced}), "a button ID that is not a stable-ID segment is refused");
    TaskDialogPage clashing;
    clashing.buttons = {{.standard = TaskDialogStandardButton::try_again}, {.stable_id = "try-again", .text = "Again"}};
    require(throws_invalid(SetPage{dialog.get(), clashing}), "two buttons that would share a control segment are refused");
    TaskDialogPage bad_radio;
    bad_radio.radio_buttons = {{.stable_id = "FM only", .checked = true}};
    require(throws_invalid(SetPage{dialog.get(), bad_radio}), "a radio ID that is not a stable-ID segment is refused");
    require((*dialog).page().buttons.size() == 2U && (*dialog).button("try_again") != nullptr &&
                (*dialog).button("cancel") != nullptr,
            "a refused page leaves the previous page and its buttons in place");
    (*dialog).set_page(done);
    (*dialog).expanded = true;
    require(!(*dialog).expanded.read(), "a page without an expander ignores an expanded write and reads false");
    // Empty expander text means no expander (the page's empty-means-absent
    // rule), even with button texts and expanded set.
    TaskDialogPage empty_expander;
    empty_expander.heading = "Empty expander";
    empty_expander.expander.collapsed_button_text = "More";
    empty_expander.expander.expanded = true;
    (*dialog).set_page(empty_expander);
    require((*dialog).expander_button() == nullptr && !(*dialog).expanded.read() && (*dialog).agrees_with_itself(),
            "an expander with empty text is no expander");
    (*dialog).set_page(done);
    (*dialog).verification_checked = true;
    require((*dialog).verification_checked.read() && (*dialog).page().verification_checked,
            "on a page without a check box a verification write stores the page's state");
}

// A validating handler that closes the dialog as it opens.
class CloseOnValidating final {
public:
    CloseOnValidating(TaskDialog& dialog, bool& ran) noexcept : dialog_(&dialog), ran_(&ran) {}
    void operator()(ControlValidationEvent&) const {
        if ((*dialog_).shown()) {
            *ran_ = true;
            (*dialog_).close("cancel");
        }
    }

private:
    TaskDialog* dialog_;
    bool* ran_;
};

// A handler run by show's focus move that closes the dialog leaves no focus
// scope behind (A-gf-controls-13-F4).
void closed_while_opening() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("dialog.opening.root"));
    std::shared_ptr<Button> owner = make_control<Button>(StableId("dialog.opening.owner"), "Scan");
    (*root).add_child(owner);
    (*owner).set_requested_bounds({20.0, 20.0, 120.0, 32.0});
    Window window(root, {720.0, 560.0});
    window.perform_layout();
    require(window.request_focus(owner), "the owner takes the focus");
    const std::size_t depth_before = window.focus_scope_depth();
    std::shared_ptr<TaskDialog> dialog = make_control<TaskDialog>(StableId("dialog.opening"));
    (*dialog).set_page(full_page());
    bool ran = false;
    SubscriptionToken closing = (*owner).validating().subscribe(CloseOnValidating(*dialog, ran));
    require((*dialog).show(owner), "show reports the dialog it showed");
    require(!ran || (!(*dialog).shown() && window.focus_scope_depth() == depth_before),
            "a dialog closed while it opens ends its focus scope");
}

void modal_presentation() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("dialog.root"));
    std::shared_ptr<Button> owner = make_control<Button>(StableId("dialog.owner"), "Scan");
    (*root).add_child(owner);
    (*owner).set_requested_bounds({20.0, 20.0, 120.0, 32.0});
    Window window(root, {720.0, 560.0});
    window.perform_layout();
    int owner_clicks = 0;
    SubscriptionToken owner_token = (*owner).clicked().subscribe(CountClicks{&owner_clicks});

    std::shared_ptr<TaskDialog> dialog = make_control<TaskDialog>(StableId("dialog.scan"));
    Recorder recorder;
    std::vector<SubscriptionToken> tokens;
    subscribe(*dialog, recorder, tokens);
    (*dialog).set_page(full_page());
    require((*dialog).show(owner) && (*dialog).shown(), "the dialog shows over its owner's window");
    require(!(*dialog).show(owner), "a shown dialog does not show twice");
    window.perform_layout();
    require(window.focused_control() == as_control((*dialog).button("no")), "the default button takes focus");

    const TaskDialog::Parts parts = (*dialog).parts();
    require(parts.caption_band.present && parts.caption.present && parts.heading.present && parts.text.present,
            "the caption, heading and text are laid out");
    require(parts.icon_image.present, "a warning icon is the stock icon image");
    require(parts.progress.present && parts.radio_group.present && parts.expander_glyph.present &&
                parts.expander_button.present && !parts.expanded_text.present && parts.verification.present,
            "progress, radio buttons, the collapsed expander and the check box are laid out");
    require(parts.button_band.present && parts.button_row.present && parts.footnote_band.present &&
                parts.footnote_icon.present && parts.footnote.present,
            "the button band and the footnote are laid out");
    require(parts.heading.bounds.y < parts.text.bounds.y && parts.text.bounds.y < parts.button_band.bounds.y &&
                parts.button_band.bounds.y < parts.footnote_band.bounds.y,
            "the parts stack from heading to footnote");
    const Rect dialog_bounds = (*dialog).absolute_bounds();
    require(dialog_bounds.x > 0.0 && dialog_bounds.y > 0.0 && dialog_bounds.x + dialog_bounds.width < 720.0,
            "the dialog is centred in the window");

    CountingPainter painter;
    (*dialog).on_paint(painter, (*dialog).client_rectangle());
    bool caption = false;
    bool letter = false;
    for (const std::string& text : painter.texts) {
        if (text == "Station scan") caption = true;
        if (text == "!") letter = true;
    }
    // The warning is the stock icon's raster inside the icon part, no
    // longer a letter.
    const Rect icon = parts.icon_image.bounds;
    bool icon_raster = false;
    for (const Point origin : painter.raster_origins) {
        const bool inside = origin.x >= icon.x && origin.y >= icon.y && origin.x < icon.x + icon.width &&
                            origin.y < icon.y + icon.height;
        icon_raster = icon_raster || inside;
    }
    require(caption && !letter && icon_raster, "the caption and the icon are painted by role");

    click_at(window, centre(*owner));
    require(owner_clicks == 0 && (*dialog).shown(), "the window behind the dialog takes no clicks");

    click_at(window, centre(*(*dialog).button("preview")));
    require(recorder.clicks.size() == 1U && recorder.clicks[0] == "preview" && (*dialog).shown(),
            "a button that does not close raises button_clicked and stays open");

    (*dialog).expanded = true;
    window.perform_layout();
    require((*dialog).parts().expanded_text.present &&
                (*dialog).parts().expander_glyph.states.contains(AnatomyState::open) &&
                recorder.expansions.size() == 1U && recorder.expansions[0],
            "expanding shows the expanded text and opens the glyph");
    click_at(window, centre(*(*dialog).expander_button()));
    require(!(*dialog).expanded.read() && recorder.expansions.size() == 2U, "the expander button collapses it again");

    (*(*dialog).radio_button("all")).checked = true;
    require((*dialog).checked_radio_button() == "all" && recorder.radios.size() == 1U && recorder.radios[0] == "all",
            "checking a radio button reports it");
    (*(*dialog).verification_check_box()).checked = true;
    require((*dialog).verification_checked.read() && recorder.verifications.size() == 1U,
            "the verification check box reports its state");
    (*dialog).expanded = false;
    require(recorder.expansions.size() == 2U, "an equal expanded write raises nothing");
    (*dialog).verification_checked = false;
    require(!(*dialog).verification_checked.read() && !(*(*dialog).verification_check_box()).checked.read() &&
                recorder.verifications.size() == 2U && !recorder.verifications[1],
            "a verification write goes through the check box and raises verification_changed");
    (*dialog).verification_checked = true;
    require((*(*dialog).verification_check_box()).checked.read() && recorder.verifications.size() == 3U,
            "the verification state is checked again for the result below");
    (*dialog).set_progress_value(250.0);
    require((*dialog).page().progress_bar.present() && ((*(*dialog).page().progress_bar.value())).value == 100.0,
            "a progress value is clamped to the bounds");

    static_cast<void>(window.dispatch_key({KeyAction::down, PhysicalKey::escape}));
    require((*dialog).shown(), "Escape does not close a page without a cancel button or allow_cancel");
    const std::shared_ptr<Control> radio = (*dialog).radio_button("all");
    require(window.request_focus(radio), "a radio button takes focus");
    require(window.dispatch_key({KeyAction::down, PhysicalKey::enter}), "Enter is taken");
    require(!(*dialog).shown() && recorder.results.size() == 1U && recorder.results[0].button_id == "no" &&
                recorder.results[0].verification_checked && recorder.results[0].radio_button_id == "all",
            "Enter away from a button clicks the default button and closes with the page's state");
    require((*dialog).result().present() && (*(*dialog).result().value()).button_id == "no" && !(*dialog).parent(),
            "the result stays readable and the dialog leaves the window");
    window.perform_layout();
    click_at(window, centre(*owner));
    require(owner_clicks == 1, "the window takes clicks again once the dialog closed");
}

void navigation_and_cancel() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("wizard.root"));
    Window window(root, {640.0, 480.0});
    window.perform_layout();
    std::shared_ptr<TaskDialog> dialog = make_control<TaskDialog>(StableId("wizard.dialog"));
    Recorder recorder;
    std::vector<SubscriptionToken> tokens;
    subscribe(*dialog, recorder, tokens);
    TaskDialogPage first;
    first.heading = "Step one";
    first.icon = TaskDialogIcon::error;
    first.buttons = {{.stable_id = "next", .text = "Next"}};
    TaskDialogPage second;
    second.heading = "Step two";
    second.buttons = {{.standard = TaskDialogStandardButton::ok}};
    second.allow_cancel = true;
    Wizard wizard{dialog.get(), second};
    tokens.push_back(
        (*dialog).button_clicked().subscribe(Delegate<TaskDialogButtonClick&>::bind<Wizard, &Wizard::on_click>(wizard)));
    (*dialog).set_page(first);
    require((*dialog).show(root), "the first page shows");
    window.perform_layout();
    require((*dialog).parts().icon_image.present && nearest_stock_icon("x-circle", StockIconStyle::solid, 32.0).has_value() &&
                nearest_stock_icon("shield-check", StockIconStyle::solid, 32.0).has_value() &&
                !(*dialog).parts().footnote_icon.present,
            "an error icon takes the icon place and is a stock icon");
    require((*dialog).click("next") && (*dialog).shown() && recorder.navigations == 1 &&
                (*dialog).page().heading == "Step two",
            "a button handler navigates to another page");
    window.perform_layout();
    require(window.focused_control() == as_control((*dialog).button("ok")),
            "the new page's default button takes focus");
    require(window.dispatch_key({KeyAction::down, PhysicalKey::escape}) && !(*dialog).shown() &&
                recorder.results.back().button_id == "cancel",
            "Escape on a page that allows cancel closes it as cancelled");

    TaskDialogPage cancellable;
    cancellable.buttons = {{.standard = TaskDialogStandardButton::ok}, {.standard = TaskDialogStandardButton::cancel}};
    (*dialog).set_page(cancellable);
    require((*dialog).show(root), "the dialog shows again");
    window.perform_layout();
    const std::size_t clicks = recorder.clicks.size();
    require(window.dispatch_key({KeyAction::down, PhysicalKey::escape}) && !(*dialog).shown() &&
                recorder.clicks.size() == clicks + 1U && recorder.clicks.back() == "cancel" &&
                recorder.results.back().button_id == "cancel",
            "Escape clicks the cancel button");

    require((*dialog).show(root), "the dialog shows once more");
    (*dialog).close("custom");
    require(!(*dialog).shown() && recorder.results.back().button_id == "custom", "close names its result");

    const SemanticDescriptor descriptor = (*dialog).semantic_descriptor();
    require(descriptor.role == SemanticRole::dialog && descriptor.exposed && !descriptor.modal,
            "a closed dialog is a dialog, not modal");

    require((*dialog).show(root), "the dialog shows before disposal");
    require((*dialog).semantic_descriptor().modal, "a shown dialog is modal");
    const std::size_t results = recorder.results.size();
    (*dialog).dispose();
    require(recorder.results.size() == results && !(*dialog).shown(), "a disposed dialog closes without an event");
}

// The input field: validation, focus, Enter, the result's text and the
// input box helpers.
// The result record copies as plain data: its texts are the membrane's
// String, so stxlib::Optional<TaskDialogResult> (result()) copies too.
static_assert(std::is_nothrow_copy_constructible_v<TaskDialogResult>, "TaskDialogResult copies without throwing");
static_assert(std::is_nothrow_copy_constructible_v<stxlib::Optional<TaskDialogResult>>,
              "TaskDialog::result()'s optional copies without throwing");

void input_field() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("input.root"));
    Window window(root, {640.0, 480.0});
    window.perform_layout();
    std::shared_ptr<TaskDialog> probe = make_control<TaskDialog>(StableId("input.probe"));
    TaskDialogPage too_long = input_box_page({.prompt = "Name", .default_response = "abcdef", .maximum_length = 3U});
    require(throws_invalid(SetPage{probe.get(), too_long}), "a default response past the maximum length is refused");
    TaskDialogPage bad_text = input_box_page({.prompt = "Name", .placeholder = std::string("\xff")});
    require(throws_invalid(SetPage{probe.get(), bad_text}), "an input placeholder that is not UTF-8 is refused");

    InputBoxRequest request{};
    request.title = "New folder";
    request.prompt = "Name the new folder";
    request.default_response = "Untitled";
    request.placeholder = "Folder name";
    request.maximum_length = 32U;
    const TaskDialogPage page = input_box_page(request);
    require(page.caption == "New folder" && page.text == "Name the new folder" && page.input.enabled &&
                page.buttons.size() == 2U && page.default_button == "ok" && page.allow_cancel,
            "the input box page holds the prompt, the field, OK by default and Cancel");

    Recorder recorder;
    std::vector<SubscriptionToken> tokens;
    const std::shared_ptr<TaskDialog> box = show_input_box(root, request, StableId("input.box"));
    require(box != nullptr && (*box).shown(), "show_input_box shows the box");
    subscribe(*box, recorder, tokens);
    window.perform_layout();
    const std::shared_ptr<TextBox> field = (*box).input_box();
    require(field != nullptr && std::string((*field).stable_id().value()) == "input.box.input" &&
                (*field).text.read() == "Untitled" && (*field).placeholder_text.read() == "Folder name" &&
                (*field).maximum_length.read() == 32U && (*field).accessible_name.read() == "Name the new folder",
            "the field carries the default response, placeholder, limit and the prompt as its name");
    require(window.focused_control() == std::static_pointer_cast<Control>(field), "the field takes focus first");
    require((*box).parts().input.present && (*box).parts().text.present &&
                (*box).parts().input.bounds.y >= (*box).parts().text.bounds.y + (*box).parts().text.bounds.height,
            "the input part sits below the prompt");
    (*field).text = "Evidence";
    require(window.dispatch_key({KeyAction::down, PhysicalKey::enter}) && !(*box).shown() &&
                !recorder.results.empty() && recorder.results.back().button_id == "ok" &&
                recorder.results.back().input_text == "Evidence",
            "Enter in the field clicks OK and the result carries the text");
    const InputBoxResult accepted = input_box_result(recorder.results.back());
    require(accepted.accepted && accepted.text == "Evidence", "input_box_result reads an accepted answer");

    const std::shared_ptr<TaskDialog> again = show_input_box(root, request, StableId("input.again"));
    require(again != nullptr, "a second input box shows");
    subscribe(*again, recorder, tokens);
    window.perform_layout();
    (*(*again).input_box()).text = "Discarded";
    require(window.dispatch_key({KeyAction::down, PhysicalKey::escape}) && !(*again).shown(),
            "Escape cancels the input box");
    const InputBoxResult cancelled = input_box_result(recorder.results.back());
    require(!cancelled.accepted && cancelled.text.empty(), "a cancelled input box answers nothing");

    std::shared_ptr<Panel> detached = make_control<Panel>(StableId("input.detached"));
    require(show_input_box(detached, request) == nullptr, "an owner outside a window shows no box");
    TaskDialogPage plain;
    plain.heading = "No field";
    (*probe).set_page(plain);
    require((*probe).input_box() == nullptr && (*probe).input_text().empty() && !(*probe).parts().input.present,
            "a page without input has no field");

    // The field's presence is its own flag (TaskDialogInput::enabled): a
    // disabled field with text shows nothing, an enabled one with empty
    // text shows an empty field.
    TaskDialogPage disabled_field;
    disabled_field.text = "Disabled";
    disabled_field.input.text = "ignored";
    (*probe).set_page(disabled_field);
    require((*probe).input_box() == nullptr && (*probe).input_text().empty() && (*probe).agrees_with_itself(),
            "a page whose input is not enabled has no field, whatever its text");
    TaskDialogPage empty_field;
    empty_field.text = "Empty";
    empty_field.input.enabled = true;
    (*probe).set_page(empty_field);
    require((*probe).input_box() != nullptr && (*probe).input_text().empty() && (*probe).agrees_with_itself(),
            "an enabled input with empty text is an empty field");
    TaskDialogPage disabled_bad;
    disabled_bad.input.placeholder = std::string("\xff");
    (*probe).set_page(disabled_bad);
    require((*probe).input_box() == nullptr, "a disabled input is not validated, since it is ignored");
}

} // namespace

// State hunt, run 6 (2026-11-23): a page whose default button is disabled
// shows with a focus scope; a show the window refuses a scope (outside an
// active containing scope) is not left shown; and a page whose child the
// window refuses (C21) leaves the page shown before, matching its children.
void scope_and_page_agreement() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("dialog.agree.root"));
    std::shared_ptr<Button> owner = make_control<Button>(StableId("dialog.agree.owner"), "Scan");
    (*owner).set_requested_bounds({20.0, 20.0, 120.0, 32.0});
    std::shared_ptr<Button> fence = make_control<Button>(StableId("dialog.agree.fence"), "Fence");
    (*fence).set_requested_bounds({20.0, 500.0, 120.0, 32.0});
    // Holds the identity the dialog's Preview button would take.
    std::shared_ptr<Button> taken = make_control<Button>(StableId("dialog.agree.button.preview"), "Taken");
    (*taken).set_requested_bounds({200.0, 500.0, 120.0, 32.0});
    (*root).add_child(owner);
    (*root).add_child(fence);
    (*root).add_child(taken);
    Window window(root, {720.0, 560.0});
    window.perform_layout();
    std::shared_ptr<TaskDialog> dialog = make_control<TaskDialog>(StableId("dialog.agree"));
    TaskDialogPage disabled_default{};
    disabled_default.heading = "Nothing to confirm";
    disabled_default.buttons = {{.standard = TaskDialogStandardButton::ok, .enabled = false},
                                {.standard = TaskDialogStandardButton::cancel}};
    disabled_default.default_button = "ok";
    (*dialog).set_page(disabled_default);
    require((*dialog).show(owner) && (*dialog).shown() && window.focus_scope_depth() == 1U &&
                (*dialog).agrees_with_itself(),
            "a disabled default button does not keep the dialog from its focus scope");
    TaskDialogPage with_preview = disabled_default;
    with_preview.buttons.push_back({.stable_id = "preview", .text = "Preview"});
    bool refused = false;
    try {
        (*dialog).set_page(with_preview);
    } catch (const std::exception&) {
        refused = true;
    }
    require(refused && (*dialog).page().buttons.size() == 2U && (*dialog).agrees_with_itself() && (*dialog).button("cancel"),
            "a page whose child is refused leaves the page before, with its children");
    (*dialog).close("cancel");
    require(!(*dialog).shown() && (*dialog).agrees_with_itself() && window.focus_scope_depth() == 0U, "it closes");

    const FocusScopeId fenced = window.begin_focus_scope(fence);
    bool show_refused = false;
    try {
        static_cast<void>((*dialog).show(owner));
    } catch (const std::logic_error&) {
        show_refused = true;
    }
    require(show_refused && !(*dialog).shown() && !(*dialog).parent() && (*dialog).agrees_with_itself() &&
                window.focus_scope_depth() == 1U,
            "a show refused a scope is not left shown");
    require(window.end_focus_scope(fenced) && (*dialog).show(owner) && (*dialog).shown() && (*dialog).agrees_with_itself(),
            "the dialog shows afterwards");
    (*dialog).close("cancel");
    require(!(*dialog).shown() && window.focus_scope_depth() == 0U, "and closes cleanly");
}

int main() {
    scope_and_page_agreement();
    validation();
    modal_presentation();
    closed_while_opening();
    navigation_and_cancel();
    input_field();
    std::cout << "TaskDialog: validation, modal presentation, parts, buttons, Enter and Escape, radio buttons, "
                 "verification, expander, progress, navigation, semantics, disposal and the input box passed\n";
    return 0;
}
