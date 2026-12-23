#include "page_tests.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/engine/part_table/engine_part_table.hpp"
#include "gui_forms/types/part_raster/part_raster.hpp"
#include "src/controls/gallery/raster_reuse.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <string_view>

// The raster reuse the states-and-diagnostics page shows
// (src/controls/gallery/raster_reuse.hpp), held on every Controls page to a
// count of its own over the engine's part table. The test hunts a read-out
// that counts a shared raster twice, a part of another page, or a row that
// names no separate rasters.
namespace gallery_pages_tests {

namespace {

// A second count of a page's rasters, by a set instead of a sort.
struct CountedRasters final {
    std::size_t parts{};
    std::size_t bytes{};
    std::uint64_t draws_served{};
    std::set<const PartRaster*> storages{};
};

CountedRasters count_rasters(Window& window, const Control& page) {
    CountedRasters counted{};
    const EnginePartTable& table = window.engine_parts();
    for (std::size_t slot = 0U; slot < table.slot_count(); ++slot) {
        const EnginePartRecord* const record = table.record_in_slot(slot);
        if (record == nullptr) continue;
        const Control::Ptr control = window.find((*record).control);
        const bool on_page = control != nullptr && (control.get() == &page || page.contains(*control));
        if (!on_page) continue;
        counted.draws_served += (*record).raster_hits;
        if (!(*record).cached || !(*(*record).cached).raster) continue;
        const PartRaster& raster = *(*(*record).cached).raster;
        const PartRaster& storage = raster.sliced() ? *raster.slice_reference() : raster;
        ++counted.parts;
        if (counted.storages.insert(&storage).second) counted.bytes += storage.held_bytes();
    }
    return counted;
}

void check_rows(const gallery::RasterReuse& reuse, const std::string& page) {
    std::size_t rasters = 0U;
    std::size_t bytes = 0U;
    bool first = true;
    for (const gallery::SeparateRasters& row : reuse.separate.view()) {
        require(!row.kind.empty() && !row.part.empty() && row.extent.width > 0U && row.extent.height > 0U,
                (page + ": a row names its control, part and size").c_str());
        require(row.controls > 1U && row.rasters > 1U && row.pictures >= 1U && row.pictures <= row.rasters,
                (page + ": a row stands for several controls whose parts hold separate rasters").c_str());
        require(first || row.bytes <= bytes, (page + ": the rows come most bytes first").c_str());
        first = false;
        bytes = row.bytes;
        rasters += row.rasters;
    }
    require(reuse.separate.empty() || rasters <= reuse.parts,
            (page + ": the rows hold no more rasters than the page has parts").c_str());
}

} // namespace

void test_raster_reuse() {
    std::unique_ptr<Window> owned = gallery::make_gallery(gallery::GalleryProgram::controls);
    Window& window = *owned;
    const Size size = window.client_size();
    const Rect whole{0.0, 0.0, size.width, size.height};
    std::size_t pages_with_rasters = 0U;
    for (const gallery::GalleryPageSpec& page : gallery::gallery_controls_pages) {
        const std::string id(page.id);
        select_page(window, page.id);
        const Control::Ptr surface = window.find(std::string(gallery::surface_id_prefix) + id);
        require(surface != nullptr, ("the page has a surface: " + id).c_str());
        CountingPainter painter;
        static_cast<void>(window.paint(painter, whole));
        static_cast<void>(window.paint(painter, whole));
        const gallery::RasterReuse reuse = gallery::read_raster_reuse(window.engine_parts(), surface);
        const CountedRasters counted = count_rasters(window, *surface);
        require(reuse.parts == counted.parts && reuse.rasters == counted.storages.size() &&
                    reuse.bytes == counted.bytes && reuse.draws_served == counted.draws_served,
                ("the read-out counts the page's parts, rasters, bytes and served draws: " + id).c_str());
        if (reuse.rasters != 0U) ++pages_with_rasters;
        check_rows(reuse, id);
        // The states page reads the page shown before it.
        if (page.id == "states-and-diagnostics") continue;
        select_page(window, "states-and-diagnostics");
        const std::shared_ptr<Label> summary =
            std::dynamic_pointer_cast<Label>(window.find("gallery.states.reuse.summary"));
        require(summary != nullptr && (*summary).text.read().starts_with(std::string(page.title) + ": "),
                ("the states page names the page last shown: " + id).c_str());
    }
    require(pages_with_rasters != 0U, "the Controls pages draw through part rasters");
}

} // namespace gallery_pages_tests
