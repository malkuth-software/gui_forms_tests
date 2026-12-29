// The AT-SPI numbers GUI.Forms' bridge writes on the wire
// (src/host/linux/accessibility/atspi_mapping.hpp) against at-spi2-core's
// own atspi-constants.h. Skipped (77) where the header is not installed.
#include "src/host/linux/accessibility/atspi_mapping.hpp"

#include <cstdlib>
#include <iostream>

#if __has_include(<atspi/atspi-constants.h>)
#include <atspi/atspi-constants.h>
#define GUI_FORMS_HAVE_ATSPI_CONSTANTS 1
#endif

int main() {
#if defined(GUI_FORMS_HAVE_ATSPI_CONSTANTS)
    namespace atspi = gui_forms::host::linux_detail::atspi;
    namespace role = gui_forms::host::linux_detail::atspi::role;
    namespace relation = gui_forms::host::linux_detail::atspi::relation;
    struct Pair final {
        unsigned ours;
        unsigned theirs;
        const char* name;
    };
    const Pair pairs[] = {
        {role::calendar, ATSPI_ROLE_CALENDAR, "calendar"},
        {role::check_box, ATSPI_ROLE_CHECK_BOX, "check box"},
        {role::column_header, ATSPI_ROLE_COLUMN_HEADER, "column header"},
        {role::combo_box, ATSPI_ROLE_COMBO_BOX, "combo box"},
        {role::date_editor, ATSPI_ROLE_DATE_EDITOR, "date editor"},
        {role::dialog, ATSPI_ROLE_DIALOG, "dialog"},
        {role::frame, ATSPI_ROLE_FRAME, "frame"},
        {role::image, ATSPI_ROLE_IMAGE, "image"},
        {role::label, ATSPI_ROLE_LABEL, "label"},
        {role::list, ATSPI_ROLE_LIST, "list"},
        {role::list_item, ATSPI_ROLE_LIST_ITEM, "list item"},
        {role::menu, ATSPI_ROLE_MENU, "menu"},
        {role::menu_bar, ATSPI_ROLE_MENU_BAR, "menu bar"},
        {role::menu_item, ATSPI_ROLE_MENU_ITEM, "menu item"},
        {role::page_tab, ATSPI_ROLE_PAGE_TAB, "page tab"},
        {role::page_tab_list, ATSPI_ROLE_PAGE_TAB_LIST, "page tab list"},
        {role::panel, ATSPI_ROLE_PANEL, "panel"},
        {role::password_text, ATSPI_ROLE_PASSWORD_TEXT, "password text"},
        {role::progress_bar, ATSPI_ROLE_PROGRESS_BAR, "progress bar"},
        {role::push_button, ATSPI_ROLE_PUSH_BUTTON, "push button"},
        {role::radio_button, ATSPI_ROLE_RADIO_BUTTON, "radio button"},
        {role::row_header, ATSPI_ROLE_ROW_HEADER, "row header"},
        {role::scroll_bar, ATSPI_ROLE_SCROLL_BAR, "scroll bar"},
        {role::scroll_pane, ATSPI_ROLE_SCROLL_PANE, "scroll pane"},
        {role::separator, ATSPI_ROLE_SEPARATOR, "separator"},
        {role::slider, ATSPI_ROLE_SLIDER, "slider"},
        {role::spin_button, ATSPI_ROLE_SPIN_BUTTON, "spin button"},
        {role::split_pane, ATSPI_ROLE_SPLIT_PANE, "split pane"},
        {role::status_bar, ATSPI_ROLE_STATUS_BAR, "status bar"},
        {role::table, ATSPI_ROLE_TABLE, "table"},
        {role::table_cell, ATSPI_ROLE_TABLE_CELL, "table cell"},
        {role::toggle_button, ATSPI_ROLE_TOGGLE_BUTTON, "toggle button"},
        {role::tool_bar, ATSPI_ROLE_TOOL_BAR, "tool bar"},
        {role::tool_tip, ATSPI_ROLE_TOOL_TIP, "tool tip"},
        {role::tree, ATSPI_ROLE_TREE, "tree"},
        {role::tree_table, ATSPI_ROLE_TREE_TABLE, "tree table"},
        {role::application, ATSPI_ROLE_APPLICATION, "application"},
        {role::entry, ATSPI_ROLE_ENTRY, "entry"},
        {role::chart, ATSPI_ROLE_CHART, "chart"},
        {role::document_frame, ATSPI_ROLE_DOCUMENT_FRAME, "document frame"},
        {role::heading, ATSPI_ROLE_HEADING, "heading"},
        {role::form, ATSPI_ROLE_FORM, "form"},
        {role::link, ATSPI_ROLE_LINK, "link"},
        {role::table_row, ATSPI_ROLE_TABLE_ROW, "table row"},
        {role::tree_item, ATSPI_ROLE_TREE_ITEM, "tree item"},
        {role::grouping, ATSPI_ROLE_GROUPING, "grouping"},
        {role::notification, ATSPI_ROLE_NOTIFICATION, "notification"},
        {role::level_bar, ATSPI_ROLE_LEVEL_BAR, "level bar"},
        {role::landmark, ATSPI_ROLE_LANDMARK, "landmark"},
        {role::log, ATSPI_ROLE_LOG, "log"},
        {static_cast<unsigned>(atspi::State::active), ATSPI_STATE_ACTIVE, "active"},
        {static_cast<unsigned>(atspi::State::busy), ATSPI_STATE_BUSY, "busy"},
        {static_cast<unsigned>(atspi::State::checked), ATSPI_STATE_CHECKED, "checked"},
        {static_cast<unsigned>(atspi::State::defunct), ATSPI_STATE_DEFUNCT, "defunct"},
        {static_cast<unsigned>(atspi::State::editable), ATSPI_STATE_EDITABLE, "editable"},
        {static_cast<unsigned>(atspi::State::enabled), ATSPI_STATE_ENABLED, "enabled"},
        {static_cast<unsigned>(atspi::State::expandable), ATSPI_STATE_EXPANDABLE, "expandable"},
        {static_cast<unsigned>(atspi::State::expanded), ATSPI_STATE_EXPANDED, "expanded"},
        {static_cast<unsigned>(atspi::State::focusable), ATSPI_STATE_FOCUSABLE, "focusable"},
        {static_cast<unsigned>(atspi::State::focused), ATSPI_STATE_FOCUSED, "focused"},
        {static_cast<unsigned>(atspi::State::horizontal), ATSPI_STATE_HORIZONTAL, "horizontal"},
        {static_cast<unsigned>(atspi::State::modal), ATSPI_STATE_MODAL, "modal"},
        {static_cast<unsigned>(atspi::State::multi_line), ATSPI_STATE_MULTI_LINE, "multi-line"},
        {static_cast<unsigned>(atspi::State::multiselectable), ATSPI_STATE_MULTISELECTABLE, "multiselectable"},
        {static_cast<unsigned>(atspi::State::selectable), ATSPI_STATE_SELECTABLE, "selectable"},
        {static_cast<unsigned>(atspi::State::selected), ATSPI_STATE_SELECTED, "selected"},
        {static_cast<unsigned>(atspi::State::sensitive), ATSPI_STATE_SENSITIVE, "sensitive"},
        {static_cast<unsigned>(atspi::State::showing), ATSPI_STATE_SHOWING, "showing"},
        {static_cast<unsigned>(atspi::State::single_line), ATSPI_STATE_SINGLE_LINE, "single-line"},
        {static_cast<unsigned>(atspi::State::vertical), ATSPI_STATE_VERTICAL, "vertical"},
        {static_cast<unsigned>(atspi::State::visible), ATSPI_STATE_VISIBLE, "visible"},
        {static_cast<unsigned>(atspi::State::indeterminate), ATSPI_STATE_INDETERMINATE, "indeterminate"},
        {static_cast<unsigned>(atspi::State::required), ATSPI_STATE_REQUIRED, "required"},
        {static_cast<unsigned>(atspi::State::invalid_entry), ATSPI_STATE_INVALID_ENTRY, "invalid-entry"},
        {static_cast<unsigned>(atspi::State::checkable), ATSPI_STATE_CHECKABLE, "checkable"},
        {static_cast<unsigned>(atspi::State::has_popup), ATSPI_STATE_HAS_POPUP, "has-popup"},
        {static_cast<unsigned>(atspi::State::read_only), ATSPI_STATE_READ_ONLY, "read-only"},
        {relation::label_for, ATSPI_RELATION_LABEL_FOR, "label-for"},
        {relation::labelled_by, ATSPI_RELATION_LABELLED_BY, "labelled-by"},
        {relation::controller_for, ATSPI_RELATION_CONTROLLER_FOR, "controller-for"},
        {relation::controlled_by, ATSPI_RELATION_CONTROLLED_BY, "controlled-by"},
        {relation::described_by, ATSPI_RELATION_DESCRIBED_BY, "described-by"},
        {relation::error_message, ATSPI_RELATION_ERROR_MESSAGE, "error-message"},
        {atspi::coordinates_screen, ATSPI_COORD_TYPE_SCREEN, "screen coordinates"},
        {atspi::coordinates_window, ATSPI_COORD_TYPE_WINDOW, "window coordinates"},
        {atspi::granularity_char, ATSPI_TEXT_GRANULARITY_CHAR, "character granularity"},
        {atspi::granularity_word, ATSPI_TEXT_GRANULARITY_WORD, "word granularity"},
        {atspi::granularity_line, ATSPI_TEXT_GRANULARITY_LINE, "line granularity"},
        {atspi::granularity_paragraph, ATSPI_TEXT_GRANULARITY_PARAGRAPH, "paragraph granularity"},
        {atspi::layer_widget, ATSPI_LAYER_WIDGET, "widget layer"},
        {atspi::layer_window, ATSPI_LAYER_WINDOW, "window layer"},
    };
    int failures = 0;
    for (const Pair& pair : pairs) {
        if (pair.ours != pair.theirs) {
            std::cerr << pair.name << ": " << pair.ours << " here, " << pair.theirs << " in atspi-constants.h\n";
            ++failures;
        }
    }
    if (atspi::state_count > static_cast<unsigned>(ATSPI_STATE_LAST_DEFINED)) {
        std::cerr << "state_count is past ATSPI_STATE_LAST_DEFINED\n";
        ++failures;
    }
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
#else
    std::cout << "atspi-constants.h is not installed\n";
    return 77;
#endif
}
