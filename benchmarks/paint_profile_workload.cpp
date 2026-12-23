// Paint profile workload (Phase E, E5's dynamic half). Measurement only: it
// selects nothing and claims nothing about speed by itself.
//
// It drives the Gallery through the private CPU Skia raster adapter as it is
// today, so a sampling profiler (perf on Linux, tools/profile_hot_paths.py)
// can record where paint time goes before the stx_skia swap and after it.
// Two phases, both on one Gallery window and one raster:
//
// - damage: M2d's recorded renderer workload (benchmarks/renderer_benchmark.cpp,
//   macOS only): the first page at 900 x 620, scales 1, 2 and 3, damage bands
//   of 1, 10 and 100 % of the height from the top, 24 warm-up and 240
//   measured frames per case.
// - pages: every Gallery page in gallery_page_specs.hpp order, selected,
//   laid out and painted whole at scales 1 and 2, 4 warm-up and 24 measured
//   frames per page.
// - rerecord: the pages at scale 1, every display chunk recorded again
//   each frame.
// - draw (the draw engine's measurement, D-0): the first page at scale 1,
//   nothing owed, painted whole (draw_frame) and over one 120 x 40
//   rectangle at the window's centre (draw_one), with the draw's counts
//   (Window::frame_draw_counts) of the last frame and the median frame
//   through a counting painter that draws nothing (the window's share).
//
// The raster loads the bundled faces the Linux host loads
// (linux_host.cpp), from GUI_FORMS_PROFILE_FONT_DIRECTORY, so text is shaped
// and drawn as the Linux Gallery draws it.
//
// Each case writes one JSON line (stdout and <output>/paint-profile.jsonl):
// frame-time median and maximum, the window's instrumentation counters over
// the measured frames (MetricsSnapshot deltas), and an FNV-1a hash of the
// final frame's pixels, so a profile can be tied to the output it drew.
//
// With GUI_FORMS_FRAME_CORPUS set to a file path, each case also paints one
// more frame, after its measured ones and untimed, under the kernel lab's
// corpus capture (gui_forms src/render/frame/frame_corpus.hpp), labelled
// "<phase>/<page>/<scale>/<damage percent>"; the file is the lab's corpus
// (gui_forms_tests lab/kernel_lab). The measured frames and the hash are
// taken before it. A capturing run also suspends keeping for the whole run
// (set_paint_keeping_suspended), so shapes, gradients and shadows are
// written as their own kinds and reach the corpus as such: its records are
// those of a window that keeps nothing, not comparable with a run without
// the capture.
//
// Usage: gui_forms_paint_profile_workload <output-directory>

#include "gallery.hpp"
#include "gallery_page_specs.hpp"
#include "support/gallery_programs.hpp"
#include "gui_forms/binding/property_type/property_type.hpp"
#include "gui_forms/control/control/control.hpp"
#include "gui_forms/dirty.hpp"
#include "gui_forms/metrics/types/metrics_types.hpp"
#include "gui_forms/types/damage_region/damage_region.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/window/window.hpp"
#include "skia_raster.hpp"
#include "src/core/damage/device_damage/device_damage.hpp"
#include "src/platform/library_files.hpp"
#include "src/core/display/command/display_command.hpp"
#include "src/core/display/paint_list/paint_keeper.hpp"
#include "src/render/frame/frame_corpus.hpp"
#include "support/clip_tracking_painter.hpp"
#include "support/test_paths.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <iostream>
#include <memory>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using gui_forms::Control;
using gui_forms::DamageRegion;
using gui_forms::Dirty;
using gui_forms::FontRole;
using gui_forms::MetricsSnapshot;
using gui_forms::Rect;
using gui_forms::Size;
using gui_forms::Window;
using gui_forms::render::SkiaRaster;
using Clock = std::chrono::steady_clock;

constexpr Size damage_window_size{900.0, 620.0};
constexpr std::array<double, 3> damage_scales{1.0, 2.0, 3.0};
constexpr std::array<double, 3> damage_percents{1.0, 10.0, 100.0};
constexpr std::size_t damage_warmup_frames = 24;
constexpr std::size_t damage_measured_frames = 240;
constexpr std::array<double, 2> page_scales{1.0, 2.0};
constexpr std::size_t page_warmup_frames = 4;
constexpr std::size_t page_measured_frames = 24;

// A bundled face and the role it is registered for; a fallback face serves
// scripts the role faces lack.
struct BundledFace final {
    std::string_view file;
    FontRole role;
    std::uint16_t weight;
    bool italic;
    bool fallback;
};

constexpr std::array<BundledFace, 19> bundled_faces{{
    {"PortsmouthRapids.ttf", FontRole::control, 400, false, false},
    {"PortsmouthRapids-Bold.ttf", FontRole::control, 700, false, false},
    {"Carlito-Regular.ttf", FontRole::content, 400, false, false},
    {"Carlito-Bold.ttf", FontRole::content, 700, false, false},
    {"Carlito-Italic.ttf", FontRole::content, 400, true, false},
    {"Carlito-BoldItalic.ttf", FontRole::content, 700, true, false},
    {"Cousine-Regular.ttf", FontRole::monospace, 400, false, false},
    {"Cousine-Bold.ttf", FontRole::monospace, 700, false, false},
    {"Cousine-Italic.ttf", FontRole::monospace, 400, true, false},
    {"Cousine-BoldItalic.ttf", FontRole::monospace, 700, true, false},
    {"NotoSansCJKjp-Subset.otf", FontRole::content, 400, false, true},
    {"NotoSansCJKkr-Subset.otf", FontRole::content, 400, false, true},
    {"NotoSansCJKsc-Minimal.otf", FontRole::content, 400, false, true},
    {"NotoSansArabic-Minimal.ttf", FontRole::content, 400, false, true},
    {"NotoSansHebrew-Regular.ttf", FontRole::content, 400, false, true},
    {"NotoSansDevanagari-Minimal.ttf", FontRole::content, 400, false, true},
    {"NotoSansBengali-Minimal.ttf", FontRole::content, 400, false, true},
    {"NotoSansGurmukhi-Minimal.ttf", FontRole::content, 400, false, true},
    {"NotoEmoji-Regular.ttf", FontRole::content, 400, false, true},
}};

// One measured case: the frame times and the counters over its frames.
struct CaseResult final {
    std::uint64_t median_ns = 0;
    std::uint64_t maximum_ns = 0;
    std::uint64_t total_ns = 0;
    MetricsSnapshot counters;
    std::uint64_t pixel_hash = 0;
    // The last measured frame's draw (Window::frame_draw_counts).
    gui_forms::FrameDrawCounts drawn{};
    // The draw rows only: the same frames through a counting painter, which
    // draws nothing, so that the window's own share of a frame and the
    // painter's are both numbers (median per frame; 0 elsewhere).
    std::uint64_t counting_median_ns = 0;
    // The raster's retained-call memo misses over the measured frames
    // (SkiaRaster::retained_memo_misses): what the planned path prepared
    // again, as after a rerecord.
    std::uint64_t retained_memo_misses = 0;
};

// Every face must load: a missing one would change what the workload draws.
void register_bundled_faces(SkiaRaster& raster, const std::filesystem::path& directory) {
    for (const BundledFace& face : bundled_faces) {
        const std::string path = (directory / face.file).string();
        bool accepted = false;
        if (face.fallback) {
            accepted = raster.register_fallback_typeface_file(face.weight, face.italic, path.c_str());
        } else {
            accepted = raster.register_typeface_file(face.role, face.weight, face.italic, path.c_str());
        }
        if (!accepted) throw std::runtime_error("cannot load bundled face " + path);
    }
}

// FNV-1a over the raster's 8-byte words (host byte order), then its tail
// bytes: an identity for the drawn frame, not a checksum against corruption.
// Word steps keep the hash a small part of the samples (the first run spent
// 6.7 % of them hashing byte by byte).
std::uint64_t pixel_hash(const SkiaRaster& raster) {
    const std::span<const std::byte> bytes(static_cast<const std::byte*>(raster.pixels()), raster.byte_size());
    constexpr std::size_t word_bytes = sizeof(std::uint64_t);
    const std::size_t words = bytes.size() / word_bytes;
    std::uint64_t hash = 14695981039346656037ULL;
    std::size_t index = 0;
    for (index = 0; index < words; ++index) {
        std::uint64_t word = 0;
        std::memcpy(&word, bytes.data() + index * word_bytes, word_bytes);
        hash ^= word;
        hash *= 1099511628211ULL;
    }
    for (index = words * word_bytes; index < bytes.size(); ++index) {
        hash ^= std::to_integer<std::uint64_t>(bytes[index]);
        hash *= 1099511628211ULL;
    }
    return hash;
}

// The counters a paint changes, as after minus before.
MetricsSnapshot counter_delta(const MetricsSnapshot& after, const MetricsSnapshot& before) {
    MetricsSnapshot delta;
    delta.paint_passes = after.paint_passes - before.paint_passes;
    delta.controls_painted = after.controls_painted - before.controls_painted;
    delta.paint_nodes_visited = after.paint_nodes_visited - before.paint_nodes_visited;
    delta.display_chunks_rebuilt = after.display_chunks_rebuilt - before.display_chunks_rebuilt;
    delta.display_chunks_reused = after.display_chunks_reused - before.display_chunks_reused;
    delta.display_commands_replayed = after.display_commands_replayed - before.display_commands_replayed;
    delta.painted_damage_area = after.painted_damage_area - before.painted_damage_area;
    return delta;
}

void paint_once(SkiaRaster& raster, Window& window, Rect damage, double scale) {
    const Rect aligned = gui_forms::detail::align_damage_outward(damage, scale);
    DamageRegion region;
    region.add(aligned);
    raster.begin_frame(region);
    static_cast<void>(window.paint(raster, aligned));
    raster.end_frame();
}

// The corpus capture's file, when GUI_FORMS_FRAME_CORPUS names one: the
// writer's sink appends each record to it.
struct CorpusCapture final {
    gui_forms::platform::OutputFile file;
    std::unique_ptr<gui_forms::render::frame::FrameCorpusWriter> writer;
};

bool append_to_file(void* const context, const std::span<const std::uint8_t> bytes) noexcept {
    gui_forms::platform::OutputFile& file = *static_cast<gui_forms::platform::OutputFile*>(context);
    return file.write(std::as_bytes(bytes));
}

// The capture, or null when GUI_FORMS_FRAME_CORPUS is unset or empty.
std::unique_ptr<CorpusCapture> open_corpus_capture() {
    const char* const path = std::getenv("GUI_FORMS_FRAME_CORPUS");
    if (path == nullptr || *path == '\0') return nullptr;
    std::unique_ptr<CorpusCapture> capture = std::make_unique<CorpusCapture>();
    (*capture).file = gui_forms::platform::OutputFile::create(std::filesystem::path(path));
    if (!(*capture).file.is_open()) throw std::runtime_error(std::string("cannot create ") + path);
    (*capture).writer = std::make_unique<gui_forms::render::frame::FrameCorpusWriter>(
        gui_forms::render::frame::FrameCorpusSink{&append_to_file, &(*capture).file});
    return capture;
}

// Set by main while a capture is open.
CorpusCapture* corpus_capture = nullptr;

// One more frame of the case, untimed, under the capture (when one is open).
void capture_case(SkiaRaster& raster, Window& window, Rect damage, double scale, std::string_view phase,
                  std::string_view page, double damage_percent) {
    if (corpus_capture == nullptr) return;
    std::ostringstream label;
    label << phase << '/' << page << '/' << scale << '/' << damage_percent;
    gui_forms::render::frame::FrameCorpusWriter& writer = *(*corpus_capture).writer;
    writer.set_label(label.str());
    gui_forms::render::frame::set_frame_corpus_capture(&writer);
    paint_once(raster, window, damage, scale);
    gui_forms::render::frame::set_frame_corpus_capture(nullptr);
    if (!writer.good()) throw std::runtime_error("the frame corpus could not be written");
}

void prepare_scale(SkiaRaster& raster, Window& window, Size size, double scale) {
    window.resize(size);
    window.set_scale(scale);
    window.perform_layout();
    // SkiaRaster::resize answers false for the extent and scale it already
    // has (the draw phase follows the rerecord phase at scale 1): that is
    // not a failure, only a raster of another size is.
    const bool resized = raster.resize(size, scale);
    const bool sized = raster.pixel_width() == static_cast<std::uint32_t>(std::ceil(size.width * scale)) &&
                       raster.pixel_height() == static_cast<std::uint32_t>(std::ceil(size.height * scale));
    if ((!resized && !sized) || !raster.synchronize_images(window.image_resources())) {
        throw std::runtime_error("raster resize failed");
    }
    static_cast<void>(window.take_damage());
}

// Marks every control's paint dirty, so that the next frame records every
// display chunk again (the rerecord phase).
void dirty_every_chunk(Window& window) {
    const Control::Ptr root = window.root();
    if (root) (*root).invalidate_subtree(Dirty::paint);
    static_cast<void>(window.take_damage());
}

CaseResult measure(SkiaRaster& raster, Window& window, Rect damage, double scale,
                   std::size_t warmup_frames, std::size_t measured_frames, bool rerecord = false) {
    std::size_t frame = 0;
    for (frame = 0; frame < warmup_frames; ++frame) {
        if (rerecord) dirty_every_chunk(window);
        paint_once(raster, window, damage, scale);
    }
    std::vector<std::uint64_t> samples;
    samples.reserve(measured_frames);
    const MetricsSnapshot before = window.metrics_snapshot();
    const std::uint64_t misses_before = raster.retained_memo_misses();
    for (frame = 0; frame < measured_frames; ++frame) {
        if (rerecord) dirty_every_chunk(window);
        const Clock::time_point started = Clock::now();
        paint_once(raster, window, damage, scale);
        const Clock::duration elapsed = Clock::now() - started;
        samples.push_back(static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count()));
    }
    CaseResult result;
    result.counters = counter_delta(window.metrics_snapshot(), before);
    result.retained_memo_misses = raster.retained_memo_misses() - misses_before;
    for (const std::uint64_t value : samples) result.total_ns += value;
    std::sort(samples.begin(), samples.end());
    if (!samples.empty()) {
        result.median_ns = samples[samples.size() / 2U];
        result.maximum_ns = samples.back();
    }
    result.pixel_hash = pixel_hash(raster);
    result.drawn = window.frame_draw_counts();
    return result;
}

std::string case_record(std::string_view phase, std::string_view page, double scale, double damage_percent,
                        std::size_t frames, const CaseResult& result) {
    std::ostringstream line;
    line << "{\"workload\":\"paint\",\"renderer\":\"skia-cpu\",\"phase\":\"" << phase
         << "\",\"page\":\"" << page << "\",\"scale\":" << scale
         << ",\"damage_percent\":" << damage_percent << ",\"frames\":" << frames
         << ",\"frame_ns\":{\"median\":" << result.median_ns << ",\"maximum\":" << result.maximum_ns
         << ",\"total\":" << result.total_ns << "}"
         << ",\"counters\":{\"paint_passes\":" << result.counters.paint_passes
         << ",\"controls_painted\":" << result.counters.controls_painted
         << ",\"paint_nodes_visited\":" << result.counters.paint_nodes_visited
         << ",\"display_chunks_rebuilt\":" << result.counters.display_chunks_rebuilt
         << ",\"display_chunks_reused\":" << result.counters.display_chunks_reused
         << ",\"display_commands_replayed\":" << result.counters.display_commands_replayed
         << ",\"painted_damage_area\":" << result.counters.painted_damage_area << "}"
         << ",\"draw\":{\"controls_scanned\":" << result.drawn.controls_scanned
         << ",\"chunks_replayed\":" << result.drawn.chunks_replayed << ",\"commands\":" << result.drawn.commands
         << ",\"items\":" << result.drawn.items << ",\"batch_bytes\":" << result.drawn.batch_bytes
         << ",\"state_calls\":" << result.drawn.state_calls << ",\"counting_median_ns\":" << result.counting_median_ns
         << ",\"through_transaction\":" << (result.drawn.through_transaction ? 1 : 0)
         << ",\"through_plan\":" << (result.drawn.through_plan ? 1 : 0)
         << ",\"entries_rewritten\":" << result.drawn.entries_rewritten
         << ",\"plan_items_placed\":" << result.drawn.plan_items_placed
         << ",\"kernel_items\":" << result.drawn.kernel_items << ",\"by_call_items\":" << result.drawn.by_call_items
         << ",\"hidden_items\":" << result.drawn.hidden_items << ",\"dropped_items\":" << result.drawn.dropped_items
         << ",\"chunks_prepared\":" << result.drawn.chunks_prepared
         << ",\"prepare_ns\":" << result.drawn.prepare_nanoseconds
         << ",\"retained_memo_misses\":" << result.retained_memo_misses << "}"
         << ",\"pixel_hash\":\"" << std::hex << result.pixel_hash << std::dec << "\"}";
    return line.str();
}

// A failed write is not checked, as the stream's was not.
void write_record(gui_forms::platform::OutputFile& records, const std::string& record) {
    std::cout << record << '\n';
    static_cast<void>(records.write(record + '\n'));
}

// A program's pages in their order, but the live-surfaces page last: once
// it has been shown, the window's frames take the transaction (see main), so
// the pages after it would be measured on that path and never captured.
std::vector<const gui_forms::gallery::GalleryPageSpec*> pages_live_last(
    const std::span<const gui_forms::gallery::GalleryPageSpec> pages) {
    std::vector<const gui_forms::gallery::GalleryPageSpec*> ordered;
    const gui_forms::gallery::GalleryPageSpec* live = nullptr;
    for (const gui_forms::gallery::GalleryPageSpec& spec : pages) {
        if (std::string_view(spec.id) == "live-surfaces") {
            live = &spec;
            continue;
        }
        ordered.push_back(&spec);
    }
    if (live != nullptr) ordered.push_back(live);
    return ordered;
}

void run_damage_phase(SkiaRaster& raster, Window& window, gui_forms::platform::OutputFile& records) {
    const std::string_view page = gui_forms::gallery::selected_gallery_page(window);
    for (const double scale : damage_scales) {
        prepare_scale(raster, window, damage_window_size, scale);
        paint_once(raster, window, {0.0, 0.0, damage_window_size.width, damage_window_size.height}, scale);
        for (const double percent : damage_percents) {
            const Rect damage{0.0, 0.0, damage_window_size.width, damage_window_size.height * percent / 100.0};
            const CaseResult result =
                measure(raster, window, damage, scale, damage_warmup_frames, damage_measured_frames);
            write_record(records, case_record("damage", page, scale, percent, damage_measured_frames, result));
            capture_case(raster, window, damage, scale, "damage", page, percent);
        }
    }
}

// Every page of `shown`, in a window of its own for each scale: the live-surfaces page, shown last
// at one scale, would put every frame of the next on the transaction.
void run_page_phase(SkiaRaster& raster, const gui_forms::test_support::GalleryProgramTable& shown,
                    gui_forms::platform::OutputFile& records) {
    const Size size = gui_forms::gallery::gallery_default_size;
    const Rect whole{0.0, 0.0, size.width, size.height};
    for (const double scale : page_scales) {
        const std::unique_ptr<Window> gallery = gui_forms::gallery::make_gallery(shown.program);
        Window& window = *gallery;
        prepare_scale(raster, window, size, scale);
        for (const gui_forms::gallery::GalleryPageSpec* const page : pages_live_last(shown.pages)) {
            const gui_forms::gallery::GalleryPageSpec& spec = *page;
            if (!gui_forms::gallery::select_gallery_page(window, spec.id)) {
                throw std::runtime_error("unknown Gallery page " + std::string(spec.id));
            }
            window.perform_layout();
            static_cast<void>(window.take_damage());
            const CaseResult result = measure(raster, window, whole, scale, page_warmup_frames, page_measured_frames);
            write_record(records, case_record("pages", spec.id, scale, 100.0, page_measured_frames, result));
            capture_case(raster, window, whole, scale, "pages", spec.id, 100.0);
        }
    }
}

// rerecord: every page of `shown` at scale 1, every display chunk recorded
// again each frame (N35's steady-state cost of a themed control: cascade,
// part records and raster hits, with the recording itself).
void run_rerecord_phase(SkiaRaster& raster, const gui_forms::test_support::GalleryProgramTable& shown,
                        gui_forms::platform::OutputFile& records) {
    const std::unique_ptr<Window> gallery = gui_forms::gallery::make_gallery(shown.program);
    Window& window = *gallery;
    const Size size = gui_forms::gallery::gallery_default_size;
    const Rect whole{0.0, 0.0, size.width, size.height};
    prepare_scale(raster, window, size, 1.0);
    for (const gui_forms::gallery::GalleryPageSpec* const page : pages_live_last(shown.pages)) {
        const gui_forms::gallery::GalleryPageSpec& spec = *page;
        if (!gui_forms::gallery::select_gallery_page(window, spec.id)) {
            throw std::runtime_error("unknown Gallery page " + std::string(spec.id));
        }
        window.perform_layout();
        static_cast<void>(window.take_damage());
        const CaseResult result =
            measure(raster, window, whole, 1.0, page_warmup_frames, page_measured_frames, true);
        write_record(records, case_record("rerecord", spec.id, 1.0, 100.0, page_measured_frames, result));
        dirty_every_chunk(window);
        capture_case(raster, window, whole, 1.0, "rerecord", spec.id, 100.0);
        // S2's memory figure: the page's display commands (replayed once a
        // frame) at their fixed record size, strings and vectors aside.
        const std::uint64_t commands = result.counters.display_commands_replayed / page_measured_frames;
        std::ostringstream line;
        line << "{\"workload\":\"paint\",\"phase\":\"display-memory\",\"page\":\"" << spec.id
             << "\",\"commands\":" << commands << ",\"command_bytes\":" << sizeof(gui_forms::detail::DisplayCommand)
             << ",\"fixed_bytes\":" << commands * sizeof(gui_forms::detail::DisplayCommand) << "}";
        write_record(records, line.str());
    }
}

// The median time of `frames` paints of `damage` through a counting painter
// (gui_forms::test_support::ClipTrackingPainter, which draws nothing),
// nothing owed: the window's own work in a draw row.
std::uint64_t counting_median(Window& window, Rect damage, std::size_t frames) {
    gui_forms::test_support::ClipTrackingPainter counting;
    static_cast<void>(window.take_damage());
    std::vector<std::uint64_t> samples;
    samples.reserve(frames);
    for (std::size_t frame = 0; frame < frames; ++frame) {
        const Clock::time_point started = Clock::now();
        static_cast<void>(window.paint(counting, damage));
        const Clock::duration elapsed = Clock::now() - started;
        counting.texts.clear();
        samples.push_back(static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count()));
    }
    std::sort(samples.begin(), samples.end());
    const std::uint64_t median = samples.empty() ? 0U : samples[samples.size() / 2U];
    return median;
}

// draw: the first page at scale 1, nothing owed; the whole window and one
// small rectangle at its centre, each through the real painter and through
// a counting one.
void run_draw_phase(SkiaRaster& raster, Window& window, gui_forms::platform::OutputFile& records) {
    const Size size = gui_forms::gallery::gallery_default_size;
    prepare_scale(raster, window, size, 1.0);
    if (!gui_forms::gallery::select_gallery_page(window, gui_forms::gallery::gallery_controls_pages[0].id)) {
        throw std::runtime_error("the first Gallery page cannot be selected");
    }
    window.perform_layout();
    static_cast<void>(window.take_damage());
    const Rect whole{0.0, 0.0, size.width, size.height};
    CaseResult frame = measure(raster, window, whole, 1.0, page_warmup_frames, page_measured_frames);
    frame.counting_median_ns = counting_median(window, whole, page_measured_frames);
    write_record(records, case_record("draw_frame", gui_forms::gallery::gallery_controls_pages[0].id, 1.0, 100.0,
                                      page_measured_frames, frame));
    capture_case(raster, window, whole, 1.0, "draw_frame", gui_forms::gallery::gallery_controls_pages[0].id, 100.0);
    const Rect one{size.width * 0.5 - 60.0, size.height * 0.5 - 20.0, 120.0, 40.0};
    CaseResult small = measure(raster, window, one, 1.0, page_warmup_frames, page_measured_frames);
    small.counting_median_ns = counting_median(window, one, page_measured_frames);
    const double percent = one.area() * 100.0 / whole.area();
    write_record(records, case_record("draw_one", gui_forms::gallery::gallery_controls_pages[0].id, 1.0, percent,
                                      page_measured_frames, small));
    capture_case(raster, window, one, 1.0, "draw_one", gui_forms::gallery::gallery_controls_pages[0].id, percent);
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: gui_forms_paint_profile_workload <output-directory>\n";
        return 2;
    }
    try {
        const std::filesystem::path output(argv[1]);
        if (!gui_forms::platform::create_directories(output)) throw std::runtime_error("cannot create " + output.string());
        gui_forms::platform::OutputFile records = gui_forms::platform::OutputFile::create(output / "paint-profile.jsonl");
        if (!records.is_open()) throw std::runtime_error("cannot create paint-profile.jsonl");
        const std::unique_ptr<CorpusCapture> capture = open_corpus_capture();
        corpus_capture = capture.get();
        // Before any window records: nothing is kept in a capturing run.
        if (capture) gui_forms::detail::set_paint_keeping_suspended(true);
        SkiaRaster raster;
        register_bundled_faces(raster, GUI_FORMS_PROFILE_FONT_DIRECTORY);
        // Each phase in a Gallery of its own, so that no phase's figures
        // depend on what an earlier one left shown. (Until 2026-12-04 a
        // window that had shown the live-surfaces page took the
        // transaction on every later frame and never reached the raster's
        // generator; a live surface is now one item of the batch.)
        const std::unique_ptr<Window> damage_gallery = gui_forms::gallery::make_gallery(gui_forms::gallery::GalleryProgram::controls);
        run_damage_phase(raster, *damage_gallery, records);
        for (const gui_forms::test_support::GalleryProgramTable& shown : gui_forms::test_support::gallery_programs()) {
            run_page_phase(raster, shown, records);
        }
        for (const gui_forms::test_support::GalleryProgramTable& shown : gui_forms::test_support::gallery_programs()) {
            run_rerecord_phase(raster, shown, records);
        }
        const std::unique_ptr<Window> draw_gallery = gui_forms::gallery::make_gallery(gui_forms::gallery::GalleryProgram::controls);
        run_draw_phase(raster, *draw_gallery, records);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "paint profile workload failed: " << error.what() << '\n';
        return 1;
    }
}
