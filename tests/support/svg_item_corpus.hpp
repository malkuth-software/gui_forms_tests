#pragma once

// The SVG item corpus: one file whose items each hold a cell of their own
// (12 by 12 units of a 48 by 24 viewBox, drawn at 96 by 48), so an item
// drawn alone can be compared with the same pixels of the whole file. The
// items cover what an item takes from the elements holding it: transforms
// (a rotation, a skew inside a translation), a clip, group opacity with a
// gradient, a use of a definition, dashes with round caps, a miter join,
// and a non-scaling stroke. The edit slots let a test change one item, an
// ancestor of one, or add content after every item, keeping element paths
// stable.

#include <string>
#include <string_view>

namespace gui_forms_tests {

struct SvgItemCorpusEdit final {
    std::string_view plain_fill{"#e02020"};
    std::string_view turned_transform{"rotate(20 18 6)"};
    std::string_view inner_transform{"skewX(10)"};
    std::string_view leaf_fill{"#2060c0"};
    // Appended after every item.
    std::string_view tail{};
};

// One item of the corpus: its id, an element path selecting the same
// element, and whether its pixels reach within one pixel of every edge of
// its box (false for the hairline non-scaling stroke, whose outermost
// coverage may round to nothing).
struct SvgCorpusItem final {
    std::string_view id;
    std::string_view path;
    bool tight;
};

inline constexpr SvgCorpusItem svg_corpus_items[]{
    {"plain", "/svg/rect", true},
    {"turned", "/svg/g[1]", true},
    {"zig", "/svg/g[1]/path", true},
    {"clipped", "/svg/g[2]", true},
    {"faded", "/svg/g[3]", true},
    {"stamp", "/svg/use", true},
    {"dashed", "/svg/polyline", true},
    {"outer", "/svg/g[4]", true},
    {"inner", "/svg/g[4]/g", true},
    {"leaf", "/svg/g[4]/g/rect", true},
    {"spare", "/svg/g[5]", false},
};

inline std::string svg_item_corpus(const SvgItemCorpusEdit& edit) {
    std::string text =
        "<svg xmlns='http://www.w3.org/2000/svg' xmlns:xlink='http://www.w3.org/1999/xlink' "
        "width='96' height='48' viewBox='0 0 48 24'>"
        "<defs><linearGradient id='ramp' x1='0' x2='1'><stop offset='0' stop-color='#f80'/>"
        "<stop offset='1' stop-color='#08f'/></linearGradient>"
        "<clipPath id='disc'><circle cx='30' cy='6' r='4'/></clipPath>"
        "<g id='mark'><path d='M0 0h4v4h-4z' fill='#393'/><circle cx='2' cy='2' r='1' fill='#fff'/></g></defs>";
    text += "<rect id='plain' x='1' y='1' width='8' height='6' fill='";
    text += edit.plain_fill;
    text += "'/><g id='turned' transform='";
    text += edit.turned_transform;
    text += "'><path id='zig' d='M14 3 L19 8 L22 3' fill='none' stroke='#222' stroke-width='1.5'/></g>"
            "<g id='clipped' clip-path='url(#disc)'><rect x='24' y='0' width='12' height='12' fill='#c3c'/></g>"
            "<g id='faded' opacity='0.5'><ellipse cx='42' cy='6' rx='4' ry='3' fill='url(#ramp)'/></g>"
            "<use id='stamp' xlink:href='#mark' x='4' y='16'/>"
            "<polyline id='dashed' points='14,14 22,14 22,22' fill='none' stroke='#036' stroke-width='1' "
            "stroke-dasharray='2 1' stroke-linecap='round'/>"
            "<g id='outer' transform='translate(24 12)'><g id='inner' transform='";
    text += edit.inner_transform;
    text += "'><rect id='leaf' x='2' y='2' width='6' height='6' fill='";
    text += edit.leaf_fill;
    text += "'/></g></g>"
            "<g id='spare' transform='translate(36 12)'><circle cx='6' cy='6' r='3' fill='#0a0' stroke='#050' "
            "stroke-width='0.5' vector-effect='non-scaling-stroke'/></g>";
    text += edit.tail;
    text += "</svg>";
    return text;
}

} // namespace gui_forms_tests
