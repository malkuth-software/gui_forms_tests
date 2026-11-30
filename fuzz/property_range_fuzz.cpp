// The property-range engine's combinations (STXC H3; ledger B9 P2): one
// registry type, several property writes chosen and built from the input
// (boundary values and raw bytes alike), then layout, paint, hit test and
// input, then a reread of every property. Invariants: no exception leaves a
// layout, a paint, a hit test or an input; every reread keeps its
// descriptor; and, under ASan and UBSan, no undefined behaviour. A refused
// write is sane. A fail_fast inside a write is sane too but ends the run
// like a crash; a crash artifact whose report is a GUI.Forms fail-fast
// report with write_property_entry on its stack is triaged as one
// (tests/property_range/property_range_tests.cpp tells them apart case by
// case).

#include "../tests/property_range/property_range_driving.hpp"

#include "gui_forms/binding/property_type/property_type.hpp"
#include "fuzz_standalone.hpp"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;

[[noreturn]] void fail(const std::string& invariant) noexcept {
    std::fprintf(stderr, "property-range fuzz: invariant broken: %s\n", invariant.c_str());
    std::abort();
}

// The input, read front to back; zeros once it runs out.
class Input final {
public:
    Input(const std::uint8_t* data, std::size_t size) noexcept : data_(data), size_(size) {}

    [[nodiscard]] std::uint8_t byte() noexcept {
        if (position_ >= size_) return 0U;
        const std::uint8_t read = data_[position_];
        ++position_;
        return read;
    }

    [[nodiscard]] std::uint64_t word() noexcept {
        std::uint64_t read = 0U;
        for (int index = 0; index < 8; ++index) read = (read << 8U) | byte();
        return read;
    }

    [[nodiscard]] double number() noexcept {
        const double read = std::bit_cast<double>(word());
        return read;
    }

    [[nodiscard]] std::string text() {
        const std::size_t length = byte() % 65U;
        std::string read;
        read.reserve(length);
        for (std::size_t index = 0U; index < length; ++index) read.push_back(static_cast<char>(byte()));
        return read;
    }

private:
    const std::uint8_t* data_{};
    std::size_t size_{};
    std::size_t position_{};
};

// A value for `descriptor`: a boundary value, or one built from raw bytes
// of the descriptor's kind or of another.
[[nodiscard]] BindingValue value_for(const PropertyDescriptor& descriptor, Input& input) {
    const std::uint8_t choice = input.byte();
    if ((choice & 1U) == 0U) {
        const std::vector<BindingValue> values = property_range::boundary_values(descriptor, true);
        const BindingValue picked = values[input.byte() % values.size()];
        return picked;
    }
    const std::uint8_t form = static_cast<std::uint8_t>((choice >> 1U) % 10U);
    if (form == 0U) return BindingValue{(input.byte() & 1U) != 0U};
    if (form == 1U) return BindingValue{static_cast<std::int64_t>(input.word())};
    if (form == 2U) return BindingValue{input.word()};
    if (form == 3U) return BindingValue{input.number()};
    if (form == 4U) return BindingValue{input.text()};
    if (form == 5U) return BindingValue{Point{input.number(), input.number()}};
    if (form == 6U) return BindingValue{Size{input.number(), input.number()}};
    if (form == 7U) return BindingValue{Rect{input.number(), input.number(), input.number(), input.number()}};
    if (form == 8U) return BindingValue{Insets{input.number(), input.number(), input.number(), input.number()}};
    return BindingValue{};
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    static const std::vector<const form_language::FormSchemaType*> types = property_range::made_types();
    if (types.empty()) return 0;
    Input input(data, size);
    const form_language::FormSchemaType& type = *types[input.word() % types.size()];
    Component::Ptr object;
    try {
        object = (*type.create)(StableId("fuzz.target"));
    } catch (const std::exception&) {
        return 0;
    }
    if (!object) return 0;
    const std::shared_ptr<Control> control = std::dynamic_pointer_cast<Control>(object);
    std::unique_ptr<Window> window;
    if (control) window = property_range::host(control);
    std::vector<const PropertyEntry*> writable;
    for (const PropertyEntry& entry : (*object).property_table()) {
        if (entry.write == nullptr) continue;
        if (!property_range::probed_kind(entry.describe().kind)) continue;
        writable.push_back(&entry);
    }
    if (writable.empty()) return 0;
    const std::size_t writes = 1U + input.byte() % 8U;
    for (std::size_t write = 0U; write < writes; ++write) {
        const PropertyEntry& entry = *writable[input.byte() % writable.size()];
        const BindingValue value = value_for(entry.describe(), input);
        try {
            write_property_entry(*object, entry, value);
        } catch (const std::exception&) {
            // Refused at the door: sane.
        }
        // A layout between writes, sometimes: an order a program makes.
        if (window && (input.byte() & 3U) == 0U) {
            try {
                (*window).perform_layout();
            } catch (const std::exception& error) {
                fail(type.name + ": a layout between writes threw: " + error.what());
            }
        }
    }
    if (window) {
        try {
            property_range::layout_and_paint(*window);
            property_range::hit_everywhere(*window);
            property_range::drive_input(*window);
            property_range::layout_and_paint(*window);
        } catch (const std::exception& error) {
            fail(type.name + ": a layout, paint, hit test or input threw: " + error.what());
        }
    }
    property_range::RereadFindings found;
    property_range::reread_all(*object, type.name, found);
    if (!found.violations.empty()) fail(found.violations.front());
    return 0;
}

#if defined(GUI_FORMS_FUZZ_STANDALONE)
// The seeds pick types and properties across the registry; the mutations
// explore around them.
int main(int argument_count, char** argument_values) {
    const std::array<std::string_view, 4> seeds{
        std::string_view("\0\0\0\0\0\0\0\0\x03\x00\x00\x01\x02\x00\x05\x00\x07", 17U),
        std::string_view("\0\0\0\0\0\0\0\x11\x07\x01\x03\x7f\xf8\0\0\0\0\0\0\x02\x05\x05\xff\xff\xff\xff", 26U),
        std::string_view("\0\0\0\0\0\0\0\x2a\x04\x00\x09\x41\x42\x43\x00\x01\x06\x02", 18U),
        std::string_view("\0\0\0\0\0\0\0\x05\x08\x00\x00\x00\x01\x00\x02\x00\x03\x00\x04\x00\x05\x00\x06\x00\x07", 25U),
    };
    gui_forms::fuzz::StandaloneRun run{};
    run.name = "property range";
    run.seeds = seeds;
    run.mutated_runs = 2'000U;
    run.random_state = 0x3c6ef372fe94f82bULL;
    run.first_fill = '\xff';
    run.second_fill = '\x00';
    gui_forms::fuzz::StandaloneCounts counts{};
    const int status = gui_forms::fuzz::run_standalone(argument_count, argument_values, run, counts);
    return status;
}
#endif
