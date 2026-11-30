// The high-integrity XML storage (gui_forms src/core/xml/xml_document): each
// reader's fixed storage reached exactly and exceeded by one, with the
// storage refusal's name (nodes, attributes, text arena; the depth, which
// the read caps at the storage's); a storage held by one document refuses a
// second read as busy until it is released; a writer's block holds exactly
// its output capacity and refuses one byte more; a dock layout round trips
// through the bounded writer byte for byte with the ordinary writer's
// fixture (tests/dock_layout_tests.cpp), and a format 1 layout with unknown
// fields is read as migrated and keeps them; a locale layer round trips.
// Only in a high-integrity tree (cmake/HighIntegrityTests.cmake).

#include "xml_document.hpp"

#include "gui_forms/docking.hpp"
#include "gui_forms/text/locale_file/locale_file.hpp"

#include <stxlib/xml.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>

namespace {

using namespace gui_forms;

int failures = 0;

void require(const bool condition, const std::string_view message) {
    if (condition) return;
    std::cerr << "FAIL: " << message << '\n';
    ++failures;
}

// Limits that refuse nothing the storages admit, so each refusal below is
// the storage's.
XmlLimits roomy_limits() {
    XmlLimits limits{};
    limits.maximum_input_bytes = static_cast<std::size_t>(16U) * 1024U * 1024U;
    limits.maximum_depth = xml_depth_ceiling;
    limits.maximum_elements = static_cast<std::uint32_t>(1U) << 20U;
    limits.maximum_attributes_per_element = 64U;
    limits.maximum_name_bytes = 256U;
    limits.maximum_value_bytes = static_cast<std::size_t>(4U) * 1024U * 1024U;
    return limits;
}

// The read's outcome by name: "none", an XmlError name or a storage refusal.
std::string read_outcome(const detail::XmlReader reader, const std::string& text) {
    detail::XmlHeldDocument held{};
    const detail::XmlDocumentRead read = detail::read_xml_document(reader, text, roomy_limits(), held);
    const std::string name(detail::xml_document_error_name(read));
    return name;
}

// `count` nodes: a root and count - 1 empty children.
std::string nodes_document(const std::uint32_t count) {
    std::string text = "<r>";
    for (std::uint32_t index = 1U; index < count; ++index) text += "<a/>";
    text += "</r>";
    return text;
}

// `count` attributes on children of an empty root, 64 to a child.
std::string attributes_document(const std::uint32_t count) {
    std::string text = "<r>";
    std::uint32_t written = 0U;
    while (written < count) {
        text += "<a";
        for (std::uint32_t slot = 0U; slot < 64U && written < count; ++slot, ++written) {
            text += " a" + std::to_string(slot) + "=\"1\"";
        }
        text += "/>";
    }
    text += "</r>";
    return text;
}

// `bytes` of decoded text in the arena: the root's one-byte name and its
// character data.
std::string arena_document(const std::size_t bytes) {
    std::string text = "<r>";
    text.append(bytes - 1U, 'x');
    text += "</r>";
    return text;
}

// `depth` nested elements.
std::string depth_document(const std::uint32_t depth) {
    std::string text{};
    for (std::uint32_t level = 0U; level < depth; ++level) text += "<a>";
    for (std::uint32_t level = 0U; level < depth; ++level) text += "</a>";
    return text;
}

void check_reader_limits(const detail::XmlReader reader, const std::string_view which) {
    const stxlib::xml::StorageLimits limits = detail::xml_reader_storage_limits(reader);
    const std::string prefix = std::string(which) + ": ";
    require(read_outcome(reader, nodes_document(limits.maximum_nodes)) == "none", prefix + "every node fits");
    require(read_outcome(reader, nodes_document(limits.maximum_nodes + 1U)) == "node_storage_exceeded",
            prefix + "one node more is node_storage_exceeded");
    require(read_outcome(reader, attributes_document(limits.maximum_attributes)) == "none",
            prefix + "every attribute fits");
    require(read_outcome(reader, attributes_document(limits.maximum_attributes + 1U)) ==
                "attribute_storage_exceeded",
            prefix + "one attribute more is attribute_storage_exceeded");
    require(read_outcome(reader, arena_document(limits.maximum_arena_bytes)) == "none",
            prefix + "the whole arena fits");
    require(read_outcome(reader, arena_document(limits.maximum_arena_bytes + 1U)) == "arena_storage_exceeded",
            prefix + "one arena byte more is arena_storage_exceeded");
    require(read_outcome(reader, depth_document(limits.maximum_depth)) == "none", prefix + "the deepest fits");
    require(read_outcome(reader, depth_document(limits.maximum_depth + 1U)) == "depth_exceeded",
            prefix + "one level more is depth_exceeded");
}

void test_reader_limits() {
    check_reader_limits(detail::XmlReader::form, "form");
    check_reader_limits(detail::XmlReader::control, "control");
    check_reader_limits(detail::XmlReader::locale, "locale");
    check_reader_limits(detail::XmlReader::dock_layout, "dock layout");
    // The named sizes the storages were given.
    require(detail::form_xml_storage_limits.maximum_depth == 64U, "the form storage is 64 deep");
    require(detail::locale_xml_storage_limits.maximum_depth == locale_maximum_xml_depth,
            "the locale storage is as deep as a locale file");
    require(detail::dock_layout_xml_storage_limits.maximum_depth == dock_layout_maximum_xml_depth,
            "the dock storage is as deep as a layout");
}

void test_busy_storage() {
    const XmlLimits limits = roomy_limits();
    detail::XmlHeldDocument first{};
    const detail::XmlDocumentRead held = detail::read_xml_document(detail::XmlReader::form, "<a/>", limits, first);
    require(held.succeeded() && first.held(), "a form document is held");
    detail::XmlHeldDocument second{};
    const detail::XmlDocumentRead refused =
        detail::read_xml_document(detail::XmlReader::form, "<b/>", limits, second);
    require(refused.busy && !second.held(), "a second form read while the first holds the storage is busy");
    require(detail::xml_document_error_name(refused) == "xml_storage_busy", "busy is named xml_storage_busy");
    require(detail::public_xml_error(refused) == XmlError::invalid_limits, "busy is invalid_limits publicly");
    // Another reader's storage is its own.
    detail::XmlHeldDocument control{};
    require(detail::read_xml_document(detail::XmlReader::control, "<c/>", limits, control).succeeded(),
            "the control storage is free while the form storage is held");
    first.release();
    require(!first.held(), "a released document holds nothing");
    const detail::XmlDocumentRead again = detail::read_xml_document(detail::XmlReader::form, "<b/>", limits, second);
    require(again.succeeded() && detail::xml_name(second.document(), second.document().root()) == "b",
            "the released storage reads again");
    // A refused read gives the storage back.
    second.release();
    detail::XmlHeldDocument broken{};
    require(!detail::read_xml_document(detail::XmlReader::form, "<a>", limits, broken).succeeded(),
            "a malformed document is refused");
    require(detail::read_xml_document(detail::XmlReader::form, "<a/>", limits, broken).succeeded(),
            "the storage is free after a refusal");
}

// The output a composite children writer makes for a root holding `count`
// bytes of text, or its refusal.
detail::XmlDocumentRead write_text(const std::size_t count, std::size_t& size) {
    // Roomy limits: the text is longer than XmlLimits' default value bound.
    detail::XmlHeldWriter held(detail::XmlWriterKind::composite_children, XmlWriteOptions{}, roomy_limits());
    stxlib::xml::Writer& writer = held.writer();
    detail::xml_start(writer, "r");
    const std::string text(count, 'x');
    detail::xml_text(writer, text);
    writer.end_element();
    const detail::XmlDocumentRead finished = held.finish();
    size = held.output().size();
    return finished;
}

void test_writer_block() {
    const std::size_t capacity = detail::composite_children_writer_bytes -
                                 stxlib::xml::writer_frame_bytes(detail::composite_children_writer_depth);
    std::size_t size = 0U;
    require(write_text(1U, size).succeeded(), "a small document writes");
    const std::size_t frame = size - 1U;
    const std::size_t exact = capacity - frame;
    require(write_text(exact, size).succeeded() && size == capacity, "the block holds its capacity exactly");
    const detail::XmlDocumentRead over = write_text(exact + 1U, size);
    require(over.error == stxlib::xml::Error::output_storage_exceeded, "one byte more is output_storage_exceeded");
    require(detail::public_xml_error(over) == XmlError::input_too_large, "which is input_too_large publicly");
    // One writer of a kind at a time.
    detail::XmlHeldWriter first(detail::XmlWriterKind::dock_layout, XmlWriteOptions{}, XmlLimits{});
    detail::XmlHeldWriter second(detail::XmlWriterKind::dock_layout, XmlWriteOptions{}, XmlLimits{});
    detail::xml_start(second.writer(), "a");
    second.writer().end_element();
    require(second.finish().busy, "a second dock writer while the first holds the block is busy");
}

DockPanelDescriptor tool(const std::string_view id, const DockSide side) {
    DockPanelDescriptor descriptor{};
    descriptor.id = DockPanelId(std::string(id));
    descriptor.kind = DockPanelKind::tool;
    descriptor.default_placement.side = side;
    return descriptor;
}

DockPanelDescriptor document(const std::string_view id) {
    DockPanelDescriptor descriptor{};
    descriptor.id = DockPanelId(std::string(id));
    descriptor.kind = DockPanelKind::document;
    return descriptor;
}

void register_standard(DockLayout& layout) {
    require(layout.register_panel(tool("tools.solution", DockSide::left)), "register solution");
    require(layout.register_panel(tool("tools.properties", DockSide::right)), "register properties");
    require(layout.register_panel(tool("tools.output", DockSide::bottom)), "register output");
    require(layout.register_panel(document("doc.a")), "register doc.a");
    require(layout.register_panel(document("doc.b")), "register doc.b");
}

void show_standard(DockLayout& layout) {
    DockTransaction transaction{};
    const std::array<std::string_view, 5> order{"tools.solution", "tools.properties", "tools.output", "doc.a",
                                                "doc.b"};
    for (const std::string_view id : order) transaction.edits.push_back(DockEdit::show(DockPanelId(std::string(id))));
    const DockTransactionResult result = layout.apply(transaction);
    require(result.applied, "the standard layout is shown");
}

// What the ordinary writer wrote for the standard layout
// (tests/dock_layout_tests.cpp, standard_xml).
const std::string standard_xml =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<dock_layout format=\"2\" application_version=\"0\" next_id=\"9\">\n"
    "  <main_site>\n"
    "    <split id=\"7\" axis=\"vertical\" ratio=\"0.75\">\n"
    "      <split id=\"5\" axis=\"horizontal\" ratio=\"0.75\">\n"
    "        <split id=\"3\" axis=\"horizontal\" ratio=\"0.25\">\n"
    "          <tool_stack id=\"2\" selected=\"0\">\n"
    "            <panel id=\"tools.solution\"/>\n"
    "          </tool_stack>\n"
    "          <document_area id=\"1\">\n"
    "            <document_stack id=\"8\" selected=\"1\">\n"
    "              <panel id=\"doc.a\"/>\n"
    "              <panel id=\"doc.b\"/>\n"
    "            </document_stack>\n"
    "          </document_area>\n"
    "        </split>\n"
    "        <tool_stack id=\"4\" selected=\"0\">\n"
    "          <panel id=\"tools.properties\"/>\n"
    "        </tool_stack>\n"
    "      </split>\n"
    "      <tool_stack id=\"6\" selected=\"0\">\n"
    "        <panel id=\"tools.output\"/>\n"
    "      </tool_stack>\n"
    "    </split>\n"
    "  </main_site>\n"
    "  <panel_record id=\"doc.a\" kind=\"document\" last=\"docked\"/>\n"
    "  <panel_record id=\"doc.b\" kind=\"document\" last=\"docked\"/>\n"
    "  <panel_record id=\"tools.output\" kind=\"tool\" last=\"docked\"/>\n"
    "  <panel_record id=\"tools.properties\" kind=\"tool\" last=\"docked\"/>\n"
    "  <panel_record id=\"tools.solution\" kind=\"tool\" last=\"docked\"/>\n"
    "</dock_layout>\n";

bool has_diagnostic(const DockRestoreResult& result, const DockRestoreDiagnosticKind kind) {
    for (const DockRestoreDiagnostic& diagnostic : result.diagnostics) {
        if (diagnostic.kind == kind) return true;
    }
    return false;
}

void replace_once(std::string& text, const std::string_view from, const std::string_view to) {
    const std::size_t at = text.find(from);
    require(at != std::string::npos, "the fixture holds the text to replace");
    if (at != std::string::npos) text.replace(at, from.size(), to);
}

void test_dock_round_trip() {
    DockLayout layout{};
    register_standard(layout);
    show_standard(layout);
    const DockLayoutWriteResult first = layout.write_xml();
    require(static_cast<bool>(first), "the standard layout writes into the dock block");
    require(first.text == standard_xml, "the bounded writer writes what the ordinary writer wrote, byte for byte");
    DockLayout restored{};
    register_standard(restored);
    const DockRestoreResult result = restored.restore_xml(first.text, DockRestoreOptions{});
    require(result.status == DockRestoreStatus::restored && result.diagnostics.empty(),
            "the written layout restores from the dock storage without diagnostics");
    require(restored.state() == layout.state(), "the restore reproduces the state");
    const DockLayoutWriteResult second = restored.write_xml();
    require(second.text == first.text, "save and restore round trip is byte-stable");

    // Format 1 with unknown fields: read as migrated, the fields kept and
    // written back after the known ones.
    std::string older = standard_xml;
    replace_once(older, "format=\"2\" application_version=\"0\" next_id=\"9\"",
                 "format=\"1\" application_version=\"0\" next_id=\"9\" extra=\"kept\"");
    replace_once(older,
                 "<tool_stack id=\"2\" selected=\"0\">\n"
                 "            <panel id=\"tools.solution\"/>\n"
                 "          </tool_stack>",
                 "<stack id=\"2\" kind=\"tool\" selected=\"0\">\n"
                 "            <panel id=\"tools.solution\"><meta depth=\"1\"><inner/></meta></panel>\n"
                 "          </stack>");
    replace_once(older, "  </main_site>\n", "  </main_site>\n  <future a=\"b\"><x>text</x></future>\n");
    DockLayout migrated{};
    register_standard(migrated);
    const DockRestoreResult read = migrated.restore_xml(older, DockRestoreOptions{});
    require(read.status == DockRestoreStatus::restored, "a format 1 layout restores");
    require(has_diagnostic(read, DockRestoreDiagnosticKind::older_format_migrated), "format 1 is migrated");
    require(has_diagnostic(read, DockRestoreDiagnosticKind::unknown_attribute), "the unknown attribute is reported");
    require(has_diagnostic(read, DockRestoreDiagnosticKind::unknown_element), "the unknown elements are reported");
    const DockLayoutWriteResult kept = migrated.write_xml();
    require(static_cast<bool>(kept), "the migrated layout writes");
    require(kept.text.find("format=\"2\"") != std::string::npos, "it is written as format 2");
    require(kept.text.find("<tool_stack id=\"2\" selected=\"0\">") != std::string::npos,
            "the format 1 stack is written as a tool stack");
    require(kept.text.find("kind=\"tool\" selected") == std::string::npos, "the stack's kind attribute is gone");
    require(kept.text.find("extra=\"kept\"") != std::string::npos, "the unknown attribute is kept");
    require(kept.text.find("<meta depth=\"1\">") != std::string::npos &&
                kept.text.find("<inner/>") != std::string::npos,
            "the panel's unknown subtree is kept whole");
    require(kept.text.find("<future a=\"b\">") != std::string::npos &&
                kept.text.find("<x>text</x>") != std::string::npos,
            "the layout's unknown element is kept with its text");
    DockLayout again{};
    register_standard(again);
    require(again.restore_xml(kept.text, DockRestoreOptions{}).status == DockRestoreStatus::restored,
            "the kept layout restores");
    require(again.write_xml().text == kept.text, "the kept layout round trips byte for byte");
}

void test_locale_round_trip() {
    LocaleLayer records{};
    records.set("main", LocaleField::title, "Main");
    records.set("main.ok", LocaleField::text, "OK");
    records.set("main.ok", LocaleField::help, "Accepts the dialog.");
    records.set("main.panel.name", LocaleField::text, "Name");
    LocaleFileInfo info{};
    info.language = "en";
    const XmlWriteResult written = write_locale(records, info);
    require(static_cast<bool>(written), "a locale layer writes into the locale block");
    const LocaleReadResult read = read_locale(written.text);
    require(read.error == LocaleFileError::none, "the written locale file reads from the locale storage");
    require(read.records.entries().size() == records.entries().size(), "every record comes back");
    const LocaleRecord* const ok = read.records.find("main.ok");
    require(ok != nullptr && locale_record_field(*ok, LocaleField::help).present(), "the help body comes back");
    require(write_locale(read.records, read.info).text == written.text, "the locale file round trips");
}

} // namespace

int main() {
    test_reader_limits();
    test_busy_storage();
    test_writer_block();
    test_dock_round_trip();
    test_locale_round_trip();
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    return 0;
}
