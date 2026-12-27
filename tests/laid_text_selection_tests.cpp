// LaidTextSelection, the shared selection over laid text that HelpBook's page
// body and a site's text flows use: offsets and hit testing over a synthetic
// laid text, the gestures (press, drag, Shift, double and triple clicks, a
// press deferred by its owner), word and line boundaries, select-all and the
// keys, and the copy rules (prose, code, table rows, groups).

#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/laid_text_selection.hpp"
#include "gui_forms/drag/drag_tracker/drag_tracker.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << "FAILED: " << message << '\n';
    std::exit(1);
}

// Every byte is this wide; a padded piece adds its padding at each end.
constexpr double byte_width = 10.0;
constexpr double line_height = 20.0;

struct SyntheticPiece final {
    std::string text{};
    SelectablePiece placed{};
    double padding{};
};

// A laid text the test places by hand: pieces on lines of line_height, each
// byte byte_width wide, so offsets and points are easy to state.
class SyntheticText final : public SelectableText {
public:
    // Places `text` at the end of line `line` (counted from 0) of `group`.
    void add(std::string_view text, std::size_t line, std::size_t group,
             SelectableGroupKind kind = SelectableGroupKind::prose, std::size_t cell = no_selectable_cell,
             double padding = 0.0) {
        double x = 0.0;
        for (const SyntheticPiece& piece : pieces_) {
            const Rect& bounds = piece.placed.bounds;
            if (bounds.y == static_cast<double>(line) * line_height) {
                x = bounds.x + bounds.width;
            }
        }
        SyntheticPiece piece{};
        piece.text = std::string(text);
        piece.padding = padding;
        piece.placed.bounds = Rect{x, static_cast<double>(line) * line_height,
                                   static_cast<double>(text.size()) * byte_width + 2.0 * padding, line_height};
        piece.placed.baseline = static_cast<double>(line) * line_height + 15.0;
        piece.placed.group = group;
        piece.placed.kind = kind;
        piece.placed.cell = cell;
        pieces_.push_back(piece);
    }
    void clear() { pieces_.clear(); }

    std::size_t selectable_piece_count() const noexcept override { return pieces_.size(); }
    std::string_view selectable_piece_text(std::size_t piece) const noexcept override {
        return std::string_view(pieces_[piece].text);
    }
    SelectablePiece selectable_piece(std::size_t piece) const noexcept override { return pieces_[piece].placed; }
    double selectable_span_width(std::size_t piece, std::size_t from, std::size_t to) const override {
        if (from >= to) {
            return 0.0;
        }
        const SyntheticPiece& held = pieces_[piece];
        double width = static_cast<double>(to - from) * byte_width;
        if (from == 0U) {
            width += held.padding;
        }
        if (to == held.text.size()) {
            width += held.padding;
        }
        return width;
    }
    void selectable_selection_changed(LaidTextRange before, LaidTextRange after) override {
        ++changes;
        last_before = before;
        last_after = after;
    }

    std::size_t changes{};
    LaidTextRange last_before{};
    LaidTextRange last_after{};

private:
    std::vector<SyntheticPiece> pieces_{};
};

// A control in a window, so that the gestures can capture the pointer.
struct Owner final {
    std::shared_ptr<Panel> control{};
    std::unique_ptr<Window> window{};
};

Owner make_owner() {
    Owner owner{};
    owner.control = make_control<Panel>(StableId("selection.owner"));
    owner.window = std::make_unique<Window>(owner.control, Size{400.0, 200.0});
    return owner;
}

// Two prose lines of one paragraph: "Hello " "world " / "again".
void prose(SyntheticText& text) {
    text.clear();
    text.add("Hello ", 0U, 0U);
    text.add("world ", 0U, 0U);
    text.add("again", 1U, 0U);
}

void offsets_and_hit_testing() {
    SyntheticText text{};
    prose(text);
    LaidTextSelection selection{};
    selection.index(text);
    require(selection.size() == 17U, "the laid text is every piece's text in order");
    require(selection.piece_start(0U) == 0U && selection.piece_start(1U) == 6U && selection.piece_start(2U) == 12U,
            "each piece starts where the one before ends");
    require(selection.piece_start(3U) == 17U, "past the last piece is the text's end");
    require(selection.piece_at(0U) == 0U && selection.piece_at(5U) == 0U && selection.piece_at(6U) == 1U &&
                selection.piece_at(16U) == 2U && selection.piece_at(17U) == 2U,
            "an offset belongs to the piece that holds it");
    // Inside a piece: the nearer character boundary.
    require(selection.offset_at(text, Point{24.0, 10.0}) == 2U, "a point left of a character's middle is before it");
    require(selection.offset_at(text, Point{26.0, 10.0}) == 3U, "a point right of a character's middle is after it");
    require(selection.offset_at(text, Point{-30.0, 10.0}) == 0U, "left of a line is its start");
    require(selection.offset_at(text, Point{390.0, 10.0}) == 12U, "right of a line is its end");
    require(selection.offset_at(text, Point{20.0, 30.0}) == 14U, "the second line answers for its own band");
    require(selection.offset_at(text, Point{300.0, 30.0}) == 17U, "right of the last line is the text's end");
    require(selection.offset_at(text, Point{10.0, 190.0}) == 13U, "below the text is on its last line");
    require(selection.offset_at(text, Point{10.0, -40.0}) == 1U, "above the text is on its first line");

    // A character of several bytes is never split.
    SyntheticText wide{};
    wide.add("a\xC3\xA9z", 0U, 0U);
    selection.index(wide);
    const std::size_t inside = selection.offset_at(wide, Point{19.0, 10.0});
    require(inside == 1U || inside == 3U, "a point inside a two-byte character lands on one of its boundaries");

    // Padding before a piece's text counts in its first span.
    SyntheticText chip{};
    chip.add("code", 0U, 0U, SelectableGroupKind::prose, no_selectable_cell, 5.0);
    selection.index(chip);
    require(selection.offset_at(chip, Point{4.0, 10.0}) == 0U, "the chip's padding is before its first character");
    require(selection.offset_at(chip, Point{16.0, 10.0}) == 1U, "the first character ends after the padding");
}

void gestures() {
    Owner owner = make_owner();
    SyntheticText text{};
    prose(text);
    LaidTextSelection selection{};
    selection.index(text);

    // A press collapses the selection there and selects as the pointer drags.
    selection.press(*owner.control, text, Point{20.0, 10.0}, 1U, Modifier::none);
    require(selection.selecting() && !selection.has_selection() && selection.caret() == 2U,
            "a press collapses the selection at the point and starts selecting");
    const std::size_t changes = text.changes;
    require(selection.drag(*owner.control, text, Point{80.0, 10.0}), "a drag while selecting is the selection's");
    require(selection.anchor() == 2U && selection.caret() == 8U, "a drag moves the caret, the anchor stays");
    require(text.changes == changes + 1U && text.last_after.low == 2U && text.last_after.high == 8U,
            "a change notifies once, with the new range");
    require(selection.drag(*owner.control, text, Point{80.0, 10.0}) && text.changes == changes + 1U,
            "a drag that changes nothing notifies nothing");
    require(selection.drag(*owner.control, text, Point{30.0, 30.0}) && selection.caret() == 15U,
            "a drag onto the next line extends there");
    require(selection.release(*owner.control) && !selection.selecting(), "the release ends the drag");
    require(!selection.release(*owner.control), "a second release ends nothing");
    require(!selection.drag(*owner.control, text, Point{0.0, 0.0}) && selection.caret() == 15U,
            "a move after the release selects nothing");
    require(selection.selected_text(text) == "llo world aga", "the dragged text joins the wrapped line with its space");

    // Shift extends from the old anchor.
    selection.press(*owner.control, text, Point{110.0, 10.0}, 1U, Modifier::shift);
    require(selection.anchor() == 2U && selection.caret() == 11U, "Shift extends from the anchor");
    static_cast<void>(selection.release(*owner.control));

    // Double and triple clicks select a word and a line, and do not drag.
    selection.press(*owner.control, text, Point{75.0, 10.0}, 2U, Modifier::none);
    require(!selection.selecting() && selection.selected_text(text) == "world", "a double click selects the word");
    selection.press(*owner.control, text, Point{75.0, 10.0}, 3U, Modifier::none);
    require(!selection.selecting() && selection.selected_text(text) == "Hello world ",
            "a triple click selects every piece on the line");
    selection.press(*owner.control, text, Point{15.0, 30.0}, 3U, Modifier::none);
    require(selection.selected_text(text) == "again", "a triple click on the next line selects that line only");

    // A press the owner takes (a link) starts selecting only past the drag
    // threshold.
    selection.clear(text);
    selection.defer_press(Point{20.0, 10.0});
    require(!selection.drag(*owner.control, text, Point{20.0 + default_drag_threshold - 1.0, 11.0}) &&
                !selection.selecting(),
            "a move inside the threshold leaves the owner's press alone");
    require(selection.drag(*owner.control, text, Point{70.0, 10.0}) && selection.selecting(),
            "a drag past the threshold starts selecting");
    require(selection.anchor() == 2U && selection.caret() == 7U, "the selection starts at the deferred press");
    require(selection.release(*owner.control), "its release ended a selecting drag");
    selection.defer_press(Point{20.0, 10.0});
    require(!selection.release(*owner.control), "a deferred press released in place is the owner's click");
    require(!selection.drag(*owner.control, text, Point{200.0, 10.0}), "a released deferred press drags nothing");
}

void words_and_lines() {
    SyntheticText text{};
    text.add("foo_bar1, ", 0U, 0U);
    text.add("na\xC3\xAFve", 0U, 0U);
    text.add("next", 1U, 0U);
    text.add("other", 1U, 1U);
    LaidTextSelection selection{};
    selection.index(text);
    selection.select_word_at(text, 5U);
    require(selection.selected_text(text) == "foo_bar1", "a word is letters, digits and underscores");
    selection.select_word_at(text, 8U);
    require(selection.selected_text(text) == ",", "a mark selects itself");
    selection.select_word_at(text, 9U);
    require(selection.selected_text(text) == " ", "a space selects itself");
    selection.select_word_at(text, 12U);
    require(selection.selected_text(text) == "na\xC3\xAFve", "a non-ASCII character belongs to its word");
    selection.select_word_at(text, 25U);
    require(selection.selected_text(text) == "other", "the end of the text selects the word before it");
    selection.select_line_at(text, 17U);
    require(selection.selected_text(text) == "next", "a line stops at its group's edge");
    selection.select_line_at(text, 2U);
    require(selection.selected_text(text) == "foo_bar1, na\xC3\xAFve", "a line is its group's pieces on the baseline");
}

void select_all_and_keys() {
    SyntheticText text{};
    prose(text);
    LaidTextSelection selection{};
    selection.index(text);
    KeyEventArgs all{};
    all.physical_key = PhysicalKey::a;
    all.modifiers = Modifier::control;
    require(selection.key_down(nullptr, text, all) && all.handled, "Ctrl+A is the selection's");
    require(selection.anchor() == 0U && selection.caret() == 17U, "Ctrl+A selects the whole text");
    selection.clear(text);
    require(!selection.has_selection() && selection.caret() == 17U, "clear collapses at the caret");
    KeyEventArgs command{};
    command.physical_key = PhysicalKey::a;
    command.modifiers = Modifier::meta;
    require(selection.key_down(nullptr, text, command) && selection.has_selection(), "Cmd+A selects all");
    KeyEventArgs shifted{};
    shifted.physical_key = PhysicalKey::a;
    shifted.modifiers = Modifier::control | Modifier::shift;
    require(!selection.key_down(nullptr, text, shifted) && !shifted.handled, "Ctrl+Shift+A is not the selection's");
    KeyEventArgs plain{};
    plain.physical_key = PhysicalKey::a;
    require(!selection.key_down(nullptr, text, plain), "a plain key is not the selection's");
    KeyEventArgs copy{};
    copy.physical_key = PhysicalKey::c;
    copy.modifiers = Modifier::control;
    require(selection.key_down(nullptr, text, copy) && copy.handled, "Ctrl+C is the selection's");
    require(!selection.copy(nullptr, text), "a copy without host services reports that it did not copy");

    // A new layout keeps the offsets where they fit; a new page forgets them.
    SyntheticText shorter{};
    shorter.add("Hi", 0U, 0U);
    selection.index(shorter);
    require(selection.anchor() == 0U && selection.caret() == 2U, "index clamps the selection to the new text");
    selection.reset();
    require(!selection.has_selection() && selection.caret() == 0U && !selection.selecting(), "reset forgets it");
}

void copy_rules() {
    SyntheticText text{};
    // Group 0, prose, wrapped: "First line " / "wraps."
    text.add("First ", 0U, 0U);
    text.add("line ", 0U, 0U);
    text.add("wraps.", 1U, 0U);
    // Group 1, code: two lines, the first with trailing spaces.
    text.add("int a;  ", 2U, 1U, SelectableGroupKind::code);
    text.add("a = 1;", 3U, 1U, SelectableGroupKind::code);
    // Groups 2 and 3, table rows of three cells; the second row's first
    // cell is empty, so its pieces start at cell 1.
    text.add("Name ", 4U, 2U, SelectableGroupKind::table_row, 0U);
    text.add("Kind", 4U, 2U, SelectableGroupKind::table_row, 1U);
    text.add("Size", 4U, 2U, SelectableGroupKind::table_row, 2U);
    text.add("int", 5U, 3U, SelectableGroupKind::table_row, 1U);
    text.add("4", 5U, 3U, SelectableGroupKind::table_row, 2U);
    // Group 4, prose without a trailing space at its wrap: "a" / "b".
    text.add("a", 6U, 4U);
    text.add("b", 7U, 4U);
    LaidTextSelection selection{};
    selection.index(text);
    selection.select_all(text);
    const std::string all = selection.selected_text(text);
    const std::string expected = "First line wraps.\n\n"
                                 "int a;\n"
                                 "a = 1;\n\n"
                                 "Name\tKind\tSize\n"
                                 "\tint\t4\n\n"
                                 "a b";
    require(all == expected, "groups, code lines, table rows and wrapped prose join by the copy rules");

    // A part of one piece is that part only; a span from mid-piece to
    // mid-piece keeps its joints.
    selection.set(text, 1U, 4U);
    require(selection.selected_text(text) == "irs", "a part of a piece copies only that part");
    selection.set(text, 13U, 19U);
    require(selection.selected_text(text) == "aps.\n\nin", "a span across groups keeps its blank line");
    selection.set(text, 19U, 13U);
    require(selection.selected_text(text) == "aps.\n\nin", "a backward selection copies the same text");
    selection.set(text, 5U, 5U);
    require(selection.selected_text(text).empty(), "an empty selection copies nothing");
}

} // namespace

int main() {
    offsets_and_hit_testing();
    gestures();
    words_and_lines();
    select_all_and_keys();
    copy_rules();
    std::cout << "laid_text_selection_tests passed\n";
    return 0;
}
