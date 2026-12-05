// What a version 5 corpus says the painter still draws, and how the kernels
// draw what they newly take (README.md, "Experiments"). Built with
// `labexp.sh tree census <gui_forms tree> experiments/census.cpp` against the
// tree whose route captured the corpus. Every item is put in a case: a glyph
// run by its kept coverage's state (FrameTextState), pixels by their source
// and how they are drawn, an item under a shaped clip, under a turned map, a
// hairline. Then
// - each item frame_kernel_takes refuses is counted by its case, with the
//   old route's time; for a glyph run, up to three runs of each state are
//   printed (text, font size, map);
// - each item it takes in a new case (under a shaped clip, under a turned
//   map, a raster not drawn one to one, a hairline) is drawn by
//   draw_frame_kernel_input over its `before` and compared with its `after`:
//   items, those within 6, the largest difference, the old route's and the
//   kernel's time.
// Usage: census <corpus file>. KERNEL_LAB_DIFF=<n> reports up to n items
// beyond 6 per case.

#include "kernel_lab.hpp"
#include "src/render/frame/frame_kernel_scratch.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace {
using gui_forms::render::frame::FrameCorpusRecord;
using gui_forms::render::frame::FrameKernelInput;
using gui_forms::render::frame::FrameRoute;
using gui_forms::render::frame::FrameRouteKind;
using gui_forms::render::frame::FrameTextState;
using gui_forms_tests::kernel_lab::kind_name;
constexpr std::uint32_t bound = 6U;

const char* text_state_name(const FrameTextState state) {
    switch (state) {
    case FrameTextState::current: return "current";
    case FrameTextState::not_kept: return "not_kept";
    case FrameTextState::prepared: return "prepared";
    case FrameTextState::turned: return "turned";
    case FrameTextState::map: return "map";
    case FrameTextState::no_memo: return "no_memo";
    case FrameTextState::engine_gone: return "engine_gone";
    case FrameTextState::other_text: return "other_text";
    case FrameTextState::no_coverage: return "no_coverage";
    case FrameTextState::other_scale: return "other_scale";
    case FrameTextState::other_phase: return "other_phase";
    case FrameTextState::partial_run: return "partial_run";
    case FrameTextState::blank: return "blank";
    case FrameTextState::other_turn: return "other_turn";
    default: return "unknown";
    }
}

const char* source_name(const gui_forms::detail::PixelSource source) {
    switch (source) {
    case gui_forms::detail::PixelSource::part_raster: return "part_raster";
    case gui_forms::detail::PixelSource::material: return "material";
    case gui_forms::detail::PixelSource::image: return "image";
    case gui_forms::detail::PixelSource::backplane: return "backplane";
    case gui_forms::detail::PixelSource::group_result: return "group_result";
    case gui_forms::detail::PixelSource::live_surface: return "live_surface";
    case gui_forms::detail::PixelSource::hatch: return "hatch";
    default: return "unknown";
    }
}

bool hairline(const FrameKernelInput& in) {
    const double width = in.stroke.width;
    return width == 0.0 || (std::fabs(width * in.map_a) <= 1.0 && std::fabs(width * in.map_d) <= 1.0);
}

bool stroke_kind(const FrameRouteKind kind) {
    return kind == FrameRouteKind::line || kind == FrameRouteKind::path_stroke || kind == FrameRouteKind::rect_stroke ||
           kind == FrameRouteKind::rounded_rect_stroke;
}

// The item's case, and whether it is one the kernels newly take.
struct Case final {
    std::string name;
    bool fresh{};
};

Case case_of(const FrameKernelInput& in, const double frame_scale) {
    Case result{};
    std::string prefix;
    if (in.shaped_clip) {
        prefix += in.clip_coverage.empty() ? "shaped_clip(no coverage) " : "shaped_clip ";
        result.fresh = true;
    }
    if (!in.axis_aligned) {
        prefix += "turned ";
        result.fresh = true;
    }
    const std::string kind(kind_name(in.kind));
    if (in.kind == FrameRouteKind::glyphs) {
        result.name = prefix + kind + " " + text_state_name(in.text_state);
        return result;
    }
    if (in.kind == FrameRouteKind::pixels_in_place || in.kind == FrameRouteKind::pixels_other) {
        char detail[160];
        const char* drawn = "one_to_one";
        if (!in.one_to_one) {
            drawn = in.transformed ? "resampled" : "scaled";
            result.fresh = true;
        }
        if (in.source.empty()) drawn = in.tiled ? "pattern" : "no_raster";
        if (in.tiled && !in.source.empty()) drawn = "pattern";
        std::snprintf(detail, sizeof detail, " source=%s %s%s map_over_frame=%g", source_name(in.pixel_source), drawn,
                      in.image_plan.planned ? " planned" : "", frame_scale > 0.0 ? in.map_a / frame_scale : 0.0);
        result.name = prefix + kind + detail;
        return result;
    }
    if (stroke_kind(in.kind) && in.axis_aligned && hairline(in)) {
        result.name = prefix + kind + " hairline";
        result.fresh = true;
        return result;
    }
    result.name = prefix + kind;
    return result;
}

struct Tally final {
    std::uint64_t items{};
    std::uint64_t within{};
    std::uint32_t largest{};
    std::uint64_t old_ns{};
    std::uint64_t kernel_ns{};
};

struct Count final {
    std::uint64_t items{};
    std::uint64_t old_ns{};
    std::vector<std::string> samples{};
};
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::FILE* const file = std::fopen(argv[1], "rb");
    if (file == nullptr) return 2;
    gui_forms::render::frame::FrameCorpusReader reader(
        gui_forms::render::frame::FrameCorpusSource{&gui_forms_tests::kernel_lab::read_file, file});
    std::map<std::string, Count> declined;
    std::map<std::string, Tally> taken;
    std::map<std::string, Count> everything;
    std::vector<std::uint8_t> frame;
    std::uint32_t width = 0U;
    std::uint32_t height = 0U;
    double frame_scale = 1.0;
    gui_forms::render::frame::FrameKernelScratch scratch{};
    for (;;) {
        const gui_forms::render::frame::FrameCorpusRead read = reader.next();
        if (read == gui_forms::render::frame::FrameCorpusRead::end) break;
        if (read == gui_forms::render::frame::FrameCorpusRead::malformed) return 2;
        if (read == gui_forms::render::frame::FrameCorpusRead::frame) {
            width = reader.frame().width;
            height = reader.frame().height;
            frame_scale = reader.frame().scale;
            frame.assign(static_cast<std::size_t>(width) * height * 4U, 0U);
            continue;
        }
        const FrameCorpusRecord& record = reader.record();
        const FrameKernelInput& in = record.input;
        const Case item_case = case_of(in, frame_scale);
        Count& seen = everything[item_case.name];
        ++seen.items;
        seen.old_ns += record.old_route_nanoseconds;
        const bool takes = gui_forms::render::frame::frame_kernel_takes(in);
        if (record.route != FrameRoute::kernel) continue;
        if (!takes) {
            Count& count = declined[item_case.name];
            ++count.items;
            count.old_ns += record.old_route_nanoseconds;
            if (in.kind == FrameRouteKind::glyphs && count.samples.size() < 3U) {
                char sample[512];
                std::snprintf(sample, sizeof sample, "text=\"%.*s\" size=%g weight=%u role=%u map_a=%g map_d=%g "
                              "map_e=%g map_f=%g degrees=%g",
                              static_cast<int>(std::min<std::size_t>(in.text.size(), 60U)), in.text.data(),
                              in.font.size, static_cast<unsigned>(in.font.weight),
                              static_cast<unsigned>(in.font.role), in.map_a, in.map_d, in.map_e, in.map_f,
                              in.text_degrees);
                count.samples.emplace_back(sample);
            }
            continue;
        }
        if (!item_case.fresh || record.area.empty()) continue;
        gui_forms::render::frame::FrameTarget target{};
        target.pixels = frame.data();
        target.row_bytes = static_cast<std::size_t>(width) * 4U;
        target.width = width;
        target.height = height;
        std::uint64_t least = UINT64_MAX;
        bool drew = true;
        for (std::size_t repeat = 0U; repeat < gui_forms_tests::kernel_lab::timing_repeats && drew; ++repeat) {
            gui_forms_tests::kernel_lab::place_before(record, frame, width);
            const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
            drew = gui_forms::render::frame::draw_frame_kernel_input(in, target, 0.0, static_cast<double>(height),
                                                                     scratch);
            least = std::min(least, static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                                                   std::chrono::steady_clock::now() - started)
                                                                   .count()));
        }
        const std::uint32_t difference = drew ? gui_forms_tests::kernel_lab::area_difference(record, frame, width) : 255U;
        Tally& tally = taken[item_case.name];
        ++tally.items;
        if (difference <= bound) ++tally.within;
        if (drew && difference > bound && tally.items - tally.within <= gui_forms_tests::kernel_lab::diff_report_items()) {
            gui_forms_tests::kernel_lab::report_item(record, frame, width, difference, least);
        }
        tally.largest = std::max(tally.largest, difference);
        tally.old_ns += record.old_route_nanoseconds;
        tally.kernel_ns += drew ? least : 0U;
    }
    static_cast<void>(std::fclose(file));
    for (const std::pair<const std::string, Count>& entry : everything) {
        std::printf("case %s items=%llu old_ns=%llu\n", entry.first.c_str(),
                    static_cast<unsigned long long>(entry.second.items),
                    static_cast<unsigned long long>(entry.second.old_ns));
    }
    for (const std::pair<const std::string, Count>& entry : declined) {
        std::printf("declined %s items=%llu old_ns=%llu\n", entry.first.c_str(),
                    static_cast<unsigned long long>(entry.second.items),
                    static_cast<unsigned long long>(entry.second.old_ns));
        for (const std::string& sample : entry.second.samples) std::printf("  sample %s\n", sample.c_str());
    }
    for (const std::pair<const std::string, Tally>& entry : taken) {
        const Tally& tally = entry.second;
        std::printf("taken %s items=%llu within=%llu bound=%u max_diff=%u old_ns=%llu kernel_ns=%llu\n",
                    entry.first.c_str(), static_cast<unsigned long long>(tally.items),
                    static_cast<unsigned long long>(tally.within), bound, tally.largest,
                    static_cast<unsigned long long>(tally.old_ns), static_cast<unsigned long long>(tally.kernel_ns));
    }
    return 0;
}
