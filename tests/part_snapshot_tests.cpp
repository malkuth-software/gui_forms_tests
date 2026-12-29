// The part snapshot (structure refactor, stage 0.4): what every stock
// control publishes about its parts, its hit regions and its semantics, as
// one text compared whole with a committed golden. Stages that make a
// control's paint routine and its published part geometry one retained
// list, and that move the state a control publishes, must leave this text
// unchanged unless the owner decided a change; the golden is then written
// again in the same commit as that decision.
//
// For every row of stock_specimens() (the toolkit's catalogue of one
// instance of every stock control type, made, put in a window and presented
// as gui_forms_offscreen_capture_tests makes them), in each of six states,
// one record of:
// - the subject's published part geometry (fill_part_geometry): each
//   declared part's name, role, bounds and states, in declaration order,
//   and the same for each realized item (at most snapshot_item_limit);
// - hit testing at a lattice of 9 by 9 points over the subject, inset by
//   half a lattice step from each edge: the control Window::hit_test answers
//   and the subject's present parts whose bounds hold the point. Window's
//   hit test answers a control; no public or test-visible call answers a
//   part for every control (the engine's hit_region needs the part's visual
//   family, which published geometry does not carry), so parts are matched
//   by their published bounds;
// - the window's semantic snapshot: each node's role, stable ID, name,
//   value, bounds, state flags and actions, and its children, depth first.
// The states are rest; hot (the pointer moved over the subject); pressed
// (moved over and the primary button pressed); focused (the semantic focus
// action); disabled (`enabled` false); and checked or selected (the
// semantic press for a control that declares checked, else the semantic
// select for one that declares selected). The pointer point and the state
// routes are the specimen sheet's (tests/specimen/specimen_sheet.cpp), so
// that the input a state takes is real input, which later stages reroute.
// A state a control refuses records that it was refused.
//
//   gui_forms_part_snapshot_tests                   compares both themes
//   gui_forms_part_snapshot_tests --write           writes GUI.Theme only
//   gui_forms_part_snapshot_tests --write-prototype writes the prototype only
//
// Preserve the earlier stock_part_snapshot.txt when adding the new
// default. The same input, fixed text metrics, manual clock and 1/64-unit
// rounding apply to both themes. Each specimen has a fresh window.

// Execution context: one thread, the windows' UI thread; no host session.

#include "gui_forms/anatomy/types/anatomy_types.hpp"
#include "gui_forms/theme/gui_forms_theme/gui_forms_theme.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/stock_specimens.hpp"
#include "gui_forms/engine/motion_clock/motion_clock.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/presentation/presentation_types.hpp"
#include "gui_forms/scheduler/types/scheduler_types.hpp"
#include "gui_forms/semantics/types/semantic_types.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/typography/types/typography_types.hpp"
#include "gui_forms/window/window.hpp"
#include "support/clip_tracking_painter.hpp"
#include "support/test_paths.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {
using namespace gui_forms;

// -- what is recorded ------------------------------------------------------------

enum class SnapshotState : std::uint8_t { rest, hot, pressed, focused, disabled, toggled };

constexpr std::array<SnapshotState, 6U> snapshot_states{SnapshotState::rest,    SnapshotState::hot,
                                                        SnapshotState::pressed, SnapshotState::focused,
                                                        SnapshotState::disabled, SnapshotState::toggled};

// The lattice of hit-test points: lattice_size by lattice_size over the
// subject, each at the centre of its cell.
constexpr std::size_t lattice_size = 9U;
// The realized items recorded per control: a list realizes one item per
// visible row, a few dozen at most at a specimen's size.
constexpr std::size_t snapshot_item_limit = 64U;
// The legend's one-character names for a lattice's distinct answers; an
// answer past these is named by its number.
constexpr std::string_view legend_names = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

// Deterministic text metrics: each byte is half the font size wide.
class FixedMetrics final : public TextMetricsProvider {
public:
    ResolvedTextLayout resolve_text_layout_utf8(std::string_view utf8, FontSpec font) override {
        ResolvedTextLayout layout{};
        layout.effective_font = font;
        layout.logical_size = {static_cast<double>(utf8.size()) * font.size * 0.5, font.size * 1.3};
        layout.ascent = font.size;
        layout.descent = font.size * 0.3;
        return layout;
    }
};

// A motion clock's time that stays where it is: nothing in a record moves
// with the wall clock.
class ManualTime final : public MotionTimeSource {
public:
    [[nodiscard]] FrameTime now() const noexcept override { return time; }
    FrameTime time{std::chrono::seconds(1000)};
};

// A stable ID for a specimen of `control_id`: anatomy ids join words with
// '_', which stable IDs refuse, so they become '-' (as
// gui_forms_offscreen_capture_tests names them).
StableId specimen_id(std::string_view control_id) {
    std::string segment(control_id);
    std::replace(segment.begin(), segment.end(), '_', '-');
    StableId id("specimen." + segment);
    return id;
}

// -- text ----------------------------------------------------------------------------

// `value` rounded to 1/64 of a unit, half up, printed exactly (a multiple of
// 1/64 has at most six decimals) without trailing zeros.
std::string number(double value) {
    if (std::isnan(value)) return "nan";
    if (std::fabs(value) > 1.0e12) return value > 0.0 ? "huge" : "-huge";
    const double sixty_fourths = std::floor(value * 64.0 + 0.5);
    const std::int64_t whole = static_cast<std::int64_t>(sixty_fourths);
    if (whole == 0) return "0";
    char buffer[48]{};
    std::snprintf(buffer, sizeof(buffer), "%.6f", static_cast<double>(whole) / 64.0);
    std::string text(buffer);
    while (!text.empty() && text.back() == '0') text.pop_back();
    if (!text.empty() && text.back() == '.') text.pop_back();
    return text;
}

// `value`'s low `digits` hexadecimal digits, most significant first.
std::string hex_text(std::uint32_t value, std::size_t digits) {
    constexpr std::string_view hex_digits = "0123456789abcdef";
    std::string text(digits, '0');
    std::uint32_t rest = value;
    for (std::size_t index = digits; index > 0U; --index) {
        text[index - 1U] = hex_digits[rest & 0xFU];
        rest = rest >> 4U;
    }
    return text;
}

std::string rect_text(Rect rect) {
    const std::string text =
        number(rect.x) + "," + number(rect.y) + " " + number(rect.width) + "x" + number(rect.height);
    return text;
}

// `text` in double quotes, with quotes, backslashes and control bytes
// escaped, so that a record stays one line.
std::string quoted_text(std::string_view text) {
    std::string result = "\"";
    for (const char character : text) {
        const std::uint8_t byte = static_cast<std::uint8_t>(character);
        if (character == '"' || character == '\\') {
            result += '\\';
            result += character;
        } else if (character == '\n') {
            result += "\\n";
        } else if (byte < 0x20U || byte == 0x7FU) {
            result += "\\x" + hex_text(static_cast<std::uint32_t>(byte), 2U);
        } else {
            result += character;
        }
    }
    result += "\"";
    return result;
}

// The standard states in `states` by name, in the enumeration's order, and
// its custom states as a bit mask.
std::string anatomy_states_text(AnatomyStateSet states) {
    std::string text = "{";
    bool first = true;
    for (std::size_t index = 0U; index < anatomy_state_count; ++index) {
        const AnatomyState state = static_cast<AnatomyState>(index);
        if (!states.contains(state)) continue;
        if (!first) text += ",";
        text += anatomy_state_name(state);
        first = false;
    }
    if (states.custom_bits() != 0U) {
        if (!first) text += ",";
        text += "custom:" + hex_text(static_cast<std::uint32_t>(states.custom_bits()), 4U);
    }
    text += "}";
    return text;
}

std::string semantic_states_text(SemanticState states) {
    std::string text = "{";
    bool first = true;
    for (const SemanticState state : semantic_states) {
        if (!has_semantic_state(states, state)) continue;
        if (!first) text += ",";
        text += semantic_state_name(state);
        first = false;
    }
    text += "}";
    return text;
}

std::string actions_text(const std::vector<SemanticAction>& actions) {
    std::string text = "[";
    for (std::size_t index = 0U; index < actions.size(); ++index) {
        if (index > 0U) text += ",";
        text += semantic_action_name(actions[index]);
    }
    text += "]";
    return text;
}

// -- driving a state (the specimen sheet's routes) ------------------------------------

bool declares(const Control& control, AnatomyState state) {
    for (const AnatomyState declared : control.anatomy().states) {
        if (declared == state) return true;
    }
    return false;
}

void send_pointer(Window& window, PointerAction action, PointerButton button, Point position) {
    PointerEvent event{};
    event.action = action;
    event.button = button;
    event.position = position;
    static_cast<void>(window.dispatch_pointer(event));
}

// The point the pointer is driven to for hot and pressed: the control's
// centre when the control itself is hit there, else the first point of the
// lattice (row by row) that hits the control itself rather than a child or a
// sibling over it, else the centre.
Point own_point(Window& window, const Control::Ptr& control) {
    const Rect bounds = (*control).absolute_bounds();
    const Point centre{bounds.x + bounds.width * 0.5, bounds.y + bounds.height * 0.5};
    if (window.hit_test(centre) == control) return centre;
    const double steps = static_cast<double>(lattice_size);
    for (std::size_t row = 0U; row < lattice_size; ++row) {
        for (std::size_t column = 0U; column < lattice_size; ++column) {
            const Point point{bounds.x + bounds.width * (static_cast<double>(column) + 0.5) / steps,
                              bounds.y + bounds.height * (static_cast<double>(row) + 0.5) / steps};
            if (window.hit_test(point) == control) return point;
        }
    }
    return centre;
}

// The state's name before a control is known.
std::string_view base_state_name(SnapshotState state) noexcept {
    switch (state) {
    case SnapshotState::rest:
        return "rest";
    case SnapshotState::hot:
        return "hot";
    case SnapshotState::pressed:
        return "pressed";
    case SnapshotState::focused:
        return "focused";
    case SnapshotState::disabled:
        return "disabled";
    case SnapshotState::toggled:
        return "toggled";
    }
    // A state outside the enumeration has no name of its own.
    return "unknown";
}

// The state's name in the record: toggled is named by the state it shows.
std::string_view state_name(SnapshotState state, const Control& subject) {
    if (state != SnapshotState::toggled) return base_state_name(state);
    if (declares(subject, AnatomyState::checked)) return "checked";
    if (declares(subject, AnatomyState::selected)) return "selected";
    return "toggled";
}

// What putting the subject in a state came to.
enum class DriveOutcome : std::uint8_t { shown, refused, not_declared };

DriveOutcome drive(Window& window, const Control::Ptr& subject, SnapshotState state) {
    switch (state) {
    case SnapshotState::rest:
        return DriveOutcome::shown;
    case SnapshotState::hot:
        send_pointer(window, PointerAction::move, PointerButton::none, own_point(window, subject));
        return DriveOutcome::shown;
    case SnapshotState::pressed: {
        const Point target = own_point(window, subject);
        send_pointer(window, PointerAction::move, PointerButton::none, target);
        send_pointer(window, PointerAction::down, PointerButton::primary, target);
        return DriveOutcome::shown;
    }
    case SnapshotState::focused: {
        const bool focused =
            window.perform_semantic_action((*subject).runtime_id(), std::string_view(), SemanticAction::focus);
        return focused ? DriveOutcome::shown : DriveOutcome::refused;
    }
    case SnapshotState::disabled:
        (*subject).enabled = false;
        return DriveOutcome::shown;
    case SnapshotState::toggled: {
        const bool checks = declares(*subject, AnatomyState::checked);
        const bool selects = declares(*subject, AnatomyState::selected);
        if (!checks && !selects) return DriveOutcome::not_declared;
        const SemanticAction action = checks ? SemanticAction::press : SemanticAction::select;
        const bool done = window.perform_semantic_action((*subject).runtime_id(), std::string_view(), action);
        return done ? DriveOutcome::shown : DriveOutcome::refused;
    }
    }
    // A state outside the enumeration is not one the control declares.
    return DriveOutcome::not_declared;
}

// -- the record ---------------------------------------------------------------------

// One line per part of `declared`, from `geometry` (one record each).
void write_parts(std::string& text, std::string_view indent, std::span<const PartDeclaration> declared,
                 std::span<const PartGeometry> geometry) {
    for (std::size_t index = 0U; index < declared.size(); ++index) {
        const PartDeclaration& part = declared[index];
        const PartGeometry& published = geometry[index];
        text += indent;
        text += part.name;
        text += " ";
        text += part_role_name(part.role);
        if (published.present) {
            text += " " + rect_text(published.bounds) + " " + anatomy_states_text(published.states) + "\n";
        } else {
            text += " absent\n";
        }
    }
}

// The subject's own parts, then its realized items' parts. `buffer` is
// reused storage for one control's or item's records.
void write_part_geometry(std::string& text, const Control& subject, PartGeometryBuffer& buffer) {
    const ControlAnatomy& anatomy = subject.anatomy();
    text += "parts " + std::string(anatomy.control_id) + " " + anatomy_states_text(subject.anatomy_states()) + "\n";
    if (anatomy.parts.size() > maximum_control_parts) {
        text += "  more parts than maximum_control_parts\n";
        return;
    }
    buffer.count = anatomy.parts.size();
    const std::span<PartGeometry> own(buffer.geometry.data(), buffer.count);
    subject.fill_part_geometry(own);
    write_parts(text, "  ", anatomy.parts, buffer.parts());

    const std::size_t items = subject.realized_item_count();
    const std::size_t shown = std::min(items, snapshot_item_limit);
    text += "items " + std::to_string(items) + "\n";
    for (std::size_t item = 0U; item < shown; ++item) {
        const ItemSystemIndex system = subject.realized_item_system(item);
        if (system.value >= anatomy.item_systems.size()) {
            text += "  item " + std::to_string(item) + " names no declared item system\n";
            continue;
        }
        const ItemSystemDeclaration& declared = anatomy.item_systems[system.value];
        text += "  item " + std::to_string(item) + " " + std::string(declared.name) + " " +
                quoted_text(subject.realized_item_stable_id(item)) + " " +
                anatomy_states_text(subject.realized_item_anatomy_states(item)) + "\n";
        if (declared.parts.size() > maximum_control_parts) {
            text += "    more parts than maximum_control_parts\n";
            continue;
        }
        buffer.count = declared.parts.size();
        const std::span<PartGeometry> item_parts(buffer.geometry.data(), buffer.count);
        subject.fill_realized_item_geometry(item, item_parts);
        write_parts(text, "    ", declared.parts, buffer.parts());
    }
}

// What the window's hit test answers at `point`, named for the record.
std::string hit_name(const Control::Ptr& hit, const Control::Ptr& subject) {
    if (hit == nullptr) return "none";
    if (hit == subject) return "self";
    const std::string name(((*hit).stable_id()).value());
    return name;
}

// The subject's present parts whose bounds hold `local` (the subject's
// coordinates), by name, in declaration order.
std::string parts_at(const ControlAnatomy& anatomy, std::span<const PartGeometry> geometry, Point local) {
    std::string text = "{";
    bool first = true;
    for (std::size_t index = 0U; index < geometry.size(); ++index) {
        const PartGeometry& part = geometry[index];
        if (!part.present) continue;
        const Rect bounds = part.bounds;
        const bool holds = local.x >= bounds.x && local.x < bounds.x + bounds.width && local.y >= bounds.y &&
                           local.y < bounds.y + bounds.height;
        if (!holds) continue;
        if (!first) text += ",";
        text += anatomy.parts[index].name;
        first = false;
    }
    text += "}";
    return text;
}

std::string legend_name(std::size_t index) {
    if (index < legend_names.size()) return std::string(1U, legend_names[index]);
    return "#" + std::to_string(index);
}

// The lattice: a legend of its distinct answers in the order first met, then
// one line per lattice row naming each point's answer.
void write_hits(std::string& text, Window& window, const Control::Ptr& subject, PartGeometryBuffer& buffer) {
    const Control& control = *subject;
    const ControlAnatomy& anatomy = control.anatomy();
    std::span<const PartGeometry> geometry{};
    if (anatomy.parts.size() <= maximum_control_parts) {
        buffer.count = anatomy.parts.size();
        const std::span<PartGeometry> own(buffer.geometry.data(), buffer.count);
        control.fill_part_geometry(own);
        geometry = buffer.parts();
    }
    const Rect bounds = control.absolute_bounds();
    const double steps = static_cast<double>(lattice_size);
    std::vector<std::string> answers;
    std::vector<std::size_t> cells;
    cells.reserve(lattice_size * lattice_size);
    for (std::size_t row = 0U; row < lattice_size; ++row) {
        for (std::size_t column = 0U; column < lattice_size; ++column) {
            const Point point{bounds.x + bounds.width * (static_cast<double>(column) + 0.5) / steps,
                              bounds.y + bounds.height * (static_cast<double>(row) + 0.5) / steps};
            const Point local{point.x - bounds.x, point.y - bounds.y};
            const std::string answer =
                hit_name(window.hit_test(point), subject) + " " + parts_at(anatomy, geometry, local);
            const std::vector<std::string>::const_iterator found =
                std::find(answers.begin(), answers.end(), answer);
            const std::size_t index = static_cast<std::size_t>(std::distance(answers.cbegin(), found));
            if (found == answers.cend()) answers.push_back(answer);
            cells.push_back(index);
        }
    }
    text += "hit " + rect_text(bounds) + "\n";
    for (std::size_t index = 0U; index < answers.size(); ++index) {
        text += "  " + legend_name(index) + " = " + answers[index] + "\n";
    }
    for (std::size_t row = 0U; row < lattice_size; ++row) {
        text += " ";
        for (std::size_t column = 0U; column < lattice_size; ++column) {
            text += " " + legend_name(cells[row * lattice_size + column]);
        }
        text += "\n";
    }
}

// One line for `node`, then its children one level deeper. The walk stops
// at maximum_control_tree_depth levels, the deepest a control tree nests,
// which bounds the recursion; a node there with children records how many
// it leaves out.
void write_node(std::string& text, const SemanticNode& node, std::size_t depth) {
    const std::string indent(2U + depth * 2U, ' ');
    text += indent + semantic_role_name(node.role) + " " + quoted_text(node.stable_id) + " name=" + quoted_text(node.name) +
            " value=" + quoted_text(node.value) + " " + rect_text(node.bounds) + " " +
            semantic_states_text(node.states) + " " + actions_text(node.actions) + "\n";
    if (node.children.empty()) return;
    if (depth + 1U >= maximum_control_tree_depth) {
        text += indent + "  (" + std::to_string(node.children.size()) + " children below the depth limit)\n";
        return;
    }
    for (const SemanticNode& child : node.children) {
        write_node(text, child, depth + 1U);
    }
}

void write_semantics(std::string& text, Window& window) {
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    text += "semantics " + std::to_string(snapshot.node_count) + "\n";
    for (const SemanticNode& root : snapshot.roots) {
        write_node(text, root, 0U);
    }
}

enum class Appearance : std::uint8_t { current, prototype };

// The record of `row` in `state`, in a fresh instance and window. The
// metrics, time and painter are declared before the window that borrows
// them, so they outlive it.
void write_record(std::string& text, const StockSpecimen& row, SnapshotState state, PartGeometryBuffer& buffer,
                  Appearance appearance) {
    const StockSpecimenInstance instance = make_stock_specimen(row, specimen_id(row.control_id));
    FixedMetrics metrics{};
    ManualTime time{};
    test_support::ClipTrackingPainter painter{};
    Window window(instance.root, row.size);
    if (appearance == Appearance::prototype) {
        window.set_theme(gui_forms_theme());
    }
    window.set_text_metrics_provider(&metrics);
    window.motion_clock().set_time_source(&time);
    window.set_active(true);
    PresentationSettings settings = window.presentation_settings();
    settings.reduced_motion = true;
    settings.ambient_motion = false;
    window.set_presentation_settings(settings);
    window.perform_layout();
    present_stock_specimen(row, instance, window);
    const DriveOutcome outcome = drive(window, instance.subject, state);
    window.perform_layout();
    static_cast<void>(window.paint(painter));

    text += "== " + std::string(row.control_id) + " " + std::string(state_name(state, *instance.subject));
    if (outcome == DriveOutcome::not_declared) {
        text += ": not declared\n";
        return;
    }
    text += outcome == DriveOutcome::refused ? ": refused\n" : "\n";
    write_part_geometry(text, *instance.subject, buffer);
    write_hits(text, window, instance.subject, buffer);
    write_semantics(text, window);
}

// -- the golden ---------------------------------------------------------------------

// The file's bytes in `contents`; false when it cannot be read.
bool read_file(const std::filesystem::path& path, std::string& contents) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return false;
    contents.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    return true;
}

// The line of `text` starting at `offset`, without its end (a carriage
// return before the newline is dropped too, so that a checkout with Windows
// line ends compares equal); `offset` moves past it.
std::string_view next_line(std::string_view text, std::size_t& offset) {
    const std::size_t end = text.find('\n', offset);
    const std::size_t stop = end == std::string_view::npos ? text.size() : end;
    std::string_view line = text.substr(offset, stop - offset);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1U);
    offset = end == std::string_view::npos ? text.size() : end + 1U;
    return line;
}

// Compares the two texts line by line; on the first difference prints it
// with the record (control and state) it belongs to and returns false.
bool same_as_golden(std::string_view golden, std::string_view actual) {
    std::size_t golden_offset = 0U;
    std::size_t actual_offset = 0U;
    std::size_t line_number = 0U;
    std::string_view record = "(before the first record)";
    while (golden_offset < golden.size() || actual_offset < actual.size()) {
        const bool golden_ended = golden_offset >= golden.size();
        const bool actual_ended = actual_offset >= actual.size();
        const std::string_view expected = golden_ended ? std::string_view() : next_line(golden, golden_offset);
        const std::string_view found = actual_ended ? std::string_view() : next_line(actual, actual_offset);
        line_number = line_number + 1U;
        if (found.substr(0U, 3U) == "== ") record = found.substr(3U);
        if (golden_ended == actual_ended && expected == found) continue;
        std::cerr << "gui_forms_part_snapshot_tests: differs from the golden at line " << line_number << " ("
                  << record << ")\n"
                  << "  golden: " << (golden_ended ? std::string_view("(end of file)") : expected) << "\n"
                  << "  actual: " << (actual_ended ? std::string_view("(end of file)") : found) << "\n"
                  << "See the test header for the separate update commands.\n";
        return false;
    }
    return true;
}

bool write_golden(const std::filesystem::path& path, std::string_view text) {
    std::error_code error{};
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) return false;
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) return false;
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
    return static_cast<bool>(stream);
}

int check_parts(Appearance appearance, bool write) {
    std::filesystem::path golden_path(GUI_FORMS_PART_SNAPSHOT_GOLDEN);
    if (appearance == Appearance::current) {
        golden_path.replace_filename("gui_theme_part_snapshot.txt");
    }
    std::cout << "Part geometry " << golden_path.filename().string() << '\n';
    std::string text{};
    PartGeometryBuffer buffer{};
    std::size_t records = 0U;
    std::string current = "(no record)";
    try {
        for (const StockSpecimen& row : stock_specimens()) {
            for (const SnapshotState state : snapshot_states) {
                current = std::string(row.control_id) + " " + std::string(base_state_name(state));
                write_record(text, row, state, buffer, appearance);
                records = records + 1U;
            }
        }
    } catch (const std::exception& error) {
        std::cerr << "gui_forms_part_snapshot_tests: " << current << ": " << error.what() << '\n';
        return 1;
    }
    const std::size_t lines = static_cast<std::size_t>(std::count(text.begin(), text.end(), '\n'));
    if (write) {
        if (!write_golden(golden_path, text)) {
            std::cerr << "gui_forms_part_snapshot_tests: cannot write " << golden_path.string() << '\n';
            return 1;
        }
        std::cout << "part snapshot: wrote " << records << " records, " << lines << " lines, to "
                  << golden_path.string() << '\n';
        return 0;
    }
    std::string golden{};
    if (!read_file(golden_path, golden)) {
        std::cerr << "gui_forms_part_snapshot_tests: golden missing (" << golden_path.string()
                  << "); see the test header for the update command\n";
        return 1;
    }
    if (!same_as_golden(golden, text)) return 1;
    std::cout << "part snapshot: " << stock_specimens().size() << " specimens, " << records << " records, " << lines
              << " lines, equal to the golden\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--write") {
        const int result = check_parts(Appearance::current, true);
        return result;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--write-prototype") {
        const int result = check_parts(Appearance::prototype, true);
        return result;
    }
    const int current = check_parts(Appearance::current, false);
    const int previous = check_parts(Appearance::prototype, false);
    const int result = current == 0 && previous == 0 ? 0 : 1;
    return result;
}
