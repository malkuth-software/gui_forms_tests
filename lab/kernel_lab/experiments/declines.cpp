// What the kernels decline in a corpus (README.md, "Experiments"): every
// item frame_kernel_takes refuses, counted by the first reason that
// refuses it (with the old route's time), then a census of pixels_other
// (what the painter alone still draws). Usage: declines <corpus file>
// (the whole corpus: the split keeps only taken items).

#include "kernel_lab.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>

namespace {
using gui_forms::render::frame::FrameCorpusRecord;
using gui_forms::render::frame::FrameKernelInput;
using gui_forms::render::frame::FrameRouteKind;
using gui_forms_tests::kernel_lab::kind_name;

bool hairline(const FrameKernelInput& in) {
    const double width = in.stroke.width;
    return width == 0.0 || (std::fabs(width * in.map_a) <= 1.0 && std::fabs(width * in.map_d) <= 1.0);
}

bool whole(const double value) { return std::fabs(value - std::round(value)) <= 1.0e-6; }

// The first reason frame_kernel_takes refuses the item, as its code reads.
std::string reason(const FrameKernelInput& in) {
    if (!in.axis_aligned) return "turned_map";
    if (in.shaped_clip) return "shaped_clip";
    switch (in.kind) {
    case FrameRouteKind::pixels_in_place:
        if (in.source.empty()) return "pixels_no_source";
        if (!in.one_to_one) return "pixels_not_one_to_one";
        if (in.map_a != 1.0 || in.map_d != 1.0) return "pixels_scaled_map";
        return "pixels_fractional_place";
    case FrameRouteKind::coverage_mask:
        return in.source.empty() ? "coverage_no_mask" : "coverage_scaled_map";
    case FrameRouteKind::rect_stroke:
        return "hairline_rect";
    case FrameRouteKind::line:
        return "hairline_line";
    case FrameRouteKind::path_stroke:
        if (hairline(in)) return "hairline_path";
        return "trimmed_stroke";
    case FrameRouteKind::glyphs:
        return "text_not_current";
    case FrameRouteKind::gradient:
        return in.verbs.empty() ? "gradient_other" : "gradient_path_outline";
    case FrameRouteKind::shadow:
        return in.shadow_blur > 0.0 ? "shadow_other" : "shadow_no_blur";
    default:
        return std::string("other_") + std::string(kind_name(in.kind));
    }
}

struct Count final {
    std::uint64_t items{};
    std::uint64_t old_ns{};
};
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::FILE* const file = std::fopen(argv[1], "rb");
    if (file == nullptr) return 2;
    gui_forms::render::frame::FrameCorpusReader reader(
        gui_forms::render::frame::FrameCorpusSource{&gui_forms_tests::kernel_lab::read_file, file});
    std::map<std::string, Count> declined;
    std::map<std::string, Count> other;
    std::array<Count, gui_forms::render::frame::frame_route_kind_count> all{};
    std::array<Count, gui_forms::render::frame::frame_route_kind_count> taken{};
    double scale = 1.0;
    for (;;) {
        const gui_forms::render::frame::FrameCorpusRead read = reader.next();
        if (read == gui_forms::render::frame::FrameCorpusRead::end) break;
        if (read == gui_forms::render::frame::FrameCorpusRead::malformed) return 2;
        if (read == gui_forms::render::frame::FrameCorpusRead::frame) {
            scale = reader.frame().scale;
            continue;
        }
        const FrameCorpusRecord& record = reader.record();
        const FrameKernelInput& in = record.input;
        const std::size_t kind = static_cast<std::size_t>(in.kind);
        ++all[kind].items;
        all[kind].old_ns += record.old_route_nanoseconds;
        if (in.kind == FrameRouteKind::pixels_other) {
            // What it is: a source or none, its size against its rectangle
            // on the device, the map against the frame's scale, opacity.
            char key[256];
            const double shown_w = in.rect.width * in.map_a;
            const double shown_h = in.rect.height * in.map_d;
            const char* size = "no_source";
            if (!in.source.empty()) {
                if (whole(shown_w - in.source_width) && whole(shown_h - in.source_height) &&
                    std::fabs(shown_w - in.source_width) < 0.5 && std::fabs(shown_h - in.source_height) < 0.5) {
                    size = "own_size";
                } else if (shown_w > in.source_width) {
                    size = "stretched";
                } else {
                    size = "shrunk";
                }
            }
            std::snprintf(key, sizeof key, "%s map_over_frame=%g aligned=%d shaped=%d opaque_byte=%d solid=%d "
                          "replaces=%d one_to_one=%d",
                          size, in.map_a / scale, in.axis_aligned ? 1 : 0, in.shaped_clip ? 1 : 0,
                          in.opacity == 255U ? 1 : 0, in.solid ? 1 : 0, in.replaces ? 1 : 0, in.one_to_one ? 1 : 0);
            ++other[key].items;
            other[key].old_ns += record.old_route_nanoseconds;
            continue;
        }
        if (gui_forms::render::frame::frame_kernel_takes(in)) {
            ++taken[kind].items;
            taken[kind].old_ns += record.old_route_nanoseconds;
            continue;
        }
        Count& count = declined[reason(in)];
        ++count.items;
        count.old_ns += record.old_route_nanoseconds;
    }
    static_cast<void>(std::fclose(file));
    for (std::size_t kind = 0U; kind < all.size(); ++kind) {
        std::printf("kind=%s items=%llu taken=%llu old_ns=%llu taken_old_ns=%llu\n",
                    std::string(kind_name(static_cast<FrameRouteKind>(kind))).c_str(),
                    static_cast<unsigned long long>(all[kind].items), static_cast<unsigned long long>(taken[kind].items),
                    static_cast<unsigned long long>(all[kind].old_ns),
                    static_cast<unsigned long long>(taken[kind].old_ns));
    }
    for (const std::pair<const std::string, Count>& entry : declined) {
        std::printf("declined reason=%s items=%llu old_ns=%llu\n", entry.first.c_str(),
                    static_cast<unsigned long long>(entry.second.items),
                    static_cast<unsigned long long>(entry.second.old_ns));
    }
    for (const std::pair<const std::string, Count>& entry : other) {
        std::printf("pixels_other %s items=%llu old_ns=%llu\n", entry.first.c_str(),
                    static_cast<unsigned long long>(entry.second.items),
                    static_cast<unsigned long long>(entry.second.old_ns));
    }
    return 0;
}
