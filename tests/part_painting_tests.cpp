// The by-role paint path (owner ruling, 2026-10-14): a part described by its
// role and states is drawn from the theme, and parts whose role draws nothing
// of its own stay untouched. The shadow role paints the theme's overlay
// shadow (owner decision RB-37).

#include "gui_forms/control.hpp"
#include "support/professional_theme.hpp"
#include "support/theme_definition_heap.hpp"
#include "gui_forms/theme.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <stxlib/optional.hpp>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}

// One drawing operation as the recording painter saw it.
struct Operation final {
    std::string kind;
    Rect bounds{};
    Color color{};
    Point offset{};
    double radius{};
    double blur{};
};

class RecordingPainter final : public Painter {
public:
    void save() override { operations.push_back({"save", {}, {}}); }
    void restore() override { operations.push_back({"restore", {}, {}}); }
    void translate(Point) override {}
    void clip_rect(Rect rect) override { operations.push_back({"clip", rect, {}}); }
    void fill_rect(Rect rect, Color color) override { operations.push_back({"fill", rect, color}); }
    void fill_rounded_rect(Rect rect, double, Color color) override {
        operations.push_back({"fill_rounded", rect, color});
    }
    void stroke_rect(Rect rect, Color color, double) override {
        operations.push_back({"stroke", rect, color});
    }
    void stroke_rounded_rect(Rect rect, double, Color color, double) override {
        operations.push_back({"stroke_rounded", rect, color});
    }
    void draw_line(Point from, Point to, Color color, double width) override {
        const Rect extent{std::min(from.x, to.x), std::min(from.y, to.y),
                          std::abs(to.x - from.x), std::abs(to.y - from.y)};
        // A line's width is kept as its radius.
        operations.push_back({"line", extent, color, {}, width});
    }
    void fill_polygon(std::span<const Point> points, Color color, PolygonFillRule) override {
        if (points.empty()) return;
        double left = points.front().x, top = points.front().y, right = left, bottom = top;
        for (const Point point : points) {
            left = std::min(left, point.x);
            top = std::min(top, point.y);
            right = std::max(right, point.x);
            bottom = std::max(bottom, point.y);
        }
        vertices.assign(points.begin(), points.end());
        operations.push_back({"polygon", {left, top, right - left, bottom - top}, color});
    }
    void draw_text_utf8(Point origin, std::string_view, FontSpec, Color color) override {
        operations.push_back({"text", {origin.x, origin.y, 0.0, 0.0}, color});
    }
    void draw_image(ImageId, Rect destination, double) override {
        operations.push_back({"image", destination, {}});
    }
    void draw_box_shadow(Rect rect, double corner_radius, Point offset, double blur_radius, double,
                         Color color) override {
        operations.push_back({"shadow", rect, color, offset, corner_radius, blur_radius});
    }

    [[nodiscard]] std::size_t count(const char* kind) const {
        std::size_t total = 0U;
        for (const Operation& operation : operations) {
            if (operation.kind == kind) ++total;
        }
        return total;
    }

    std::vector<Point> vertices{};
    std::vector<Operation> operations;
};

AnatomyStateSet states_of(AnatomyState state) {
    AnatomyStateSet states;
    states.insert(state);
    return states;
}

void silent_roles(const Control& control) {
    const AnatomyState none = AnatomyState::normal;
    const PartRole silent[] = {PartRole::region, PartRole::edge, PartRole::perimeter,
                               PartRole::sheen};
    for (const PartRole role : silent) {
        RecordingPainter painter;
        PartPaint part;
        part.role = role;
        part.bounds = {0.0, 0.0, 40.0, 20.0};
        part.states = states_of(none);
        paint_part(painter, control, part);
        require(painter.operations.empty(), "a role the surface material draws paints nothing itself");
    }
    RecordingPainter painter;
    PartPaint empty;
    empty.role = PartRole::face;
    paint_part(painter, control, empty);
    require(painter.operations.empty(), "an empty part paints nothing");
}

void surfaces_and_cues(const Control& control) {
    RecordingPainter face_painter;
    PartPaint face;
    face.role = PartRole::face;
    face.bounds = {0.0, 0.0, 80.0, 24.0};
    face.family = ControlVisualRole::button;
    paint_part(face_painter, control, face);
    require(!face_painter.operations.empty(), "a face paints its recipe's material");

    const Theme& theme = control.effective_theme();
    PartPaint focus;
    focus.role = PartRole::focus;
    focus.bounds = {0.0, 0.0, 80.0, 24.0};
    focus.family = ControlVisualRole::button;
    RecordingPainter unfocused;
    paint_part(unfocused, control, focus);
    require(unfocused.operations.empty(), "a focus part without focus_visible paints nothing");
    focus.states = states_of(AnatomyState::focus_visible);
    RecordingPainter focused;
    paint_part(focused, control, focus);
    const ControlVisualRecipe& recipe =
        theme.resolve(ControlVisualRole::button, part_visual_context(control, focus.states));
    if (recipe.dotted_focus) {
        // The default theme's house ring is dotted: square dots, each in the
        // recipe's focus colour, and no stroked ring.
        bool every_dot_in_focus_colour = !focused.operations.empty();
        for (const Operation& dot : focused.operations) {
            if (!(dot.color == recipe.focus_ring)) every_dot_in_focus_colour = false;
        }
        require(focused.count("stroke_rounded") == 0U && every_dot_in_focus_colour,
                "a visible dotted focus cue paints dots in the recipe's focus colour");
    } else {
        require(focused.count("stroke_rounded") == 1U && focused.operations[0].color == recipe.focus_ring,
                "a visible focus cue strokes one ring in the recipe's focus colour");
    }

    PartPaint preselect = focus;
    preselect.role = PartRole::preselect;
    preselect.states = states_of(AnatomyState::preselect);
    RecordingPainter defaulted;
    paint_part(defaulted, control, preselect);
    const ControlVisualRecipe& default_recipe =
        theme.resolve(ControlVisualRole::button, part_visual_context(control, preselect.states));
    require(defaulted.count("stroke_rounded") == 1U &&
                defaulted.operations[0].color == default_recipe.default_ring,
            "a preselect cue strokes the default ring");
}

void marks_and_text(const Control& control) {
    const Theme& theme = control.effective_theme();
    PartPaint check;
    check.role = PartRole::indicator;
    check.bounds = {2.0, 2.0, 12.0, 9.0};
    check.family = ControlVisualRole::choice;
    check.mark = PartMark::check;
    check.states = states_of(AnatomyState::checked);
    RecordingPainter checked;
    paint_part(checked, control, check);
    const ControlVisualRecipe& choice =
        theme.resolve(ControlVisualRole::choice, part_visual_context(control, check.states));
    require(checked.count("line") == 2U && checked.operations[0].color == choice.glyph,
            "a check mark is two strokes in the recipe's glyph colour");

    PartPaint arrow;
    arrow.role = PartRole::glyph;
    arrow.bounds = {0.0, 0.0, 9.0, 9.0};
    arrow.mark = PartMark::arrow_down;
    RecordingPainter arrows;
    paint_part(arrows, control, arrow);
    require(arrows.count("polygon") == 1U && arrows.vertices.size() == 3U,
            "a disclosure arrow has one connected triangular face");
    for (const Operation& row : arrows.operations) {
        require(row.bounds.x >= arrow.bounds.x && row.bounds.right() <= arrow.bounds.right() &&
                    row.bounds.y >= arrow.bounds.y && row.bounds.bottom() <= arrow.bounds.bottom(),
                "an arrow stays inside its part");
    }

    PartPaint label;
    label.role = PartRole::label;
    label.bounds = {0.0, 0.0, 100.0, 20.0};
    label.family = ControlVisualRole::button;
    label.text = lend_paint_text("Apply");
    RecordingPainter enabled;
    paint_part(enabled, control, label);
    const ControlVisualRecipe& button =
        theme.resolve(ControlVisualRole::button, part_visual_context(control, label.states));
    require(enabled.count("text") == 1U && enabled.count("clip") == 1U,
            "a label draws its text once, clipped to the part");
    for (const Operation& operation : enabled.operations) {
        if (operation.kind == "text") {
            require(operation.color == button.text, "an enabled label uses the recipe's text colour");
        }
    }
    label.states = states_of(AnatomyState::unavailable);
    RecordingPainter unavailable;
    paint_part(unavailable, control, label);
    const ControlVisualRecipe& disabled =
        theme.resolve(ControlVisualRole::button, part_visual_context(control, label.states));
    for (const Operation& operation : unavailable.operations) {
        if (operation.kind == "text") {
            require(operation.color == disabled.text, "an unavailable label uses the theme's disabled text colour");
        }
    }
}

// Test a solid disclosure mark by its silhouette. A seven-by-four
// triangle fits inside the assigned slot, with no bias to whole units.
void arrow_geometry(const Control& control) {
    const PartMark directions[] = {PartMark::arrow_up, PartMark::arrow_down, PartMark::arrow_left,
                                   PartMark::arrow_right};
    const Rect boxes[] = {{0.0, 0.0, 9.0, 9.0}, {3.5, 2.25, 13.0, 10.0},
                          {1.5, 2.75, 7.0, 4.0}, {1.5, 2.75, 4.0, 7.0}, {1.0, 1.0, 1.0, 1.0}};
    for (const PartMark direction : directions) {
        const bool vertical = direction == PartMark::arrow_up || direction == PartMark::arrow_down;
        const bool forward = direction == PartMark::arrow_down || direction == PartMark::arrow_right;
        for (const Rect box : boxes) {
            PartPaint arrow{};
            arrow.role = PartRole::glyph;
            arrow.bounds = box;
            arrow.mark = direction;
            RecordingPainter painter{};
            paint_part(painter, control, arrow);
            if (box.width < 2.0 && box.height < 2.0) {
                require(painter.operations.empty(), "a one-unit slot has no mark");
                continue;
            }
            require(painter.operations.size() == 1U && painter.operations.front().kind == "polygon" &&
                        painter.vertices.size() == 3U, "three vertices form one disclosure mark");
            const Rect ink = painter.operations.front().bounds;
            const double extent = vertical ? ink.width : ink.height;
            const double depth = vertical ? ink.height : ink.width;
            require(std::abs(ink.x + ink.width * 0.5 - box.x - box.width * 0.5) < 1e-9 &&
                        std::abs(ink.y + ink.height * 0.5 - box.y - box.height * 0.5) < 1e-9,
                    "a fractional slot and its mark have the same centre");
            require(std::abs(extent * 4.0 - depth * 7.0) < 1e-9 &&
                        ink.width <= box.width + 1e-9 && ink.height <= box.height + 1e-9 &&
                        (std::abs(ink.width - box.width) < 1e-9 || std::abs(ink.height - box.height) < 1e-9),
                    "the arrow keeps its aspect and fills the limiting axis");
            const Point tip = painter.vertices.back();
            const double along = vertical ? tip.y : tip.x;
            const double across = vertical ? tip.x : tip.y;
            const double edge = vertical ? ink.y : ink.x;
            const double target = forward ? edge + depth : edge;
            const double centre = vertical ? box.x + box.width * 0.5 : box.y + box.height * 0.5;
            require(std::abs(along - target) < 1e-9 && std::abs(across - centre) < 1e-9,
                    "the tip points in the requested direction and lies on the centre line");
        }
    }
}

// Hunt S1: a part laid out huge or not a number paints a bounded number of
// strips and dots (the arrow loop and the grip's double loops ran without
// end, or for billions of steps, on such a box).
void huge_and_nan_marks(const Control& control) {
    const double not_a_number = std::nan("");
    const Rect huge{0.0, 0.0, 1.0e12, 1.0e12};
    const Rect broken{not_a_number, 0.0, not_a_number, 40.0};
    const PartMark marks[] = {PartMark::arrow_up, PartMark::arrow_right, PartMark::grip_dots};
    for (const PartMark mark : marks) {
        PartPaint large;
        large.role = PartRole::glyph;
        large.bounds = huge;
        large.mark = mark;
        RecordingPainter large_painter;
        paint_part(large_painter, control, large);
        require(large_painter.operations.size() <= 256U * 256U + 8U, "a huge mark paints a bounded count");
        PartPaint invalid;
        invalid.role = PartRole::glyph;
        invalid.bounds = broken;
        invalid.mark = mark;
        RecordingPainter invalid_painter;
        paint_part(invalid_painter, control, invalid);
        require(invalid_painter.count("fill") == 0U && invalid_painter.count("fill_rounded") == 0U,
                "a mark whose box is not a number paints nothing");
    }
}

void state_context(const Control& control) {
    require(part_visual_context(control, states_of(AnatomyState::hot)).surface ==
                ControlSurfaceState::hot,
            "hot selects the hot surface");
    require(part_visual_context(control, states_of(AnatomyState::captured)).surface ==
                ControlSurfaceState::pressed,
            "a captured part is drawn pressed");
    require(part_visual_context(control, states_of(AnatomyState::checked)).selected,
            "checked selects the selected recipes");
    require(part_visual_context(control, states_of(AnatomyState::unavailable)).surface ==
                ControlSurfaceState::disabled,
            "an unavailable part is drawn disabled");
    require(!part_visual_context(control, states_of(AnatomyState::focused)).focused,
            "focus without focus_visible draws no cue");
}

// The shadow role casts the theme's overlay shadow around the casting
// surface's rect, layer by layer, in the family's corner radius; it reaches
// as far as overlay_shadow_outsets says; paint_part_from_recipe leaves it to
// paint_part.
void overlay_shadow(const Control& control) {
    const Theme& theme = control.effective_theme();
    const std::span<const MaterialShadow> layers = theme.overlay_shadow(false);
    require(layers.size() == 2U && theme.overlay_shadow(true).empty(),
            "the default theme casts a two-layer overlay shadow, and none in high contrast");
    for (const MaterialShadow& layer : layers) {
        require(!layer.inset && layer.offset.y > 0.0 && layer.offset.x > 0.0 &&
                    layer.offset.x <= layer.offset.y * 0.5,
                "each layer falls down and right from the upper-left light, right by at most half its drop");
    }
    PartPaint shadow;
    shadow.role = PartRole::shadow;
    shadow.family = ControlVisualRole::tool_tip;
    shadow.bounds = {10.0, 12.0, 120.0, 40.0};
    RecordingPainter painter;
    paint_part(painter, control, shadow);
    const ControlVisualContext casting = part_visual_context(control, shadow.states);
    const double family_radius = theme.resolve(shadow.family, casting).material.corner_radius;
    require(painter.operations.size() == layers.size() && painter.count("shadow") == layers.size(),
            "a shadow part paints one box shadow per layer and nothing else");
    for (std::size_t index = 0; index < layers.size(); ++index) {
        const Operation& operation = painter.operations[index];
        require(operation.bounds == shadow.bounds && operation.offset == layers[index].offset &&
                    operation.blur == layers[index].blur_radius && operation.color == layers[index].color &&
                    operation.radius == family_radius,
                "each layer is cast from the surface's rect with the theme's offset, blur and colour");
    }
    shadow.corner_radius.set(5.0);
    RecordingPainter rounded;
    paint_part(rounded, control, shadow);
    require(rounded.operations.size() == layers.size() && rounded.operations[0].radius == 5.0,
            "a part's own corner radius shapes its shadow");

    const Insets reach = overlay_shadow_outsets(control);
    // The wide layer reaches furthest: 3.5 standard deviations of its blur
    // (1.75 blur radii, 17.5) shifted by its offset (2, 4).
    require(reach.left == 15.5 && reach.top == 13.5 && reach.right == 19.5 && reach.bottom == 21.5,
            "the overlay shadow reaches 3.5 deviations past the surface, shifted down and right");

    RecordingPainter from_recipe;
    const ControlVisualContext context = part_visual_context(control, shadow.states);
    paint_part_from_recipe(from_recipe, shadow, theme.resolve(shadow.family, context), context);
    require(from_recipe.operations.empty(), "the recipe path paints no overlay shadow");
}

// A theme that casts no overlay shadow paints nothing for a shadow part and
// reports no reach; Theme::create refuses inset or too many layers.
void theme_without_overlay_shadow() {
    const std::unique_ptr<ThemeDefinition> held_definition = test_support::professional_definition();
    ThemeDefinition& definition = *held_definition;
    definition.id = "no-overlay-shadow";
    definition.overlay_shadow.clear();
    const std::shared_ptr<Control> control = make_control<Control>(StableId("part.flat"));
    (*control).set_theme_override(Theme::create(definition));
    PartPaint shadow;
    shadow.role = PartRole::shadow;
    shadow.bounds = {0.0, 0.0, 60.0, 20.0};
    RecordingPainter painter;
    paint_part(painter, *control, shadow);
    const Insets reach = overlay_shadow_outsets(*control);
    require(painter.operations.empty() && reach == Insets{},
            "a theme without an overlay shadow casts none");

    const std::unique_ptr<ThemeDefinition> held_inset = test_support::professional_definition();

    ThemeDefinition& inset = *held_inset;
    inset.overlay_shadow[0].inset = true;
    bool refused_inset = false;
    try {
        static_cast<void>(Theme::create(inset));
    } catch (const std::invalid_argument&) {
        refused_inset = true;
    }
    const std::unique_ptr<ThemeDefinition> held_crowded = test_support::professional_definition();
    ThemeDefinition& crowded = *held_crowded;
    crowded.high_contrast_overlay_shadow.assign(SurfaceMaterial::maximum_shadows + 1U, MaterialShadow{});
    bool refused_crowded = false;
    try {
        static_cast<void>(Theme::create(crowded));
    } catch (const std::invalid_argument&) {
        refused_crowded = true;
    }
    require(refused_inset && refused_crowded,
            "a theme's overlay shadow must hold at most four outer layers");
}

// A content colour (owner decision W-7): a fill part paints it flat in its
// shape, in place of the recipe's material, at 45 % opacity when disabled
// and as given in high contrast; every other role ignores it.
void content_colors(const Control& control) {
    const Color sample = Color::rgba(192, 0, 0);
    PartPaint fill;
    fill.role = PartRole::fill;
    fill.family = ControlVisualRole::menu_item;
    fill.bounds = {4.0, 4.0, 12.0, 12.0};
    fill.content_color.set(sample);
    RecordingPainter flat;
    paint_part(flat, control, fill);
    require(flat.operations.size() == 1U && flat.operations[0].kind == "fill" &&
                flat.operations[0].bounds == fill.bounds && flat.operations[0].color == sample,
            "a fill with a content colour is that colour, flat, and nothing else");
    fill.corner_radius.set(2.0);
    RecordingPainter rounded;
    paint_part(rounded, control, fill);
    require(rounded.operations.size() == 1U && rounded.operations[0].kind == "fill_rounded" &&
                rounded.operations[0].color == sample,
            "a corner radius shapes the content colour");
    fill.corner_radius.reset();
    fill.states.insert(AnatomyState::disabled);
    RecordingPainter disabled;
    paint_part(disabled, control, fill);
    require(disabled.operations.size() == 1U && disabled.operations[0].color == sample,
            "a disabled part's content colour is drawn exactly as given (GIVEN E2-1)");
    fill.states = {};
    const Theme& theme = control.effective_theme();
    ControlVisualContext contrast = part_visual_context(control, fill.states);
    contrast.high_contrast = true;
    RecordingPainter high;
    paint_part_from_recipe(high, fill, theme.resolve(fill.family, contrast), contrast);
    require(high.operations.size() == 1U && high.operations[0].color == sample,
            "high contrast draws the content colour as given: it is data, as an image is");
    const PartRole others[] = {PartRole::face, PartRole::well, PartRole::label, PartRole::glyph};
    for (const PartRole role : others) {
        PartPaint plain;
        plain.role = role;
        plain.family = ControlVisualRole::menu_item;
        plain.bounds = {0.0, 0.0, 40.0, 20.0};
        plain.text = lend_paint_text("Text");
        RecordingPainter without;
        paint_part(without, control, plain);
        plain.content_color.set(sample);
        RecordingPainter with;
        paint_part(with, control, plain);
        bool same = with.operations.size() == without.operations.size();
        for (std::size_t index = 0; same && index < with.operations.size(); ++index) {
            same = with.operations[index].kind == without.operations[index].kind &&
                   with.operations[index].color == without.operations[index].color;
        }
        require(same, "roles other than fill ignore a content colour");
    }
    PartGeometry first = PartGeometry::from_bounds({0.0, 0.0, 10.0, 10.0});
    PartGeometry second = first;
    second.content_color.set(sample);
    require(!(first == second) && second.content_color == stxlib::Optional<Color>::of(sample),
            "a part's geometry record carries its content colour");
}

// Whether `painter` recorded an operation of `kind` in `color`.
bool recorded(const RecordingPainter& painter, const char* kind, Color color) {
    for (const Operation& operation : painter.operations) {
        if (operation.kind == kind && operation.color == color) return true;
    }
    return false;
}

// Authored colours (owner decision T4-1): a ground paints the background
// as its material's only fill, keeping its border; text, marks and rules
// take the foreground; a disabled part's text and marks keep the theme's
// disabled colours, and a fill with a content colour shows that.
void authored_colors(const Control& control) {
    const Color ground = Color::rgba(250, 220, 120);
    const Color ink = Color::rgba(120, 20, 90);
    PartPaint face;
    face.role = PartRole::face;
    face.family = ControlVisualRole::button;
    face.bounds = {0.0, 0.0, 60.0, 24.0};
    RecordingPainter plain_face;
    paint_part(plain_face, control, face);
    face.authored_background.set(ground);
    RecordingPainter styled_face;
    paint_part(styled_face, control, face);
    const bool filled = recorded(styled_face, "fill", ground) || recorded(styled_face, "fill_rounded", ground);
    require(filled && styled_face.count("stroke") + styled_face.count("stroke_rounded") ==
                          plain_face.count("stroke") + plain_face.count("stroke_rounded"),
            "a face paints the authored background as its fill and keeps its border");
    face.authored_background.reset();
    face.authored_foreground.set(ink);
    RecordingPainter inked_face;
    paint_part(inked_face, control, face);
    require(!recorded(inked_face, "fill", ink) && !recorded(inked_face, "fill_rounded", ink),
            "a face reads no foreground");

    PartPaint label;
    label.role = PartRole::label;
    label.family = ControlVisualRole::button;
    label.bounds = {0.0, 0.0, 60.0, 24.0};
    label.text = lend_paint_text("Cell");
    label.authored_foreground.set(ink);
    label.authored_background.set(ground);
    RecordingPainter styled_label;
    paint_part(styled_label, control, label);
    const bool grounded = recorded(styled_label, "fill", ground) || recorded(styled_label, "fill_rounded", ground);
    require(recorded(styled_label, "text", ink) && !grounded,
            "a label draws in the authored foreground and paints no background");
    label.states.insert(AnatomyState::disabled);
    const Theme& theme = control.effective_theme();
    const ControlVisualContext off = part_visual_context(control, label.states);
    RecordingPainter disabled_label;
    paint_part(disabled_label, control, label);
    require(recorded(disabled_label, "text", theme.resolve(label.family, off).text),
            "a disabled label keeps the theme's disabled text colour");

    PartPaint check;
    check.role = PartRole::indicator;
    check.family = ControlVisualRole::button;
    check.mark = PartMark::check;
    check.bounds = {0.0, 0.0, 12.0, 9.0};
    check.authored_foreground.set(ink);
    RecordingPainter inked_check;
    paint_part(inked_check, control, check);
    require(inked_check.count("line") == 2U && recorded(inked_check, "line", ink),
            "a mark is inked with the authored foreground");
    PartPaint rule;
    rule.role = PartRole::divider;
    rule.family = ControlVisualRole::panel;
    rule.bounds = {0.0, 0.0, 60.0, 1.0};
    rule.authored_foreground.set(ink);
    RecordingPainter inked_rule;
    paint_part(inked_rule, control, rule);
    require(inked_rule.operations.size() == 1U && recorded(inked_rule, "line", ink),
            "a rule is drawn in the authored foreground");

    PartPaint sample;
    sample.role = PartRole::fill;
    sample.family = ControlVisualRole::menu_item;
    sample.bounds = {0.0, 0.0, 12.0, 12.0};
    sample.content_color.set(Color::rgba(192, 0, 0));
    sample.authored_background.set(ground);
    RecordingPainter shown;
    paint_part(shown, control, sample);
    require(shown.operations.size() == 1U && shown.operations[0].color == *sample.content_color.value(),
            "a fill with a content colour shows the content colour");

    PartGeometry first = PartGeometry::from_bounds({0.0, 0.0, 10.0, 10.0});
    PartGeometry second = first;
    second.authored_background.set(ground);
    PartGeometry third = first;
    third.authored_foreground.set(ink);
    require(!(first == second) && !(first == third) && !(second == third),
            "a part's geometry record carries its authored colours");
}

// A clear plate: one solid fill with no coverage.
// Control colours (WinForms' BackColor and ForeColor): a part without its
// own authored colours takes its control's; a container's colours flow to
// descendants that set none; an inherited background leaves wells alone
// while the control's own fills them; a part's own colours stand over the
// control's; and disabled text stays the theme's.
void control_colors() {
    const Color ground = Color::rgba(240, 200, 90);
    const Color ink = Color::rgba(30, 90, 40);
    const Color own = Color::rgba(200, 230, 250);
    const Color part_ground = Color::rgba(90, 40, 120);
    const std::shared_ptr<Control> parent = make_control<Control>(StableId("part.colors"));
    const std::shared_ptr<Control> child = make_control<Control>(StableId("part.colors.child"));
    (*parent).add_child(child);
    (*parent).back_color = stxlib::Optional<Color>::of(ground);
    (*parent).fore_color = stxlib::Optional<Color>::of(ink);
    require((*child).back_color.read().absent() && (*child).fore_color.read().absent() &&
                (*child).ambient_back_color() == stxlib::Optional<Color>::of(ground) &&
                (*child).ambient_fore_color() == stxlib::Optional<Color>::of(ink),
            "a control without its own colours takes its parent's");

    PartPaint face;
    face.role = PartRole::face;
    face.family = ControlVisualRole::button;
    face.bounds = {0.0, 0.0, 60.0, 24.0};
    RecordingPainter inherited_face;
    paint_part(inherited_face, *child, face);
    require(recorded(inherited_face, "fill", ground) || recorded(inherited_face, "fill_rounded", ground),
            "a face takes an inherited background");
    PartPaint well = face;
    well.role = PartRole::well;
    RecordingPainter inherited_well;
    paint_part(inherited_well, *child, well);
    require(!recorded(inherited_well, "fill", ground) && !recorded(inherited_well, "fill_rounded", ground),
            "an inherited background leaves a well alone");
    (*child).back_color = stxlib::Optional<Color>::of(own);
    RecordingPainter own_well;
    paint_part(own_well, *child, well);
    require(recorded(own_well, "fill", own) || recorded(own_well, "fill_rounded", own),
            "a control's own background fills its well");
    face.authored_background.set(part_ground);
    RecordingPainter part_face;
    paint_part(part_face, *child, face);
    const bool part_filled = recorded(part_face, "fill", part_ground) || recorded(part_face, "fill_rounded", part_ground);
    const bool own_filled = recorded(part_face, "fill", own) || recorded(part_face, "fill_rounded", own);
    require(part_filled && !own_filled, "a part's own authored background stands over the control's");

    PartPaint label;
    label.role = PartRole::label;
    label.family = ControlVisualRole::button;
    label.bounds = {0.0, 0.0, 60.0, 24.0};
    label.text = lend_paint_text("Cell");
    RecordingPainter inherited_label;
    paint_part(inherited_label, *child, label);
    require(recorded(inherited_label, "text", ink), "a label draws in an inherited foreground");
    label.states.insert(AnatomyState::disabled);
    const ControlVisualContext off = part_visual_context(*child, label.states);
    const Color disabled_text = (*child).effective_theme().resolve(label.family, off).text;
    RecordingPainter disabled_label;
    paint_part(disabled_label, *child, label);
    require(recorded(disabled_label, "text", disabled_text) && !recorded(disabled_label, "text", ink),
            "a disabled label keeps the theme's disabled text under a control's foreground");

    (*child).back_color = stxlib::Optional<Color>::none();
    require((*child).ambient_back_color() == stxlib::Optional<Color>::of(ground), "clearing a control's colour restores its parent's");
    (*parent).back_color = stxlib::Optional<Color>::none();
    (*parent).fore_color = stxlib::Optional<Color>::none();
    require((*child).ambient_back_color().absent() && (*child).ambient_fore_color().absent(),
            "with no colours set anywhere the theme's stand");
}

bool clear_fill(const MaterialFillLayer& fill) noexcept {
    const bool clear = fill.kind == MaterialFillKind::solid && fill.color.alpha == 0U;
    return clear;
}

// Every family has a registered name, and the tooltip family has its own
// recipe (owner decision RB-38) apart from the card it borrowed before.
void families() {
    for (std::size_t index = 0; index < control_visual_role_count; ++index) {
        require(!control_visual_role_name(static_cast<ControlVisualRole>(index)).empty(),
                "every recipe family has a registered name");
    }
    require(control_visual_role_name(ControlVisualRole::tool_tip) == "tool_tip" &&
                control_visual_role_name(ControlVisualRole::count).empty(),
            "the tooltip family is registered as tool_tip");
    const std::shared_ptr<const Theme> theme = test_support::professional_theme();
    const ControlVisualContext normal{};
    const ControlVisualRecipe& tool_tip = (*theme).resolve(ControlVisualRole::tool_tip, normal);
    const ControlVisualRecipe& card = (*theme).resolve(ControlVisualRole::card, normal);
    require(tool_tip.material.fills.front().color == Color::rgba(255, 255, 225) &&
                tool_tip.material.border.present() && (*tool_tip.material.border.value()).color == Color::rgba(104, 111,
                                                                                                               118) &&
                tool_tip.material.corner_radius == 0.0 && tool_tip.text == Color::rgba(0, 0, 0) &&
                !(tool_tip.material == card.material),
            "windows-professional's tooltip family keeps the plain tooltip's face, edge and text");

    // The link families (owner decision W-Q5): clear plates in every state,
    // the compatibility style's link colour in every enabled state (hover
    // keeps it) and its disabled text when disabled.
    require(control_visual_role_name(ControlVisualRole::link) == "link" &&
                control_visual_role_name(ControlVisualRole::visited_link) == "visited_link",
            "the link families are registered as link and visited_link");
    const BasicControlStyle& compatibility = (*theme).basic_style();
    const ControlVisualRole links[] = {ControlVisualRole::link, ControlVisualRole::visited_link};
    for (const ControlVisualRole family : links) {
        const Color expected = family == ControlVisualRole::link ? compatibility.link : compatibility.visited_link;
        for (std::size_t index = 0; index < control_surface_state_count; ++index) {
            const ControlSurfaceState state = static_cast<ControlSurfaceState>(index);
            const Color text = state == ControlSurfaceState::disabled ? compatibility.disabled_text : expected;
            for (const bool selected : {false, true}) {
                ControlVisualContext context;
                context.surface = state;
                context.selected = selected;
                const ControlVisualRecipe& recipe = (*theme).resolve(family, context);
                const bool clear = std::all_of(recipe.material.fills.begin(), recipe.material.fills.end(),
                                               &clear_fill) &&
                                   (recipe.material.border.absent() ||
                                    (*recipe.material.border.value()).color.alpha == 0U);
                require(recipe.text == text && clear, "a link family draws only its text, in the link's colour");
            }
        }
    }
}

// The W-4 vocabulary (T4's answer to D8): the notice and badge families
// and the search and severity marks are registered, a badge greys only when
// disabled, and each new mark draws in the part's box in glyph ink.
void w4_vocabulary(Control& control) {
    require(control_visual_role_name(ControlVisualRole::notice) == "notice" &&
                control_visual_role_name(ControlVisualRole::badge) == "badge",
            "the W-4 families are registered as notice and badge");
    require(part_mark_name(PartMark::search) == "search" && part_mark_name(PartMark::information) == "information" &&
                part_mark_name(PartMark::warning) == "warning" && part_mark_name(PartMark::success) == "success",
            "the W-4 marks are registered by name");
    const std::shared_ptr<const Theme> theme = test_support::professional_theme();
    ControlVisualContext resting{};
    ControlVisualContext lit{};
    lit.surface = ControlSurfaceState::hot;
    ControlVisualContext greyed{};
    greyed.surface = ControlSurfaceState::disabled;
    const ControlVisualRecipe& badge = (*theme).resolve(ControlVisualRole::badge, resting);
    require((*theme).resolve(ControlVisualRole::badge, lit) == badge, "a badge has no hot look");
    require(!((*theme).resolve(ControlVisualRole::badge, greyed) == badge), "a disabled badge greys");
    const PartMark marks[] = {PartMark::search, PartMark::information, PartMark::warning, PartMark::success};
    for (const PartMark mark : marks) {
        RecordingPainter painter;
        PartPaint part{};
        part.role = PartRole::glyph;
        part.mark = mark;
        part.bounds = Rect{4.0, 6.0, 16.0, 16.0};
        paint_part(painter, control, part);
        require(!painter.operations.empty(), "a W-4 mark draws");
        for (const Operation& operation : painter.operations) {
            if (operation.kind == "save" || operation.kind == "restore" || operation.kind == "clip") continue;
            require(operation.bounds.x >= 4.0 && operation.bounds.y >= 6.0 &&
                        operation.bounds.x + operation.bounds.width <= 20.0 &&
                        operation.bounds.y + operation.bounds.height <= 22.0,
                    "a W-4 mark stays in its box");
        }
    }
}

// The window-state marks (the MDI follow-up to DK decisions 60 to 63): a
// frame's minimize, maximize and restore buttons draw marks of their own,
// registered by name, inked in glyph ink inside the part's box, each a
// different drawing; maximize and restore share the two-unit caption band.
void window_state_marks(Control& control) {
    require(part_mark_name(PartMark::minimize) == "minimize" && part_mark_name(PartMark::maximize) == "maximize" &&
                part_mark_name(PartMark::restore) == "restore",
            "the window-state marks are registered by name");
    const PartMark marks[] = {PartMark::minimize, PartMark::maximize, PartMark::restore};
    std::vector<std::size_t> counts{};
    for (const PartMark mark : marks) {
        RecordingPainter painter;
        PartPaint part{};
        part.role = PartRole::glyph;
        part.mark = mark;
        part.bounds = Rect{4.0, 6.0, 16.0, 16.0};
        paint_part(painter, control, part);
        require(!painter.operations.empty(), "a window-state mark draws");
        std::size_t drawn = 0U;
        for (const Operation& operation : painter.operations) {
            if (operation.kind == "save" || operation.kind == "restore" || operation.kind == "clip") continue;
            ++drawn;
            require(operation.bounds.x >= 4.0 && operation.bounds.y >= 6.0 &&
                        operation.bounds.x + operation.bounds.width <= 20.0 &&
                        operation.bounds.y + operation.bounds.height <= 22.0,
                    "a window-state mark stays in its box");
        }
        counts.push_back(drawn);
    }
    require(counts[0] == 1U, "minimize is one rule");
    require(counts[1] == 4U, "maximize is a caption band and three edges");
    require(counts[2] > counts[1], "restore draws the front outline and the back one's visible edges");
    RecordingPainter tiny;
    PartPaint small{};
    small.role = PartRole::glyph;
    small.mark = PartMark::restore;
    small.bounds = Rect{0.0, 0.0, 6.0, 6.0};
    paint_part(tiny, control, small);
    std::size_t tiny_drawn = 0U;
    for (const Operation& operation : tiny.operations) {
        if (operation.kind == "save" || operation.kind == "restore" || operation.kind == "clip") continue;
        ++tiny_drawn;
    }
    require(tiny_drawn == 0U, "a box too small for two outlines draws no restore mark");
}

// The drawing operations of `mark` in a 22-unit glyph part at (4, 6), each
// required to stay inside the part's box.
std::vector<Operation> capsule_mark_operations(Control& control, PartMark mark) {
    RecordingPainter painter;
    PartPaint part{};
    part.role = PartRole::glyph;
    part.mark = mark;
    part.bounds = Rect{4.0, 6.0, 22.0, 22.0};
    paint_part(painter, control, part);
    std::vector<Operation> drawn{};
    for (const Operation& operation : painter.operations) {
        if (operation.kind == "save" || operation.kind == "restore" || operation.kind == "clip") continue;
        require(operation.bounds.x >= 4.0 && operation.bounds.y >= 6.0 &&
                    operation.bounds.x + operation.bounds.width <= 26.0 &&
                    operation.bounds.y + operation.bounds.height <= 28.0,
                "a capsule mark stays in its box");
        drawn.push_back(operation);
    }
    return drawn;
}

std::size_t count_kind(const std::vector<Operation>& drawn, const std::string& kind) {
    std::size_t total = 0U;
    for (const Operation& operation : drawn) {
        if (operation.kind == kind) ++total;
    }
    return total;
}

// The command capsule's marks (owner ruling 2026-12-04: the capsule is drawn
// by GUI.Forms): registered by name, drawn inside the part's box, and the
// `_off` forms are their figures crossed by one slash in the muted colour;
// the muted speaker also loses its four wave strokes.
void capsule_marks(Control& control) {
    struct Named final {
        PartMark mark;
        const char* name;
    };
    const Named named[] = {{PartMark::ellipsis, "ellipsis"},       {PartMark::music, "music"},
                           {PartMark::music_off, "music_off"},     {PartMark::speaker, "speaker"},
                           {PartMark::speaker_off, "speaker_off"}, {PartMark::motion, "motion"},
                           {PartMark::motion_off, "motion_off"},   {PartMark::gear, "gear"}};
    for (const Named& entry : named)
        require(part_mark_name(entry.mark) == entry.name, "a capsule mark is registered by name");
    const std::vector<Operation> ellipsis = capsule_mark_operations(control, PartMark::ellipsis);
    require(ellipsis.size() == 3U && count_kind(ellipsis, "fill_rounded") == 3U, "the ellipsis is three dots");
    const std::vector<Operation> gear = capsule_mark_operations(control, PartMark::gear);
    require(count_kind(gear, "line") == 8U && count_kind(gear, "stroke_rounded") == 1U,
            "the gear is eight teeth and a ring");
    const std::vector<Operation> speaker = capsule_mark_operations(control, PartMark::speaker);
    require(count_kind(speaker, "polygon") == 1U && count_kind(speaker, "line") == 4U,
            "the speaker is a cone and two waves");
    const std::vector<Operation> speaker_off = capsule_mark_operations(control, PartMark::speaker_off);
    require(count_kind(speaker_off, "line") == 1U && speaker_off.size() == speaker.size() - 3U,
            "the muted speaker loses its waves and gains the slash");
    const PartMark plain[] = {PartMark::music, PartMark::motion};
    const PartMark crossed[] = {PartMark::music_off, PartMark::motion_off};
    for (std::size_t index = 0U; index < 2U; ++index) {
        const std::vector<Operation> figure = capsule_mark_operations(control, plain[index]);
        const std::vector<Operation> off = capsule_mark_operations(control, crossed[index]);
        require(!figure.empty() && off.size() == figure.size() + 1U, "an off mark is its figure and one slash");
        require(off.back().kind == "line" && off.back().color != figure.front().color,
                "the slash is drawn in the muted colour, not the glyph ink");
    }
    require(speaker_off.back().color != speaker_off.front().color, "the speaker's slash is muted too");
    // The capsule keeps two stroked arms. The scalable caret fills a
    // single contour whose height is two thirds of its own slot.
    require(part_mark_name(PartMark::back) == "back", "the back mark is registered by name");
    const std::vector<Operation> back = capsule_mark_operations(control, PartMark::back);
    require(back.size() == 2U && count_kind(back, "line") == 2U, "the back arrow is two arms");
    const std::vector<Operation> caret = capsule_mark_operations(control, PartMark::chevron_left);
    double back_height = 0.0;
    for (const Operation& arm : back) {
        require(std::abs(arm.radius - 2.4) < 1e-12, "the back arrow's arms are 2.4 units wide");
        back_height += arm.bounds.height;
    }
    require(std::abs(back_height - 22.0 * 0.56) < 1e-9,
            "the back arrow spans 0.56 of the square");
    require(caret.size() == 1U && caret.front().kind == "polygon" &&
                std::abs(caret.front().bounds.height - 44.0 / 3.0) < 1e-9,
            "the navigation chevron scales as one continuous contour");
}

} // namespace

// A dotted focus ring (design language: the default theme's ring) is square
// dots one focus width across, one every two widths, centred on the ring the
// solid stroke would follow: the house ring three units inside the bounds.
void dotted_focus() {
    const std::unique_ptr<ThemeDefinition> held_definition = test_support::professional_definition();
    ThemeDefinition& definition = *held_definition;
    definition.id = "dotted-focus";
    for (ControlRoleRecipes& role : definition.roles) {
        for (ControlVisualRecipe& recipe : role.ordinary) recipe.dotted_focus = true;
        for (ControlVisualRecipe& recipe : role.selected) recipe.dotted_focus = true;
    }
    const std::shared_ptr<Control> control = make_control<Control>(StableId("part.dotted"));
    (*control).set_theme_override(Theme::create(definition));
    PartPaint focus;
    focus.role = PartRole::focus;
    focus.bounds = {0.0, 0.0, 40.0, 20.0};
    focus.family = ControlVisualRole::button;
    focus.states = states_of(AnatomyState::focus_visible);
    RecordingPainter painter;
    paint_part(painter, *control, focus);
    const ControlVisualRecipe& recipe = (*control).effective_theme().resolve(
        ControlVisualRole::button, part_visual_context(*control, focus.states));
    require(recipe.dotted_focus && recipe.focus_width == 1.0, "the test theme's ring is dotted, one unit wide");
    // The house ring inset by max(3, default width + 1) = 3: a 34 by 14
    // ring whose stroke's dots start at (2.5, 2.5), 17 across and 7 down on
    // each side.
    const double inset = std::max(3.0, recipe.default_width + 1.0);
    const double across = 40.0 - inset * 2.0;
    const double down = 20.0 - inset * 2.0;
    const std::size_t expected = static_cast<std::size_t>(std::ceil(across / 2.0) + std::ceil(down / 2.0)) * 2U;
    bool squares = true;
    bool inked = true;
    for (const Operation& operation : painter.operations) {
        squares = squares && operation.bounds.width == 1.0 && operation.bounds.height == 1.0;
        inked = inked && operation.color == recipe.focus_ring;
    }
    require(count_kind(painter.operations, "fill") == expected && painter.operations.size() == expected && squares && inked,
            "a dotted ring is one-unit dots in the focus colour, one every two units, and no stroke");
    const Operation& first = painter.operations.front();
    require(first.bounds.x == inset - 0.5 && first.bounds.y == inset - 0.5,
            "the first dot sits on the ring's top-left corner");

    // A dotted outline far thinner than a device pixel, or a side holding
    // more dots than the bound, is stroked solid: one operation, not
    // millions of dots (A-gf-core-14-F1).
    for (ControlRoleRecipes& role : definition.roles) {
        for (ControlVisualRecipe& recipe_written : role.ordinary) recipe_written.focus_width = 0.00001;
        for (ControlVisualRecipe& recipe_written : role.selected) recipe_written.focus_width = 0.00001;
    }
    (*control).set_theme_override(Theme::create(definition));
    RecordingPainter hairline;
    paint_part(hairline, *control, focus);
    require(count_kind(hairline.operations, "fill") == 0U && count_kind(hairline.operations, "stroke_rounded") == 1U,
            "a dotted ring thinner than half a unit is stroked solid");
    for (ControlRoleRecipes& role : definition.roles) {
        for (ControlVisualRecipe& recipe_written : role.ordinary) recipe_written.focus_width = 1.0;
        for (ControlVisualRecipe& recipe_written : role.selected) recipe_written.focus_width = 1.0;
    }
    (*control).set_theme_override(Theme::create(definition));
    focus.bounds = {0.0, 0.0, 100000.0, 20.0};
    RecordingPainter long_side;
    paint_part(long_side, *control, focus);
    require(count_kind(long_side.operations, "fill") == 0U && count_kind(long_side.operations, "stroke_rounded") == 1U,
            "a side of more than 4096 dots is stroked solid");
}

// The pointed face (the raised breadcrumb's shape): its nose narrows to a
// tip at the middle of the right edge, the point is clamped to the width,
// and hit testing follows the painted shape. Only surface roles point; a
// label ignores the point.
void pointed_faces(const Control& control) {
    const Rect bounds{10.0, 0.0, 40.0, 20.0};
    require(pointed_face_contains(bounds, 8.0, {49.0, 10.0}), "the tip is inside the face");
    require(!pointed_face_contains(bounds, 8.0, {49.0, 1.0}), "the corner beside the nose is outside");
    require(pointed_face_contains(bounds, 8.0, {41.0, 1.0}), "the body before the shoulder is inside");
    require(!pointed_face_contains(bounds, 8.0, {9.0, 10.0}), "a point left of the face is outside");
    require(pointed_face_contains(bounds, 0.0, {49.0, 1.0}), "without a point the face is square");
    require(!pointed_face_contains(bounds, 100.0, {30.0, 1.0}), "the point is clamped to the width");
    PartPaint face;
    face.role = PartRole::face;
    face.family = ControlVisualRole::button;
    face.bounds = bounds;
    RecordingPainter square;
    paint_part(square, control, face);
    face.point.set(8.0);
    RecordingPainter pointed;
    paint_part(pointed, control, face);
    require(pointed.operations.size() > square.operations.size(), "a pointed face paints its nose strips");
    PartPaint label;
    label.role = PartRole::label;
    label.bounds = bounds;
    label.text = lend_paint_text("Segment");
    RecordingPainter plain_label;
    paint_part(plain_label, control, label);
    label.point.set(8.0);
    RecordingPainter pointed_label;
    paint_part(pointed_label, control, label);
    require(pointed_label.operations.size() == plain_label.operations.size(), "a label ignores the point");
}

int main() {
    dotted_focus();
    const std::shared_ptr<Control> control = make_control<Control>(StableId("part.painting"));
    silent_roles(*control);
    surfaces_and_cues(*control);
    marks_and_text(*control);
    arrow_geometry(*control);
    huge_and_nan_marks(*control);
    state_context(*control);
    overlay_shadow(*control);
    theme_without_overlay_shadow();
    content_colors(*control);
    authored_colors(*control);
    control_colors();
    families();
    w4_vocabulary(*control);
    window_state_marks(*control);
    capsule_marks(*control);
    pointed_faces(*control);
    std::cout << "by-role paint path: silent roles, surfaces, cues, marks, text, states, overlay shadow, "
                 "content colours, authored colours, control colours, families, window-state marks, capsule marks and pointed faces passed\n";
    return 0;
}
