// The application locale (exhibit gap E11): ApplicationResources::locale,
// its seeding from a host that reports HostCapability::locale through
// HostSession, the program's precedence, and the controls that format with
// it: DateTimePicker, MonthCalendar's first day and names, and
// NumericUpDown's separators. The locales are test fixtures
// (support/locale_fixtures.hpp), as a host would report them.
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/calendar_values.hpp"
#include "gui_forms/controls/date_time_format_provider.hpp"
#include "gui_forms/controls/date_time_picker.hpp"
#include "gui_forms/controls/date_time_picker_values.hpp"
#include "gui_forms/controls/month_calendar.hpp"
#include "gui_forms/controls/numeric_up_down.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/progress_bar.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/event/delegate/delegate.hpp"
#include "gui_forms/event/subscription_token/subscription_token.hpp"
#include "gui_forms/host/services/host_services.hpp"
#include "gui_forms/host/session/host_session.hpp"
#include "gui_forms/host/types/host_capabilities/host_capabilities.hpp"
#include "gui_forms/host/types/host_locale/host_locale.hpp"
#include "gui_forms/resources/application_resources/application_resources.hpp"
#include "gui_forms/window/window.hpp"
#include "support/locale_fixtures.hpp"
#include "src/controls/basic/basic_control_rendering.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <locale>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {

using namespace gui_forms;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct Fixture final {
    Fixture() : window(root, {520.0, 420.0}) {
        (*picker).set_requested_bounds({16.0, 16.0, 240.0, 29.0});
        (*picker).value = {2026, 8U, 5U, 14U, 7U, 9U};
        (*picker).format = DateTimePickerFormat::short_date;
        (*calendar).set_requested_bounds({16.0, 60.0, 240.0, 200.0});
        (*numeric).set_requested_bounds({280.0, 16.0, 160.0, 29.0});
        (*numeric).set_range(0.0, 100000.0);
        (*numeric).decimal_places = static_cast<std::uint8_t>(2U);
        (*numeric).thousands_separator = true;
        (*numeric).value = 1234.5;
        (*root).add_child(picker);
        (*root).add_child(calendar);
        (*root).add_child(numeric);
        window.perform_layout();
    }

    ApplicationResources& resources() { return *window.resources(); }

    std::shared_ptr<Panel> root = make_control<Panel>(StableId("locale.root"));
    std::shared_ptr<DateTimePicker> picker = make_control<DateTimePicker>(StableId("locale.picker"));
    std::shared_ptr<MonthCalendar> calendar = make_control<MonthCalendar>(StableId("locale.calendar"));
    std::shared_ptr<NumericUpDown> numeric = make_control<NumericUpDown>(StableId("locale.numeric"));
    Window window;
};

// A global C++ locale with a comma decimal mark and grouping by threes, which a
// default std::ostringstream follows.
struct CommaNumbers final : std::numpunct<char> {
    char do_decimal_point() const override { return ','; }
    char do_thousands_sep() const override { return '.'; }
    std::string do_grouping() const override { return std::string("\3"); }
};

std::string editor_text(const NumericUpDown& numeric) {
    const std::shared_ptr<TextBox> editor = numeric.editor();
    require(editor != nullptr, "the numeric field has an editor");
    const std::string text{(*editor).text.read()};
    return text;
}

void portable_default_until_told() {
    Fixture fixture;
    require(fixture.resources().locale() == portable_host_locale() && fixture.resources().locale_generation() == 0U,
            "a window's resources start with the portable locale");
    require((*fixture.picker).follows_host_locale() && (*fixture.picker).formatted_value() == "8/5/2026",
            "the picker follows the portable locale by default");
    require((*fixture.calendar).effective_first_day_of_week() == CalendarWeekday::sunday,
            "the calendar's week starts on the portable default's Sunday");
    require(editor_text(*fixture.numeric) == "1,234.50", "the numeric field groups with the portable separators");
}

void program_locale_reaches_controls() {
    Fixture fixture;
    fixture.resources().set_locale(test_support::english_united_kingdom_locale());
    fixture.window.perform_layout();
    require(fixture.resources().locale_generation() != 0U, "setting a locale changes the generation");
    require((*fixture.picker).effective_locale().name == "en-GB", "an attached control sees its window's locale");
    require((*fixture.picker).formatted_value() == "05/08/2026", "the picker shows the en-GB short date");
    (*fixture.picker).format = DateTimePickerFormat::time;
    require((*fixture.picker).formatted_value() == "14:07", "the picker shows the en-GB time");
    require((*fixture.calendar).effective_first_day_of_week() == CalendarWeekday::monday,
            "the calendar's week follows the locale to Monday");

    fixture.resources().set_locale(test_support::german_germany_locale());
    fixture.window.perform_layout();
    require(editor_text(*fixture.numeric) == "1.234,50", "the numeric field shows de-DE separators after a change");
    (*fixture.picker).format = DateTimePickerFormat::long_date;
    require((*fixture.picker).formatted_value() == "Mittwoch, 5. August 2026", "the picker shows German names");
    const std::shared_ptr<TextBox> editor = (*fixture.numeric).editor();
    (*editor).text = std::string{"2,5"};
    require((*fixture.numeric).value.read() == 2.5, "typed text is read with the locale's decimal separator");
    (*editor).text = std::string{"1.000,25"};
    require((*fixture.numeric).value.read() == 1000.25, "the locale's group separator is accepted when typed");
}

void written_properties_stop_following() {
    Fixture fixture;
    fixture.resources().set_locale(test_support::german_germany_locale());
    fixture.window.perform_layout();
    DateTimeFormatProvider own = DateTimeFormatProvider::english_united_states();
    own.short_date_pattern = "yyyy-MM-dd";
    (*fixture.picker).format_provider = own;
    require(!(*fixture.picker).follows_host_locale() && (*fixture.picker).formatted_value() == "2026-08-05",
            "writing format_provider stops following the locale");
    fixture.resources().set_locale(test_support::english_united_kingdom_locale());
    require((*fixture.picker).formatted_value() == "2026-08-05", "a picker not following ignores locale changes");
    (*fixture.picker).follow_host_locale();
    require((*fixture.picker).follows_host_locale() && (*fixture.picker).formatted_value() == "05/08/2026",
            "follow_host_locale returns to the locale's provider");

    (*fixture.calendar).first_day_of_week = CalendarWeekday::wednesday;
    require(!(*fixture.calendar).follows_host_locale() &&
                (*fixture.calendar).effective_first_day_of_week() == CalendarWeekday::wednesday,
            "writing first_day_of_week stops following the locale");
    (*fixture.calendar).follow_host_locale();
    require((*fixture.calendar).follows_host_locale() &&
                (*fixture.calendar).effective_first_day_of_week() == CalendarWeekday::monday,
            "follow_host_locale returns the calendar to the locale's first day");
}

void invalid_locale_is_refused() {
    Fixture fixture;
    HostLocale broken = test_support::german_germany_locale();
    broken.group_separator = broken.decimal_separator;
    bool refused = false;
    try {
        fixture.resources().set_locale(broken);
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused && fixture.resources().locale() == portable_host_locale() &&
                fixture.resources().locale_generation() == 0U,
            "an invalid locale is refused and changes nothing");
}

HostCapabilities reporting(bool with_locale) {
    HostCapabilities capabilities{HostCapabilities::current_protocol_version, "test", HostCapability::lifecycle};
    capabilities.locale = test_support::german_germany_locale();
    if (with_locale) capabilities.available = capabilities.available | HostCapability::locale;
    return capabilities;
}

void host_session_seeds_the_locale() {
    {
        Fixture fixture;
        HostSession session(fixture.window, reporting(false));
        require(fixture.resources().locale() == portable_host_locale(),
                "a host that does not report HostCapability::locale leaves the portable default");
    }
    {
        Fixture fixture;
        HostSession session(fixture.window, reporting(true));
        fixture.window.perform_layout();
        require(fixture.resources().locale().name == "de-DE" && editor_text(*fixture.numeric) == "1.234,50",
                "a host reporting its locale seeds the window's resources");
    }
    {
        Fixture fixture;
        fixture.resources().set_locale(test_support::english_united_kingdom_locale());
        HostSession session(fixture.window, reporting(true));
        require(fixture.resources().locale().name == "en-GB", "a program's locale wins over the host's");
    }
    {
        Fixture fixture;
        HostCapabilities broken = reporting(true);
        broken.locale.month_names[0].clear();
        HostSession session(fixture.window, broken);
        require(fixture.resources().locale() == portable_host_locale(), "an invalid host report is ignored");
    }
}

// A host whose platform reports locale changes, as the macOS, Windows and
// web hosts do: report() publishes a record read again.
class ReportingServices final : public HostServices {
public:
    explicit ReportingServices(HostCapabilities capabilities) : HostServices(std::move(capabilities)) {}
    ~ReportingServices() override { shutdown(); }
    bool report(const HostLocale& locale) { return publish_host_locale(locale); }

protected:
    HostMonitorResult query_monitors_impl() override { return {{HostServiceError::unsupported}, {}}; }
    HostServiceStatus set_cursor_impl(CursorKind) override { return {HostServiceError::unsupported}; }
    HostServiceStatus set_pointer_capture_impl(bool, std::uint64_t) override { return {HostServiceError::unsupported}; }
    HostClipboardTextResult read_clipboard_text_impl() override { return {}; }
    HostServiceStatus write_clipboard_text_impl(std::string_view) override { return {HostServiceError::unsupported}; }
    HostDialogResult show_dialog_impl(const HostDialogRequest&) override { return {}; }
    HostServiceStatus play_sound_cue_impl(const HostSoundCueRequest&) override { return {HostServiceError::unsupported}; }
};

struct ChangeLog final {
    std::size_t changes{};
    std::string last{};
    void on_change(const HostLocale& locale) {
        ++changes;
        last = locale.name;
    }
};

// The class: a change the host reports is raised once whatever the number
// of windows and repeats, never for an invalid or equal record, and moves
// locale() (one layout) only while the program follows the host.
void host_locale_changes_are_raised_once_and_followed_on_request() {
    Fixture first;
    Window second(make_control<Panel>(StableId("locale.second")), {200.0, 120.0}, first.window.resources());
    const HostCapabilities capabilities = reporting(true);
    ReportingServices first_services(capabilities);
    ReportingServices second_services(capabilities);
    HostSession first_session(first.window, capabilities, &first_services);
    HostSession second_session(second, capabilities, &second_services);
    ApplicationResources& resources = first.resources();
    ChangeLog log;
    SubscriptionToken token =
        resources.host_locale_changed().subscribe(Delegate<const HostLocale&>::bind<ChangeLog, &ChangeLog::on_change>(log));
    require(resources.host_locale().name == "de-DE" && log.changes == 0U,
            "the attach seeds the host's record without raising a change");
    require(!resources.follows_host_locale(), "following the host is opted into, not the default");

    const HostLocale british = test_support::english_united_kingdom_locale();
    require(first_services.report(british) && second_services.report(british), "each window's host takes the change");
    require(log.changes == 1U && log.last == "en-GB", "one change is raised once for two windows");
    require(resources.host_locale().name == "en-GB", "the host's record moves");
    require(resources.locale().name == "de-DE", "locale() stays while the program does not follow the host");
    require(!first_services.report(british) && log.changes == 1U, "an equal report is not raised");
    HostLocale broken = british;
    broken.decimal_separator.clear();
    require(!first_services.report(broken) && log.changes == 1U, "an invalid report is dropped");

    const std::uint64_t before = resources.locale_generation();
    resources.follow_host_locale(true);
    require(resources.locale().name == "en-GB" && resources.locale_generation() != before,
            "following takes the host's current locale now");
    require(first_services.report(test_support::german_germany_locale()) && log.changes == 2U &&
                resources.locale().name == "de-DE",
            "while following, a change moves locale()");
    resources.set_locale(test_support::english_united_states_locale());
    require(!resources.follows_host_locale(), "the program's own locale ends following");
    require(first_services.report(british) && resources.locale().name == "en-US",
            "after set_locale a change is only reported");
    token.disconnect();
}

void capabilities_json_names_the_locale() {
    const HostCapabilities capabilities = reporting(true);
    const std::string json = capabilities.to_json();
    require(json.find("\"locale\":{\"name\":\"de-DE\"") != std::string::npos,
            "the capabilities JSON carries the locale record");
    require(host_protocol_revisions[6].version == 14U, "the locale is protocol revision 14");
    const std::size_t listed = json.find("\"locale\"");
    require(listed != std::string::npos && json.find("\"locale\"", listed + 1U) != std::string::npos,
            "the capability is listed by name as well as carrying the record");
}

} // namespace

// A-gf-controls-08-F5, 11-F5, 06-F7: numbers the controls write, and the bytes labels break
// at, do not follow the program's global locale. std::locale takes ownership of the facet
// (reference counted); the previous global locale is restored before each check.
void global_locale_reaches_no_number() {
    Fixture fixture;
    // std-rules: allow(locale-change) the test sets a comma-decimal global locale to prove no number follows it, and restores the previous one before its checks
    const std::locale previous = std::locale::global(std::locale(std::locale::classic(), new CommaNumbers()));
    (*fixture.numeric).value = 4321.25;
    const std::string decimal = editor_text(*fixture.numeric);
    (*fixture.numeric).hexadecimal = true;
    (*fixture.numeric).value = 65535.0;
    const std::string hexadecimal = editor_text(*fixture.numeric);
    const std::shared_ptr<ProgressBar> bar = make_control<ProgressBar>(StableId("locale.bar"));
    (*bar).set_range(0.0, 5000.0);
    (*bar).value = 1234.5;
    const std::string bar_value = (*bar).semantic_descriptor().value;
    static_cast<void>(std::locale::global(previous));  // std-rules: allow(locale-change) restores the locale the test replaced
    require(decimal == "4,321.25", "the numeric field's digits ignore the global C++ locale");
    require(hexadecimal == "FFFF", "hexadecimal text gains no group separators");
    require(bar_value == "1234.5", "a range control publishes its value in the C locale's form");
    require(is_wrap_space(' ') && is_wrap_space('\t') && is_wrap_space('\n') && !is_wrap_space('\xA0') &&
                !is_wrap_space('a'),
            "labels break at the ASCII whitespace bytes only");
}

int main() {
    try {
        portable_default_until_told();
        program_locale_reaches_controls();
        written_properties_stop_following();
        invalid_locale_is_refused();
        host_session_seeds_the_locale();
        host_locale_changes_are_raised_once_and_followed_on_request();
        capabilities_json_names_the_locale();
        global_locale_reaches_no_number();
    } catch (const std::exception& error) {
        std::cerr << "control locale tests failed: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "control locale tests passed\n";
    return EXIT_SUCCESS;
}
