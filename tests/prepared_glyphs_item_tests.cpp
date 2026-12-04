// draw_prepared_text as a glyphs item (LEGACY_INVENTORY R1 stage 1): the
// recorder writes it as glyphs holding the prepared storage
// (GlyphsPayload::prepared), Generate's default draws it from the payload
// through draw_prepared_text, and a layout no longer current is reported
// stale per batch item, as replaying the recorded call reported it.
// - the item reads back with the layout's storage, its baseline and colour;
// - drawn from the payload on the CPU raster it gives the pixels of the
//   call drawn straight (bound 0: the same call with the same layout,
//   authority, baseline and colour, under an identity placement);
// - once the session is cancelled, Painter::draw_frame's default marks the
//   item stale (FrameBatch::stale) and Generate answers stale, while the
//   current layout drew with no mark.

#include "prepared_text_test_support.hpp"
#include "src/core/display/chunk/display_chunk.hpp"
#include "src/core/display/frame_plan/generate_paint_item.hpp"
#include "src/core/display/paint_list/paint_list.hpp"
#include "src/core/display/paint_list/paint_list_writer.hpp"
#include "src/core/display/recording_painter/recording_painter.hpp"
#include "src/core/text/prepared/prepared_storage.hpp"
#include "src/render/skia/raster/skia_raster.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <span>
#include <vector>

namespace {
using namespace gui_forms;
using gui_forms::render::SkiaRaster;
using prepared_test::require;

const Size frame_size{180.0, 64.0};
const Point baseline{12.0, 32.0};
const Color ink{0, 0, 0, 255};

struct Fixture final {
    PreparedTextService service{};
    EncodedFontLease bank{};
    std::unique_ptr<PreparedTextSession> session{};
    PreparedTextLayout layout{};
    explicit Fixture(const std::span<const std::byte> bytes) {
        bank = prepared_test::make_bank(service, bytes);
        const PreparedTextStatus status = service.open_session(bank, nullptr, session);
        require(status == PreparedTextStatus::success, "session opens");
        const PreparedTextKey key = prepared_test::make_key(service, bank, "Prepared glyphs");
        prepared_test::prepare(service, *session, key, "Prepared glyphs", layout);
    }
    ~Fixture() {
        if (session) {
            (*session).begin_close();
            (*session).join_and_release();
        }
    }
    Fixture(const Fixture&) = delete;
    Fixture& operator=(const Fixture&) = delete;
};

// Opens a prepared frame on `raster`, filled white.
void open_white(SkiaRaster& raster) {
    DamageRegion damage{};
    const PreparedTextStatus status = raster.begin_prepared_frame(frame_size, 1.0, damage);
    require(status == PreparedTextStatus::success, "candidate begins");
    raster.fill_rect(Rect{0.0, 0.0, frame_size.width, frame_size.height}, Color{255, 255, 255, 255});
}

// Commits the frame and copies the front.
std::vector<std::uint8_t> commit_and_read(SkiaRaster& raster) {
    raster.end_frame();
    const PreparedTextStatus status = raster.commit_prepared_frame({1, 1});
    require(status == PreparedTextStatus::success, "candidate commits");
    const std::uint8_t* const pixels = static_cast<const std::uint8_t*>(raster.pixels());
    require(pixels != nullptr, "front exists");
    std::vector<std::uint8_t> copied(pixels, pixels + raster.byte_size());
    return copied;
}

void item_reads_back_and_draws_the_call(Fixture& fixture) {
    detail::RecordingPainter recorder{};
    const PreparedTextPaintResult recorded =
        recorder.draw_prepared_text(fixture.layout, fixture.layout.authority(), baseline, ink);
    require(recorded.status == PreparedTextStatus::success, "the call records");
    const std::shared_ptr<const detail::DisplayChunk> chunk =
        recorder.finish(1U, PaintPlane::control, Rect{0.0, 0.0, frame_size.width, frame_size.height});
    const detail::PaintList& list = (*chunk).paint_list();
    require(list.size() == 1U && list.item(0U).kind == detail::PaintItemKind::glyphs &&
                list.count_of(detail::PaintItemKind::legacy) == 0U,
            "a prepared text is one glyphs item, not a legacy range");
    const detail::GlyphsPayload& glyphs = list.glyphs(list.item(0U));
    require(glyphs.prepared != nullptr && glyphs.prepared == detail::PreparedTextAccess::layout(fixture.layout),
            "holding the layout's prepared storage");
    require(glyphs.origin == baseline && glyphs.color == ink, "at its baseline, in its colour");

    SkiaRaster drawn{};
    open_white(drawn);
    bool stale = false;
    require(detail::generate_paint_item(drawn, list, list.item(0U), 1.0, stale) && !stale,
            "Generate draws the current layout");
    const std::vector<std::uint8_t> from_item = commit_and_read(drawn);
    SkiaRaster reference{};
    open_white(reference);
    const PreparedTextPaintResult direct =
        reference.draw_prepared_text(fixture.layout, fixture.layout.authority(), baseline, ink);
    require(direct.status == PreparedTextStatus::success, "the call draws");
    const std::vector<std::uint8_t> from_call = commit_and_read(reference);
    require(from_item.size() == from_call.size(), "same sizes");
    bool inked = false;
    for (const std::uint8_t value : from_call) {
        if (value != 255U) inked = true;
    }
    require(inked, "the call inks");
    require(from_item == from_call, "the item draws the call's pixels exactly");
}

// One paint item of `chunk` drawn by Painter::draw_frame's default into a
// recorder; the batch's stale byte for it.
std::uint8_t draw_frame_stale(const detail::DisplayChunk& chunk) {
    std::array<FrameBatchItem, 1U> items{};
    items[0].kind = FrameBatchItemKind::paint_item;
    items[0].chunk = &chunk;
    items[0].paint_index = 0U;
    items[0].clip = Rect{0.0, 0.0, frame_size.width, frame_size.height};
    items[0].local_clip = items[0].clip;
    std::array<std::uint8_t, 1U> stale{};
    FrameGenerateCounts counts{};
    FrameBatch batch{};
    batch.items = std::span<const FrameBatchItem>(items.data(), items.size());
    batch.stale = std::span<std::uint8_t>(stale.data(), stale.size());
    batch.generated = &counts;
    detail::RecordingPainter target{};
    Painter& painter = target;
    static_cast<void>(painter.Painter::draw_frame(batch));
    require(counts.by_call_items == 0U, "drawn from its payload, not by a call");
    return stale[0];
}

void stale_layout_is_reported(Fixture& fixture) {
    detail::RecordingPainter recorder{};
    static_cast<void>(recorder.draw_prepared_text(fixture.layout, fixture.layout.authority(), baseline, ink));
    const std::shared_ptr<const detail::DisplayChunk> recorded =
        recorder.finish(1U, PaintPlane::control, Rect{0.0, 0.0, frame_size.width, frame_size.height});
    const detail::PaintList& source = (*recorded).paint_list();
    require(source.size() == 1U && source.item(0U).kind == detail::PaintItemKind::glyphs, "a glyphs item");
    // The payload written again with no recorded call behind it, so the
    // default draws it from the payload.
    detail::DisplayChunk chunk(2U, PaintPlane::control, Rect{0.0, 0.0, frame_size.width, frame_size.height},
                               detail::DisplayCommandList{});
    {
        detail::PaintListWriter writer(chunk.writable_paint_list(), PaintPlane::control);
        const detail::GlyphsPayload& glyphs = source.glyphs(source.item(0U));
        require(writer.emit_glyphs(detail::PaintPlacement{}, glyphs.rect, glyphs), "the glyphs again");
        require(writer.finish(), "closed");
    }
    require(chunk.paint_list().source_command(0U) == detail::no_paint_index, "no call behind it");
    require(draw_frame_stale(chunk) == 0U, "a current layout draws with no stale mark");
    (*fixture.session).cancel();
    require(draw_frame_stale(chunk) == 1U, "a cancelled layout marks its batch item stale");
    detail::RecordingPainter target{};
    bool stale = false;
    require(detail::generate_paint_item(target, chunk.paint_list(), chunk.paint_list().item(0U), 1.0, stale) && stale,
            "Generate answers drawn and stale");
    require(!detail::generate_paint_item(target, chunk.paint_list(), chunk.paint_list().item(0U), 1.0),
            "with no stale report it counts as not drawn");
}

} // namespace

int main(const int argc, char** const argv) {
    try {
        require(argc == 2, "font directory required");
        const std::vector<std::byte> bytes = prepared_test::read_font(std::filesystem::path(argv[1]));
        {
            Fixture fixture(bytes);
            item_reads_back_and_draws_the_call(fixture);
        }
        {
            Fixture fixture(bytes);
            stale_layout_is_reported(fixture);
        }
        std::cout << "prepared glyphs item checks passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
