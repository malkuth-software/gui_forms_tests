#include "gui_forms/help/help_index/help_index.hpp"
#include "gui_forms/help/helpbook_section/helpbook_section.hpp"
#include "gui_forms/types/string/string.hpp"

#include <stxlib/optional.hpp>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <string>
#include <vector>

#if defined(GUI_FORMS_FUZZ_STANDALONE)
#include "gui_forms/help/help_records/help_records.hpp"
#endif

namespace {

// A hostile section's index answers every search without a fault, and no
// text of the book begins a row of a reply (help plan stage 4).
void search_hostile(const gui_forms::HelpBookSection& section) {
    if (!section.index) std::abort();
    const gui_forms::HelpIndex& index = *section.index;
    std::vector<std::string> queries{"a", "\"two words\"", "x*", "   "};
    if (!section.records.empty()) queries.push_back(section.records.front().title);
    for (const std::string& query : queries) {
        gui_forms::HelpSearchRequest request{};
        request.query = query;
        const std::string text = gui_forms::help_reply_text(index.search(request));
        if (text.find("\nok\tforged") != std::string::npos) std::abort();
        request.names_only = true;
        static_cast<void>(index.find(request));
    }
    if (index.section_count() > 0U) {
        static_cast<void>(gui_forms::help_reply_text(index.outline(index.address(0U), 2)));
        static_cast<void>(gui_forms::help_reply_text(index.read(index.address(0U), 0, 4096, true)));
    }
}

} // namespace

// Reads the input as a helpbook section; whatever is accepted must write,
// the written form must read back and write the same bytes, and its index
// must answer searches.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    gui_forms::HelpBookReadLimits limits{};
    limits.maximum_bytes = 1U * 1024U * 1024U;
    limits.maximum_records = 4096U;
    limits.maximum_entries = 65536U;
    const std::span<const std::byte> input(reinterpret_cast<const std::byte*>(data), size);
    const gui_forms::HelpBookReadResult result = gui_forms::read_helpbook_section(input, limits);
    if (!result) return 0;
    std::vector<std::byte> written;
    gui_forms::write_helpbook_section(result.section, written);
    const gui_forms::HelpBookReadResult reread = gui_forms::read_helpbook_section(written, limits);
    if (!reread) std::abort();
    search_hostile(result.section);
    std::vector<std::byte> rewritten;
    gui_forms::write_helpbook_section(reread.section, rewritten);
    if (rewritten != written) std::abort();
    return 0;
}

#if defined(GUI_FORMS_FUZZ_STANDALONE)
namespace {

// One xorshift64 step: advances `state` and returns it.
std::uint64_t next_random(std::uint64_t& state) noexcept {
    state ^= state << 13U;
    state ^= state >> 7U;
    state ^= state << 17U;
    return state;
}

} // namespace

int main() {
    // The seed: a small compiled section.
    gui_forms::HelpCatalog catalog;
    gui_forms::HelpRecordEntry entry{};
    entry.stable_id = "main";
    entry.title.set(std::string("Main"));
    entry.help_line.set(std::string("The window."));
    entry.help.set(std::string("Some **help** with [a link](main.copy) and words."));
    entry.keywords.set(std::string("window; main, start"));
    catalog.built_in().put(entry);
    entry.stable_id = "main.copy";
    entry.title.set(std::string("Copy"));
    entry.help.set(std::string("Copies the selection to the clipboard."));
    entry.keywords.set(std::string("clipboard"));
    catalog.built_in().put(entry);
    const gui_forms::HelpBookCompileResult compiled = gui_forms::compile_helpbook_section(catalog, {}, {});
    std::vector<std::byte> seed;
    gui_forms::write_helpbook_section(compiled.section, seed);
    if (LLVMFuzzerTestOneInput(reinterpret_cast<const std::uint8_t*>(seed.data()), seed.size()) != 0) return 1;
    std::uint64_t state = 0x6a09e667f3bcc909ULL;
    std::vector<std::byte> input;
    for (std::size_t run = 0; run < 50'000; ++run) {
        input = seed;
        const std::uint64_t run_draw = next_random(state);
        const std::size_t mutations = 1U + static_cast<std::size_t>(run_draw % 8U);
        for (std::size_t mutation = 0; mutation < mutations; ++mutation) {
            const std::uint64_t draw = next_random(state);
            const std::size_t position = static_cast<std::size_t>(draw % input.size());
            const unsigned bit = static_cast<unsigned>((draw >> 32U) % 8U);
            input[position] = static_cast<std::byte>(std::to_integer<unsigned>(input[position]) ^ (1U << bit));
        }
        if (run % 16U == 0U) input.resize(static_cast<std::size_t>(run_draw % (input.size() + 1U)));
        static_cast<void>(LLVMFuzzerTestOneInput(reinterpret_cast<const std::uint8_t*>(input.data()), input.size()));
    }
    return 0;
}
#endif
