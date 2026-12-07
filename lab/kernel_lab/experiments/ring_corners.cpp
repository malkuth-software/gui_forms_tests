// Kernel lab experiment (README.md, "Experiments"): how Skia's canvas covers a
// stroked rectangle's corner pixels through drawDRRect, against the kernel's
// drrect_coverage.
#include "include/core/SkBitmap.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"
#include "stx_skia/generator_kernels.hpp"
#include <cstdio>

static unsigned coverage_at(const stx_skia::kernels::CoverageView& view, const int x, const int y) {
    return view.pixels[std::size_t(y - view.top) * view.row_bytes + std::size_t(x - view.left)];
}

static void round_outer(float l, float t, float r, float b, float w, float radius) {
    SkBitmap bitmap;
    bitmap.allocN32Pixels(int(r) + 8, int(b) + 8);
    bitmap.eraseColor(SK_ColorTRANSPARENT);
    SkCanvas canvas(bitmap);
    SkPaint paint;
    paint.setAntiAlias(true);
    paint.setColor(SK_ColorWHITE);
    canvas.drawDRRect(SkRRect::MakeRectXY(SkRect::MakeLTRB(l, t, r, b), radius, radius),
                      SkRRect::MakeRect(SkRect::MakeLTRB(l + w, t + w, r - w, b - w)), paint);
    std::printf("canvas drawDRRect, outer corners rounded %g: tl=%u br=%u\n", radius,
                SkColorGetA(bitmap.getColor(int(l), int(t))), SkColorGetA(bitmap.getColor(int(r) - 1, int(b) - 1)));
}

static void run(float l, float t, float r, float b, float w) {
    SkBitmap bitmap;
    bitmap.allocN32Pixels(int(r) + 8, int(b) + 8);
    bitmap.eraseColor(SK_ColorTRANSPARENT);
    SkCanvas canvas(bitmap);
    SkPaint paint;
    paint.setAntiAlias(true);
    paint.setColor(SK_ColorWHITE);
    const SkRRect outer = SkRRect::MakeRect(SkRect::MakeLTRB(l, t, r, b));
    const SkRRect inner = SkRRect::MakeRect(SkRect::MakeLTRB(l + w, t + w, r - w, b - w));
    canvas.drawDRRect(outer, inner, paint);
    std::printf("canvas drawDRRect corner alphas: tl=%u tr=%u bl=%u br=%u edge=%u\n",
                SkColorGetA(bitmap.getColor(int(l), int(t))), SkColorGetA(bitmap.getColor(int(r) - 1, int(t))),
                SkColorGetA(bitmap.getColor(int(l), int(b) - 1)), SkColorGetA(bitmap.getColor(int(r) - 1, int(b) - 1)),
                SkColorGetA(bitmap.getColor(int(l) + 5, int(t))));
    bitmap.eraseColor(SK_ColorTRANSPARENT);
    SkPathBuilder ring(SkPathFillType::kEvenOdd);
    ring.addRect(outer.rect());
    ring.addRect(inner.rect());
    canvas.drawPath(ring.detach(), paint);
    std::printf("canvas even-odd rect path:      tl=%u tr=%u bl=%u br=%u\n",
                SkColorGetA(bitmap.getColor(int(l), int(t))), SkColorGetA(bitmap.getColor(int(r) - 1, int(t))),
                SkColorGetA(bitmap.getColor(int(l), int(b) - 1)), SkColorGetA(bitmap.getColor(int(r) - 1, int(b) - 1)));
    stx_skia::kernels::CoverageScratch scratch;
    const SkIRect area = SkIRect::MakeLTRB(int(l) - 1, int(t) - 1, int(r) + 1, int(b) + 1);
    scratch.reserve(std::size_t(area.width()) * area.height(), 0);
    const stx_skia::kernels::GeneratorStatus status =
        stx_skia::kernels::drrect_coverage(stx_skia::kernels::identity_map(), outer, inner, area, scratch);
    const stx_skia::kernels::CoverageView view = scratch.view();
    std::printf("kernel drrect_coverage (%d):     tl=%u tr=%u bl=%u br=%u\n", int(status),
                coverage_at(view, int(l), int(t)), coverage_at(view, int(r) - 1, int(t)),
                coverage_at(view, int(l), int(b) - 1), coverage_at(view, int(r) - 1, int(b) - 1));
}

int main() {
    round_outer(282, 174, 782, 484, 1, 0.5F);
    round_outer(596, 1064, 1076, 1364, 2, 1.0F);
    run(282, 174, 782, 484, 1);
    run(596, 1064, 1076, 1364, 2);
    run(1086, 670, 1192, 724, 1);
    return 0;
}
