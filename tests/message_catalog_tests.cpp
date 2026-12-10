// The locale system's messages (include/gui_forms/text/messages): message
// packs (the `<terms>` of the locale XML, keyed by message name),
// placeholders and the choice of a language from the host's preferences.
//
// The classes hunted:
// - no placeholder mismatch, of any kind, ever shows a broken string: the
//   built-in text is shown, fully substituted, whether the message was
//   declared (refused and listed at load) or not (refused at lookup);
// - every structural fault refuses the whole pack and leaves the built-in
//   language, never a half-loaded one;
// - a text that reaches the program as a value translates only through a
//   declared message with that text alone, never a guess between two;
// - what write_message_pack writes, the catalog reads back the same;
// - language matching never crosses a known script boundary and always ends
//   in an available language or the built-in one.
#include "gui_forms/host/types/host_locale/host_locale.hpp"
#include "gui_forms/text/messages/messages.hpp"
#include "gui_forms/xml/types/xml_types.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void require_text(std::string_view actual, std::string_view expected, const char* message) {
    if (actual != expected) {
        std::cerr << "  got \"" << actual << "\", expected \"" << expected << "\"\n";
        throw std::runtime_error(message);
    }
}

const AvailableLanguage built_in{"en-us", "English (built in)", HostTextDirection::left_to_right, {}};

// XML character data for `text`.
std::string escaped(std::string_view text) {
    std::string out;
    for (const char character : text) {
        if (character == '&') {
            out += "&amp;";
        } else if (character == '<') {
            out += "&lt;";
        } else if (character == '>') {
            out += "&gt;";
        } else if (character == '"') {
            out += "&quot;";
        } else {
            out += character;
        }
    }
    return out;
}

std::string term(std::string_view name, std::string_view text) {
    std::string out = "<term name=\"";
    out += escaped(name);
    out += "\">";
    out += escaped(text);
    out += "</term>";
    return out;
}

std::string pack(std::string_view terms, std::string_view language = "fr-fr") {
    std::string text = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<locale xml:lang=\"";
    text += language;
    text += "\" name=\"Français\"><terms>";
    text += terms;
    text += "</terms></locale>";
    return text;
}

const Message open_message{"open", "Open…"};

// One message, and translations that each break its placeholders in one way.
struct MismatchCase final {
    std::string message;
    std::vector<std::string> broken;
};

std::vector<MismatchCase> mismatch_cases() {
    std::vector<MismatchCase> cases;
    cases.push_back({"Saved {name}",
                     {"Enregistré {nom}", "Enregistré", "Enregistré {name} {name}", "Enregistré {name} {count}",
                      "Enregistré {Name}", "Enregistré name}", "Enregistré {name"}});
    cases.push_back({"{count} of {total} files",
                     {"{count} fichiers", "{total} sur {total} fichiers", "{count} sur {totale} fichiers",
                      "{count} sur {total} {count} fichiers", "fichiers"}});
    cases.push_back({"{a}{b}", {"{ab}", "{a}", "{b}{b}", "{a}{b}{c}"}});
    return cases;
}

std::vector<MessageArgument> arguments_for(const std::vector<std::string>& names, std::vector<std::string>& values) {
    values.clear();
    for (const std::string& name : names) values.push_back("<" + name + "-value>");
    std::vector<MessageArgument> arguments;
    for (std::size_t index = 0U; index < names.size(); ++index) arguments.push_back({names[index], values[index]});
    return arguments;
}

void require_sentence_whole(const MessageCatalog& catalog, const Message& message) {
    require_text(catalog.text(message), message.text, "the built-in text is shown for a broken entry");
    std::vector<std::string> values;
    // The names are held: each argument's name is a view of one.
    const std::vector<std::string> names = message_placeholders(message.text);
    const std::vector<MessageArgument> arguments = arguments_for(names, values);
    const std::string shown = catalog.format(message, arguments);
    for (const std::string& value : values) {
        require(shown.find(value) != std::string::npos, "every value is in the shown sentence");
    }
    require(message_placeholders(shown).empty(), "no placeholder is left in the shown sentence");
}

// The class: whatever way a translation breaks a message's placeholders,
// the user reads the built-in sentence with every value in place and no
// placeholder left showing; declared or not.
void placeholder_mismatch_never_shows_a_broken_string() {
    for (const MismatchCase& item : mismatch_cases()) {
        for (const std::string& broken : item.broken) {
            const Message message{MessageName::from_text("saved"), item.message};
            const std::string source = pack(term("saved", broken) + term("open", "Ouvrir…"));
            for (int declared = 0; declared < 2; ++declared) {
                MessageCatalog catalog(built_in);
                if (declared == 1) catalog.declare(std::span<const Message>(&message, 1U));
                const MessagePackReadResult read = catalog.load(source, "fr-fr");
                require(static_cast<bool>(read), "a pack with one broken entry still loads");
                if (declared == 1) {
                    require(read.rejections.size() == 1U &&
                                read.rejections[0].reason == MessageRefusal::placeholder_mismatch &&
                                read.rejections[0].name == "saved",
                            "a declared message's broken entry is listed as a placeholder mismatch at load");
                } else {
                    require(read.rejections.empty(), "an undeclared message is judged at lookup");
                }
                require_sentence_whole(catalog, message);
                require_sentence_whole(catalog, message);
                require_text(catalog.text(open_message), "Ouvrir…", "the pack's other entries are kept");
            }
        }
    }
}

void matching_placeholders_translate() {
    const Message files{"files-count", "{count} of {total} files"};
    const Message file{"file-name", "File {name}"};
    MessageCatalog catalog(built_in);
    const MessagePackReadResult read =
        catalog.load(pack(term("files-count", "{total} : {count} fichiers") + term("file-name", "Fichier {name}")),
                     "fr-fr");
    require(read && read.rejections.empty(), "reordered placeholders are the same placeholders");
    const MessageArgument arguments[] = {{"count", "3"}, {"total", "9"}};
    require_text(catalog.format(files, arguments), "9 : 3 fichiers", "reordered placeholders are substituted");
    const MessageArgument recursive[] = {{"name", "{name}.png"}};
    require_text(catalog.format(file, recursive), "Fichier {name}.png",
                 "a substituted value is never read for placeholders");
    const Message absent{"absent", "Absent"};
    require_text(catalog.text(absent), "Absent", "a missing entry shows the built-in text");
}

// The class: a structural fault refuses the whole pack; the catalog then
// shows the built-in language, even after an earlier pack.
void structural_faults_refuse_the_pack() {
    const std::string refused[] = {
        pack(term("x", "a") + term("x", "b")),
        pack(term("x", "a") + "<term name=\"x\" form=\"long\">b</term>"),
        "<locale xml:lang=\"fr-fr\" name=\"F\" direction=\"bad\"><terms/></locale>",
        "<locale xml:lang=\"en-us\" name=\"F\"><terms/></locale>",
        "<locale xml:lang=\"fr-fr\" name=\"F\"><terms/></locale>garbage",
        "<locale xml:lang=\"fr-fr\"><terms/></locale>",
        "<locale name=\"F\"><terms/></locale>",
        "<locale xml:lang=\"fr-fr\" name=\"\"><terms/></locale>",
        "<locale xml:lang=\"../fr\" name=\"F\"><terms/></locale>",
        "<language xml:lang=\"fr-fr\" name=\"F\"><terms/></language>",
        "<!DOCTYPE locale [<!ENTITY a \"b\">]><locale xml:lang=\"fr-fr\" name=\"F\"/>",
        "<locale xml:lang=\"fr-fr\" name=\"F\"><terms><term name=\"x\">a &bogus; b</term></terms></locale>",
        "<locale xml:lang=\"fr-fr\" name=\"F\"><terms><term name=\"x\">a<b/>c</term></terms></locale>",
        std::string("<locale xml:lang=\"fr-fr\" name=\"") + char(0xc0) + char(0x80) + "\"/>",
        "{\"@language\":\"fr-fr\",\"@name\":\"Français\",\"@direction\":\"ltr\",\"Open…\":\"Ouvrir…\"}",
    };
    for (const std::string& source : refused) {
        MessageCatalog catalog(built_in);
        require(static_cast<bool>(catalog.load(pack(term("open", "Ouvrir…")), "fr-fr")), "the good pack loads");
        const MessagePackReadResult read = catalog.load(source, "fr-fr");
        require(!read && read.error != MessagePackError::none, "the faulty pack is refused");
        require(!catalog.translated() && catalog.language().tag == "en-us", "a refused load leaves the built-in language");
        require_text(catalog.text(open_message), "Open…", "a refused load drops the earlier pack");
    }
    std::string many;
    for (std::size_t index = 0U; index <= maximum_message_pack_entries; ++index) {
        many += term("m-" + std::to_string(index), "x");
    }
    MessageCatalog catalog(built_in);
    require(catalog.load(pack(many), "fr-fr").error == MessagePackError::too_many_entries, "too many terms");
    require(catalog.load(pack(""), "de-de").error == MessagePackError::language_mismatch,
            "a pack for another language than asked is refused");
    require(static_cast<bool>(catalog.load("\xEF\xBB\xBF" + pack(""), "FR_fr")), "a byte order mark and any tag spelling");
    const MessagePackReadResult other_sections = catalog.load(
        "<locale xml:lang=\"fr-fr\" name=\"F\" version=\"3\"><info><rights>x</rights></info>"
        "<controls><control name=\"main\" text=\"Principal\"/></controls><terms>" +
            term("open", "Ouvrir…") + "</terms></locale>",
        "fr-fr");
    require(other_sections && catalog.text(open_message) == "Ouvrir…",
            "the locale file's other sections are passed over");
}

void per_entry_text_faults() {
    MessageCatalog catalog(built_in);
    const MessagePackReadResult read = catalog.load(
        pack(term("bell", "Cloche\x7F") + term("isolate", "\xE2\x81\xA7open") + term("line", "Ligne\nsuivante") +
             term("spaces", "  couleur ") + term("empty", "") + "<term name=\"Bad_Name\">x</term><term>y</term>" +
             "<term name=\"short\" form=\"short\">c</term><term name=\"plural\"><single>a</single></term>"),
        "fr-fr");
    require(static_cast<bool>(read), "per-entry faults keep the pack");
    const std::string_view expected[] = {"bell", "isolate", "empty", "Bad_Name", "", "short", "plural"};
    require(read.rejections.size() == std::size(expected), "each faulty term is refused on its own");
    const Message bell{"bell", "Bell"};
    const Message line{"line", "Line\nnext"};
    const Message spaces{"spaces", "  color "};
    require_text(catalog.text(bell), "Bell", "a refused entry shows the built-in text");
    require_text(catalog.text(line), "Ligne\nsuivante", "a line feed is display text");
    require_text(catalog.text(spaces), "  couleur ", "a term's white space is kept");
}

// The class: a text that reaches the program as a value translates through
// the one declared message with that text; two names for one text, or none,
// show the text as it came.
void values_translate_through_declared_messages() {
    const Message declared[] = {
        {"brush-round", "Round"},
        {"shape-round", "Round"},
        {"brush-square", "Square"},
        {"error-folder", "Choose a folder"},
    };
    MessageCatalog catalog(built_in);
    catalog.declare(declared);
    require(static_cast<bool>(catalog.load(pack(term("brush-round", "Rond") + term("shape-round", "Arrondi") +
                                                term("brush-square", "Carré") + term("error-folder", "Choisissez")),
                                           "fr-fr")),
            "the pack loads");
    require_text(catalog.text_for("Square"), "Carré", "a declared value translates");
    require_text(catalog.text_for("Choose a folder"), "Choisissez", "an exception's declared text translates");
    require_text(catalog.text_for("Round"), "Round", "a text declared under two names is never guessed");
    require_text(catalog.text(declared[0]), "Rond", "by name, each of the two still translates");
    require_text(catalog.text_for("Unknown"), "Unknown", "an undeclared value shows as it came");
}

// The class: whatever write_message_pack writes, the catalog reads back
// with the same texts (markup characters, white space, line ends, bidi
// text, right-to-left identity).
void written_packs_read_back() {
    const Message messages[] = {
        {"angle", "a < b & c > d \"quoted\" 'single'"},
        {"edges", "  leading and trailing  "},
        {"lines", "\none\ntwo\n"},
        {"tab", "a\tb"},
        {"hebrew", "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D {name}"},
    };
    const AvailableLanguage hebrew{"he-il", "עברית & co", HostTextDirection::right_to_left, {}};
    const XmlWriteResult written = write_message_pack(hebrew, messages);
    require(static_cast<bool>(written), "the pack is written");
    MessageCatalog catalog(built_in);
    const MessagePackReadResult read = catalog.load(written.text, "he-il");
    require(read && read.rejections.empty() && catalog.size() == std::size(messages),
            "the written pack reads every term back without refusals");
    require(catalog.language().name == hebrew.name && catalog.language().direction == HostTextDirection::right_to_left,
            "the identity reads back");
    for (const Message& message : messages) {
        require_text(catalog.text(message), message.text, "each text reads back exactly");
    }
}

// The class: for every preference list, the choice is an available
// language or the built-in one, and never another script of the language.
void language_matching() {
    const std::vector<AvailableLanguage> languages{
        built_in,
        {"fr-fr", "Français", HostTextDirection::left_to_right, {}},
        {"zh-cn", "简体中文", HostTextDirection::left_to_right, {}},
        {"zh-tw", "繁體中文", HostTextDirection::left_to_right, {}},
        {"he-il", "עברית", HostTextDirection::right_to_left, {}},
        {"pa-in", "ਪੰਜਾਬੀ", HostTextDirection::left_to_right, {}},
        {"pa-pk", "پنجابی", HostTextDirection::right_to_left, {}},
    };
    struct Case final {
        std::vector<std::string> preferences;
        std::string_view expected;
    };
    const Case cases[] = {
        {{"xx", "fr-CA"}, "fr-fr"},     {{"zh-Hant-HK"}, "zh-tw"},     {{"zh-Hans-SG"}, "zh-cn"},
        {{"zh-HK"}, "zh-tw"},           {{"zh"}, "zh-cn"},             {{"en-GB", "fr"}, "en-us"},
        {{"pa-Arab-PK"}, "pa-pk"},      {{"pa"}, "pa-in"},             {{"xx"}, "en-us"},
        {{"iw_IL.UTF-8"}, "he-il"},     {{}, "en-us"},                 {{"../fr"}, "en-us"},
        {{"de", "he"}, "he-il"},        {{"fr-fr"}, "fr-fr"},
    };
    for (const Case& item : cases) {
        require_text(match_language(item.preferences, languages, "en-us"), item.expected, "the matched language");
    }
    const std::vector<AvailableLanguage> traditional_only{built_in, {"zh-tw", "繁體中文", HostTextDirection::left_to_right, {}}};
    require_text(match_language(std::vector<std::string>{"zh-CN"}, traditional_only, "en-us"), "en-us",
                 "Simplified Chinese never falls back to Traditional");
    HostLocale host = portable_host_locale();
    host.name = "fr-FR";
    require_text(choose_language("system", host, languages, "en-us"), "fr-fr", "the host's name when no list");
    host.languages = {"he-il", "fr-fr"};
    require_text(choose_language("", host, languages, "en-us"), "he-il", "the host's list in order");
    require_text(choose_language("zh-tw", host, languages, "en-us"), "zh-tw", "the user's choice wins");
}

void discovery() {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "gui-forms-message-pack-tests";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    {
        std::ofstream(folder / "locales-fr-fr.xml", std::ios::binary) << pack(term("open", "Ouvrir…"));
        std::ofstream(folder / "locales-de-de.xml", std::ios::binary) << pack("");
        std::ofstream(folder / "locales-en-us.xml", std::ios::binary) << pack(term("open", "Open…"), "en-us");
        std::ofstream(folder / "fr-fr.json", std::ios::binary) << "{}";
        std::ofstream(folder / "notes.txt", std::ios::binary) << "x";
    }
    const std::vector<AvailableLanguage> scanned = discover_message_packs(folder, built_in);
    require(scanned.size() == 2U && scanned[0].tag == "en-us" && scanned[1].tag == "fr-fr",
            "a scan lists the built-in language and the packs that load as named, not the source pack");
    MessageCatalog catalog(built_in);
    require(static_cast<bool>(catalog.load_file(scanned[1].file, scanned[1].tag)) &&
                catalog.text(open_message) == "Ouvrir…",
            "a discovered pack loads from its file");
    require(message_pack_file_name("pa-pk") == "locales-pa-pk.xml", "the pack's file name");
    {
        std::ofstream(folder / "languages.index", std::ios::binary)
            << "ja-jp\t日本語\tltr\nar\tالعربية\trtl\nbad line\nen-us\tEnglish\tltr\n";
    }
    const std::vector<AvailableLanguage> indexed = discover_message_packs(folder, built_in);
    require(indexed.size() == 3U && indexed[1].tag == "ar" && indexed[1].direction == HostTextDirection::right_to_left &&
                indexed[2].tag == "ja-jp" && indexed[2].file.filename() == "locales-ja-jp.xml",
            "an index lists its languages alone, sorted, without the built-in one twice");
    require(discover_message_packs(folder / "absent", built_in).size() == 1U, "a missing folder lists the built-in language");
    std::filesystem::remove_all(folder);
}

} // namespace

int main() {
    try {
        placeholder_mismatch_never_shows_a_broken_string();
        matching_placeholders_translate();
        structural_faults_refuse_the_pack();
        per_entry_text_faults();
        values_translate_through_declared_messages();
        written_packs_read_back();
        language_matching();
        discovery();
    } catch (const std::exception& error) {
        std::cerr << "message_catalog_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "message_catalog_tests: passed\n";
    return EXIT_SUCCESS;
}
