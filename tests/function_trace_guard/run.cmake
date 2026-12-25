# The function trace guard's class test (gui_forms cmake/FunctionTrace.cmake):
# every way an object can be compiled with -fstx-trace without the trace
# runtime is refused at configure time, and the ways that link the runtime
# pass (the negative controls). Each case configures this directory's
# project once.
#   cmake -DGUI_FORMS_SOURCE_DIR=<gui_forms> -DWORK_DIR=<scratch>
#         [-DGENERATOR=<generator>] [-DMAKE_PROGRAM=<path>] -P run.cmake
cmake_minimum_required(VERSION 3.25)
foreach(required IN ITEMS GUI_FORMS_SOURCE_DIR WORK_DIR)
    if(NOT ${required})
        message(FATAL_ERROR "run.cmake needs -D${required}=...")
    endif()
endforeach()
set(passing linked transitive applied imported_subdirectory tracing_off)
set(refused unlinked source static_interface objects interface imported_interface directory flags no_runtime)
set(generator_arguments "")
if(GENERATOR)
    list(APPEND generator_arguments -G "${GENERATOR}")
endif()
if(MAKE_PROGRAM)
    list(APPEND generator_arguments "-DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}")
endif()
set(failures "")
foreach(case IN LISTS passing refused)
    execute_process(
        COMMAND "${CMAKE_COMMAND}" --fresh -S "${CMAKE_CURRENT_LIST_DIR}" -B "${WORK_DIR}/${case}"
                ${generator_arguments} "-DGUARD_CASE=${case}" "-DGUI_FORMS_SOURCE_DIR=${GUI_FORMS_SOURCE_DIR}"
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
    string(FIND "${output}" "GUI.Forms function trace guard" refusal)
    string(FIND "${output}" "function trace guard case ${case}: passed the guard" passed)
    if(case IN_LIST passing)
        if(NOT refusal EQUAL -1 OR passed EQUAL -1)
            list(APPEND failures "${case} should pass the guard:\n${output}")
        endif()
    elseif(refusal EQUAL -1 OR NOT passed EQUAL -1 OR result EQUAL 0)
        list(APPEND failures "${case} should be refused by the guard:\n${output}")
    endif()
endforeach()
if(failures)
    list(JOIN failures "\n" text)
    message(FATAL_ERROR "${text}")
endif()
list(LENGTH passing passing_count)
list(LENGTH refused refused_count)
message(STATUS "function trace guard: ${refused_count} cases refused, ${passing_count} passed")
