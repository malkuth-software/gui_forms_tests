#pragma once

#include "gui_forms/engine/part_raster/part_raster.hpp"
#include "gui_forms/types/painter/painter.hpp"

#include <cstddef>
#include <cstdint>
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
    // One line per frame batch item (draw_frame), its kind and, for a chunk
    // item, its origin; the items are then drawn by Painter's default, whose
    // calls land in `log` as before.
    std::string items;

    std::uint64_t draw_frame(const FrameBatch& batch) override {
        for (const FrameBatchItem& item : batch.items) {
            if (item.kind == FrameBatchItemKind::chunk) {
                line_into(items, "chunk", {item.frame.origin.x, item.frame.origin.y, item.frame.scale});
            } else if (item.kind == FrameBatchItemKind::window_chunk) {
                items += "window_chunk\n";
            } else if (item.kind == FrameBatchItemKind::group_begin) {
                items += "group_begin\n";
            } else if (item.kind == FrameBatchItemKind::paint_item) {
                line_into(items, "paint_item", {item.frame.origin.x, item.frame.origin.y,
                                                static_cast<double>(item.paint_index)});
            } else {
                items += "group_end\n";
            }
        }
        const std::uint64_t replayed = Painter::draw_frame(batch);
        return replayed;
    }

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
    // `name` and `values` as one line of `into`.
    static void line_into(std::string& into, std::string_view name, std::initializer_list<double> values) {
        into += std::string(name);
        for (const double value : values) {
            into += ' ';
            into += std::to_string(value);
        }
        into += '\n';
    }
};

} // namespace gui_forms::test_support
