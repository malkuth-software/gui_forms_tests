# Runs a fail-fast test mode and passes only if the program ended through GUI.Forms'
# fail-fast path: it must not exit with status 0, its output must carry the expected
# "GUI.Forms: fatal exception at <site>: <text>" line, and it must never print "survived".
# A mode that only exists with retained presenting reports itself skipped when that is
# off and passes.
#
# fail_fast() ends the process abnormally. On Windows it is __fastfail, status 0xC0000409
# (STXlib's end; before it, abort()'s status 3), an ordinary exit status to CMake; on Linux
# and macOS it is SIGABRT at its default action, which execute_process reports as a string
# ("Child aborted", "Subprocess aborted", "SIGABRT"). CTest itself counts a signal as a
# failure whatever PASS_REGULAR_EXPRESSION matches, so the modes run through this script.
#
# Usage: cmake -DPROGRAM=<path> -DMODE=<argument> -DEXPECTED=<regex> -P expect_fail_fast.cmake
if(NOT PROGRAM OR NOT MODE OR NOT EXPECTED)
    message(FATAL_ERROR "expect_fail_fast.cmake: PROGRAM, MODE and EXPECTED are required")
endif()
execute_process(COMMAND "${PROGRAM}" "${MODE}" RESULT_VARIABLE result
                OUTPUT_VARIABLE output ERROR_VARIABLE output)
# A mode that needs retained presenting passes at once without it
# (GUI_FORMS_DIAGNOSTICS=immediate-presenting), saying so.
if(result STREQUAL "0" AND output MATCHES "published checking: skipped, the mode needs retained presenting")
    message(STATUS "${PROGRAM} ${MODE} skipped: retained presenting is off")
    return()
endif()
# A mode that needs the debug poison (callback lifetimes) passes at once in a
# build with NDEBUG, saying so.
if(result STREQUAL "0" AND output MATCHES "callback lifetimes: skipped, the mode needs a debug build")
    message(STATUS "${PROGRAM} ${MODE} skipped: NDEBUG build, no poison")
    return()
endif()
# A memory-gap mode whose build lacks what it tests (libc++ hardening,
# AddressSanitizer) passes at once, saying so (tests/memory_gaps_tests.cpp).
if(result STREQUAL "0" AND output MATCHES "memory gaps: skipped, the mode needs ([^\n]*)")
    message(STATUS "${PROGRAM} ${MODE} skipped: needs ${CMAKE_MATCH_1}")
    return()
endif()
if(result STREQUAL "0")
    message(FATAL_ERROR "${PROGRAM} ${MODE} exited with status 0; expected the fail-fast abort\n${output}")
endif()
if(output MATCHES "survived")
    message(FATAL_ERROR "${PROGRAM} ${MODE} printed \"survived\"\n${output}")
endif()
if(NOT output MATCHES "${EXPECTED}")
    message(FATAL_ERROR "${PROGRAM} ${MODE} ended with \"${result}\" without the expected report\n${output}")
endif()
message(STATUS "${PROGRAM} ${MODE} failed fast: ${result}")
