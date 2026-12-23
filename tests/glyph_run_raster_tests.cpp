#include "src/render/text/glyph_run/glyph_run_raster.hpp"
#include "src/core/resources/fonts/program_typefaces.hpp"
#include "gui_forms/allocation/statistics/allocation_statistics.hpp"
#include "support/test_paths.hpp"

#include <stxlib/glyph_face.hpp>
#include <stxlib/view.hpp>

#include <array>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

// ADR-004 glyph-run rasterization through STXlib's glyph face: light
// auto-hinting, grayscale, integer 26.6 placement with a snapped baseline
// and a 1/64 pixel horizontal phase.
namespace {
using namespace gui_forms;
using namespace gui_forms::render::text;

void require(const bool condition, const char* message) {
    if (condition) return;
    std::cerr << message << '\n';
    std::exit(1);
}

std::vector<std::byte> read_file(const char* path) {
    std::ifstream stream(path, std::ios::binary);
    require(static_cast<bool>(stream), "font fixture opens");
    const std::vector<char> characters((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    std::vector<std::byte> bytes(characters.size());
    for (std::size_t index = 0; index < characters.size(); ++index) bytes[index] = static_cast<std::byte>(characters[index]);
    return bytes;
}

double ink(const GlyphRunCoverage& coverage) {
    double total = 0.0;
    for (const std::uint8_t value : coverage.pixels) total += static_cast<double>(value) / 255.0;
    return total;
}

const std::string corpus = "Hamburgefonstiv quick brown fox 0123456789 Help";

void origin_keeps_phase_and_snaps_baseline() {
    const GlyphRunOrigin positive = glyph_run_origin(10.25, 20.6);
    require(positive.pixel_x == 10 && positive.phase_x == 16 && positive.pixel_y == 21, "positive origin phase and baseline");
    const GlyphRunOrigin negative = glyph_run_origin(-0.5, -2.4);
    require(negative.pixel_x == -1 && negative.phase_x == 32 && negative.pixel_y == -2, "negative origin floors its pixel");
    const GlyphRunOrigin whole = glyph_run_origin(7.0, 3.0);
    require(whole.pixel_x == 7 && whole.phase_x == 0 && whole.pixel_y == 3, "whole-pixel origin has no phase");
}

void rasterization_is_deterministic_and_scales(const char* font_path) {
    TextShapeEngine engine;
    require(engine.register_typeface(FontRole::control, 400, false, read_file(font_path)).has_value(), "font registers");
    const FontSpec font{FontRole::control, 13.0, 400, false};
    const ShapedText shaped = engine.shape(corpus, font);
    GlyphRunRasterizer rasterizer(engine);
    const GlyphRunCoverage first = rasterizer.rasterize(shaped, font, 1.0, 0);
    const GlyphRunCoverage again = rasterizer.rasterize(shaped, font, 1.0, 0);
    require(first.width > 0 && first.height > 0 && first.missing_glyphs == 0U, "run rasterizes completely");
    require(first.pixels == again.pixels && first.left == again.left && first.top == again.top,
            "identical input gives identical coverage");
    // The mask spans the shaped advance (within a pixel of side bearings).
    require(std::abs(static_cast<double>(first.width) - shaped.width) < 3.0, "mask width follows the shaped width");
    // Ink is conserved across subpixel phases.
    const GlyphRunCoverage shifted = rasterizer.rasterize(shaped, font, 1.0, 32);
    require(shifted.pixels != first.pixels, "phase moves coverage");
    require(std::abs(ink(shifted) - ink(first)) / ink(first) < 0.03, "phase preserves ink");
    // Ink grows with the square of the device scale.
    const GlyphRunCoverage doubled = rasterizer.rasterize(shaped, font, 2.0, 0);
    const double ratio = ink(doubled) / ink(first);
    require(ratio > 3.6 && ratio < 4.4, "ink scales with device area");
    require(std::abs(static_cast<double>(doubled.width) - shaped.width * 2.0) < 4.0, "2x mask spans twice the width");
}

// FNV-1a over a mask and its placement. Printed so runs on different
// platforms can be compared for byte identity (ADR-004).
std::uint64_t coverage_hash(const GlyphRunCoverage& coverage) {
    std::uint64_t value = 1469598103934665603ULL;
    const std::int64_t header[4]{coverage.left, coverage.top, coverage.width, coverage.height};
    for (const std::int64_t field : header) {
        value ^= static_cast<std::uint64_t>(field);
        value *= 1099511628211ULL;
    }
    for (const std::uint8_t byte : coverage.pixels) {
        value ^= byte;
        value *= 1099511628211ULL;
    }
    return value;
}

// Expected hashes in report order (rapids then carlito; size; scale; phase).
// STXlib's glyph face (face_profile_version 1) moved every text pixel once
// (owner, 2026-11-16); the values are taken from this test's printed output
// on the first build with it, and every CI platform must then reproduce
// them. Recorded 2026-11-16 on macOS arm64.
constexpr std::uint64_t expected_identity[36]{
    0xf2216845d3db4324ULL,  // rapids 9 1 0
    0x5875e3dd64481d62ULL,  // rapids 9 1 23
    0x4339980fb6c81fa4ULL,  // rapids 9 1.5 0
    0x6ac76dcc87dfedd8ULL,  // rapids 9 1.5 23
    0xedffde3263d16282ULL,  // rapids 9 2 0
    0x6019387173adab3bULL,  // rapids 9 2 23
    0x0c6b9d56df6ccee6ULL,  // rapids 13 1 0
    0x86a4f0b52734a665ULL,  // rapids 13 1 23
    0xa7ffae22bc1878f3ULL,  // rapids 13 1.5 0
    0x4a788e31ecbb4dacULL,  // rapids 13 1.5 23
    0x3deef7d00f032e61ULL,  // rapids 13 2 0
    0xb76fc353157ec13bULL,  // rapids 13 2 23
    0x57bee2fba4420ad8ULL,  // rapids 20 1 0
    0x88ac01e1958b5f40ULL,  // rapids 20 1 23
    0x12e434d7abc90a87ULL,  // rapids 20 1.5 0
    0x91566b0600fc02c2ULL,  // rapids 20 1.5 23
    0x21ed4e6172219f5bULL,  // rapids 20 2 0
    0x145525afa9dfc9c4ULL,  // rapids 20 2 23
    0xad488071546243b0ULL,  // carlito 9 1 0
    0x634475f2431c4fb2ULL,  // carlito 9 1 23
    0x4955edfe852762c3ULL,  // carlito 9 1.5 0
    0xdeb471a57c9f12d7ULL,  // carlito 9 1.5 23
    0x838586b0a0a9eb7cULL,  // carlito 9 2 0
    0x6e7fea22916ff85fULL,  // carlito 9 2 23
    0xadc7b95b58a14d8cULL,  // carlito 13 1 0
    0x105c2820f359a885ULL,  // carlito 13 1 23
    0xb7833f77111a732bULL,  // carlito 13 1.5 0
    0x7a146d0d8ad43fd4ULL,  // carlito 13 1.5 23
    0x18abde9712d6d6c5ULL,  // carlito 13 2 0
    0x284536afa630cabbULL,  // carlito 13 2 23
    0x7ca20dc4c0198e6eULL,  // carlito 20 1 0
    0xd22c7675dcac07bdULL,  // carlito 20 1 23
    0x462882802705cea4ULL,  // carlito 20 1.5 0
    0x752620f9abafac1eULL,  // carlito 20 1.5 23
    0xc5cc51b5c95e2525ULL,  // carlito 20 2 0
    0xeefd68169ee0d822ULL,  // carlito 20 2 23
};

std::size_t identity_index = 0;
// Mismatches are counted, not thrown, so one run prints every identity hash.
std::size_t identity_mismatches = 0;

void report_identity_hashes(const char* name, const char* font_path) {
    TextShapeEngine engine;
    require(engine.register_typeface(FontRole::control, 400, false, read_file(font_path)).has_value(), "font registers");
    GlyphRunRasterizer rasterizer(engine);
    const double sizes[3]{9.0, 13.0, 20.0};
    const double scales[3]{1.0, 1.5, 2.0};
    const std::int32_t phases[2]{0, 23};
    for (const double size : sizes) {
        const FontSpec font{FontRole::control, size, 400, false};
        const ShapedText shaped = engine.shape(corpus, font);
        for (const double scale : scales) {
            for (const std::int32_t phase : phases) {
                const GlyphRunCoverage coverage = rasterizer.rasterize(shaped, font, scale, phase);
                const std::uint64_t observed = coverage_hash(coverage);
                std::cout << "identity " << name << ' ' << size << ' ' << scale << ' ' << phase << ' ' << std::hex
                          << observed << std::dec << '\n';
                require(identity_index < 36U, "a reference hash for each identity case");
                if (observed != expected_identity[identity_index]) ++identity_mismatches;
                ++identity_index;
            }
        }
    }
}

// Bold and oblique synthesis, and the unhinted general-transform path used
// by the C drawing API.
void synthesis_and_transforms(const char* font_path, const std::uint64_t (&expected)[5]) {
    TextShapeEngine engine;
    require(engine.register_typeface(FontRole::control, 400, false, read_file(font_path)).has_value(), "font registers");
    const FontSpec font{FontRole::control, 16.0, 400, false};
    const ShapedText shaped = engine.shape(corpus, font);
    GlyphRunRasterizer rasterizer(engine);
    const GlyphRunCoverage plain = rasterizer.rasterize(shaped, font, 1.0, 0);
    const GlyphRunCoverage bold = rasterizer.rasterize(shaped, font, 1.0, 0, {true, false});
    const double bold_ratio = ink(bold) / ink(plain);
    require(bold_ratio > 1.15 && bold_ratio < 1.8, "synthesized bold thickens strokes");
    const GlyphRunCoverage oblique = rasterizer.rasterize(shaped, font, 1.0, 0, {false, true});
    require(oblique.pixels != plain.pixels, "oblique changes coverage");
    // Oblique is drawn unhinted (STXlib takes a matrix only with Fit::none),
    // so it is compared with the hinted plain run as the identity transform is.
    require(std::abs(ink(oblique) - ink(plain)) / ink(plain) < 0.08, "oblique preserves ink");
    // Shear leans tops right: ascenders reach past the plain mask's right edge.
    require(oblique.left + static_cast<std::int32_t>(oblique.width) > plain.left + static_cast<std::int32_t>(plain.width),
            "oblique leans right");

    GlyphRunOrigin origin{};
    const GlyphRunCoverage identity = rasterizer.rasterize_transformed(shaped, font, {}, 10.25, 20.5, {}, origin);
    require(origin.pixel_x == 10 && origin.pixel_y == 20 && origin.phase_x == 0, "transformed origin floors both axes");
    require(std::abs(ink(identity) - ink(plain)) / ink(plain) < 0.08, "unhinted identity transform keeps ink");
    require(std::abs(static_cast<double>(identity.width) - static_cast<double>(plain.width)) <= 2.0,
            "unhinted identity transform keeps width");
    const GlyphRunCoverage again = rasterizer.rasterize_transformed(shaped, font, {}, 10.25, 20.5, {}, origin);
    require(again.pixels == identity.pixels && again.left == identity.left && again.top == identity.top,
            "transformed rasterization is deterministic");

    // A quarter turn clockwise (y down): the run reads downward and the
    // glyphs' tops face right.
    const GlyphRunCoverage turned = rasterizer.rasterize_transformed(shaped, font, {0.0, -1.0, 1.0, 0.0}, 0.0, 0.0, {}, origin);
    require(std::abs(ink(turned) - ink(identity)) / ink(identity) < 0.08, "rotation keeps ink");
    require(std::abs(static_cast<double>(turned.height) - shaped.width) < 3.0, "rotated run spans its advance vertically");
    require(turned.top >= -2 && turned.left >= -3, "rotated run lies below and right of its origin");

    const GlyphRunCoverage doubled = rasterizer.rasterize_transformed(shaped, font, {2.0, 0.0, 0.0, 2.0}, 0.0, 0.0, {}, origin);
    const double area_ratio = ink(doubled) / ink(identity);
    require(area_ratio > 3.6 && area_ratio < 4.4, "transformed ink scales with device area");
    const GlyphRunCoverage turned_bold = rasterizer.rasterize_transformed(shaped, font, {0.0, -1.0, 1.0, 0.0}, 0.0, 0.0,
                                                                          {true, true}, origin);
    require(ink(turned_bold) > ink(turned) * 1.15, "synthesis composes with rotation");

    bool refused = false;
    try {
        static_cast<void>(rasterizer.rasterize_transformed(shaped, font, {1.0, 2.0, 0.5, 1.0}, 0.0, 0.0, {}, origin));
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "singular transform is refused");
    // Bold, oblique, identity, quarter turn, quarter turn bold-oblique; from
    // the first build with STXlib's glyph face, as expected_identity (recorded
    // 2026-11-16 on macOS arm64; Linux checks them in CI).
    const std::uint64_t observed[5]{coverage_hash(bold), coverage_hash(oblique), coverage_hash(identity),
                                    coverage_hash(turned), coverage_hash(turned_bold)};
    // Every hash is printed before any is checked, so one run shows them all.
    bool all_match = true;
    for (std::size_t index = 0; index < 5U; ++index) {
        std::cout << "synthesis " << index << ' ' << std::hex << observed[index] << std::dec << '\n';
        if (observed[index] != expected[index]) all_match = false;
    }
    require(all_match, "synthesized coverage differs from the cross-platform expectation");
}

bool same_coverage(const GlyphRunCoverage& left, const GlyphRunCoverage& right) {
    const bool same = left.pixels == right.pixels && left.width == right.width && left.height == right.height &&
        left.left == right.left && left.top == right.top && left.missing_glyphs == right.missing_glyphs;
    return same;
}

// Turned text is STXlib's (rasterize_turned, and rasterize_transformed of an
// even scale and a turn):
// - a quarter turn anticlockwise of one glyph placed on a whole pixel is
//   its fitted upright mask turned pixel for pixel (STXlib draws quarter
//   turns by quarters): upright pixel (column c, row r) of a w-wide mask at
//   (left, top) lands at column top + r, row -(left + c) - 1;
// - rasterize_transformed of that quarter turn ([0 1; -1 0] on the y-down
//   surface) draws rasterize_turned's bytes, at scale 2 as well;
// - at 30 degrees (the mask's surface) the run keeps the upright run's ink
//   within 8%, its ink spans the turned advance, and the drawing repeats.
void turned_text_is_stxlibs(const char* font_path) {
    TextShapeEngine engine;
    require(engine.register_typeface(FontRole::control, 400, false, read_file(font_path)).has_value(), "font registers");
    const FontSpec font{FontRole::control, 13.0, 400, false};
    GlyphRunRasterizer rasterizer(engine);

    const ShapedText letter = engine.shape("H", font);
    const GlyphRunCoverage upright = rasterizer.rasterize(letter, font, 1.0, 0);
    GlyphRunOrigin origin{};
    const GlyphRunCoverage quarter = rasterizer.rasterize_turned(letter, font, 90.0, 1.0, 0.0, 0.0, {}, origin);
    require(origin.pixel_x == 0 && origin.pixel_y == 0, "a turned run's origin pixel is its floored origin");
    require(!upright.pixels.empty() && quarter.width == upright.height && quarter.height == upright.width,
            "a quarter turn swaps the mask's sides");
    require(quarter.left == upright.top &&
                quarter.top == -(upright.left + static_cast<std::int32_t>(upright.width)),
            "a quarter turn places the mask turned about the origin");
    bool turned_pixel_for_pixel = true;
    for (std::size_t row = 0; row < upright.height; ++row) {
        for (std::size_t column = 0; column < upright.width; ++column) {
            const std::size_t turned_row = upright.width - 1U - column;
            const std::uint8_t up = upright.pixels[row * upright.width + column];
            const std::uint8_t turned = quarter.pixels[turned_row * quarter.width + row];
            if (up != turned) turned_pixel_for_pixel = false;
        }
    }
    require(turned_pixel_for_pixel, "a quarter turn is the fitted upright mask turned pixel for pixel");

    const ShapedText shaped = engine.shape(corpus, font);
    const GlyphRunCoverage by_angle = rasterizer.rasterize_turned(shaped, font, 90.0, 1.0, 10.25, 20.5, {}, origin);
    const GlyphRunCoverage by_matrix =
        rasterizer.rasterize_transformed(shaped, font, {0.0, 1.0, -1.0, 0.0}, 10.25, 20.5, {}, origin);
    require(same_coverage(by_angle, by_matrix), "an even turn through rasterize_transformed is rasterize_turned");
    const GlyphRunCoverage doubled_angle = rasterizer.rasterize_turned(shaped, font, 90.0, 2.0, 3.5, 4.75, {}, origin);
    const GlyphRunCoverage doubled_matrix =
        rasterizer.rasterize_transformed(shaped, font, {0.0, 2.0, -2.0, 0.0}, 3.5, 4.75, {}, origin);
    require(same_coverage(doubled_angle, doubled_matrix), "a scaled even turn is the turn at the scaled size");

    const GlyphRunCoverage level = rasterizer.rasterize(shaped, font, 1.0, 0);
    const GlyphRunCoverage thirty = rasterizer.rasterize_turned(shaped, font, 30.0, 1.0, 0.0, 0.0, {}, origin);
    require(std::abs(ink(thirty) - ink(level)) / ink(level) < 0.08, "a turn keeps the run's ink");
    const double reach = static_cast<double>(thirty.width);
    require(reach > shaped.width * 0.8 && reach < shaped.width + 2.0 * font.size,
            "a run turned by 30 degrees spans its turned advance");
    const GlyphRunCoverage again = rasterizer.rasterize_turned(shaped, font, 30.0, 1.0, 0.0, 0.0, {}, origin);
    require(same_coverage(thirty, again), "turned text repeats");
    bool refused = false;
    try {
        static_cast<void>(rasterizer.rasterize_turned(shaped, font, std::nan(""), 1.0, 0.0, 0.0, {}, origin));
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "a non-finite turn is refused");
}

// STXlib's face fits each distinct glyph of a run once and places that
// outline at each occurrence. The run must equal its glyphs rasterized one
// by one and combined in run order as documented, c + p * (255 - c) / 255,
// for every synthesis.
void repeated_glyphs_match_single_glyph_runs(const char* font_path) {
    TextShapeEngine engine;
    require(engine.register_typeface(FontRole::control, 400, false, read_file(font_path)).has_value(), "font registers");
    const FontSpec font{FontRole::control, 13.0, 400, false};
    const ShapedText shaped = engine.shape(corpus, font);
    require(shaped.runs.size() == 1U, "corpus shapes as one run");
    GlyphRunRasterizer rasterizer(engine);
    const GlyphRunSynthesis syntheses[4]{{false, false}, {true, false}, {false, true}, {true, true}};
    for (const GlyphRunSynthesis synthesis : syntheses) {
        const GlyphRunCoverage whole = rasterizer.rasterize(shaped, font, 1.0, 37, synthesis);
        std::vector<std::uint8_t> combined(whole.pixels.size(), 0U);
        for (const ShapedGlyph& glyph : shaped.runs[0].glyphs) {
            ShapedText single{};
            ShapedFontRun run{};
            run.face = shaped.runs[0].face;
            run.glyphs.push_back(glyph);
            single.runs.push_back(run);
            const GlyphRunCoverage part = rasterizer.rasterize(single, font, 1.0, 37, synthesis);
            for (std::uint32_t row = 0; row < part.height; ++row) {
                for (std::uint32_t column = 0; column < part.width; ++column) {
                    const std::int64_t x = static_cast<std::int64_t>(part.left) - whole.left + column;
                    const std::int64_t y = static_cast<std::int64_t>(part.top) - whole.top + row;
                    require(x >= 0 && y >= 0 && x < static_cast<std::int64_t>(whole.width) &&
                            y < static_cast<std::int64_t>(whole.height), "glyph lies inside its run");
                    const std::size_t target = static_cast<std::size_t>(y) * whole.width + static_cast<std::size_t>(x);
                    const unsigned coverage = part.pixels[static_cast<std::size_t>(row) * part.width + column];
                    const unsigned previous = combined[target];
                    combined[target] = static_cast<std::uint8_t>(coverage + previous * (255U - coverage) / 255U);
                }
            }
        }
        require(combined == whole.pixels, "a run equals its glyphs rasterized one by one");
    }
}

// Glyphs at sixteen times their size under a transform (a glyph box ten
// ems from its origin, which FreeType refused) draw, and the rasterizer
// stays usable for ordinary runs afterwards.
void large_transformed_glyphs_draw(const char* font_path) {
    TextShapeEngine engine;
    require(engine.register_typeface(FontRole::control, 400, false, read_file(font_path)).has_value(), "font registers");
    const FontSpec font{FontRole::control, 16.0, 400, false};
    const ShapedText shaped = engine.shape(corpus, font);
    GlyphRunRasterizer rasterizer(engine);
    GlyphRunOrigin origin{};
    const GlyphRunCoverage large = rasterizer.rasterize_transformed(shaped, font, {16.0, 0.0, 0.0, 16.0}, 0.0, 0.0, {}, origin);
    require(!large.oversized && !large.pixels.empty() && large.missing_glyphs == 0U, "large transformed glyphs draw");
    GlyphRunRasterizer fresh(engine);
    require(same_coverage(rasterizer.rasterize(shaped, font, 1.0, 9), fresh.rasterize(shaped, font, 1.0, 9)),
            "a large run leaves the rasterizer as a fresh one");
    bool refused = false;
    try {
        static_cast<void>(rasterizer.rasterize_transformed(shaped, font, {40000.0, 0.0, 0.0, 1.0}, 0.0, 0.0, {}, origin));
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "a transform beyond a 16.16 matrix is refused");
}

// Every coverage carries the glyph face's profile, which retained coverage
// is checked against.
void coverage_carries_the_face_profile(const char* font_path) {
    TextShapeEngine engine;
    require(engine.register_typeface(FontRole::control, 400, false, read_file(font_path)).has_value(), "font registers");
    const FontSpec font{FontRole::control, 13.0, 400, false};
    GlyphRunRasterizer rasterizer(engine);
    const GlyphRunCoverage coverage = rasterizer.rasterize(engine.shape(corpus, font), font, 1.0, 0);
    require(coverage.profile_version == face_profile_version && face_profile_version != 0U,
            "coverage records the glyph face's profile");
}

// The store is per program (owner, 2026-11-16): two engines over the same
// shared bytes, in two rasterizers, draw from one typeface, which is let go
// when the last rasterizer is. Faces' and typefaces' bytes are counted
// under text_layout and uncounted when they go.
void typefaces_are_shared_and_counted(const char* font_path) {
    const std::shared_ptr<const std::vector<std::byte>> bytes =
        std::make_shared<const std::vector<std::byte>>(read_file(font_path));
    const std::size_t before = gui_forms::detail::program_typeface_count();
    const AllocationCounts counted_before = thread_allocation_statistics().of(AllocationSubsystem::text_layout);
    {
        TextShapeEngine first_engine;
        TextShapeEngine second_engine;
        require(first_engine.register_owned_typeface(FontRole::control, 400, false, *bytes, bytes).has_value() &&
                    second_engine.register_owned_typeface(FontRole::control, 400, false, *bytes, bytes).has_value(),
                "shared bytes register in both engines");
        const FontSpec font{FontRole::control, 13.0, 400, false};
        GlyphRunRasterizer first(first_engine);
        GlyphRunRasterizer second(second_engine);
        const GlyphRunCoverage a = first.rasterize(first_engine.shape(corpus, font), font, 1.0, 5);
        require(gui_forms::detail::program_typeface_count() == before + 1U, "the first rasterizer opens one typeface");
        const GlyphRunCoverage b = second.rasterize(second_engine.shape(corpus, font), font, 1.0, 5);
        require(gui_forms::detail::program_typeface_count() == before + 1U, "the second draws from the same typeface");
        require(same_coverage(a, b), "both draw the same coverage");
        const AllocationCounts drawing = thread_allocation_statistics().of(AllocationSubsystem::text_layout);
        require(drawing.allocated_bytes > counted_before.allocated_bytes, "the faces' bytes are counted");
    }
    require(gui_forms::detail::program_typeface_count() == before, "the typeface goes with its last holder");
    const AllocationCounts after = thread_allocation_statistics().of(AllocationSubsystem::text_layout);
    require(after.allocated_bytes - counted_before.allocated_bytes == after.released_bytes - counted_before.released_bytes,
            "every counted byte is uncounted when the faces go");
}

// A registered typeface (program_typefaces.hpp) is the one every executor
// drawing its owner's bytes draws: two engines registering the bytes with
// the registering owner open no typeface of their own. It goes with its
// owner, not with the executors. Retiring it (an unloaded application
// family) rejects a face open over it on its next draw, which releases the
// face, and refuses new faces.
struct RegisteredFont final {
    // Declared first, destroyed last: the typeface reads the bytes.
    std::vector<std::byte> bytes{};
    std::unique_ptr<gui_forms::detail::ProgramTypeface> typeface{};
};

void registered_typefaces_serve_every_executor(const char* font_path) {
    const std::size_t before = gui_forms::detail::program_typeface_count();
    {
        std::shared_ptr<RegisteredFont> font = std::make_shared<RegisteredFont>();
        (*font).bytes = read_file(font_path);
        const std::span<const std::byte> bytes((*font).bytes.data(), (*font).bytes.size());
        (*font).typeface = gui_forms::detail::open_program_typeface(bytes, 0U);
        require((*font).typeface != nullptr, "the registry opens the face's typeface");
        const std::shared_ptr<const void> owner = font;
        require(gui_forms::detail::register_program_typeface(bytes, 0U, owner, *(*font).typeface),
                "the typeface registers");
        require(gui_forms::detail::program_typeface_count() == before + 1U, "one registered typeface");
        const gui_forms::detail::TypefaceBorrow found = gui_forms::detail::program_typeface(bytes, owner, 0U);
        require(found.typeface == (*font).typeface.get() && found.keeper.get() == owner.get(),
                "executors borrow the registered typeface, kept by its owner");
        {
            TextShapeEngine first_engine;
            TextShapeEngine second_engine;
            require(first_engine.register_owned_typeface(FontRole::control, 400, false, bytes, owner).has_value() &&
                        second_engine.register_owned_typeface(FontRole::control, 400, false, bytes, owner).has_value(),
                    "the owned bytes register in both engines");
            const FontSpec spec{FontRole::control, 13.0, 400, false};
            GlyphRunRasterizer first(first_engine);
            GlyphRunRasterizer second(second_engine);
            const GlyphRunCoverage a = first.rasterize(first_engine.shape(corpus, spec), spec, 1.0, 5);
            const GlyphRunCoverage b = second.rasterize(second_engine.shape(corpus, spec), spec, 1.0, 5);
            require(gui_forms::detail::program_typeface_count() == before + 1U,
                    "both rasterizers draw the registered typeface and open none");
            require(!a.pixels.empty() && same_coverage(a, b), "both draw the same coverage");
        }
        require(gui_forms::detail::program_typeface_count() == before + 1U,
                "the registered typeface outlives the executors");

        gui_forms::detail::ExecutorFace face;
        require(face.open(found, gui_forms::detail::FaceByteLimits{}), "a face opens over the registered typeface");
        const std::array<stxlib::glyphs::RunGlyph, 1> glyph{{{36U, 0, 832}}};
        const stxlib::View<stxlib::glyphs::RunGlyph> run(glyph.data(), glyph.size());
        stxlib::glyphs::DrawStyle style{};
        style.size = 13 * 64;
        style.fit = stxlib::glyphs::Fit::light;
        stxlib::glyphs::RunCoverage drawn{};
        require(!face.draw_run(run, style, drawn).failed(), "the face draws before retirement");
        (*(*font).typeface).retire();
        require(face.draw_run(run, style, drawn).failed() && !face.is_open(),
                "a retired typeface's face is rejected and released on its next draw");
        gui_forms::detail::ExecutorFace late;
        require(!late.open(gui_forms::detail::program_typeface(bytes, owner, 0U), gui_forms::detail::FaceByteLimits{}),
                "no face opens over a retired typeface");
    }
    require(gui_forms::detail::program_typeface_count() == before, "the registered typeface goes with its owner");
}

void unknown_faces_are_reported() {
    TextShapeEngine engine;
    GlyphRunRasterizer rasterizer(engine);
    ShapedText shaped{};
    ShapedFontRun run{};
    run.face = FontFaceId{999U};
    run.glyphs.push_back(ShapedGlyph{});
    shaped.runs.push_back(run);
    const GlyphRunCoverage coverage = rasterizer.rasterize(shaped, {FontRole::control, 13.0, 400, false}, 1.0, 0);
    require(coverage.missing_glyphs == 1U && coverage.pixels.empty(), "unknown face draws nothing and is counted");
}

// A-gf-core-10-F1: a line whose ink is wider than glyph_run_maximum_extent
// is reported as oversized and draws nothing, rather than throwing out of
// paint; with a window, only the glyphs that can show are rendered, so the
// same line draws its visible part.
void long_lines_fail_soft_and_window_limits_glyphs(const char* font_path) {
    TextShapeEngine engine;
    require(engine.register_typeface(FontRole::control, 400, false, read_file(font_path)).has_value(), "font registers");
    const FontSpec font{FontRole::control, 13.0, 400, false};
    std::string line;
    while (line.size() < 6000U) line += corpus;
    line += ' ';
    const ShapedText shaped = engine.shape(line, font);
    require(shaped.width * 2.0 > static_cast<double>(glyph_run_maximum_extent), "the line is wider than the extent at scale 2");
    GlyphRunRasterizer rasterizer(engine);
    bool thrown = false;
    GlyphRunCoverage whole{};
    try {
        whole = rasterizer.rasterize(shaped, font, 2.0, 0);
    } catch (const std::exception&) {
        thrown = true;
    }
    require(!thrown, "an over-wide line does not throw");
    require(whole.oversized && whole.pixels.empty() && whole.width == 0U, "an over-wide line is reported and draws nothing");

    const GlyphRunWindow window{0, -200, 800, 200};
    const GlyphRunCoverage shown = rasterizer.rasterize(shaped, font, 2.0, 0, {}, window);
    require(!shown.oversized && !shown.pixels.empty(), "the visible part of the line draws");
    require(shown.outside_glyphs > 0U, "glyphs outside the window are left out");
    require(static_cast<std::int64_t>(shown.left) + static_cast<std::int64_t>(shown.width) <= window.right + 64,
            "the coverage ends near the window's right edge");
    require(static_cast<std::int64_t>(shown.width) < glyph_run_maximum_extent, "the coverage is bounded by the window");

    // The window's part equals the same glyphs rasterized without a window.
    const ShapedText head = engine.shape(corpus, font);
    const GlyphRunCoverage head_whole = rasterizer.rasterize(head, font, 2.0, 0);
    const GlyphRunCoverage head_windowed = rasterizer.rasterize(head, font, 2.0, 0, {}, GlyphRunWindow{-64, -200, 4096, 200});
    require(head_windowed.outside_glyphs == 0U && same_coverage(head_whole, head_windowed),
            "a window that holds the whole run changes nothing");

    const GlyphRunCoverage none = rasterizer.rasterize(shaped, font, 2.0, 0, {}, GlyphRunWindow{0, 5000, 800, 5100});
    require(none.pixels.empty() && !none.oversized && none.outside_glyphs > 0U, "a window below the line draws nothing");
}

} // namespace

int main() {
    origin_keeps_phase_and_snaps_baseline();
    rasterization_is_deterministic_and_scales(GUI_FORMS_TEST_RAPIDS_REGULAR);
    rasterization_is_deterministic_and_scales(GUI_FORMS_TEST_CARLITO_REGULAR);
    unknown_faces_are_reported();
    repeated_glyphs_match_single_glyph_runs(GUI_FORMS_TEST_RAPIDS_REGULAR);
    repeated_glyphs_match_single_glyph_runs(GUI_FORMS_TEST_CARLITO_REGULAR);
    large_transformed_glyphs_draw(GUI_FORMS_TEST_CARLITO_REGULAR);
    coverage_carries_the_face_profile(GUI_FORMS_TEST_RAPIDS_REGULAR);
    typefaces_are_shared_and_counted(GUI_FORMS_TEST_CARLITO_REGULAR);
    registered_typefaces_serve_every_executor(GUI_FORMS_TEST_CARLITO_REGULAR);
    long_lines_fail_soft_and_window_limits_glyphs(GUI_FORMS_TEST_RAPIDS_REGULAR);
    turned_text_is_stxlibs(GUI_FORMS_TEST_RAPIDS_REGULAR);
    turned_text_is_stxlibs(GUI_FORMS_TEST_CARLITO_REGULAR);
    synthesis_and_transforms(GUI_FORMS_TEST_RAPIDS_REGULAR, {0xf9373881ed4b7f9aULL, 0xba00332e573428c8ULL, 0xb423dc9c649de555ULL,
                                                             0x403ff932b44982c2ULL, 0x9e45d4c92486c478ULL});
    synthesis_and_transforms(GUI_FORMS_TEST_CARLITO_REGULAR, {0xbb59eff858163080ULL, 0x055596f78b1aebbdULL, 0x02abdb32a0e81885ULL,
                                                              0x9d4bf4c5f8282964ULL, 0x4bf7e657d40ea310ULL});
    report_identity_hashes("rapids", GUI_FORMS_TEST_RAPIDS_REGULAR);
    report_identity_hashes("carlito", GUI_FORMS_TEST_CARLITO_REGULAR);
    require(identity_mismatches == 0U, "glyph-run coverage differs from the cross-platform expectation");
    return 0;
}
