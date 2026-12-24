# Function tracing (gui_forms cmake/FunctionTrace.cmake): -fstx-trace only
# with the trace runtime. The guard runs over this tree's targets and the
# cache's imported ones after the last of them (CMakeLists.txt), and its
# class test configures each case it must refuse and each it must pass
# (tests/function_trace_guard). A cache from before the guard has neither.
if(EXISTS "${GUI_FORMS_SOURCE_DIR}/cmake/FunctionTrace.cmake")
    add_test(NAME gui_forms_function_trace_guard
        COMMAND "${CMAKE_COMMAND}" "-DGUI_FORMS_SOURCE_DIR=${GUI_FORMS_SOURCE_DIR}"
                "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/function_trace_guard"
                "-DGENERATOR=${CMAKE_GENERATOR}" "-DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/function_trace_guard/run.cmake")
endif()
