// What the X11 host reads from the session bus (gui-study items 1 and 2):
// the desktop portal's appearance settings and the accessibility bus's
// status, parsed from message bodies (src/host/linux/settings/
// desktop_bus_parse.hpp). The parser takes plain bytes, so it runs on every
// platform: a body recorded from the wire as bytes, bodies written with
// stxlib::dbus::Writer in the shapes each service sends, and the classes of
// bad body (every truncation, another shape, a value of another type), each
// of which changes nothing.
#include "src/host/linux/settings/desktop_bus_parse.hpp"

#include <stxlib/dbus.hpp>
#include <stxlib/error.hpp>
#include <stxlib/vector.hpp>
#include <stxlib/view.hpp>

#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <vector>

namespace {

namespace dbus = stxlib::dbus;
using gui_forms::host::linux_detail::AccessibilityStatus;
using gui_forms::host::linux_detail::PortalAppearance;
using gui_forms::host::linux_detail::read_accessibility_status;
using gui_forms::host::linux_detail::read_accessibility_status_changed;
using gui_forms::host::linux_detail::read_portal_setting_changed;
using gui_forms::host::linux_detail::read_portal_settings;
using stxlib::Byte;
using stxlib::TextView;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

dbus::Reader reader_of(const std::vector<Byte>& bytes, std::size_t end, TextView signature) {
    const stxlib::View<Byte> view(bytes.data(), bytes.size());
    return dbus::Reader(view, 0U, end, dbus::Endian::little, signature);
}

dbus::Reader reader_of(const stxlib::Vector<Byte>& bytes, TextView signature) {
    return dbus::Reader(bytes.view(), 0U, bytes.count(), dbus::Endian::little, signature);
}

void put_text(std::vector<Byte>& bytes, const char* text) {
    const std::size_t count = std::strlen(text);
    for (std::size_t index = 0U; index < count; ++index) bytes.push_back(static_cast<Byte>(text[index]));
}

// Settings.SettingChanged ("org.freedesktop.appearance", "color-scheme",
// <uint32 1>) as xdg-desktop-portal sends it, little-endian, byte by byte.
std::vector<Byte> recorded_color_scheme_change() {
    std::vector<Byte> bytes{0x1a, 0x00, 0x00, 0x00};
    put_text(bytes, "org.freedesktop.appearance");
    bytes.push_back(0x00);
    bytes.push_back(0x00); // to the next 4-byte boundary (32)
    const Byte key_length[] = {0x0c, 0x00, 0x00, 0x00};
    bytes.insert(bytes.end(), key_length, key_length + 4);
    put_text(bytes, "color-scheme");
    bytes.push_back(0x00);
    const Byte variant[] = {0x01, 'u', 0x00, 0x01, 0x00, 0x00, 0x00};
    bytes.insert(bytes.end(), variant, variant + 7);
    return bytes;
}

bool same(const std::optional<bool>& left, const std::optional<bool>& right) {
    return left.has_value() == right.has_value() && (!left.has_value() || *left == *right);
}

bool same(const PortalAppearance& left, const PortalAppearance& right) {
    return same(left.high_contrast, right.high_contrast) && same(left.dark_scheme, right.dark_scheme) &&
           same(left.reduced_motion, right.reduced_motion);
}

void test_recorded_change_and_every_truncation() {
    const std::vector<Byte> bytes = recorded_color_scheme_change();
    require(bytes.size() == 56U, "the recorded body is 56 bytes");
    PortalAppearance appearance{};
    require(read_portal_setting_changed(reader_of(bytes, bytes.size(), "ssv"), appearance) &&
                appearance.dark_scheme == std::optional<bool>(true) && !appearance.high_contrast.has_value(),
            "the recorded color-scheme change prefers dark and names nothing else");
    for (std::size_t cut = 0U; cut < bytes.size(); ++cut) {
        PortalAppearance kept{};
        kept.high_contrast = true;
        const PortalAppearance before = kept;
        require(!read_portal_setting_changed(reader_of(bytes, cut, "ssv"), kept) && same(kept, before),
                "a truncated change is refused and changes nothing");
    }
    PortalAppearance other{};
    require(!read_portal_setting_changed(reader_of(bytes, bytes.size(), "ss"), other) &&
                same(other, PortalAppearance{}),
            "a body of another shape is refused");
}

// ReadAll's reply: a{sa{sv}}, the appearance namespace among others.
stxlib::Vector<Byte> read_all_reply(bool nested_variants) {
    stxlib::Vector<Byte> bytes{};
    dbus::Writer out(bytes);
    out.begin_array("{sa{sv}}");
    out.begin_dict_entry();
    out.string("org.gnome.desktop.interface");
    out.begin_array("{sv}");
    out.begin_dict_entry();
    out.string("contrast");
    out.begin_variant("u");
    out.uint32(0U);
    out.end_variant();
    out.end_dict_entry();
    out.end_array();
    out.end_dict_entry();
    out.begin_dict_entry();
    out.string("org.freedesktop.appearance");
    out.begin_array("{sv}");
    const TextView keys[] = {"contrast", "color-scheme", "reduced-motion"};
    const stxlib::u32 values[] = {1U, 2U, 1U};
    for (std::size_t index = 0U; index < 3U; ++index) {
        out.begin_dict_entry();
        out.string(keys[index]);
        if (nested_variants) {
            out.begin_variant("v");
            out.begin_variant("u");
            out.uint32(values[index]);
            out.end_variant();
            out.end_variant();
        } else {
            out.begin_variant("u");
            out.uint32(values[index]);
            out.end_variant();
        }
        out.end_dict_entry();
    }
    out.begin_dict_entry();
    out.string("accent-color");
    out.begin_variant("(ddd)");
    out.begin_struct();
    out.real(0.1);
    out.real(0.2);
    out.real(0.3);
    out.end_struct();
    out.end_variant();
    out.end_dict_entry();
    out.end_array();
    out.end_dict_entry();
    out.end_array();
    if (!out.complete()) {
        // What the Writer refused, and how far the reply got.
        const TextView kind = stxlib::error_kind_name(out.failure());
        const TextView written = out.signature_written();
        std::cerr << "ReadAll reply: failed " << out.failed() << ", ";
        std::cerr.write(kind.data(), static_cast<std::streamsize>(kind.count()));
        std::cerr << ", signature written '";
        std::cerr.write(written.data(), static_cast<std::streamsize>(written.count()));
        std::cerr << "'\n";
    }
    require(out.complete(), "the ReadAll reply was written");
    return bytes;
}

void test_read_all() {
    for (const bool nested : {false, true}) {
        const stxlib::Vector<Byte> bytes = read_all_reply(nested);
        PortalAppearance appearance{};
        require(read_portal_settings(reader_of(bytes, "a{sa{sv}}"), appearance), "ReadAll's reply is read");
        require(appearance.high_contrast == std::optional<bool>(true) &&
                    appearance.dark_scheme == std::optional<bool>(false) &&
                    appearance.reduced_motion == std::optional<bool>(true),
                "contrast 1 is high, color-scheme 2 prefers light, reduced-motion 1 reduces; other namespaces "
                "and unknown keys are skipped");
    }
    // A followed key whose value is of another type: refused whole.
    stxlib::Vector<Byte> bytes{};
    dbus::Writer out(bytes);
    out.begin_array("{sa{sv}}");
    out.begin_dict_entry();
    out.string("org.freedesktop.appearance");
    out.begin_array("{sv}");
    out.begin_dict_entry();
    out.string("contrast");
    out.begin_variant("s");
    out.string("high");
    out.end_variant();
    out.end_dict_entry();
    out.end_array();
    out.end_dict_entry();
    out.end_array();
    PortalAppearance kept{};
    require(!read_portal_settings(reader_of(bytes, "a{sa{sv}}"), kept) && same(kept, PortalAppearance{}),
            "a followed key with a value of another type is refused and changes nothing");
}

stxlib::Vector<Byte> status_properties(bool enabled, bool screen_reader) {
    stxlib::Vector<Byte> bytes{};
    dbus::Writer out(bytes);
    out.begin_array("{sv}");
    out.begin_dict_entry();
    out.string("IsEnabled");
    out.begin_variant("b");
    out.boolean(enabled);
    out.end_variant();
    out.end_dict_entry();
    out.begin_dict_entry();
    out.string("ScreenReaderEnabled");
    out.begin_variant("b");
    out.boolean(screen_reader);
    out.end_variant();
    out.end_dict_entry();
    out.end_array();
    require(out.complete(), "the status was written");
    return bytes;
}

void test_accessibility_status() {
    AccessibilityStatus status{};
    require(!status.active(), "an unknown status is inactive");
    require(read_accessibility_status(reader_of(status_properties(false, false), "a{sv}"), status) &&
                !status.active() && status.enabled == std::optional<bool>(false),
            "both properties false: no assistive technology");
    require(read_accessibility_status(reader_of(status_properties(false, true), "a{sv}"), status) && status.active(),
            "a screen reader is an assistive technology");
    require(read_accessibility_status(reader_of(status_properties(true, false), "a{sv}"), status) && status.active(),
            "an enabled accessibility bus is an assistive technology");
    // PropertiesChanged: one changed, one invalidated.
    stxlib::Vector<Byte> bytes{};
    dbus::Writer out(bytes);
    out.string("org.a11y.Status");
    out.begin_array("{sv}");
    out.begin_dict_entry();
    out.string("ScreenReaderEnabled");
    out.begin_variant("b");
    out.boolean(false);
    out.end_variant();
    out.end_dict_entry();
    out.end_array();
    out.begin_array("s");
    out.string("IsEnabled");
    out.end_array();
    require(read_accessibility_status_changed(reader_of(bytes, "sa{sv}as"), status) && !status.active() &&
                !status.enabled.has_value() && status.screen_reader_enabled == std::optional<bool>(false),
            "a changed property is taken and an invalidated one becomes unknown");
    stxlib::Vector<Byte> other{};
    dbus::Writer other_out(other);
    other_out.string("org.a11y.Other");
    other_out.begin_array("{sv}");
    other_out.begin_dict_entry();
    other_out.string("IsEnabled");
    other_out.begin_variant("b");
    other_out.boolean(true);
    other_out.end_variant();
    other_out.end_dict_entry();
    other_out.end_array();
    other_out.begin_array("s");
    other_out.end_array();
    require(read_accessibility_status_changed(reader_of(other, "sa{sv}as"), status) && !status.active(),
            "another interface's change is accepted and changes nothing");
    const stxlib::Vector<Byte> whole = status_properties(true, true);
    const std::vector<Byte> copy(whole.view().data(), whole.view().data() + whole.count());
    for (std::size_t cut = 0U; cut < copy.size(); ++cut) {
        AccessibilityStatus kept{};
        require(!read_accessibility_status(reader_of(copy, cut, "a{sv}"), kept) && !kept.enabled.has_value() &&
                    !kept.screen_reader_enabled.has_value(),
                "a truncated status is refused and changes nothing");
    }
}

} // namespace

int main() {
    try {
        test_recorded_change_and_every_truncation();
        test_read_all();
        test_accessibility_status();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
