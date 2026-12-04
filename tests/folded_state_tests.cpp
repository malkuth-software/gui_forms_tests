// The folded form (K-1, K-1b): the recorder records no save, restore,
// translate or clip_rect as a command; each command names the chain of the
// original state calls in force for it, and replay issues a chain's calls,
// with their recorded arguments, only where the state changes. A root with
// a live surface records unfolded, exactly as before K-1. Over random call sequences (nested saves,
// translations, rectangle clips that cut and that do not, paint groups,
// translation-only transform groups, rounded clips), the sequence issued
// straight to a painter and the same sequence recorded and replayed reach a
// normalizing painter as the same log: each drawing call with its
// arguments, the translation in force, the rectangle clip in force where it
// cuts the call (where it cannot, no clip and an uncutting one draw the
// same pixels), and the rounded clips in force; each group's begin with the
// state in force.

#include "gui_forms/control/control/control.hpp"
#include "gui_forms/control/stable_id/stable_id.hpp"
#include "gui_forms/controls/panel.hpp"
#include "gui_forms/live_surface/surface/live_surface.hpp"
#include "gui_forms/live_surface/types/live_surface_types.hpp"
#include "gui_forms/surface_root/surface_root.hpp"
#include "gui_forms/types/geometry/geometry.hpp"
#include "gui_forms/types/painter/painter.hpp"
#include "gui_forms/window/window.hpp"
#include "src/core/control/control/control_tree_access.hpp"
#include "src/core/display/chunk/display_chunk.hpp"
#include "src/core/display/recording_painter/recording_painter.hpp"
#include "src/core/display/replay/replay_display_chunk.hpp"
#include "support/command_log_painter.hpp"

#include <algorithm>
#include <array>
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
    // save, translate (the first two share it); restore, save, translate
    // for the third (its clip left out: it cannot cut); restore, save,
    // translate, clip for the cut one; restore at the end.
    require(replayed.state_calls == 10U, "state calls only where the state changes");
    require((*chunk).state_commands() == 10U, "and the chunk counts them");
}

// The state calls each drawing call received, as a log: the translate and
// clip_rect calls in force for it, in order, with their arguments written
// exactly (hexadecimal floats), the clips that could not cut it taken out
// (a clip left out changes no pixel). Saves and restores are not written:
// what a restore popped is no longer in force. Owner: the test case.
class ChainLogPainter final : public Painter {
public:
    std::string log;

    ChainLogPainter() { frames_.push_back(Frame{}); }

    void save() override { frames_.push_back(frames_.back()); }
    void restore() override {
        if (frames_.size() > 1U) frames_.pop_back();
    }
    void translate(Point offset) override {
        Frame& frame = frames_.back();
        frame.calls.push_back(Call{false, offset, Rect{}, frame.offset});
        frame.offset = Point{frame.offset.x + offset.x, frame.offset.y + offset.y};
    }
    void clip_rect(Rect rect) override {
        Frame& frame = frames_.back();
        frame.calls.push_back(Call{true, Point{}, rect, frame.offset});
    }
    void fill_rect(Rect rect, Color) override { draw("fill_rect", rect); }
    void stroke_rect(Rect rect, Color, double width) override {
        const double grow = width * 0.5 + 1.0;
        draw("stroke_rect", Rect{rect.x - grow, rect.y - grow, rect.width + grow + grow, rect.height + grow + grow});
    }
    void draw_line(Point, Point, Color, double) override {}
    void draw_text_utf8(Point, std::string_view, FontSpec, Color) override {}
    void draw_image(ImageId, Rect, double) override {}

private:
    // One state call and the translation in force where it was made (the
    // coordinates its rectangle is in).
    struct Call final {
        bool clip{};
        Point offset{};
        Rect rect{};
        Point at{};
    };
    struct Frame final {
        std::vector<Call> calls;
        Point offset{};
    };
    static std::string exact(double value) {
        std::ostringstream out;
        out << std::hexfloat << value;
        return out.str();
    }
    void draw(std::string_view name, Rect reach) {
        const Frame& frame = frames_.back();
        const Rect placed{reach.x + frame.offset.x, reach.y + frame.offset.y, reach.width, reach.height};
        std::string line(name);
        for (const Call& call : frame.calls) {
            if (!call.clip) {
                line += " t(" + exact(call.offset.x) + ',' + exact(call.offset.y) + ')';
                continue;
            }
            const Rect clip{call.rect.x + call.at.x, call.rect.y + call.at.y, call.rect.width, call.rect.height};
            if (clip.contains(placed)) continue;
            line += " c(" + exact(call.rect.x) + ',' + exact(call.rect.y) + ',' + exact(call.rect.width) + ',' +
                    exact(call.rect.height) + ')';
        }
        log += line + '\n';
    }

    std::vector<Frame> frames_;
};

// A coordinate in thirds and tenths: not exact in float.
double inexact(Random& random) {
    const double base = static_cast<double>(random.next(60U));
    const double result = random.next(2U) == 0U ? base / 3.0 : base * 0.1;
    return result;
}

// A random balanced sequence of fills, strokes, saves, translations by
// inexact amounts and clips that cut or not, into `painter`.
// recursion-bound: 3 (depth); stack 160 bytes per level
void emit_inexact(Painter& painter, Random& random, std::size_t depth) {
    const Color ink{10U, 20U, 30U, 255U};
    for (std::size_t step = 0U; step < 6U; ++step) {
        const std::uint32_t kind = random.next(depth < 3U ? 6U : 4U);
        if (kind == 0U) {
            painter.fill_rect(Rect{inexact(random), inexact(random), inexact(random) + 1.0, inexact(random) + 1.0}, ink);
        } else if (kind == 1U) {
            painter.stroke_rect(Rect{inexact(random), inexact(random), inexact(random) + 1.0, inexact(random) + 1.0},
                                ink, 1.0);
        } else if (kind == 2U) {
            painter.translate(Point{inexact(random), inexact(random)});
        } else if (kind == 3U) {
            const Rect clip = random.next(2U) == 0U
                                  ? Rect{-100.0, -100.0, 400.0, 400.0}
                                  : Rect{inexact(random), inexact(random), inexact(random) + 2.0, inexact(random) + 2.0};
            painter.clip_rect(clip);
        } else {
            painter.save();
            emit_inexact(painter, random, depth + 1U);
            painter.restore();
        }
    }
}

// K-1b: the folded replay gives the painter the very translate and
// clip_rect arguments the unfolded stream gave it, in the same order, at
// each drawing call, at every recording scale; the unfolded recording is
// the calls as recorded.
void test_chains_keep_the_original_calls() {
    Random random{};
    random.state = 77U;
    const std::array<double, 4> scales{{1.0, 1.5, 2.0, 3.0}};
    for (std::size_t round = 0U; round < 120U; ++round) {
        const std::uint64_t seed = random.state;
        const double scale = scales[round % scales.size()];
        detail::RecordingPainter folded(nullptr, DeviceScale{scale});
        emit_inexact(folded, random, 0U);
        random.state = seed;
        detail::RecordingPainter unfolded(nullptr, DeviceScale{scale});
        unfolded.set_folding(false);
        emit_inexact(unfolded, random, 0U);
        const Rect bounds{0.0, 0.0, 100.0, 100.0};
        const std::shared_ptr<const detail::DisplayChunk> folded_chunk = folded.finish(1U, PaintPlane::control, bounds);
        const std::shared_ptr<const detail::DisplayChunk> unfolded_chunk =
            unfolded.finish(1U, PaintPlane::control, bounds);
        require((*folded_chunk).folded() && !(*unfolded_chunk).folded(), "each chunk names its form");
        ChainLogPainter from_folded{};
        ChainLogPainter from_unfolded{};
        static_cast<void>(detail::replay_display_chunk(*folded_chunk, from_folded));
        static_cast<void>(detail::replay_display_chunk(*unfolded_chunk, from_unfolded));
        if (from_folded.log != from_unfolded.log) {
            std::cerr << "round " << round << "\nunfolded:\n" << from_unfolded.log << "folded:\n" << from_folded.log;
        }
        require(from_folded.log == from_unfolded.log,
                "the folded replay issues the original translate and clip arguments, in order");
        // The unfolded recording is the calls themselves: its replay gives
        // the painter what the direct calls gave it.
        random.state = seed;
        gui_forms::test_support::CommandLogPainter direct{};
        emit_inexact(direct, random, 0U);
        gui_forms::test_support::CommandLogPainter replayed{};
        static_cast<void>(detail::replay_display_chunk(*unfolded_chunk, replayed));
        require(replayed.log == direct.log, "an unfolded recording replays exactly the calls it recorded");
    }
}

// A control that draws a live surface over its bounds.
class SurfaceControl final : public Control {
public:
    explicit SurfaceControl(StableId stable_id) : Control(std::move(stable_id)) {
        LiveSurfaceDescription description{};
        description.width = 4U;
        description.height = 4U;
        description.opaque = true;
        surface = LiveSurface::create(description);
    }
    void on_paint(Painter& painter, Rect) override {
        const Rect area = client_rectangle();
        painter.save();
        painter.translate(Point{1.0, 1.0});
        painter.clip_rect(Rect{0.0, 0.0, area.width - 2.0, area.height - 2.0});
        painter.draw_live_surface(surface, Rect{0.0, 0.0, area.width - 2.0, area.height - 2.0}, 1.0);
        painter.restore();
    }
    std::shared_ptr<LiveSurface> surface;
};

// A control that draws in saved, translated and clipped state.
class StateControl final : public Control {
public:
    explicit StateControl(StableId stable_id) : Control(std::move(stable_id)) {}
    void on_paint(Painter& painter, Rect) override {
        painter.save();
        painter.translate(Point{2.0, 3.0});
        painter.clip_rect(Rect{0.0, 0.0, 20.0, 10.0});
        painter.fill_rect(Rect{1.0, 1.0, 5.0, 5.0}, Color{1U, 2U, 3U, 255U});
        painter.restore();
    }
};

bool form_of(const Control& control, bool& folded) {
    const std::shared_ptr<const detail::DisplayChunk>& chunk = detail::ControlTreeAccess::root_display_chunk(control);
    if (!chunk) return false;
    folded = (*chunk).folded();
    return true;
}

void frame(Window& window) {
    static_cast<void>(window.take_damage());
    gui_forms::test_support::CommandLogPainter painter{};
    const Size client = window.client_size();
    static_cast<void>(window.paint(painter, Rect{0.0, 0.0, client.width, client.height}));
}

// K-1b: a root with a live surface records unfolded, its chunks the calls
// as recorded; gaining its first live surface and losing its last
// describes every control again in the other form.
void test_live_surface_roots_record_unfolded() {
    std::shared_ptr<Panel> root = make_control<Panel>(StableId("folded.root"));
    std::shared_ptr<StateControl> state = make_control<StateControl>(StableId("folded.state"));
    (*state).set_requested_bounds(Rect{10.0, 10.0, 40.0, 30.0});
    (*root).add_child(state);
    Window window(root, Size{200.0, 120.0});
    frame(window);
    bool folded = false;
    require(form_of(*state, folded) && folded, "a root without a live surface records folded");
    for (const detail::DisplayCommand& command : (*detail::ControlTreeAccess::root_display_chunk(*state)).commands()) {
        require(command.operation != detail::DisplayOperation::save, "folded: no save recorded");
    }
    std::shared_ptr<SurfaceControl> surface = make_control<SurfaceControl>(StableId("folded.surface"));
    (*surface).set_requested_bounds(Rect{80.0, 10.0, 40.0, 30.0});
    (*root).add_child(surface);
    frame(window);
    frame(window);
    require(form_of(*state, folded) && !folded, "with a live surface the root records unfolded");
    bool surface_folded = true;
    require(form_of(*surface, surface_folded) && !surface_folded, "the surface's own chunk too");
    const detail::DisplayCommandList& commands = (*detail::ControlTreeAccess::root_display_chunk(*state)).commands();
    std::size_t saves = 0U;
    for (const detail::DisplayCommand& command : commands) {
        if (command.operation == detail::DisplayOperation::save) ++saves;
    }
    require(saves >= 1U, "unfolded: the routine's save is recorded as a command, as before K-1");
    static_cast<void>((*root).remove_child((*surface).runtime_id()));
    frame(window);
    frame(window);
    require(form_of(*state, folded) && folded, "losing the last live surface records folded again");
}

// Chains and scopes: a chain change inside a shaped clip's scope restores
// only to the scope's base (the clip stays in force), and the chain right
// after the scope applies under the state outside it.
void test_chain_changes_keep_shaped_scopes() {
    const Color ink{10U, 20U, 30U, 255U};
    NormalizingPainter direct{};
    detail::RecordingPainter recorder(nullptr, DeviceScale{1.5});
    Both both{direct, recorder};
    both.first.translate(Point{1.0 / 3.0, 0.1});
    both.second.translate(Point{1.0 / 3.0, 0.1});
    both.first.save();
    both.second.save();
    both.first.clip_rounded_rect(Rect{0.0, 0.0, 50.0, 40.0}, 4.0);
    both.second.clip_rounded_rect(Rect{0.0, 0.0, 50.0, 40.0}, 4.0);
    both.first.fill_rect(Rect{1.0, 1.0, 5.0, 5.0}, ink);
    both.second.fill_rect(Rect{1.0, 1.0, 5.0, 5.0}, ink);
    both.first.translate(Point{2.0 / 3.0, 0.3});
    both.second.translate(Point{2.0 / 3.0, 0.3});
    both.first.clip_rect(Rect{0.0, 0.0, 3.0, 3.0});
    both.second.clip_rect(Rect{0.0, 0.0, 3.0, 3.0});
    both.first.fill_rect(Rect{1.0, 1.0, 5.0, 5.0}, ink);
    both.second.fill_rect(Rect{1.0, 1.0, 5.0, 5.0}, ink);
    both.first.restore();
    both.second.restore();
    both.first.translate(Point{0.7, 1.0 / 3.0});
    both.second.translate(Point{0.7, 1.0 / 3.0});
    both.first.fill_rect(Rect{1.0, 1.0, 5.0, 5.0}, ink);
    both.second.fill_rect(Rect{1.0, 1.0, 5.0, 5.0}, ink);
    const std::shared_ptr<const detail::DisplayChunk> chunk =
        recorder.finish(1U, PaintPlane::control, Rect{0.0, 0.0, 100.0, 100.0});
    NormalizingPainter replayed{};
    static_cast<void>(detail::replay_display_chunk(*chunk, replayed));
    if (replayed.log != direct.log) std::cerr << "direct:\n" << direct.log << "replayed:\n" << replayed.log;
    require(replayed.log == direct.log, "a chain change inside a shaped scope keeps the scope; after it, the outside");
}

} // namespace

int main() {
    test_random_sequences();
    test_state_calls_only_on_change();
    test_chains_keep_the_original_calls();
    test_chain_changes_keep_shaped_scopes();
    test_live_surface_roots_record_unfolded();
    std::cout << "gui_forms_folded_state_tests: all tests passed\n";
    return EXIT_SUCCESS;
}
