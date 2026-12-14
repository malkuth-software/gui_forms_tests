// VectorDrawing's text input (VectorText), by its class: a read depends on
// its bytes and options only, never on process state. Each file with text
// (families, weights, a style, positions, a rotation, textLength and a
// textPath) is read with the bundled faces before any host font set
// exists, while the embedded pack's shared set is held, while a set read
// from the font directory is held, and after both are released; every read
// must be the same picture, and through VectorDocument and an item read
// too. The same text with VectorText::skipped, or as an icon, draws none
// of it and counts it; a supplied face outlines every run with that face.

#include "gui_forms/resources/vector_drawing/vector_drawing.hpp"
#include "src/core/resources/fonts/bundled_font_set.hpp"
#include "src/render/skia/executor/sealed_pages.hpp"
#include "support/test_paths.hpp"

#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;
using gui_forms::detail::BundledFontLocation;
using gui_forms::detail::BundledFontSet;
using gui_forms::detail::SealedPageFunctions;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

SealedPageFunctions platform_pages() {
#if defined(_WIN32)
    const SealedPageFunctions pages = gui_forms::host::windows_sealed_pages();
#else
    const SealedPageFunctions pages = gui_forms::host::posix_sealed_pages();
#endif
    return pages;
}

constexpr std::string_view texts[]{
    "<svg xmlns='http://www.w3.org/2000/svg' width='120' height='40'>"
    "<text id='t' x='4' y='24' font-family='sans-serif' font-size='16'>Hamburgefons</text></svg>",
    "<svg xmlns='http://www.w3.org/2000/svg' width='120' height='60'>"
    "<g id='g' font-family='serif' font-weight='bold'><text x='60' y='20' text-anchor='middle'>Centre"
    "<tspan id='s' font-style='italic' dx='3' dy='4'>slanted</tspan></text>"
    "<text x='4' y='50' font-family='monospace' letter-spacing='1' word-spacing='4'>mono  spaced</text></g></svg>",
    "<svg xmlns='http://www.w3.org/2000/svg' width='160' height='80'>"
    "<text id='r' x='10 20 30 40' y='30' rotate='0 15 30' font-size='14'>Turn</text>"
    "<text id='l' x='10' y='60' textLength='120' lengthAdjust='spacingAndGlyphs' font-size='12'>stretched</text>"
    "</svg>",
    "<svg xmlns='http://www.w3.org/2000/svg' xmlns:xlink='http://www.w3.org/1999/xlink' width='200' height='100'>"
    "<defs><path id='arc' d='M10 80 Q100 0 190 80'/></defs>"
    "<text id='p' font-size='14'><textPath xlink:href='#arc' startOffset='10%'>along the arc</textPath></text>"
    "</svg>",
};

constexpr std::string_view ids[]{"t", "s", "r", "p"};

std::span<const std::byte> bytes_of(const std::string_view text) {
    const std::span<const std::byte> bytes = std::as_bytes(std::span<const char>(text.data(), text.size()));
    return bytes;
}

// Every file's reads now: whole by read(), whole through a document, and
// its item.
struct Reads final {
    std::vector<std::shared_ptr<const VectorDrawing>> whole{};
    std::vector<std::shared_ptr<const VectorDrawing>> documents{};
    std::vector<std::shared_ptr<const VectorDrawing>> items{};
};

Reads read_all() {
    Reads reads{};
    std::size_t index = 0U;
    for (const std::string_view text : texts) {
        const VectorReadResult whole = VectorDrawing::read(bytes_of(text));
        require(whole.drawing != nullptr, "a text file reads");
        require((*whole.drawing).has_text() && !(*whole.drawing).skipped_content(),
                "the bundled faces outline every run");
        reads.whole.push_back(whole.drawing);
        const VectorDocumentResult opened = VectorDocument::open(bytes_of(text));
        require(opened.document != nullptr, "a text file opens as a document");
        reads.documents.push_back((*opened.document).drawing());
        const VectorReadResult item = (*opened.document).item(ids[index]);
        require(item.drawing != nullptr, "a text item reads");
        reads.items.push_back(item.drawing);
        ++index;
    }
    return reads;
}

void require_same(const Reads& first, const Reads& second, const char* message) {
    for (std::size_t index = 0U; index < first.whole.size(); ++index) {
        const bool same = (*first.whole[index]).same_picture(*second.whole[index]) &&
                          (*first.documents[index]).same_picture(*second.documents[index]) &&
                          (*first.items[index]).same_picture(*second.items[index]) &&
                          (*first.whole[index]).same_picture(*first.documents[index]);
        if (!same) std::cerr << "  file " << index << '\n';
        require(same, message);
    }
}

void reads_do_not_depend_on_host_fonts() {
    require(gui_forms::detail::active_svg_fonts() == nullptr, "no host font set is open at the start");
    const Reads before = read_all();
    {
        BundledFontLocation embedded{};
        embedded.source = gui_forms::BundledFontSource::embedded_pack;
        const std::shared_ptr<BundledFontSet> held =
            gui_forms::detail::shared_bundled_font_set(embedded, platform_pages());
        require(held != nullptr && gui_forms::detail::active_svg_fonts() != nullptr, "the pack's set is active");
        require_same(before, read_all(), "a held embedded set changes no read");
    }
    {
        const std::shared_ptr<BundledFontSet> held =
            gui_forms::detail::shared_bundled_font_set(GUI_FORMS_TEST_FONT_DIRECTORY, platform_pages());
        require(held != nullptr && gui_forms::detail::active_svg_fonts() != nullptr, "the directory's set is active");
        require_same(before, read_all(), "a held directory set changes no read");
    }
    require_same(before, read_all(), "released sets change no read");
}

void skipped_and_supplied_text() {
    VectorReadOptions skipping{};
    skipping.text = VectorText::skipped;
    for (const std::string_view text : texts) {
        const VectorReadResult skipped = VectorDrawing::read(bytes_of(text), {}, skipping);
        const VectorReadResult icon = VectorDrawing::read(bytes_of(text), true);
        require(skipped.drawing != nullptr && (*skipped.drawing).draw_count() == 0U &&
                    (*skipped.drawing).skipped_summary().find("text") != std::string::npos,
                "skipped text draws nothing and is counted");
        require(icon.drawing != nullptr && (*icon.drawing).draw_count() == 0U && (*icon.drawing).has_text(),
                "an icon read skips its text");
    }
    // One face for every run: the bundled sans face read from disk.
    const std::filesystem::path file = std::filesystem::path(GUI_FORMS_TEST_FONT_DIRECTORY) / "Carlito-Regular.ttf";
    std::ifstream stream(file, std::ios::binary);
    const std::vector<char> face{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    if (face.empty()) {
        std::cout << "  no Carlito-Regular.ttf in the font directory; the supplied face is not checked\n";
        return;
    }
    VectorReadOptions supplying{};
    supplying.text = VectorText::supplied;
    supplying.font = std::as_bytes(std::span<const char>(face.data(), face.size()));
    const VectorReadResult first = VectorDrawing::read(bytes_of(texts[1]), {}, supplying);
    const VectorReadResult second = VectorDrawing::read_item(bytes_of(texts[1]), {}, supplying.font);
    require(first.drawing != nullptr && !(*first.drawing).skipped_content() && second.drawing != nullptr &&
                (*first.drawing).same_picture(*second.drawing),
            "a supplied face outlines every run, the same through read_item");
    VectorReadOptions faceless = supplying;
    faceless.font = {};
    const VectorReadResult none = VectorDrawing::read(bytes_of(texts[1]), {}, faceless);
    require(none.drawing != nullptr && (*none.drawing).draw_count() == 0U, "supplied with no face skips the text");
}

} // namespace

int main() {
    try {
        reads_do_not_depend_on_host_fonts();
        skipped_and_supplied_text();
    } catch (const std::exception& error) {
        std::cerr << "vector_text_determinism_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "vector_text_determinism_tests: passed\n";
    return EXIT_SUCCESS;
}
