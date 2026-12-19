// The property-range engine (STXC H3; ledger B9 P2): boundary values through
// every door, then layout, paint, hit test and input, then a reread of every
// property. Pass: sane, or an immediate fail_fast in the write. A failure:
// undefined behaviour (the sanitize kind's ASan and UBSan), a broken
// invariant (a read that violates its descriptor), or a later crash (an
// exception or an abort after the write).
//
// Modes:
//   ranges   every numeric table property of every registry type declares
//            its range (the run-time side of tools/check_property_ranges.py).
//   engine [--progress FILE] [--start N] [--limit N] [--full] [--shard K/N] [--digest FILE]
//            the cases from N on. --shard K/N runs only the registry types
//            whose index modulo N is K (0 <= K < N), so each of N ctest
//            tests stays well inside the 60 s test watchdog and the owner's
//            one-minute test budget on a two-core machine; case numbers
//            count every type in every shard, so --start and the progress
//            file mean the same case either way. Before each phase the program writes
//            "<case> <phase>" to FILE, so cmake/property_range_engine.cmake
//            can tell a fail_fast in the write (pass: it resumes at the next
//            case) from one in a later phase (failure). --full adds the
//            values and doors the integration run leaves to the nightly run.
//            Prints a per-operation cost report, which never fails.
//            --digest FILE appends one line per case, `<case>` TAB its label,
//            whether the write was kept, the value read back, and the
//            failures it added (property_range::DigestFile), for the
//            optimisation divergence job.
//
// Doors: the table write (write_property_entry), the C++ member API
// (Control::set_property_value), the form loader (a generated document
// loaded with load_form_document_window) and the C ABI (gf objects.create,
// properties.set and get) where the build has it (GUI_FORMS_PROPERTY_RANGE_ABI).
// MCP reaches properties only through the act tool's set_value, which writes
// the accessibility value, not a property by name; it has no door here.

#include "property_range_driving.hpp"

#include "gui_forms/binding/property_type/property_type.hpp"
#include "gui_forms/forms/form_documents/form_documents.hpp"

#if defined(GUI_FORMS_PROPERTY_RANGE_ABI)
#include "gui_forms/c/gf_abi.h"
#endif

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#if !defined(_WIN32)
#include <sys/stat.h>
#include <sys/types.h>
#endif

namespace {

using namespace gui_forms;
using gui_forms::property_range::RereadFindings;

enum class Door : std::uint8_t {
    table,
    member,
    form,
    c_abi,
};

[[nodiscard]] const char* door_name(Door door) noexcept {
    if (door == Door::table) return "table";
    if (door == Door::member) return "member";
    if (door == Door::form) return "form";
    return "c_abi";
}

enum class Phase : std::uint8_t {
    create,
    prepare,
    write,
    read,
    layout,
    paint,
    hit,
    input,
    settle,
    reread,
    teardown,
};

inline constexpr std::size_t phase_count = 11U;

[[nodiscard]] const char* phase_name(Phase phase) noexcept {
    constexpr std::array<const char*, phase_count> names{"create", "prepare", "write", "read",   "layout",  "paint",
                                                         "hit",    "input",   "settle", "reread", "teardown"};
    const char* name = names[static_cast<std::size_t>(phase)];
    return name;
}

// The case and phase in progress, rewritten in place before each phase and
// flushed, so it survives an abort. Unbuffered, so an abandoned stream has
// nothing left to flush. On POSIX it also notices when its descriptor stops
// naming its file: a case that closed a descriptor it did not own (the
// number then reused by another open). The first integration run lost its
// progress after case 14334 that way, or by a truncation; mark() reports
// the case after which the file was lost and reopens it.
class Progress final {
public:
    explicit Progress(const std::string& path) : path_(path) { open(); }
    Progress(const Progress&) = delete;
    Progress& operator=(const Progress&) = delete;
    ~Progress() {
        if (file_ != nullptr && healthy()) static_cast<void>(std::fclose(file_));
    }

    // Empty, or a description of the loss noticed at this mark.
    [[nodiscard]] std::string mark(std::uint64_t index, Phase phase) {
        if (file_ == nullptr) return std::string();
        std::string loss;
        if (!healthy()) {
            loss = "the progress file stopped naming its file after case " + std::to_string(last_index_) + " (" +
                   phase_name(last_phase_) + "): a descriptor closed or truncated by code that did not own it";
            // Abandoned, not closed: its descriptor number may be someone else's now.
            file_ = nullptr;
            open();
            if (file_ == nullptr) return loss;
        }
        static_cast<void>(std::fseek(file_, 0L, SEEK_SET));
        const int written = std::fprintf(file_, "%020llu %-8s\n", static_cast<unsigned long long>(index),
                                         phase_name(phase));
        if (written < 0 && loss.empty()) {
            loss = "the progress file refused a write after case " + std::to_string(last_index_);
        }
        last_index_ = index;
        last_phase_ = phase;
        return loss;
    }

private:
    void open() {
        if (path_.empty()) return;
        file_ = std::fopen(path_.c_str(), "w");
        if (file_ == nullptr) return;
        static_cast<void>(std::setvbuf(file_, nullptr, _IONBF, 0U));
#if !defined(_WIN32)
        struct stat described{};
        if (::fstat(::fileno(file_), &described) == 0) {
            device_ = described.st_dev;
            inode_ = described.st_ino;
        }
#endif
    }

    [[nodiscard]] bool healthy() const {
#if !defined(_WIN32)
        struct stat described{};
        if (::fstat(::fileno(file_), &described) != 0) return false;
        const bool same = described.st_dev == device_ && described.st_ino == inode_ && described.st_size >= 29;
        return same || last_index_ == UINT64_MAX;
#else
        return true;
#endif
    }

    std::string path_;
    std::FILE* file_{};
    std::uint64_t last_index_{UINT64_MAX};
    Phase last_phase_{Phase::create};
#if !defined(_WIN32)
    dev_t device_{};
    ino_t inode_{};
#endif
};

// One operation's cost over the run: a diagnostic, never a gate.
struct OperationCost final {
    std::uint64_t count{};
    std::uint64_t total_nanoseconds{};
    std::uint64_t slowest_nanoseconds{};
    std::string slowest_case;
};

struct EngineOptions final {
    std::string progress_path;
    std::uint64_t start{};
    std::uint64_t limit{UINT64_MAX};
    bool full{};
    // This run's shard of the registry types, of shard_count.
    std::uint64_t shard{};
    std::uint64_t shard_count{1U};
    std::string digest_path;
};

#if defined(GUI_FORMS_PROPERTY_RANGE_ABI)
struct AbiTables final {
    bool loaded{};
    gf_objects_table objects{};
    gf_properties_table properties{};
};

[[nodiscard]] gf_utf8_view view_of(std::string_view text) noexcept {
    gf_utf8_view view{};
    view.data = text.data();
    view.size = text.size();
    return view;
}

// The binding value as the C ABI's record; false for a form it has none of.
[[nodiscard]] bool abi_value(const BindingValue& value, gf_value& record) {
    record = gf_value{};
    record.struct_size = static_cast<std::uint32_t>(sizeof(record));
    if (std::holds_alternative<std::monostate>(value)) {
        record.kind = GF_VALUE_KIND_NULL;
    } else if (const bool* flag = std::get_if<bool>(&value)) {
        record.kind = GF_VALUE_KIND_BOOLEAN;
        record.boolean = *flag ? 1U : 0U;
    } else if (const std::int64_t* whole = std::get_if<std::int64_t>(&value)) {
        record.kind = GF_VALUE_KIND_SIGNED;
        record.signed_integer = *whole;
    } else if (const std::uint64_t* count = std::get_if<std::uint64_t>(&value)) {
        record.kind = GF_VALUE_KIND_UNSIGNED;
        record.unsigned_integer = *count;
    } else if (const double* number = std::get_if<double>(&value)) {
        record.kind = GF_VALUE_KIND_NUMBER;
        record.number = *number;
    } else if (const std::string* text = std::get_if<std::string>(&value)) {
        record.kind = GF_VALUE_KIND_TEXT;
        record.text = view_of(*text);
    } else if (const Point* point = std::get_if<Point>(&value)) {
        record.kind = GF_VALUE_KIND_POINT;
        record.point = gf_logical_point{(*point).x, (*point).y};
    } else if (const Size* size = std::get_if<Size>(&value)) {
        record.kind = GF_VALUE_KIND_SIZE;
        record.size = gf_logical_size{(*size).width, (*size).height};
    } else if (const Rect* rect = std::get_if<Rect>(&value)) {
        record.kind = GF_VALUE_KIND_RECTANGLE;
        record.rectangle = gf_logical_rect{(*rect).x, (*rect).y, (*rect).width, (*rect).height};
    } else if (const Insets* insets = std::get_if<Insets>(&value)) {
        record.kind = GF_VALUE_KIND_INSETS;
        record.insets = gf_logical_insets{(*insets).left, (*insets).top, (*insets).right, (*insets).bottom};
    } else if (const Color* color = std::get_if<Color>(&value)) {
        record.kind = GF_VALUE_KIND_COLOR;
        record.color = (std::uint32_t{(*color).red} << 24U) | (std::uint32_t{(*color).green} << 16U) |
                       (std::uint32_t{(*color).blue} << 8U) | std::uint32_t{(*color).alpha};
    } else if (const ImageId* image = std::get_if<ImageId>(&value)) {
        record.kind = GF_VALUE_KIND_IMAGE;
        record.unsigned_integer = (*image).value;
    } else {
        return false;
    }
    return true;
}
#endif

class Engine final {
public:
    explicit Engine(EngineOptions options)
        : options_(std::move(options)), progress_(options_.progress_path), digest_(options_.digest_path) {
        if (!options_.digest_path.empty() && !digest_.open()) {
            failures_.push_back("the digest file " + options_.digest_path + " could not be opened");
        }
#if defined(GUI_FORMS_PROPERTY_RANGE_ABI)
        const gf_status objects = gf_abi_get_table(GF_TABLE_OBJECTS, GF_ABI_MAJOR, GF_ABI_MINOR, &abi_.objects,
                                                   sizeof(abi_.objects));
        const gf_status properties = gf_abi_get_table(GF_TABLE_PROPERTIES, GF_ABI_MAJOR, GF_ABI_MINOR,
                                                      &abi_.properties, sizeof(abi_.properties));
        abi_.loaded = objects == GF_STATUS_OK && properties == GF_STATUS_OK;
        if (!abi_.loaded) failures_.push_back("the C ABI's objects and properties tables did not load");
#endif
    }

    // Runs the cases from options.start; the process status.
    int run() {
        const std::vector<const form_language::FormSchemaType*> types = property_range::made_types();
        for (std::size_t type_index = 0U; type_index < types.size(); ++type_index) {
            const form_language::FormSchemaType* const type = types[type_index];
            // Another shard's type is counted, not run.
            const bool mine = type_index % options_.shard_count == options_.shard;
            for (const PropertyEntry* entry : (*type).property_entries) {
                if (entry == nullptr || (*entry).write == nullptr) continue;
                const PropertyDescriptor& descriptor = (*entry).describe();
                if (!property_range::probed_kind(descriptor.kind)) continue;
                const std::vector<BindingValue> values = property_range::boundary_values(descriptor, options_.full);
                for (const BindingValue& value : values) {
                    run_doors(*type, *entry, descriptor, value, mine);
                    if (ran_ >= options_.limit) return finish();
                }
            }
        }
        return finish();
    }

private:
    void run_doors(const form_language::FormSchemaType& type, const PropertyEntry& entry,
                   const PropertyDescriptor& descriptor, const BindingValue& value, bool mine) {
        const std::array<Door, 4> doors{Door::table, Door::member, Door::form, Door::c_abi};
        for (const Door door : doors) {
            if (!door_applies(type, descriptor, value, door)) continue;
            const std::uint64_t index = next_case_++;
            if (!mine || index < options_.start || ran_ >= options_.limit) continue;
            ++ran_;
            label_ = std::to_string(index) + " " + type.name + "." + std::string(entry.name) + " = " +
                     shown(value) + " via " + door_name(door);
            // GUI_FORMS_PROPERTY_RANGE_TRACE names each case on stderr before
            // it runs, for a sweep that resumes past crashes.
            static const bool trace = std::getenv("GUI_FORMS_PROPERTY_RANGE_TRACE") != nullptr;
            if (trace) std::fprintf(stderr, "property-range case: %s\n", label_.c_str());
            const std::uint64_t accepted = accepted_;
            const std::uint64_t refused = refused_;
            const std::size_t failures = failures_.size();
            const std::size_t outside = outside_range_.size();
            last_read_.clear();
            if (door == Door::form) {
                run_form_case(index, type, entry, value);
            } else if (door == Door::c_abi) {
                run_abi_case(index, type, entry, value);
            } else {
                run_object_case(index, type, entry, value, door);
            }
            if (digest_.open()) write_digest(index, accepted, refused, failures, outside);
        }
    }

    // One --digest line: what case `index` did, from the counts before it.
    void write_digest(std::uint64_t index, std::uint64_t accepted, std::uint64_t refused, std::size_t failures,
                      std::size_t outside) {
        std::string value = label_ + " | kept " + std::to_string(accepted_ - accepted) + " refused " +
                            std::to_string(refused_ - refused) + " | read " + last_read_ + " | outside " +
                            std::to_string(outside_range_.size() - outside) + " | failures";
        for (std::size_t at = failures; at < failures_.size(); ++at) value += " ; " + failures_[at];
        digest_.line(std::to_string(index), value);
    }

    [[nodiscard]] bool door_applies(const form_language::FormSchemaType& type, const PropertyDescriptor& descriptor,
                                    const BindingValue& value, Door door) const {
        if (door == Door::table) return true;
        if (!type.holds_children) return false;
        if (door == Door::member) return options_.full || property_range::numeric_kind(descriptor.kind);
        if (door == Door::form) {
            const bool written = std::holds_alternative<std::string>(value) ||
                                 std::holds_alternative<std::int64_t>(value) ||
                                 std::holds_alternative<std::uint64_t>(value) ||
                                 std::holds_alternative<double>(value) || std::holds_alternative<bool>(value);
            const bool chosen = options_.full || property_range::numeric_kind(descriptor.kind) ||
                                descriptor.kind == BindingValueKind::enumeration;
            return written && chosen;
        }
#if defined(GUI_FORMS_PROPERTY_RANGE_ABI)
        return abi_.loaded;
#else
        return false;
#endif
    }

    // A value as the report shows it: long text by its length.
    [[nodiscard]] static std::string shown(const BindingValue& value) {
        const std::string* text = std::get_if<std::string>(&value);
        if (text != nullptr && (*text).size() > 32U) return "<text of " + std::to_string((*text).size()) + " bytes>";
        if (text != nullptr) return "\"" + *text + "\"";
        std::string written = binding_value_to_string(value);
        return written;
    }

    void mark(std::uint64_t index, Phase phase) {
        const std::string loss = progress_.mark(index, phase);
        if (!loss.empty()) failures_.push_back(loss);
        phase_ = phase;
        phase_started_ = std::chrono::steady_clock::now();
    }

    // Closes the phase in progress into its cost.
    void close_phase() {
        const std::chrono::steady_clock::duration spent = std::chrono::steady_clock::now() - phase_started_;
        const std::uint64_t nanoseconds = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(spent).count());
        OperationCost& cost = costs_[static_cast<std::size_t>(phase_)];
        ++cost.count;
        cost.total_nanoseconds += nanoseconds;
        if (nanoseconds > cost.slowest_nanoseconds) {
            cost.slowest_nanoseconds = nanoseconds;
            cost.slowest_case = label_;
        }
    }

    void fail(std::string_view what) {
        failures_.push_back(label_ + " (" + phase_name(phase_) + "): " + std::string(what));
    }

    // The phases after a write, on a hosted control. An exception out of any
    // of them is a later failure.
    void drive(std::uint64_t index, Window& window) {
        try {
            mark(index, Phase::layout);
            window.perform_layout();
            close_phase();
            mark(index, Phase::paint);
            property_range::NullPainter painter;
            static_cast<void>(window.paint(
                painter, Rect{0.0, 0.0, property_range::window_size.width, property_range::window_size.height}));
            close_phase();
            mark(index, Phase::hit);
            property_range::hit_everywhere(window);
            close_phase();
            mark(index, Phase::input);
            property_range::drive_input(window);
            close_phase();
            mark(index, Phase::settle);
            property_range::layout_and_paint(window);
            close_phase();
        } catch (const std::exception& error) {
            fail(error.what());
        }
    }

    void reread(std::uint64_t index, const Component& owner, const std::string& type_name) {
        mark(index, Phase::reread);
        RereadFindings found;
        property_range::reread_all(owner, type_name, found);
        close_phase();
        for (const std::string& violation : found.violations) fail(violation);
        for (std::string& outside : found.outside_range) outside_range_.push_back(std::move(outside));
    }

    void run_object_case(std::uint64_t index, const form_language::FormSchemaType& type, const PropertyEntry& entry,
                         const BindingValue& value, Door door) {
        mark(index, Phase::create);
        Component::Ptr object;
        try {
            object = (*type.create)(StableId("engine.target"));
        } catch (const std::exception& error) {
            fail(std::string("the type could not be made: ") + error.what());
            return;
        }
        close_phase();
        if (!object) return;
        const std::shared_ptr<Control> control = std::dynamic_pointer_cast<Control>(object);
        std::unique_ptr<Window> window;
        if (control) {
            mark(index, Phase::prepare);
            window = property_range::host(control);
            if (window) {
                try {
                    property_range::layout_and_paint(*window);
                } catch (const std::exception& error) {
                    fail(std::string("the unwritten control: ") + error.what());
                }
            }
            close_phase();
        }
        mark(index, Phase::write);
        try {
            if (door == Door::table) {
                write_property_entry(*object, entry, value);
            } else {
                (*control).set_property_value(entry.name, value);
            }
            ++accepted_;
        } catch (const std::exception&) {
            // Refused at the door, nothing changed: sane.
            ++refused_;
        }
        close_phase();
        mark(index, Phase::read);
        try {
            const std::optional<BindingValue> read = read_property_entry(*object, entry);
            last_read_ = read ? binding_value_to_string(*read) : std::string("(none)");
        } catch (const std::exception& error) {
            fail(std::string("the written property's read violates its descriptor: ") + error.what());
        }
        close_phase();
        if (window) drive(index, *window);
        reread(index, *object, type.name);
        mark(index, Phase::teardown);
        window.reset();
        object.reset();
        close_phase();
    }

    // Registered names are snake case; a document writes them kebab case.
    [[nodiscard]] static std::string kebab(std::string_view name) {
        std::string written(name);
        for (char& character : written) {
            if (character == '_') character = '-';
        }
        return written;
    }

    [[nodiscard]] static std::string xml_attribute(std::string_view text) {
        std::string escaped;
        escaped.reserve(text.size());
        for (const char character : text) {
            if (character == '&') escaped += "&amp;";
            else if (character == '<') escaped += "&lt;";
            else if (character == '>') escaped += "&gt;";
            else if (character == '"') escaped += "&quot;";
            else escaped += character;
        }
        return escaped;
    }

    void run_form_case(std::uint64_t index, const form_language::FormSchemaType& type, const PropertyEntry& entry,
                       const BindingValue& value) {
        const std::string* text = std::get_if<std::string>(&value);
        const std::string written = text != nullptr ? *text : binding_value_to_string(value);
        const std::string document = "<form xmlns=\"urn:gui-forms:form:1\" id=\"engine\">\n"
                                     "  <panel id=\"engine.root\">\n"
                                     "    <" + kebab(type.name) + " id=\"engine.target\" " + kebab(entry.name) +
                                     "=\"" + xml_attribute(written) + "\"/>\n"
                                     "  </panel>\n"
                                     "</form>\n";
        mark(index, Phase::write);
        FormDocumentWindow loaded;
        try {
            loaded = load_form_document_window(FormDocumentSchema::registry(), "engine.form", 11U, document.data(),
                                               document.size());
        } catch (const std::exception&) {
            ++refused_;
            close_phase();
            return;
        }
        close_phase();
        Window* window = loaded.window();
        if (window == nullptr) {
            ++refused_;
            return;
        }
        ++accepted_;
        drive(index, *window);
        const ControlLookup target = (*window).control("engine.target");
        if (target.control) reread(index, *target.control, type.name);
        mark(index, Phase::teardown);
        loaded = FormDocumentWindow{};
        close_phase();
    }

    void run_abi_case(std::uint64_t index, const form_language::FormSchemaType& type, const PropertyEntry& entry,
                      const BindingValue& value) {
#if defined(GUI_FORMS_PROPERTY_RANGE_ABI)
        gf_value record{};
        if (!abi_value(value, record)) return;
        mark(index, Phase::create);
        gf_object object = 0U;
        const gf_status created = (*abi_.objects.create)(view_of(type.name), view_of("engine.abi"), &object);
        close_phase();
        if (created != GF_STATUS_OK || object == 0U) return;
        mark(index, Phase::write);
        const gf_status set = (*abi_.properties.set)(object, view_of(entry.name), &record);
        if (set == GF_STATUS_OK) ++accepted_;
        else ++refused_;
        close_phase();
        mark(index, Phase::read);
        gf_value read{};
        read.struct_size = static_cast<std::uint32_t>(sizeof(read));
        std::array<char, 256> buffer{};
        std::uint64_t required = 0U;
        const gf_status got = (*abi_.properties.get)(object, view_of(entry.name), &read, buffer.data(),
                                                     buffer.size(), &required);
        last_read_ = "status " + std::to_string(static_cast<long long>(got)) + " kind " +
                     std::to_string(static_cast<long long>(read.kind)) + " required " + std::to_string(required);
        close_phase();
        mark(index, Phase::teardown);
        const gf_status released = (*abi_.objects.release)(object);
        if (released != GF_STATUS_OK) fail("the object's release failed");
        close_phase();
#else
        static_cast<void>(index);
        static_cast<void>(type);
        static_cast<void>(entry);
        static_cast<void>(value);
#endif
    }

    int finish() {
        std::cout << "property-range engine: " << ran_ << " cases from " << options_.start << " (" << next_case_
                  << " counted), shard " << options_.shard << " of " << options_.shard_count << ", " << accepted_
                  << " writes kept, " << refused_ << " refused\n";
        std::cout << "cost per operation (diagnostic, not a gate):\n";
        for (std::size_t phase = 0U; phase < phase_count; ++phase) {
            const OperationCost& cost = costs_[phase];
            if (cost.count == 0U) continue;
            const double mean_microseconds =
                static_cast<double>(cost.total_nanoseconds) / static_cast<double>(cost.count) / 1000.0;
            std::cout << "  " << phase_name(static_cast<Phase>(phase)) << ": " << cost.count << " runs, mean "
                      << mean_microseconds << " us, slowest " << (static_cast<double>(cost.slowest_nanoseconds) / 1000.0)
                      << " us (" << cost.slowest_case << ")\n";
        }
        std::cout << "values kept outside their declared range (reported, not failed): " << outside_range_.size()
                  << '\n';
        const std::size_t shown_count = outside_range_.size() < 40U ? outside_range_.size() : 40U;
        for (std::size_t line = 0U; line < shown_count; ++line) std::cout << "  " << outside_range_[line] << '\n';
        if (failures_.empty()) {
            std::cout << "property-range engine passed\n";
            return EXIT_SUCCESS;
        }
        for (const std::string& failure : failures_) std::cerr << "property-range failure: " << failure << '\n';
        std::cerr << "property-range engine: " << failures_.size() << " failure(s)\n";
        return EXIT_FAILURE;
    }

    EngineOptions options_;
    Progress progress_;
    property_range::DigestFile digest_;
    std::string last_read_;
#if defined(GUI_FORMS_PROPERTY_RANGE_ABI)
    AbiTables abi_{};
#endif
    std::array<OperationCost, phase_count> costs_{};
    std::vector<std::string> failures_;
    std::vector<std::string> outside_range_;
    std::string label_;
    Phase phase_{Phase::create};
    std::chrono::steady_clock::time_point phase_started_{};
    std::uint64_t next_case_{};
    std::uint64_t ran_{};
    std::uint64_t accepted_{};
    std::uint64_t refused_{};
};

// Every numeric table property of every registry type declares its range
// (STXC H2's gate, at run time: the tables as built, overrides included).
int check_declared_ranges() {
    std::vector<std::string> undeclared;
    std::size_t numeric = 0U;
    for (const form_language::FormSchemaType* type : property_range::made_types()) {
        for (const PropertyEntry* entry : (*type).property_entries) {
            if (entry == nullptr) continue;
            const PropertyDescriptor& descriptor = (*entry).describe();
            if (!property_range::numeric_kind(descriptor.kind)) continue;
            ++numeric;
            if (!descriptor.range.declared()) undeclared.push_back((*type).name + "." + std::string((*entry).name));
        }
    }
    for (const std::string& name : undeclared) std::cerr << "no declared range: " << name << '\n';
    if (!undeclared.empty()) {
        std::cerr << undeclared.size() << " of " << numeric << " numeric table properties declare no range\n";
        return EXIT_FAILURE;
    }
    std::cout << "declared ranges: all " << numeric << " numeric table properties declare one\n";
    return EXIT_SUCCESS;
}

[[nodiscard]] std::uint64_t number_argument(const char* text) {
    const std::optional<std::uint64_t> number = as_type(BindingValue{std::string(text)}, types::uint64);
    if (!number) {
        std::cerr << "property_range_tests: not a count: " << text << '\n';
        std::exit(EXIT_FAILURE);
    }
    return *number;
}

// "K/N" as the shard K of N; exits on anything else.
void shard_argument(const char* text, EngineOptions& options) {
    const std::string_view written(text);
    const std::size_t slash = written.find('/');
    if (slash == std::string_view::npos) {
        std::cerr << "property_range_tests: not a shard K/N: " << text << '\n';
        std::exit(EXIT_FAILURE);
    }
    const std::string shard(written.substr(0U, slash));
    const std::string count(written.substr(slash + 1U));
    options.shard = number_argument(shard.c_str());
    options.shard_count = number_argument(count.c_str());
    if (options.shard_count == 0U || options.shard >= options.shard_count) {
        std::cerr << "property_range_tests: a shard K/N needs 0 <= K < N: " << text << '\n';
        std::exit(EXIT_FAILURE);
    }
}

} // namespace

int main(int argument_count, char** argument_values) {
    const std::string_view mode = argument_count > 1 ? std::string_view(argument_values[1]) : std::string_view("engine");
    if (mode == "ranges") return check_declared_ranges();
    if (mode != "engine") {
        std::cerr << "usage: property_range_tests ranges | engine [--progress FILE] [--start N] [--limit N] [--full] "
                     "[--shard K/N] [--digest FILE]\n";
        return EXIT_FAILURE;
    }
    EngineOptions options;
    for (int index = 2; index < argument_count; ++index) {
        const std::string_view argument(argument_values[index]);
        const bool valued = index + 1 < argument_count;
        if (argument == "--full") {
            options.full = true;
        } else if (argument == "--progress" && valued) {
            options.progress_path = argument_values[++index];
        } else if (argument == "--start" && valued) {
            options.start = number_argument(argument_values[++index]);
        } else if (argument == "--limit" && valued) {
            options.limit = number_argument(argument_values[++index]);
        } else if (argument == "--shard" && valued) {
            shard_argument(argument_values[++index], options);
        } else if (argument == "--digest" && valued) {
            options.digest_path = argument_values[++index];
        } else {
            std::cerr << "property_range_tests: unknown argument " << argument << '\n';
            return EXIT_FAILURE;
        }
    }
    Engine engine(std::move(options));
    const int status = engine.run();
    return status;
}
