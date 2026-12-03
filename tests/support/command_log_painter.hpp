#pragma once

#include "gui_forms/engine/part_raster/part_raster.hpp"
#include "gui_forms/types/painter/painter.hpp"

#include <cstddef>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>

namespace gui_forms::test_support {

// Writes one line per painter call it receives, with the call's values, so
// that two paints can be compared command by command (stage B's reference:
// retained presenting against the immediate path). A part raster is named
// by its pixel size and scale, never its address, which differs between two
// windows. Calls it does not override take Painter's defaults, which come
// back here as the calls they are made of.
class CommandLogPainter final : public Painter {
public:
    std::string log;

    void save() override { log += "save\n"; }
    void restore() override { log += "restore\n"; }
    void translate(Point offset) override { line("translate", {offset.x, offset.y}); }
    void clip_rect(Rect rect) override { line("clip_rect", {rect.x, rect.y, rect.width, rect.height}); }
    void clip_rounded_rect(Rect rect, double radius) override {
        line("clip_rounded_rect", {rect.x, rect.y, rect.width, rect.height, radius});
    }
    void fill_rect(Rect rect, Color color) override {
        line("fill_rect", {rect.x, rect.y, rect.width, rect.height}, color);
    }
    void fill_rounded_rect(Rect rect, double radius, Color color) override {
        line("fill_rounded_rect", {rect.x, rect.y, rect.width, rect.height, radius}, color);
    }
    void stroke_rect(Rect rect, Color color, double width) override {
        line("stroke_rect", {rect.x, rect.y, rect.width, rect.height, width}, color);
    }
    void stroke_rounded_rect(Rect rect, double radius, Color color, double width) override {
        line("stroke_rounded_rect", {rect.x, rect.y, rect.width, rect.height, radius, width}, color);
    }
    void draw_box_shadow(Rect rect, double corner_radius, Point offset, double blur_radius, double spread,
                         Color color) override {
        line("draw_box_shadow", {rect.x, rect.y, rect.width, rect.height, corner_radius, offset.x, offset.y,
                                 blur_radius, spread}, color);
    }
    void draw_retained_box_shadow(Rect rect, double corner_radius, Point offset, double blur_radius, double spread,
                                  Color color, const std::shared_ptr<RetainedDrawCache>&) override {
        draw_box_shadow(rect, corner_radius, offset, blur_radius, spread, color);
    }
    void draw_line(Point from, Point to, Color color, double width) override {
        line("draw_line", {from.x, from.y, to.x, to.y, width}, color);
    }
    void draw_text_utf8(Point origin, std::string_view text, FontSpec font, Color color) override {
        line("draw_text", {origin.x, origin.y, font.size}, color);
        log += std::string(text);
        log += '\n';
    }
    void draw_retained_text_utf8(Point origin, std::string_view text, FontSpec font, Color color,
                                 const std::shared_ptr<RetainedDrawCache>&) override {
        draw_text_utf8(origin, text, font, color);
    }
    void draw_image(ImageId image, Rect destination, double opacity) override {
        line("draw_image", {static_cast<double>(image.value), destination.x, destination.y, destination.width,
                            destination.height, opacity});
    }
    void draw_part_raster(const std::shared_ptr<const PartRaster>& raster, Point origin, double opacity) override {
        const double width = raster ? static_cast<double>((*raster).extent().width) : -1.0;
        const double height = raster ? static_cast<double>((*raster).extent().height) : -1.0;
        line("draw_part_raster", {width, height, origin.x, origin.y, opacity});
    }
    void begin_group(const PaintGroup& group) override {
        line("begin_group", {group.bounds.x, group.bounds.y, group.bounds.width, group.bounds.height, group.opacity});
    }
    void end_group() override { log += "end_group\n"; }

private:
    void line(std::string_view name, std::initializer_list<double> values, Color color = Color{}) {
        log += std::string(name);
        for (const double value : values) {
            log += ' ';
            log += std::to_string(value);
        }
        log += " #";
        log += std::to_string(color.red);
        log += ',';
        log += std::to_string(color.green);
        log += ',';
        log += std::to_string(color.blue);
        log += ',';
        log += std::to_string(color.alpha);
        log += '\n';
    }
};

} // namespace gui_forms::test_support
