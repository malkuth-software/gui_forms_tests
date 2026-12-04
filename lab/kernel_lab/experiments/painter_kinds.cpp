// The painter kinds in a corpus (README.md, "Experiments"): per route kind,
// the items and how many the kernel takes; then each gradient's and each
// shadow's input on one line, and each glyphs item's box, so a coder sees
// what the kernels for them must cover. Usage: painter_kinds <corpus file>.

#include "kernel_lab.hpp"

#include <array>
#include <cstdio>

namespace {
using gui_forms::render::frame::FrameRouteKind;
using gui_forms_tests::kernel_lab::kind_name;

void print_gradient(const gui_forms::render::frame::FrameCorpusRecord& record) {
    const gui_forms::render::frame::FrameKernelInput& in = record.input;
    std::printf("gradient kind=%d spread=%d stops=%zu map=(%g,%g,%g,%g) aligned=%d shaped=%d rect=(%g,%g,%g,%g)"
                " radii=(%g,%g,%g,%g) verbs=%zu start=(%g,%g) end=(%g,%g) radius=%g focal=%g area=%lldx%lld old_ns=%llu",
                static_cast<int>(in.gradient), static_cast<int>(in.spread), in.stops.size(), in.map_a, in.map_d,
                in.map_e, in.map_f, in.axis_aligned ? 1 : 0, in.shaped_clip ? 1 : 0, in.rect.x, in.rect.y,
                in.rect.width, in.rect.height, in.radii.top_left, in.radii.top_right, in.radii.bottom_right,
                in.radii.bottom_left, in.verbs.size(), in.gradient_start.x, in.gradient_start.y, in.gradient_end.x,
                in.gradient_end.y, in.gradient_radius, in.focal_radius,
                static_cast<long long>(record.area.right - record.area.left),
                static_cast<long long>(record.area.bottom - record.area.top),
                static_cast<unsigned long long>(record.old_route_nanoseconds));
    for (const gui_forms::GradientStop& stop : in.stops) {
        std::printf(" %g:%u,%u,%u,%u", stop.offset, stop.color.red, stop.color.green, stop.color.blue, stop.color.alpha);
    }
    std::printf("\n");
}

void print_shadow(const gui_forms::render::frame::FrameCorpusRecord& record) {
    const gui_forms::render::frame::FrameKernelInput& in = record.input;
    std::printf("shadow inset=%d map=(%g,%g,%g,%g) aligned=%d shaped=%d rect=(%g,%g,%g,%g) radii=(%g,%g,%g,%g)"
                " offset=(%g,%g) blur=%g spread=%g colour=%u,%u,%u,%u clip=(%g,%g,%g,%g) area=%lldx%lld old_ns=%llu\n",
                in.inset ? 1 : 0, in.map_a, in.map_d, in.map_e, in.map_f, in.axis_aligned ? 1 : 0,
                in.shaped_clip ? 1 : 0, in.rect.x, in.rect.y, in.rect.width, in.rect.height, in.radii.top_left,
                in.radii.top_right, in.radii.bottom_right, in.radii.bottom_left, in.shadow_offset.x,
                in.shadow_offset.y, in.shadow_blur, in.shadow_spread, in.colour.red, in.colour.green, in.colour.blue,
                in.colour.alpha, in.clip.x, in.clip.y, in.clip.width, in.clip.height,
                static_cast<long long>(record.area.right - record.area.left),
                static_cast<long long>(record.area.bottom - record.area.top),
                static_cast<unsigned long long>(record.old_route_nanoseconds));
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::FILE* const file = std::fopen(argv[1], "rb");
    if (file == nullptr) return 2;
    gui_forms::render::frame::FrameCorpusReader reader(
        gui_forms::render::frame::FrameCorpusSource{&gui_forms_tests::kernel_lab::read_file, file});
    std::array<std::uint64_t, gui_forms::render::frame::frame_route_kind_count> items{};
    std::array<std::uint64_t, gui_forms::render::frame::frame_route_kind_count> taken{};
    std::array<std::uint64_t, gui_forms::render::frame::frame_route_kind_count> old_ns{};
    for (;;) {
        const gui_forms::render::frame::FrameCorpusRead read = reader.next();
        if (read == gui_forms::render::frame::FrameCorpusRead::end) break;
        if (read == gui_forms::render::frame::FrameCorpusRead::malformed) return 2;
        if (read == gui_forms::render::frame::FrameCorpusRead::frame) continue;
        const gui_forms::render::frame::FrameCorpusRecord& record = reader.record();
        const std::size_t kind = static_cast<std::size_t>(record.input.kind);
        ++items[kind];
        if (record.route == gui_forms::render::frame::FrameRoute::kernel && record.kernel_takes) ++taken[kind];
        old_ns[kind] += record.old_route_nanoseconds;
        if (record.input.kind == FrameRouteKind::gradient) print_gradient(record);
        if (record.input.kind == FrameRouteKind::shadow) print_shadow(record);
        if (record.input.kind == FrameRouteKind::glyphs) {
            std::printf("glyphs map=(%g,%g,%g,%g) rect=(%g,%g,%g,%g) area=%lldx%lld old_ns=%llu\n", record.input.map_a,
                        record.input.map_d, record.input.map_e, record.input.map_f, record.input.rect.x,
                        record.input.rect.y, record.input.rect.width, record.input.rect.height,
                        static_cast<long long>(record.area.right - record.area.left),
                        static_cast<long long>(record.area.bottom - record.area.top),
                        static_cast<unsigned long long>(record.old_route_nanoseconds));
        }
    }
    static_cast<void>(std::fclose(file));
    for (std::size_t kind = 0U; kind < items.size(); ++kind) {
        std::printf("kind=%s items=%llu taken=%llu old_ns=%llu\n",
                    std::string(kind_name(static_cast<FrameRouteKind>(kind))).c_str(),
                    static_cast<unsigned long long>(items[kind]), static_cast<unsigned long long>(taken[kind]),
                    static_cast<unsigned long long>(old_ns[kind]));
    }
    return 0;
}
