// GUI.Forms SvgItem (include/gui_forms/controls/svg_item.hpp) showing one
// item of a VectorDocument, by the classes it must hold:
// - retained: a new document whose item reads the same (any edit beside
//   the item, after it or to another item) repaints nothing, whether the
//   item is named by id or by element path; an edit to the item or to an
//   element holding it repaints, and a changed geometry changes the
//   natural size;
// - the natural size is the item's own box (content_bounds of the item
//   read alone), and a missing item shows nothing with its refusal;
// - a whole drawing (a pack's two-tone icon) still shows at its viewport
//   with its slot colours.
// The pixels of an item against its document are vector_drawing_tests'
// items_match_their_document.

#include "gui_forms/controls/panel.hpp"
#include "gui_forms/controls/svg_item.hpp"
#include "gui_forms/resources/vector_drawing/vector_drawing.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"
#include "support/svg_item_corpus.hpp"

#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using namespace gui_forms;
using gui_forms_tests::SvgItemCorpusEdit;
using gui_forms_tests::svg_item_corpus;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// A painter counting the paths the painter emitter sends.
class PathCounter final : public Painter {
public:
    void save() override {}
    void restore() override {}
    void translate(Point) override {}
    void clip_rect(Rect) override {}
    void fill_rect(Rect, Color) override {}
    void stroke_rect(Rect, Color, double) override {}
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    void draw_image(ImageId, Rect, double) override {}
    void fill_path(PaintPathView, Color colour, PolygonFillRule) override {
        ++fills;
        last_fill = colour;
    }
    void fill_shared_path(const SharedPaintPath&, Color colour, PolygonFillRule) override {
        ++fills;
        last_fill = colour;
    }

    std::size_t fills{};
    Color last_fill{};
};

std::shared_ptr<const VectorDocument> open_corpus(const SvgItemCorpusEdit& edit) {
    const std::string svg = svg_item_corpus(edit);
    VectorReadOptions options{};
    options.text = VectorText::skipped;
    const VectorDocumentResult opened =
        VectorDocument::open(std::as_bytes(std::span<const char>(svg.data(), svg.size())), options);
    if (!opened.document) std::cerr << "  corpus refused: " << opened.error << '\n';
    require(opened.document != nullptr, "the corpus opens");
    return opened.document;
}

// Edits that leave the leaf as it is: another item's paint and transform,
// and content after every item (text and an image among it).
SvgItemCorpusEdit beside_the_leaf(const int which) {
    SvgItemCorpusEdit edit{};
    if (which == 0) edit.plain_fill = "#00ff00";
    if (which == 1) edit.turned_transform = "rotate(-15 18 6) translate(1 0)";
    if (which == 2) {
        edit.tail = "<g opacity='0.3' clip-path='url(#disc)'><rect width='3' height='3'/>"
                    "<text x='1' y='20' font-size='4'>later</text><image width='2' height='2' href='x.png'/></g>";
    }
    return edit;
}

void item_repaints_only_for_its_own_changes(const std::string_view item) {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("svg-item.root"));
    const std::shared_ptr<SvgItem> leaf =
        make_control<SvgItem>(StableId("svg-item.leaf"), open_corpus(SvgItemCorpusEdit{}), std::string(item));
    (*leaf).dock = DockStyle::fill;
    (*root).add_child(leaf);
    Window window(root, Size{160.0, 80.0});
    window.perform_layout();
    PathCounter painter{};
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, 160.0, 80.0}));
    require(painter.fills >= 1U && (*leaf).item_error().empty(), "the item paints");
    static_cast<void>(window.take_damage());

    // The leaf: a 6 by 6 rect under skewX(10), doubled by the viewBox.
    const Rect box = (*(*leaf).shown_drawing()).content_bounds();
    require((*leaf).intrinsic_size() == Size{box.width, box.height} && box.height == 12.0,
            "the natural size is the item's own box");

    for (int which = 0; which < 3; ++which) {
        (*leaf).set_document(open_corpus(beside_the_leaf(which)), std::string(item));
        window.perform_layout();
        const DamageRegion damage = window.take_damage();
        require(damage.empty(), "an edit beside the item repaints nothing");
    }

    SvgItemCorpusEdit recoloured{};
    recoloured.leaf_fill = "#ff00ff";
    (*leaf).set_document(open_corpus(recoloured), std::string(item));
    window.perform_layout();
    require(!window.take_damage().empty(), "an edit to the item repaints it");
    require((*leaf).intrinsic_size() == Size{box.width, box.height}, "a new colour keeps the natural size");

    SvgItemCorpusEdit sheared{};
    sheared.leaf_fill = "#ff00ff";
    sheared.inner_transform = "skewX(20) scale(1 0.5)";
    (*leaf).set_document(open_corpus(sheared), std::string(item));
    window.perform_layout();
    require(!window.take_damage().empty(), "an edit to an element holding the item repaints it");
    require((*leaf).intrinsic_size().height == 6.0, "an ancestor's scale changes the natural size");
}

void missing_items_and_whole_drawings() {
    SvgItem missing(StableId("svg-item.missing"), open_corpus(SvgItemCorpusEdit{}), "nowhere");
    static_cast<void>(missing.measure(Size{100.0, 100.0}));
    require(missing.shown_drawing() == nullptr && missing.item_error() == "missing_element" &&
                missing.intrinsic_size() == Size{},
            "a missing item shows nothing, with its refusal");

    // Two tones: currentColor and an accent slot, recoloured per control.
    constexpr std::string_view icon =
        "<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16'>"
        "<rect width='16' height='8' fill='currentColor'/>"
        "<rect y='8' width='16' height='8' fill='var(--accent, #3366cc)'/></svg>";
    const VectorReadResult read = VectorDrawing::read(std::as_bytes(std::span<const char>(icon.data(), icon.size())), true);
    require(read.drawing != nullptr && (*read.drawing).slot_names().size() == 2U, "the two-tone icon reads");
    SvgItem whole(StableId("svg-item.icon"), read.drawing);
    VectorColours colours{};
    colours.current_color = Color::rgba(10U, 20U, 30U, 255U);
    colours.slots.push_back(VectorSlotColour{"accent", Color::rgba(200U, 100U, 0U, 255U)});
    whole.set_colours(colours);
    require(whole.measure(Size{100.0, 100.0}) == Size{16.0, 16.0}, "a drawing's natural size is its own");
    whole.arrange(Rect{0.0, 0.0, 16.0, 16.0});
    PathCounter painter{};
    whole.on_paint(painter, Rect{});
    require(painter.fills == 2U && painter.last_fill == Color::rgba(200U, 100U, 0U, 255U),
            "a whole drawing paints with this control's slot colours");
}

} // namespace

int main() {
    try {
        item_repaints_only_for_its_own_changes("leaf");
        item_repaints_only_for_its_own_changes("/svg/g[4]/g/rect");
        missing_items_and_whole_drawings();
    } catch (const std::exception& error) {
        std::cerr << "svg_item_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "svg_item_tests: passed\n";
    return EXIT_SUCCESS;
}
