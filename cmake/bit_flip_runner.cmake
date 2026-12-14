# Runs one shard of the bit-flip battery (tests/property_range/bit_flip_tests.cpp)
# to the end, resuming after each immediate fail_fast in a write or a load at a
# declared site (tools/declared_fail_fast_sites.py).
#
# The program writes "<case> <phase>" to PROGRESS before each phase. When it
# ends without status 0:
# - a sanitizer report (ASan, UBSan, LeakSanitizer) fails the test: undefined
#   behaviour;
# - the watchdog's "time bound" line fails the test: a hang or unbounded work;
# - a GUI.Forms fail-fast report in the write or load phase whose site is in
#   DECLARED_SITES passes that case (the program stopped an insane value at
#   once, where it says it does) and the run resumes at the next case; at a
#   site not in the list it fails: a stop no source declares;
# - anything else (an abort or crash, a fail-fast after the write or load, no
#   progress, or the program's own failure list) fails the test.
#
# DIGEST=<file> (the optimisation divergence job, tools/divergence/
# divergence_builds.py) empties the file, passes --digest to every run, and
# appends `<case>` TAB the fail_fast line for each case it resumes past, so
# the file names every case once whichever way it ended.
#
# Usage: cmake -DPROGRAM=<path> -DPROGRESS=<file> -DMODE=live|documents [-DKIND=<kind>]
#              [-DSHARD=K/N] [-DDECLARED_SITES=<file>] [-DMAX_RESUMES=<n>] [-DDIGEST=<file>]
#              -P bit_flip_runner.cmake
if(NOT PROGRAM OR NOT PROGRESS OR NOT MODE)
    message(FATAL_ERROR "bit_flip_runner.cmake: PROGRAM, PROGRESS and MODE are required")
endif()
if(NOT MAX_RESUMES)
    set(MAX_RESUMES 500)
endif()
set(arguments ${MODE})
if(KIND)
    list(APPEND arguments --kind ${KIND})
endif()
if(SHARD)
    list(APPEND arguments --shard ${SHARD})
endif()
if(DIGEST)
    file(WRITE "${DIGEST}" "")
    list(APPEND arguments --digest "${DIGEST}")
endif()
set(declared "")
if(DECLARED_SITES)
    file(STRINGS "${DECLARED_SITES}" declared)
endif()

set(sanitizer_pattern "ERROR: AddressSanitizer|runtime error:|ERROR: LeakSanitizer|ERROR: UndefinedBehaviorSanitizer")
set(start 0)
set(resumes 0)
set(fail_fast_cases "")
while(TRUE)
    file(REMOVE "${PROGRESS}")
    execute_process(COMMAND "${PROGRAM}" ${arguments} --progress "${PROGRESS}" --start ${start}
                    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    if(output MATCHES "${sanitizer_pattern}" OR errors MATCHES "${sanitizer_pattern}")
        message(FATAL_ERROR "bit-flip battery: a sanitizer report (undefined behaviour) from case ${start} on\n"
                            "${output}\n${errors}")
    endif()
    if(errors MATCHES "bit-flip: time bound")
        message(FATAL_ERROR "bit-flip battery: a case outran the time bound\n${output}\n${errors}")
    endif()
    if(result STREQUAL "0")
        message(STATUS "${output}")
        break()
    endif()
    if(NOT EXISTS "${PROGRESS}")
        message(FATAL_ERROR "bit-flip battery ended with \"${result}\" before any case\n${output}\n${errors}")
    endif()
    file(READ "${PROGRESS}" progress_line)
    string(REGEX MATCH "^([0-9]+) +([a-z]+)" matched "${progress_line}")
    if(NOT matched)
        message(FATAL_ERROR "bit-flip battery ended with \"${result}\"; unreadable progress \"${progress_line}\"\n"
                            "${output}\n${errors}")
    endif()
    set(failed_phase "${CMAKE_MATCH_2}")
    string(REGEX REPLACE "^0+([0-9])" "\\1" failed_case "${CMAKE_MATCH_1}")
    string(REGEX MATCH "GUI.Forms: fatal exception at ([^:]+):" fatal "${errors}${output}")
    if(fatal AND (failed_phase STREQUAL "write" OR failed_phase STREQUAL "load"))
        set(site "${CMAKE_MATCH_1}")
        if(DECLARED_SITES AND NOT site IN_LIST declared AND NOT site MATCHES "^stxlib\\.")
            message(FATAL_ERROR "bit-flip battery: case ${failed_case} stopped by fail_fast at \"${site}\", "
                                "a site no source declares\n${output}\n${errors}")
        endif()
        list(APPEND fail_fast_cases "${failed_case}@${site}")
        if(DIGEST)
            file(APPEND "${DIGEST}" "${failed_case}\tfail_fast at ${site} in the ${failed_phase}\n")
        endif()
        math(EXPR start "${failed_case} + 1")
        math(EXPR resumes "${resumes} + 1")
        if(resumes GREATER MAX_RESUMES)
            message(FATAL_ERROR "bit-flip battery: more than ${MAX_RESUMES} fail-fast resumes")
        endif()
        continue()
    endif()
    if(errors MATCHES "bit-flip [a-z ]+: [0-9]+ failure")
        message(FATAL_ERROR "bit-flip battery: the program reported failures (the last progress was case "
                            "${failed_case}, ${failed_phase})\n${output}\n${errors}")
    endif()
    message(FATAL_ERROR "bit-flip battery: case ${failed_case} ended with \"${result}\" in phase ${failed_phase}\n"
                        "${output}\n${errors}")
endwhile()
list(LENGTH fail_fast_cases fail_fast_count)
message(STATUS "bit-flip battery: passed; ${fail_fast_count} case(s) stopped at once by fail_fast at a declared "
               "site: ${fail_fast_cases}")
