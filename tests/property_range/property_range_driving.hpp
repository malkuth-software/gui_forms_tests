#pragma once

// The property-range engine's shared parts (STXC H3; ledger B9 P2): the
// registry's types, each property's boundary values, the headless drive
// (layout, paint, hit test, input) and the reread of every property. Used
// by property_range_tests.cpp (every door, resumable, with a cost report)
// and fuzz/property_range_fuzz.cpp (combinations under libFuzzer).
//
// Pass: every operation leaves the program sane, or the write ends it at
// once through fail_fast. A failure: an exception out of a layout, a paint,
// a hit test or an input; a reread that violates its descriptor
// (read_property_entry throws std::logic_error); undefined behaviour or a
// crash after the write (the sanitizers and the driver script). A value the
// write keeps outside the declared range is reported, not failed (the
// declared range says what is sane; nothing on a write checks it).

#include "src/controls/form_catalog/form_catalog.hpp"
#include "src/core/form_language/form_model/form_model.hpp"
#include "gui_forms/binding/property_range/property_range.hpp"
#include "gui_forms/binding/property_table/property_table.hpp"
#include "gui_forms/binding/property_type/property_type.hpp"
#include "gui_forms/binding/value/binding_value.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/events/input_events/input_events.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gui_forms::property_range {

// A painter that draws nothing: the paint walk runs, the pixels do not.
class NullPainter final : public Painter {
public:
    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    void fill_rect(Rect, Color) override {}
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    void draw_image(ImageId, Rect, double) override {}
};

inline constexpr Size window_size{320.0, 240.0};

// The registry's types a document can name and the loader can make, in
// registry order (the process's registry schema).
[[nodiscard]] inline std::vector<const form_language::FormSchemaType*> made_types() {
    const form_language::FormSchema& schema = form_catalog::process_registry_schema();
    std::vector<const form_language::FormSchemaType*> types;
    for (const form_language::FormSchemaType& type : schema.types) {
        if (type.create != nullptr) types.push_back(&type);
    }
    return types;
}

[[nodiscard]] inline bool numeric_kind(BindingValueKind kind) noexcept {
    const bool numeric = kind == BindingValueKind::number || kind == BindingValueKind::signed_integer ||
                         kind == BindingValueKind::unsigned_integer;
    return numeric;
}

// Whether the engine writes a property of this kind: every kind with a
// value form (an object or a collection has none to probe with).
[[nodiscard]] inline bool probed_kind(BindingValueKind kind) noexcept {
    const bool probed = kind != BindingValueKind::object && kind != BindingValueKind::collection &&
                        kind != BindingValueKind::null;
    return probed;
}

inline void add_number(std::vector<BindingValue>& values, double number) {
    values.push_back(BindingValue{number});
}

// The values around a declared bound: the bound, the nearest values past
// it, and one past it by a whole unit.
inline void add_bound_values(std::vector<BindingValue>& values, double bound, BindingValueKind kind) {
    if (!std::isfinite(bound) || std::fabs(bound) >= 9.0e15) return;
    if (kind == BindingValueKind::number) {
        add_number(values, bound);
        add_number(values, std::nextafter(bound, -std::numeric_limits<double>::infinity()));
        add_number(values, std::nextafter(bound, std::numeric_limits<double>::infinity()));
    }
    const std::int64_t whole = static_cast<std::int64_t>(bound);
    values.push_back(BindingValue{whole - 1});
    values.push_back(BindingValue{whole});
    values.push_back(BindingValue{whole + 1});
}

// The boundary values of one property, from its descriptor alone, so a
// case number names the same case in every run. `full` adds the values
// the integration run leaves to the nightly run.
[[nodiscard]] inline std::vector<BindingValue> boundary_values(const PropertyDescriptor& descriptor, bool full) {
    std::vector<BindingValue> values;
    const BindingValueKind kind = descriptor.kind;
    const double infinity = std::numeric_limits<double>::infinity();
    values.push_back(BindingValue{});
    if (numeric_kind(kind)) {
        add_number(values, std::numeric_limits<double>::quiet_NaN());
        add_number(values, infinity);
        add_number(values, -infinity);
        add_number(values, 1.0e308);
        add_number(values, -1.0e308);
        values.push_back(BindingValue{std::int64_t{-1}});
        values.push_back(BindingValue{std::numeric_limits<std::int64_t>::max()});
        values.push_back(BindingValue{std::numeric_limits<std::uint64_t>::max()});
        values.push_back(BindingValue{std::string("1e400")});
        const PropertyRangeBounds* bounds = descriptor.range.bounds();
        if (bounds != nullptr) {
            add_bound_values(values, (*bounds).minimum, kind);
            add_bound_values(values, (*bounds).maximum, kind);
        }
        if (full) {
            values.push_back(BindingValue{std::int64_t{0}});
            values.push_back(BindingValue{std::int64_t{1}});
            values.push_back(BindingValue{std::int64_t{2}});
            values.push_back(BindingValue{std::int64_t{63}});
            values.push_back(BindingValue{std::int64_t{64}});
            values.push_back(BindingValue{std::int64_t{1000000}});
            values.push_back(BindingValue{std::int64_t{std::numeric_limits<std::int32_t>::max()} + 1});
            values.push_back(BindingValue{std::int64_t{std::numeric_limits<std::int32_t>::min()} - 1});
            values.push_back(BindingValue{std::numeric_limits<std::int64_t>::min()});
            values.push_back(BindingValue{std::uint64_t{std::numeric_limits<std::uint32_t>::max()} + 1U});
            add_number(values, std::numeric_limits<double>::denorm_min());
            add_number(values, -0.0);
            add_number(values, 0.5);
            values.push_back(BindingValue{std::string("NaN")});
            values.push_back(BindingValue{std::string("-0")});
            values.push_back(BindingValue{true});
        }
    } else if (kind == BindingValueKind::boolean) {
        values.push_back(BindingValue{true});
        values.push_back(BindingValue{false});
        values.push_back(BindingValue{std::string("maybe")});
        values.push_back(BindingValue{std::int64_t{2}});
    } else if (kind == BindingValueKind::text) {
        values.push_back(BindingValue{std::string()});
        values.push_back(BindingValue{std::string(70000U, 'W')});
        values.push_back(BindingValue{std::string("\xff\xfe")});
        values.push_back(BindingValue{std::string("a\0b", 3U)});
        values.push_back(BindingValue{std::string("\n\t\r")});
        if (full) {
            values.push_back(BindingValue{std::string("\xc0\xaf")});
            values.push_back(BindingValue{std::string("\xed\xa0\x80")});
            values.push_back(BindingValue{std::string("\xf4\x90\x80\x80")});
            values.push_back(BindingValue{std::string("e\xcc\x81\xd7\xa9\xd7\x9c")});
            values.push_back(BindingValue{std::string(4096U, '(')});
            values.push_back(BindingValue{std::string("&mnemonic&&")});
        }
    } else if (kind == BindingValueKind::enumeration) {
        values.push_back(BindingValue{std::numeric_limits<std::int64_t>::max()});
        values.push_back(BindingValue{std::int64_t{-1}});
        values.push_back(BindingValue{std::string("no-such-choice")});
        if (descriptor.enumeration != nullptr) {
            std::int64_t largest = 0;
            std::int64_t every = 0;
            for (const PropertyEnumChoice& choice : (*descriptor.enumeration).choices) {
                if (choice.value > largest) largest = choice.value;
                every = every | choice.value;
                if (full) values.push_back(BindingValue{choice.value});
            }
            values.push_back(BindingValue{largest + 1});
            values.push_back(BindingValue{every});
        }
    } else if (kind == BindingValueKind::point) {
        values.push_back(BindingValue{Point{std::numeric_limits<double>::quiet_NaN(), 0.0}});
        values.push_back(BindingValue{Point{infinity, infinity}});
        values.push_back(BindingValue{Point{-1.0e308, 1.0e308}});
    } else if (kind == BindingValueKind::size) {
        values.push_back(BindingValue{Size{-1.0, -1.0}});
        values.push_back(BindingValue{Size{std::numeric_limits<double>::quiet_NaN(), 1.0}});
        values.push_back(BindingValue{Size{1.0e308, 1.0e308}});
        values.push_back(BindingValue{Size{0.0, 0.0}});
    } else if (kind == BindingValueKind::rectangle) {
        values.push_back(BindingValue{Rect{0.0, 0.0, -5.0, -5.0}});
        values.push_back(BindingValue{Rect{1.0e308, 1.0e308, 1.0e308, 1.0e308}});
        values.push_back(BindingValue{Rect{-1.0e308, -1.0e308, 1.0, 1.0}});
    } else if (kind == BindingValueKind::insets) {
        values.push_back(BindingValue{Insets{-1.0e9, -1.0e9, -1.0e9, -1.0e9}});
        values.push_back(BindingValue{Insets{1.0e308, 1.0e308, 1.0e308, 1.0e308}});
        values.push_back(BindingValue{Insets{-1.0, -1.0, -1.0, -1.0}});
    } else if (kind == BindingValueKind::color) {
        values.push_back(BindingValue{Color::rgba(0, 0, 0, 0)});
        values.push_back(BindingValue{Color::rgba(255, 255, 255, 255)});
    } else if (kind == BindingValueKind::font) {
        FontSpec zero{};
        zero.size = 0.0;
        values.push_back(BindingValue{zero});
        FontSpec huge{};
        huge.size = 1.0e9;
        huge.letter_spacing = 1.0e308;
        values.push_back(BindingValue{huge});
        FontSpec heavy{};
        heavy.weight = std::numeric_limits<std::uint16_t>::max();
        heavy.letter_spacing = -1.0e308;
        values.push_back(BindingValue{heavy});
    } else if (kind == BindingValueKind::image) {
        values.push_back(BindingValue{ImageId{0U}});
        values.push_back(BindingValue{ImageId{std::numeric_limits<std::uint64_t>::max()}});
        values.push_back(BindingValue{std::numeric_limits<std::uint64_t>::max()});
    }
    return values;
}

// Hosts `control` in a window: under a panel when it can be a child,
// alone when it is a root. Null when neither takes it (a top-level type
// that refuses both); the engine then writes and rereads it unhosted.
[[nodiscard]] inline std::unique_ptr<Window> host(const std::shared_ptr<Control>& control) {
    std::unique_ptr<Window> window;
    try {
        const std::shared_ptr<Panel> root = make_control<Panel>(StableId("engine.root"));
        (*root).add_child(control);
        window = std::make_unique<Window>(root, window_size);
    } catch (const std::exception&) {
        window.reset();
    }
    if (window) return window;
    try {
        window = std::make_unique<Window>(control, window_size);
    } catch (const std::exception&) {
        window.reset();
    }
    return window;
}

inline void layout_and_paint(Window& window) {
    window.perform_layout();
    NullPainter painter;
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, window_size.width, window_size.height}));
}

inline void hit_everywhere(Window& window) {
    const Point places[] = {
        Point{window_size.width / 2.0, window_size.height / 2.0},
        Point{0.0, 0.0},
        Point{window_size.width - 1.0, window_size.height - 1.0},
        Point{-5.0, -5.0},
        Point{1.0e9, 1.0e9},
    };
    for (const Point& place : places) static_cast<void>(window.hit_test(place));
}

inline void press_key(Window& window, std::uint32_t key) {
    KeyEvent down{};
    down.action = KeyAction::down;
    down.physical_key = key;
    static_cast<void>(window.dispatch_key(down));
    KeyEvent up{};
    up.action = KeyAction::up;
    up.physical_key = key;
    static_cast<void>(window.dispatch_key(up));
}

inline void pointer(Window& window, PointerAction action, PointerButton button, Point position) {
    PointerEvent event{};
    event.action = action;
    event.button = button;
    event.position = position;
    if (action == PointerAction::wheel) event.wheel_delta = Point{0.0, -3.0};
    static_cast<void>(window.dispatch_pointer(event));
}

// A short sequence a user could make: into the control, a click, a wheel,
// the keys that move, press and leave, and typed text.
inline void drive_input(Window& window) {
    const Point centre{window_size.width / 2.0, window_size.height / 2.0};
    pointer(window, PointerAction::move, PointerButton::none, centre);
    pointer(window, PointerAction::down, PointerButton::primary, centre);
    pointer(window, PointerAction::up, PointerButton::primary, centre);
    pointer(window, PointerAction::wheel, PointerButton::none, centre);
    const std::uint32_t keys[] = {PhysicalKey::tab, PhysicalKey::right, PhysicalKey::down, PhysicalKey::end,
                                  PhysicalKey::space, PhysicalKey::enter, PhysicalKey::escape};
    for (const std::uint32_t key : keys) press_key(window, key);
    TextInputEvent typed{};
    typed.text_utf8 = "x";
    static_cast<void>(window.dispatch_text(typed));
    pointer(window, PointerAction::move, PointerButton::none, Point{-5.0, -5.0});
    pointer(window, PointerAction::leave, PointerButton::none, Point{-5.0, -5.0});
}

// The current value of `owner`'s property `name` as a number, or NaN when
// it has none (a range's bounding property).
[[nodiscard]] inline double property_number(const Component& owner, std::string_view name) {
    if (name.empty()) return std::numeric_limits<double>::quiet_NaN();
    const PropertyEntry* entry = find_property_entry(owner, name);
    if (entry == nullptr || (*entry).read == nullptr) return std::numeric_limits<double>::quiet_NaN();
    const std::optional<BindingValue> value = read_property_entry(owner, *entry);
    if (!value) return std::numeric_limits<double>::quiet_NaN();
    // A count property is a collection: its count is the bound.
    const PropertyCollectionValue* items = std::get_if<PropertyCollectionValue>(&*value);
    if (items != nullptr) {
        const PropertyCollectionData* data = (*items).data();
        const double count = data == nullptr ? 0.0 : static_cast<double>((*data).items.size());
        return count;
    }
    const std::optional<double> number = as_type(*value, types::float64);
    const double known = number.value_or(std::numeric_limits<double>::quiet_NaN());
    return known;
}

// One reread's findings: the reads that violated their descriptors
// (failures) and the values kept outside their declared ranges (reported).
struct RereadFindings final {
    std::vector<std::string> violations;
    std::vector<std::string> outside_range;
};

// Reads every readable property of `owner` through its table. A read that
// throws violates its descriptor: a broken invariant.
inline void reread_all(const Component& owner, std::string_view type_name, RereadFindings& findings) {
    for (const PropertyEntry& entry : owner.property_table()) {
        if (entry.read == nullptr) continue;
        std::optional<BindingValue> value;
        try {
            value = read_property_entry(owner, entry);
        } catch (const std::exception& error) {
            findings.violations.push_back(std::string(type_name) + "." + std::string(entry.name) +
                                          ": the read violates its descriptor: " + error.what());
            continue;
        }
        if (!value) continue;
        const PropertyDescriptor& descriptor = entry.describe();
        const PropertyRangeBounds* bounds = descriptor.range.bounds();
        if (bounds == nullptr || !numeric_kind(descriptor.kind)) continue;
        const std::optional<double> number = as_type(*value, types::float64);
        if (!number) continue;
        const double minimum = property_number(owner, (*bounds).minimum_property);
        const double maximum = property_number(owner, (*bounds).maximum_property);
        if (!value_within_bounds(*bounds, *number, minimum, maximum)) {
            findings.outside_range.push_back(std::string(type_name) + "." + std::string(entry.name) + " = " +
                                             binding_value_to_string(*value));
        }
    }
}

// The optimisation divergence job's per-case lines (tools/divergence/
// divergence_builds.py, docs/divergence_builds.md): `<key>` TAB what the
// case did, appended and flushed one line at a time, so the lines written
// before a fail_fast or a crash stay for the next resumed run to follow.
// The job compares the files of three builds of the same sources; nothing
// written here may depend on an address or the time.
class DigestFile final {
public:
    // No file, and every line a no-op, for an empty path.
    explicit DigestFile(const std::string& path) {
        if (!path.empty()) file_ = std::fopen(path.c_str(), "a");
    }
    DigestFile(const DigestFile&) = delete;
    DigestFile& operator=(const DigestFile&) = delete;
    ~DigestFile() {
        if (file_ != nullptr) static_cast<void>(std::fclose(file_));
    }

    [[nodiscard]] bool open() const noexcept { return file_ != nullptr; }

    void line(std::string_view key, std::string_view value) {
        if (file_ == nullptr) return;
        std::string written;
        written.reserve(key.size() + value.size() + 2U);
        append_plain(written, key);
        written += '\t';
        append_plain(written, value);
        written += '\n';
        static_cast<void>(std::fwrite(written.data(), 1U, written.size(), file_));
        static_cast<void>(std::fflush(file_));
    }

private:
    // Tabs and line ends become spaces: one case, one line.
    static void append_plain(std::string& into, std::string_view text) {
        for (const char character : text) {
            const bool breaks = character == '\t' || character == '\n' || character == '\r';
            into += breaks ? ' ' : character;
        }
    }

    std::FILE* file_{nullptr};
};

// FNV-1a over `bytes`, as sixteen hex digits: a rendered frame's digest.
[[nodiscard]] inline std::string bytes_digest(std::span<const std::byte> bytes) {
    std::uint64_t digest = 0xcbf29ce484222325ULL;
    for (const std::byte byte : bytes) digest = (digest ^ std::to_integer<std::uint64_t>(byte)) * 0x100000001b3ULL;
    char text[17]{};
    static_cast<void>(std::snprintf(text, sizeof(text), "%016llx", static_cast<unsigned long long>(digest)));
    std::string result(text);
    return result;
}

} // namespace gui_forms::property_range
