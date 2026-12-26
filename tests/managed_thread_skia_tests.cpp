// Skia's process state outlives a killed ManagedThread run (stx_skia's
// process scope, stx_skia/process_scope.hpp, installed by SkiaRaster).
// A run fills what Skia and GUI.Forms keep for the process by drawing
// text and shapes on its own raster: the typeface and glyph caches, Skia's
// resource caches, its singletons and its SkOnce results. The run is
// killed and its arena reclaimed. Then the same drawing runs on the test's
// thread and on a third thread; both must draw, and draw alike. Before the
// scope, the caches pointed into the reclaimed arena: a use after free.
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "skia_raster.hpp"
#include "support/test_paths.hpp"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <stxlib/managed_thread.hpp>
#include <stxlib/stop_token.hpp>
#include <thread>

namespace {

using namespace gui_forms;

constexpr Size picture_size{240.0, 96.0};
constexpr std::size_t picture_rows = 96U;

void require(const bool condition, const char* const message) {
    if (!condition) throw std::runtime_error(message);
}

// What a draw read back: a hash of its pixels and how many are inked.
struct Picture final {
    std::uint64_t hash{};
    std::size_t inked{};
};

// Draws the test's picture on a raster of its own: three runs of text in
// two sizes, and rounded shapes. False when the raster cannot be made.
bool draw_picture(Picture& picture) {
    render::SkiaRaster raster{};
    if (!raster.resize(picture_size, 1.0)) return false;
    if (!raster.register_typeface_file(FontRole::content, 400, false, GUI_FORMS_TEST_CONTENT_FONT)) return false;
    DamageRegion damage;
    damage.add({0.0, 0.0, picture_size.width, picture_size.height});
    raster.begin_frame(damage);
    raster.fill_rounded_rect({4.0, 4.0, 232.0, 88.0}, 9.0, Color{240, 240, 236, 255});
    const FontSpec small{.role = FontRole::content, .size = 13.0};
    const FontSpec large{.role = FontRole::content, .size = 22.0};
    raster.draw_text_utf8(Point{12.0, 26.0}, "Hamburgefonstiv glass", small, Color{20, 20, 24, 255});
    raster.draw_text_utf8(Point{12.0, 56.0}, "quick brown fox jumps", large, Color{30, 60, 120, 255});
    raster.draw_text_utf8(Point{12.0, 82.0}, "0123456789 ,.;:!?", small, Color{120, 30, 30, 255});
    raster.stroke_rounded_rect({2.0, 2.0, 236.0, 92.0}, 11.0, Color{90, 90, 96, 255}, 1.5);
    raster.end_frame();
    const unsigned char* const pixels = static_cast<const unsigned char*>(raster.pixels());
    if (pixels == nullptr) return false;
    const std::size_t bytes = raster.row_bytes() * picture_rows;
    std::uint64_t hash = 1469598103934665603ULL;
    std::size_t inked = 0U;
    for (std::size_t index = 0U; index < bytes; ++index) {
        hash = (hash ^ pixels[index]) * 1099511628211ULL;
        if (index % 4U == 0U && pixels[index] < 200U) inked = inked + 1U;
    }
    picture.hash = hash;
    picture.inked = inked;
    return true;
}

// A draw on a thread of the standard library's.
struct ThirdDraw final {
    Picture picture;
    bool drew{};
};

void draw_on_third_thread(ThirdDraw* const third) noexcept {
    try {
        (*third).drew = draw_picture((*third).picture);
    } catch (...) {
        (*third).drew = false;
    }
}

struct RunDraw final {
    std::atomic<int> reached{0};
};

// The run: draws the picture, says so, then waits at a safe point until it
// is killed.
void draws_then_hangs(const stxlib::StopSignal& stop, void* const context) noexcept {
    static_cast<void>(stop);
    RunDraw& run = *static_cast<RunDraw*>(context);
    try {
        Picture picture;
        if (!draw_picture(picture)) return;
    } catch (...) {
        return;
    }
    run.reached.store(1, std::memory_order_release);
    // At a safe point (Safe points only, stxlib/managed_thread.hpp): a
    // spin outside one is abandoned, never reclaimed, and the reclaim is
    // what this test reads after.
    for (;;) static_cast<void>(stxlib::ManagedThread::stop_point());
}

void skia_caches_outlive_a_killed_run() {
    // test_path keeps each resolved path for the program: resolved here first,
    // on the test's own thread, it is not the run's memory, which the kill
    // takes back.
    require(std::filesystem::exists(GUI_FORMS_TEST_CONTENT_FONT), "the test's font is there");
    RunDraw run;
    stxlib::ManagedThread thread;
    require(thread.start(&draws_then_hangs, &run, stxlib::ManagedThreadBudget{}).succeeded(),
            "the drawing run starts");
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (run.reached.load(std::memory_order_acquire) == 0) {
        require(std::chrono::steady_clock::now() < deadline, "the run draws its picture");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    thread.condemn();
    while (!thread.reclaimed()) {
        require(std::chrono::steady_clock::now() < deadline + std::chrono::seconds(5), "the run is reclaimed");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    Picture here;
    require(draw_picture(here), "the test's thread draws after the kill");
    ThirdDraw other;
    std::thread third(&draw_on_third_thread, &other);
    third.join();
    require(other.drew, "a third thread draws after the kill");
    require(here.inked > 200U, "the picture after the kill is inked");
    require(here.hash == other.picture.hash && here.inked == other.picture.inked,
            "both draws after the kill draw alike");
}

} // namespace

int main() {
    try {
        skia_caches_outlive_a_killed_run();
    } catch (const std::exception& failure) {
        std::cerr << "gui_forms_managed_thread_skia_tests: " << failure.what() << '\n';
        return 1;
    }
    std::cout << "gui_forms_managed_thread_skia_tests passed\n";
    return 0;
}
