#pragma once

// A painter that logs every fill, stroke, line, image and text at its
// absolute place, translations applied, so that two drawings that differ
// only in how they reach a place (an item piece replayed under a
// translation, stage C) compare equal.

#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/paint_types/paint_types.hpp"
#include "gui_forms/types/painter/painter.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace gui_forms::test_support {

// Logs every draw at its absolute place: translations applied, clips
// noted as rectangles at theirs.
class FlatteningPainter final : public Painter {
public:
    std::string log;

    void save() override { saved_.push_back(origin_); }
    void restore() override {
        if (saved_.empty()) return;
        origin_ = saved_.back();
        saved_.pop_back();
    }
    void translate(Point offset) override { origin_ = Point{origin_.x + offset.x, origin_.y + offset.y}; }
    void clip_rect(Rect rect) override { line("clip", rect, Color{}); }
    void fill_rect(Rect rect, Color color) override { line("fill", rect, color); }
    void stroke_rect(Rect rect, Color color, double) override { line("stroke", rect, color); }
    void draw_line(Point from, Point to, Color color, double) override {
        line("line", Rect{from.x, from.y, to.x - from.x, to.y - from.y}, color);
    }
    void draw_image(ImageId, Rect bounds, double) override { line("image", bounds, Color{}); }
    void draw_text_utf8(Point origin, std::string_view text, FontSpec, Color color) override {
        log += "text " + std::string(text) + " ";
        line("at", Rect{origin.x, origin.y, 0.0, 0.0}, color);
    }

private:
    void line(std::string_view what, Rect rect, Color color) {
        log += std::string(what) + " " + std::to_string(rect.x + origin_.x) + " " + std::to_string(rect.y + origin_.y) +
               " " + std::to_string(rect.width) + " " + std::to_string(rect.height) + " " +
               std::to_string(color.red) + "\n";
    }

    Point origin_{};
    std::vector<Point> saved_{};
};

} // namespace gui_forms::test_support
