// The stx_svg proof (DESIGN_OUTPUT_FIRST.md, "proof"): every file of a W3C
// test suite subset (w3c_tiny12_subset.txt) is read by VectorDrawing and
// rasterised at its intrinsic size; built with GUI_FORMS_SVG_PROOF_LUNASVG,
// each is also rendered by LunaSVG and compared pixel by pixel, and both are
// timed.
//
// A pixel differs when any of its four channels (premultiplied BGRA) is
// more than 8 of 255 apart; a file passes when at most 5% of its covered
// pixels (either raster's alpha above 0) differ. The speed line gives each
// reader's median of five rasterisations, and the ratio of the totals.
//
// Every file is read twice, and the two reads must be the same picture
// (UNSTABLE otherwise). With --font, a file whose text is counted as
// skipped fails (TEXT): every run must outline. A list line may follow the
// name with `noref`: LunaSVG does not handle what the file tests
// (textPath, textLength, decoration, textArea), so it is not compared,
// only read, drawn and checked as above.
//
// Usage: gui_forms_svg_proof --suite DIR --list FILE [--side N] [--font FILE]
// --side fits each drawing into an N x N square instead of its intrinsic
// size. --font outlines every text run with that one face on both sides:
// VectorText::supplied here, and the face registered with LunaSVG under
// every family name the suite's text uses (a fair comparison wants a
// LunaSVG built without its system fonts, LUNASVG_DISABLE_LOAD_SYSTEM_FONTS,
// so no other face answers a name). Without it, text is skipped here
// (VectorText::skipped) and counted in the skipped line. Exit status 0 when
// every listed file reads (and, with LunaSVG, passes); 1 otherwise; 2 for
// bad arguments.

#include "gui_forms/resources/vector_drawing/vector_drawing.hpp"

#if defined(GUI_FORMS_SVG_PROOF_LUNASVG)
#include <lunasvg.h>
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms;

constexpr std::uint8_t channel_tolerance = 8U;
[[maybe_unused]] constexpr double differing_share_limit = 0.05;
constexpr std::size_t timing_runs = 5U;

struct Options final {
    std::filesystem::path suite{};
    std::filesystem::path list{};
    std::filesystem::path font{};
    std::uint32_t side{0U};
};

#if defined(GUI_FORMS_SVG_PROOF_LUNASVG)
// The family names the W3C text cases ask for, each given the --font face
// in all four styles.
constexpr std::array<const char*, 16> luna_families{
    "", "sans-serif", "serif", "monospace", "cursive", "fantasy", "Arial", "Helvetica",
    "Verdana", "Times", "Times New Roman", "Courier", "Courier New", "SVGFreeSansASCII", "SVGFreeSans", "Georgia"};

bool register_luna_face(const std::filesystem::path& font) {
    const std::string file = font.string();
    for (const char* const family : luna_families) {
        for (std::size_t style = 0U; style < 4U; ++style) {
            const bool bold = (style & 1U) != 0U;
            const bool italic = (style & 2U) != 0U;
            if (!lunasvg_add_font_face_from_file(family, bold, italic, file.c_str())) return false;
        }
    }
    return true;
}
#endif

// One listed file: its name, and whether LunaSVG is its reference.
struct Listed final {
    std::string name{};
    bool referenced{true};
};

std::vector<Listed> read_list(const std::filesystem::path& path) {
    std::vector<Listed> names;
    std::ifstream stream(path);
    std::string line;
    while (std::getline(stream, line)) {
        const std::size_t comment = line.find('#');
        if (comment != std::string::npos) line.erase(comment);
        while (!line.empty() && (line.back() == ' ' || line.back() == '\r' || line.back() == '\t')) line.pop_back();
        if (line.empty()) continue;
        Listed listed{};
        const std::size_t gap = line.find_first_of(" \t");
        listed.name = line.substr(0U, gap);
        if (gap != std::string::npos) {
            const std::size_t tag = line.find_first_not_of(" \t", gap);
            listed.referenced = tag == std::string::npos || line.substr(tag) != "noref";
        }
        names.push_back(listed);
    }
    return names;
}

bool read_file(const std::filesystem::path& path, std::string& text) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return false;
    text.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    return true;
}

double median(std::vector<double> samples) {
    if (samples.empty()) return 0.0;
    std::sort(samples.begin(), samples.end());
    return samples[samples.size() / 2U];
}

double seconds_since(const std::chrono::steady_clock::time_point start) {
    const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start;
    return elapsed.count();
}

// The differing share of covered pixels between two premultiplied BGRA
// rasters of one size.
[[maybe_unused]] double differing_share(std::span<const std::byte> ours, std::span<const std::byte> theirs) {
    std::size_t covered = 0U;
    std::size_t differing = 0U;
    for (std::size_t at = 0U; at + 3U < ours.size() && at + 3U < theirs.size(); at += 4U) {
        const bool any = ours[at + 3U] != std::byte{0} || theirs[at + 3U] != std::byte{0};
        if (!any) continue;
        ++covered;
        for (std::size_t channel = 0U; channel < 4U; ++channel) {
            const int left = std::to_integer<int>(ours[at + channel]);
            const int right = std::to_integer<int>(theirs[at + channel]);
            if (std::abs(left - right) > channel_tolerance) {
                ++differing;
                break;
            }
        }
    }
    if (covered == 0U) return 0.0;
    return static_cast<double>(differing) / static_cast<double>(covered);
}

#if defined(GUI_FORMS_SVG_PROOF_LUNASVG)
// LunaSVG's raster of `text` at `width` x `height` (ARGB32 premultiplied,
// which is BGRA bytes on the little-endian hosts the proof runs on), tight
// rows; empty when it does not read.
std::vector<std::byte> luna_raster(const std::string& text, const std::uint32_t width, const std::uint32_t height,
                                   double& seconds) {
    std::vector<std::byte> pixels;
    std::vector<double> samples;
    for (std::size_t run = 0U; run < timing_runs; ++run) {
        const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
        const std::unique_ptr<lunasvg::Document> document = lunasvg::Document::loadFromData(text);
        if (document == nullptr) return {};
        const lunasvg::Bitmap bitmap =
            (*document).renderToBitmap(static_cast<int>(width), static_cast<int>(height), 0x00000000U);
        samples.push_back(seconds_since(start));
        if (bitmap.isNull()) return {};
        pixels.assign(static_cast<std::size_t>(width) * height * 4U, std::byte{0});
        for (std::uint32_t y = 0U; y < height; ++y) {
            const std::uint8_t* const row = bitmap.data() + static_cast<std::size_t>(y) * bitmap.stride();
            for (std::size_t x = 0U; x < static_cast<std::size_t>(width) * 4U; ++x) {
                pixels[static_cast<std::size_t>(y) * width * 4U + x] = static_cast<std::byte>(row[x]);
            }
        }
    }
    seconds = median(samples);
    return pixels;
}
#endif

int run(const Options& options) {
    const std::vector<Listed> names = read_list(options.list);
    if (names.empty()) {
        std::cerr << "svg_proof: no files listed in " << options.list.string() << '\n';
        return 1;
    }
    std::string face;
    VectorReadOptions read_options{};
    read_options.text = VectorText::skipped;
    if (!options.font.empty()) {
        if (!read_file(options.font, face) || face.empty()) {
            std::cerr << "svg_proof: the font " << options.font.string() << " does not read\n";
            return 1;
        }
        read_options.text = VectorText::supplied;
        read_options.font = std::as_bytes(std::span<const char>(face.data(), face.size()));
#if defined(GUI_FORMS_SVG_PROOF_LUNASVG)
        if (!register_luna_face(options.font)) {
            std::cerr << "svg_proof: LunaSVG refused the font " << options.font.string() << '\n';
            return 1;
        }
#endif
    }
    std::size_t failures = 0U;
    double our_total = 0.0;
    double their_total = 0.0;
    for (const Listed& listed : names) {
        const std::string& name = listed.name;
        std::string text;
        if (!read_file(options.suite / name, text)) {
            std::cout << "MISSING " << name << '\n';
            ++failures;
            continue;
        }
        const std::chrono::steady_clock::time_point read_start = std::chrono::steady_clock::now();
        const VectorReadResult read =
            VectorDrawing::read(std::as_bytes(std::span<const char>(text.data(), text.size())), {}, read_options);
        const double read_seconds = seconds_since(read_start);
        if (read.drawing == nullptr) {
            std::cout << "REFUSED " << name << ": " << read.error << '\n';
            ++failures;
            continue;
        }
        // The class: a read depends on its bytes and options only.
        const VectorReadResult again =
            VectorDrawing::read(std::as_bytes(std::span<const char>(text.data(), text.size())), {}, read_options);
        if (again.drawing == nullptr || !(*read.drawing).same_picture(*again.drawing)) {
            std::cout << "UNSTABLE " << name << '\n';
            ++failures;
            continue;
        }
        if (read_options.text == VectorText::supplied &&
            (*read.drawing).skipped_summary().find("text") != std::string::npos) {
            std::cout << "TEXT " << name << " skipped " << (*read.drawing).skipped_summary() << '\n';
            ++failures;
            continue;
        }
        const Size intrinsic = (*read.drawing).intrinsic_size();
        std::uint32_t width = options.side != 0U ? options.side : static_cast<std::uint32_t>(intrinsic.width + 0.5);
        std::uint32_t height = options.side != 0U ? options.side : static_cast<std::uint32_t>(intrinsic.height + 0.5);
        width = std::clamp(width, 1U, 2048U);
        height = std::clamp(height, 1U, 2048U);
        std::vector<std::byte> ours(static_cast<std::size_t>(width) * height * 4U);
        std::vector<double> samples;
        bool drawn = true;
        for (std::size_t run_index = 0U; run_index < timing_runs && drawn; ++run_index) {
            const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
            drawn = (*read.drawing).rasterize(width, height, VectorColours{}, ours);
            samples.push_back(seconds_since(start));
        }
        if (!drawn) {
            std::cout << "UNDRAWN " << name << '\n';
            ++failures;
            continue;
        }
        const double our_seconds = median(samples) + read_seconds;
        our_total += our_seconds;
        std::string verdict = "READ";
        std::string detail;
#if defined(GUI_FORMS_SVG_PROOF_LUNASVG)
        double their_seconds = 0.0;
        const std::vector<std::byte> theirs =
            listed.referenced ? luna_raster(text, width, height, their_seconds) : std::vector<std::byte>();
        their_total += their_seconds;
        if (!listed.referenced) {
            verdict = "READ";
        } else if (theirs.empty()) {
            verdict = "NOREF";
        } else {
            const double share = differing_share(ours, theirs);
            const bool passed = share <= differing_share_limit;
            verdict = passed ? "PASS" : "FAIL";
            if (!passed) ++failures;
            char line[96];
            static_cast<void>(std::snprintf(line, sizeof(line), " differ %.2f%% ours %.3fms luna %.3fms",
                                            share * 100.0, our_seconds * 1000.0, their_seconds * 1000.0));
            detail = line;
        }
#else
        char line[64];
        static_cast<void>(std::snprintf(line, sizeof(line), " ours %.3fms", our_seconds * 1000.0));
        detail = line;
#endif
        const std::string skipped = (*read.drawing).skipped_content() ? " skipped " + (*read.drawing).skipped_summary()
                                                                      : std::string();
        std::cout << verdict << ' ' << name << ' ' << width << 'x' << height << detail << skipped << '\n';
    }
    std::cout << "svg_proof: " << names.size() - failures << " of " << names.size() << " passed";
    if (their_total > 0.0) {
        char line[64];
        static_cast<void>(std::snprintf(line, sizeof(line), "; time ours/luna %.2f", our_total / their_total));
        std::cout << line;
    }
    std::cout << '\n';
    return failures == 0U ? 0 : 1;
}

} // namespace

int main(int argument_count, char** arguments) {
    Options options{};
    for (int index = 1; index < argument_count; ++index) {
        const std::string_view argument = arguments[index];
        const bool has_value = index + 1 < argument_count;
        if (argument == "--suite" && has_value) {
            options.suite = arguments[++index];
        } else if (argument == "--list" && has_value) {
            options.list = arguments[++index];
        } else if (argument == "--font" && has_value) {
            options.font = arguments[++index];
        } else if (argument == "--side" && has_value) {
            options.side = static_cast<std::uint32_t>(std::strtoul(arguments[++index], nullptr, 10));
        } else {
            std::cerr << "usage: gui_forms_svg_proof --suite DIR --list FILE [--side N] [--font FILE]\n";
            return 2;
        }
    }
    if (options.suite.empty() || options.list.empty()) {
        std::cerr << "usage: gui_forms_svg_proof --suite DIR --list FILE [--side N] [--font FILE]\n";
        return 2;
    }
    try {
        return run(options);
    } catch (const std::exception& error) {
        std::cerr << "svg_proof: " << error.what() << '\n';
        return 1;
    }
}
