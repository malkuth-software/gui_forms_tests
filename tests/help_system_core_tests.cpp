// The help system's headless core (help system study, revision 1): the
// help fields in the locale XML format and their layers, the generated
// contents, stand-alone topics, the helpbook section compile (broken links,
// missing images, markdown faults), its binary round trip and version
// refusal, the search index (HelpIndex: its groups, folding and plural
// suffixes, with a 2,000-record measurement) and the page model.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/help/help_contents/help_contents.hpp"
#include "gui_forms/help/help_page/help_page.hpp"
#include "gui_forms/help/help_records/help_records.hpp"
#include "gui_forms/help/help_index/help_index.hpp"
#include "gui_forms/help/helpbook_section/helpbook_section.hpp"
#include "gui_forms/plots/series_column/series_column.hpp"
#include "gui_forms/text/markdown/markdown.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"
#include "gui_forms/xml/types/xml_types.hpp"
#include "src/platform/stxlib_bridge.hpp"
#include "gui_forms/types/string/string.hpp"

#include <stxlib/optional.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << "FAILED: " << message << '\n';
    std::exit(1);
}

constexpr std::string_view built_in_locale =
    "<locale xml:lang=\"en\">\n"
    "  <controls>\n"
    "    <control name=\"main\" text=\"Main window\" help-line=\"The program's window.\">\n"
    "      <help keywords=\"window; start\">\n"
    "        The main window holds the document.\n"
    "\n"
    "        See [Paste](main.paste) and [the guide](guide.start).\n"
    "      </help>\n"
    "      <control name=\"paste\" text=\"Paste\" help-line=\"Pastes the clipboard.\"/>\n"
    "      <control name=\"copy\" text=\"Copy\" help-line=\"Copies the selection.\">\n"
    "        <help keywords=\"clipboard, copy; selection\">Copies the **selection** to the clipboard.</help>\n"
    "      </control>\n"
    "    </control>\n"
    "  </controls>\n"
    "</locale>\n";

constexpr std::string_view french_locale =
    "<locale xml:lang=\"fr\">\n"
    "  <controls>\n"
    "    <control name=\"main\">\n"
    "      <control name=\"copy\" text=\"Copier\"/>\n"
    "    </control>\n"
    "  </controls>\n"
    "</locale>\n";

// Declared topics join the contents wherever they say.
const HelpTopic guide_topic(StableId(StableIdLiteral("guide.start")), "Getting started",
                            "Start here.\n\n{callout=tip}\nPress F1 anywhere.\n", HelpPlace::top(), "",
                            "start; guide");

struct Program final {
    std::shared_ptr<Panel> root;
    std::shared_ptr<Button> paste;
    std::shared_ptr<Button> copy;
    std::unique_ptr<Window> window;
};

Program make_program() {
    Program program;
    program.root = make_control<Panel>(StableId("main"));
    program.paste = make_control<Button>(StableId("main.paste"), "Paste");
    program.copy = make_control<Button>(StableId("main.copy"), "Copy");
    (*program.root).add_child(program.paste);
    (*program.root).add_child(program.copy);
    program.window = std::make_unique<Window>(program.root, Size{640.0, 480.0});
    (*program.window).perform_layout();
    return program;
}

void records_and_layers() {
    const HelpLocaleReadResult read = read_help_locale(built_in_locale);
    require(static_cast<bool>(read) && read.language == "en" && read.rejections.empty(), "the built-in file reads");
    require(read.records.size() == 3U, "three records: main, main.paste, main.copy");
    const HelpRecordEntry* copy = read.records.find("main.copy");
    require(copy != nullptr && (*copy).title.present() && *(*copy).title.value() == "Copy" &&
                (*copy).help.present() && (*(*copy).help.value()).to_std_string().find("**selection**") != std::string::npos,
            "the copy record keeps its title and body");
    const HelpRecordEntry* main_record = read.records.find("main");
    require(main_record != nullptr && (*main_record).help.present() &&
                (*(*main_record).help.value()).to_std_string().rfind("The main window", 0) == 0,
            "a help body is dedented");
    HelpCatalog catalog;
    catalog.built_in().merge_over(read.records);
    const HelpLocaleReadResult french = read_help_locale(french_locale);
    require(static_cast<bool>(french), "the translation reads");
    catalog.set_translation(french.records, french.language);
    const HelpResolvedRecord resolved = catalog.resolve("main.copy");
    require(resolved.found && resolved.title.text == "Copier" && resolved.title.origin == stxlib::Optional<gui_forms::HelpLayer>::of(HelpLayer::translation),
            "the translation's title wins");
    require(resolved.help_line.text == "Copies the selection." && resolved.help_line.fallback,
            "an untranslated field falls back to the built-in text, marked");
    catalog.set_built_in_only(true);
    require(catalog.resolve("main.copy").title.text == "Copy", "the way back shows the built-in language");
    catalog.set_built_in_only(false);
    // The template export reads back to the same fields.
    const XmlWriteResult exported = write_help_locale(catalog.layer(HelpLayer::built_in), "en");
    require(static_cast<bool>(exported), "the template exports");
    const HelpLocaleReadResult reread = read_help_locale(exported.text);
    require(static_cast<bool>(reread) && reread.records.size() == 3U, "the template reads back");
    const HelpRecordEntry* reread_copy = reread.records.find("main.copy");
    require(reread_copy != nullptr && (*reread_copy).help == (*copy).help &&
                (*reread_copy).keywords == (*copy).keywords,
            "the round trip keeps bodies and keywords");
    // A bad stable ID segment is rejected alone.
    const HelpLocaleReadResult bad = read_help_locale(
        "<locale xml:lang=\"en\"><controls><control name=\"Bad Name\" text=\"x\"/>"
        "<control name=\"good\" text=\"Good\"/></controls></locale>");
    require(static_cast<bool>(bad) && bad.records.size() == 1U && !bad.rejections.empty() &&
                bad.rejections.front().reason == HelpEntryRefusal::invalid_stable_id,
            "an invalid segment is rejected and the rest kept");
    std::vector<HelpKeyword> keywords;
    const bool keywords_parsed = parse_help_keywords("clipboard, copy; selection", keywords);
    require(keywords_parsed && keywords.size() == 2U && keywords[0].keyword == "clipboard" && keywords[0].subkeyword == "copy" &&
                keywords[1].keyword == "selection",
            "keywords split on ';' and a subkeyword after ','");
}

HelpCatalog make_catalog() {
    HelpCatalog catalog;
    const HelpLocaleReadResult read = read_help_locale(built_in_locale);
    catalog.built_in().merge_over(read.records);
    put_declared_topics(catalog.built_in());
    return catalog;
}

// A little-endian unsigned field of a section's bytes.
std::uint64_t read_field(const std::vector<std::byte>& bytes, std::size_t offset, std::size_t width) {
    std::uint64_t value = 0U;
    for (std::size_t index = 0U; index < width; ++index) {
        value |= static_cast<std::uint64_t>(std::to_integer<std::uint8_t>(bytes[offset + index])) << (8U * index);
    }
    return value;
}

// The section's bytes with its sub-section `tag` (header, then tag, version
// and 64-bit length before each payload) appended again at the end; the
// bytes unchanged when there is none.
std::vector<std::byte> with_sub_section_repeated(const std::vector<std::byte>& bytes, std::uint32_t tag) {
    std::size_t offset = 8U;
    while (offset + 16U <= bytes.size()) {
        const std::uint64_t found = read_field(bytes, offset, 4U);
        const std::uint64_t length = read_field(bytes, offset + 8U, 8U);
        const std::size_t end = offset + 16U + static_cast<std::size_t>(length);
        if (end > bytes.size()) break;
        if (found == tag) {
            std::vector<std::byte> repeated = bytes;
            repeated.insert(repeated.end(), bytes.begin() + static_cast<std::ptrdiff_t>(offset),
                            bytes.begin() + static_cast<std::ptrdiff_t>(end));
            return repeated;
        }
        offset = end;
    }
    return bytes;
}

void contents_and_compile() {
    Program program = make_program();
    std::vector<HelpSkeletonNode> skeleton;
    append_help_skeleton(*program.window, skeleton);
    require(skeleton.size() >= 3U && skeleton.front().stable_id == "main", "the skeleton walks the window");
    std::vector<HelpTopicPlacement> topics;
    collect_declared_topics(topics);
    require(!topics.empty(), "the declared topic is collected");
    const HelpCatalog catalog = make_catalog();
    const HelpBookCompileResult compiled = compile_helpbook_section(catalog, skeleton, topics);
    require(compiled.succeeded(), "the section compiles");
    const HelpBookSection& section = compiled.section;
    // Contents: the topic at the top, then main with copy under it; paste
    // has no body, so it is a line on main's page.
    require(section.contents.nodes.size() == 3U, "three pages: the guide, main, main.copy");
    require(section.contents.nodes[0].stable_id == "guide.start" && section.contents.nodes[0].topic,
            "a top topic comes first");
    // HelpContentsTree::find answers help_no_parent for an absent node.
    const std::uint32_t main_node = section.contents.find("main");
    const std::uint32_t copy_node = section.contents.find("main.copy");
    require(main_node != help_no_parent && copy_node != help_no_parent &&
                section.contents.nodes[copy_node].parent == main_node,
            "copy is under main");
    require(section.contents.find("main.paste") == help_no_parent, "a control without a body has no page");
    bool paste_line = false;
    for (const HelpContentsLine& line : section.contents.lines) {
        if (line.stable_id == "main.paste" && line.page == main_node && line.help_line == "Pastes the clipboard.")
            paste_line = true;
    }
    require(paste_line, "its help line is listed on the parent's page");
    // Keywords: sorted, folded, with subkeywords.
    require(!section.keywords.empty(), "the keyword index is built");
    for (std::size_t index = 1U; index < section.keywords.size(); ++index) {
        require(section.keywords[index - 1U].folded <= section.keywords[index].folded, "keywords are sorted");
    }
    // Round trip through the binary section.
    std::vector<std::byte> bytes;
    write_helpbook_section(section, bytes);
    const HelpBookReadResult read = read_helpbook_section(bytes);
    require(static_cast<bool>(read), "the section reads back");
    require(read.section.records.size() == section.records.size() &&
                read.section.contents.nodes.size() == section.contents.nodes.size() &&
                read.section.keywords.size() == section.keywords.size() &&
                read.section.index && section.index &&
                (*read.section.index).generation() == (*section.index).generation() &&
                (*read.section.index).section_count() == (*section.index).section_count(),
            "every table survives the round trip, and the read builds the same index");
    for (std::size_t index = 0U; index < section.records.size(); ++index) {
        require(read.section.records[index].stable_id == section.records[index].stable_id &&
                    read.section.records[index].help == section.records[index].help,
                "records survive the round trip");
    }
    std::vector<std::byte> later = bytes;
    // One past the current major, little-endian as the writer stores it.
    const unsigned later_major = static_cast<unsigned>(helpbook_format_major) + 1U;
    later[4] = static_cast<std::byte>(later_major & 0xFFU);
    later[5] = static_cast<std::byte>(later_major >> 8U);
    require(read_helpbook_section(later).error == HelpBookReadError::later_major_version,
            "a later major version is refused");
    std::vector<std::byte> cut(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(bytes.size() / 2U));
    require(!read_helpbook_section(cut), "a truncated section is refused");
    require(read_helpbook_section(std::span<const std::byte>{}).error == HelpBookReadError::not_a_section,
            "empty bytes are not a section");
    // A-gf-core-07-F1: a known sub-section given twice is refused (a second
    // records sub-section would replace the records the keyword, term and
    // link indices were checked against).
    for (std::uint32_t tag = 1U; tag <= 6U; ++tag) {
        const std::vector<std::byte> repeated = with_sub_section_repeated(bytes, tag);
        if (repeated.size() == bytes.size()) continue;
        require(read_helpbook_section(repeated).error == HelpBookReadError::malformed,
                "a repeated sub-section is refused");
    }
    require(with_sub_section_repeated(bytes, 2U).size() > bytes.size(), "the records sub-section is found");
}

void broken_links() {
    HelpCatalog catalog;
    HelpRecordEntry entry{};
    entry.stable_id = "page";
    entry.title.set(std::string("Page"));
    entry.help.set(std::string("See [missing](no.such.page) and ![logo](logo.png)."));
    catalog.built_in().put(entry);
    HelpRecordEntry fine{};
    fine.stable_id = "fine";
    fine.title.set(std::string("Fine"));
    fine.help.set(std::string("Visit [the site](https://example.org)."));
    catalog.built_in().put(fine);
    const HelpBookCompileResult compiled = compile_helpbook_section(catalog, {}, {});
    bool broken = false;
    bool missing = false;
    for (const HelpEntryRejection& rejection : compiled.rejections) {
        if (rejection.stable_id == "page" && rejection.reason == HelpEntryRefusal::broken_link) broken = true;
        if (rejection.stable_id == "page" && rejection.reason == HelpEntryRefusal::missing_image) missing = true;
    }
    require(broken && missing, "a broken topic link and a missing image are reported");
    require(!compiled.succeeded(), "a section with rejections does not succeed");
    require(compiled.section.find("fine").present(), "the good record compiles anyway");
    bool external = false;
    for (const HelpLinkEntry& link : compiled.section.links) {
        if (link.kind == HelpLinkKind::external && link.target == "https://example.org") external = true;
    }
    require(external, "an external link is recorded as external");
    const std::vector<std::string> images{"logo.png"};
    HelpBookCompileOptions options{};
    options.image_names = images;
    const HelpBookCompileResult with_image = compile_helpbook_section(catalog, {}, {}, options);
    for (const HelpEntryRejection& rejection : with_image.rejections) {
        require(rejection.reason != HelpEntryRefusal::missing_image, "a named PNG resource is found");
    }
}

// Every address a search finds, each once, in group order; empty for a
// refused search.
std::vector<std::string> found_addresses(const HelpBookSection& section, std::string_view query,
                                         std::string_view group = {}) {
    std::vector<std::string> addresses;
    if (!section.index) return addresses;
    HelpSearchRequest request{};
    request.query = std::string(query);
    request.group = std::string(group);
    request.limit = 50U;
    const HelpSearchOutcome outcome = (*section.index).find(request);
    const HelpSearchFound* const found = outcome.found_result();
    if (found == nullptr) return addresses;
    for (const std::vector<HelpSearchHit>& hits : (*found).groups) {
        for (const HelpSearchHit& hit : hits) {
            const std::string& address = (*section.index).address(hit.section);
            bool known = false;
            for (const std::string& seen : addresses) known = known || seen == address;
            if (!known) addresses.push_back(address);
        }
    }
    return addresses;
}

bool finds(const HelpBookSection& section, std::string_view query, std::string_view address,
           std::string_view group = {}) {
    for (const std::string& found : found_addresses(section, query, group)) {
        if (found == address) return true;
    }
    return false;
}

// Whether a search for `query` has an exact hit (one that is not a
// spelling correction) on `address`, and whether every hit it has on
// `address` is a correction, marked as one.
struct AddressHits final {
    bool exact{};
    bool corrected{};
};

AddressHits hits_on(const HelpBookSection& section, std::string_view query, std::string_view address) {
    AddressHits seen{};
    HelpSearchRequest request{};
    request.query = std::string(query);
    request.limit = 50U;
    const HelpSearchOutcome outcome = (*section.index).find(request);
    const HelpSearchFound* const found = outcome.found_result();
    if (found == nullptr) return seen;
    for (const std::vector<HelpSearchHit>& hits : (*found).groups) {
        for (const HelpSearchHit& hit : hits) {
            if ((*section.index).address(hit.section) != address) continue;
            if (hit.corrected && hit.why.find("near spelling") != std::string::npos) {
                seen.corrected = true;
            } else if (!hit.corrected) {
                seen.exact = true;
            }
        }
    }
    return seen;
}

bool refused(const HelpBookSection& section, std::string_view query) {
    HelpSearchRequest request{};
    request.query = std::string(query);
    const HelpSearchOutcome outcome = (*section.index).find(request);
    return outcome.found_result() == nullptr;
}

void search() {
    const HelpCatalog catalog = make_catalog();
    const HelpBookCompileResult compiled = compile_helpbook_section(catalog, {}, {});
    const HelpBookSection& section = compiled.section;
    require(section.index != nullptr, "the compile builds the index");
    require(finds(section, "clipboard", "main.copy"), "a word finds its record");
    require(finds(section, "CLIPBOARD", "main.copy"), "search folds case");
    const AddressHits slip = hits_on(section, "clipboar", "main.copy");
    require(slip.corrected && !slip.exact, "a word one letter short is corrected, and marked as a correction");
    require(finds(section, "\"main window\"", "main"), "a phrase matches consecutive words");
    require(finds(section, "copy", "main.copy", "title"), "a title word is in the title group");
    require(refused(section, "   "), "no word, no search");
    require(refused(section, "copy") == false, "a word is searched");

    // The measurement: 2,000 records of 60 words each.
    HelpCatalog large;
    std::string body;
    for (std::size_t index = 0U; index < 2000U; ++index) {
        HelpRecordEntry entry{};
        entry.stable_id = "topic" + std::to_string(index);
        entry.title.set("Topic " + std::to_string(index));
        body.clear();
        for (std::size_t word = 0U; word < 60U; ++word) {
            body.append("word");
            body.append(std::to_string((index * 7U + word * 13U) % 997U));
            body.push_back(' ');
        }
        entry.help.set(body);
        large.built_in().put(std::move(entry));
    }
    const std::chrono::steady_clock::time_point compile_start = std::chrono::steady_clock::now();
    const HelpBookCompileResult large_compiled = compile_helpbook_section(large, {}, {});
    const std::chrono::steady_clock::time_point compile_end = std::chrono::steady_clock::now();
    require(large_compiled.succeeded() && large_compiled.section.records.size() == 2000U && large_compiled.section.index,
            "2,000 records compile, with their index");
    HelpSearchRequest request{};
    request.query = "word13 word2";
    const std::chrono::steady_clock::time_point search_start = std::chrono::steady_clock::now();
    const std::size_t rounds = 100U;
    std::size_t hits = 0U;
    for (std::size_t round = 0U; round < rounds; ++round) {
        const HelpSearchOutcome outcome = (*large_compiled.section.index).find(request);
        require(outcome.found_result() != nullptr, "the large search runs");
        hits = (*outcome.found_result()).hit_count();
    }
    const std::chrono::steady_clock::time_point search_end = std::chrono::steady_clock::now();
    HelpSearchRequest names{};
    names.query = "topic1";
    names.names_only = true;
    const std::chrono::steady_clock::time_point names_start = std::chrono::steady_clock::now();
    for (std::size_t round = 0U; round < rounds; ++round) {
        require((*large_compiled.section.index).find(names).found_result() != nullptr, "the names list runs");
    }
    const std::chrono::steady_clock::time_point names_end = std::chrono::steady_clock::now();
    const double compile_ms = std::chrono::duration<double, std::milli>(compile_end - compile_start).count();
    const double search_us =
        std::chrono::duration<double, std::micro>(search_end - search_start).count() / static_cast<double>(rounds);
    const double names_us =
        std::chrono::duration<double, std::micro>(names_end - names_start).count() / static_cast<double>(rounds);
    std::cout << "help index measurement: 2000 records x 60 words; compile and index " << compile_ms << " ms; "
              << "two-word search " << search_us << " us, names as typed " << names_us << " us, mean over "
              << rounds << " runs; " << hits << " hits\n";
}

// The plural rule is the language's suffix list (locale plural-suffixes):
// every suffix of the list, on every word of four bytes or more, finds the
// other form when the book holds it; none, and only exact words match.
// Hunts the class: a suffix the list gives that the search does not apply,
// or a rule applied with no list.
void plural_suffixes() {
    const std::vector<std::string> suffixes{"s", "es", "x"};
    for (const std::string& suffix : suffixes) {
        HelpCatalog catalog;
        HelpRecordEntry entry{};
        entry.stable_id = "page";
        entry.title.set("Page");
        entry.help.set("Draw the bateau" + suffix + " here.");
        catalog.built_in().put(std::move(entry));
        HelpBookCompileOptions with{};
        with.plural_suffixes = suffixes;
        const HelpBookCompileResult plural = compile_helpbook_section(catalog, {}, {}, with);
        require(finds(plural.section, "bateau", "page"), "the singular finds the plural the list gives");
        const HelpBookCompileResult exact = compile_helpbook_section(catalog, {}, {});
        // No list: "bateau" is not its plural. A spelling correction may
        // still reach the page, marked as one, never as an exact hit.
        const AddressHits without = hits_on(exact.section, "bateau", "page");
        require(!without.exact, "no list, exact words only");
        const AddressHits listed = hits_on(plural.section, "bateau", "page");
        require(listed.exact && !listed.corrected, "the list's plural reading is an exact hit, not a correction");
        std::vector<std::byte> bytes;
        write_helpbook_section(plural.section, bytes);
        const HelpBookReadResult read = read_helpbook_section(bytes);
        require(static_cast<bool>(read) && read.section.plural_suffixes == suffixes &&
                    finds(read.section, "bateau", "page"),
                "the suffixes are stored and the read index applies them");
    }
}

// A reply's rows carry book text: no title or body may begin a row, so a
// field with a tab or a line break in it reads as spaces. Hunts the class:
// any field written raw into the row protocol.
void reply_rows_are_sealed() {
    HelpCatalog catalog;
    HelpRecordEntry entry{};
    entry.stable_id = "forged";
    entry.title.set("Forged\tok\nok\tforged row");
    entry.help.set("Body text with forged words.");
    catalog.built_in().put(std::move(entry));
    const HelpBookCompileResult compiled = compile_helpbook_section(catalog, {}, {});
    require(compiled.section.index != nullptr, "the hostile section indexes");
    HelpSearchRequest request{};
    request.query = "forged";
    const std::string text = help_reply_text((*compiled.section.index).search(request));
    std::size_t start = 0U;
    while (start < text.size()) {
        const std::size_t end = text.find('\n', start);
        const std::string line = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        require(line.rfind("ok\tforged", 0U) != 0U, "a title never begins a row of the reply");
        if (end == std::string::npos) break;
        start = end + 1U;
    }
    const std::string json = help_reply_json((*compiled.section.index).search(request));
    require(json.find('\n') == std::string::npos && json.find('\t') == std::string::npos,
            "the JSON form escapes every control byte");
}

// GAPS H2: folding beyond ASCII. The UTF-8 is spelled in escapes.
void unicode_folding() {
    std::string folded;
    fold_help_text("R\xC3\xA9sum\xC3\xA9", folded);
    require(folded == "resume", "diacritics fold away (R\u00e9sum\u00e9)");
    fold_help_text("STRA\xC3\x9F" "E", folded);
    require(folded == "strasse", "full case folding (\u00df to ss)");
    fold_help_text("\xEF\xAC\x81le", folded);
    require(folded == "file", "a ligature folds to its letters (\ufb01)");
    fold_help_text("\xC4\xB0stanbul", folded);
    require(folded == "istanbul", "dotted capital I folds to i");
    fold_help_text("\xCE\xA9\xCE\x9C\xCE\x88\xCE\x93\xCE\x91", folded);
    require(folded == "\xCF\x89\xCE\xBC\xCE\xB5\xCE\xB3\xCE\xB1", "Greek capitals and tonos fold");
    fold_help_text("\xEF\xBC\xA1\xEF\xBC\xA2", folded);
    require(folded == "ab", "full-width letters fold");
    fold_help_text("na\xC3\xAFve\xE2\x80\x94test", folded);
    require(folded == "naive test", "an em dash separates words");
    const std::string devanagari = "\xE0\xA4\xB9\xE0\xA4\xBF\xE0\xA4\xA8\xE0\xA5\x8D\xE0\xA4\xA6\xE0\xA5\x80";
    fold_help_text(devanagari, folded);
    require(folded == devanagari, "Indic vowel signs and the virama are kept");
    const std::string hangul = "\xED\x95\x9C\xEA\xB5\xAD";
    fold_help_text(hangul, folded);
    require(folded == hangul, "Hangul syllables stay composed");
    fold_help_text("a\xFF\xC3" "b", folded);
    require(folded == "a\xFF\xC3" "b", "malformed bytes are kept");
    std::string again;
    fold_help_text("Caf\xC3\xA9 \xC3\x85ngstr\xC3\xB6m", folded);
    fold_help_text(folded, again);
    require(again == folded && folded == "cafe angstrom", "folding is idempotent");

    HelpCatalog catalog;
    HelpRecordEntry entry{};
    entry.stable_id = "main.resume";
    entry.title.set("R\xC3\xA9sum\xC3\xA9 and na\xC3\xAFvet\xC3\xA9");
    entry.help.set("Writing a CV \xE2\x80\x94 the STRA\xC3\x9F" "E guide.");
    catalog.built_in().put(std::move(entry));
    const HelpBookCompileResult compiled = compile_helpbook_section(catalog, {}, {});
    require(finds(compiled.section, "resume naivete", "main.resume", "title"),
            "an unaccented query finds accented words");
    require(finds(compiled.section, "Stra\xC3\x9F" "e", "main.resume"), "\u00df in the query matches SS in the body");
    require(finds(compiled.section, "\"cv the\"", "main.resume"), "a phrase spans an em dash");
}

void page_model() {
    HelpPageModel page;
    const MarkdownParseResult parsed = build_help_page(
        "p", "Title",
        "Intro with [a link](other.page \"popup\").\n\n"
        "{callout=caution}\n"
        "Careful.\n\n"
        "{collapsible}\n"
        "## Details\n\n"
        "Hidden text.\n\n"
        "## Open part\n\n"
        "![Logo](logo.png)\n",
        page);
    require(parsed.succeeded(), "the page parses");
    require(page.links.size() == 1U && page.links[0].kind == HelpLinkKind::popup &&
                page.links[0].target == "other.page",
            "a link titled popup is a popup link");
    bool caution = false;
    for (const HelpPageBlock& block : page.blocks) {
        if (block.callout == HelpCalloutKind::caution) caution = true;
    }
    require(caution, "the callout attribute marks the next block");
    require(page.sections.size() == 1U && !page.sections[0].initially_open, "the collapsible section starts closed");
    const stxlib::Optional<std::size_t> details = page.find_anchor("details");
    require(details.present() && page.sections[0].heading == (*details.value()), "a heading's anchor is its folded text");
    require(page.blocks[(*details.value()) + 1U].section == gui_forms::platform::stxlib_optional(std::optional<std::size_t>(0U)), "the body is in the section");
    const stxlib::Optional<std::size_t> open_part = page.find_anchor("open-part");
    require(open_part.present() && page.blocks[(*open_part.value())].section.absent(),
            "a heading of the same level ends the section");
    require(page.blocks.back().kind == HelpPageBlockKind::image && page.images.size() == 1U &&
                page.images[0].source == "logo.png" && page.images[0].alternative == "Logo",
            "an image alone in a paragraph is an image block");
    std::string anchor;
    help_heading_anchor("  Hello, World 2! ", anchor);
    require(anchor == "hello-world-2", "anchors fold and join with dashes");
}

// The text of block `block`'s runs, joined.
std::string block_text(const HelpPageModel& page, std::size_t block) {
    std::string text;
    const HelpPageBlock& shown = page.blocks[block];
    for (std::size_t run = shown.first_run; run < shown.first_run + shown.run_count; ++run) {
        text += page.runs[run].text;
    }
    return text;
}

// The first block whose text begins with `start`, or the block count.
std::size_t block_starting(const HelpPageModel& page, const std::string& start) {
    for (std::size_t block = 0U; block < page.blocks.size(); ++block) {
        if (block_text(page, block).rfind(start, 0U) == 0U) {
            return block;
        }
    }
    return page.blocks.size();
}

// The help dialect's block attributes, the class of attribute line: each
// kind, the anchor, the indent and the language reach the block after them,
// tokens add up on one line and over several lines, a heading's anchor is
// replaced, and a line with any token the dialect does not know (or `open`
// without `collapsible`) stays the markdown engine's text.
void page_block_attributes() {
    HelpPageModel page;
    const MarkdownParseResult parsed = build_help_page(
        "p", "Title",
        "{#create kind=signature indent=1 language=cpp}\n"
        "static Ptr create(Size size);\n\n"
        "{kind=term}\n"
        "{#size}\n"
        "Size\n\n"
        "{kind=definition indent=2}\n"
        "The size it starts at.\n\n"
        "{kind=card}\n"
        "[**Button**](type.button)\\\n"
        "A push button.\n\n"
        "{kind=caption}\n"
        "Under the picture.\n\n"
        "{#member-list}\n"
        "## Members\n\n"
        "{language=cpp}\n"
        "```\n"
        "int x;\n"
        "```\n\n"
        "{kind=signature open}\n"
        "Open alone.\n\n"
        "{kind=table}\n"
        "Unknown kind.\n",
        page);
    require(parsed.succeeded(), "the attributed page parses");
    const std::size_t signature = block_starting(page, "static Ptr create");
    require(signature < page.blocks.size() && page.blocks[signature].kind == HelpPageBlockKind::signature &&
                page.blocks[signature].anchor == "create" && page.blocks[signature].indent == 1U &&
                page.blocks[signature].language == HelpCodeLanguage::cpp,
            "one line gives a signature its anchor, indent and language");
    const stxlib::Optional<std::size_t> term = page.find_anchor("size");
    require(term.present() && page.blocks[(*term.value())].kind == HelpPageBlockKind::term,
            "two lines before one block add up");
    const std::size_t definition = block_starting(page, "The size it starts at.");
    require(definition < page.blocks.size() && page.blocks[definition].kind == HelpPageBlockKind::definition &&
                page.blocks[definition].indent == 2U,
            "a definition takes its indent");
    const std::size_t card = block_starting(page, "Button");
    require(card < page.blocks.size() && page.blocks[card].kind == HelpPageBlockKind::card, "a card is a card");
    const HelpPageBlock& carded = page.blocks[card];
    require(block_text(page, card) == "Button" && carded.cell_count == 1U, "a card's title ends at its line break");
    const HelpPageCell& line = page.cells[carded.first_cell];
    std::string line_text;
    for (std::size_t run = line.first_run; run < line.first_run + line.run_count; ++run) {
        line_text += page.runs[run].text;
    }
    require(line_text == "A push button.", "the rest of a card is the line under its title");
    require(page.runs[carded.first_run].link.present() && page.runs[carded.first_run].bold,
            "a card's title keeps its link and weight");
    const std::size_t caption = block_starting(page, "Under the picture.");
    require(caption < page.blocks.size() && page.blocks[caption].kind == HelpPageBlockKind::caption,
            "a caption is a caption");
    const stxlib::Optional<std::size_t> members = page.find_anchor("member-list");
    require(members.present() && page.blocks[(*members.value())].kind == HelpPageBlockKind::heading &&
                !page.find_anchor("members").present(),
            "an anchor line replaces a heading's own anchor");
    const std::size_t code = block_starting(page, "int x;");
    require(code < page.blocks.size() && page.blocks[code].kind == HelpPageBlockKind::code &&
                page.blocks[code].language == HelpCodeLanguage::cpp,
            "a code block takes its language");
    const std::size_t open_alone = block_starting(page, "{kind=signature open}");
    require(open_alone < page.blocks.size() && page.blocks[open_alone].kind == HelpPageBlockKind::paragraph,
            "open without collapsible is no attribute line");
    const std::size_t unknown = block_starting(page, "{kind=table}");
    require(unknown < page.blocks.size() && page.blocks[unknown].kind == HelpPageBlockKind::paragraph,
            "an unknown kind is no attribute line");
}

// A program that gives a section an index of its own source compiles
// without the records' index: make_index false leaves it null.
void compile_without_index() {
    HelpCatalog catalog;
    HelpRecordEntry entry{};
    entry.stable_id = "main.page";
    entry.title.set("Page");
    entry.help.set("Some words.");
    catalog.built_in().put(std::move(entry));
    const HelpBookCompileResult indexed = compile_helpbook_section(catalog, {}, {});
    require(indexed.section.index != nullptr, "the pass makes the records' index");
    HelpBookCompileOptions options{};
    options.make_index = false;
    const HelpBookCompileResult bare = compile_helpbook_section(catalog, {}, {}, options);
    require(bare.succeeded() && bare.section.index == nullptr && bare.section.records.size() == 1U,
            "make_index false compiles the records and leaves the index to the program");
}

// Whether `index` finds `address` for `query`.
bool index_finds(const HelpIndex& index, std::string_view query, std::string_view address) {
    HelpSearchRequest request{};
    request.query = std::string(query);
    request.limit = 50U;
    const HelpSearchOutcome outcome = index.find(request);
    const HelpSearchFound* const found = outcome.found_result();
    if (found == nullptr) return false;
    for (const std::vector<HelpSearchHit>& hits : (*found).groups) {
        for (const HelpSearchHit& hit : hits) {
            if (index.address(hit.section) == address) return true;
        }
    }
    return false;
}

// The class: the search index holds no copy of the book's text; it reads
// the records in place (help_index_source). Every shape the source spells
// otherwise than it reads (a character reference, a soft line break, an
// escaped pipe in a table, a code fence, a heading's section) still reads
// and is found as the page shows it, after the section has moved and every
// owner but the index's aliasing pointer (help_section_index) is gone, so
// a view left pointing at a moved or freed record shows here (and under
// the sanitizers).
void index_reads_the_records() {
    HelpCatalog catalog;
    HelpRecordEntry entry{};
    entry.stable_id = "main.page";
    entry.title.set("Page");
    entry.help.set("Tom &amp; Jerry run\nand hide.\n\n"
                   "| Key | Value |\n| --- | --- |\n| a\\|b | `cell` |\n\n"
                   "```\nint zebra = 0;\n```\n\n"
                   "## Second part\n\nQuokka words.\n");
    catalog.built_in().put(std::move(entry));
    std::shared_ptr<const HelpIndex> index{};
    {
        HelpBookCompileResult compiled = compile_helpbook_section(catalog, {}, {});
        require(compiled.succeeded(), "the page compiles");
        const std::shared_ptr<const HelpBookSection> shared =
            std::make_shared<const HelpBookSection>(std::move(compiled.section));
        index = help_section_index(shared);
    }
    require(index != nullptr, "the index's aliasing pointer keeps its section");
    const std::string read = help_reply_text((*index).read("main.page", 0, 1 << 20, true));
    require(read.find("Tom & Jerry run") != std::string::npos && read.find("and hide.") != std::string::npos,
            "a character reference and the line after a soft break read as the page shows them");
    require(read.find("a|b | cell") != std::string::npos, "an escaped pipe and a code span read in a table row");
    require(read.find("int zebra = 0;") != std::string::npos, "a code block reads");
    require(read.find("Quokka words.") != std::string::npos, "a heading's section reads");
    require(index_finds(*index, "jerry", "main.page"), "a word after a character reference is found");
    require(index_finds(*index, "zebra", "main.page"), "a word of code is found");
    require(index_finds(*index, "quokka", "main.page#second-part") || index_finds(*index, "quokka", "main.page"),
            "a word under a heading is found");
}

// A locale file nested `controls` <control> levels deep, with a <help>
// child at the bottom.
std::string nested_locale(std::size_t controls) {
    std::string text = "<locale xml:lang=\"en\"><controls>";
    for (std::size_t level = 0U; level < controls; ++level) {
        text += "<control name=\"s" + std::to_string(level) + "\" text=\"x\">";
    }
    text += "<help>body</help>";
    for (std::size_t level = 0U; level < controls; ++level) text += "</control>";
    text += "</controls></locale>";
    return text;
}

// The locale walk recurses per <control> level, so the read caps the
// document at 67 elements even when the caller's XML limits allow more.
void locale_depth_limit() {
    XmlLimits generous{};
    generous.maximum_depth = xml_depth_ceiling;
    const HelpLocaleReadResult at_limit = read_help_locale(nested_locale(64U), HelpFieldLimits{}, generous);
    require(static_cast<bool>(at_limit), "a locale file 67 elements deep reads");
    const HelpLocaleReadResult past = read_help_locale(nested_locale(65U), HelpFieldLimits{}, generous);
    require(past.error == HelpLocaleError::xml && past.xml_error == XmlError::depth_exceeded,
            "a locale file one level deeper is refused before the walk");
}

} // namespace

// State hunt S7: a section filled by hand (a public record) gets its index
// from make_helpbook_index, read within its own bounds: a contents node
// whose record is absent, and a keyword naming no record, are passed by.
void search_hand_built_section() {
    HelpBookSection section{};
    HelpBookRecord record{};
    record.stable_id = "only";
    record.title = "Only";
    record.help = "alpha beta";
    section.records.push_back(record);
    HelpContentsNode node{};
    node.stable_id = "only";
    node.title = "Only";
    section.contents.nodes.push_back(node);
    HelpContentsNode missing{};
    missing.stable_id = "missing";
    missing.title = "Missing";
    section.contents.nodes.push_back(missing);
    HelpKeywordEntry stray{};
    stray.keyword = "stray";
    stray.record = 40U;
    section.keywords.push_back(stray);
    make_helpbook_index(section);
    require(section.index != nullptr, "S7: a hand-built section gets its index");
    require(finds(section, "alpha", "only"), "S7: a word inside the section is found");
    require(!finds(section, "stray", "only"), "S7: a keyword naming no record finds nothing");
}

int main() {
    records_and_layers();
    search_hand_built_section();
    contents_and_compile();
    broken_links();
    search();
    plural_suffixes();
    reply_rows_are_sealed();
    unicode_folding();
    page_model();
    page_block_attributes();
    compile_without_index();
    index_reads_the_records();
    locale_depth_limit();
    std::cout << "help system core tests passed\n";
    return 0;
}
