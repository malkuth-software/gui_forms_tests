// Window guideline checks (gui-study item 16, gui_forms/semantics/guidelines):
// fixtures that must fail each check do, and their passing twins pass.
// - target size: 24 by 24 passes; smaller passes only with no other target
//   inside the 24-unit circle on its centre (owner ruling, 2026-12-15); a
//   target inside another is measured against the rest; disabled and
//   clipped nodes are no targets;
// - named actions: a node with an action and no name fails;
// - rendered text contrast: read from synthetic captures (the ground and
//   the text colour are each group's most frequent colour, whatever the
//   anti-aliased pixels between), the large-text threshold, and the whole
//   check over a window's label against a capture painted for it; a
//   border whose pixels outnumber the text's is not read as the text; and
//   given a run's colour, anti-aliased text measures at that colour.
// The stock themes over the Gallery are window_guideline_gallery_tests'.
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/label.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/semantics/guidelines/window_guidelines.hpp"
#include "gui_forms/semantics/types/semantic_types.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/window/window.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

std::string listed(const std::vector<WindowGuidelineFinding>& findings) {
    std::string text{};
    for (const WindowGuidelineFinding& finding : findings) {
        text += "\n  " + window_guideline_finding_text(finding);
    }
    return text;
}

SemanticNode target(const char* stable_id, Rect bounds) {
    SemanticNode node{};
    node.role = SemanticRole::button;
    node.stable_id = stable_id;
    node.name = stable_id;
    node.runtime_id = virtual_semantic_runtime_id(stable_id);
    node.bounds = bounds;
    node.states = SemanticState::enabled | SemanticState::visible;
    node.actions.push_back(SemanticAction::press);
    return node;
}

SemanticSnapshot snapshot_of(std::vector<SemanticNode> roots) {
    SemanticSnapshot snapshot{};
    snapshot.roots = std::move(roots);
    return snapshot;
}

std::vector<WindowGuidelineFinding> target_findings(const SemanticSnapshot& snapshot) {
    std::vector<WindowGuidelineFinding> findings{};
    check_target_sizes(snapshot, findings);
    return findings;
}

void require_target_failure(const char* fixture, const SemanticSnapshot& snapshot, std::string_view stable_id) {
    const std::vector<WindowGuidelineFinding> findings = target_findings(snapshot);
    bool found = false;
    for (const WindowGuidelineFinding& finding : findings) {
        found = found || (finding.check == "target_size" && finding.stable_id == stable_id);
    }
    require(found, std::string(fixture) + " must fail target_size on " + std::string(stable_id) + ":" +
                       listed(findings));
}

void require_target_pass(const char* fixture, const SemanticSnapshot& snapshot) {
    const std::vector<WindowGuidelineFinding> findings = target_findings(snapshot);
    require(findings.empty(), std::string(fixture) + " must pass target_size:" + listed(findings));
}

void test_target_size() {
    require_target_pass("two 24-unit targets side by side",
                        snapshot_of({target("left", Rect{0.0, 0.0, 24.0, 24.0}),
                                     target("right", Rect{24.0, 0.0, 24.0, 24.0})}));
    // A 16-unit target's centre is 8 from its edge: a neighbour 4 away from
    // that edge lies 12 from the centre, on the circle, not inside it.
    require_target_pass("a small target with room around it",
                        snapshot_of({target("small", Rect{0.0, 0.0, 16.0, 16.0}),
                                     target("near", Rect{20.0, 0.0, 16.0, 16.0})}));
    require_target_failure("a small target with a neighbour inside its circle",
                           snapshot_of({target("small", Rect{0.0, 0.0, 16.0, 16.0}),
                                        target("crowding", Rect{19.0, 0.0, 30.0, 30.0})}),
                           "small");
    require_target_failure("a short target under a full-size one",
                           snapshot_of({target("short", Rect{0.0, 0.0, 60.0, 10.0}),
                                        target("tall", Rect{0.0, 12.0, 60.0, 30.0})}),
                           "short");
    // A tab's close mark inside its tab is the tab's part.
    require_target_pass("a small target inside a larger one",
                        snapshot_of({target("tab", Rect{0.0, 0.0, 80.0, 28.0}),
                                     target("tab.close", Rect{60.0, 6.0, 16.0, 16.0})}));
    SemanticNode disabled = target("disabled", Rect{19.0, 0.0, 30.0, 30.0});
    disabled.states = SemanticState::visible;
    require_target_pass("a disabled neighbour is no target",
                        snapshot_of({target("small", Rect{0.0, 0.0, 16.0, 16.0}), disabled}));
    SemanticNode clipped = target("clipped", Rect{19.0, 0.0, 30.0, 30.0});
    clipped.clipped = true;
    require_target_pass("a clipped neighbour is no target",
                        snapshot_of({target("small", Rect{0.0, 0.0, 16.0, 16.0}), clipped}));
    SemanticNode passive = target("passive", Rect{19.0, 0.0, 30.0, 30.0});
    passive.actions.clear();
    passive.actions.push_back(SemanticAction::focus);
    require_target_pass("a node without press or select is no target",
                        snapshot_of({target("small", Rect{0.0, 0.0, 16.0, 16.0}), passive}));
}

std::vector<WindowGuidelineFinding> touch_findings(const SemanticSnapshot& snapshot) {
    std::vector<WindowGuidelineFinding> findings{};
    check_touch_target_sizes(snapshot, findings);
    return findings;
}

bool touch_failed(const std::vector<WindowGuidelineFinding>& findings, std::string_view stable_id) {
    bool found = false;
    for (const WindowGuidelineFinding& finding : findings) {
        found = found || (finding.check == "touch_target_size" && finding.stable_id == stable_id);
    }
    return found;
}

// The touch check beside the click check, on what holds for any touch
// scorer (the owner is still settling the scoring): a lone small target
// with free padding all round passes on its region, and one at the
// window's edge passes on spacing; the click check still fails a small
// target crowded by a neighbour.
void test_touch_target_size() {
    SemanticNode open = target("window", Rect{0.0, 0.0, 40.0, 32.0});
    open.actions.clear();
    open.children.push_back(target("icon", Rect{12.0, 8.0, 16.0, 16.0}));
    const std::vector<WindowGuidelineFinding> open_touch = touch_findings(snapshot_of({open}));
    require(open_touch.empty(), "a lone 16-unit target with free padding passes the touch check:" + listed(open_touch));
    SemanticNode edge = target("window", Rect{0.0, 0.0, 40.0, 32.0});
    edge.actions.clear();
    edge.children.push_back(target("edge", Rect{24.0, 8.0, 16.0, 16.0}));
    const std::vector<WindowGuidelineFinding> edge_touch = touch_findings(snapshot_of({edge}));
    require(edge_touch.empty(), "a lone target at the edge passes the touch check:" + listed(edge_touch));
    SemanticNode strip = target("strip", Rect{0.0, 0.0, 128.0, 32.0});
    strip.actions.clear();
    strip.children.push_back(target("back", Rect{64.0, 4.0, 16.0, 24.0}));
    strip.children.push_back(target("forward", Rect{80.0, 4.0, 16.0, 24.0}));
    require_target_failure("touching 16-wide buttons under the click check", snapshot_of({strip}), "forward");
    require(!touch_failed(touch_findings(snapshot_of({strip})), "strip"), "a node with no action is not judged");
}

void test_named_actions() {
    std::vector<WindowGuidelineFinding> findings{};
    SemanticNode named = target("named", Rect{0.0, 0.0, 24.0, 24.0});
    SemanticNode unnamed = target("unnamed", Rect{30.0, 0.0, 24.0, 24.0});
    unnamed.name.clear();
    SemanticNode inert = target("inert", Rect{60.0, 0.0, 24.0, 24.0});
    inert.name.clear();
    inert.actions.clear();
    check_named_actions(snapshot_of({named, inert}), findings);
    require(findings.empty(), "a named action and a node without actions pass:" + listed(findings));
    SemanticNode parent = target("parent", Rect{0.0, 30.0, 100.0, 40.0});
    parent.children.push_back(unnamed);
    check_named_actions(snapshot_of({parent}), findings);
    require(findings.size() == 1U && findings.front().check == "named_action" &&
                findings.front().stable_id == "unnamed",
            "a nested node with an action and no name fails:" + listed(findings));
}

// A synthetic capture at scale 1: `ground` everywhere.
WindowCapture capture_of(std::uint32_t width, std::uint32_t height, Color ground) {
    WindowCapture capture{};
    capture.logical_size = Size{static_cast<double>(width), static_cast<double>(height)};
    capture.scale = 1.0;
    capture.pixel_width = width;
    capture.pixel_height = height;
    capture.bgra.resize(static_cast<std::size_t>(width) * height * 4U);
    for (std::size_t offset = 0U; offset < capture.bgra.size(); offset += 4U) {
        capture.bgra[offset] = std::byte{ground.blue};
        capture.bgra[offset + 1U] = std::byte{ground.green};
        capture.bgra[offset + 2U] = std::byte{ground.red};
        capture.bgra[offset + 3U] = std::byte{0xFF};
    }
    return capture;
}

void paint(WindowCapture& capture, Rect box, Color colour) {
    const std::uint32_t right = static_cast<std::uint32_t>(box.x + box.width);
    const std::uint32_t bottom = static_cast<std::uint32_t>(box.y + box.height);
    for (std::uint32_t y = static_cast<std::uint32_t>(box.y); y < bottom; ++y) {
        for (std::uint32_t x = static_cast<std::uint32_t>(box.x); x < right; ++x) {
            const std::size_t offset = (static_cast<std::size_t>(y) * capture.pixel_width + x) * 4U;
            capture.bgra[offset] = std::byte{colour.blue};
            capture.bgra[offset + 1U] = std::byte{colour.green};
            capture.bgra[offset + 2U] = std::byte{colour.red};
            capture.bgra[offset + 3U] = std::byte{0xFF};
        }
    }
}

// Ground, a block of text colour, and a fringe of in-between colours each
// rarer than either.
WindowCapture text_sample(Color ground, Color text) {
    WindowCapture capture = capture_of(60U, 30U, ground);
    paint(capture, Rect{10.0, 10.0, 30.0, 10.0}, text);
    const Color mid = Color::rgba(static_cast<std::uint8_t>((ground.red + text.red) / 2),
                                  static_cast<std::uint8_t>((ground.green + text.green) / 2),
                                  static_cast<std::uint8_t>((ground.blue + text.blue) / 2));
    paint(capture, Rect{10.0, 20.0, 30.0, 1.0}, mid);
    const Color nearer = Color::rgba(static_cast<std::uint8_t>((ground.red * 3 + text.red) / 4),
                                     static_cast<std::uint8_t>((ground.green * 3 + text.green) / 4),
                                     static_cast<std::uint8_t>((ground.blue * 3 + text.blue) / 4));
    paint(capture, Rect{10.0, 21.0, 30.0, 1.0}, nearer);
    return capture;
}

void test_contrast_reading() {
    std::vector<std::uint32_t> scratch{};
    const Color white = Color::rgba(255, 255, 255);
    const Color black = Color::rgba(0, 0, 0);
    const Color grey = Color::rgba(0x77, 0x77, 0x77);
    const Rect whole{0.0, 0.0, 60.0, 30.0};

    const TextContrastReading strong = read_text_contrast(text_sample(white, black), whole, scratch);
    require(strong.judged && strong.light == white && strong.dark == black && strong.ratio > 20.9,
            "black on white reads as 21:1 between the two most frequent colours");
    const TextContrastReading weak = read_text_contrast(text_sample(white, grey), whole, scratch);
    require(weak.judged && weak.dark == grey && weak.ratio < 4.5 && weak.ratio > 4.4,
            "#777 on white reads just under 4.5:1");
    const TextContrastReading inverse = read_text_contrast(text_sample(black, white), whole, scratch);
    require(inverse.judged && inverse.light == white && inverse.dark == black, "light text on dark reads the same");
    const TextContrastReading flat = read_text_contrast(capture_of(60U, 30U, white), whole, scratch);
    require(!flat.judged, "a single colour is not judged");
    const TextContrastReading outside =
        read_text_contrast(text_sample(white, black), Rect{100.0, 100.0, 10.0, 10.0}, scratch);
    require(!outside.judged && outside.pixels == 0U, "a region outside the capture is not judged");

    require(required_text_contrast(13.0, 400U) == 4.5, "normal text needs 4.5:1");
    require(required_text_contrast(18.0, 400U) == 3.0, "18-unit text is large");
    require(required_text_contrast(14.0, 700U) == 3.0, "14-unit bold text is large");
    require(required_text_contrast(14.0, 600U) == 4.5, "14-unit text below bold is not");
    require(required_text_contrast(17.9, 400U) == 4.5, "just under 18 units is not large");
}

// Dots of `colour` every `step` pixels across and down `box`: sparse text
// that any part of the box at least `step` across holds, wherever the
// check reads.
void paint_dots(WindowCapture& capture, Rect box, Color colour, std::uint32_t step) {
    const std::uint32_t right = static_cast<std::uint32_t>(box.x + box.width);
    const std::uint32_t bottom = static_cast<std::uint32_t>(box.y + box.height);
    for (std::uint32_t y = static_cast<std::uint32_t>(box.y); y < bottom; y += step) {
        for (std::uint32_t x = static_cast<std::uint32_t>(box.x); x < right; x += step) {
            paint(capture, Rect{static_cast<double>(x), static_cast<double>(y), 1.0, 1.0}, colour);
        }
    }
}

// A one-pixel ring of `colour` on `box`'s edges.
void paint_ring(WindowCapture& capture, Rect box, Color colour) {
    paint(capture, Rect{box.x, box.y, box.width, 1.0}, colour);
    paint(capture, Rect{box.x, box.y + box.height - 1.0, box.width, 1.0}, colour);
    paint(capture, Rect{box.x, box.y, 1.0, box.height}, colour);
    paint(capture, Rect{box.x + box.width - 1.0, box.y, 1.0, box.height}, colour);
}

// The class the painted reading exists for: anti-aliased glyphs, whose
// nominal colour covers few pixels and whose edge shades many, measured as
// an edge shade. Here 4 pixels of #202020 and 40 of its half-coverage
// shade #8d9399 lie on white: the raster pair reads the shade (about
// 3.1:1), the run's own colour reads 16.3:1. A translucent run is
// composited over the ground first; a run that outnumbers its ground does
// not become the ground.
void test_painted_contrast_reading() {
    std::vector<std::uint32_t> scratch{};
    const Color white = Color::rgba(255, 255, 255);
    const Color ink = Color::rgba(0x20, 0x20, 0x20);
    const Color shade = Color::rgba(0x8D, 0x93, 0x99);
    const Rect whole{0.0, 0.0, 60.0, 30.0};
    WindowCapture glyphs = capture_of(60U, 30U, white);
    paint(glyphs, Rect{10.0, 10.0, 40.0, 1.0}, shade);
    paint(glyphs, Rect{10.0, 11.0, 4.0, 1.0}, ink);
    const TextContrastReading raster = read_text_contrast(glyphs, whole, scratch);
    require(raster.judged && raster.dark == shade && raster.ratio < 4.5,
            "the raster pair takes the anti-aliased shade for the text");
    const std::vector<Color> inked{ink};
    const TextContrastReading painted = read_painted_text_contrast(glyphs, whole, inked, scratch);
    require(painted.judged && painted.dark == ink && painted.light == white && painted.ratio > 16.0,
            "the run's own colour is the text: #202020 on white reads 16.3:1");

    const std::vector<Color> veiled{Color::rgba(0, 0, 0, 128)};
    const TextContrastReading translucent = read_painted_text_contrast(glyphs, whole, veiled, scratch);
    require(translucent.judged && translucent.dark == Color::rgba(0x7F, 0x7F, 0x7F) && translucent.ratio < 4.5,
            "half-opaque black over white measures as #7f7f7f");

    WindowCapture heavy = capture_of(60U, 30U, white);
    paint(heavy, Rect{0.0, 0.0, 60.0, 20.0}, ink);
    const TextContrastReading outnumbered = read_painted_text_contrast(heavy, whole, inked, scratch);
    require(outnumbered.judged && outnumbered.light == white && outnumbered.dark == ink,
            "a run that outnumbers its ground is still read against the ground");

    const std::vector<Color> unseen{Color::rgba(0, 0, 0, 0)};
    const TextContrastReading clear = read_painted_text_contrast(glyphs, whole, unseen, scratch);
    require(!clear.judged, "a fully transparent run is not judged");
    // Under a tenth opaque (26 of 255) a run is a fade or an empty
    // editor's placeholder, not text to be read; at a tenth it is read.
    const std::vector<Color> faint{Color::rgba(0, 0, 0, 25)};
    const TextContrastReading fading = read_painted_text_contrast(glyphs, whole, faint, scratch);
    require(!fading.judged, "a run under a tenth opaque is not judged");
    const std::vector<Color> tenth{Color::rgba(0, 0, 0, 26)};
    const TextContrastReading read = read_painted_text_contrast(glyphs, whole, tenth, scratch);
    require(read.judged && read.ratio < 1.5, "a run a tenth opaque is read, composited over the ground");
}

// A label in a window at 10,10 120x24, its inside dotted with `text` on
// `ground` and, when `ring` is set, its edges ringed in it: a border whose
// pixels outnumber the text's.
std::vector<WindowGuidelineFinding> label_contrast(Color ground, Color text, std::optional<Color> ring) {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("guidelines.root"));
    const std::shared_ptr<Label> label = make_control<Label>(StableId("guidelines.label"), "Name");
    (*label).set_requested_bounds(Rect{10.0, 10.0, 120.0, 24.0});
    (*root).add_child(label);
    Window window(root, Size{200.0, 60.0});
    window.perform_layout();
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    WindowCapture capture = capture_of(200U, 60U, ground);
    const Rect label_box{10.0, 10.0, 120.0, 24.0};
    paint_dots(capture, Rect{12.0, 12.0, 116.0, 20.0}, text, 4U);
    if (ring) {
        paint_ring(capture, label_box, *ring);
    }
    std::vector<WindowGuidelineFinding> findings{};
    check_text_contrast(window, snapshot, capture, findings);
    return findings;
}

void test_window_text_contrast() {
    const Color white = Color::rgba(255, 255, 255);
    const Color pale = Color::rgba(0xAA, 0xAA, 0xAA);
    const Color dark = Color::rgba(0x20, 0x20, 0x20);
    const std::vector<WindowGuidelineFinding> weak = label_contrast(white, pale, std::nullopt);
    require(weak.size() == 1U && weak.front().check == "text_contrast" &&
                weak.front().stable_id == "guidelines.label",
            "a pale label fails text_contrast, named by its stable ID:" + listed(weak));
    const std::vector<WindowGuidelineFinding> strong = label_contrast(white, dark, std::nullopt);
    require(strong.empty(), "a dark label passes:" + listed(strong));
}

// The class the region exists for: a node's non-text paint (a border, an
// indicator, a part beside its text) read as its text. The ring's 284
// pixels outnumber the 145 text dots, so a read of the whole bounds takes
// the ring, a 3.84:1 blue, for the text.
void test_border_is_not_text() {
    const Color white = Color::rgba(255, 255, 255);
    const Color border = Color::rgba(0x63, 0x84, 0xB2);
    const Color pale = Color::rgba(0xAA, 0xAA, 0xAA);
    const Color dark = Color::rgba(0x20, 0x20, 0x20);
    const std::vector<WindowGuidelineFinding> bordered = label_contrast(white, dark, border);
    require(bordered.empty(), "dark text inside a low-contrast border passes:" + listed(bordered));
    const std::vector<WindowGuidelineFinding> pale_text = label_contrast(white, pale, border);
    require(pale_text.size() == 1U && pale_text.front().detail.find("#aaaaaa on #ffffff") != std::string::npos,
            "pale text inside a border still fails, measured as the text's colour:" + listed(pale_text));
}

// Text its ancestors cut to a sliver (the class behind a Gallery button at
// its page viewport's bottom edge, whose glyph tops alone showed and read
// as colours no theme paints) is not judged; text they show most of still
// is. The label is 24 units tall at y 10 inside a panel `shown` tall, its
// inside dotted pale on white.
std::vector<WindowGuidelineFinding> cut_label_contrast(double shown) {
    const Color white = Color::rgba(255, 255, 255);
    const Color pale = Color::rgba(0xAA, 0xAA, 0xAA);
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("guidelines.root"));
    const std::shared_ptr<Panel> scroller = make_control<Panel>(StableId("guidelines.scroller"));
    (*scroller).set_requested_bounds(Rect{0.0, 0.0, 200.0, shown});
    const std::shared_ptr<Label> label = make_control<Label>(StableId("guidelines.label"), "Name");
    (*label).set_requested_bounds(Rect{10.0, 10.0, 120.0, 24.0});
    (*scroller).add_child(label);
    (*root).add_child(scroller);
    Window window(root, Size{200.0, 60.0});
    window.perform_layout();
    const SemanticSnapshot snapshot = window.semantic_snapshot();
    WindowCapture capture = capture_of(200U, 60U, white);
    paint_dots(capture, Rect{12.0, 12.0, 116.0, 20.0}, pale, 4U);
    std::vector<WindowGuidelineFinding> findings{};
    check_text_contrast(window, snapshot, capture, findings);
    return findings;
}

void test_text_cut_to_a_sliver_is_not_read() {
    const std::vector<WindowGuidelineFinding> sliver = cut_label_contrast(18.0);
    require(sliver.empty(), "a label its panel cuts to a sliver is not read:" + listed(sliver));
    const std::vector<WindowGuidelineFinding> mostly = cut_label_contrast(30.0);
    require(mostly.size() == 1U && mostly.front().stable_id == "guidelines.label",
            "a pale label its panel shows most of still fails:" + listed(mostly));
}

void test_headless_audit() {
    const std::shared_ptr<Panel> root = make_control<Panel>(StableId("guidelines.headless"));
    Window window(root, Size{100.0, 40.0});
    window.perform_layout();
    std::vector<WindowGuidelineFinding> findings{};
    require(!audit_window_guidelines(window, findings), "a headless window gives no capture to read contrast from");
}

} // namespace

int main() {
    try {
        test_target_size();
        test_touch_target_size();
        test_named_actions();
        test_contrast_reading();
        test_painted_contrast_reading();
        test_window_text_contrast();
        test_border_is_not_text();
        test_text_cut_to_a_sliver_is_not_read();
        test_headless_audit();
        std::cout << "gui_forms_window_guideline_tests: all tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "gui_forms_window_guideline_tests: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
