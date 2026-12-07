// The items a route change newly takes (README.md, "Experiments"), built
// with `labexp.sh routeexp retake` against the lab's route copy: every item
// of the whole corpus the capture's route did not take but the copy's
// frame_kernel_takes does, drawn by the copy's draw_frame_kernel_input over
// its `before` and compared with its `after` (the old route's pixels).
// Tallied per kind: items, those within 6, the largest difference, the old
// route's and the kernel's time; then per kind the items the copy still
// declines, and those the capture took that the copy declines (lost).
// Usage: retake <corpus file> [<kind>].
// KERNEL_LAB_DIFF=<n> reports up to n items beyond 6 per kind.
//
// The base's FrameKernelInput has no transform flag; the route copy keeps
// one beside it (route_emulation.py), found here from each frame's scale.

#include "kernel_lab.hpp"
#include "src/render/frame/frame_kernel_scratch.hpp"

#include <array>
#include <chrono>
#include <cstdio>
#include <string>
#include <string_view>

namespace gui_forms::render::frame {
extern thread_local bool lab_flag_valid;
extern thread_local double lab_frame_scale;
} // namespace gui_forms::render::frame

namespace {
using gui_forms::render::frame::FrameRoute;
using gui_forms::render::frame::FrameRouteKind;
using gui_forms_tests::kernel_lab::kind_name;
constexpr std::uint32_t bound = 6U;

struct Tally final {
    std::uint64_t items{};
    std::uint64_t within{};
    std::uint32_t largest{};
    std::uint64_t old_ns{};
    std::uint64_t kernel_ns{};
};
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::string only = argc >= 3 ? argv[2] : "";
    std::FILE* const file = std::fopen(argv[1], "rb");
    if (file == nullptr) return 2;
    gui_forms::render::frame::FrameCorpusReader reader(
        gui_forms::render::frame::FrameCorpusSource{&gui_forms_tests::kernel_lab::read_file, file});
    std::array<Tally, gui_forms::render::frame::frame_route_kind_count> tallies{};
    std::array<std::uint64_t, gui_forms::render::frame::frame_route_kind_count> declined{};
    std::array<std::uint64_t, gui_forms::render::frame::frame_route_kind_count> lost{};
    std::vector<std::uint8_t> frame;
    std::uint32_t width = 0U;
    std::uint32_t height = 0U;
    gui_forms::render::frame::FrameKernelScratch scratch{};
    for (;;) {
        const gui_forms::render::frame::FrameCorpusRead read = reader.next();
        if (read == gui_forms::render::frame::FrameCorpusRead::end) break;
        if (read == gui_forms::render::frame::FrameCorpusRead::malformed) return 2;
        if (read == gui_forms::render::frame::FrameCorpusRead::frame) {
            width = reader.frame().width;
            height = reader.frame().height;
            gui_forms::render::frame::lab_frame_scale = reader.frame().scale;
            frame.assign(static_cast<std::size_t>(width) * height * 4U, 0U);
            continue;
        }
        const gui_forms::render::frame::FrameCorpusRecord& record = reader.record();
        if (record.area.empty()) continue;
        if (!only.empty() && kind_name(record.input.kind) != only) continue;
        gui_forms::render::frame::lab_flag_valid = false;
        const bool takes = gui_forms::render::frame::frame_kernel_takes(record.input);
        const std::size_t kind_index = static_cast<std::size_t>(record.input.kind);
        if (record.route == FrameRoute::kernel && record.kernel_takes) {
            if (!takes) ++lost[kind_index];
            continue;
        }
        if (!takes) {
            ++declined[kind_index];
            continue;
        }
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
            drew = gui_forms::render::frame::draw_frame_kernel_input(record.input, target, 0.0,
                                                                     static_cast<double>(height), scratch);
            least = std::min(least, static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                                                   std::chrono::steady_clock::now() - started)
                                                                   .count()));
        }
        const std::uint32_t difference = drew ? gui_forms_tests::kernel_lab::area_difference(record, frame, width) : 255U;
        Tally& tally = tallies[static_cast<std::size_t>(record.input.kind)];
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
    for (std::size_t kind = 0U; kind < tallies.size(); ++kind) {
        if (declined[kind] == 0U && lost[kind] == 0U) continue;
        std::printf("still kind=%s declined=%llu lost=%llu\n",
                    std::string(kind_name(static_cast<FrameRouteKind>(kind))).c_str(),
                    static_cast<unsigned long long>(declined[kind]), static_cast<unsigned long long>(lost[kind]));
    }
    for (std::size_t kind = 0U; kind < tallies.size(); ++kind) {
        const Tally& tally = tallies[kind];
        if (tally.items == 0U) continue;
        std::printf("retake kind=%s items=%llu within=%llu bound=%u max_diff=%u old_ns=%llu kernel_ns=%llu\n",
                    std::string(kind_name(static_cast<FrameRouteKind>(kind))).c_str(),
                    static_cast<unsigned long long>(tally.items), static_cast<unsigned long long>(tally.within), bound,
                    tally.largest, static_cast<unsigned long long>(tally.old_ns),
                    static_cast<unsigned long long>(tally.kernel_ns));
    }
    return 0;
}
