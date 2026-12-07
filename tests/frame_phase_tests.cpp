// SurfaceRoot's frame phases (FramePhaseStack, PaintPhase): the thirteen
// phase flags are a stack of phases and one paint phase, so combinations the
// flags allowed cannot be held.
// - phases nest and are left in reverse order; within() sees every level;
//   a scope's end() leaves at once and its destructor then does nothing; a
//   scope left by an exception restores the stack;
// - a lifecycle notification nests inside another, and describing inside
//   describing (a capture's description inside the engines); settling, the
//   frame poll, the layout flush, prepare_frame and the semantic snapshot
//   do not;
// - presenting begins only inside a pass or a capture and ends with it;
//   checkpointing is the window's pass only;
// - death modes: a phase left out of order, a layout inside the engines'
//   describing, presenting outside a pass, and a pass inside a pass each
//   fail fast with their report.

#include "gui_forms/surface_root/frame_phase/frame_phase.hpp"

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using gui_forms::detail::FramePhase;
using gui_forms::detail::FramePhaseScope;
using gui_forms::detail::FramePhaseStack;
using gui_forms::detail::PaintPhase;

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << "gui_forms_frame_phase_tests: " << message << '\n';
    std::exit(1);
}

void phases_nest_and_unwind() {
    FramePhaseStack stack;
    require(stack.idle(), "a new stack is idle");
    {
        const FramePhaseScope settling(stack, FramePhase::settling);
        {
            FramePhaseScope laying(stack, FramePhase::laying_out);
            require(stack.within(FramePhase::settling) && stack.within(FramePhase::laying_out),
                    "both levels are seen");
            require(stack.depth() == 2U, "two levels");
            laying.end();
            require(!stack.within(FramePhase::laying_out), "end() leaves at once");
            require(stack.depth() == 1U, "one level after end()");
        }
        require(stack.depth() == 1U, "the destructor after end() does nothing");
    }
    require(stack.idle(), "every scope left");
}

void an_exception_restores_the_stack() {
    FramePhaseStack stack;
    try {
        const FramePhaseScope notifying(stack, FramePhase::lifecycle_notification);
        const FramePhaseScope settling(stack, FramePhase::settling);
        throw std::runtime_error("a routine failed");
    } catch (const std::runtime_error&) {
    }
    require(stack.idle(), "the unwound scopes left their phases");
}

void nesting_rules() {
    FramePhaseStack stack;
    {
        const FramePhaseScope outer(stack, FramePhase::lifecycle_notification);
        const FramePhaseScope inner(stack, FramePhase::lifecycle_notification);
        const FramePhaseScope describing(stack, FramePhase::describing);
        const FramePhaseScope again(stack, FramePhase::describing);
        require(stack.depth() == 4U, "notifications and descriptions nest");
    }
    require(stack.idle(), "nested scopes left");
}

void paint_phases() {
    using gui_forms::detail::paint_phase_begun;
    using gui_forms::detail::paint_phase_checkpointing;
    using gui_forms::detail::paint_phase_in_paint;
    using gui_forms::detail::paint_phase_presented;
    using gui_forms::detail::paint_phase_presenting;
    using gui_forms::detail::paint_phase_unpresented;
    PaintPhase phase = PaintPhase::idle;
    require(!paint_phase_in_paint(phase) && !paint_phase_presenting(phase), "idle paints nothing");
    phase = paint_phase_begun(phase, PaintPhase::painting);
    require(paint_phase_in_paint(phase) && paint_phase_checkpointing(phase) && !paint_phase_presenting(phase),
            "the window's pass checkpoints");
    phase = paint_phase_presented(phase);
    require(phase == PaintPhase::painting_presenting && paint_phase_checkpointing(phase), "the handover");
    phase = paint_phase_unpresented(phase);
    require(phase == PaintPhase::painting, "presenting ends, the pass goes on");
    phase = PaintPhase::idle;
    phase = paint_phase_begun(phase, PaintPhase::capturing);
    require(paint_phase_in_paint(phase) && !paint_phase_checkpointing(phase), "a capture does not checkpoint");
    phase = paint_phase_presented(phase);
    require(phase == PaintPhase::capturing_presenting && paint_phase_presenting(phase), "a capture's handover");
    require(paint_phase_unpresented(PaintPhase::idle) == PaintPhase::idle, "ending presenting when idle is idle");
}

[[noreturn]] void survived() {
    std::cout << "survived\n";
    std::exit(0);
}

void left_out_of_order_mode() {
    FramePhaseStack stack;
    stack.enter(FramePhase::settling);
    stack.enter(FramePhase::laying_out);
    stack.leave(FramePhase::settling);
    survived();
}

void layout_inside_describing_mode() {
    FramePhaseStack stack;
    const FramePhaseScope describing(stack, FramePhase::describing);
    const FramePhaseScope laying(stack, FramePhase::laying_out);
    survived();
}

void presenting_outside_a_pass_mode() {
    static_cast<void>(gui_forms::detail::paint_phase_presented(PaintPhase::idle));
    survived();
}

void pass_inside_a_pass_mode() {
    static_cast<void>(gui_forms::detail::paint_phase_begun(PaintPhase::capturing, PaintPhase::painting));
    survived();
}

} // namespace

int main(int argc, char** argv) {
    const std::string_view mode = argc > 1 ? std::string_view(argv[1]) : std::string_view();
    if (mode == "left_out_of_order") left_out_of_order_mode();
    if (mode == "layout_inside_describing") layout_inside_describing_mode();
    if (mode == "presenting_outside_a_pass") presenting_outside_a_pass_mode();
    if (mode == "pass_inside_a_pass") pass_inside_a_pass_mode();
    phases_nest_and_unwind();
    an_exception_restores_the_stack();
    nesting_rules();
    paint_phases();
    std::cout << "frame phases: ok\n";
    return 0;
}
