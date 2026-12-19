# Runs the property-range engine (tests/property_range/property_range_tests.cpp;
# STXC H3) to the end, resuming after each immediate fail_fast in a write.
#
# The program writes "<case> <phase>" to PROGRESS before each phase. When it
# ends without status 0:
# - a sanitizer report (ASan, UBSan, LeakSanitizer) fails the test whatever the
#   phase: undefined behaviour;
# - a GUI.Forms fail-fast report with the progress at the write phase is a pass
#   for that case (the program refused an insane value at once), and the run
#   resumes at the next case; with DECLARED_SITES (a file from
#   tools/declared_fail_fast_sites.py) only when its site is listed there:
#   a stop at a site no source declares fails;
# - anything else (an abort or crash in a later phase, a fail-fast after the
#   write, no progress, or the program's own failure list) fails the test.
# The cost report the program prints is passed through and never fails.
#
# SHARD=K/N runs only the registry types whose index modulo N is K (the
# program's --shard): cmake/sections/main.cmake adds one test per shard, so
# no test runs the whole engine in one minute-long process.
#
# DIGEST=<file> (the optimisation divergence job, tools/divergence/
# divergence_builds.py) empties the file, passes --digest to every run, and
# appends `<case>` TAB the fail_fast line for each case it resumes past, so
# the file names every case once whichever way it ended.
#
# Usage: cmake -DPROGRAM=<path> -DPROGRESS=<file> [-DFULL=ON] [-DSHARD=K/N] [-DMAX_RESUMES=<n>]
#              [-DDECLARED_SITES=<file>] [-DDIGEST=<file>] -P property_range_engine.cmake
if(NOT PROGRAM OR NOT PROGRESS)
    message(FATAL_ERROR "property_range_engine.cmake: PROGRAM and PROGRESS are required")
endif()
if(NOT MAX_RESUMES)
    set(MAX_RESUMES 2000)
endif()
set(full_argument "")
if(FULL)
    set(full_argument "--full")
endif()
set(shard_argument "")
if(SHARD)
    set(shard_argument --shard "${SHARD}")
endif()

set(digest_argument "")
if(DIGEST)
    file(WRITE "${DIGEST}" "")
    set(digest_argument --digest "${DIGEST}")
endif()

set(declared "")
if(DECLARED_SITES)
    file(STRINGS "${DECLARED_SITES}" declared)
endif()

set(start 0)
set(resumes 0)
set(fail_fast_cases "")
while(TRUE)
    file(REMOVE "${PROGRESS}")
    execute_process(COMMAND "${PROGRAM}" engine --progress "${PROGRESS}" --start ${start} ${full_argument}
                            ${shard_argument} ${digest_argument}
                    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    if(output MATCHES "ERROR: AddressSanitizer|runtime error:|ERROR: LeakSanitizer|ERROR: UndefinedBehaviorSanitizer"
       OR errors MATCHES "ERROR: AddressSanitizer|runtime error:|ERROR: LeakSanitizer|ERROR: UndefinedBehaviorSanitizer")
        message(FATAL_ERROR "property-range engine: a sanitizer report (undefined behaviour) from case ${start} on\n"
                            "${output}\n${errors}")
    endif()
    if(result STREQUAL "0")
        message(STATUS "${output}")
        break()
    endif()
    if(NOT EXISTS "${PROGRESS}")
        message(FATAL_ERROR "property-range engine ended with \"${result}\" before any case\n${output}\n${errors}")
    endif()
    file(READ "${PROGRESS}" progress_line)
    string(REGEX MATCH "^([0-9]+) +([a-z]+)" matched "${progress_line}")
    if(NOT matched)
        message(FATAL_ERROR "property-range engine ended with \"${result}\"; unreadable progress "
                            "\"${progress_line}\"\n${output}\n${errors}")
    endif()
    set(failed_phase "${CMAKE_MATCH_2}")
    # The case is written zero-padded; read it as decimal.
    string(REGEX REPLACE "^0+([0-9])" "\\1" failed_case "${CMAKE_MATCH_1}")
    if(failed_phase STREQUAL "write" AND (errors MATCHES "GUI.Forms: fatal exception at" OR
                                          output MATCHES "GUI.Forms: fatal exception at"))
        # An immediate fail_fast: sane, at a declared site. Resume past it.
        string(REGEX MATCH "GUI.Forms: fatal exception at ([^:]+):" fatal "${errors}${output}")
        set(site "${CMAKE_MATCH_1}")
        if(DECLARED_SITES AND NOT site IN_LIST declared AND NOT site MATCHES "^stxlib\\.")
            message(FATAL_ERROR "property-range engine: case ${failed_case} stopped by fail_fast at \"${site}\", "
                                "a site no source declares\n${output}\n${errors}")
        endif()
        list(APPEND fail_fast_cases ${failed_case})
        if(DIGEST)
            file(APPEND "${DIGEST}" "${failed_case}\tfail_fast at ${site} in the write\n")
        endif()
        math(EXPR start "${failed_case} + 1")
        math(EXPR resumes "${resumes} + 1")
        if(resumes GREATER MAX_RESUMES)
            message(FATAL_ERROR "property-range engine: more than ${MAX_RESUMES} fail-fast resumes")
        endif()
        continue()
    endif()
    if(errors MATCHES "property-range engine: [0-9]+ failure")
        message(FATAL_ERROR "property-range engine: the program reported failures (the property-range failure "
                            "lines below; the last progress was case ${failed_case}, ${failed_phase})\n"
                            "${output}\n${errors}")
    endif()
    message(FATAL_ERROR "property-range engine: case ${failed_case} ended with \"${result}\" in phase "
                        "${failed_phase} (a failure after the write, or the program's own failures)\n"
                        "${output}\n${errors}")
endwhile()
list(LENGTH fail_fast_cases fail_fast_count)
message(STATUS "property-range engine: passed; ${fail_fast_count} case(s) ended at once by fail_fast in the write: "
               "${fail_fast_cases}")
