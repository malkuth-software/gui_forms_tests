// What an X11 guest's file-open chooser says to the XDG desktop portal and
// reads back (src/host/linux/services/portal_file_chooser_parse.hpp): the
// OpenFile body written from a request, the Response body read into a
// choice, the request path, and file URIs as local paths. Pure, so it runs
// on every platform with stx_dbus. Each family is hunted as a class:
// - every truncation of a valid Response, and a Response whose values have
//   another type, are refused and fill nothing;
// - unknown result keys are skipped, whatever their type;
// - every malformed escape, a NUL, another scheme, another host and bytes
//   that are not UTF-8 give no path;
// - every filter extension becomes a glob that ignores ASCII case, read back
//   from the written body.
#include "src/host/linux/services/portal_file_chooser_parse.hpp"

#include <stxlib/dbus.hpp>
#include <stxlib/result.hpp>
#include <stxlib/text.hpp>
#include <stxlib/text_view.hpp>
#include <stxlib/vector.hpp>

#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace dbus = stxlib::dbus;
using gui_forms::HostFileDialogFilter;
using gui_forms::HostOpenFileDialogRequest;
using gui_forms::host::linux_detail::path_from_file_uri;
using gui_forms::host::linux_detail::portal_request_path;
using gui_forms::host::linux_detail::PortalFileChoice;
using gui_forms::host::linux_detail::read_portal_open_file_response;
using gui_forms::host::linux_detail::write_portal_open_file;
using stxlib::Byte;
using stxlib::TextView;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::string text_of(const TextView text) {
    return std::string(text.data(), text.count());
}

dbus::Reader reader_of(const stxlib::Vector<Byte>& bytes, std::size_t end, TextView signature) {
    return dbus::Reader(bytes.view(), 0U, end, dbus::Endian::little, signature);
}

HostOpenFileDialogRequest sample_request() {
    HostOpenFileDialogRequest request{};
    request.title = "Open a preset";
    request.initial_directory = "/home/user/presets";
    HostFileDialogFilter presets{};
    presets.label = "Presets";
    presets.extensions = {"fxp", "Vst3Preset"};
    HostFileDialogFilter all{};
    all.label = "All files";
    all.extensions = {"*"};
    request.filters = {presets, all};
    request.initial_filter = 1U;
    request.allow_multiple = true;
    return request;
}

// Response (ua{sv}) as the portal sends it: the code, then uris,
// current_filter and `extra` unknown keys of several types.
stxlib::Vector<Byte> response_body(stxlib::u32 code, const std::vector<std::string>& uris, const char* filter_label,
                                   bool extra) {
    stxlib::Vector<Byte> bytes{};
    dbus::Writer out(bytes);
    out.uint32(code);
    out.begin_array("{sv}");
    if (extra) {
        out.begin_dict_entry();
        out.string("choices");
        out.begin_variant("a(ss)");
        out.begin_array("(ss)");
        out.begin_struct();
        out.string("encoding");
        out.string("utf8");
        out.end_struct();
        out.end_array();
        out.end_variant();
        out.end_dict_entry();
    }
    out.begin_dict_entry();
    out.string("uris");
    out.begin_variant("as");
    out.begin_array("s");
    for (const std::string& uri : uris) {
        const stxlib::OperationResult<TextView> valid = stxlib::validate_utf8(uri.data(), uri.size());
        require(valid.succeeded(), "a test URI is UTF-8");
        out.string(*valid.value());
    }
    out.end_array();
    out.end_variant();
    out.end_dict_entry();
    if (filter_label != nullptr) {
        const stxlib::OperationResult<TextView> label = stxlib::validate_utf8(filter_label, std::strlen(filter_label));
        out.begin_dict_entry();
        out.string("current_filter");
        out.begin_variant("(sa(us))");
        out.begin_struct();
        out.string(*label.value());
        out.begin_array("(us)");
        out.begin_struct();
        out.uint32(0U);
        out.string("*");
        out.end_struct();
        out.end_array();
        out.end_struct();
        out.end_variant();
        out.end_dict_entry();
    }
    if (extra) {
        out.begin_dict_entry();
        out.string("writable");
        out.begin_variant("b");
        out.boolean(true);
        out.end_variant();
        out.end_dict_entry();
    }
    out.end_array();
    require(out.complete(), "the test Response is complete");
    return bytes;
}

void test_response_and_every_truncation() {
    const HostOpenFileDialogRequest request = sample_request();
    const stxlib::Vector<Byte> bytes =
        response_body(0U, {"file:///home/user/a%20b.fxp", "https://example.invalid/x", "file:///tmp/c.fxp"},
                      "All files", true);
    PortalFileChoice choice{};
    require(read_portal_open_file_response(reader_of(bytes, bytes.count(), "ua{sv}"), request, choice),
            "a full Response is read");
    require(choice.response == 0U, "the response code is read");
    require(choice.paths.size() == 2U && choice.paths[0] == "/home/user/a b.fxp" && choice.paths[1] == "/tmp/c.fxp",
            "the local paths are kept in order, decoded, and a remote URI is skipped");
    const std::size_t* const chosen = choice.chosen_filter.value();
    require(chosen != nullptr && *chosen == 1U, "current_filter names the request's filter by its label");
    for (std::size_t cut = 0U; cut < bytes.count(); ++cut) {
        PortalFileChoice kept{};
        kept.response = 7U;
        require(!read_portal_open_file_response(reader_of(bytes, cut, "ua{sv}"), request, kept) &&
                    kept.response == 7U && kept.paths.empty(),
                "a truncated Response is refused and fills nothing");
    }
    PortalFileChoice other{};
    require(!read_portal_open_file_response(reader_of(bytes, bytes.count(), "u"), request, other),
            "a body of another shape is refused");
    const stxlib::Vector<Byte> cancelled = response_body(1U, {}, nullptr, false);
    PortalFileChoice cancel{};
    require(read_portal_open_file_response(reader_of(cancelled, cancelled.count(), "ua{sv}"), request, cancel) &&
                cancel.response == 1U && cancel.paths.empty() && cancel.chosen_filter.value() == nullptr,
            "a cancelled Response carries no path and no filter");
    const stxlib::Vector<Byte> unknown = response_body(0U, {"file:///a"}, "Not a filter of ours", false);
    PortalFileChoice unnamed{};
    require(read_portal_open_file_response(reader_of(unknown, unknown.count(), "ua{sv}"), request, unnamed) &&
                unnamed.chosen_filter.value() == nullptr,
            "a filter label the request does not hold names no filter");
}

void test_values_of_another_type() {
    const HostOpenFileDialogRequest request = sample_request();
    const char* const keys[] = {"uris", "current_filter"};
    for (const char* const key : keys) {
        stxlib::Vector<Byte> bytes{};
        dbus::Writer out(bytes);
        out.uint32(0U);
        out.begin_array("{sv}");
        out.begin_dict_entry();
        const stxlib::OperationResult<TextView> name = stxlib::validate_utf8(key, std::strlen(key));
        out.string(*name.value());
        out.begin_variant("s");
        out.string("file:///a");
        out.end_variant();
        out.end_dict_entry();
        out.end_array();
        require(out.complete(), "the test body is complete");
        PortalFileChoice kept{};
        kept.response = 7U;
        require(!read_portal_open_file_response(reader_of(bytes, bytes.count(), "ua{sv}"), request, kept) &&
                    kept.response == 7U,
                "a known key with a value of another type is refused");
    }
}

void test_file_uris() {
    require(path_from_file_uri("file:///tmp/x") == std::optional<std::string>("/tmp/x"), "file:/// is a local path");
    require(path_from_file_uri("file://localhost/tmp/x") == std::optional<std::string>("/tmp/x"),
            "file://localhost/ is a local path");
    require(path_from_file_uri("file:///%E2%82%AC%2f") == std::optional<std::string>("/\xE2\x82\xAC/"),
            "escapes decode, in either case of hexadecimal");
    const char* const refused[] = {"",
                                   "file://",
                                   "file:/tmp/x",
                                   "http:///tmp/x",
                                   "FILE:///tmp/x",
                                   "file://elsewhere/tmp/x",
                                   "file:///tmp/%",
                                   "file:///tmp/%4",
                                   "file:///tmp/%G1",
                                   "file:///tmp/%1G",
                                   "file:///tmp/%00",
                                   "file:///tmp/%FF",
                                   "file:///tmp/%C3"};
    for (const char* const uri : refused) {
        require(!path_from_file_uri(uri).has_value(), "a URI that names no local UTF-8 path gives none");
    }
}

void test_request_path() {
    require(portal_request_path(":1.42", "guiforms_1") == "/org/freedesktop/portal/desktop/request/1_42/guiforms_1",
            "the request path drops the ':' and turns '.' into '_'");
}

void test_open_file_body() {
    const HostOpenFileDialogRequest request = sample_request();
    stxlib::Vector<Byte> bytes{};
    require(write_portal_open_file(bytes, 0x2a00007ULL, "guiforms_1", request), "the OpenFile body is written");
    dbus::Reader body = reader_of(bytes, bytes.count(), "ssa{sv}");
    TextView parent{};
    TextView title{};
    dbus::Reader options{};
    require(body.string(parent) && body.string(title) && body.enter_array(options) && body.at_end(),
            "the body is (ssa{sv})");
    require(text_of(parent) == "x11:2a00007", "the parent is x11: and the window in hexadecimal");
    require(text_of(title) == "Open a preset", "the title is the request's");
    bool token = false;
    bool multiple = false;
    bool folder = false;
    std::vector<std::string> globs{};
    std::string current{};
    while (!options.at_end()) {
        dbus::Reader entry{};
        TextView key{};
        dbus::Reader value{};
        require(options.enter_dict_entry(entry) && entry.string(key) && entry.enter_variant(value), "an option");
        const std::string name = text_of(key);
        if (name == "handle_token") {
            TextView written{};
            token = value.string(written) && text_of(written) == "guiforms_1";
        } else if (name == "multiple") {
            bool flag = false;
            multiple = value.boolean(flag) && flag;
        } else if (name == "current_folder") {
            dbus::Reader bytes_read{};
            std::string path{};
            require(value.enter_array(bytes_read), "current_folder is ay");
            while (!bytes_read.at_end()) {
                stxlib::u8 byte = 0U;
                require(bytes_read.byte_value(byte), "a byte");
                path += static_cast<char>(byte);
            }
            folder = path == std::string("/home/user/presets") + '\0';
        } else if (name == "filters") {
            dbus::Reader filters{};
            require(value.enter_array(filters), "filters is an array");
            while (!filters.at_end()) {
                dbus::Reader filter{};
                TextView label{};
                dbus::Reader patterns{};
                require(filters.enter_struct(filter) && filter.string(label) && filter.enter_array(patterns),
                        "a filter is (sa(us))");
                while (!patterns.at_end()) {
                    dbus::Reader pattern{};
                    stxlib::u32 kind = 9U;
                    TextView glob{};
                    require(patterns.enter_struct(pattern) && pattern.uint32(kind) && pattern.string(glob) && kind == 0U,
                            "a pattern is a glob (0, s)");
                    globs.push_back(text_of(glob));
                }
            }
        } else if (name == "current_filter") {
            dbus::Reader filter{};
            TextView label{};
            require(value.enter_struct(filter) && filter.string(label), "current_filter is (sa(us))");
            current = text_of(label);
        } else {
            require(value.skip(), "another option is skipped");
        }
    }
    require(token && multiple && folder, "the token, multiple and the NUL-terminated folder are written");
    require(globs.size() == 3U && globs[0] == "*.[fF][xX][pP]" && globs[1] == "*.[vV][sS][tT]3[pP][rR][eE][sS][eE][tT]" &&
                globs[2] == "*",
            "each extension is a glob that ignores ASCII case, and * any file");
    require(current == "All files", "current_filter is the request's initial filter");
}

} // namespace

int main() {
    try {
        test_response_and_every_truncation();
        test_values_of_another_type();
        test_file_uris();
        test_request_path();
        test_open_file_body();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
