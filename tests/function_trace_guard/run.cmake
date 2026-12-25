# The function trace guard's class test (gui_forms cmake/FunctionTrace.cmake):
# every way an object can be compiled with -fstx-trace without the trace
# runtime is refused at configure time, and the ways that link the runtime
# pass (the negative controls). Each case configures this directory's
# project once.
#   cmake -DGUI_FORMS_SOURCE_DIR=<gui_forms> -DWORK_DIR=<scratch>
#         [-DGENERATOR=<generator>] [-DMAKE_PROGRAM=<path>]
#         [-DGUI_FORMS_TRACE_GUARD_DEBUG=ON] -P run.cmake
# GUI_FORMS_TRACE_GUARD_DEBUG prints each case's output with the guard's
# per-source lookups.
cmake_minimum_required(VERSION 3.25)
foreach(required IN ITEMS GUI_FORMS_SOURCE_DIR WORK_DIR)
    if(NOT ${required})
        message(FATAL_ERROR "run.cmake needs -D${required}=...")
    endif()
endforeach()
set(passing linked transitive applied imported_subdirectory tracing_off)
set(refused unlinked source source_present source_subdirectory static_interface objects interface imported_interface directory flags no_runtime)
set(generator_arguments "")
if(GENERATOR)
    list(APPEND generator_arguments -G "${GENERATOR}")
endif()
if(MAKE_PROGRAM)
    list(APPEND generator_arguments "-DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}")
endif()
# The verdict is read from the configure step's output, up to CMake's
# "-- Configuring done", which it prints only when the configure had no error.
# The exit code says nothing: the cases enable no language, so every one also
# fails at the generate step that follows ("can not determine linker
# language"). The guard needs targets that compile C++ to read, so the cases
# cannot be INTERFACE or custom targets instead.
# - Passed: the configure finished ("-- Configuring done"), printed no
#   "CMake Error" before that line (a non-fatal error, such as
#   get_target_property on a target it cannot see, fails the case), printed
#   the case's pass line, and the guard refused nothing.
# - Refused: the guard's refusal (its FATAL_ERROR begins
#   "GUI.Forms function trace guard refused"; the guard's status lines never
#   say "refused"), no pass line, and the configure did not finish.
set(refusal_marker "GUI.Forms function trace guard refused")
set(failures "")
foreach(case IN LISTS passing refused)
    execute_process(
        COMMAND "${CMAKE_COMMAND}" --fresh -S "${CMAKE_CURRENT_LIST_DIR}" -B "${WORK_DIR}/${case}"
                ${generator_arguments} "-DGUARD_CASE=${case}" "-DGUI_FORMS_SOURCE_DIR=${GUI_FORMS_SOURCE_DIR}"
                "-DGUI_FORMS_TRACE_GUARD_DEBUG=${GUI_FORMS_TRACE_GUARD_DEBUG}"
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
    if(GUI_FORMS_TRACE_GUARD_DEBUG)
        # The guard's lookups, per case (FunctionTrace.cmake's debug lines).
        message(STATUS "function trace guard case ${case}, output:\n${output}")
    endif()
    string(FIND "${output}" "-- Configuring done" configured)
    if(configured EQUAL -1)
        set(configure_output "${output}")
    else()
        string(SUBSTRING "${output}" 0 ${configured} configure_output)
    endif()
    string(FIND "${configure_output}" "${refusal_marker}" refusal)
    string(FIND "${configure_output}" "function trace guard case ${case}: passed the guard" passed)
    string(FIND "${configure_output}" "CMake Error" error)
    if(case IN_LIST passing)
        if(configured EQUAL -1 OR NOT error EQUAL -1 OR passed EQUAL -1 OR NOT refusal EQUAL -1)
            list(APPEND failures "${case} should pass the guard with a clean configure:\n${output}")
            message(STATUS "function trace guard case ${case}: FAILED (should pass)")
        else()
            message(STATUS "function trace guard case ${case}: passed, as it should")
        endif()
    elseif(refusal EQUAL -1 OR NOT passed EQUAL -1 OR NOT configured EQUAL -1)
        list(APPEND failures "${case} should be refused by the guard:\n${output}")
        message(STATUS "function trace guard case ${case}: FAILED (should be refused)")
    else()
        message(STATUS "function trace guard case ${case}: refused, as it should")
    endif()
endforeach()
if(failures)
    list(JOIN failures "\n" text)
    message(FATAL_ERROR "${text}")
endif()
list(LENGTH passing passing_count)
list(LENGTH refused refused_count)
message(STATUS "function trace guard: ${refused_count} cases refused, ${passing_count} passed")
