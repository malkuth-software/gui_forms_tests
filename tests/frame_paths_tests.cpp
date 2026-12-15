// Frame programs, stage 3: the dotted-path grammar
// (gui_forms/automation/paths/frame_paths.hpp). The test hunts the
// ambiguous-address class: over random name sets (documents, frame
// windows, a frame name; names that hold dots, prefixes of one another,
// repeats) and random paths, resolve_frame_route agrees with a plain
// oracle written from the grammar's rules, never guesses between two
// names, and a resolved document's path is the document's name and the
// rest. split_window_path is held to the same oracle.

#include "gui_forms/automation/paths/frame_paths.hpp"

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gui_forms::automation;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

struct Random final {
    std::uint32_t state{1U};
    std::uint32_t next() {
        state ^= state << 13U;
        state ^= state >> 17U;
        state ^= state << 5U;
        return state;
    }
    std::size_t below(std::size_t bound) { return static_cast<std::size_t>(next() % bound); }
};

// Names from few segments, so prefixes and repeats are common.
std::string random_name(Random& random) {
    static const char* const segments[] = {"a", "b", "doc1", "main", "window", "1", "paint"};
    std::string name = segments[random.below(7U)];
    const std::size_t extra = random.below(3U);
    for (std::size_t index = 0U; index < extra; ++index) {
        name += '.';
        name += segments[random.below(7U)];
    }
    return name;
}

bool dot_prefix(std::string_view path, std::string_view name) {
    return !name.empty() && path.size() >= name.size() && path.substr(0U, name.size()) == name &&
           (path.size() == name.size() || path[name.size()] == '.');
}

// The oracle's reading of one path: every candidate tried, the longest
// kept, a tie at the longest ambiguous.
struct OracleReading final {
    FrameRouteKind kind{FrameRouteKind::frame};
    std::size_t index{no_path_match};
    std::size_t length{};
};

OracleReading oracle_read(std::string_view path, const std::vector<std::string>& documents,
                          const std::vector<std::string>& windows) {
    OracleReading best{};
    std::size_t ties = 0U;
    for (std::size_t pass = 0U; pass < 2U; ++pass) {
        const std::vector<std::string>& names = pass == 0U ? documents : windows;
        for (std::size_t index = 0U; index < names.size(); ++index) {
            if (!dot_prefix(path, names[index])) continue;
            if (best.index == no_path_match || names[index].size() > best.length) {
                best.kind = pass == 0U ? FrameRouteKind::document : FrameRouteKind::frame_window;
                best.index = index;
                best.length = names[index].size();
                ties = 0U;
            } else if (names[index].size() == best.length) {
                ++ties;
            }
        }
    }
    if (ties != 0U) best.kind = FrameRouteKind::ambiguous;
    return best;
}

std::string rest_of(std::string_view path, std::size_t length) {
    return std::string(length < path.size() ? path.substr(length + 1U) : std::string_view{});
}

void routes_agree_with_the_oracle() {
    Random random{};
    std::size_t documents_routed = 0U;
    std::size_t ambiguous_seen = 0U;
    for (std::uint32_t round = 1U; round <= 20000U; ++round) {
        random.state = round * 2654435761U | 1U;
        std::vector<std::string> documents{};
        std::vector<std::string> windows{};
        const std::size_t document_count = random.below(4U);
        const std::size_t window_count = random.below(4U);
        // Document names are one segment (the router assigns them so).
        static const char* const single[] = {"a", "b", "doc1", "main", "paint"};
        for (std::size_t index = 0U; index < document_count; ++index) documents.push_back(single[random.below(5U)]);
        for (std::size_t index = 0U; index < window_count; ++index) windows.push_back(random_name(random));
        const std::string frame = random.below(2U) == 0U ? std::string("paint") : std::string{};
        const std::string path = random_name(random);
        const FrameRoute route = resolve_frame_route(path, frame, documents, windows);

        const OracleReading whole = oracle_read(path, documents, windows);
        const bool framed = !frame.empty() && path.size() > frame.size() && dot_prefix(path, frame);
        const std::string stripped = framed ? path.substr(frame.size() + 1U) : std::string{};
        const OracleReading inner = framed ? oracle_read(stripped, documents, windows) : OracleReading{};
        FrameRouteKind expected = FrameRouteKind::frame;
        std::size_t expected_index = no_path_match;
        std::string expected_rest{};
        if (whole.kind == FrameRouteKind::ambiguous || inner.kind == FrameRouteKind::ambiguous) {
            expected = FrameRouteKind::ambiguous;
        } else if (whole.kind != FrameRouteKind::frame && inner.kind != FrameRouteKind::frame) {
            const bool same = whole.kind == inner.kind && whole.index == inner.index &&
                              rest_of(path, whole.length) == rest_of(stripped, inner.length);
            expected = same ? whole.kind : FrameRouteKind::ambiguous;
            expected_index = whole.index;
            expected_rest = rest_of(path, whole.length);
        } else if (whole.kind != FrameRouteKind::frame) {
            expected = whole.kind;
            expected_index = whole.index;
            expected_rest = rest_of(path, whole.length);
        } else if (inner.kind != FrameRouteKind::frame) {
            expected = inner.kind;
            expected_index = inner.index;
            expected_rest = rest_of(stripped, inner.length);
        }
        const std::string context = "path " + path + " frame " + frame;
        require(route.kind == expected, "the route's kind is the oracle's: " + context);
        if (expected == FrameRouteKind::document) {
            ++documents_routed;
            require(route.document == expected_index && route.rest == expected_rest,
                    "a document route names the longest name and the rest below it: " + context);
            const std::string& name = documents[route.document];
            require(route.local == name || route.local == name + "." + route.rest,
                    "a document's path is its name and the rest: " + context);
        }
        if (expected == FrameRouteKind::frame_window) {
            require(route.window == expected_index && route.rest == expected_rest,
                    "a frame window route names the longest window: " + context);
        }
        if (expected == FrameRouteKind::ambiguous) {
            ++ambiguous_seen;
            require(route.document == no_path_match && route.window == no_path_match,
                    "an ambiguous path names nothing: " + context);
        }
    }
    require(documents_routed > 1000U && ambiguous_seen > 100U, "the rounds reached both classes");
}

void window_splits_agree_with_the_oracle() {
    Random random{};
    for (std::uint32_t round = 1U; round <= 10000U; ++round) {
        random.state = round * 2246822519U | 1U;
        std::vector<std::string> windows{};
        const std::size_t count = random.below(5U);
        for (std::size_t index = 0U; index < count; ++index) windows.push_back(random_name(random));
        const std::string path = random_name(random);
        std::string window{};
        std::string node{};
        const bool split = split_window_path(path, windows, window, node);
        const OracleReading reading = oracle_read(path, {}, windows);
        const bool expected = reading.kind == FrameRouteKind::frame_window;
        require(split == expected, "a window split happens exactly when one window is the longest prefix: " + path);
        if (split) {
            require(window == windows[reading.index] && node == rest_of(path, reading.length),
                    "the split is the longest window and the rest: " + path);
        } else {
            require(window.empty() && node.empty(), "a refused split leaves nothing: " + path);
        }
    }
}

} // namespace

int main() {
    try {
        routes_agree_with_the_oracle();
        window_splits_agree_with_the_oracle();
    } catch (const std::exception& error) {
        std::cerr << "frame path tests failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "frame path tests passed\n";
    return 0;
}
