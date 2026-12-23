// GUI.Forms' types whose construction does work, made only by name:
// - storage that lends (borrowed_view.hpp) from the plain storage it takes, and
//   a material's colour filter from its matrix.
// And its allocator types, as one class (library_memory.hpp,
// counted_allocator.hpp, text_mask_budget.hpp):
// - each is made from its rebound form by a direct construction, never by a
//   conversion, and never from another family's or another subsystem's;
// - the standard library's node containers and allocate_shared, which rebind
//   it, take every block from the library seam and none from the program's
//   operator new (counted here, except under a sanitizer that keeps its own:
//   support/replaced_operator_new.hpp);
// - text mask storage does the same, reports exactly the bytes it asked for,
//   is std::bad_alloc when refused with its reservation given back, and
//   outlives the ManagedThread run that made it;
// - making a mask's font bank and drawing the mask, on the session's worker
//   too, take no block from the program's operator new
//   (prepared_text_allocation_tests.cpp is prepared text's).
// Argument: the directory of GUI.Forms' fonts.

#include "gui_forms/allocation/counted_allocator/counted_allocator.hpp"
#include "gui_forms/allocation/library_memory/library_memory.hpp"
#include "gui_forms/allocation/library_memory/library_memory_diagnostics.hpp"
#include "gui_forms/borrow/borrowed_view/borrowed_view.hpp"
#include "gui_forms/surface_material/colour_matrix/colour_matrix.hpp"
#include "src/core/text/text_mask/text_mask_state.hpp"
#include "prepared_text_test_support.hpp"
#include "support/replaced_operator_new.hpp"

#include <stxlib/managed_thread.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <list>
#include <map>
#include <memory>
#include <new>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <utility>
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

using gui_forms::AllocationSubsystem;
using gui_forms::LibraryAllocator;
using gui_forms::ProcessAllocator;
using gui_forms::TextMaskBudgetSnapshot;
using gui_forms::TextMaskMetrics;
using gui_forms::detail::CountedAllocator;
using gui_forms::detail::MaskAllocator;
using gui_forms::detail::MaskBootstrapAllocator;
using gui_forms::detail::MaskLedger;
using gui_forms::detail::MaskResource;
using gui_forms::detail::TextMaskStorage;

struct LibraryFamily final {
    template <typename Value>
    using of = LibraryAllocator<Value>;
};
struct ProcessFamily final {
    template <typename Value>
    using of = ProcessAllocator<Value>;
};
template <AllocationSubsystem Subsystem>
struct CountedFamily final {
    template <typename Value>
    using of = CountedAllocator<Value, Subsystem>;
};
struct MaskFamily final {
    template <typename Value>
    using of = MaskAllocator<Value>;
};
struct MaskBootstrapFamily final {
    template <typename Value>
    using of = MaskBootstrapAllocator<Value>;
};

// Within a family: constructible from the rebound form and not convertible
// from it. Across families: not constructible.
template <typename Left, typename Right>
constexpr bool pair_holds() noexcept {
    using Made = typename Left::template of<std::uint64_t>;
    using From = typename Right::template of<char>;
    if constexpr (std::is_same_v<Left, Right>) {
        return std::is_constructible_v<Made, const From&> && !std::is_convertible_v<const From&, Made> &&
            !std::is_convertible_v<From, Made>;
    } else {
        return !std::is_constructible_v<Made, const From&> && !std::is_constructible_v<Made, From>;
    }
}
template <typename Left, typename... Families>
inline constexpr bool holds_against = (pair_holds<Left, Families>() && ...);
template <typename... Families>
inline constexpr bool families_hold = (holds_against<Families, Families...> && ...);

static_assert(families_hold<LibraryFamily, ProcessFamily, CountedFamily<AllocationSubsystem::effects>,
                            CountedFamily<AllocationSubsystem::text_layout>, MaskFamily, MaskBootstrapFamily>,
              "an allocator is made only from its own family, and only explicitly");

// Constructible from its source, whether lent or given up, and not
// convertible from it.
template <typename Made, typename Source>
inline constexpr bool made_only_by_name =
    std::is_constructible_v<Made, const Source&> && std::is_constructible_v<Made, Source> &&
    !std::is_convertible_v<const Source&, Made> && !std::is_convertible_v<Source, Made>;

static_assert(made_only_by_name<gui_forms::MaterialColourFilter, gui_forms::MaterialColourMatrix>,
              "a colour filter is made from a matrix only by name");
using LentVector = gui_forms::detail::LendingVector<int>;
using LentPointer = gui_forms::detail::LendingPointer<int>;
#if GUI_FORMS_CHECKED_BORROWS
static_assert(made_only_by_name<LentVector, std::vector<int>>, "a vector lends only by name");
static_assert(made_only_by_name<LentPointer, int*>, "a pointer lends only by name");
#else
// The ordinary build's names are the plain types, so there is no conversion.
static_assert(std::is_same_v<LentVector, std::vector<int>>, "a lending vector is the vector");
static_assert(std::is_same_v<LentPointer, int*>, "a lending pointer is the pointer");
#endif

void require(const bool condition, const char* const message) {
    if (!condition) throw std::runtime_error(message);
}

// The seam's observer: the bytes asked for, and a refusal while armed.
std::atomic<std::size_t> seam_bytes{0U};
std::atomic<bool> refuse_armed{false};
bool seam_observer(const std::size_t size) noexcept {
    if (refuse_armed.load(std::memory_order_relaxed)) return false;
    seam_bytes.fetch_add(size, std::memory_order_relaxed);
    return true;
}

// The containers that rebind their allocator, each over `allocator`.
template <typename Allocator>
void rebinding_reaches_only_the_seam(const Allocator& allocator, const char* const message) {
    using Pair = std::pair<const int, int>;
    using PairAllocator = typename std::allocator_traits<Allocator>::template rebind_alloc<Pair>;
    const std::uint64_t program_before = program_allocations::calls.load(std::memory_order_relaxed);
    const std::size_t seam_before = seam_bytes.load(std::memory_order_relaxed);
    bool whole = true;
    {
        const PairAllocator pairs(allocator);
        std::list<int, Allocator> items(allocator);
        std::map<int, int, std::less<int>, PairAllocator> ordered(pairs);
        std::unordered_map<int, int, std::hash<int>, std::equal_to<int>, PairAllocator> hashed(pairs);
        for (int index = 0; index < 64; ++index) {
            items.push_back(index);
            ordered.emplace(index, index);
            hashed.emplace(index, index);
        }
        const std::shared_ptr<int> shared = std::allocate_shared<int>(allocator, 64);
        whole = items.size() == 64U && ordered.size() == 64U && hashed.size() == 64U && *shared == 64;
    }
    const std::uint64_t program_after = program_allocations::calls.load(std::memory_order_relaxed);
    require(whole, message);
    require(seam_bytes.load(std::memory_order_relaxed) > seam_before, message);
    if (gui_forms_tests::replaced_new::measured) require(program_after == program_before, message);
}

void every_family_rebinds_on_the_seam() {
    rebinding_reaches_only_the_seam(LibraryAllocator<int>{}, "LibraryAllocator rebinds on the seam");
    rebinding_reaches_only_the_seam(ProcessAllocator<int>{}, "ProcessAllocator rebinds on the seam");
    rebinding_reaches_only_the_seam(CountedAllocator<int, AllocationSubsystem::effects>{},
                                    "CountedAllocator rebinds on the seam");
    const std::shared_ptr<MaskLedger> ledger = gui_forms::detail::make_mask_ledger();
    rebinding_reaches_only_the_seam(MaskAllocator<int>(ledger), "MaskAllocator rebinds on the seam");
    std::size_t reported = 0U;
    rebinding_reaches_only_the_seam(MaskBootstrapAllocator<int>(reported),
                                    "MaskBootstrapAllocator rebinds on the seam");
}

// One mask of 64 by 64 pixels and two lines.
std::shared_ptr<TextMaskStorage> make_storage(const std::shared_ptr<MaskLedger>& ledger) {
    TextMaskMetrics metrics{};
    metrics.width_px = 64;
    metrics.height_px = 64;
    metrics.stride_bytes = 64;
    std::shared_ptr<TextMaskStorage> storage = gui_forms::detail::allocate_mask_storage(ledger, {}, metrics, 2U);
    return storage;
}

void mask_storage_reports_what_it_asks_the_seam_for() {
    const std::uint64_t program_before = program_allocations::calls.load(std::memory_order_relaxed);
    const std::size_t seam_before = seam_bytes.load(std::memory_order_relaxed);
    const std::shared_ptr<MaskLedger> ledger = gui_forms::detail::make_mask_ledger();
    const std::size_t ledger_bytes = seam_bytes.load(std::memory_order_relaxed) - seam_before;
    const TextMaskBudgetSnapshot bare = (*ledger).snapshot();
    std::shared_ptr<TextMaskStorage> storage = make_storage(ledger);
    const std::size_t all_bytes = seam_bytes.load(std::memory_order_relaxed) - seam_before;
    const std::uint64_t program_after = program_allocations::calls.load(std::memory_order_relaxed);
    const TextMaskBudgetSnapshot held = (*ledger).snapshot();
    storage.reset();
    const TextMaskBudgetSnapshot emptied = (*ledger).snapshot();
    require(bare.metadata.live == ledger_bytes && bare.metadata.reserved == 0U,
            "the ledger charges its own block exactly");
    require(held.metadata.live + held.coverage.live == all_bytes, "the live bytes are those asked of the seam");
    require(held.coverage.live == 64U * 64U && held.metadata.reserved == 0U && held.coverage.reserved == 0U,
            "the pixels are charged exactly");
    require(emptied.metadata.live == ledger_bytes && emptied.coverage.live == 0U && emptied.masks.live == 0U,
            "a released mask gives back every byte");
    if (gui_forms_tests::replaced_new::measured) {
        require(program_after == program_before, "mask storage never reaches the program's operator new");
    }
}

void a_refused_mask_block_abandons_its_reservation() {
    const std::shared_ptr<MaskLedger> ledger = gui_forms::detail::make_mask_ledger();
    const TextMaskBudgetSnapshot before = (*ledger).snapshot();
    MaskAllocator<std::uint64_t> allocator(ledger, MaskResource::coverage);
    bool block_refused = false;
    bool storage_refused = false;
    bool ledger_refused = false;
    refuse_armed.store(true, std::memory_order_relaxed);
    try {
        static_cast<void>(allocator.allocate(7U));
    } catch (const std::bad_alloc&) {
        block_refused = true;
    }
    try {
        static_cast<void>(make_storage(ledger));
    } catch (const std::bad_alloc&) {
        storage_refused = true;
    }
    try {
        static_cast<void>(gui_forms::detail::make_mask_ledger());
    } catch (const std::bad_alloc&) {
        ledger_refused = true;
    }
    refuse_armed.store(false, std::memory_order_relaxed);
    require(block_refused && storage_refused && ledger_refused, "a refused mask block is std::bad_alloc");
    const TextMaskBudgetSnapshot after = (*ledger).snapshot();
    require(after.coverage.live == before.coverage.live && after.coverage.reserved == 0U &&
                after.metadata.live == before.metadata.live && after.metadata.reserved == 0U &&
                after.masks.live == 0U && after.masks.reserved == 0U,
            "a refusal leaves nothing charged");
}

// What a managed run fills and the owner reads after the run is gone.
struct MaskFills final {
    std::atomic<int> reached{0};
    std::shared_ptr<MaskLedger> ledger{};
    std::shared_ptr<TextMaskStorage> storage{};
};

void fills_masks(const stxlib::StopSignal& stop, void* const context) noexcept {
    static_cast<void>(stop);
    MaskFills& fills = *static_cast<MaskFills*>(context);
    try {
        fills.ledger = gui_forms::detail::make_mask_ledger();
        fills.storage = make_storage(fills.ledger);
        for (std::uint8_t& pixel : (*fills.storage).pixels) pixel = 0x5AU;
    } catch (...) {
        return;
    }
    fills.reached.store(1, std::memory_order_release);
    // At a safe point: the run is reclaimed, its arena with it.
    for (;;) static_cast<void>(stxlib::ManagedThread::stop_point());
}

void mask_storage_outlives_a_killed_run() {
    MaskFills fills{};
    stxlib::ManagedThread thread{};
    require(thread.start(&fills_masks, &fills, stxlib::ManagedThreadBudget{}).succeeded(), "the filling run starts");
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (fills.reached.load(std::memory_order_acquire) == 0) {
        require(std::chrono::steady_clock::now() < deadline, "the run fills its masks");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    thread.condemn();
    while (!thread.reclaimed()) {
        require(std::chrono::steady_clock::now() < deadline, "the run is reclaimed");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    bool whole = (*fills.storage).pixels.size() == 64U * 64U && (*fills.storage).lines.size() == 2U;
    for (const std::uint8_t pixel : (*fills.storage).pixels) whole = whole && pixel == 0x5AU;
    require(whole, "a mask made on a killed run reads whole");
    fills.storage.reset();
    const TextMaskBudgetSnapshot emptied = (*fills.ledger).snapshot();
    require(emptied.coverage.live == 0U && emptied.masks.live == 0U, "and its ledger still counts its release");
    fills.ledger.reset();
    require(thread.diagnostics().late_releases_dropped == 0U, "no mask block was the run's arena's");
}

// Opening the session and drawing are counted from the opening: the worker
// starts on its own time.
void a_mask_is_drawn_from_the_seam(const std::filesystem::path& fonts) {
    const std::vector<std::byte> bytes = prepared_test::read_font(fonts);
    const std::array<gui_forms::PreparedFontSource, 1> sources{{{.encoded = bytes}}};
    gui_forms::TextMaskService service{};
    gui_forms::EncodedFontLease bank{};
    const std::uint64_t before_bank = program_allocations::calls.load(std::memory_order_relaxed);
    gui_forms::TextMaskResult result = service.create_font_bank(sources, bank);
    const std::uint64_t after_bank = program_allocations::calls.load(std::memory_order_relaxed);
    require(result.status == gui_forms::TextMaskStatus::success, "the mask's bank is made");
    const std::uint64_t before_session = program_allocations::calls.load(std::memory_order_relaxed);
    std::unique_ptr<gui_forms::TextMaskSession> session{};
    result = service.open_session(nullptr, session);
    const std::uint64_t after_session = program_allocations::calls.load(std::memory_order_relaxed);
    require(result.status == gui_forms::TextMaskStatus::success, "the mask session opens");
    gui_forms::TextMaskRequestId id{};
    result = (*session).submit(bank, {.utf8 = "Mask of two words"}, id);
    require(result.status == gui_forms::TextMaskStatus::success, "the mask is asked for");
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while ((*session).snapshot().completed == 0U) {
        require(std::chrono::steady_clock::now() < deadline, "the mask is drawn");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    gui_forms::TextMaskLease mask{};
    result = (*session).take(id, mask);
    const std::uint64_t after_mask = program_allocations::calls.load(std::memory_order_relaxed);
    require(result.status == gui_forms::TextMaskStatus::success, "the mask is taken");
    (*session).join_and_release();
    if (gui_forms_tests::replaced_new::measured) {
        require(after_bank == before_bank, "a mask's font bank never reaches the program's operator new");
        require(after_session == before_session, "opening a mask session never reaches the program's operator new");
        require(after_mask == before_session, "drawing a mask never reaches the program's operator new");
    }
}

} // namespace

int main(const int argument_count, const char* const* const arguments) {
    static_cast<void>(gui_forms_tests::replaced_new::unmeasured("the program's operator new calls"));
    gui_forms::detail::set_library_allocation_observer(&seam_observer);
    try {
        every_family_rebinds_on_the_seam();
        mask_storage_reports_what_it_asks_the_seam_for();
        a_refused_mask_block_abandons_its_reservation();
        mask_storage_outlives_a_killed_run();
        require(argument_count == 2, "the font directory is the argument");
        a_mask_is_drawn_from_the_seam(arguments[1]);
    } catch (const std::exception& error) {
        std::cerr << "allocator family tests failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "allocator family tests passed\n";
    return 0;
}
