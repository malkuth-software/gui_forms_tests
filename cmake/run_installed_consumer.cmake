# Builds a consumer project against an installed GUI.Forms SDK and runs its
# tests (the installed-consumer tests of cmake/sections/installed_consumers.cmake).
# Run with cmake -P:
#
#   -DCONSUMER_STEP=<step>        all (the default): configure, build and test;
#                                 configure: configure only (the installed
#                                 consumers' fixture); build: build one
#                                 directory of a configured tree and run its
#                                 tests
#   -DCONSUMER_SOURCE=<project>   the consumer's CMakeLists.txt directory
#                                 (all, configure)
#   -DCONSUMER_BUILD=<dir>        the build tree; all and configure empty it
#   -DCONSUMER_PREFIX=<prefix>    the installed SDK (a test cache's prefix/)
#                                 (all, configure)
#   -DCONSUMER_ARGUMENTS=<a|b|c>  more configure arguments, joined with '|'
#                                 (the tree's generator, toolchain and flags,
#                                 so the consumer links the archives with the
#                                 compiler that built them)
#   -DCONSUMER_DIRECTORY=<name>   build: the directory to build and test
#   -DCONSUMER_JOBS=<n>           the build's parallel jobs (2), the
#                                 processors the test reserves
#   -DCONSUMER_CONFIG=<config>    build: the configuration (multi-config)
#
# Each step's failure fails the test with that step's output.
if(NOT DEFINED CONSUMER_STEP OR CONSUMER_STEP STREQUAL "")
    set(CONSUMER_STEP all)
endif()
if(NOT CONSUMER_STEP MATCHES "^(all|configure|build)$")
    message(FATAL_ERROR "run_installed_consumer.cmake: CONSUMER_STEP is ${CONSUMER_STEP}, not all, configure or build")
endif()
if(NOT DEFINED CONSUMER_JOBS OR NOT CONSUMER_JOBS MATCHES "^[1-9][0-9]*$")
    set(CONSUMER_JOBS 2)
endif()
set(_gf_required_inputs CONSUMER_BUILD)
if(CONSUMER_STEP STREQUAL "build")
    list(APPEND _gf_required_inputs CONSUMER_DIRECTORY)
else()
    list(APPEND _gf_required_inputs CONSUMER_SOURCE CONSUMER_PREFIX)
endif()
foreach(_gf_required IN LISTS _gf_required_inputs)
    if(NOT DEFINED ${_gf_required} OR "${${_gf_required}}" STREQUAL "")
        message(FATAL_ERROR "run_installed_consumer.cmake: ${_gf_required} is not set")
    endif()
endforeach()
set(_gf_arguments "")
if(DEFINED CONSUMER_ARGUMENTS AND NOT CONSUMER_ARGUMENTS STREQUAL "")
    string(REPLACE "|" ";" _gf_arguments "${CONSUMER_ARGUMENTS}")
endif()

# Headers, archives and shared libraries all from CONSUMER_PREFIX, the test
# cache's SDK. CMAKE_PREFIX_PATH alone ranks below GUIForms_ROOT and
# GUIForms_DIR from the environment, and beside the user and system package
# registries and the system prefixes; another GUI.Forms found there (an
# older SDK installed on the machine) gave the drawing ABI consumer one
# tree's header and another's library. The package directory is named
# outright, and the configure checks where it found it.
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

if(NOT CONSUMER_STEP STREQUAL "build")
    set(_gf_package_dir "${CONSUMER_PREFIX}/lib/cmake/GUIForms")
    if(NOT EXISTS "${_gf_package_dir}/GUIFormsConfig.cmake")
        message(FATAL_ERROR "run_installed_consumer.cmake: no GUIFormsConfig.cmake in ${_gf_package_dir}")
    endif()
    file(REMOVE_RECURSE "${CONSUMER_BUILD}")
    file(MAKE_DIRECTORY "${CONSUMER_BUILD}")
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
endif()
if(CONSUMER_STEP STREQUAL "configure")
    return()
endif()

set(_gf_test_dir "${CONSUMER_BUILD}")
set(_gf_build_command "${CMAKE_COMMAND}" --build "${CONSUMER_BUILD}")
if(CONSUMER_STEP STREQUAL "build")
    # Only the named consumer's directory: Ninja names its targets
    # <directory>/all, a Makefile tree has a Makefile per directory, and any
    # other generator builds the tree, which holds only the consumers.
    set(_gf_test_dir "${CONSUMER_BUILD}/${CONSUMER_DIRECTORY}")
    if(NOT EXISTS "${CONSUMER_BUILD}/CMakeCache.txt")
        message(FATAL_ERROR "run_installed_consumer.cmake: ${CONSUMER_BUILD} is not configured "
                            "(the gui_forms_installed_consumers_configure fixture did not run)")
    endif()
    file(STRINGS "${CONSUMER_BUILD}/CMakeCache.txt" _gf_generator REGEX "^CMAKE_GENERATOR:")
    string(REGEX REPLACE "^CMAKE_GENERATOR:[A-Z]+=" "" _gf_generator "${_gf_generator}")
    if(_gf_generator MATCHES "Ninja")
        list(APPEND _gf_build_command --target "${CONSUMER_DIRECTORY}/all")
    elseif(_gf_generator MATCHES "Makefiles")
        set(_gf_build_command "${CMAKE_COMMAND}" --build "${_gf_test_dir}")
    endif()
endif()
list(APPEND _gf_build_command --parallel ${CONSUMER_JOBS})
set(_gf_test_command "${CMAKE_CTEST_COMMAND}" --test-dir "${_gf_test_dir}" --output-on-failure)
if(DEFINED CONSUMER_CONFIG AND NOT CONSUMER_CONFIG STREQUAL "")
    list(APPEND _gf_build_command --config "${CONSUMER_CONFIG}")
    list(APPEND _gf_test_command -C "${CONSUMER_CONFIG}")
endif()
_gf_consumer_step(build ${_gf_build_command})
_gf_consumer_step(tests ${_gf_test_command})
