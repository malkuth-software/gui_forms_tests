// Where prepared text's blocks come from, as one class:
// - making a font bank and an input, opening a session, shaping on its
//   worker and rasterizing a mask take no block from the program's operator
//   new (counted here, except under a sanitizer that keeps its own:
//   support/replaced_operator_new.hpp);
// - nor do the general text engine's registration of a font and its shaping
//   of a text (what resolve returns is the program's, and is not counted);
// - what a rasterization on a ManagedThread run leaves behind, the mask and
//   the faces it returned to the bank's pool, is the process heap's: both are
//   used after the run is killed and its arena is gone.
// Argument: the directory of GUI.Forms' fonts.

#include "gui_forms/allocation/library_memory/library_memory_diagnostics.hpp"
#include "prepared_text_test_support.hpp"
#include "support/replaced_operator_new.hpp"
#include "text_shape_engine.hpp"

#include <stxlib/managed_thread.hpp>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <new>
#include <optional>
#include <string_view>
#include <thread>
#include <vector>

namespace program_allocations {
std::atomic<std::uint64_t> calls{0U};
} // namespace program_allocations

void* gui_forms_tests::replaced_new::allocate(const std::size_t bytes) {
    program_allocations::calls.fetch_add(1U, std::memory_order_relaxed);
    void* const block = std::malloc(bytes == 0U ? 1U : bytes);
    if (block == nullptr) throw std::bad_alloc();
    return block;
}
void gui_forms_tests::replaced_new::release(void* const block) noexcept { std::free(block); }

namespace {
using namespace prepared_test;

constexpr std::string_view sample = "Prepared office text";

std::atomic<std::uint64_t> seam_calls{0U};
bool count_seam(const std::size_t size) noexcept {
    static_cast<void>(size);
    seam_calls.fetch_add(1U, std::memory_order_relaxed);
    return true;
}

// Both counts at one moment.
struct Counts final {
    std::uint64_t program{program_allocations::calls.load(std::memory_order_relaxed)};
    std::uint64_t seam{seam_calls.load(std::memory_order_relaxed)};
};

void require_seam_only(const Counts& before, const Counts& after, const char* const message) {
    require(after.seam > before.seam, message);
    if (gui_forms_tests::replaced_new::measured) require(after.program == before.program, message);
}

void prepared_text_takes_only_seam_blocks(const std::span<const std::byte> bytes) {
    PreparedTextService service{};
    const Counts before_bank{};
    const EncodedFontLease bank = make_bank(service, bytes);
    const Counts after_bank{};
    require_seam_only(before_bank, after_bank, "a font bank is the seam's");
    const PreparedTextKey key = make_key(service, bank, sample);
    {
        const Counts before_input{};
        PrepareInput input{};
        const PreparedTextStatus made = make_input(service, key, sample, input);
        const Counts after_input{};
        require(made == PreparedTextStatus::success, "input");
        require_seam_only(before_input, after_input, "an input is the seam's");
    }
    const Counts before_session{};
    std::unique_ptr<PreparedTextSession> session{};
    const PreparedTextStatus opened = service.open_session(bank, nullptr, session);
    const Counts after_session{};
    require(opened == PreparedTextStatus::success, "session");
    require_seam_only(before_session, after_session, "a session is the seam's");
    PreparedTextLayout layout{};
    prepare(service, *session, key, sample, layout);
    const Counts after_shaping{};
    // From the opening: the worker makes its engine on its own time.
    require_seam_only(before_session, after_shaping, "the worker's engine and its shaping are the seam's");
    // The first rasterization: it makes the pool's set and opens its faces.
    const Counts before_mask{};
    GrayTextMask mask{};
    const PreparedTextStatus drawn = rasterize_prepared_text(layout, layout.authority(), mask);
    const Counts after_mask{};
    require(drawn == PreparedTextStatus::success && mask.width() != 0U, "mask");
    require_seam_only(before_mask, after_mask, "a mask is the seam's");
}

// Latin around two Hebrew letters: several directional runs.
void general_shaping_takes_only_seam_blocks(const std::span<const std::byte> bytes) {
    constexpr std::string_view mixed = "Office text \xD7\x90\xD7\x91 and 12 more words";
    const Counts before_engine{};
    render::text::TextShapeEngine engine{};
    const std::optional<FontFaceId> face = engine.register_typeface(FontRole::content, 400U, false, bytes);
    const Counts after_engine{};
    require(face.has_value(), "the engine takes the font");
    require_seam_only(before_engine, after_engine, "an engine, its face and its copy of the font are the seam's");
    FontSpec font{};
    font.role = FontRole::content;
    const Counts before_shape{};
    const render::text::ShapedText shaped = engine.shape(mixed, font);
    const Counts after_shape{};
    require(shaped.runs.size() > 1U, "the text is shaped in several runs");
    require_seam_only(before_shape, after_shape, "a shaping is the seam's");
}

// A rasterization on a run that is then killed.
struct RunRaster final {
    const PreparedTextLayout* layout{};
    GrayTextMask mask{};
    std::atomic<int> reached{0};
};

void rasterizes_on_a_run(const stxlib::StopSignal& stop, void* const context) noexcept {
    static_cast<void>(stop);
    RunRaster& work = *static_cast<RunRaster*>(context);
    try {
        const PreparedTextStatus drawn = rasterize_prepared_text(*work.layout, (*work.layout).authority(), work.mask);
        work.reached.store(drawn == PreparedTextStatus::success ? 1 : 2, std::memory_order_release);
    } catch (...) {
        work.reached.store(2, std::memory_order_release);
    }
    // At a safe point: the run is reclaimed, its arena with it.
    for (;;) static_cast<void>(stxlib::ManagedThread::stop_point());
}

void a_killed_run_leaves_its_mask_and_faces_whole(const std::span<const std::byte> bytes) {
    PreparedTextService service{};
    const EncodedFontLease bank = make_bank(service, bytes);
    std::unique_ptr<PreparedTextSession> session{};
    const PreparedTextStatus opened = service.open_session(bank, nullptr, session);
    require(opened == PreparedTextStatus::success, "session");
    PreparedTextLayout layout{};
    prepare(service, *session, make_key(service, bank, sample), sample, layout);
    RunRaster work{};
    work.layout = &layout;
    stxlib::ManagedThread thread{};
    require(thread.start(&rasterizes_on_a_run, &work, stxlib::ManagedThreadBudget{}).succeeded(), "the run starts");
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (work.reached.load(std::memory_order_acquire) == 0) {
        require(std::chrono::steady_clock::now() < deadline, "the run rasterizes");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    thread.condemn();
    while (!thread.reclaimed()) {
        require(std::chrono::steady_clock::now() < deadline, "the run is reclaimed");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    require(work.reached.load(std::memory_order_acquire) == 1, "the run's rasterization succeeds");
    // Drawn here with the set the run filled and returned to the pool.
    GrayTextMask again{};
    const PreparedTextStatus drawn = rasterize_prepared_text(layout, layout.authority(), again);
    require(drawn == PreparedTextStatus::success, "the pool's faces draw after the run");
    const std::span<const std::uint8_t> first = work.mask.pixels();
    const std::span<const std::uint8_t> second = again.pixels();
    require(!first.empty() && std::equal(first.begin(), first.end(), second.begin(), second.end()),
            "the run's mask and the next are the same");
    work.mask = GrayTextMask{};
    require(thread.diagnostics().late_releases_dropped == 0U, "no block of the mask was the run's arena's");
}

} // namespace

int main(const int argument_count, const char* const* const arguments) {
    static_cast<void>(gui_forms_tests::replaced_new::unmeasured("the program's operator new calls"));
    gui_forms::detail::set_library_allocation_observer(&count_seam);
    try {
        require(argument_count == 2, "the font directory is the argument");
        const std::vector<std::byte> bytes = read_font(arguments[1]);
        prepared_text_takes_only_seam_blocks(bytes);
        general_shaping_takes_only_seam_blocks(bytes);
        a_killed_run_leaves_its_mask_and_faces_whole(bytes);
    } catch (const std::exception& error) {
        std::cerr << "prepared text allocation tests failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "prepared text allocation tests passed\n";
    return 0;
}
