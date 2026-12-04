// The folded form (K-1): the recorder records no save, restore, translate
// or clip_rect, folding them into each command as its effective
// translation and rectangle clip, and replay issues state calls only where
// the state changes. Over random call sequences (nested saves,
// translations, rectangle clips that cut and that do not, paint groups,
// translation-only transform groups, rounded clips), the sequence issued
// straight to a painter and the same sequence recorded and replayed reach a
// normalizing painter as the same log: each drawing call with its
// arguments, the translation in force, the rectangle clip in force where it
// cuts the call (where it cannot, no clip and an uncutting one draw the
// same pixels), and the rounded clips in force; each group's begin with the
// state in force.

#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "src/core/display/chunk/display_chunk.hpp"
#include "src/core/display/recording_painter/recording_painter.hpp"
#include "src/core/display/replay/replay_display_chunk.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace gui_forms;

void require(bool condition, std::string_view message) {
    if (condition) return;
    std::cerr << "gui_forms_folded_state_tests: " << message << '\n';
    std::exit(1);
}

std::string rect_text(Rect rect) {
    std::ostringstream out;
    out << rect.x << ',' << rect.y << ',' << rect.width << ',' << rect.height;
    return out.str();
}

// The painter state the normalizing painter follows: the translation, the
// rectangle clip and the rounded clips in force (window-absolute).
struct LogState final {
    Point offset{};
    bool clipped{};
    Rect clip{};
    std::vector<std::string> shaped;
};

// Logs each drawing call normalized (see the file's comment) and counts the
// state calls it receives. Owner: the test case.
class NormalizingPainter final : public Painter {
public:
    std::string log;
    std::uint64_t state_calls{};

    NormalizingPainter() { states_.push_back(LogState{}); }

    void save() override {
        ++state_calls;
        states_.push_back(states_.back());
    }
    void restore() override {
        ++state_calls;
        if (states_.size() > 1U) states_.pop_back();
    }
    void translate(Point offset) override {
        ++state_calls;
        LogState& state = states_.back();
        state.offset = Point{state.offset.x + offset.x, state.offset.y + offset.y};
    }
    void clip_rect(Rect rect) override {
        ++state_calls;
        LogState& state = states_.back();
        const Rect placed = moved(rect);
        state.clip = state.clipped ? Rect::intersection(state.clip, placed) : placed;
        state.clipped = true;
    }
    void clip_rounded_rect(Rect rect, double radius) override {
        std::ostringstream out;
        out << "rr " << rect_text(moved(rect)) << ' ' << radius;
        states_.back().shaped.push_back(out.str());
    }
    void begin_group(const PaintGroup& group) override {
        log += "begin_group " + rect_text(moved(group.bounds)) + ' ' + clip_text() + '\n';
        states_.push_back(states_.back());
    }
    void end_group() override {
        log += "end_group\n";
        if (states_.size() > 1U) states_.pop_back();
    }
    void begin_transform(const PaintTransformGroup& group) override {
        log += "begin_transform " + rect_text(moved(group.bounds)) + ' ' + clip_text() + '\n';
        states_.push_back(states_.back());
        LogState& state = states_.back();
        state.offset = Point{state.offset.x + group.transform.dx, state.offset.y + group.transform.dy};
    }
    void end_transform() override {
        log += "end_transform\n";
        if (states_.size() > 1U) states_.pop_back();
    }
    void fill_rect(Rect rect, Color) override { draw("fill_rect " + rect_text(moved(rect)), rect); }
    void stroke_rect(Rect rect, Color, double width) override {
        const double grow = width * 0.5 + 1.0;
        draw("stroke_rect " + rect_text(moved(rect)),
             Rect{rect.x - grow, rect.y - grow, rect.width + grow + grow, rect.height + grow + grow});
    }
    void draw_line(Point from, Point to, Color, double width) override {
        const double grow = width * 0.5 + 1.0;
        const double left = std::min(from.x, to.x) - grow;
        const double top = std::min(from.y, to.y) - grow;
        const Rect reach{left, top, std::max(from.x, to.x) + grow - left, std::max(from.y, to.y) + grow - top};
        draw("draw_line " + rect_text(moved(Rect{from.x, from.y, to.x - from.x, to.y - from.y})), reach);
    }
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    void draw_image(ImageId, Rect, double) override {}

private:
    [[nodiscard]] Rect moved(Rect rect) const {
        const Point offset = states_.back().offset;
        const Rect placed{rect.x + offset.x, rect.y + offset.y, rect.width, rect.height};
        return placed;
    }
    [[nodiscard]] std::string clip_text() const {
        const LogState& state = states_.back();
        std::string text = state.clipped ? "clip=" + rect_text(state.clip) : std::string("clip=none");
        for (const std::string& shape : state.shaped) text += " [" + shape + ']';
        return text;
    }
    // One drawing call: its rectangle clip where it cuts `reach` (the call's
    // own coordinates), else none.
    void draw(const std::string& call, Rect reach) {
        const LogState& state = states_.back();
        const Rect placed = moved(reach);
        const bool cuts = state.clipped && !state.clip.contains(placed);
        std::string line = call + (cuts ? " clip=" + rect_text(state.clip) : std::string(" uncut"));
        for (const std::string& shape : state.shaped) line += " [" + shape + ']';
        log += line + '\n';
    }

    std::vector<LogState> states_;
};

// A fixed-seed linear congruential generator. Owner: the test case.
struct Random final {
    std::uint64_t state{};

    std::uint32_t next(std::uint32_t bound) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        const std::uint32_t high = static_cast<std::uint32_t>(state >> 33U);
        const std::uint32_t result = high % bound;
        return result;
    }
    // A whole coordinate in [-10, 90): sums stay exact.
    double coordinate() { return static_cast<double>(next(100U)) - 10.0; }
    Rect rect() {
        const Rect result{coordinate(), coordinate(), static_cast<double>(next(60U) + 1U),
                          static_cast<double>(next(60U) + 1U)};
        return result;
    }
};

// The same calls to both painters. Owner: the test case.
struct Both final {
    Painter& first;
    Painter& second;
};

// Emits a random balanced sequence of `count` steps at nesting `depth`.
// recursion-bound: 4 (depth); stack 200 bytes per level
void emit(Both& both, Random& random, std::size_t depth, std::size_t count) {
    for (std::size_t step = 0U; step < count; ++step) {
        const std::uint32_t kind = random.next(depth < 4U ? 10U : 6U);
        const Color ink{10U, 20U, 30U, 255U};
        if (kind == 0U) {
            const Rect rect = random.rect();
            both.first.fill_rect(rect, ink);
            both.second.fill_rect(rect, ink);
        } else if (kind == 1U) {
            const Rect rect = random.rect();
            both.first.stroke_rect(rect, ink, 2.0);
            both.second.stroke_rect(rect, ink, 2.0);
        } else if (kind == 2U) {
            const Point from{random.coordinate(), random.coordinate()};
            const Point to{random.coordinate(), random.coordinate()};
            both.first.draw_line(from, to, ink, 1.0);
            both.second.draw_line(from, to, ink, 1.0);
        } else if (kind == 3U) {
            const Point offset{random.coordinate() * 0.5, random.coordinate() * 0.5};
            both.first.translate(offset);
            both.second.translate(offset);
        } else if (kind == 4U) {
            // Sometimes wide, so that it cuts nothing drawn under it.
            const Rect rect = random.next(2U) == 0U ? Rect{-200.0, -200.0, 600.0, 600.0} : random.rect();
            both.first.clip_rect(rect);
            both.second.clip_rect(rect);
        } else if (kind == 5U) {
            both.first.save();
            both.second.save();
            const Rect rect = random.rect();
            both.first.clip_rounded_rect(rect, 4.0);
            both.second.clip_rounded_rect(rect, 4.0);
            emit(both, random, depth + 1U, 3U);
            both.first.restore();
            both.second.restore();
        } else if (kind == 6U || kind == 7U) {
            both.first.save();
            both.second.save();
            emit(both, random, depth + 1U, 4U);
            both.first.restore();
            both.second.restore();
        } else if (kind == 8U) {
            PaintGroup group{};
            group.bounds = random.rect();
            group.opacity = 0.5;
            both.first.begin_group(group);
            both.second.begin_group(group);
            emit(both, random, depth + 1U, 3U);
            both.first.end_group();
            both.second.end_group();
        } else {
            PaintTransformGroup group{};
            group.bounds = random.rect();
            group.transform = PaintTransform{1.0, 0.0, 0.0, 1.0, random.coordinate(), random.coordinate()};
            both.first.begin_transform(group);
            both.second.begin_transform(group);
            emit(both, random, depth + 1U, 3U);
            both.first.end_transform();
            both.second.end_transform();
        }
    }
}

void test_random_sequences() {
    Random random{};
    random.state = 20261203U;
    for (std::size_t round = 0U; round < 200U; ++round) {
        NormalizingPainter direct{};
        detail::RecordingPainter recorder{};
        Both both{direct, recorder};
        emit(both, random, 0U, 8U);
        const std::shared_ptr<const detail::DisplayChunk> chunk =
            recorder.finish(1U, PaintPlane::control, Rect{0.0, 0.0, 100.0, 100.0});
        for (const detail::DisplayCommand& command : (*chunk).commands()) {
            const bool state = command.operation == detail::DisplayOperation::save ||
                               command.operation == detail::DisplayOperation::restore ||
                               command.operation == detail::DisplayOperation::translate ||
                               command.operation == detail::DisplayOperation::clip_rect;
            require(!state, "the four state calls are never recorded");
        }
        NormalizingPainter replayed{};
        static_cast<void>(detail::replay_display_chunk(*chunk, replayed));
        if (replayed.log != direct.log) {
            std::cerr << "round " << round << "\ndirect:\n" << direct.log << "replayed:\n" << replayed.log;
        }
        require(replayed.log == direct.log, "the folded replay draws what the calls drew");
        require(replayed.state_calls == (*chunk).state_commands(), "the chunk counts the state calls replay issues");
    }
}

// The paths: an equal state issues nothing; clips that cannot cut under one
// translation share the state; a clip that cuts is applied.
void test_state_calls_only_on_change() {
    const Color ink{10U, 20U, 30U, 255U};
    detail::RecordingPainter recorder{};
    recorder.save();
    recorder.translate(Point{5.0, 5.0});
    recorder.fill_rect(Rect{0.0, 0.0, 10.0, 10.0}, ink);
    recorder.fill_rect(Rect{20.0, 0.0, 10.0, 10.0}, ink);
    recorder.save();
    recorder.clip_rect(Rect{-50.0, -50.0, 200.0, 200.0});
    recorder.fill_rect(Rect{0.0, 20.0, 10.0, 10.0}, ink);
    recorder.restore();
    recorder.save();
    recorder.clip_rect(Rect{0.0, 0.0, 4.0, 4.0});
    recorder.fill_rect(Rect{0.0, 0.0, 10.0, 10.0}, ink);
    recorder.restore();
    recorder.restore();
    const std::shared_ptr<const detail::DisplayChunk> chunk =
        recorder.finish(1U, PaintPlane::control, Rect{0.0, 0.0, 100.0, 100.0});
    require((*chunk).commands().size() == 4U, "four fills and no state command recorded");
    require((*chunk).commands()[2].clip_cannot_cut && !(*chunk).commands()[3].clip_cannot_cut,
            "a clip around its fill cannot cut it; a smaller one can");
    NormalizingPainter replayed{};
    static_cast<void>(detail::replay_display_chunk(*chunk, replayed));
    // save, translate (the first three fills share it), then restore, save,
    // translate, clip for the cut one, restore at the end.
    require(replayed.state_calls == 7U, "state calls only where the state changes");
    require((*chunk).state_commands() == 7U, "and the chunk counts them");
}

} // namespace

int main() {
    test_random_sequences();
    test_state_calls_only_on_change();
    std::cout << "gui_forms_folded_state_tests: all tests passed\n";
    return EXIT_SUCCESS;
}
