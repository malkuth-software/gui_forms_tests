// The locale system's messages (include/gui_forms/text/messages): message
// packs, placeholders and the choice of a language from the host's
// preferences.
//
// The classes hunted:
// - no placeholder mismatch, of any kind, ever shows a broken string: the
//   built-in text is shown, fully substituted, and the refusal is listed;
// - every structural fault refuses the whole pack and leaves the built-in
//   language, never a half-loaded one;
// - language matching never crosses a known script boundary and always ends
//   in an available language or the built-in one.
#include "gui_forms/host/types/host_locale/host_locale.hpp"
#include "gui_forms/text/messages/messages.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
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

std::string pack(std::string_view entries) {
    std::string text = R"({"@language":"fr-fr","@name":"Français","@direction":"ltr")";
    if (!entries.empty()) {
        text += ',';
        text += entries;
    }
    text += '}';
    return text;
}

// JSON string body for `text` (quotes and backslashes escaped).
std::string quoted(std::string_view text) {
    std::string out = "\"";
    for (const char character : text) {
        if (character == '"' || character == '\\') out += '\\';
        out += character;
    }
    out += '"';
    return out;
}

// One message, its arguments, and translations that each break its
// placeholders in one way.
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

// The class: whatever way a translation breaks a message's placeholders,
// the user reads the built-in sentence with every value in place and no
// placeholder left showing.
void placeholder_mismatch_never_shows_a_broken_string() {
    for (const MismatchCase& item : mismatch_cases()) {
        for (const std::string& broken : item.broken) {
            MessageCatalog catalog(built_in);
            const MessagePackReadResult read =
                catalog.load(pack(quoted(item.message) + ":" + quoted(broken) + R"(,"Open…":"Ouvrir…")"), "fr-fr");
            require(static_cast<bool>(read), "a pack with one broken entry still loads");
            require(read.rejections.size() == 1U &&
                        read.rejections[0].reason == MessageRefusal::placeholder_mismatch &&
                        read.rejections[0].message == item.message,
                    "the broken entry is listed as a placeholder mismatch");
            require_text(catalog.text(item.message), item.message, "the built-in text is shown for a broken entry");
            require_text(catalog.text("Open…"), "Ouvrir…", "the pack's other entries are kept");
            std::vector<std::string> values;
            const std::vector<MessageArgument> arguments = arguments_for(message_placeholders(item.message), values);
            const std::string shown = catalog.format(item.message, arguments);
            for (const std::string& value : values) {
                require(shown.find(value) != std::string::npos, "every value is in the shown sentence");
            }
            require(message_placeholders(shown).empty(), "no placeholder is left in the shown sentence");
        }
    }
}

void matching_placeholders_translate() {
    MessageCatalog catalog(built_in);
    const MessagePackReadResult read =
        catalog.load(pack(R"("{count} of {total} files":"{total} : {count} fichiers","File {name}":"Fichier {name}")"),
                     "fr-fr");
    require(read && read.rejections.empty(), "reordered placeholders are the same placeholders");
    const MessageArgument arguments[] = {{"count", "3"}, {"total", "9"}};
    require_text(catalog.format("{count} of {total} files", arguments), "9 : 3 fichiers",
                 "reordered placeholders are substituted");
    const MessageArgument recursive[] = {{"name", "{name}.png"}};
    require_text(catalog.format("File {name}", recursive), "Fichier {name}.png",
                 "a substituted value is never read for placeholders");
    require_text(catalog.text("Absent"), "Absent", "a missing entry shows the built-in text");
}

// The class: a structural fault refuses the whole pack; the catalog then
// shows the built-in language, even after an earlier pack.
void structural_faults_refuse_the_pack() {
    const std::string refused[] = {
        R"({"@language":"fr-fr","@name":"F","@direction":"rtl","x":"a","x":"b"})",
        R"({"@language":"fr-fr","@name":"F","@direction":"ltr","x":"\uD800"})",
        R"({"@language":"fr-fr","@name":"F","@direction":"ltr","x":"\uDC00"})",
        R"({"@language":"fr-fr","@name":"F","@direction":"ltr","x":"\u0000"})",
        R"({"@language":"fr-fr","@name":"F","@direction":"ltr","x":2})",
        R"({"@language":"fr-fr","@name":"F","@direction":"ltr","x":""})",
        R"({"@language":"fr-fr","@name":"F","@direction":"bad","x":"yes"})",
        R"({"@language":"en-us","@name":"F","@direction":"ltr","x":"yes"})",
        R"({"@language":"fr-fr","@name":"F","@direction":"ltr"}garbage)",
        R"({"@language":"fr-fr","@name":"F","@direction":"ltr","@format":2})",
        R"({"@language":"fr-fr","@direction":"ltr"})",
        R"({"@language":"../fr","@name":"F","@direction":"ltr"})",
        R"(["fr-fr"])",
        std::string("{\"@language\":\"fr-fr\",\"@name\":\"") + char(0xc0) + char(0x80) + "\",\"@direction\":\"ltr\"}",
    };
    for (const std::string& source : refused) {
        MessageCatalog catalog(built_in);
        require(static_cast<bool>(catalog.load(pack(R"("Open…":"Ouvrir…")"), "fr-fr")), "the good pack loads");
        const MessagePackReadResult read = catalog.load(source, "fr-fr");
        require(!read && read.error != MessagePackError::none, "the faulty pack is refused");
        require(!catalog.translated() && catalog.language().tag == "en-us", "a refused load leaves the built-in language");
        require_text(catalog.text("Open…"), "Open…", "a refused load drops the earlier pack");
    }
    MessageCatalog catalog(built_in);
    require(catalog.load(pack(""), "de-de").error == MessagePackError::language_mismatch,
            "a pack for another language than asked is refused");
    require(static_cast<bool>(catalog.load("\xEF\xBB\xBF" + pack(""), "FR_fr")), "a byte order mark and any tag spelling");
}

void per_entry_text_faults() {
    MessageCatalog catalog(built_in);
    const MessagePackReadResult read = catalog.load(
        pack(R"("Bell":"Cloche\u0007","Isolate":"⁧open","Line":"Ligne\nsuivante")"), "fr-fr");
    require(static_cast<bool>(read), "per-entry faults keep the pack");
    require(read.rejections.size() == 2U, "the control character and the open isolate are refused");
    require_text(catalog.text("Bell"), "Bell", "a refused entry shows the built-in text");
    require_text(catalog.text("Line"), "Ligne\nsuivante", "a line feed is display text");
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
        std::ofstream(folder / "fr-fr.json", std::ios::binary) << pack(R"("Open…":"Ouvrir…")");
        std::ofstream(folder / "de-de.json", std::ios::binary) << pack("");
        std::ofstream(folder / "notes.txt", std::ios::binary) << "x";
    }
    const std::vector<AvailableLanguage> scanned = discover_message_packs(folder, built_in);
    require(scanned.size() == 2U && scanned[0].tag == "en-us" && scanned[1].tag == "fr-fr",
            "a scan lists the built-in language and the packs that load as named");
    MessageCatalog catalog(built_in);
    require(static_cast<bool>(catalog.load_file(scanned[1].file, scanned[1].tag)) && catalog.text("Open…") == "Ouvrir…",
            "a discovered pack loads from its file");
    {
        std::ofstream(folder / "languages.index", std::ios::binary)
            << "ja-jp\t日本語\tltr\nar\tالعربية\trtl\nbad line\nen-us\tEnglish\tltr\n";
    }
    const std::vector<AvailableLanguage> indexed = discover_message_packs(folder, built_in);
    require(indexed.size() == 3U && indexed[1].tag == "ar" && indexed[1].direction == HostTextDirection::right_to_left &&
                indexed[2].tag == "ja-jp",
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
        language_matching();
        discovery();
    } catch (const std::exception& error) {
        std::cerr << "message_catalog_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "message_catalog_tests: passed\n";
    return EXIT_SUCCESS;
}
