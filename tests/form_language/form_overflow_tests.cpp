// Layout study, stage C: the text-scale overflow test. Every form the
// documentation and the examples teach is loaded through a FormMockup, at
// text scales 1.0, 1.5 and 2.0, left to right and right to left. The class
// it hunts is a form whose layout cannot take a larger text or the other
// direction: a fixed size where content belongs, a control without a
// natural size, a coordinate that a translation would overrun.
//   - a form whose client size is `content` is sized to its root at each
//     scale and direction and must lay out with no overflow record at all;
//   - a form with a fixed client size must lay out with every overflow it
//     has answered (scrolled, contained), never one left unanswered;
//   - every form the docs and the examples show must load: a refused
//     example is a broken page.
// The forms are found in the source tree, so a new docs page or example is
// covered without a change here: every `.form` file under examples/, and
// every ```xml block of a Markdown page under docs/ that is a whole form
// document (it declares the form namespace).

#include "gui_forms/forms/form_documents/form_documents.hpp"
#include "gui_forms/forms/form_mockup/form_mockup.hpp"

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/layout/types/layout_types.hpp"
#include "gui_forms/layout/viewport_fit/viewport_fit.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;

constexpr std::string_view form_namespace = "xmlns=\"urn:gui-forms:form:1\"";
constexpr std::string_view empty_fixture = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                                           "<fixture xmlns=\"urn:gui-forms:fixture:1\"/>\n";
constexpr std::array<double, 3> text_scales{1.0, 1.5, 2.0};
constexpr std::array<LayoutDirection, 2> directions{LayoutDirection::left_to_right,
                                                    LayoutDirection::right_to_left};
// The host's size for a control root, which names no client size.
constexpr Size control_root_client{640.0, 480.0};

// One teaching form: where it is and its text.
struct TaughtForm final {
    std::string where{};
    std::string text{};
};

std::string read_file(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        throw std::runtime_error("cannot read " + path.string());
    }
    std::ostringstream text;
    text << stream.rdbuf();
    return text.str();
}

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && text.substr(0U, prefix.size()) == prefix;
}

std::string_view trimmed_start(std::string_view text) {
    std::size_t first = 0U;
    while (first < text.size() && (text[first] == ' ' || text[first] == '\t')) {
        ++first;
    }
    return text.substr(first);
}

// Each ```xml block of `page` that declares the form namespace.
void collect_markdown_forms(const std::filesystem::path& path, const std::string& shown,
                            std::vector<TaughtForm>& forms) {
    const std::string page = read_file(path);
    std::istringstream lines(page);
    std::string line{};
    std::size_t number = 0U;
    bool inside = false;
    std::size_t opened_at = 0U;
    std::string block{};
    while (std::getline(lines, line)) {
        ++number;
        const std::string_view stripped = trimmed_start(line);
        if (!inside) {
            if (starts_with(stripped, "```xml")) {
                inside = true;
                opened_at = number;
                block.clear();
            }
            continue;
        }
        if (starts_with(stripped, "```")) {
            inside = false;
            if (block.find(form_namespace) != std::string::npos) {
                TaughtForm form{};
                form.where = shown + ":" + std::to_string(opened_at);
                form.text = block;
                forms.push_back(std::move(form));
            }
            continue;
        }
        block += line;
        block += '\n';
    }
}

std::vector<TaughtForm> taught_forms(const std::filesystem::path& sources) {
    std::vector<TaughtForm> forms{};
    const std::filesystem::path examples = sources / "examples";
    const std::filesystem::path docs = sources / "docs";
    if (!std::filesystem::exists(examples) || !std::filesystem::exists(docs)) {
        throw std::runtime_error("no docs/ and examples/ under " + sources.string());
    }
    std::vector<std::filesystem::path> files{};
    for (const std::filesystem::directory_entry& entry : std::filesystem::recursive_directory_iterator(examples)) {
        if (entry.is_regular_file() && entry.path().extension() == ".form") {
            files.push_back(entry.path());
        }
    }
    for (const std::filesystem::directory_entry& entry : std::filesystem::recursive_directory_iterator(docs)) {
        if (entry.is_regular_file() && entry.path().extension() == ".md") {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());
    for (const std::filesystem::path& path : files) {
        const std::string shown = std::filesystem::relative(path, sources).generic_string();
        if (path.extension() == ".md") {
            collect_markdown_forms(path, shown, forms);
            continue;
        }
        TaughtForm form{};
        form.where = shown;
        form.text = read_file(path);
        forms.push_back(std::move(form));
    }
    return forms;
}

bool sizes_to_content(const std::string& text) {
    return text.find("client-size=\"content\"") != std::string::npos;
}

std::string text_of(const stxlib::View<char> view) {
    return std::string(view.data(), static_cast<std::size_t>(view.count()));
}

FormMockupText mockup_text(std::string_view file, std::string_view text) {
    FormMockupText result{};
    result.file = stxlib::View<char>(file.data(), file.size());
    result.text = stxlib::View<char>(text.data(), text.size());
    return result;
}

std::string case_name(const TaughtForm& form, const double scale, const LayoutDirection direction) {
    const std::string side = direction == LayoutDirection::right_to_left ? "right to left" : "left to right";
    return form.where + " at " + std::to_string(static_cast<int>(scale * 100.0 + 0.5)) + " %, " + side;
}

std::string record_text(const Window& window, const OverflowRecord& record) {
    const Control::Ptr owner = window.overflow_owner(record);
    const std::string name = owner ? std::string((*owner).stable_id().value()) : std::string("(gone)");
    return name + " (content " + std::to_string(record.content_extent.width) + " x " +
           std::to_string(record.content_extent.height) + ", viewport " +
           std::to_string(record.viewport_extent.width) + " x " + std::to_string(record.viewport_extent.height) +
           (record.answered ? ", answered)" : ", unanswered)");
}

// One form at one scale and direction: loaded into a fresh window, sized,
// laid out; the failures it finds are appended to `failures`.
void check_case(const TaughtForm& form, const double scale, const LayoutDirection direction,
                std::vector<std::string>& failures) {
    const std::string name = case_name(form, scale, direction);
    const std::shared_ptr<Panel> host = make_control<Panel>(StableId("overflow.host"));
    Window window(host, control_root_client);
    window.set_text_scale(scale);
    (*host).layout_direction = direction;
    window.perform_layout();
    FormMockup mockup(*host);
    const FormMockupLoadOutcome outcome =
        mockup.load(FormDocumentSchema::registry(), mockup_text(form.where, form.text),
                    mockup_text("empty.fixture", empty_fixture));
    if (outcome != FormMockupLoadOutcome::loaded) {
        std::string report = name + ": the form is refused";
        const FormDocumentCheck& check = mockup.check();
        for (stxlib::usize index = 0U; index < check.count(); ++index) {
            const FormDocumentDiagnostic diagnostic = check.diagnostic(index);
            report += "\n    line " + std::to_string(diagnostic.line) + ": " + text_of(diagnostic.code_label) + " " +
                      text_of(diagnostic.detail);
        }
        failures.push_back(report);
        return;
    }
    const Size client = mockup.client_size();
    const bool content = sizes_to_content(form.text);
    if (client.width > 0.0 && client.height > 0.0) {
        window.resize(client);
    }
    window.perform_layout();
    const stxlib::View<OverflowRecord> records = window.overflow_records();
    for (std::size_t index = 0U; index < records.count(); ++index) {
        const OverflowRecord& record = records[index];
        if (content) {
            failures.push_back(name + ": a form sized to its content overflows: " + record_text(window, record));
        } else if (!record.answered) {
            failures.push_back(name + ": an overflow is left unanswered: " + record_text(window, record));
        }
    }
    if (content && (client.width <= 0.0 || client.height <= 0.0)) {
        failures.push_back(name + ": a form sized to its content measures empty");
    }
}

void test_taught_forms_take_text_scale_and_direction(const std::filesystem::path& sources) {
    const std::vector<TaughtForm> forms = taught_forms(sources);
    // The docs and examples teach many forms; finding few means the walk
    // or the block reader is wrong, not that the forms are fine.
    if (forms.size() < 15U) {
        throw std::runtime_error("found only " + std::to_string(forms.size()) + " taught forms under " +
                                 sources.string());
    }
    std::vector<std::string> failures{};
    for (const TaughtForm& form : forms) {
        for (const double scale : text_scales) {
            for (const LayoutDirection direction : directions) {
                check_case(form, scale, direction, failures);
            }
        }
    }
    if (!failures.empty()) {
        std::string report = std::to_string(failures.size()) + " cases failed:";
        for (const std::string& failure : failures) {
            report += "\n  " + failure;
        }
        throw std::runtime_error(report);
    }
    std::cout << "form-overflow-tests: " << forms.size() << " forms, " << forms.size() * 6U << " cases\n";
}

} // namespace

int main(int argument_count, char** arguments) {
    try {
        if (argument_count != 2) {
            throw std::runtime_error("usage: gui_forms_form_overflow_tests <gui_forms source directory>");
        }
        test_taught_forms_take_text_scale_and_direction(std::filesystem::path(arguments[1]));
        std::cout << "form-overflow-tests: pass\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "form-overflow-tests: fail: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
