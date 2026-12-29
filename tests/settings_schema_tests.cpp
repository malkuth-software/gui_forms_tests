// Declared settings schemas (gui-study item 31): the .settings reader, the
// typed class and settings form generators, and gui_forms::SettingsFields
// over gui_forms::Settings. The tests hunt classes, not cases:
// - every malformed shape of a document is refused with its code and line;
// - every type round-trips through a binding write, a save and a reopen;
// - for every type, a stored value the schema refuses reads as the default
//   with exactly one diagnostic and leaves the file at the next save, and a
//   write outside the type or range is refused without changing the value;
// - after any sequence of writes and resets, the store holds exactly the
//   settings whose values differ from their defaults;
// - a schema that adds a key keeps every old value, and one that removes,
//   retypes or narrows keys under a raised version keeps every value that
//   still reads, with one diagnostic per dropped key (a removed key only
//   when the file held a value for it);
// - the generated settings form is a form the compiler accepts (it needs the
//   form layout's `pair` element).

#include "src/core/form_language/settings_schema/settings_schema.hpp"
#include "src/core/theme_language/diagnostics/theme_diagnostics.hpp"
#include "src/core/theme_language/source_text/theme_source_text.hpp"

#include "gui_forms/binding/binding_provider/binding_provider.hpp"
#include "gui_forms/binding/binding_source/binding_source.hpp"
#include "gui_forms/binding/value/binding_value.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/settings.hpp"
#include "gui_forms/controls/settings_schema.hpp"
#include "gui_forms/forms/form_documents/form_documents.hpp"
#include "gui_forms/window/window.hpp"

#include <stxlib/path.hpp>
#include <stxlib/settings.hpp>
#include <stxlib/text.hpp>

#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

namespace fl = gui_forms::form_language;
namespace tl = gui_forms::theme_language;
using gui_forms::BindingValue;
using gui_forms::BindingWriteStatus;
using gui_forms::Color;
using gui_forms::SettingDeclaration;
using gui_forms::SettingIssue;
using gui_forms::SettingType;

int failures = 0;

void require(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}

// -- the reader -----------------------------------------------------------------

struct Read final {
    fl::SettingsSchemaOutcome outcome{fl::SettingsSchemaOutcome::refused};
    fl::SettingsSchemaDocument document{};
    tl::ThemeDiagnosticList diagnostics{};
};

void read(std::string_view text, Read& result) {
    tl::ThemeSource source{};
    source.file = "sample.settings";
    source.text = text;
    result.outcome = fl::read_settings_schema(source, result.document, result.diagnostics);
}

[[nodiscard]] bool first_is(const Read& result, tl::DiagnosticCode code, std::uint32_t line) {
    if (result.outcome != fl::SettingsSchemaOutcome::refused || result.diagnostics.records().empty()) return false;
    const tl::ThemeDiagnostic& first = result.diagnostics.records()[0];
    return first.code == code && first.position.line.value == line && first.file == "sample.settings";
}

constexpr std::string_view head = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                                  "<settings xmlns=\"urn:gui-forms:settings:1\">\n";
constexpr std::string_view tail = "</settings>\n";

[[nodiscard]] std::string wrapped(std::string_view body) {
    std::string text(head);
    text += body;
    text += tail;
    return text;
}

// One setting of every type, the sample every runtime test opens.
constexpr std::string_view every_type =
    "  <setting key=\"editor.auto-save\" type=\"bool\" default=\"true\" label=\"_Save\" description=\"Saves.\"/>\n"
    "  <setting key=\"editor.tab-width\" type=\"integer\" minimum=\"1\" maximum=\"16\" default=\"4\" label=\"_Tab\"/>\n"
    "  <setting key=\"view.zoom\" type=\"number\" minimum=\"0.5\" maximum=\"4\" default=\"1\" decimal-places=\"2\""
    " label=\"_Zoom\"/>\n"
    "  <setting key=\"editor.font\" type=\"text\" default=\"Menlo\" maximum-bytes=\"16\" label=\"_Font\"/>\n"
    "  <setting key=\"view.theme\" type=\"choice\" default=\"system\" label=\"T_heme\">\n"
    "    <option name=\"light\" label=\"Light\"/>\n"
    "    <option name=\"dark\" label=\"Dark\"/>\n"
    "    <option name=\"system\" label=\"Same as the system\"/>\n"
    "  </setting>\n"
    "  <setting key=\"view.accent\" type=\"colour\" default=\"#3366CC\" label=\"_Accent\"/>\n"
    "  <setting key=\"files.projects\" type=\"path\" default=\"/tmp\" label=\"_Projects\"/>\n";

void test_read_every_type() {
    Read result{};
    read(wrapped(every_type), result);
    require(result.outcome == fl::SettingsSchemaOutcome::read, "read: one setting of every type is read");
    require(result.document.settings.size() == 7U, "read: seven settings");
    if (result.document.settings.size() != 7U) return;
    const std::vector<fl::SchemaSetting>& settings = result.document.settings;
    require(settings[0].type == fl::SchemaSettingType::boolean && settings[0].boolean_default &&
                settings[0].description == "Saves.",
            "read: a bool, its default and description");
    require(settings[1].integer_minimum == 1 && settings[1].integer_maximum == 16 && settings[1].integer_default == 4,
            "read: an integer's range and default");
    require(settings[2].number_default == 1.0 && settings[2].decimal_places == 2U, "read: a number");
    require(settings[3].text_default == "Menlo" && settings[3].maximum_bytes == 16U, "read: a text");
    require(settings[4].options.size() == 3U && settings[4].choice_default == 2U, "read: a choice names its default");
    require(settings[5].colour_default == Color::rgba(0x33, 0x66, 0xCC, 0xFF), "read: #RRGGBB is opaque");
    require(settings[6].maximum_bytes == 4096U, "read: a path's default limit");
    require(fl::setting_member_name("editor.tab-width") == "editor_tab_width", "read: a key's member name");
}

// Every malformed shape the reader refuses, each with its code and line.
void test_refusals() {
    struct Case final {
        std::string_view body;
        tl::DiagnosticCode code;
        std::uint32_t line;
        std::string_view name;
    };
    const std::vector<Case> cases{
        {"  <option name=\"a\" label=\"A\"/>\n", tl::DiagnosticCode::form_type_unknown, 3U, "an option outside a choice"},
        {"  <set key=\"a\" type=\"bool\" default=\"true\" label=\"A\"/>\n", tl::DiagnosticCode::form_type_unknown, 3U,
         "an unknown element"},
        {"  <setting key=\"a\" type=\"bool\" default=\"true\" label=\"A\" minimum=\"0\"/>\n",
         tl::DiagnosticCode::form_property_unknown, 3U, "an attribute the type does not take"},
        {"  <setting key=\"a\" type=\"bool\" default=\"true\" label=\"A\" colour=\"red\"/>\n",
         tl::DiagnosticCode::form_property_unknown, 3U, "an unknown attribute"},
        {"  <setting type=\"bool\" default=\"true\" label=\"A\"/>\n", tl::DiagnosticCode::form_value_invalid, 3U,
         "a missing key"},
        {"  <setting key=\"a\" default=\"true\" label=\"A\"/>\n", tl::DiagnosticCode::form_value_invalid, 3U,
         "a missing type"},
        {"  <setting key=\"a\" type=\"bool\" label=\"A\"/>\n", tl::DiagnosticCode::form_value_invalid, 3U,
         "a missing default"},
        {"  <setting key=\"a\" type=\"bool\" default=\"true\"/>\n", tl::DiagnosticCode::form_value_invalid, 3U,
         "a missing label"},
        {"  <setting key=\"a\" type=\"bool\" default=\"true\" label=\"\"/>\n", tl::DiagnosticCode::form_value_invalid,
         3U, "an empty label"},
        {"  <setting key=\"a\" type=\"flag\" default=\"true\" label=\"A\"/>\n", tl::DiagnosticCode::form_value_invalid,
         3U, "an unknown type"},
        {"  <setting key=\"Editor\" type=\"bool\" default=\"true\" label=\"A\"/>\n",
         tl::DiagnosticCode::form_value_invalid, 3U, "a key in capitals"},
        {"  <setting key=\"1st\" type=\"bool\" default=\"true\" label=\"A\"/>\n",
         tl::DiagnosticCode::form_value_invalid, 3U, "a key beginning with a digit"},
        {"  <setting key=\"a..b\" type=\"bool\" default=\"true\" label=\"A\"/>\n",
         tl::DiagnosticCode::form_value_invalid, 3U, "a key with an empty segment"},
        {"  <setting key=\"a-\" type=\"bool\" default=\"true\" label=\"A\"/>\n",
         tl::DiagnosticCode::form_value_invalid, 3U, "a key ending in '-'"},
        {"  <setting key=\"ribbon.state\" type=\"bool\" default=\"true\" label=\"A\"/>\n",
         tl::DiagnosticCode::form_value_invalid, 3U, "a key in Settings' namespace"},
        {"  <setting key=\"gui-forms.types\" type=\"bool\" default=\"true\" label=\"A\"/>\n",
         tl::DiagnosticCode::form_value_invalid, 3U, "a key in the settings layer's namespace"},
        {"  <setting key=\"sync.password\" type=\"text\" default=\"\" label=\"A\"/>\n",
         tl::DiagnosticCode::form_value_invalid, 3U, "a secret key"},
        {"  <setting key=\"a\" type=\"bool\" default=\"true\" label=\"A\"/>\n"
         "  <setting key=\"a\" type=\"bool\" default=\"true\" label=\"A\"/>\n",
         tl::DiagnosticCode::form_identity_repeated, 4U, "a repeated key"},
        {"  <setting key=\"a.b\" type=\"bool\" default=\"true\" label=\"A\"/>\n"
         "  <setting key=\"a-b\" type=\"bool\" default=\"true\" label=\"A\"/>\n",
         tl::DiagnosticCode::form_identity_repeated, 4U, "two keys with one member name"},
        {"  <setting key=\"fields\" type=\"bool\" default=\"true\" label=\"A\"/>\n",
         tl::DiagnosticCode::form_identity_repeated, 3U, "a key naming a reserved member"},
        {"  <setting key=\"a\" type=\"bool\" default=\"yes\" label=\"A\"/>\n", tl::DiagnosticCode::form_value_invalid,
         3U, "a bool default that is no bool"},
        {"  <setting key=\"a\" type=\"integer\" minimum=\"0\" maximum=\"9\" default=\"10\" label=\"A\"/>\n",
         tl::DiagnosticCode::form_value_invalid, 3U, "an integer default outside its range"},
        {"  <setting key=\"a\" type=\"integer\" minimum=\"0\" maximum=\"9\" default=\"1.5\" label=\"A\"/>\n",
         tl::DiagnosticCode::form_value_invalid, 3U, "an integer default that is no integer"},
        {"  <setting key=\"a\" type=\"integer\" minimum=\"9\" maximum=\"0\" default=\"1\" label=\"A\"/>\n",
         tl::DiagnosticCode::form_value_invalid, 3U, "an empty integer range"},
        {"  <setting key=\"a\" type=\"integer\" minimum=\"0\" maximum=\"9007199254740993\" default=\"1\" label=\"A\"/>\n",
         tl::DiagnosticCode::form_value_invalid, 3U, "an integer range past 2^53"},
        {"  <setting key=\"a\" type=\"integer\" maximum=\"9\" default=\"1\" label=\"A\"/>\n",
         tl::DiagnosticCode::form_value_invalid, 3U, "an integer without a minimum"},
        {"  <setting key=\"a\" type=\"number\" minimum=\"0\" maximum=\"1\" default=\"2\" label=\"A\"/>\n",
         tl::DiagnosticCode::form_value_invalid, 3U, "a number default outside its range"},
        {"  <setting key=\"a\" type=\"number\" minimum=\"0\" maximum=\"inf\" default=\"0\" label=\"A\"/>\n",
         tl::DiagnosticCode::form_value_invalid, 3U, "an infinite number bound"},
        {"  <setting key=\"a\" type=\"number\" minimum=\"0\" maximum=\"1\" default=\"0\" decimal-places=\"13\""
         " label=\"A\"/>\n",
         tl::DiagnosticCode::form_value_invalid, 3U, "too many decimal places"},
        {"  <setting key=\"a\" type=\"text\" default=\"toolong\" maximum-bytes=\"3\" label=\"A\"/>\n",
         tl::DiagnosticCode::form_value_invalid, 3U, "a text default past its limit"},
        {"  <setting key=\"a\" type=\"text\" default=\"\" maximum-bytes=\"0\" label=\"A\"/>\n",
         tl::DiagnosticCode::form_value_invalid, 3U, "a zero text limit"},
        {"  <setting key=\"a\" type=\"path\" default=\"a&#9;b\" label=\"A\"/>\n", tl::DiagnosticCode::form_value_invalid,
         3U, "a path default holding a control character"},
        {"  <setting key=\"a\" type=\"colour\" default=\"red\" label=\"A\"/>\n", tl::DiagnosticCode::form_value_invalid,
         3U, "a colour default that is no #RRGGBB"},
        {"  <setting key=\"a\" type=\"colour\" default=\"#12345G\" label=\"A\"/>\n",
         tl::DiagnosticCode::form_value_invalid, 3U, "a colour default with no hexadecimal digit"},
        {"  <setting key=\"a\" type=\"choice\" default=\"x\" label=\"A\"/>\n", tl::DiagnosticCode::form_value_invalid,
         3U, "a choice without options"},
        {"  <setting key=\"a\" type=\"choice\" default=\"x\" label=\"A\">\n"
         "    <option name=\"y\" label=\"Y\"/>\n"
         "  </setting>\n",
         tl::DiagnosticCode::form_value_invalid, 3U, "a choice default naming no option"},
        {"  <setting key=\"a\" type=\"choice\" default=\"y\" label=\"A\">\n"
         "    <option name=\"y\" label=\"Y\"/>\n"
         "    <option name=\"y\" label=\"Again\"/>\n"
         "  </setting>\n",
         tl::DiagnosticCode::form_identity_repeated, 5U, "a repeated option name"},
        {"  <setting key=\"a\" type=\"choice\" default=\"y\" label=\"A\">\n"
         "    <option name=\"Y\" label=\"Y\"/>\n"
         "  </setting>\n",
         tl::DiagnosticCode::form_value_invalid, 4U, "an option name in capitals"},
        {"  <setting key=\"a\" type=\"choice\" default=\"y\" label=\"A\">\n"
         "    <option name=\"y\" label=\"Y\" value=\"1\"/>\n"
         "  </setting>\n",
         tl::DiagnosticCode::form_property_unknown, 4U, "an option attribute"},
        {"  <setting key=\"a\" type=\"bool\" default=\"true\" label=\"A\">text</setting>\n",
         tl::DiagnosticCode::form_xml_invalid, 3U, "text inside a setting"},
    };
    for (const Case& refused : cases) {
        Read result{};
        result.document.settings.push_back(fl::SchemaSetting{.key = "kept"});
        read(wrapped(refused.body), result);
        require(first_is(result, refused.code, refused.line), "refused: " + std::string(refused.name));
        require(result.document.settings.size() == 1U && result.document.settings[0].key == "kept",
                "refused: the document is unchanged by " + std::string(refused.name));
    }
    Read wrong_root{};
    read("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<form xmlns=\"urn:gui-forms:settings:1\"/>\n", wrong_root);
    require(first_is(wrong_root, tl::DiagnosticCode::form_root_invalid, 2U), "refused: another root is E801");
    Read wrong_namespace{};
    read("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<settings xmlns=\"urn:gui-forms:form:1\"/>\n", wrong_namespace);
    require(first_is(wrong_namespace, tl::DiagnosticCode::form_xml_invalid, 2U), "refused: another namespace is E821");
    Read root_attribute{};
    read("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<settings xmlns=\"urn:gui-forms:settings:1\" id=\"x\"/>\n",
         root_attribute);
    require(first_is(root_attribute, tl::DiagnosticCode::form_property_unknown, 2U),
            "refused: an attribute on the root is E804");
}

// -- the generators -------------------------------------------------------------

[[nodiscard]] fl::SettingsGeneratorOptions generator_options() {
    fl::SettingsGeneratorOptions options{};
    options.class_name = "EditorSettings";
    options.namespace_name = "editor";
    options.source_name = "editor.settings";
    return options;
}

void test_generated_class() {
    Read result{};
    read(wrapped(every_type), result);
    std::string generated{};
    fl::generate_settings_cpp(result.document, generator_options(), generated);
    require(generated.find("class EditorSettings final {") != std::string::npos, "class: the class is declared");
    require(generated.find("namespace editor {") != std::string::npos, "class: in its namespace");
    for (const fl::SchemaSetting& setting : result.document.settings) {
        const std::string member = fl::setting_member_name(setting.key);
        require(generated.find(" " + member + "() const") != std::string::npos, "class: a getter for " + member);
        require(generated.find(" set_" + member + "(") != std::string::npos, "class: a setter for " + member);
        require(generated.find("{.key = \"" + setting.key + "\"") != std::string::npos,
                "class: a declaration for " + setting.key);
    }
    require(generated.find("view_theme_choices_") != std::string::npos, "class: a choice's options");
    std::string again{};
    fl::generate_settings_cpp(result.document, generator_options(), again);
    require(again == generated, "class: generation is deterministic");
    fl::SettingsGeneratorOptions bad = generator_options();
    bad.class_name = "class";
    bool threw = false;
    try {
        fl::generate_settings_cpp(result.document, bad, again);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    require(threw && again == generated, "class: a keyword class name throws and writes nothing");
}

// The settings form: one pair per setting whose editor binds the setting's
// field by key, accepted by the form compiler's check. Needs the form
// layout's `pair` element (gui-study item 18) in the registry.
void test_generated_form() {
    Read result{};
    read(wrapped(every_type), result);
    std::string form{};
    fl::generate_settings_form(result.document, generator_options(), form);
    std::size_t pairs = 0U;
    for (std::size_t at = form.find("<pair>"); at != std::string::npos; at = form.find("<pair>", at + 1U)) {
        ++pairs;
    }
    require(pairs == result.document.settings.size(), "form: one pair per setting");
    for (const fl::SchemaSetting& setting : result.document.settings) {
        require(form.find("field=\"" + setting.key + "\"") != std::string::npos,
                "form: a binding by key for " + setting.key);
        require(form.find("id=\"settings." + setting.key + ".caption\"") != std::string::npos,
                "form: a lead for " + setting.key);
    }
    require(form.find("accessible-description=\"Saves.\"") != std::string::npos, "form: the description");
    const gui_forms::FormDocumentSchema& schema = gui_forms::FormDocumentSchema::registry();
    const gui_forms::FormDocumentCheck checked =
        gui_forms::check_form_document(schema, "settings.form", 13U, form.data(), form.size());
    require(checked.compiled(), "form: the generated settings form compiles");
}

// -- the runtime ----------------------------------------------------------------

// A fresh pair of folders under the temporary directory.
struct Folders final {
    std::filesystem::path root{};
    std::filesystem::path roaming{};
    std::filesystem::path local{};

    explicit Folders(const std::string& name) {
        const std::int64_t stamp =
            static_cast<std::int64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
        root = std::filesystem::temp_directory_path() /
               ("gui_forms_settings_schema_" + name + "_" + std::to_string(stamp));
        roaming = root / "roaming";
        local = root / "local";
        std::filesystem::create_directories(roaming);
        std::filesystem::create_directories(local);
    }

    ~Folders() {
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
    }

    Folders(const Folders&) = delete;
    Folders& operator=(const Folders&) = delete;
};

[[nodiscard]] stxlib::Path path_of(const std::filesystem::path& path) {
    // stxlib::Path separates with '/' on every host; the generic form is
    // the host path in it (C:/Users/... on Windows).
    const std::u8string generic = path.generic_u8string();
    const std::string text(generic.begin(), generic.end());
    const stxlib::OperationResult<stxlib::TextView> checked = stxlib::validate_utf8(text.data(), text.size());
    stxlib::OperationResult<stxlib::Path> parsed = stxlib::Path::parse(*checked.value());
    require(parsed.succeeded(), "a temporary path parses");
    stxlib::Path result = std::move(parsed).take_value();
    return result;
}

// What a generated class's declarations hold, from a read document: the
// declarations borrow the document's strings and the choices below.
struct Declared final {
    std::vector<std::vector<gui_forms::SettingChoice>> choices{};
    std::vector<SettingDeclaration> declarations{};
};

[[nodiscard]] SettingType runtime_type(fl::SchemaSettingType type) {
    switch (type) {
    case fl::SchemaSettingType::boolean: return SettingType::boolean;
    case fl::SchemaSettingType::integer: return SettingType::integer;
    case fl::SchemaSettingType::number: return SettingType::number;
    case fl::SchemaSettingType::text: return SettingType::text;
    case fl::SchemaSettingType::choice: return SettingType::choice;
    case fl::SchemaSettingType::colour: return SettingType::colour;
    case fl::SchemaSettingType::path: return SettingType::path;
    }
    return SettingType::boolean;
}

void declare_from(const fl::SettingsSchemaDocument& document, Declared& declared) {
    declared.choices.reserve(document.settings.size());
    for (const fl::SchemaSetting& setting : document.settings) {
        std::vector<gui_forms::SettingChoice>& choices = declared.choices.emplace_back();
        for (const fl::SchemaSettingOption& option : setting.options) {
            choices.push_back(gui_forms::SettingChoice{.name = option.name, .label = option.label});
        }
        declared.declarations.push_back(SettingDeclaration{
            .key = setting.key,
            .type = runtime_type(setting.type),
            .label = setting.label,
            .description = setting.description,
            .boolean_default = setting.boolean_default,
            .integer_minimum = setting.integer_minimum,
            .integer_maximum = setting.integer_maximum,
            .integer_default = setting.integer_default,
            .number_minimum = setting.number_minimum,
            .number_maximum = setting.number_maximum,
            .number_default = setting.number_default,
            .decimal_places = setting.decimal_places,
            .text_default = setting.text_default,
            .maximum_bytes = setting.maximum_bytes,
            .choices = std::span<const gui_forms::SettingChoice>(choices),
            .choice_default = setting.choice_default,
            .colour_default = setting.colour_default,
        });
    }
}

// A schema read, declared and opened in `folders`.
struct Opened final {
    Read read{};
    Declared declared{};
    std::optional<gui_forms::Settings> settings{};
    std::optional<gui_forms::SettingsFields> fields{};
};

void open(const Folders& folders, std::string_view body, Opened& opened, std::uint32_t version = 1U) {
    read(wrapped(body), opened.read);
    require(opened.read.outcome == fl::SettingsSchemaOutcome::read, "open: the schema is read");
    declare_from(opened.read.document, opened.declared);
    stxlib::OperationResult<gui_forms::SettingsPlan> created =
        gui_forms::SettingsPlan::create("app.example.settings-schema", version);
    require(created.succeeded(), "open: a plan is created");
    gui_forms::SettingsPlan plan = std::move(created).take_value();
    require(gui_forms::declare_settings(plan, opened.declared.declarations).succeeded(),
            "open: the declarations are added");
    stxlib::OperationResult<gui_forms::Settings> settings =
        gui_forms::Settings::open_in(std::move(plan), path_of(folders.roaming), path_of(folders.local));
    require(settings.succeeded(), "open: settings open");
    opened.settings.emplace(std::move(settings).take_value());
    opened.fields.emplace(*opened.settings, opened.declared.declarations);
}

void save(Opened& opened) {
    require((*opened.settings).save().succeeded(), "save: the settings are written");
}

[[nodiscard]] stxlib::TextView view_of(std::string_view text) {
    const stxlib::OperationResult<stxlib::TextView> checked = stxlib::validate_utf8(text.data(), text.size());
    require(checked.succeeded(), "view: UTF-8");
    return checked.succeeded() ? *checked.value() : stxlib::TextView();
}

// Whether the next save leaves a line for `key` in the preferences file
// (stxlib::settings::Store::holds): a setting at its default has none.
[[nodiscard]] bool stored(Opened& opened, std::string_view key) {
    return (*opened.settings).preferences().holds(view_of(key));
}

// Puts `line` ("key=value", in the file's escapes) into the preferences
// file before its check line, as a hand edit does.
void insert_line(const Folders& folders, std::string_view line) {
    const std::filesystem::path file = folders.roaming / "preferences.settings";
    std::string text{};
    {
        std::ifstream in(file, std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    const std::size_t check = text.find("\ncheck=");
    require(check != std::string::npos, "edit: the file has a check line");
    if (check == std::string::npos) return;
    text.insert(check + 1U, std::string(line) + "\n");
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << text;
}

[[nodiscard]] std::size_t column(const gui_forms::BindingSource& source, std::string_view key) {
    const stxlib::Optional<std::size_t> found = source.column_of(key);
    require(found.present(), "source: a field per key");
    return found.present() ? *found.value() : 0U;
}

// Every type written through a form's binding, saved, and read back from a
// reopened store, through the source and the typed reads.
void test_round_trip() {
    const Folders folders("round_trip");
    {
        Opened opened{};
        open(folders, every_type, opened);
        gui_forms::SettingsFields& fields = *opened.fields;
        require(fields.diagnostics().empty(), "round trip: a fresh store has no diagnostic");
        require(fields.boolean("editor.auto-save") && fields.integer("editor.tab-width") == 4 &&
                    fields.number("view.zoom") == 1.0 && fields.text("editor.font") == "Menlo" &&
                    fields.choice("view.theme") == 2U && fields.colour("view.accent") == Color::rgba(0x33, 0x66, 0xCC, 0xFF) &&
                    fields.path("files.projects") == "/tmp",
                "round trip: a fresh store reads every default");
        const std::shared_ptr<gui_forms::Panel> root =
            gui_forms::make_control<gui_forms::Panel>(gui_forms::StableId("settings.root"));
        gui_forms::Window window(root, gui_forms::Size{200.0, 200.0});
        const std::shared_ptr<gui_forms::BindingSource> source = fields.make_binding_source(window);
        require((*source).count() == 1U && (*source).current_stable_id() == "settings", "round trip: one record");
        struct Write final {
            std::string_view key;
            BindingValue value;
        };
        const std::vector<Write> writes{
            {"editor.auto-save", BindingValue{false}},
            {"editor.tab-width", BindingValue{8.0}},
            {"view.zoom", BindingValue{2.25}},
            {"editor.font", BindingValue{std::string("Fira Code")}},
            {"view.theme", BindingValue{std::int64_t{1}}},
            {"view.accent", BindingValue{Color::rgba(0x10, 0x20, 0x30, 0x80)}},
            {"files.projects", BindingValue{std::string("/home/projects")}},
        };
        for (const Write& write : writes) {
            const gui_forms::BindingWriteResult written = (*source).write(0U, column(*source, write.key), write.value);
            require(written.status == BindingWriteStatus::accepted, "round trip: a write of " + std::string(write.key));
            const std::optional<BindingValue> read_back = (*source).current_field(write.key);
            require(read_back.has_value() && *read_back == write.value,
                    "round trip: the source reads back " + std::string(write.key));
        }
        // A program write reaches the bound source.
        require(fields.set_integer("editor.tab-width", 6).succeeded(), "round trip: a program write");
        const std::optional<BindingValue> program = (*source).current_field("editor.tab-width");
        require(program.has_value() && *program == BindingValue{6.0}, "round trip: the source sees a program write");
        save(opened);
    }
    Opened reopened{};
    open(folders, every_type, reopened);
    gui_forms::SettingsFields& fields = *reopened.fields;
    require(fields.diagnostics().empty(), "round trip: the saved file reads cleanly");
    require(!fields.boolean("editor.auto-save") && fields.integer("editor.tab-width") == 6 &&
                fields.number("view.zoom") == 2.25 && fields.text("editor.font") == "Fira Code" &&
                fields.choice("view.theme") == 1U && fields.colour("view.accent") == Color::rgba(0x10, 0x20, 0x30, 0x80) &&
                fields.path("files.projects") == "/home/projects",
            "round trip: every type is read back after a reopen");
}

// Writes outside a setting's type or range, through the binding and the
// typed setters: each refused, the value unchanged.
void test_write_refusals() {
    const Folders folders("write_refusals");
    Opened opened{};
    open(folders, every_type, opened);
    gui_forms::SettingsFields& fields = *opened.fields;
    const std::shared_ptr<gui_forms::Panel> root =
        gui_forms::make_control<gui_forms::Panel>(gui_forms::StableId("settings.root"));
    gui_forms::Window window(root, gui_forms::Size{200.0, 200.0});
    const std::shared_ptr<gui_forms::BindingSource> source = fields.make_binding_source(window);
    struct Refused final {
        std::string_view key;
        BindingValue value;
        std::string_view name;
    };
    const std::vector<Refused> refusals{
        {"editor.auto-save", BindingValue{std::string("true")}, "a bool written as text"},
        {"editor.tab-width", BindingValue{17.0}, "an integer past its maximum"},
        {"editor.tab-width", BindingValue{2.5}, "an integer that is not whole"},
        {"editor.tab-width", BindingValue{std::nan("")}, "an integer that is no number"},
        {"view.zoom", BindingValue{0.25}, "a number below its minimum"},
        {"view.zoom", BindingValue{true}, "a number written as a bool"},
        {"editor.font", BindingValue{std::string(17, 'x')}, "a text past its limit"},
        {"editor.font", BindingValue{std::string("\xff")}, "a text that is not UTF-8"},
        {"view.theme", BindingValue{std::int64_t{3}}, "a choice past its options"},
        {"view.theme", BindingValue{std::int64_t{-1}}, "a negative choice"},
        {"view.accent", BindingValue{std::string("#FFFFFF")}, "a colour written as text"},
        {"files.projects", BindingValue{std::string("a\nb")}, "a path holding a control character"},
    };
    for (const Refused& refused : refusals) {
        const std::optional<BindingValue> before = (*source).current_field(refused.key);
        const gui_forms::BindingWriteResult written =
            (*source).write(0U, column(*source, refused.key), refused.value);
        // The provider refuses out_of_range; the source may refuse a kind
        // the field does not take before the provider sees it.
        const bool refused_write = written.status == BindingWriteStatus::out_of_range ||
                                   written.status == BindingWriteStatus::kind_mismatch;
        require(refused_write, "write refused: " + std::string(refused.name));
        require((*source).current_field(refused.key) == before, "write refused: unchanged by " + std::string(refused.name));
    }
    require(fields.set_integer("editor.tab-width", 0).failed() && fields.integer("editor.tab-width") == 4,
            "write refused: a typed integer write below the minimum");
    require(fields.set_number("view.zoom", 5.0).failed() && fields.number("view.zoom") == 1.0,
            "write refused: a typed number write past the maximum");
    require(fields.set_choice("view.theme", 3U).failed() && fields.choice("view.theme") == 2U,
            "write refused: a typed choice past the options");
    require(fields.set_path("files.projects", "a\tb").failed() && fields.path("files.projects") == "/tmp",
            "write refused: a typed path with a control character");
}

// For every type: a line the schema refuses, put in the file by hand, reads
// as the default with exactly one diagnostic, and the next save removes it.
void test_refused_at_load() {
    struct Case final {
        std::string_view body;
        std::string_view key;
        std::string_view line;
        SettingIssue issue;
        std::string_view name;
    };
    // Each schema also holds z.other, changed so the first save writes a file.
    const std::vector<Case> cases{
        {"  <setting key=\"a.flag\" type=\"bool\" default=\"true\" label=\"A\"/>\n", "a.flag", "a.flag=maybe",
         SettingIssue::invalid_value, "a bool that is neither true nor false"},
        {"  <setting key=\"a.count\" type=\"integer\" minimum=\"0\" maximum=\"10\" default=\"3\" label=\"A\"/>\n",
         "a.count", "a.count=999", SettingIssue::invalid_value, "an integer out of range"},
        {"  <setting key=\"a.count\" type=\"integer\" minimum=\"0\" maximum=\"10\" default=\"3\" label=\"A\"/>\n",
         "a.count", "a.count=4x", SettingIssue::invalid_value, "an integer that does not parse"},
        {"  <setting key=\"a.scale\" type=\"number\" minimum=\"0\" maximum=\"1\" default=\"0.5\" label=\"A\"/>\n",
         "a.scale", "a.scale=50", SettingIssue::invalid_value, "a number out of range"},
        {"  <setting key=\"a.name\" type=\"text\" default=\"x\" maximum-bytes=\"4\" label=\"A\"/>\n", "a.name",
         "a.name=a long name", SettingIssue::invalid_value, "a text past its limit"},
        {"  <setting key=\"a.pick\" type=\"choice\" default=\"b\" label=\"A\">\n"
         "    <option name=\"a\" label=\"A\"/><option name=\"b\" label=\"B\"/>\n"
         "  </setting>\n",
         "a.pick", "a.pick=c", SettingIssue::invalid_value, "a choice naming no option"},
        {"  <setting key=\"a.tint\" type=\"colour\" default=\"#336699\" label=\"A\"/>\n", "a.tint",
         "a.tint=#ZZZZZZZZ", SettingIssue::not_a_colour, "a colour that does not parse"},
        {"  <setting key=\"a.folder\" type=\"path\" default=\"/tmp\" label=\"A\"/>\n", "a.folder",
         "a.folder=a\\x09b", SettingIssue::not_a_path, "a path holding a control character"},
    };
    for (const Case& refused : cases) {
        const Folders folders("load_refusal");
        std::string body(refused.body);
        body += "  <setting key=\"z.other\" type=\"integer\" minimum=\"0\" maximum=\"9\" default=\"0\" label=\"Z\"/>\n";
        {
            Opened first{};
            open(folders, body, first);
            require((*first.fields).set_integer("z.other", 1).succeeded(), "load: a value is written");
            save(first);
        }
        insert_line(folders, refused.line);
        {
            Opened strict{};
            open(folders, body, strict);
            gui_forms::SettingsFields& fields = *strict.fields;
            const std::span<const gui_forms::SettingDiagnostic> diagnostics = fields.diagnostics();
            require(diagnostics.size() == 1U, "load: exactly one diagnostic for " + std::string(refused.name));
            if (diagnostics.size() == 1U) {
                require(diagnostics[0].key == refused.key && diagnostics[0].issue == refused.issue,
                        "load: the diagnostic names the key and issue of " + std::string(refused.name));
            }
            const SettingDeclaration& declaration = strict.declared.declarations[0];
            bool defaulted = false;
            switch (declaration.type) {
            case SettingType::boolean: defaulted = fields.boolean(refused.key) == declaration.boolean_default; break;
            case SettingType::integer: defaulted = fields.integer(refused.key) == declaration.integer_default; break;
            case SettingType::number: defaulted = fields.number(refused.key) == declaration.number_default; break;
            case SettingType::text: defaulted = fields.text(refused.key) == declaration.text_default; break;
            case SettingType::choice: defaulted = fields.choice(refused.key) == declaration.choice_default; break;
            case SettingType::colour: defaulted = fields.colour(refused.key) == declaration.colour_default; break;
            case SettingType::path: defaulted = fields.path(refused.key) == declaration.text_default; break;
            }
            require(defaulted, "load: " + std::string(refused.name) + " reads as the default");
            require(!stored(strict, refused.key) && fields.integer("z.other") == 1,
                    "load: " + std::string(refused.name) + " is dropped, the other value kept");
            save(strict);
        }
        Opened again{};
        open(folders, body, again);
        require((*again.fields).diagnostics().empty() && !stored(again, refused.key),
                "load: the save removed " + std::string(refused.name) + " from the file");
    }
}

// The values each key of every_type takes in test_defaults_not_stored: the
// first of each pool is the key's default.
struct Pools final {
    std::vector<std::string_view> keys{"editor.auto-save", "editor.tab-width", "view.zoom",     "editor.font",
                                       "view.theme",       "view.accent",      "files.projects"};
    std::vector<std::size_t> sizes{2U, 4U, 4U, 3U, 3U, 2U, 2U};
    std::vector<bool> booleans{true, false};
    std::vector<std::int64_t> integers{4, 1, 8, 16};
    std::vector<double> numbers{1.0, 0.5, 2.25, 4.0};
    std::vector<std::string_view> fonts{"Menlo", "", "Fira Code"};
    std::vector<std::size_t> themes{2U, 0U, 1U};
    std::vector<Color> accents{Color::rgba(0x33, 0x66, 0xCC, 0xFF), Color::rgba(1, 2, 3, 4)};
    std::vector<std::string_view> paths{"/tmp", "/home/projects"};

    [[nodiscard]] bool write(gui_forms::SettingsFields& fields, std::size_t key, std::size_t value) const {
        switch (key) {
        case 0U: return fields.set_boolean(keys[key], booleans[value]).succeeded();
        case 1U: return fields.set_integer(keys[key], integers[value]).succeeded();
        case 2U: return fields.set_number(keys[key], numbers[value]).succeeded();
        case 3U: return fields.set_text(keys[key], fonts[value]).succeeded();
        case 4U: return fields.set_choice(keys[key], themes[value]).succeeded();
        case 5U: return fields.set_colour(keys[key], accents[value]).succeeded();
        default: return fields.set_path(keys[key], paths[value]).succeeded();
        }
    }

    [[nodiscard]] bool reads(const gui_forms::SettingsFields& fields, std::size_t key, std::size_t value) const {
        switch (key) {
        case 0U: return fields.boolean(keys[key]) == booleans[value];
        case 1U: return fields.integer(keys[key]) == integers[value];
        case 2U: return fields.number(keys[key]) == numbers[value];
        case 3U: return fields.text(keys[key]) == fonts[value];
        case 4U: return fields.choice(keys[key]) == themes[value];
        case 5U: return fields.colour(keys[key]) == accents[value];
        default: return fields.path(keys[key]) == paths[value];
        }
    }
};

// A seeded sequence (a linear congruential generator), the same every run.
struct Sequence final {
    std::uint64_t seed{0x2545F4914F6CDD1DULL};

    [[nodiscard]] std::size_t next() {
        seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<std::size_t>(seed >> 33U);
    }
};

// Defaults are not stored. Each key of every_type takes values from its
// pool; a seeded sequence of typed writes and resets runs over several saves
// and reopens. After every write, and after every reopen, the store holds a
// line for exactly the keys whose value differs from the default, and each
// key reads its last written value.
void test_defaults_not_stored() {
    const Pools pools{};
    const std::vector<std::string_view>& keys = pools.keys;
    Sequence sequence{};
    const Folders folders("defaults_not_stored");
    std::vector<std::size_t> model(keys.size(), 0U);
    constexpr int rounds = 4;
    constexpr int steps = 60;
    for (int round = 0; round < rounds; ++round) {
        Opened opened{};
        open(folders, every_type, opened);
        gui_forms::SettingsFields& fields = *opened.fields;
        require(fields.diagnostics().empty(), "defaults: a reopen has no diagnostic");
        for (std::size_t key = 0U; key < keys.size(); ++key) {
            require(stored(opened, keys[key]) == (model[key] != 0U) && pools.reads(fields, key, model[key]),
                    "defaults: after a reopen, " + std::string(keys[key]) + " is stored exactly when changed");
        }
        for (int step = 0; step < steps; ++step) {
            const std::size_t key = sequence.next() % keys.size();
            const std::size_t pick = sequence.next() % (pools.sizes[key] + 1U);
            if (pick == pools.sizes[key]) {
                require(fields.reset(keys[key]).succeeded(), "defaults: a reset");
                model[key] = 0U;
            } else {
                require(pools.write(fields, key, pick), "defaults: a write");
                model[key] = pick;
            }
            for (std::size_t each = 0U; each < keys.size(); ++each) {
                require(stored(opened, keys[each]) == (model[each] != 0U) && pools.reads(fields, each, model[each]),
                        "defaults: after a write, " + std::string(keys[each]) + " is stored exactly when changed");
            }
        }
        save(opened);
    }
}

// A schema that adds a key keeps every old value; the new key reads as its
// default and nothing is diagnosed.
void test_added_key() {
    const Folders folders("added_key");
    {
        Opened first{};
        open(folders, every_type, first);
        gui_forms::SettingsFields& fields = *first.fields;
        require(fields.set_boolean("editor.auto-save", false).succeeded() &&
                    fields.set_integer("editor.tab-width", 2).succeeded() &&
                    fields.set_text("editor.font", "Iosevka").succeeded() &&
                    fields.set_colour("view.accent", Color::rgba(1, 2, 3, 4)).succeeded(),
                "added key: the old schema's values are written");
        save(first);
    }
    std::string grown(every_type);
    grown += "  <setting key=\"editor.ruler\" type=\"integer\" minimum=\"0\" maximum=\"200\" default=\"80\""
             " label=\"_Ruler\"/>\n";
    Opened second{};
    open(folders, grown, second);
    gui_forms::SettingsFields& fields = *second.fields;
    require(fields.diagnostics().empty(), "added key: no diagnostic");
    require(!fields.boolean("editor.auto-save") && fields.integer("editor.tab-width") == 2 &&
                fields.text("editor.font") == "Iosevka" && fields.colour("view.accent") == Color::rgba(1, 2, 3, 4),
            "added key: every old value is kept");
    require(fields.integer("editor.ruler") == 80, "added key: the new key reads as its default");
}

// The values test_version_change expects under the second declarations.
[[nodiscard]] bool kept_after_change(const gui_forms::SettingsFields& fields) {
    return fields.boolean("keep.flag") && fields.integer("keep.count") == 7 && fields.choice("keep.pick") == 1U &&
           fields.text("retyped.size").empty() && fields.integer("narrowed.count") == 3 &&
           fields.choice("dropped.pick") == 0U && fields.integer("added.count") == 4;
}

[[nodiscard]] std::size_t diagnostics_of(std::span<const gui_forms::SettingDiagnostic> diagnostics,
                                         std::string_view key, SettingIssue issue) {
    std::size_t found = 0U;
    for (const gui_forms::SettingDiagnostic& diagnostic : diagnostics) {
        if (diagnostic.key == key && diagnostic.issue == issue) ++found;
    }
    return found;
}

// A raised version keeps every value whose key and type still match and
// which still reads; a removed key the file held a value for, a retyped one, one whose range narrowed
// past its value and one whose option went are each one diagnostic, and the
// next save leaves the file clean. Raising the version again with the same
// declarations keeps everything.
void test_version_change() {
    constexpr std::string_view first =
        "  <setting key=\"keep.flag\" type=\"bool\" default=\"false\" label=\"A\"/>\n"
        "  <setting key=\"keep.count\" type=\"integer\" minimum=\"0\" maximum=\"100\" default=\"0\" label=\"A\"/>\n"
        "  <setting key=\"keep.pick\" type=\"choice\" default=\"a\" label=\"A\">\n"
        "    <option name=\"a\" label=\"A\"/><option name=\"b\" label=\"B\"/><option name=\"c\" label=\"C\"/>\n"
        "  </setting>\n"
        "  <setting key=\"gone.count\" type=\"integer\" minimum=\"0\" maximum=\"100\" default=\"0\" label=\"A\"/>\n"
        "  <setting key=\"never.count\" type=\"integer\" minimum=\"0\" maximum=\"100\" default=\"0\" label=\"A\"/>\n"
        "  <setting key=\"retyped.size\" type=\"integer\" minimum=\"0\" maximum=\"100\" default=\"0\" label=\"A\"/>\n"
        "  <setting key=\"narrowed.count\" type=\"integer\" minimum=\"0\" maximum=\"100\" default=\"0\" label=\"A\"/>\n"
        "  <setting key=\"dropped.pick\" type=\"choice\" default=\"a\" label=\"A\">\n"
        "    <option name=\"a\" label=\"A\"/><option name=\"b\" label=\"B\"/><option name=\"c\" label=\"C\"/>\n"
        "  </setting>\n";
    constexpr std::string_view second =
        "  <setting key=\"keep.flag\" type=\"bool\" default=\"false\" label=\"A\"/>\n"
        "  <setting key=\"keep.count\" type=\"integer\" minimum=\"0\" maximum=\"100\" default=\"0\" label=\"A\"/>\n"
        "  <setting key=\"keep.pick\" type=\"choice\" default=\"a\" label=\"A\">\n"
        "    <option name=\"a\" label=\"A\"/><option name=\"b\" label=\"B\"/><option name=\"d\" label=\"D\"/>\n"
        "  </setting>\n"
        "  <setting key=\"retyped.size\" type=\"text\" default=\"\" label=\"A\"/>\n"
        "  <setting key=\"narrowed.count\" type=\"integer\" minimum=\"0\" maximum=\"10\" default=\"3\" label=\"A\"/>\n"
        "  <setting key=\"dropped.pick\" type=\"choice\" default=\"a\" label=\"A\">\n"
        "    <option name=\"a\" label=\"A\"/><option name=\"b\" label=\"B\"/>\n"
        "  </setting>\n"
        "  <setting key=\"added.count\" type=\"integer\" minimum=\"0\" maximum=\"9\" default=\"4\" label=\"A\"/>\n";
    const Folders folders("version_change");
    {
        Opened opened{};
        open(folders, first, opened, 1U);
        gui_forms::SettingsFields& fields = *opened.fields;
        require(fields.set_boolean("keep.flag", true).succeeded() && fields.set_integer("keep.count", 7).succeeded() &&
                    fields.set_choice("keep.pick", 1U).succeeded() && fields.set_integer("gone.count", 5).succeeded() &&
                    fields.set_integer("retyped.size", 9).succeeded() &&
                    fields.set_integer("narrowed.count", 50).succeeded() &&
                    fields.set_choice("dropped.pick", 2U).succeeded(),
                "version: the first schema's values are written");
        save(opened);
    }
    {
        Opened opened{};
        open(folders, second, opened, 2U);
        const gui_forms::SettingsFields& fields = *opened.fields;
        const std::span<const gui_forms::SettingDiagnostic> diagnostics = fields.diagnostics();
        // never.count was removed too, but the file never held a value for it.
        require(diagnostics.size() == 4U, "version: one diagnostic per dropped key, no more");
        require(diagnostics_of(diagnostics, "gone.count", SettingIssue::removed) == 1U,
                "version: the removed key is diagnosed once");
        require(diagnostics_of(diagnostics, "retyped.size", SettingIssue::type_changed) == 1U,
                "version: the retyped key is diagnosed once");
        require(diagnostics_of(diagnostics, "narrowed.count", SettingIssue::invalid_value) == 1U,
                "version: the key whose range narrowed is diagnosed once");
        require(diagnostics_of(diagnostics, "dropped.pick", SettingIssue::invalid_value) == 1U,
                "version: the choice whose option went is diagnosed once");
        require(kept_after_change(fields),
                "version: every value that still reads is kept, the dropped ones read as defaults");
        require(!stored(opened, "retyped.size") && !stored(opened, "narrowed.count") && !stored(opened, "dropped.pick"),
                "version: the dropped values are removed");
        require(!stored(opened, "gone.count"), "version: the removed key's line is removed");
        save(opened);
    }
    Opened opened{};
    open(folders, second, opened, 3U);
    require((*opened.fields).diagnostics().empty(), "version: a second raise with the same declarations is clean");
    require(kept_after_change(*opened.fields), "version: a second raise keeps every value");
}

} // namespace

int main() {
    test_read_every_type();
    test_refusals();
    test_generated_class();
    test_generated_form();
    test_round_trip();
    test_write_refusals();
    test_refused_at_load();
    test_added_key();
    test_defaults_not_stored();
    test_version_change();
    if (failures != 0) {
        std::cerr << failures << " settings schema check(s) failed\n";
        return 1;
    }
    return 0;
}
