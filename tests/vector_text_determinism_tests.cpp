// VectorDrawing's text input (VectorText), by its class: a read depends on
// its bytes and options only, never on process state. Each file with text
// (families, weights, a style, positions, a rotation, textLength over one
// run and over several, a textPath with tspans and an anchor, a textArea
// with wrapping and a tbreak, decoration and baselines, text in several
// scripts and both directions that takes fallback faces, bidi across runs
// with unicode-bidi overrides, a right-to-left textArea, vertical text
// with glyph orientations, Korean Han by xml:lang, the text after a
// textPath, a drawing whose only text is in an SVG font (Arabic forms by
// joining, a word split across tspans among them, on a textPath, vertical
// and turned), and vertical text in a
// textArea and on a textPath) is read
// with the bundled faces before any host font set
// exists, while the embedded pack's shared set is held, while a set read
// from the font directory is held, and after both are released; every read
// must be the same picture, and through VectorDocument and an item read
// too. A text item's picture depends on the text element holding it only:
// other text before and after it (chunks, textLength, a textPath and a
// textArea, sharing the reader's tables) changes none of it. The same text with VectorText::skipped, or as an icon, draws none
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
    "<svg xmlns='http://www.w3.org/2000/svg' width='160' height='120'>"
    "<textArea id='a' x='5' y='5' width='120' height='100' text-align='center' font-size='12'>A textArea "
    "wraps its words<tbreak/>and breaks <tspan font-weight='bold' font-size='16'>where told</tspan>, "
    "keeping lines inside its box.</textArea></svg>",
    "<svg xmlns='http://www.w3.org/2000/svg' width='200' height='80'>"
    "<text id='k' x='100' y='30' text-anchor='middle' textLength='150' text-decoration='underline'>Spread "
    "<tspan baseline-shift='super' font-size='10'>over</tspan> runs</text>"
    "<text x='10 60 110' y='70' dominant-baseline='central' font='italic 14px serif'>one two three</text></svg>",
    "<svg xmlns='http://www.w3.org/2000/svg' width='240' height='60'>"
    "<text id='b' x='4' y='24' font-size='16'>Latin \u05E9\u05DC\u05D5\u05DD \u65E5\u672C "
    "\u0645\u0631\u062D\u0628\u0627</text>"
    "<text x='236' y='50' direction='rtl' font-size='16'>\u05E9\u05DC\u05D5\u05DD abc</text></svg>",
    "<svg xmlns='http://www.w3.org/2000/svg' width='200' height='100'>"
    "<defs><path id='wave' d='M10 60 C60 10 140 110 190 60'/></defs>"
    "<text font-size='12' text-anchor='middle'><textPath id='q' href='#wave' startOffset='50%'>centred "
    "<tspan font-weight='bold' dy='-2'>on</tspan> the wave</textPath></text></svg>",
    "<svg xmlns='http://www.w3.org/2000/svg' width='240' height='60'>"
    "<text id='o' x='120' y='30' text-anchor='middle' font-size='16'>abc <tspan>\u05D0\u05D1 12</tspan> "
    "\u05D2\u05D3<tspan unicode-bidi='bidi-override' direction='rtl'> xyz</tspan>"
    "<tspan unicode-bidi='embed' direction='ltr'> \u05D4 def</tspan></text></svg>",
    "<svg xmlns='http://www.w3.org/2000/svg' width='160' height='100'>"
    "<textArea id='w' x='10' y='10' width='140' height='80' direction='rtl' font-size='14'>"
    "\u05E9\u05DC\u05D5\u05DD and \u05E2\u05D5\u05DC\u05DD<tbreak/>\u0645\u0631\u062D\u0628\u0627 "
    "123 words</textArea></svg>",
    "<svg xmlns='http://www.w3.org/2000/svg' width='80' height='200'>"
    "<text id='v' x='40' y='10' writing-mode='tb' font-size='16'>\u65E5\u672C Latin"
    "<tspan glyph-orientation-vertical='0'>up</tspan><tspan dy='6' text-decoration='underline'>\u8A9E</tspan>"
    "</text><text x='10' y='190' glyph-orientation-horizontal='90' kerning='1'>AVAT</text></svg>",
    "<svg xmlns='http://www.w3.org/2000/svg' xmlns:xlink='http://www.w3.org/1999/xlink' width='200' height='80'>"
    "<defs><path id='line' d='M10 30 L120 30'/></defs><text id='h' font-size='14'>"
    "<textPath xlink:href='#line'>on the path</textPath> then"
    "<tspan xml:lang='ko'> \u97D3\u570B</tspan><tspan xml:lang='ja'> \u97D3\u570B</tspan></text></svg>",
    "<svg xmlns='http://www.w3.org/2000/svg' xmlns:xlink='http://www.w3.org/1999/xlink' width='200' height='140'>"
    "<defs><path id='bow' d='M10 120 C60 80 140 80 190 120'/>"
    "<font horiz-adv-x='500'><font-face font-family='Squares' units-per-em='1000' ascent='800' "
    "descent='200'/><missing-glyph horiz-adv-x='400' d='M50 0h300v600h-300z'/>"
    "<glyph unicode='a' d='M0 0h450v450h-450z'/><glyph unicode='ab' horiz-adv-x='900' d='M0 0h850v300h-850z'/>"
    "<glyph unicode='\u0628' arabic-form='initial' horiz-adv-x='300' d='M0 0h250v200h-250z'/>"
    "<glyph unicode='\u0628' arabic-form='medial' horiz-adv-x='300' d='M0 100h300v100h-300z'/>"
    "<glyph unicode='\u0628' arabic-form='terminal' horiz-adv-x='400' d='M0 0h350v300h-350z'/>"
    "<glyph unicode='\u0628' d='M0 0h400v400h-400z'/>"
    "<hkern u1='a' u2='a' k='80'/></font></defs>"
    "<text id='f' x='10' y='30' font-family='Squares, sans-serif' font-size='20' "
    "text-decoration='underline'>aabz</text>"
    "<text x='190' y='60' font-family='Squares' font-size='20' direction='rtl'>\u0628\u0628\u0628 "
    "\u0628 \u0628<tspan fill='red'>\u0628</tspan>\u0628</text>"
    "<text font-family='Squares' font-size='14'><textPath xlink:href='#bow' startOffset='5%'>aab za"
    "</textPath></text>"
    "<text x='180' y='10' font-family='Squares' font-size='12' writing-mode='tb'>aab"
    "<tspan glyph-orientation-vertical='0'>aa</tspan></text>"
    "<text x='100' y='80' font-family='Squares' font-size='12' glyph-orientation-horizontal='180'>ab</text>"
    "</svg>",
    "<svg xmlns='http://www.w3.org/2000/svg' xmlns:xlink='http://www.w3.org/1999/xlink' width='200' height='200'>"
    "<defs><path id='drop' d='M20 10 C60 60 20 120 60 190'/></defs>"
    "<textArea id='c' x='100' y='10' width='90' height='120' writing-mode='tb' font-size='14'>"
    "\u7E26\u66F8\u304D columns wrap<tbreak/>from the right</textArea>"
    "<text font-size='14' writing-mode='tb'><textPath xlink:href='#drop'>down \u65E5\u672C the path"
    "</textPath></text></svg>",
};

constexpr std::string_view ids[]{"t", "s", "r", "p", "a", "k", "b", "q", "o", "w", "v", "h", "f", "c"};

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

void text_items_do_not_depend_on_other_text() {
    constexpr std::string_view other =
        "<text x='1 9 17' y='30' textLength='60' text-anchor='middle'>other<tspan x='40'>chunk</tspan></text>"
        "<textArea x='0' y='0' width='30' height='20'>wrapped words<tbreak/>here</textArea>"
        "<text><textPath href='#elsewhere'>no path</textPath></text>";
    std::size_t index = 0U;
    for (const std::string_view text : texts) {
        const std::size_t opened = text.find('>') + 1U;
        const std::size_t closing = text.rfind("</svg>");
        std::string beside(text.substr(0U, opened));
        beside += other;
        beside += text.substr(opened, closing - opened);
        beside += other;
        beside += text.substr(closing);
        const VectorDocumentResult alone = VectorDocument::open(bytes_of(text));
        const VectorDocumentResult crowded = VectorDocument::open(bytes_of(beside));
        require(alone.document != nullptr && crowded.document != nullptr, "both files open");
        const VectorReadResult first = (*alone.document).item(ids[index]);
        const VectorReadResult second = (*crowded.document).item(ids[index]);
        const bool same = first.drawing != nullptr && second.drawing != nullptr &&
                          (*first.drawing).draw_count() != 0U && (*first.drawing).same_picture(*second.drawing);
        if (!same) std::cerr << "  item " << ids[index] << '\n';
        require(same, "a text item does not depend on other text");
        ++index;
    }
}

} // namespace

int main() {
    try {
        reads_do_not_depend_on_host_fonts();
        skipped_and_supplied_text();
        text_items_do_not_depend_on_other_text();
    } catch (const std::exception& error) {
        std::cerr << "vector_text_determinism_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "vector_text_determinism_tests: passed\n";
    return EXIT_SUCCESS;
}
