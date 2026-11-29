# Builds one consumer project against an installed GUI.Forms SDK and runs its
# tests (the installed-consumer tests of cmake/sections/sdk_consumer.cmake and
# cmake/sections/module.cmake). Run with cmake -P:
#
#   -DCONSUMER_SOURCE=<project>   the consumer's CMakeLists.txt directory
#   -DCONSUMER_BUILD=<dir>        a directory this run empties and fills
#   -DCONSUMER_PREFIX=<prefix>    the installed SDK (a test cache's prefix/)
#   -DCONSUMER_ARGUMENTS=<a|b|c>  more configure arguments, joined with '|'
#                                 (the tree's generator, toolchain and flags,
#                                 so the consumer links the archives with the
#                                 compiler that built them)
#
# Each step's failure fails the test with that step's output.
foreach(_gf_required IN ITEMS CONSUMER_SOURCE CONSUMER_BUILD CONSUMER_PREFIX)
    if(NOT DEFINED ${_gf_required} OR "${${_gf_required}}" STREQUAL "")
        message(FATAL_ERROR "run_installed_consumer.cmake: ${_gf_required} is not set")
    endif()
endforeach()
set(_gf_arguments "")
if(DEFINED CONSUMER_ARGUMENTS AND NOT CONSUMER_ARGUMENTS STREQUAL "")
    string(REPLACE "|" ";" _gf_arguments "${CONSUMER_ARGUMENTS}")
endif()
file(REMOVE_RECURSE "${CONSUMER_BUILD}")
file(MAKE_DIRECTORY "${CONSUMER_BUILD}")

function(_gf_consumer_step name)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "the consumer's ${name} failed (${result}):\n${output}")
    endif()
    message(STATUS "${output}")
endfunction()

_gf_consumer_step(configure "${CMAKE_COMMAND}" -S "${CONSUMER_SOURCE}" -B "${CONSUMER_BUILD}"
    "-DCMAKE_PREFIX_PATH=${CONSUMER_PREFIX}" ${_gf_arguments})
_gf_consumer_step(build "${CMAKE_COMMAND}" --build "${CONSUMER_BUILD}" --parallel 2)
_gf_consumer_step(tests "${CMAKE_CTEST_COMMAND}" --test-dir "${CONSUMER_BUILD}" --output-on-failure)
