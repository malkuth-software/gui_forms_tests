// Printing through the host's print facility (HostCapability::printing):
// the request contract every adapter relies on (HostServices::print_sheets
// refuses every malformed request before an adapter sees it, and keeps the
// settings a job printed with); the PostScript the X11 host gives `lp`,
// well formed for every image and paper shape; PrintDialog over a host with
// its own dialog (the headless reference host records the sheets) and over
// one without (the GUI.Forms print settings panel asks, then prints).

#include "gui_forms/components/print_dialog/print_dialog.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/numeric_up_down.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/host.hpp"
#include "gui_forms/host/printing/host_printing.hpp"
#include "gui_forms/window/window.hpp"
#include "headless_host.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}

// Sheets of one colour: opaque white, or transparent.
class FlatSheets final : public HostPrintSource {
public:
    FlatSheets(std::size_t count, bool transparent) : count_(count), transparent_(transparent) {}
    std::size_t sheet_count() const override { return count_; }
    bool render_sheet(std::size_t sheet, double scale, HostImage& image) override {
        static_cast<void>(sheet);
        ++rendered;
        last_scale = scale;
        image.width = 4U;
        image.height = 3U;
        image.row_bytes = 16U;
        image.pixels.assign(48U, static_cast<std::byte>(transparent_ ? 0U : 255U));
        return true;
    }
    std::size_t rendered{};
    double last_scale{};

private:
    std::size_t count_;
    bool transparent_;
};

HostCapabilities lp_capabilities() {
    HostCapabilities result{};
    result.platform = "lp-fixture";
    result.available = HostCapability::printing;
    return result;
}

// A host whose facility asks nothing (as `lp`): it records each job.
class LpServices final : public HostServices {
public:
    LpServices() : HostServices(lp_capabilities()) {}
    ~LpServices() override { shutdown(); }
    std::vector<HostPrintSettings> jobs{};
    std::vector<std::string> printers{"office", "-evil", "lab\x01"};

protected:
    HostMonitorResult query_monitors_impl() override { return {}; }
    HostServiceStatus set_cursor_impl(CursorKind) override { return {}; }
    HostServiceStatus set_pointer_capture_impl(bool, std::uint64_t) override { return {}; }
    HostClipboardTextResult read_clipboard_text_impl() override { return {}; }
    HostServiceStatus write_clipboard_text_impl(std::string_view) override { return {}; }
    HostDialogResult show_dialog_impl(const HostDialogRequest&) override { return {}; }
    HostServiceStatus play_sound_cue_impl(const HostSoundCueRequest&) override { return {}; }
    HostPrintResult print_sheets_impl(const HostPrintRequest& request) override {
        jobs.push_back(request.settings);
        for (std::size_t sheet = 0U; sheet < (*request.source).sheet_count(); ++sheet) {
            HostImage image{};
            static_cast<void>((*request.source).render_sheet(sheet, 1.0, image));
        }
        HostPrintResult result{};
        result.completed = true;
        return result;
    }
    HostPrintersResult list_printers_impl() override {
        HostPrintersResult result{};
        result.printers = printers;
        return result;
    }
};

HostPrintRequest request_for(FlatSheets& sheets) {
    HostPrintRequest request{};
    request.title = "Job";
    request.source = &sheets;
    return request;
}

// The class: whatever shape a request takes, a malformed one never reaches
// the adapter, and a well-formed one does with its settings kept.
void request_contract() {
    LpServices services{};
    FlatSheets sheets(2U, false);
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    std::vector<HostPrintSettings> refused;
    HostPrintSettings base{};
    HostPrintSettings next = base;
    next.copies = 0U;
    refused.push_back(next);
    next = base;
    next.copies = HostPrintSettings::maximum_copies + 1U;
    refused.push_back(next);
    const double bad_sides[] = {nan, inf, -1.0, 0.0, 24.9, 2000.1};
    for (const double side : bad_sides) {
        next = base;
        next.paper.width_mm = side;
        refused.push_back(next);
        next = base;
        next.paper.height_mm = side;
        refused.push_back(next);
    }
    const double bad_margins[] = {nan, inf, -0.1, 105.0, 200.1};
    for (const double margin : bad_margins) {
        next = base;
        next.paper.margin_mm = margin;
        refused.push_back(next);
    }
    const char* const bad_printers[] = {"-d", "a\nb", "tab\there", "\x7f", "\xc3", "\xff\xfe"};
    for (const char* const printer : bad_printers) {
        next = base;
        next.printer = printer;
        refused.push_back(next);
    }
    next = base;
    next.printer.assign(HostPrintSettings::maximum_printer_bytes + 1U, 'p');
    refused.push_back(next);
    for (const HostPrintSettings& settings : refused) {
        HostPrintRequest request = request_for(sheets);
        request.settings = settings;
        require(!valid_print_settings(settings), "malformed settings are not valid");
        require(services.print_sheets(request).status.error == HostServiceError::invalid_argument,
                "malformed settings are refused");
    }
    require(services.jobs.empty() && sheets.rendered == 0U, "no refused request reaches the facility");
    const Size bad_sheets[] = {{0.0, 10.0}, {10.0, -1.0}, {nan, 10.0}, {10.0, inf}, {19201.0, 10.0}};
    for (const Size sheet : bad_sheets) {
        HostPrintRequest request = request_for(sheets);
        request.sheet = sheet;
        require(services.print_sheets(request).status.error == HostServiceError::invalid_argument,
                "a sheet size out of bounds is refused");
    }
    FlatSheets none(0U, false);
    FlatSheets too_many(HostServices::maximum_print_sheets + 1U, false);
    HostPrintRequest empty = request_for(none);
    require(services.print_sheets(empty).status.error == HostServiceError::invalid_argument, "no sheets is refused");
    HostPrintRequest huge = request_for(too_many);
    require(services.print_sheets(huge).status.error == HostServiceError::invalid_argument,
            "too many sheets are refused");
    HostPrintRequest sourceless = request_for(sheets);
    sourceless.source = nullptr;
    require(services.print_sheets(sourceless).status.error == HostServiceError::invalid_argument,
            "no source is refused");
    HostPrintRequest long_title = request_for(sheets);
    long_title.title.assign(HostServices::maximum_print_title_bytes + 1U, 't');
    require(services.print_sheets(long_title).status.error == HostServiceError::too_large, "a long title is refused");
    HostPrintRequest bad_title = request_for(sheets);
    bad_title.title = "\xc3(";
    require(services.print_sheets(bad_title).status.error == HostServiceError::invalid_utf8,
            "a title that is not UTF-8 is refused");
    require(services.jobs.empty(), "still nothing reached the facility");
    require(services.show_page_setup().status.error == HostServiceError::unsupported,
            "without print_dialog the host has no page setup of its own");
    const HostPrintersResult listed = services.list_printers();
    require(listed.status.accepted() && listed.printers.size() == 1U && listed.printers.front() == "office",
            "only printer names a job could use are listed");

    HostPrintSettings chosen{};
    chosen.printer = "office";
    chosen.copies = 3U;
    chosen.paper.width_mm = 215.9;
    chosen.paper.height_mm = 279.4;
    chosen.paper.margin_mm = 0.0;
    HostPrintRequest good = request_for(sheets);
    good.settings = chosen;
    const HostPrintResult printed = services.print_sheets(good);
    require(printed.status.accepted() && printed.completed && services.jobs.size() == 1U &&
                services.jobs.front().copies == 3U && sheets.rendered == 2U,
            "a well-formed request reaches the facility, every sheet rendered");
    require(services.print_settings().printer == "office" && services.print_settings().copies == 3U,
            "the settings a job printed with are kept");
    HostPrintSettings refused_setup{};
    refused_setup.copies = 0U;
    require(!services.remember_print_settings(refused_setup) && services.print_settings().copies == 3U,
            "page setup keeps nothing malformed");

}

std::size_t count_of(std::string_view text, std::string_view needle) {
    std::size_t count = 0U;
    std::size_t at = text.find(needle);
    while (at != std::string_view::npos) {
        ++count;
        at = text.find(needle, at + needle.size());
    }
    return count;
}

// The class: for every image and paper shape the program is DSC-shaped,
// one page a sheet, exactly the image's hex data on lines a printer
// accepts, composited onto white.
void postscript_shapes() {
    const std::uint32_t sizes[][2] = {{1U, 1U}, {3U, 2U}, {37U, 5U}, {100U, 1U}, {1U, 64U}, {13U, 13U}};
    HostPrintPaper a4{};
    HostPrintPaper landscape{};
    landscape.width_mm = 297.0;
    landscape.height_mm = 210.0;
    HostPrintPaper tiny{};
    tiny.width_mm = 25.0;
    tiny.height_mm = 30.0;
    tiny.margin_mm = 12.0;
    const HostPrintPaper papers[] = {a4, landscape, tiny};
    for (const HostPrintPaper& paper : papers) {
        std::string prologue;
        print_postscript_prologue("Title \x01 with (parens)\n", paper, 6U, prologue);
        require(prologue.rfind("%!PS-Adobe-3.0\n", 0U) == 0U, "the program starts with its DSC header");
        require(prologue.find("%%Pages: 6\n") != std::string::npos, "the page count is declared");
        require(count_of(prologue, "\n%%") >= 5U && prologue.find("\x01") == std::string::npos &&
                    count_of(prologue, "%%Title: ") == 1U && prologue.find("\n\n") == std::string::npos,
                "the title is one printable DSC line");
        std::size_t number = 0U;
        for (const std::uint32_t* const size : sizes) {
            ++number;
            const std::uint32_t width = size[0];
            const std::uint32_t height = size[1];
            HostImage image{};
            image.width = width;
            image.height = height;
            // Padded rows: the writer reads row_bytes, not width * 4.
            image.row_bytes = static_cast<std::uint64_t>(width) * 4U + 8U;
            image.pixels.assign(static_cast<std::size_t>(image.row_bytes) * height, std::byte{0U});
            // The first pixel opaque red, the rest transparent.
            image.pixels[2U] = std::byte{255U};
            image.pixels[3U] = std::byte{255U};
            std::string sheet;
            print_postscript_sheet(number, image.view(), paper, sheet);
            const std::string page_line = "%%Page: " + std::to_string(number) + " " + std::to_string(number) + "\n";
            require(sheet.rfind(page_line, 0U) == 0U, "each sheet is one numbered page");
            require(sheet.size() > 20U && sheet.substr(sheet.size() - 19U) == ">\ngrestore\nshowpage\n",
                    "each sheet ends its image and shows its page");
            const std::size_t data = sheet.find("colorimage\n") + 11U;
            const std::size_t end = sheet.find('>', data);
            std::size_t digits = 0U;
            std::size_t line = 0U;
            bool short_lines = true;
            for (std::size_t at = data; at < end; ++at) {
                const char character = sheet[at];
                if (character == '\n') {
                    line = 0U;
                    continue;
                }
                ++line;
                short_lines = short_lines && line <= 72U;
                const bool hex = (character >= '0' && character <= '9') || (character >= 'a' && character <= 'f');
                require(hex, "the image data is hex digits only");
                ++digits;
            }
            require(digits == static_cast<std::size_t>(width) * height * 6U, "the data is the image, three bytes a pixel");
            require(short_lines, "no data line is longer than 72 digits");
            require(sheet.compare(data, 6U, "ff0000") == 0, "an opaque pixel keeps its colour");
            if (width * height > 1U) {
                require(sheet.compare(data + 6U, 6U, "ffffff") == 0, "a transparent pixel is the white paper");
            }
        }
        std::string trailer;
        print_postscript_trailer(trailer);
        require(trailer == "%%Trailer\n%%EOF\n", "the program ends with its trailer");
    }
    HostImage empty{};
    std::string nothing = "kept";
    print_postscript_sheet(1U, empty.view(), a4, nothing);
    require(nothing.empty(), "an empty image writes no page");
}

std::shared_ptr<Button> button_in(const Control& panel, std::string_view suffix) {
    for (const Control::Ptr& child : panel.children()) {
        const std::string_view id = (*child).stable_id().value();
        if (id.size() >= suffix.size() && id.substr(id.size() - suffix.size()) == suffix) {
            return std::dynamic_pointer_cast<Button>(child);
        }
    }
    return {};
}

std::shared_ptr<NumericUpDown> number_in(const Control& panel, std::string_view suffix) {
    for (const Control::Ptr& child : panel.children()) {
        const std::string_view id = (*child).stable_id().value();
        if (id.size() >= suffix.size() && id.substr(id.size() - suffix.size()) == suffix) {
            return std::dynamic_pointer_cast<NumericUpDown>(child);
        }
    }
    return {};
}

struct Outcomes final : public Component {
    std::vector<PrintDialogResult> results{};
    void on_closed(const PrintDialogResult& result) { results.push_back(result); }
};

// Where the host asks its own questions: the job goes straight to it.
void dialog_over_headless_host() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("print-test.root"));
    Window window(root, Size{640.0, 480.0});
    window.perform_layout();
    require(!PrintDialog::available(*root), "a window without a host does not print");
    host::HeadlessHost host(window);
    require(host.dispatch(HostAttachEvent{{640.0, 480.0}, 1.0}, 1000U).accepted(), "the host attaches");
    require(PrintDialog::available(*root), "the headless host prints");
    const std::shared_ptr<PrintDialog> dialog = std::make_shared<PrintDialog>(StableId("print-test.dialog"));
    Outcomes outcomes{};
    on((*dialog).closed(), outcomes, &Outcomes::on_closed);
    const std::shared_ptr<FlatSheets> sheets = std::make_shared<FlatSheets>(3U, true);
    require((*dialog).print(root, "Three", Size{200.0, 100.0}, sheets), "the job starts");
    require(!(*dialog).is_open(), "no panel where the host has its own dialog");
    const std::vector<host::HeadlessHostServices::PrintedJob>& jobs = host.headless_services().printed_jobs();
    require(jobs.size() == 1U && jobs.front().title == "Three" && jobs.front().sheets.size() == 3U,
            "every sheet reaches the facility");
    require(outcomes.results.size() == 1U && outcomes.results.front().outcome == PrintDialogOutcome::accepted,
            "closed reports the job handed over");
    host.headless_services().cancel_next_print();
    require((*dialog).print(root, "Cancelled", Size{200.0, 100.0}, sheets), "a second job starts");
    require(jobs.size() == 1U && outcomes.results.size() == 2U &&
                outcomes.results.back().outcome == PrintDialogOutcome::cancelled,
            "a cancelled dialog prints nothing and says so");
    require((*dialog).page_setup(root) && host.headless_services().page_setups() == 1U &&
                outcomes.results.back().page_setup,
            "page setup is the host's");
    require(!(*dialog).print(root, "Null", Size{200.0, 100.0}, nullptr), "no source starts nothing");
}

// Where the host asks nothing: GUI.Forms' panel asks, then the job prints
// with its answers, which are kept.
void dialog_with_settings_panel() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("print-panel.root"));
    Window window(root, Size{800.0, 600.0});
    LpServices services{};
    HostSession session(window, lp_capabilities(), &services);
    window.perform_layout();
    const std::shared_ptr<PrintDialog> dialog = std::make_shared<PrintDialog>(StableId("print-panel.dialog"));
    Outcomes outcomes{};
    on((*dialog).closed(), outcomes, &Outcomes::on_closed);
    const std::shared_ptr<FlatSheets> sheets = std::make_shared<FlatSheets>(2U, false);
    require((*dialog).print(root, "Panel job", Size{300.0, 200.0}, sheets), "the panel opens");
    require((*dialog).is_open() && (*dialog).settings_panel() != nullptr, "the panel is shown");
    require(!(*dialog).print(root, "Again", Size{300.0, 200.0}, sheets), "one job at a time");
    window.perform_layout();
    const Control& panel = *(*dialog).settings_panel();
    const std::shared_ptr<NumericUpDown> margin = number_in(panel, ".margin");
    const std::shared_ptr<NumericUpDown> copies = number_in(panel, ".copies");
    const std::shared_ptr<Button> ok = button_in(panel, ".ok");
    const std::shared_ptr<Button> letter = button_in(panel, ".letter");
    const std::shared_ptr<Button> swap = button_in(panel, ".swap");
    require(margin && copies && ok && letter && swap, "the panel has its fields and buttons");
    static_cast<void>((*letter).perform_click());
    static_cast<void>((*swap).perform_click());
    (*margin).value = 200.0;
    static_cast<void>((*ok).perform_click());
    require((*dialog).is_open() && services.jobs.empty(), "margins that leave no room keep the panel open");
    (*margin).value = 10.0;
    (*copies).value = 2.0;
    static_cast<void>((*ok).perform_click());
    require(!(*dialog).is_open() && services.jobs.size() == 1U, "OK prints");
    const HostPrintSettings& printed = services.jobs.front();
    require(printed.copies == 2U && std::abs(printed.paper.width_mm - 279.4) < 0.01 &&
                std::abs(printed.paper.height_mm - 215.9) < 0.01 && printed.paper.margin_mm == 10.0 &&
                printed.printer.empty(),
            "the job prints with the panel's answers: Letter, swapped, the default printer");
    require(outcomes.results.size() == 1U && outcomes.results.front().outcome == PrintDialogOutcome::accepted,
            "closed reports the job");
    require(services.print_settings().copies == 2U, "the answers are kept for the next job");
    require((*dialog).page_setup(root) && (*dialog).is_open(), "page setup opens the panel");
    (*dialog).close();
    require(!(*dialog).is_open() && outcomes.results.size() == 2U &&
                outcomes.results.back().outcome == PrintDialogOutcome::cancelled && outcomes.results.back().page_setup,
            "closing cancels");
}

} // namespace

int main() {
    request_contract();
    postscript_shapes();
    dialog_over_headless_host();
    dialog_with_settings_panel();
    std::cout << "printing tests passed\n";
    return 0;
}
