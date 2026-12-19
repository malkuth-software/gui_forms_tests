// The bit-flip battery (roadmap LTS section 3; the state hunt's run 7 method,
// "Bit flips: can one flipped bit leave a state that lasts?", carried into the
// suite and onto the sanitize build). Two modes, each sharded so every test
// stays inside the one-minute budget:
//
//   live       For every registry type the loader can make and every
//              writable property of its table: host the control, read the
//              property, flip one bit of the value it holds (chosen bits of
//              each value kind: sign, exponent and mantissa of a number, low,
//              middle and top bits of an integer or enumerator, the lead and
//              trail bytes of text, each geometry field, a font's size,
//              weight, spacing and family, an image identity), write it back
//              through the table, then lay out, paint (the null painter and
//              an offscreen raster capture), hit test and drive input, then
//              write the original value back and settle. A control case per
//              property writes the value it holds instead of a flipped one.
//              Pass: sane, or an immediate fail_fast in the write at a
//              declared site (cmake/bit_flip_runner.cmake checks the site).
//              Failure: undefined behaviour (ASan, UBSan), an exception out
//              of layout, paint, hit test or input, a reread that violates
//              its descriptor, a case over the time bound (the watchdog ends
//              the process naming it) or over the memory bound. Reported,
//              not failed: what persists after the original value is written
//              back (Mythos's "persists" classes: the property itself not
//              restored, or another property changed against the type's
//              reference run, net of the control case).
//   documents  Every single-bit flip, and a truncation every 64 bytes, of
//              small seed documents of each serialised kind, each loaded
//              through its public door and, when it loads, hosted and driven
//              as above:
//                form     a form document (load_form_document_window);
//                theme    a theme sheet in a package whose manifest names its
//                         digest (recomputed after the flip, so the compiler
//                         is reached, not the digest check), selected on a
//                         window of several controls;
//                pack     the same package's manifest flipped, sheet intact;
//                control  a composite control document
//                         (load_composite_definition), instantiated;
//                image    a PNG (an offscreen capture encoded at start-up),
//                         its chunk CRCs rewritten after a flip outside them,
//                         loaded into the window's resources and shown by a
//                         picture box, then removed while shown (an expired
//                         reference).
//
// Common options: --shard K/N, --progress FILE (written "<case> <phase>"
// before each phase), --start N, --limit N, --count (print the case count
// and stop), --digest FILE (append per case `<case>` TAB its label, the
// writes or loads kept, and what it reported or failed, and `<case>/frame`
// TAB the digest of its last raster capture, for the optimisation
// divergence job; property_range::DigestFile). Environment:
// GUI_FORMS_BIT_FLIP_CASE_SECONDS (time bound per case, default 10),
// GUI_FORMS_BIT_FLIP_CASE_MEGABYTES (growth of the resident peak allowed in
// one case, default 1024), GUI_FORMS_BIT_FLIP_TRACE (name each case on
// stderr before it runs).

#include "property_range_driving.hpp"

#include "src/core/theme_language/package/theme_manifest.hpp"
#include "gui_forms/binding/property_type/property_type.hpp"
#include "gui_forms/capture/offscreen_raster/offscreen_raster.hpp"
#include "gui_forms/composites/composite_control/composite_control.hpp"
#include "gui_forms/controls/button.hpp"
#include "gui_forms/controls/check_box.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/list_box.hpp"
#include "gui_forms/controls/picture_box.hpp"
#include "gui_forms/controls/text_box.hpp"
#include "gui_forms/controls/track_bar.hpp"
#include "gui_forms/forms/form_documents/form_documents.hpp"
#include "gui_forms/resources/application_resources/application_resources.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/theme/stock_anatomies/stock_anatomies.hpp"
#include "gui_forms/theme/theme_compiler/theme_compiler.hpp"

#if defined(GUI_FORMS_BIT_FLIP_RASTER)
#include "support/test_paths.hpp"
#endif

#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#if !defined(_WIN32)
#include <sys/resource.h>
#endif

namespace {

using namespace gui_forms;

// ---- the case's progress, time bound and memory bound ----------------------

enum class Phase : std::uint8_t {
    create,
    prepare,
    write,
    load,
    layout,
    paint,
    hit,
    input,
    capture,
    restore,
    settle,
    reread,
    teardown,
};

[[nodiscard]] const char* phase_name(Phase phase) noexcept {
    constexpr std::array<const char*, 13> names{"create", "prepare", "write",   "load",   "layout", "paint",   "hit",
                                                "input",  "capture", "restore", "settle", "reread", "teardown"};
    const char* name = names[static_cast<std::size_t>(phase)];
    return name;
}

// "<case> <phase>" rewritten in place before each phase, unbuffered, so it
// survives an abort (property_range_tests.cpp's Progress, without its
// descriptor check).
class Progress final {
public:
    explicit Progress(const std::string& path) {
        if (path.empty()) return;
        file_ = std::fopen(path.c_str(), "w");
        if (file_ != nullptr) static_cast<void>(std::setvbuf(file_, nullptr, _IONBF, 0U));
    }
    Progress(const Progress&) = delete;
    Progress& operator=(const Progress&) = delete;
    ~Progress() {
        if (file_ != nullptr) static_cast<void>(std::fclose(file_));
    }

    void mark(std::uint64_t index, Phase phase) {
        if (file_ == nullptr) return;
        static_cast<void>(std::fseek(file_, 0L, SEEK_SET));
        static_cast<void>(std::fprintf(file_, "%020llu %-8s\n", static_cast<unsigned long long>(index),
                                       phase_name(phase)));
    }

private:
    std::FILE* file_{};
};

[[nodiscard]] std::uint64_t environment_number(const char* name, std::uint64_t fallback) {
    const char* written = std::getenv(name);
    if (written == nullptr || *written == '\0') return fallback;
    const std::optional<std::uint64_t> number = as_type(BindingValue{std::string(written)}, types::uint64);
    const std::uint64_t read = number.value_or(fallback);
    return read;
}

// Ends the process, naming the case, when one case outruns the time bound:
// a hang or unbounded work is a failure, and the process cannot unwind out
// of it. The case's label is copied under the lock; the watchdog thread
// only reads it there.
class Watchdog final {
public:
    explicit Watchdog(std::uint64_t seconds) : limit_(std::chrono::seconds(seconds)) {
        thread_ = std::thread(&Watchdog::watch, this);
    }
    Watchdog(const Watchdog&) = delete;
    Watchdog& operator=(const Watchdog&) = delete;
    ~Watchdog() {
        stop_.store(true);
        thread_.join();
    }

    void begin(const std::string& label) {
        const std::lock_guard<std::mutex> hold(lock_);
        label_ = label;
        started_ = std::chrono::steady_clock::now();
        running_ = true;
    }

    void end() {
        const std::lock_guard<std::mutex> hold(lock_);
        running_ = false;
    }

private:
    void watch() {
        while (!stop_.load()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            const std::lock_guard<std::mutex> hold(lock_);
            if (!running_) continue;
            if (std::chrono::steady_clock::now() - started_ < limit_) continue;
            std::fprintf(stderr, "bit-flip: time bound: case %s ran past %lld s (unbounded time or a hang)\n",
                         label_.c_str(), static_cast<long long>(limit_.count()));
            std::fflush(stderr);
            std::_Exit(124);
        }
    }

    std::chrono::seconds limit_;
    std::mutex lock_;
    std::string label_;
    std::chrono::steady_clock::time_point started_{};
    bool running_{};
    std::atomic<bool> stop_{false};
    std::thread thread_;
};

// The process's resident peak in bytes (0 where not known).
[[nodiscard]] std::uint64_t resident_peak() noexcept {
#if !defined(_WIN32)
    struct rusage usage{};
    if (::getrusage(RUSAGE_SELF, &usage) != 0) return 0U;
#if defined(__APPLE__)
    const std::uint64_t bytes = static_cast<std::uint64_t>(usage.ru_maxrss);
#else
    const std::uint64_t bytes = static_cast<std::uint64_t>(usage.ru_maxrss) * 1024U;
#endif
    return bytes;
#else
    return 0U;
#endif
}

struct Options final {
    std::string progress_path;
    std::uint64_t start{};
    std::uint64_t limit{UINT64_MAX};
    std::uint64_t shard{};
    std::uint64_t shard_count{1U};
    bool count_only{};
    std::string kind;
    std::string digest_path;
};

// ---- the shared drive -------------------------------------------------------

// One offscreen raster for the process: the capture phase paints through
// it (the real raster paths, where the null painter draws nothing).
// Without gui_forms_skia (GUI_FORMS_BIT_FLIP_RASTER unset) there is none,
// and only the null painter paints.
class Raster final {
public:
    Raster() {
#if defined(GUI_FORMS_BIT_FLIP_RASTER)
        OffscreenRasterOptions options{};
        options.font_directory = GUI_FORMS_TEST_FONT_DIR;
        OffscreenRasterCreateResult made = OffscreenRaster::create(options);
        if (made.succeeded()) raster_ = made.take_raster();
        else std::cerr << "bit-flip: no offscreen raster (" << made.detail() << "); captures skipped\n";
#endif
    }

    [[nodiscard]] OffscreenRaster* get() const noexcept { return raster_.get(); }

private:
    std::unique_ptr<OffscreenRaster> raster_;
};

// A raster capture of the whole window; none without a raster.
[[nodiscard]] std::optional<WindowCapture> capture_with(OffscreenRaster* raster, Window& window) {
#if defined(GUI_FORMS_BIT_FLIP_RASTER)
    if (raster == nullptr) return std::nullopt;
    window.perform_layout();
    OffscreenAttachment attached(*raster, window);
    std::optional<WindowCapture> picture = attached.capture_window(OffscreenCaptureOptions{});
    return picture;
#else
    static_cast<void>(raster);
    static_cast<void>(window);
    return std::nullopt;
#endif
}

class Battery {
public:
    explicit Battery(Options options)
        : options_(std::move(options)), progress_(options_.progress_path),
          watchdog_(environment_number("GUI_FORMS_BIT_FLIP_CASE_SECONDS", 10U)),
          memory_bound_(environment_number("GUI_FORMS_BIT_FLIP_CASE_MEGABYTES", 1024U) * 1024U * 1024U),
          digest_(options_.digest_path) {
        if (!options_.digest_path.empty() && !digest_.open()) {
            failures_.push_back("the digest file " + options_.digest_path + " could not be opened");
        }
    }
    Battery(const Battery&) = delete;
    Battery& operator=(const Battery&) = delete;
    virtual ~Battery() = default;

protected:
    // Whether case `index` (counted in every shard) runs here; counts it.
    [[nodiscard]] bool take_case(std::uint64_t index, bool mine) {
        ++counted_;
        if (!mine || index < options_.start || ran_ >= options_.limit || options_.count_only) return false;
        ++ran_;
        return true;
    }

    void begin_case(std::uint64_t index, std::string label) {
        index_ = index;
        label_ = std::to_string(index) + " " + std::move(label);
        // GUI_FORMS_BIT_FLIP_TRACE names each case on stderr before it runs,
        // so a sweep that resumes past crashes can name the case a report
        // belongs to.
        static const bool trace = std::getenv("GUI_FORMS_BIT_FLIP_TRACE") != nullptr;
        if (trace) std::fprintf(stderr, "bit-flip case: %s\n", label_.c_str());
        at_start_ = Counts{accepted_, refused_, failures_.size(), outside_range_.size(), persists_.size(),
                           narrower_.size()};
        last_capture_.reset();
        peak_at_start_ = resident_peak();
        watchdog_.begin(label_);
    }

    void end_case() {
        watchdog_.end();
        const std::uint64_t peak = resident_peak();
        if (peak > peak_at_start_ && peak - peak_at_start_ > memory_bound_) {
            fail("memory bound: the resident peak grew by " + std::to_string((peak - peak_at_start_) >> 20U) +
                 " MiB in one case");
        }
        if (digest_.open()) write_digest();
    }

    // The --digest lines of the case that just ended (the header comment):
    // what it kept, reported and failed since begin_case, and its frame.
    void write_digest() {
        std::string value = label_ + " | kept " + std::to_string(accepted_ - at_start_.accepted) + " refused " +
                            std::to_string(refused_ - at_start_.refused);
        append_lines(value, " | outside", outside_range_, at_start_.outside);
        append_lines(value, " | persists", persists_, at_start_.persists);
        append_lines(value, " | narrower", narrower_, at_start_.narrower);
        append_lines(value, " | failures", failures_, at_start_.failures);
        const std::string key = std::to_string(index_);
        digest_.line(key, value);
        std::string frame = "none";
        if (last_capture_) {
            const WindowCapture& picture = *last_capture_;
            frame = std::to_string(picture.pixel_width) + "x" + std::to_string(picture.pixel_height) + " " +
                    property_range::bytes_digest(std::span<const std::byte>(picture.bgra.data(), picture.bgra.size()));
        }
        digest_.line(key + "/frame", frame);
    }

    static void append_lines(std::string& into, std::string_view heading, const std::vector<std::string>& lines,
                             std::size_t from) {
        into += heading;
        for (std::size_t at = from; at < lines.size(); ++at) into += " ; " + lines[at];
    }

    void mark(Phase phase) {
        progress_.mark(index_, phase);
        phase_ = phase;
    }

    void fail(std::string_view what) {
        failures_.push_back(label_ + " (" + phase_name(phase_) + "): " + std::string(what));
    }

    void report(std::vector<std::string>& into, std::string line) { into.push_back(label_ + ": " + std::move(line)); }

    // Layout, paint, hit test, input and a raster capture of a hosted
    // control. An exception out of any of them is a failure.
    void drive(Window& window) {
        try {
            mark(Phase::layout);
            window.perform_layout();
            mark(Phase::paint);
            property_range::NullPainter painter;
            static_cast<void>(window.paint(
                painter, Rect{0.0, 0.0, property_range::window_size.width, property_range::window_size.height}));
            mark(Phase::hit);
            property_range::hit_everywhere(window);
            mark(Phase::input);
            property_range::drive_input(window);
            capture(window);
        } catch (const std::exception& error) {
            fail(error.what());
        }
    }

    void capture(Window& window) {
        if (raster_.get() == nullptr) return;
        mark(Phase::capture);
        last_capture_ = capture_with(raster_.get(), window);
    }

    void settle(Window& window) {
        try {
            mark(Phase::settle);
            property_range::layout_and_paint(window);
        } catch (const std::exception& error) {
            fail(error.what());
        }
    }

    void reread(const Component& owner, std::string_view type_name) {
        mark(Phase::reread);
        property_range::RereadFindings found;
        property_range::reread_all(owner, type_name, found);
        for (const std::string& violation : found.violations) fail(violation);
        for (std::string& outside : found.outside_range) report(outside_range_, std::move(outside));
    }

    int finish(std::string_view mode) {
        std::cout << "bit-flip " << mode << ": " << ran_ << " cases from " << options_.start << " (" << counted_
                  << " counted), shard " << options_.shard << " of " << options_.shard_count << ", " << accepted_
                  << " writes or loads kept, " << refused_ << " refused\n";
        print_list("values kept outside their declared range (reported)", outside_range_);
        print_list("persists after the original value was written back (reported)", persists_);
        print_list("narrower than declared: finite values the write refused (reported)", narrower_);
        if (failures_.empty()) {
            std::cout << "bit-flip " << mode << " passed\n";
            return EXIT_SUCCESS;
        }
        for (const std::string& failure : failures_) std::cerr << "bit-flip failure: " << failure << '\n';
        std::cerr << "bit-flip " << mode << ": " << failures_.size() << " failure(s)\n";
        return EXIT_FAILURE;
    }

    static void print_list(std::string_view heading, const std::vector<std::string>& lines) {
        std::cout << heading << ": " << lines.size() << '\n';
        for (const std::string& line : lines) std::cout << "  " << line << '\n';
    }

    Options options_;
    Raster raster_;
    std::optional<WindowCapture> last_capture_;
    std::vector<std::string> failures_;
    std::vector<std::string> outside_range_;
    std::vector<std::string> persists_;
    std::vector<std::string> narrower_;
    std::uint64_t counted_{};
    std::uint64_t ran_{};
    std::uint64_t accepted_{};
    std::uint64_t refused_{};

private:
    // What the counters held when the case began.
    struct Counts final {
        std::uint64_t accepted{};
        std::uint64_t refused{};
        std::size_t failures{};
        std::size_t outside{};
        std::size_t persists{};
        std::size_t narrower{};
    };

    Progress progress_;
    Watchdog watchdog_;
    std::uint64_t memory_bound_{};
    property_range::DigestFile digest_;
    Counts at_start_{};
    std::uint64_t peak_at_start_{};
    std::uint64_t index_{};
    std::string label_;
    Phase phase_{Phase::create};
};

// ---- live: one flipped bit in a property's value ----------------------------

[[nodiscard]] double flip_double(double value, unsigned bit) noexcept {
    const std::uint64_t bits = std::bit_cast<std::uint64_t>(value) ^ (std::uint64_t{1} << bit);
    const double flipped = std::bit_cast<double>(bits);
    return flipped;
}

[[nodiscard]] std::string flip_text(std::string text, std::size_t at, unsigned bit) {
    if (text.empty()) return std::string("\x80");
    const std::size_t place = at >= text.size() ? text.size() - 1U : at;
    text[place] = static_cast<char>(static_cast<unsigned char>(text[place]) ^ (1U << bit));
    return text;
}

// One flip of a value: what it does, and the value made from `held`.
struct Flip final {
    std::string name;
    BindingValue value;
};

constexpr std::array<unsigned, 5> number_bits{63U, 62U, 52U, 51U, 0U};
constexpr std::array<unsigned, 7> integer_bits{0U, 1U, 7U, 31U, 32U, 62U, 63U};
constexpr std::array<unsigned, 7> enumerator_bits{0U, 1U, 2U, 3U, 7U, 31U, 63U};

void add_flip(std::vector<Flip>& flips, std::string name, BindingValue value) {
    flips.push_back(Flip{std::move(name), std::move(value)});
}

// The flips of `held` (a value the property read). `few` keeps the two
// that reach furthest (a shared Control property seen on an earlier type).
[[nodiscard]] std::vector<Flip> flips_of(const BindingValue& held, std::string_view property, bool few) {
    std::vector<Flip> flips;
    if (const double* number = std::get_if<double>(&held)) {
        for (const unsigned bit : number_bits) add_flip(flips, "bit " + std::to_string(bit), BindingValue{flip_double(*number, bit)});
    } else if (const std::int64_t* whole = std::get_if<std::int64_t>(&held)) {
        for (const unsigned bit : integer_bits) {
            const std::int64_t flipped = static_cast<std::int64_t>(static_cast<std::uint64_t>(*whole) ^ (std::uint64_t{1} << bit));
            add_flip(flips, "bit " + std::to_string(bit), BindingValue{flipped});
        }
    } else if (const std::uint64_t* count = std::get_if<std::uint64_t>(&held)) {
        for (const unsigned bit : integer_bits) add_flip(flips, "bit " + std::to_string(bit), BindingValue{*count ^ (std::uint64_t{1} << bit)});
    } else if (const PropertyEnumValue* choice = std::get_if<PropertyEnumValue>(&held)) {
        for (const unsigned bit : enumerator_bits) {
            const std::int64_t flipped = static_cast<std::int64_t>(static_cast<std::uint64_t>((*choice).value) ^ (std::uint64_t{1} << bit));
            add_flip(flips, "enumerator bit " + std::to_string(bit), BindingValue{flipped});
        }
    } else if (const bool* flag = std::get_if<bool>(&held)) {
        add_flip(flips, "negated", BindingValue{!*flag});
    } else if (const std::string* text = std::get_if<std::string>(&held)) {
        add_flip(flips, "lead byte bit 7", BindingValue{flip_text(*text, 0U, 7U)});
        add_flip(flips, "last byte bit 6", BindingValue{flip_text(*text, (*text).empty() ? 0U : (*text).size() - 1U, 6U)});
        add_flip(flips, "middle byte bit 0", BindingValue{flip_text(*text, (*text).size() / 2U, 0U)});
        const bool reference = property.find("target") != std::string_view::npos ||
                               property.find("control") != std::string_view::npos ||
                               property.find("button") != std::string_view::npos ||
                               property.ends_with("_id") || property.ends_with("_for");
        if (reference) add_flip(flips, "expired control reference", BindingValue{std::string("flip.gone")});
    } else if (const Point* point = std::get_if<Point>(&held)) {
        add_flip(flips, "x bit 62", BindingValue{Point{flip_double((*point).x, 62U), (*point).y}});
        add_flip(flips, "y bit 63", BindingValue{Point{(*point).x, flip_double((*point).y, 63U)}});
        add_flip(flips, "x bit 52", BindingValue{Point{flip_double((*point).x, 52U), (*point).y}});
    } else if (const Size* size = std::get_if<Size>(&held)) {
        add_flip(flips, "width bit 63", BindingValue{Size{flip_double((*size).width, 63U), (*size).height}});
        add_flip(flips, "height bit 62", BindingValue{Size{(*size).width, flip_double((*size).height, 62U)}});
        add_flip(flips, "width bit 52", BindingValue{Size{flip_double((*size).width, 52U), (*size).height}});
    } else if (const Rect* rect = std::get_if<Rect>(&held)) {
        add_flip(flips, "x bit 62", BindingValue{Rect{flip_double((*rect).x, 62U), (*rect).y, (*rect).width, (*rect).height}});
        add_flip(flips, "width bit 63", BindingValue{Rect{(*rect).x, (*rect).y, flip_double((*rect).width, 63U), (*rect).height}});
        add_flip(flips, "height bit 62", BindingValue{Rect{(*rect).x, (*rect).y, (*rect).width, flip_double((*rect).height, 62U)}});
    } else if (const Insets* insets = std::get_if<Insets>(&held)) {
        Insets left = *insets;
        left.left = flip_double(left.left, 63U);
        add_flip(flips, "left bit 63", BindingValue{left});
        Insets top = *insets;
        top.top = flip_double(top.top, 62U);
        add_flip(flips, "top bit 62", BindingValue{top});
        Insets right = *insets;
        right.right = flip_double(right.right, 52U);
        add_flip(flips, "right bit 52", BindingValue{right});
    } else if (const Color* color = std::get_if<Color>(&held)) {
        Color alpha = *color;
        alpha.alpha = static_cast<std::uint8_t>(alpha.alpha ^ 0x80U);
        add_flip(flips, "alpha bit 7", BindingValue{alpha});
        Color red = *color;
        red.red = static_cast<std::uint8_t>(red.red ^ 0x01U);
        add_flip(flips, "red bit 0", BindingValue{red});
    } else if (const FontSpec* font = std::get_if<FontSpec>(&held)) {
        FontSpec negative = *font;
        negative.size = flip_double(negative.size, 63U);
        add_flip(flips, "size bit 63", BindingValue{negative});
        FontSpec huge = *font;
        huge.size = flip_double(huge.size, 62U);
        add_flip(flips, "size bit 62", BindingValue{huge});
        FontSpec weight = *font;
        weight.weight = static_cast<std::uint16_t>(weight.weight ^ 0x8000U);
        add_flip(flips, "weight bit 15", BindingValue{weight});
        FontSpec spacing = *font;
        spacing.letter_spacing = flip_double(spacing.letter_spacing, 62U);
        add_flip(flips, "letter spacing bit 62", BindingValue{spacing});
        FontSpec family = *font;
        family.family.value = static_cast<std::uint16_t>(family.family.value ^ 0x8000U);
        add_flip(flips, "family bit 15 (no such family)", BindingValue{family});
    } else if (const ImageId* image = std::get_if<ImageId>(&held)) {
        add_flip(flips, "bit 0", BindingValue{ImageId{(*image).value ^ 1U}});
        add_flip(flips, "bit 32", BindingValue{ImageId{(*image).value ^ (std::uint64_t{1} << 32U)}});
        add_flip(flips, "bit 63", BindingValue{ImageId{(*image).value ^ (std::uint64_t{1} << 63U)}});
    }
    if (few && flips.size() > 2U) {
        // The sign and the top exponent bit (numbers, geometry), or the
        // first two of the kind's list.
        flips.resize(2U);
    }
    return flips;
}

// Every readable property as written text, by name.
using Snapshot = std::map<std::string, std::string>;

[[nodiscard]] Snapshot snapshot_of(const Component& owner) {
    Snapshot taken;
    for (const PropertyEntry& entry : owner.property_table()) {
        if (entry.read == nullptr) continue;
        try {
            const std::optional<BindingValue> value = read_property_entry(owner, entry);
            taken[std::string(entry.name)] = value ? binding_value_to_string(*value) : std::string("<none>");
        } catch (const std::exception& error) {
            taken[std::string(entry.name)] = std::string("<read throws: ") + error.what() + ">";
        }
    }
    return taken;
}

// The names whose text differs between two snapshots.
[[nodiscard]] std::set<std::string> differences(const Snapshot& first, const Snapshot& second) {
    std::set<std::string> differ;
    for (const std::pair<const std::string, std::string>& item : first) {
        const Snapshot::const_iterator other = second.find(item.first);
        if (other == second.end() || (*other).second != item.second) differ.insert(item.first);
    }
    for (const std::pair<const std::string, std::string>& item : second) {
        if (first.find(item.first) == first.end()) differ.insert(item.first);
    }
    return differ;
}

[[nodiscard]] bool declared_bounds_known(const PropertyDescriptor& descriptor) {
    const bool known = descriptor.range.bounds() != nullptr;
    return known;
}

[[nodiscard]] bool finite_number(const BindingValue& value) {
    if (const double* number = std::get_if<double>(&value)) return std::isfinite(*number);
    return std::holds_alternative<std::int64_t>(value) || std::holds_alternative<std::uint64_t>(value);
}

class LiveBattery final : public Battery {
public:
    explicit LiveBattery(Options options) : Battery(std::move(options)) {}

    int run() {
        const std::vector<const form_language::FormSchemaType*> types = property_range::made_types();
        std::set<const PropertyEntry*> seen;
        std::uint64_t next = 0U;
        for (std::size_t type_index = 0U; type_index < types.size(); ++type_index) {
            const form_language::FormSchemaType& type = *types[type_index];
            const bool mine = type_index % options_.shard_count == options_.shard;
            // The flips come from the values a fresh control holds, so a
            // case number names the same case in every run and shard.
            Component::Ptr probe = make(type);
            if (!probe) continue;
            reference_ = {};
            volatile_ = {};
            bool reference_taken = false;
            for (const PropertyEntry* entry : type.property_entries) {
                if (entry == nullptr || (*entry).write == nullptr || (*entry).read == nullptr) continue;
                const PropertyDescriptor& descriptor = (*entry).describe();
                if (!property_range::probed_kind(descriptor.kind)) continue;
                std::optional<BindingValue> held;
                try {
                    held = read_property_entry(*probe, *entry);
                } catch (const std::exception&) {
                    held.reset();
                }
                if (!held) continue;
                const bool few = !seen.insert(entry).second;
                std::vector<Flip> flips = flips_of(*held, (*entry).name, few);
                if (flips.empty()) continue;
                flips.insert(flips.begin(), Flip{"control (the value held)", *held});
                for (const Flip& flip : flips) {
                    const std::uint64_t index = next++;
                    if (!take_case(index, mine)) continue;
                    if (!reference_taken) {
                        take_reference(type);
                        reference_taken = true;
                    }
                    run_case(index, type, *entry, *held, flip);
                }
            }
        }
        return finish("live");
    }

private:
    [[nodiscard]] static Component::Ptr make(const form_language::FormSchemaType& type) {
        try {
            Component::Ptr made = (*type.create)(StableId("flip.target"));
            return made;
        } catch (const std::exception&) {
            return nullptr;
        }
    }

    // The type's reference: the same sequence with no write, twice; what
    // differs between the two is volatile and never compared.
    void take_reference(const form_language::FormSchemaType& type) {
        const std::optional<Snapshot> first = reference_run(type);
        const std::optional<Snapshot> second = reference_run(type);
        if (!first || !second) return;
        reference_ = *first;
        volatile_ = differences(*first, *second);
    }

    [[nodiscard]] std::optional<Snapshot> reference_run(const form_language::FormSchemaType& type) {
        Component::Ptr object = make(type);
        if (!object) return std::nullopt;
        const std::shared_ptr<Control> control = std::dynamic_pointer_cast<Control>(object);
        std::unique_ptr<Window> window = control ? property_range::host(control) : nullptr;
        try {
            if (window) {
                property_range::layout_and_paint(*window);
                (*window).perform_layout();
                property_range::hit_everywhere(*window);
                property_range::drive_input(*window);
                static_cast<void>(capture_with(raster_.get(), *window));
                property_range::layout_and_paint(*window);
            }
        } catch (const std::exception&) {
            return std::nullopt;
        }
        Snapshot taken = snapshot_of(*object);
        return taken;
    }

    void run_case(std::uint64_t index, const form_language::FormSchemaType& type, const PropertyEntry& entry,
                  const BindingValue& held, const Flip& flip) {
        begin_case(index, type.name + "." + std::string(entry.name) + " " + flip.name + " (" +
                              shown(held) + " -> " + shown(flip.value) + ")");
        mark(Phase::create);
        Component::Ptr object = make(type);
        if (!object) {
            end_case();
            return;
        }
        const std::shared_ptr<Control> control = std::dynamic_pointer_cast<Control>(object);
        std::unique_ptr<Window> window;
        if (control) {
            mark(Phase::prepare);
            window = property_range::host(control);
            if (window) {
                try {
                    property_range::layout_and_paint(*window);
                } catch (const std::exception& error) {
                    fail(std::string("the unwritten control: ") + error.what());
                }
            }
        }
        mark(Phase::write);
        bool kept = false;
        try {
            write_property_entry(*object, entry, flip.value);
            kept = true;
            ++accepted_;
        } catch (const std::exception&) {
            ++refused_;
        }
        const PropertyDescriptor& descriptor = entry.describe();
        if (!kept && property_range::numeric_kind(descriptor.kind) && !declared_bounds_known(descriptor) &&
            finite_number(flip.value)) {
            report(narrower_, "a finite value refused while the declared range bounds nothing");
        }
        if (window) drive(*window);
        mark(Phase::restore);
        try {
            write_property_entry(*object, entry, held);
        } catch (const std::exception& error) {
            report(persists_, std::string("writing the held value back is refused: ") + error.what());
        }
        if (window) settle(*window);
        reread(*object, type.name);
        // A refused write must change nothing, so a refused case is compared too.
        if (!reference_.empty()) compare(*object, entry, held, flip.name.starts_with("control"), kept);
        mark(Phase::teardown);
        window.reset();
        object.reset();
        end_case();
    }

    // What persists: the property not back at the value it held, or
    // another property changed against the reference (volatile ones and
    // those this property's control case changed are left out).
    void compare(const Component& owner, const PropertyEntry& entry, const BindingValue& held, bool control_case,
                 bool kept) {
        const Snapshot now = snapshot_of(owner);
        const std::string name(entry.name);
        const std::string expected = binding_value_to_string(held);
        const Snapshot::const_iterator restored = now.find(name);
        if (control_case) {
            control_of_ = &entry;
            control_differences_ = differences(reference_, now);
            return;
        }
        // The control case runs first in the same shard; resumed past it,
        // nothing is known of this property's own noise.
        if (control_of_ != &entry) {
            control_of_ = &entry;
            control_differences_ = {};
        }
        const std::string how = kept ? "" : " (the flipped write was refused)";
        if (restored != now.end() && (*restored).second != expected) {
            report(persists_, name + " reads " + (*restored).second + " after " + expected + " was written back" + how);
        }
        for (const std::string& changed : differences(reference_, now)) {
            if (changed == name || volatile_.count(changed) != 0U || control_differences_.count(changed) != 0U) continue;
            const Snapshot::const_iterator before = reference_.find(changed);
            const Snapshot::const_iterator after = now.find(changed);
            report(persists_, changed + " changed: " + (before == reference_.end() ? "<none>" : (*before).second) +
                                  " -> " + (after == now.end() ? "<none>" : (*after).second) + how);
        }
    }

    [[nodiscard]] static std::string shown(const BindingValue& value) {
        const std::string* text = std::get_if<std::string>(&value);
        if (text != nullptr && (*text).size() > 24U) return "<text of " + std::to_string((*text).size()) + " bytes>";
        std::string written = binding_value_to_string(value);
        if (written.size() > 64U) written = written.substr(0U, 64U) + "...";
        return written;
    }

    Snapshot reference_;
    std::set<std::string> volatile_;
    const PropertyEntry* control_of_{};
    std::set<std::string> control_differences_;
};

// ---- documents: one flipped bit in a serialised input -----------------------

constexpr std::string_view form_seed =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<form xmlns=\"urn:gui-forms:form:1\" id=\"flip\" text=\"Flip\" client-size=\"320 240\" accept-button=\"flip.ok\">\n"
    "  <panel id=\"flip.root\" padding=\"4 4 4 4\">\n"
    "    <label id=\"flip.caption\" text=\"Name &amp; level\" bounds=\"4 4 120 20\"/>\n"
    "    <text-box id=\"flip.name\" text=\"abc\" bounds=\"4 28 120 24\"/>\n"
    "    <numeric-up-down id=\"flip.count\" minimum=\"0\" maximum=\"100\" value=\"5\" bounds=\"4 56 80 24\"/>\n"
    "    <track-bar id=\"flip.level\" minimum=\"-10\" maximum=\"10\" value=\"3\" bounds=\"4 84 160 32\"/>\n"
    "    <check-box id=\"flip.flag\" text=\"On\" checked=\"true\" tab-index=\"2\" bounds=\"4 120 80 20\"/>\n"
    "    <progress-bar id=\"flip.progress\" value=\"40\" bounds=\"4 144 160 16\"/>\n"
    "    <button id=\"flip.ok\" text=\"OK\" bounds=\"200 200 80 28\"/>\n"
    "  </panel>\n"
    "</form>\n";

constexpr std::string_view theme_sheet_seed =
    "* { --dye: env(system-accent, #6641bf); }\n"
    "* { --cap: oklch(from var(--dye) calc(l + 0.07) calc(c * 1.2) h); }\n"
    ":root {\n"
    "  color-scheme: light dark;\n"
    "  ink-on-chrome: oklch(from var(--dye) 0.10 0.01 calc(h + 10)) on oklch(from var(--dye) 0.88 0.04 h);\n"
    "  on-accent-on-accent: text-on(var(--cap)) on var(--cap);\n"
    "  ordinary-line: oklch(from var(--dye) 0.58 0.08 calc(h + 5));\n"
    "}\n"
    "* { font-family: content; font-size: 11px; }\n"
    "button::part(face) {\n"
    "  background: linear-gradient(to bottom, #faf8fc, oklch(from var(--dye) 0.94 0.02 h) 55%, var(--cap));\n"
    "  border: 1px solid role(ordinary-line);\n"
    "  border-radius: 3px;\n"
    "  box-shadow: inset 0 1px 0 #ffffff80;\n"
    "}\n"
    "button::part(face):hover { border-color: role(on-accent-on-accent background); }\n"
    "v-scroll-bar::part(thumb), h-scroll-bar::part(thumb) { border-radius: 4px; background: var(--cap); }\n"
    "tab-control::part(tab):state(selected) { border-radius: 5px 5px 0 0; }\n"
    "@media (prefers-color-scheme: dark) { button::part(face) { box-shadow: none; } }\n";

constexpr std::string_view control_seed =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<control xmlns=\"urn:gui-forms:control:1\" name=\"flip-pair\" version=\"1.0\" base=\"user-control\" "
    "family=\"editor\">\n"
    "  <property name=\"value\" kind=\"number\" default=\"5\" range=\"minimum maximum\" category=\"Behavior\" "
    "affects=\"paint semantics\"/>\n"
    "  <property name=\"minimum\" kind=\"number\" default=\"0\" category=\"Behavior\"/>\n"
    "  <property name=\"maximum\" kind=\"number\" default=\"10\" category=\"Behavior\"/>\n"
    "  <command name=\"step-up\" enabled=\"less(value, maximum)\" run=\"step(value, 1)\" "
    "semantic-action=\"increment\"/>\n"
    "  <part name=\"face\" role=\"face\" shape=\"rounded-rectangle\" corner-radius=\"3\" "
    "box=\"inset(region, 2)\"/>\n"
    "  <part name=\"arrow\" role=\"actuator\" composed-from=\"button\" states=\"hot pressed\" "
    "box=\"inset(region, 1) width(18) align-inline(end)\" hit=\"shape\" activates=\"step-up\"/>\n"
    "  <children>\n"
    "    <label id=\"@caption\" text=\"Level\"/>\n"
    "    <button id=\"@action\" text=\"Go\"/>\n"
    "    <check-box id=\"@flag\" text=\"On\" checked=\"true\"/>\n"
    "  </children>\n"
    "  <focus target=\"child(@action)\" visible-cue=\"part(focus)\"/>\n"
    "  <semantics role=\"numeric-field\" name=\"property(accessible-name)\" value=\"property(value)\" "
    "range=\"minimum maximum\" actions=\"increment(step-up)\"/>\n"
    "  <look>\n"
    "    flip-pair > button { padding: 2px 8px; }\n"
    "  </look>\n"
    "</control>\n";

constexpr std::array<CompositeChildType, 3> control_child_types{
    composite_child_type<Label>("label"),
    composite_child_type<Button>("button"),
    composite_child_type<CheckBox>("check_box"),
};

[[nodiscard]] std::string digest_of(std::string_view bytes) {
    std::string hex = theme_language::package_sha256_hex(theme_language::package_sha256(bytes));
    return hex;
}

[[nodiscard]] std::string manifest_for(std::string_view sheet) {
    std::string manifest = "{\"format\": \"gui-forms-theme/1\", \"name\": \"flip-theme\", \"version\": \"1.0.0\", "
                           "\"engine\": \">=0.3\", \"sheet\": {\"path\": \"theme.theme.css\", \"sha256\": \"" +
                           digest_of(sheet) + "\"}}";
    return manifest;
}

// The CRC-32 of PNG chunks (ISO 3309, the reflected 0xEDB88320 form).
[[nodiscard]] std::uint32_t png_crc(std::string_view bytes) noexcept {
    std::uint32_t crc = 0xFFFFFFFFU;
    for (const char byte : bytes) {
        crc ^= static_cast<unsigned char>(byte);
        for (int step = 0; step < 8; ++step) {
            const std::uint32_t low = crc & 1U;
            crc = (crc >> 1U) ^ (0xEDB88320U * low);
        }
    }
    const std::uint32_t finished = crc ^ 0xFFFFFFFFU;
    return finished;
}

// Whether byte `position` of `png` lies in a chunk's CRC field.
[[nodiscard]] bool is_crc_byte(const std::string& png, std::size_t position) noexcept {
    std::size_t at = 8U;
    while (at + 12U <= png.size()) {
        const std::uint32_t length = (std::uint32_t{static_cast<unsigned char>(png[at])} << 24U) |
                                     (std::uint32_t{static_cast<unsigned char>(png[at + 1U])} << 16U) |
                                     (std::uint32_t{static_cast<unsigned char>(png[at + 2U])} << 8U) |
                                     std::uint32_t{static_cast<unsigned char>(png[at + 3U])};
        if (length > png.size() - at - 12U) return false;
        const std::size_t end = at + 8U + length;
        if (position >= end && position < end + 4U) return true;
        at = end + 4U;
    }
    return false;
}

// Rewrites the CRC of every whole chunk after the signature, so a flipped
// bit reaches the decoder instead of stopping at the chunk check (as the
// theme manifest's digest is recomputed). A flip in a length that runs past
// the end leaves the rest as it is.
void fix_png_crcs(std::string& png) {
    std::size_t at = 8U;
    while (at + 12U <= png.size()) {
        const std::uint32_t length = (std::uint32_t{static_cast<unsigned char>(png[at])} << 24U) |
                                     (std::uint32_t{static_cast<unsigned char>(png[at + 1U])} << 16U) |
                                     (std::uint32_t{static_cast<unsigned char>(png[at + 2U])} << 8U) |
                                     std::uint32_t{static_cast<unsigned char>(png[at + 3U])};
        if (length > png.size() - at - 12U) return;
        const std::size_t end = at + 8U + length;
        const std::uint32_t crc = png_crc(std::string_view(png).substr(at + 4U, length + 4U));
        png[end] = static_cast<char>(crc >> 24U);
        png[end + 1U] = static_cast<char>(crc >> 16U);
        png[end + 2U] = static_cast<char>(crc >> 8U);
        png[end + 3U] = static_cast<char>(crc);
        at = end + 4U;
    }
}

class DocumentBattery final : public Battery {
public:
    explicit DocumentBattery(Options options) : Battery(std::move(options)) {}

    int run() {
        std::string seed;
        if (options_.kind == "form") seed = std::string(form_seed);
        else if (options_.kind == "theme") seed = std::string(theme_sheet_seed);
        else if (options_.kind == "pack") seed = manifest_for(theme_sheet_seed);
        else if (options_.kind == "control") seed = std::string(control_seed);
        else if (options_.kind == "image") seed = image_seed();
        else {
            std::cerr << "bit_flip_tests: documents --kind form|theme|pack|control|image\n";
            return EXIT_FAILURE;
        }
        if (seed.empty()) {
            std::cerr << "bit_flip_tests: no seed for " << options_.kind << '\n';
            return EXIT_FAILURE;
        }
        // The seed itself must load: otherwise every flip is a refusal and
        // the battery tests nothing.
        if (!options_.count_only && options_.start == 0U && options_.shard == 0U) {
            begin_case(0U, options_.kind + " seed as written");
            diagnose_ = true;
            const bool loaded = load_and_drive(seed);
            diagnose_ = false;
            end_case();
            if (!loaded) fail("the " + options_.kind + " seed does not load");
        }
        std::uint64_t next = 0U;
        for (std::size_t position = 0U; position < seed.size(); ++position) {
            const bool mine = position % options_.shard_count == options_.shard;
            for (unsigned bit = 0U; bit < 8U; ++bit) {
                const std::uint64_t index = next++;
                if (!take_case(index, mine)) continue;
                std::string input = seed;
                input[position] = static_cast<char>(static_cast<unsigned char>(input[position]) ^ (1U << bit));
                // A flip inside a chunk's CRC is left as it is: that one tests the check.
                if (options_.kind == "image" && !is_crc_byte(seed, position)) fix_png_crcs(input);
                begin_case(index, options_.kind + " byte " + std::to_string(position) + " bit " + std::to_string(bit));
                static_cast<void>(load_and_drive(input));
                end_case();
            }
            if (position % 64U == 0U) {
                const std::uint64_t index = next++;
                if (!take_case(index, mine)) continue;
                begin_case(index, options_.kind + " cut at " + std::to_string(position));
                static_cast<void>(load_and_drive(seed.substr(0U, position)));
                end_case();
            }
        }
        return finish("documents " + options_.kind);
    }

private:
    // Whether a refusal prints its diagnostics (the seed's own load only).
    bool diagnose_{};

    [[nodiscard]] static std::string text_of(stxlib::View<char> view) {
        std::string text(view.data(), view.count());
        return text;
    }

    // A PNG of an offscreen capture of a small window: a real encoder's
    // output, with every chunk a decoder reads.
    std::string image_seed() {
        // A 1x1 RGBA PNG (png_registry_fuzz's seed) where there is no raster.
        constexpr std::array<std::uint8_t, 70> fallback{
            0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00,
            0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00, 0x00, 0x1f, 0x15, 0xc4, 0x89, 0x00, 0x00, 0x00,
            0x0d, 0x49, 0x44, 0x41, 0x54, 0x78, 0xda, 0x63, 0xf8, 0xcf, 0xc0, 0xf0, 0x1f, 0x00, 0x05, 0x00, 0x01, 0xff,
            0x56, 0xc7, 0x2f, 0x0d, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82,
        };
        if (raster_.get() == nullptr) return std::string(reinterpret_cast<const char*>(fallback.data()), fallback.size());
        const std::shared_ptr<Panel> root = make_control<Panel>(StableId("seed.root"));
        const std::shared_ptr<Button> button = make_control<Button>(StableId("seed.button"));
        (*root).add_child(button);
        Window window(root, Size{6.0, 5.0});
        const std::optional<WindowCapture> picture = capture_with(raster_.get(), window);
        if (!picture) return std::string();
        std::vector<std::byte> png;
        if (!encode_window_capture_png(*picture, png)) return std::string();
        std::string bytes(png.size(), '\0');
        std::memcpy(bytes.data(), png.data(), png.size());
        return bytes;
    }

    // Loads `input` through the kind's door; when it loads, hosts and
    // drives the result. Whether it loaded.
    bool load_and_drive(const std::string& input) {
        if (options_.kind == "form") return load_form(input);
        if (options_.kind == "theme") return load_theme(input, manifest_for(input));
        if (options_.kind == "pack") return load_theme(std::string(theme_sheet_seed), input);
        if (options_.kind == "control") return load_control(input);
        return load_image(input);
    }

    bool load_form(const std::string& input) {
        mark(Phase::load);
        FormDocumentWindow loaded;
        try {
            loaded = load_form_document_window(FormDocumentSchema::registry(), "flip.form", 9U, input.data(),
                                               input.size());
        } catch (const std::exception&) {
            ++refused_;
            return false;
        }
        Window* window = loaded.window();
        if (window == nullptr) {
            if (diagnose_) {
                const FormDocumentCheck& check = loaded.check();
                for (stxlib::usize index = 0U; index < check.count(); ++index) {
                    const FormDocumentDiagnostic found = check.diagnostic(index);
                    std::cerr << "bit-flip seed: " << found.line << ":" << found.column << " "
                              << text_of(found.code_label) << " " << text_of(found.code_name) << ": "
                              << text_of(found.detail) << '\n';
                }
            }
            ++refused_;
            return false;
        }
        ++accepted_;
        drive(*window);
        settle(*window);
        for (const char* id : {"flip.name", "flip.count", "flip.level", "flip.progress"}) {
            const ControlLookup found = (*window).control(id);
            if (found.control) reread(*found.control, id);
        }
        mark(Phase::teardown);
        loaded = FormDocumentWindow{};
        return true;
    }

    // A window of the controls the seed sheet styles.
    struct Scene final {
        std::shared_ptr<Panel> root;
        std::unique_ptr<Window> window;
    };

    [[nodiscard]] static Scene scene(std::shared_ptr<ApplicationResources> resources) {
        Scene made;
        made.root = make_control<Panel>(StableId("flip.root"));
        const std::shared_ptr<Button> button = make_control<Button>(StableId("flip.button"));
        (*button).set_requested_bounds(Rect{4.0, 4.0, 80.0, 28.0});
        const std::shared_ptr<TextBox> text = make_control<TextBox>(StableId("flip.text"));
        (*text).set_requested_bounds(Rect{4.0, 40.0, 120.0, 24.0});
        const std::shared_ptr<TrackBar> track = make_control<TrackBar>(StableId("flip.track"));
        (*track).set_requested_bounds(Rect{4.0, 72.0, 160.0, 32.0});
        const std::shared_ptr<ListBox> list = make_control<ListBox>(StableId("flip.list"));
        (*list).set_requested_bounds(Rect{170.0, 4.0, 140.0, 120.0});
        (*made.root).add_child(button);
        (*made.root).add_child(text);
        (*made.root).add_child(track);
        (*made.root).add_child(list);
        made.window = std::make_unique<Window>(made.root, property_range::window_size, std::move(resources));
        return made;
    }

    bool load_theme(const std::string& sheet, const std::string& manifest) {
        mark(Phase::load);
        const std::shared_ptr<ApplicationResources> resources = std::make_shared<ApplicationResources>();
        ThemePackage package{};
        package.manifest = manifest;
        package.files.push_back(ThemePackageFile{"theme.theme.css", sheet});
        ThemeCompileOptions options{};
        options.controls = stock_control_anatomies();
        const ThemeLibrary library{};
        std::shared_ptr<const Theme> theme;
        try {
            const ThemeCompileResult compiled = (*resources).compile_theme_package(package, library, options);
            if (compiled.succeeded()) theme = compiled.theme();
            if (diagnose_) {
                for (const ThemeCompileDiagnostic& found : compiled.diagnostics()) {
                    std::cerr << "bit-flip seed: " << found.code << " " << found.name << " (" << found.detail << ")\n";
                }
            }
        } catch (const std::exception&) {
            theme.reset();
        }
        if (theme == nullptr) {
            ++refused_;
            return false;
        }
        ++accepted_;
        Scene made = scene(resources);
        try {
            (*made.window).set_theme(theme);
        } catch (const std::exception& error) {
            fail(std::string("selecting a compiled theme threw: ") + error.what());
            return true;
        }
        drive(*made.window);
        settle(*made.window);
        mark(Phase::teardown);
        made.window.reset();
        return true;
    }

    bool load_control(const std::string& input) {
        mark(Phase::load);
        CompositeLoadResult definition;
        try {
            definition = load_composite_definition("flip.control", input, control_child_types);
        } catch (const std::exception&) {
            ++refused_;
            return false;
        }
        if (!definition) {
            if (diagnose_) {
                for (const std::string& line : definition.diagnostics) std::cerr << "bit-flip seed: " << line << '\n';
            }
            ++refused_;
            return false;
        }
        ++accepted_;
        std::shared_ptr<CompositeControl> made;
        try {
            made = make_control<CompositeControl>(StableId("flip.composite"), definition.definition);
        } catch (const std::exception& error) {
            // A definition that loaded and cannot be made: refused late.
            report(persists_, std::string("a loaded definition is refused when made: ") + error.what());
            return true;
        }
        std::unique_ptr<Window> window = property_range::host(made);
        if (window) {
            drive(*window);
            settle(*window);
        }
        reread(*made, "flip-pair");
        mark(Phase::teardown);
        window.reset();
        return true;
    }

    bool load_image(const std::string& input) {
        mark(Phase::load);
        const std::shared_ptr<ApplicationResources> resources = std::make_shared<ApplicationResources>();
        std::vector<std::byte> bytes(input.size());
        if (!input.empty()) std::memcpy(bytes.data(), input.data(), input.size());
        const ImageLoadResult loaded = (*resources).load_png(bytes);
        if (!loaded) {
            ++refused_;
            return false;
        }
        ++accepted_;
        const ImageId image = loaded.image;
        const std::shared_ptr<PictureBox> picture = make_control<PictureBox>(StableId("flip.picture"));
        const std::shared_ptr<Panel> root = make_control<Panel>(StableId("flip.root"));
        (*root).add_child(picture);
        Window window(root, property_range::window_size, resources);
        try {
            (*picture).image = image;
            (*picture).set_requested_bounds(Rect{0.0, 0.0, 200.0, 160.0});
        } catch (const std::exception& error) {
            fail(std::string("showing a loaded image threw: ") + error.what());
            return true;
        }
        drive(window);
        // The image removed while shown: the picture box now holds an
        // expired identity.
        mark(Phase::restore);
        static_cast<void>((*resources).remove_image(image));
        settle(window);
        capture(window);
        reread(*picture, "picture_box");
        mark(Phase::teardown);
        return true;
    }
};

[[nodiscard]] std::uint64_t number_argument(const char* text) {
    const std::optional<std::uint64_t> number = as_type(BindingValue{std::string(text)}, types::uint64);
    if (!number) {
        std::cerr << "bit_flip_tests: not a count: " << text << '\n';
        std::exit(EXIT_FAILURE);
    }
    return *number;
}

void shard_argument(const char* text, Options& options) {
    const std::string_view written(text);
    const std::size_t slash = written.find('/');
    if (slash == std::string_view::npos) {
        std::cerr << "bit_flip_tests: not a shard K/N: " << text << '\n';
        std::exit(EXIT_FAILURE);
    }
    options.shard = number_argument(std::string(written.substr(0U, slash)).c_str());
    options.shard_count = number_argument(std::string(written.substr(slash + 1U)).c_str());
    if (options.shard_count == 0U || options.shard >= options.shard_count) {
        std::cerr << "bit_flip_tests: a shard K/N needs 0 <= K < N: " << text << '\n';
        std::exit(EXIT_FAILURE);
    }
}

} // namespace

int main(int argument_count, char** argument_values) {
    const std::string_view mode = argument_count > 1 ? std::string_view(argument_values[1]) : std::string_view();
    if (mode != "live" && mode != "documents") {
        std::cerr << "usage: bit_flip_tests live|documents [--kind K] [--shard K/N] [--progress FILE] [--start N] "
                     "[--limit N] [--count] [--digest FILE]\n";
        return EXIT_FAILURE;
    }
    Options options;
    for (int index = 2; index < argument_count; ++index) {
        const std::string_view argument(argument_values[index]);
        const bool valued = index + 1 < argument_count;
        if (argument == "--count") {
            options.count_only = true;
        } else if (argument == "--kind" && valued) {
            options.kind = argument_values[++index];
        } else if (argument == "--progress" && valued) {
            options.progress_path = argument_values[++index];
        } else if (argument == "--start" && valued) {
            options.start = number_argument(argument_values[++index]);
        } else if (argument == "--limit" && valued) {
            options.limit = number_argument(argument_values[++index]);
        } else if (argument == "--shard" && valued) {
            shard_argument(argument_values[++index], options);
        } else if (argument == "--digest" && valued) {
            options.digest_path = argument_values[++index];
        } else {
            std::cerr << "bit_flip_tests: unknown argument " << argument << '\n';
            return EXIT_FAILURE;
        }
    }
    if (mode == "live") {
        LiveBattery battery(std::move(options));
        const int status = battery.run();
        return status;
    }
    DocumentBattery battery(std::move(options));
    const int status = battery.run();
    return status;
}
