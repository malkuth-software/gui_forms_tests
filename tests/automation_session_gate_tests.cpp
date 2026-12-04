// The stdio end and attaching socket clients (AttachSessionGate, the owner's
// MCP 1.0.6 rule: a stdio hard disconnect ends the session when no socket
// client is live). A client is live from its accept, so the race found on
// Windows (GUI_FORMS_MCP=fcfs with standard input closed: the session begun
// for an attaching client ended under it, 4 of 16 launches) cannot happen:
// - with no client, the stdio end ends the session;
// - a client accepted and still attaching keeps it: the stdio end only
//   drops the stdio client's work, whether it runs before the client's
//   session begins or between that and the attach's return;
// - a client refused after standard input ended, as the last live one,
//   ends the session then; one refused before it did, or with another
//   client live, does not;
// - the last served client ending is reported as last.

#include "src/runtime/automation/attach_session_gate.hpp"

#include <cstdlib>
#include <iostream>

namespace {
using gui_forms::automation::AttachSessionGate;
using gui_forms::automation::StdioEndOutcome;

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << "gui_forms_automation_session_gate_tests: " << message << '\n';
    std::exit(1);
}

void no_client_ends_the_session() {
    AttachSessionGate gate;
    gate.note_stdio_ended();
    require(gate.stdio_end_outcome() == StdioEndOutcome::end_session, "with no client the stdio end ends it");
}

void attaching_client_keeps_it() {
    AttachSessionGate gate;
    gate.attaching();
    gate.note_stdio_ended();
    require(gate.stdio_end_outcome() == StdioEndOutcome::drop_model_work,
            "a client attaching is live: the stdio end drops only the stdio client's work");
    // The attach completes and serves; the stdio end that ran meanwhile did
    // not end its session.
    require(gate.live() == 1, "the attached client stays counted once");
    require(gate.ended(), "and its end is the last");
    require(gate.stdio_end_outcome() == StdioEndOutcome::end_session, "no client is live after it");
}

void refused_client_applies_the_rule() {
    AttachSessionGate gate;
    gate.attaching();
    gate.note_stdio_ended();
    require(gate.refused(), "the last live client refused after standard input ended ends the session");

    AttachSessionGate before;
    before.attaching();
    require(!before.refused(), "refused while standard input is open, nothing ends");

    AttachSessionGate two;
    two.attaching();
    two.attaching();
    two.note_stdio_ended();
    require(!two.refused(), "refused with another client live, nothing ends");
    require(two.stdio_end_outcome() == StdioEndOutcome::drop_model_work, "the other keeps the session");
}

} // namespace

int main() {
    no_client_ends_the_session();
    attaching_client_keeps_it();
    refused_client_applies_the_rule();
    std::cout << "gui_forms_automation_session_gate_tests: all tests passed\n";
    return EXIT_SUCCESS;
}
