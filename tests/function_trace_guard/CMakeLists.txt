# One case of the function trace guard (gui_forms cmake/FunctionTrace.cmake),
# configured by run.cmake with GUARD_CASE naming it. No language is enabled:
# the guard reads targets and their properties at configure time, so the
# sources are never compiled (and need not exist), and the generate step that
# follows fails and is not part of the case. A case that the guard must pass
# ends with the line run.cmake looks for, and its configure prints no
# "CMake Error"; a case it must refuse stops in the guard, whose message
# begins "GUI.Forms function trace guard refused" (run.cmake).
cmake_minimum_required(VERSION 3.25)
project(FunctionTraceGuard LANGUAGES NONE)
include("${GUI_FORMS_SOURCE_DIR}/cmake/FunctionTrace.cmake")

# A stand-in for STXlib's boundary, which holds the trace runtime when its
# STXLIB_FUNCTION_TRACE is ON.
add_library(stxlib_boundary INTERFACE)
if(GUARD_CASE STREQUAL "no_runtime" OR GUARD_CASE STREQUAL "tracing_off")
    set_target_properties(stxlib_boundary PROPERTIES STXLIB_FUNCTION_TRACE OFF)
else()
    set_target_properties(stxlib_boundary PROPERTIES STXLIB_FUNCTION_TRACE ON)
endif()
add_library(stxlib::boundary ALIAS stxlib_boundary)
set_source_files_properties(traced.cpp base.cpp plain.cpp objects.cpp PROPERTIES GENERATED TRUE)
set(trace_flag "$<$<COMPILE_LANGUAGE:CXX,OBJCXX>:-fstx-trace>")

if(GUARD_CASE STREQUAL "linked" OR GUARD_CASE STREQUAL "no_runtime")
    # Passes: traced, and links the runtime. Refused without a runtime.
    add_library(traced STATIC traced.cpp)
    target_compile_options(traced PRIVATE ${trace_flag})
    target_link_libraries(traced PRIVATE stxlib::boundary)
elseif(GUARD_CASE STREQUAL "transitive")
    # Passes: the runtime comes through a library the program links.
    add_library(base STATIC base.cpp)
    target_link_libraries(base PUBLIC stxlib::boundary)
    add_executable(traced traced.cpp)
    target_compile_options(traced PRIVATE ${trace_flag})
    target_link_libraries(traced PRIVATE base)
elseif(GUARD_CASE STREQUAL "applied")
    # Passes: gui_forms_trace_targets gives the flag and the runtime together.
    add_library(plain STATIC plain.cpp)
    add_executable(program traced.cpp)
    target_link_libraries(program PRIVATE plain)
    set(GUI_FORMS_COMPILER_TRACES ON)
    gui_forms_trace_targets("${CMAKE_CURRENT_SOURCE_DIR}" RESULT traced)
    get_target_property(plain_options plain COMPILE_OPTIONS)
    get_target_property(plain_interface plain INTERFACE_LINK_LIBRARIES)
    if(NOT traced OR NOT "${plain_options}" MATCHES "-fstx-trace"
       OR NOT "${plain_interface}" MATCHES "LINK_ONLY:stxlib_boundary")
        message(FATAL_ERROR "gui_forms_trace_targets did not trace plain with its runtime: "
                            "${traced} '${plain_options}' '${plain_interface}'")
    endif()
elseif(GUARD_CASE STREQUAL "imported_subdirectory")
    # Passes: a subdirectory imports a target without GLOBAL (invisible here) and
    # traces a library that links the runtime. The guard must not read the import.
    add_subdirectory(imported)
elseif(GUARD_CASE STREQUAL "tracing_off")
    # Passes: tracing is off (the boundary holds no runtime, nothing is traced) and
    # the tree holds an unseen import; the guard runs and finds nothing to refuse.
    add_subdirectory(imported)
    add_library(plain STATIC plain.cpp)
    target_link_libraries(plain PRIVATE stxlib::boundary)
elseif(GUARD_CASE STREQUAL "imported_interface")
    # Refused: an imported target the guard can see hands its users the flag
    # without the runtime.
    add_library(Carrier::Imported INTERFACE IMPORTED)
    set_target_properties(Carrier::Imported PROPERTIES INTERFACE_COMPILE_OPTIONS "${trace_flag}")
elseif(GUARD_CASE STREQUAL "unlinked")
    # Refused: traced, and nothing links the runtime (the Shadow's 14 programs).
    add_executable(traced traced.cpp)
    target_compile_options(traced PRIVATE ${trace_flag})
elseif(GUARD_CASE STREQUAL "source")
    # Refused: one source traced, no runtime.
    add_library(traced SHARED traced.cpp)
    set_source_files_properties(traced.cpp PROPERTIES COMPILE_OPTIONS -fstx-trace)
elseif(GUARD_CASE STREQUAL "source_present")
    # Refused: one source traced, a file that exists (not GENERATED), no runtime.
    add_library(traced STATIC present.cpp)
    set_source_files_properties(present.cpp PROPERTIES COMPILE_OPTIONS -fstx-trace)
elseif(GUARD_CASE STREQUAL "source_subdirectory")
    # Refused: one source traced, in a subdirectory's target, no runtime.
    add_subdirectory(sourced)
elseif(GUARD_CASE STREQUAL "static_interface")
    # Refused: the library links the runtime but does not hand it on.
    add_library(traced STATIC traced.cpp)
    target_compile_options(traced PRIVATE ${trace_flag})
    set_property(TARGET traced APPEND PROPERTY LINK_LIBRARIES stxlib::boundary)
elseif(GUARD_CASE STREQUAL "objects")
    # Refused: a program takes in traced objects without the runtime.
    add_library(objects OBJECT objects.cpp)
    target_compile_options(objects PRIVATE ${trace_flag})
    target_link_libraries(objects PRIVATE stxlib::boundary)
    add_executable(program $<TARGET_OBJECTS:objects>)
elseif(GUARD_CASE STREQUAL "interface")
    # Refused: a library hands its users the flag without the runtime.
    add_library(carrier INTERFACE)
    target_compile_options(carrier INTERFACE ${trace_flag})
elseif(GUARD_CASE STREQUAL "directory")
    # Refused: a directory option, the way the test cache carried the flag.
    add_compile_options(${trace_flag})
    add_library(plain STATIC plain.cpp)
    target_link_libraries(plain PRIVATE stxlib::boundary)
elseif(GUARD_CASE STREQUAL "flags")
    # Refused: the flag in CMAKE_CXX_FLAGS.
    string(APPEND CMAKE_CXX_FLAGS " -fstx-trace")
    add_library(plain STATIC plain.cpp)
    target_link_libraries(plain PRIVATE stxlib::boundary)
else()
    message(FATAL_ERROR "no function trace guard case '${GUARD_CASE}'")
endif()

gui_forms_check_function_trace("${CMAKE_CURRENT_SOURCE_DIR}")
message(STATUS "function trace guard case ${GUARD_CASE}: passed the guard")
