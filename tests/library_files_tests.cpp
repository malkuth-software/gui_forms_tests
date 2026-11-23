// GUI.Forms' file operations on STXlib (src/platform/library_files.hpp; the
// shield, 2026-11-22): a standard path converts to STXlib's and back
// unchanged, and the helpers the library's readers and writers use behave
// as the standard calls they replaced did: a regular file's size, exact
// reads that fail on a short file, the end-of-file probe, bounded whole-file
// reads, directory creation and listing (kinds through links), copy and
// removal, and the programs' read_file_bytes and OutputFile.

#include "src/platform/library_files.hpp"

#include <stxlib/error.hpp>
#include <stxlib/files.hpp>
#include <stxlib/result.hpp>
#include <stxlib/types.hpp>
#include <stxlib/view.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

int failures = 0;

void require(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        failures = failures + 1;
    }
}

namespace files = gui_forms::platform;

// Writes `text` to `path`, replacing it; false when it cannot.
bool write_text(const std::filesystem::path& path, const std::string_view text) {
    stxlib::OperationResult<stxlib::File> opened = files::open_file(path, stxlib::FileMode::replace);
    if (opened.failed()) return false;
    const stxlib::View<stxlib::Byte> bytes(reinterpret_cast<const stxlib::Byte*>(text.data()),
                                           static_cast<stxlib::usize>(text.size()));
    const stxlib::OperationStatus written = (*opened.value()).write_all(bytes);
    const stxlib::OperationStatus closed = (*opened.value()).close();
    return written.succeeded() && closed.succeeded();
}

void paths_round_trip(const std::filesystem::path& folder) {
    const std::filesystem::path source = folder / std::u8string_view(u8"café menu.txt");
    const stxlib::OperationResult<stxlib::Path> converted = files::stxlib_path(source);
    require(converted.succeeded(), "a host path converts to STXlib's");
    if (converted.failed()) return;
    const std::filesystem::path back = files::standard_path(*converted.value());
    require(back == source, "and back unchanged");
}

void regular_files_read(const std::filesystem::path& folder) {
    const std::filesystem::path path = folder / "bytes.bin";
    const std::string_view text = "0123456789";
    require(write_text(path, text), "a file is written through STXlib");
    require(files::names_regular_file(path), "it is a regular file");
    require(!files::names_directory(path), "and not a directory");
    const std::optional<std::uint64_t> size = files::regular_file_bytes(path);
    require(size.has_value() && *size == text.size(), "its size is what was written");
    require(!files::regular_file_bytes(folder).has_value(), "a directory has no regular-file size");
    require(!files::regular_file_bytes(folder / "missing.bin").has_value(), "nor does a missing name");

    stxlib::OperationResult<stxlib::File> opened = files::open_file(path, stxlib::FileMode::read);
    require(opened.succeeded(), "the file opens for reading");
    if (opened.failed()) return;
    stxlib::File& file = *opened.value();
    std::array<char, 4> middle{};
    require(files::read_exactly_at(file, 3, middle.data(), middle.size()) &&
                std::string_view(middle.data(), middle.size()) == "3456",
            "an exact read at an offset reads those bytes");
    std::array<char, 4> past{};
    require(!files::read_exactly_at(file, 8, past.data(), past.size()), "a read the file ends inside fails");
    require(files::ends_at(file, text.size()), "nothing follows the last byte");
    require(!files::ends_at(file, text.size() - 1U), "a byte follows the one before it");

    const stxlib::OperationResult<stxlib::Buffer<stxlib::Byte>> whole = files::read_whole_file(path, text.size());
    require(whole.succeeded() && (*whole.value()).count() == text.size(), "a whole read at the limit succeeds");
    const stxlib::OperationResult<stxlib::Buffer<stxlib::Byte>> over = files::read_whole_file(path, text.size() - 1U);
    require(over.failed() && (*over.error()).kind() == stxlib::ErrorKind::limit_exceeded,
            "a file over the limit is refused as limit_exceeded");
}

void directories_listed(const std::filesystem::path& folder) {
    require(!files::create_directories(std::filesystem::path{}), "an empty path is not created");
    const std::filesystem::path nested = folder / "outer" / "inner";
    require(files::create_directories(nested), "nested directories are created");
    require(files::create_directories(nested), "and creating them again succeeds");
    require(files::names_directory(nested), "they are directories");
    require(write_text(folder / "outer" / "note.txt", "note"), "a file beside them is written");

    std::vector<files::ListedEntry> entries;
    require(files::list_directory_entries(folder / "outer", entries), "the folder is listed");
    bool saw_inner = false;
    bool saw_note = false;
    for (const files::ListedEntry& entry : entries) {
        if (entry.path == folder / "outer" / "inner") saw_inner = entry.kind == stxlib::FileKind::directory;
        if (entry.path == folder / "outer" / "note.txt") saw_note = entry.kind == stxlib::FileKind::regular;
    }
    require(entries.size() == 2U && saw_inner && saw_note, "each entry has its whole path and its kind");
    require(!files::list_directory_entries(folder / "absent", entries) && entries.empty(),
            "a missing folder is not listed and lists nothing");
}

void copies_and_removals(const std::filesystem::path& folder) {
    const std::filesystem::path from = folder / "from.txt";
    const std::filesystem::path to = folder / "to.txt";
    require(write_text(from, "first"), "the source is written");
    require(write_text(to, "older and longer"), "a target is there already");
    require(files::copy_file_replacing(from, to), "the copy replaces it");
    const std::optional<std::uint64_t> copied = files::regular_file_bytes(to);
    require(copied.has_value() && *copied == 5U, "with the source's content");
    require(files::remove_file(to), "a file is removed");
    require(!files::file_information(to, stxlib::LinkMode::no_follow).has_value(), "and its name is gone");
    require(!files::remove_file(to), "removing it again fails");
}

void program_helpers(const std::filesystem::path& folder) {
    const std::filesystem::path path = folder / "record.txt";
    files::OutputFile output = files::OutputFile::create(path);
    require(output.is_open() && output.good(), "an output file is created");
    require(output.write(std::string_view("one\n")), "text is written");
    const std::array<std::byte, 2> pair{std::byte{'2'}, std::byte{'\n'}};
    require(output.write(std::span<const std::byte>(pair)), "bytes are written");
    require(output.close(), "and the close reports success");
    require(!output.write(std::string_view("late")), "a write after the close fails");
    const std::optional<std::vector<std::byte>> read = files::read_file_bytes(path, 16U);
    require(read.has_value() && (*read).size() == 6U && (*read)[4] == std::byte{'2'},
            "read_file_bytes returns what was written");
    require(!files::read_file_bytes(path, 5U).has_value(), "and nothing over its limit");
    files::OutputFile again = files::OutputFile::create(path);
    require(again.close(), "creating it again empties it");
    const std::optional<std::uint64_t> emptied = files::regular_file_bytes(path);
    require(emptied.has_value() && *emptied == 0U, "to no bytes");
    files::OutputFile refused = files::OutputFile::create(folder / "absent" / "record.txt");
    require(!refused.is_open() && !refused.write(std::string_view("x")), "a file in a missing folder is refused");
    static_cast<void>(files::remove_file(path));
}

void relative_paths_made_absolute() {
    const std::filesystem::path made = files::absolute_path(std::filesystem::path("relative-name"));
    require(!made.empty() && made.is_absolute(), "a relative path is made absolute");
}

// Removes what the checks made, deepest first; what cannot be removed stays.
void clean(const std::filesystem::path& folder) {
    static_cast<void>(files::remove_file(folder / "outer" / "inner"));
    static_cast<void>(files::remove_file(folder / "outer" / "note.txt"));
    static_cast<void>(files::remove_file(folder / "outer"));
    static_cast<void>(files::remove_file(folder / "bytes.bin"));
    static_cast<void>(files::remove_file(folder / "from.txt"));
    static_cast<void>(files::remove_file(folder));
}

} // namespace

int main() {
    const std::filesystem::path temporary = files::temporary_directory();
    require(!temporary.empty(), "the host names a temporary directory");
    if (temporary.empty()) return 1;
    const std::filesystem::path folder = temporary / "gui_forms_library_files_tests";
    clean(folder);
    require(files::create_directories(folder), "the work folder is created");
    paths_round_trip(folder);
    regular_files_read(folder);
    directories_listed(folder);
    copies_and_removals(folder);
    program_helpers(folder);
    relative_paths_made_absolute();
    clean(folder);
    if (failures != 0) {
        std::cerr << failures << " library file checks failed\n";
        return 1;
    }
    std::cout << "library files: all checks passed\n";
    return 0;
}
