// gui_forms::String, the membrane's text (owner, 2026-11-27): construction
// from standard text with its UTF-8 check, the noexcept copy and the
// reported clone(), the borrowed views, the conversions and comparisons that
// keep std::string callers compiling, and stxlib::Optional<String> copying
// as plain data with its own reported clone().

#include "gui_forms/types/string/string.hpp"

#include <cstdlib>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include <stxlib/detail/vocabulary_allocation.hpp>
#include <stxlib/error.hpp>
#include <stxlib/optional.hpp>
#include <stxlib/result.hpp>

namespace {
using gui_forms::String;

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}

static_assert(std::is_nothrow_copy_constructible_v<String>, "String's copy cannot throw");
static_assert(std::is_nothrow_copy_assignable_v<String>, "String's copy assignment cannot throw");
static_assert(std::is_nothrow_move_constructible_v<String>, "String moves without failing");
static_assert(std::is_convertible_v<const char*, String>, "a literal converts implicitly");
static_assert(std::is_convertible_v<std::string_view, String>, "a view converts implicitly");
static_assert(std::is_convertible_v<const std::string&, String>, "a std::string converts implicitly");
static_assert(std::is_convertible_v<const String&, std::string_view>, "an lvalue String lends a view");
static_assert(!std::is_convertible_v<String&&, std::string_view>, "a temporary String refuses a view");
static_assert(std::is_convertible_v<const String&, std::string>, "String copies out to std::string");
static_assert(std::is_nothrow_copy_constructible_v<stxlib::Optional<String>>,
              "stxlib::Optional<String> copies as plain data");

// Text past Utf8String's inline capacity, so copies allocate.
constexpr std::string_view long_text = "a membrane string long enough to live on the heap";

void construction_and_views() {
    const String empty;
    require(empty.empty() && empty.size() == 0U && empty.view().empty() && std::string_view(empty.c_str()).empty(),
            "the default String is empty, with a NUL-terminated empty C string");
    const String literal = "dock.properties";
    const std::string standard("page.one");
    const String from_standard = standard;
    const String from_view = std::string_view(long_text);
    require(literal.view() == "dock.properties" && literal.size() == 15U, "a literal converts");
    require(from_standard == standard && from_view.view() == long_text, "std::string and views convert");
    require(std::string_view(from_view.c_str()) == long_text && from_view.data() == from_view.c_str(),
            "c_str and data give the bytes followed by a NUL");

    bool refused = false;
    try {
        const String bad = std::string_view("\xff\xfe", 2U);
        static_cast<void>(bad);
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "ill-formed UTF-8 throws std::invalid_argument");

    stxlib::OperationResult<String> reported = String::copy_of(std::string_view("ab\xc0", 3U));
    require(reported.failed() && (*reported.error()).kind() == stxlib::ErrorKind::invalid_argument &&
                (*reported.error()).code() == 2U,
            "copy_of reports ill-formed UTF-8 with the offset of the first bad byte");
    stxlib::OperationResult<String> made = String::copy_of("caf\xc3\xa9");
    require(made.succeeded() && (*made.value()).size() == 5U, "copy_of copies well-formed text");
}

void copies_and_clone() {
    const String original = std::string_view(long_text);
    String copy = original;
    require(copy == original && copy.c_str() != original.c_str(), "the copy holds its own bytes");
    String moved = static_cast<String&&>(copy);
    require(moved == original && copy.empty(), "a move leaves the source empty");
    moved = original;
    String& same = moved; // through a reference: the self-assignment the test means
    moved = same;
    require(moved == original, "self-assignment changes nothing");

    stxlib::OperationResult<String> cloned = original.clone();
    require(cloned.succeeded() && *cloned.value() == original, "clone copies");
    stxlib::detail::arm_vocabulary_refusals(0);
    stxlib::OperationResult<String> refused = original.clone();
    stxlib::detail::disarm_vocabulary_refusals();
    require(refused.failed() && (*refused.error()).kind() == stxlib::ErrorKind::out_of_memory,
            "clone reports a refused allocation as out_of_memory");
    require(original.view() == long_text, "a refused clone leaves the source unchanged");
}

void conversions_and_comparisons() {
    const String id = "panel.tools";
    const std::string standard = id;
    const std::string_view view = id;
    require(standard == "panel.tools" && view == "panel.tools" && id.to_std_string() == standard,
            "String converts out to std::string and std::string_view");
    require(id == "panel.tools" && "panel.tools" == id && id == standard && standard == id && id == view &&
                view == id && id != "other" && "other" != id && standard != String("other"),
            "String compares with literals, std::string and views on either side");
    require(String("a") < String("b") && !(String("b") < String("a")), "String orders bytewise");
    const std::string joined = "panel " + id + " / " + standard;
    require(joined == "panel panel.tools / panel.tools", "joining with standard text gives a std::string");
    std::string appended = "id=";
    appended += id;
    require(appended == "id=panel.tools", "std::string appends a String through its view");

    std::map<String, int> keyed;
    keyed[String("b")] = 2;
    keyed[String("a")] = 1;
    require((*keyed.begin()).first == "a", "String keys a map in byte order");
    std::vector<std::string> names;
    names.push_back(id);
    require(names.back() == "panel.tools", "a std::string container takes a String by copy");
}

void optional_of_string() {
    stxlib::Optional<String> label = stxlib::Optional<String>::of(std::string_view(long_text));
    const stxlib::Optional<String> copy = label;
    require(copy == label && copy.present(), "stxlib::Optional<String> copies");
    stxlib::OperationResult<stxlib::Optional<String>> cloned = label.clone();
    require(cloned.succeeded() && *cloned.value() == label, "Optional<String>::clone copies");
    stxlib::detail::arm_vocabulary_refusals(0);
    stxlib::OperationResult<stxlib::Optional<String>> refused = label.clone();
    stxlib::detail::disarm_vocabulary_refusals();
    require(refused.failed() && (*refused.error()).kind() == stxlib::ErrorKind::out_of_memory,
            "Optional<String>::clone reports exhaustion through String's declared copy");
    label.reset();
    stxlib::OperationResult<stxlib::Optional<String>> absent = label.clone();
    require(absent.succeeded() && (*absent.value()).absent(), "an absent Optional<String> clones to absent");
    label.set("again");
    require(*label.value() == "again", "set takes a literal through String's conversion");
}

} // namespace

int main() {
    construction_and_views();
    copies_and_clone();
    conversions_and_comparisons();
    optional_of_string();
    std::cout << "gui_forms::String: construction, copies and clone, conversions and comparisons, and "
                 "stxlib::Optional<String> passed\n";
    return 0;
}
