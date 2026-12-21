// The lifetime gate's compile check (roadmap item 12; the 2026-12-10
// sanitizer audit's finding 3, a view into a temporary argument kept past
// its statement). ctest compiles this file with -Werror=dangling
// (cmake/sections/main.cmake, gui_forms_memory_gaps_lifetime and the
// _refuses_ cases): as it is, it must compile, which proves a view passed
// through a GUI_FORMS_LIFETIMEBOUND parameter is followed to what it
// borrows (a temporary stx::View of live storage is sound, GUI_FORMS_VIEW);
// with one MEMORY_GAPS_MISUSE_* defined it must not.

#include "gui_forms/borrow/lifetimebound/lifetimebound.hpp"
#include "src/core/collections/sequence_view.hpp"

#include <array>
#include <span>
#include <string>
#include <string_view>

namespace {

struct Record final {
    std::string name = "record";
    std::array<int, 4> values = {1, 2, 3, 4};
};

[[nodiscard]] std::string_view name_of(const Record& record GUI_FORMS_LIFETIMEBOUND) noexcept {
    const std::string_view name(record.name);
    return name;
}

[[nodiscard]] stx::View<const int> values_of(const Record& record GUI_FORMS_LIFETIMEBOUND) noexcept {
    const stx::View<const int> values{std::span<const int>(record.values)};
    return values;
}

[[nodiscard]] stx::View<const int> first_two(const stx::View<const int> view GUI_FORMS_LIFETIMEBOUND) noexcept {
    const stx::View<const int> part{std::span<const int>(view.begin(), 2U)};
    return part;
}

[[nodiscard]] std::string_view head(const std::string_view text GUI_FORMS_LIFETIMEBOUND) noexcept {
    const std::string_view first(text.data(), text.empty() ? 0U : 1U);
    return first;
}

} // namespace

int main() {
    const Record record{};
    // Sound: every view borrows `record`, which outlives them.
    const std::string_view name = head(name_of(record));
    const stx::View<const int> part = first_two(values_of(record));
    std::size_t total = name.size() + part.size();
#if defined(MEMORY_GAPS_MISUSE_TEXT)
    // A view of a temporary record's name, kept.
    const std::string_view kept = name_of(Record{});
    total = total + kept.size();
#endif
#if defined(MEMORY_GAPS_MISUSE_THROUGH)
    // The same through a second annotated call.
    const std::string_view kept = head(name_of(Record{}));
    total = total + kept.size();
#endif
#if defined(MEMORY_GAPS_MISUSE_VIEW)
    // A stx::View of a temporary record, through a view-to-view call.
    const stx::View<const int> kept = first_two(values_of(Record{}));
    total = total + kept.size();
#endif
#if defined(MEMORY_GAPS_MISUSE_OWNER)
    // A view of a temporary string, the class's commonest spelling.
    const std::string_view kept = head(std::string("temporary"));
    total = total + kept.size();
#endif
    return total == 3U ? 0 : 1;
}
