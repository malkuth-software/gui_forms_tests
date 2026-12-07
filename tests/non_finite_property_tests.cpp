// Numbers from documents and samples reaching indices and sorts (the class
// of audit H4 and H5). A finite input whose sums or differences overflow
// became infinite, then NaN: a node graph's huge bounds made the link
// router sort NaN keys (a comparator that is no strict weak ordering), and
// a histogram's range wider than the largest double made bin_of cast NaN
// to an index (2^63 on x86-64, a wild write). Each check here drives the
// reader or kernel with every pairing of a table of hostile numbers, and
// with seeded random draws from it, and holds it to a property that a
// non-finite value reaching an index or a sort breaks:
//
// - the node graph reader either refuses a document's bounds or admits
//   ones whose sums stay finite, and every point the router makes from an
//   admitted document is finite;
// - a bin kernel either refuses its spec or accounts for every value once
//   (binned, gaps, below and above sum to the input's count) and its counts
//   sum to the binned values.
//
// The sanitizer run catches the undefined behaviour itself; the properties
// catch its effects in an ordinary build.

#include "gui_forms/controls/link_router.hpp"
#include "gui_forms/controls/node_graph.hpp"
#include "gui_forms/plots/decimation/decimation.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

using namespace gui_forms;

int failures = 0;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "FAIL: " << message << '\n';
    ++failures;
}

// Finite numbers chosen for what their sums and differences do: the edges
// of the coordinate bound, values whose sum overflows, the largest and the
// smallest doubles, and ordinary ones.
constexpr std::array<double, 14> hostile{0.0,
                                         1.0,
                                         -1.0,
                                         60.0,
                                         1.0e6,
                                         16777216.0,
                                         16777217.0,
                                         -16777217.0,
                                         1.0e15,
                                         1.0e300,
                                         std::numeric_limits<double>::max(),
                                         -std::numeric_limits<double>::max(),
                                         std::numeric_limits<double>::denorm_min(),
                                         std::numeric_limits<double>::min()};

// A deterministic generator (xorshift64), so a failing draw is reproducible
// from its seed.
struct Dice final {
    std::uint64_t state{};
    std::uint64_t next() noexcept {
        state ^= state << 13U;
        state ^= state >> 7U;
        state ^= state << 17U;
        return state;
    }
    std::size_t below(std::size_t bound) noexcept {
        const std::size_t value = static_cast<std::size_t>(next() % static_cast<std::uint64_t>(bound));
        return value;
    }
};

// The shortest spelling that reads back to `value`.
std::string number(double value) {
    std::array<char, 64> text{};
    const std::to_chars_result written = std::to_chars(text.data(), text.data() + text.size(), value);
    std::string spelled(text.data(), static_cast<std::size_t>(written.ptr - text.data()));
    return spelled;
}

// Two linked nodes, the first at `first` (x y width height), the second
// at `second`.
std::string graph_document(const std::array<double, 4>& first, const std::array<double, 4>& second) {
    std::string document = "gui-forms-graph 1;\n";
    document += "node a {\n    kind: \"k\";\n    title: \"A\";\n    bounds: " + number(first[0]) + " " +
                number(first[1]) + " " + number(first[2]) + " " + number(first[3]) +
                ";\n    port: output right 0.5 3 \"o\";\n}\n";
    document += "node b {\n    kind: \"k\";\n    title: \"B\";\n    bounds: " + number(second[0]) + " " +
                number(second[1]) + " " + number(second[2]) + " " + number(second[3]) +
                ";\n    port: input left 0.5 3 \"i\";\n}\n";
    document += "link l1 a:0 -> b:0;\nend;\n";
    return document;
}

bool finite_point(const WorldPoint point) {
    const bool finite = std::isfinite(point.x) && std::isfinite(point.y);
    return finite;
}

// Loads the document; when admitted, routes it and checks every point.
// Returns whether it was admitted.
bool route_is_finite(const std::string& document, const char* what) {
    NodeGraph graph{};
    const GraphLoadResult loaded = graph.load(document);
    if (loaded.error != GraphLoadError::ok) return false;
    LinkRouter router{};
    static_cast<void>(router.route(graph, LinkRouterOptions{}));
    bool finite = true;
    for (const RoutedLink& route : router.routes()) {
        for (const WorldPoint point : router.points(route)) finite = finite && finite_point(point);
        for (const WorldPoint point : router.drawn(route)) finite = finite && finite_point(point);
    }
    if (!finite) std::cerr << "  " << what << ":\n" << document;
    require(finite, "every routed point of an admitted graph is finite");
    return true;
}

void graph_reader_and_router() {
    // Every pairing of a coordinate and a size, on the first node's x and
    // width and on its y and height; the second node ordinary.
    const std::array<double, 4> ordinary{360.0, 60.0, 100.0, 60.0};
    std::size_t admitted = 0U;
    std::size_t refused = 0U;
    for (const double coordinate : hostile) {
        for (const double size : hostile) {
            const std::array<double, 4> across{coordinate, 40.0, size, 60.0};
            const std::array<double, 4> down{120.0, coordinate, 100.0, size};
            if (route_is_finite(graph_document(across, ordinary), "x and width")) {
                ++admitted;
            } else {
                ++refused;
            }
            if (route_is_finite(graph_document(down, ordinary), "y and height")) {
                ++admitted;
            } else {
                ++refused;
            }
        }
    }
    // Both nodes drawn at random from the table.
    Dice dice{0xD1B54A32D192ED03ULL};
    for (std::size_t draw = 0U; draw < 256U; ++draw) {
        std::array<double, 4> first{};
        std::array<double, 4> second{};
        for (double& value : first) value = hostile[dice.below(hostile.size())];
        for (double& value : second) value = hostile[dice.below(hostile.size())];
        if (route_is_finite(graph_document(first, second), "random draw")) {
            ++admitted;
        } else {
            ++refused;
        }
    }
    // The bound admits ordinary graphs and refuses past it.
    require(admitted > 0U && refused > 0U, "the reader admits ordinary bounds and refuses hostile ones");
    const std::array<double, 4> at_bound{maximum_graph_coordinate, -maximum_graph_coordinate,
                                         maximum_graph_coordinate, maximum_graph_coordinate};
    require(route_is_finite(graph_document(at_bound, ordinary), "at the bound"), "bounds at 2^24 are admitted");
    const std::array<double, 4> past{std::nextafter(maximum_graph_coordinate, 1.0e300), 0.0, 1.0, 1.0};
    require(!route_is_finite(graph_document(past, ordinary), "past the bound"), "a coordinate past 2^24 is refused");
}

// One spec over `values`: refused, or every value accounted for once.
void check_bins(const plots::BinSpec& spec, std::span<const double> values) {
    std::vector<std::uint64_t> counts(spec.count, 0U);
    plots::SeriesSpans<double> spans{};
    spans.first = values;
    const plots::BinTally tally = plots::bin_values_into(spans, spec, counts);
    if (tally.refused) return;
    std::uint64_t counted = 0U;
    for (const std::uint64_t count : counts) counted += count;
    const std::uint64_t accounted = tally.binned + tally.gaps + tally.below + tally.above;
    const bool whole = accounted == values.size() && counted == tally.binned;
    if (!whole) {
        std::cerr << "  spec [" << number(spec.minimum) << ", " << number(spec.maximum) << "] x " << spec.count
                  << '\n';
    }
    require(whole, "a bin kernel accounts for every value once and counts what it binned");
}

void bin_kernels() {
    // The values: the table, its negations, and the non-finite ones.
    std::vector<double> values{};
    for (const double value : hostile) {
        values.push_back(value);
        values.push_back(-value);
    }
    values.push_back(std::numeric_limits<double>::infinity());
    values.push_back(-std::numeric_limits<double>::infinity());
    values.push_back(std::numeric_limits<double>::quiet_NaN());
    constexpr std::array<std::size_t, 4> counts{1U, 2U, 7U, 4096U};
    for (const double minimum : hostile) {
        for (const double maximum : hostile) {
            for (const std::size_t count : counts) {
                check_bins(plots::BinSpec{minimum, maximum, count}, values);
                check_bins(plots::BinSpec{-maximum, maximum, count}, values);
            }
        }
    }
    // The audit's case: both ends finite, their difference not.
    const double largest = std::numeric_limits<double>::max();
    std::vector<std::uint64_t> wide(16U, 0U);
    plots::SeriesSpans<double> spans{};
    spans.first = std::span<const double>(values);
    const plots::BinTally refused = plots::bin_values_into(spans, plots::BinSpec{-largest, largest, 16U}, wide);
    require(refused.refused, "a range wider than the largest double is refused");
}

} // namespace

int main() {
    graph_reader_and_router();
    bin_kernels();
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "non-finite property tests passed\n";
    return 0;
}
