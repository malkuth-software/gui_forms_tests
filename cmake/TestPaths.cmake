# Run-time paths of the test programs (2026-12-01: a test bundle that runs
# anywhere). A test that reads a fixture, an asset or a program of the build
# names it by a compile definition; each such definition is made here, as a
# call of gui_forms::test_support::test_path (tests/support/test_paths.hpp)
# with a root, a path relative to that root, and the path this build has, so
# that the same program finds the file in the build tree, in a copied test
# bundle (tools/make_test_bundle.py) and under an environment override:
#
#   TESTS_SOURCE      this checkout                   GUI_FORMS_TESTS_ROOT
#   GUI_FORMS_SOURCE  the test cache's gui_forms tree GUI_FORMS_SOURCE_DIR
#   BUILD             the directory of the programs   GUI_FORMS_TEST_BUILD_DIR
#
# test_paths.hpp states the order of resolution. Before 2026-12-01 these
# definitions were the build's absolute paths, which a cross build running on
# another machine (Windows programs cross-built on a Mac) does not have, and
# which Windows does not take as absolute (no drive letter).
#
# Every root and relative path used is recorded; gui_forms_write_test_paths()
# writes them, with the roots and the directories of the cache's DLLs, to
# gui_forms_test_bundle_inputs.json in the build tree, which
# tools/make_test_bundle.py reads to know what a bundle must carry.

set_property(GLOBAL PROPERTY GUI_FORMS_TEST_PATH_RECORDS "")

# The host half of the rule (the running program's directory), which every
# program that resolves a test path links; its header is test_paths.hpp.
# cmake/TestRuntime.cmake folds it into the test runtime like the toolkit's
# libraries.
# Windows reads the program's name in UTF-16, which stays in a host file of
# its own (tools/std_rules.toml's host_paths).
if(WIN32)
    set(_gf_test_path_host_source "${PROJECT_SOURCE_DIR}/tests/support/windows_test_paths.cpp")
else()
    set(_gf_test_path_host_source "${PROJECT_SOURCE_DIR}/tests/support/test_paths.cpp")
endif()
add_library(gui_forms_test_path_support STATIC "${_gf_test_path_host_source}")
target_include_directories(gui_forms_test_path_support PUBLIC "${PROJECT_SOURCE_DIR}/tests")

# The absolute directory of root `root` (TESTS_SOURCE, GUI_FORMS_SOURCE or
# BUILD) in `result`, and its enumerator in `enumerator`.
function(_gui_forms_test_root root result enumerator)
    if(root STREQUAL "TESTS_SOURCE")
        set(${result} "${PROJECT_SOURCE_DIR}" PARENT_SCOPE)
        set(${enumerator} tests_source PARENT_SCOPE)
    elseif(root STREQUAL "GUI_FORMS_SOURCE")
        set(${result} "${GUI_FORMS_SOURCE_DIR}" PARENT_SCOPE)
        set(${enumerator} gui_forms_source PARENT_SCOPE)
    elseif(root STREQUAL "BUILD")
        set(${result} "${PROJECT_BINARY_DIR}" PARENT_SCOPE)
        set(${enumerator} build PARENT_SCOPE)
    else()
        message(FATAL_ERROR "gui_forms_test_paths: unknown root \"${root}\" "
                            "(TESTS_SOURCE, GUI_FORMS_SOURCE or BUILD)")
    endif()
endfunction()

# Records that a bundle must carry `relative` (a file or a directory) under
# root `root`; `relative` may hold generator expressions.
function(gui_forms_test_bundle_files root)
    _gui_forms_test_root(${root} directory enumerator)
    foreach(relative IN LISTS ARGN)
        set_property(GLOBAL APPEND PROPERTY GUI_FORMS_TEST_PATH_RECORDS "${root}|${relative}")
    endforeach()
endfunction()

# gui_forms_test_paths(<target> <root> <NAME> <relative> [<NAME> <relative>]...)
#
# Defines each NAME in target's sources as the test path of `relative` under
# root `root` (an empty `relative`, written "", names the root itself), and
# links target to gui_forms_test_path_support, whose include directory gives
# tests/support/test_paths.hpp, which each source that uses a NAME includes.
function(gui_forms_test_paths target root)
    _gui_forms_test_root(${root} directory enumerator)
    # Quoted, so that an empty relative path stays an element.
    set(pairs "${ARGN}")
    list(LENGTH pairs pair_count)
    math(EXPR odd "${pair_count} % 2")
    if(pair_count EQUAL 0 OR odd)
        message(FATAL_ERROR "gui_forms_test_paths(${target} ${root} ...): give NAME and relative path pairs")
    endif()
    math(EXPR last "${pair_count} - 1")
    foreach(index RANGE 0 ${last} 2)
        math(EXPR value_index "${index} + 1")
        list(GET pairs ${index} name)
        list(GET pairs ${value_index} relative)
        if(relative STREQUAL "")
            set(compiled "${directory}")
        else()
            set(compiled "${directory}/${relative}")
        endif()
        target_compile_definitions(${target} PRIVATE
            "${name}=::gui_forms::test_support::test_path(::gui_forms::test_support::TestRoot::${enumerator},\"${relative}\",\"${compiled}\")")
        if(NOT relative STREQUAL "")
            set_property(GLOBAL APPEND PROPERTY GUI_FORMS_TEST_PATH_RECORDS "${root}|${relative}")
        endif()
    endforeach()
    get_target_property(links ${target} LINK_LIBRARIES)
    if(NOT links OR NOT "gui_forms_test_path_support" IN_LIST links)
        # The property, not target_link_libraries: programs here use both of
        # its signatures, which may not be mixed on one target.
        set_property(TARGET ${target} APPEND PROPERTY LINK_LIBRARIES gui_forms_test_path_support)
    endif()
endfunction()

# gui_forms_test_program_path(<target> <NAME> <program target>)
#
# Defines NAME in target's sources as the test path of program target's file
# in the build's program directory (BUILD), and makes target depend on it.
# The program must write its file there (a target of this directory with no
# output directory of its own).
function(gui_forms_test_program_path target name program)
    gui_forms_test_paths(${target} BUILD ${name} "$<TARGET_FILE_NAME:${program}>")
    add_dependencies(${target} ${program})
endfunction()

# Writes gui_forms_test_bundle_inputs.json (see the top of this file). Call
# once, at the end of the top-level CMakeLists.txt, after every test path is
# defined; `dll_directories` lists the directories of the shared libraries
# the programs load.
function(gui_forms_write_test_paths dll_directories)
    get_property(records GLOBAL PROPERTY GUI_FORMS_TEST_PATH_RECORDS)
    list(REMOVE_DUPLICATES records)
    set(entries "")
    foreach(record IN LISTS records)
        string(FIND "${record}" "|" bar)
        string(SUBSTRING "${record}" 0 ${bar} root)
        math(EXPR start "${bar} + 1")
        string(SUBSTRING "${record}" ${start} -1 relative)
        list(APPEND entries "    {\"root\": \"${root}\", \"path\": \"${relative}\"}")
    endforeach()
    list(JOIN entries ",\n" entry_text)
    set(dll_entries "")
    foreach(dll_directory IN LISTS dll_directories)
        list(APPEND dll_entries "\"${dll_directory}\"")
    endforeach()
    list(JOIN dll_entries ", " dll_text)
    file(GENERATE OUTPUT "${PROJECT_BINARY_DIR}/gui_forms_test_bundle_inputs.json" CONTENT
"{
  \"schema\": \"gui_forms.test_bundle_inputs.v1\",
  \"roots\": {
    \"TESTS_SOURCE\": \"${PROJECT_SOURCE_DIR}\",
    \"GUI_FORMS_SOURCE\": \"${GUI_FORMS_SOURCE_DIR}\",
    \"BUILD\": \"${PROJECT_BINARY_DIR}\"
  },
  \"executable_suffix\": \"${CMAKE_EXECUTABLE_SUFFIX}\",
  \"dll_directories\": [${dll_text}],
  \"paths\": [
${entry_text}
  ]
}
")
endfunction()
