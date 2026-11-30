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

# Headers, archives and shared libraries all from CONSUMER_PREFIX, the test
# cache's SDK. CMAKE_PREFIX_PATH alone ranks below GUIForms_ROOT and
# GUIForms_DIR from the environment, and beside the user and system package
# registries and the system prefixes; another GUI.Forms found there (an
# older SDK installed on the machine) gave the drawing ABI consumer one
# tree's header and another's library. The package directory is named
# outright, and the configure checks where it found it.
set(_gf_package_dir "${CONSUMER_PREFIX}/lib/cmake/GUIForms")
if(NOT EXISTS "${_gf_package_dir}/GUIFormsConfig.cmake")
    message(FATAL_ERROR "run_installed_consumer.cmake: no GUIFormsConfig.cmake in ${_gf_package_dir}")
endif()
foreach(_gf_variable IN ITEMS GUIForms_DIR GUIForms_ROOT GUIFORMS_ROOT CMAKE_PREFIX_PATH)
    unset(ENV{${_gf_variable}})
endforeach()
# At run time the consumer's programs load the prefix's shared libraries
# (the C ABI library) through the rpath CMake gives them; a library path
# from the environment would be searched first, and the dynamic loader
# would take a library of the same name from another tree.
foreach(_gf_variable IN ITEMS DYLD_LIBRARY_PATH DYLD_FALLBACK_LIBRARY_PATH LD_LIBRARY_PATH)
    unset(ENV{${_gf_variable}})
endforeach()

function(_gf_consumer_step name)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "the consumer's ${name} failed (${result}):\n${output}")
    endif()
    message(STATUS "${output}")
endfunction()

_gf_consumer_step(configure "${CMAKE_COMMAND}" -S "${CONSUMER_SOURCE}" -B "${CONSUMER_BUILD}"
    "-DCMAKE_PREFIX_PATH=${CONSUMER_PREFIX}" "-DGUIForms_DIR=${_gf_package_dir}"
    -DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF -DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF
    ${_gf_arguments})
file(STRINGS "${CONSUMER_BUILD}/CMakeCache.txt" _gf_found_dir REGEX "^GUIForms_DIR:")
string(REGEX REPLACE "^GUIForms_DIR:[A-Z]+=" "" _gf_found_dir "${_gf_found_dir}")
file(REAL_PATH "${_gf_found_dir}" _gf_found_real)
file(REAL_PATH "${_gf_package_dir}" _gf_expected_real)
if(NOT _gf_found_real STREQUAL _gf_expected_real)
    message(FATAL_ERROR "the consumer found GUIForms in ${_gf_found_dir}, not the test cache's ${_gf_package_dir}")
endif()
_gf_consumer_step(build "${CMAKE_COMMAND}" --build "${CONSUMER_BUILD}" --parallel 2)
_gf_consumer_step(tests "${CMAKE_CTEST_COMMAND}" --test-dir "${CONSUMER_BUILD}" --output-on-failure)
