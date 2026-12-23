# The Gallery-wide accessibility walks run in shards (owner, 2026-11-29:
# "if any test goes over 1 minute this is a problem"): the AT-SPI walk
# (cmake/sections/linux_accessibility.cmake), the MSAA and UI Automation
# walks (cmake/sections/windows_application.cmake) and the rendered contrast
# check (cmake/sections/window_guidelines.cmake), each shard under the
# suite's 60 s cap (and its scaled limit in the sanitizer trees), instead of
# one test with a sanitizer-tree limit of 900 or 3600 s.
#
# A walk covers the pages that show the control set: every page of the
# Gallery's Controls program, and each page of its Graphics program that the
# registry (manifests/controls.json) places a control on. Each program's
# pages are walked by an executable of their own, built from the same source
# (gui_forms_add_graphics_walk_program). The Controls walk has
# GUI_FORMS_GALLERY_WALK_SHARDS page shards and one shard for its second
# window; the Graphics walk has GUI_FORMS_GRAPHICS_WALK_SHARDS page shards.
#
# Shard K of N takes the pages at positions [P*(K-1)/N, P*K/N) of its
# program's P walked pages (tests/gallery_walk_shards.py and
# tests/support/gallery_walk_shards.hpp), so a page added to a program, or a
# control placed on a Graphics page, lands in a shard by itself.
# gui_forms_accessibility_gallery_walk_shards_check (registered in
# CMakeLists.txt after the sections that register walks) checks that the
# shards hold every walked page exactly once and that each walk registered
# all of them.
#
# Measured whole walks, release trees: AT-SPI 12 s (linux-x64 CI,
# 2026-11-24), MSAA about 10 s, UI Automation about 49 s (2026-10-20); the
# sanitizer tree took 340 s (MSAA) and 741 s to over 1800 s (UI Automation).
# Twelve shards: at six, the longest AT-SPI shard took 39 s of its 45 s
# budget and the longest UI Automation shard 54 s of 60 (2026-12-22). Three
# Graphics shards: two pages each, fewer than a Controls shard holds.
include_guard(GLOBAL)

set(GUI_FORMS_GALLERY_WALK_SHARDS 12)
set(GUI_FORMS_GRAPHICS_WALK_SHARDS 3)

# The tree's slowdown, as CMakeLists.txt scales ctest's limits and
# cmake/TestWatchdog.cmake the in-process watchdog: the Python walk reads it
# (GUI_FORMS_TEST_SLOWDOWN) to time its own watchdog under ctest's limit.
if(_gf_tests_cache_kind STREQUAL "sanitize")
    set(_gf_gallery_walk_slowdown 10)
elseif(_gf_tests_cache_kind STREQUAL "tsan")
    set(_gf_gallery_walk_slowdown 15)
else()
    set(_gf_gallery_walk_slowdown 1)
endif()

# gui_forms_add_graphics_walk_program(<target> <controls target>)
#
# Builds <target> from <controls target>'s sources and settings, hosting the
# Graphics program instead of the Controls program
# (tests/support/gallery_walk_program.hpp): it links gui_forms_gallery_graphics
# in gui_forms_gallery_controls' place and defines
# GUI_FORMS_GALLERY_WALK_GRAPHICS. Call it after <controls target>'s last
# setting.
function(gui_forms_add_graphics_walk_program target controls)
    get_target_property(_gf_walk_sources ${controls} SOURCES)
    add_executable(${target} ${_gf_walk_sources})
    foreach(_gf_walk_property IN ITEMS COMPILE_DEFINITIONS COMPILE_OPTIONS COMPILE_FEATURES INCLUDE_DIRECTORIES
                                       LINK_OPTIONS MACOSX_BUNDLE)
        get_target_property(_gf_walk_value ${controls} ${_gf_walk_property})
        if(NOT _gf_walk_value STREQUAL "_gf_walk_value-NOTFOUND")
            set_property(TARGET ${target} PROPERTY ${_gf_walk_property} "${_gf_walk_value}")
        endif()
    endforeach()
    get_target_property(_gf_walk_links ${controls} LINK_LIBRARIES)
    if(NOT "gui_forms_gallery_controls" IN_LIST _gf_walk_links)
        message(FATAL_ERROR "gui_forms_add_graphics_walk_program: ${controls} links no gui_forms_gallery_controls")
    endif()
    list(TRANSFORM _gf_walk_links REPLACE "^gui_forms_gallery_controls$" "gui_forms_gallery_graphics")
    set_property(TARGET ${target} PROPERTY LINK_LIBRARIES "${_gf_walk_links}")
    target_compile_definitions(${target} PRIVATE GUI_FORMS_GALLERY_WALK_GRAPHICS=1)
endfunction()

# gui_forms_add_gallery_walk_shards(<name> PROGRAM controls SECOND <second> COMMAND <command> <arguments>...)
# gui_forms_add_gallery_walk_shards(<name> PROGRAM graphics COMMAND <command> <arguments>...)
#
# Registers <name>_shard_1 .. <name>_shard_N, each running the command with
# "--shard K/N" appended (N is the program's shard count, above), and for the
# Controls program <name>_<second> with "--shard <second>". Every
# shard gets the label gallery_accessibility (`ctest -LE
# gallery_accessibility` skips the walks), the skip code 77 and the tree's
# slowdown in its environment; no shard sets a limit of its own, so each has
# the suite's 60 s cap. Sets <name>_SHARD_TESTS in the caller's scope to the
# names, for further properties.
function(gui_forms_add_gallery_walk_shards name)
    cmake_parse_arguments(PARSE_ARGV 1 _gf_walk "" "PROGRAM;SECOND" "COMMAND")
    if(NOT _gf_walk_COMMAND)
        message(FATAL_ERROR "gui_forms_add_gallery_walk_shards(${name}) needs a COMMAND")
    endif()
    if(_gf_walk_PROGRAM STREQUAL "controls" AND _gf_walk_SECOND)
        set(_gf_walk_count ${GUI_FORMS_GALLERY_WALK_SHARDS})
        set_property(GLOBAL APPEND PROPERTY GUI_FORMS_GALLERY_WALKS "${name}:${_gf_walk_SECOND}")
    elseif(_gf_walk_PROGRAM STREQUAL "graphics" AND NOT _gf_walk_SECOND)
        set(_gf_walk_count ${GUI_FORMS_GRAPHICS_WALK_SHARDS})
        set_property(GLOBAL APPEND PROPERTY GUI_FORMS_GRAPHICS_WALKS "${name}")
    else()
        message(FATAL_ERROR "gui_forms_add_gallery_walk_shards(${name}) needs PROGRAM controls with a SECOND window, or PROGRAM graphics without one")
    endif()
    set(_gf_walk_tests "")
    foreach(_gf_walk_index RANGE 1 ${_gf_walk_count})
        add_test(NAME ${name}_shard_${_gf_walk_index}
                 COMMAND ${_gf_walk_COMMAND} --shard ${_gf_walk_index}/${_gf_walk_count})
        list(APPEND _gf_walk_tests ${name}_shard_${_gf_walk_index})
    endforeach()
    if(_gf_walk_SECOND)
        add_test(NAME ${name}_${_gf_walk_SECOND} COMMAND ${_gf_walk_COMMAND} --shard ${_gf_walk_SECOND})
        list(APPEND _gf_walk_tests ${name}_${_gf_walk_SECOND})
    endif()
    set_property(TEST ${_gf_walk_tests} APPEND PROPERTY LABELS gallery_accessibility)
    set_property(TEST ${_gf_walk_tests} APPEND PROPERTY ENVIRONMENT
        "GUI_FORMS_TEST_SLOWDOWN=${_gf_gallery_walk_slowdown}")
    set_tests_properties(${_gf_walk_tests} PROPERTIES SKIP_RETURN_CODE 77)
    set(${name}_SHARD_TESTS ${_gf_walk_tests} PARENT_SCOPE)
endfunction()

# Registers gui_forms_accessibility_gallery_walk_shards_check: on every
# platform, tests/gallery_walk_shards.py checks against this build's
# Gallery page tables and registry (demo/gallery_page_specs.hpp and
# manifests/controls.json in the cache's source tree) that each program's
# shards hold every walked page exactly once and none is empty, and that
# each walk registered so far has all its shards among the tests registered
# so far. CMakeLists.txt calls it after the sections that register walks.
function(gui_forms_add_gallery_walk_shards_check)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(NOT Python3_EXECUTABLE)
        return()
    endif()
    get_property(_gf_walks GLOBAL PROPERTY GUI_FORMS_GALLERY_WALKS)
    get_property(_gf_graphics_walks GLOBAL PROPERTY GUI_FORMS_GRAPHICS_WALKS)
    get_property(_gf_registered DIRECTORY PROPERTY TESTS)
    set(_gf_walk_arguments "")
    set(_gf_walk_names ${_gf_graphics_walks})
    foreach(_gf_walk IN LISTS _gf_walks)
        list(APPEND _gf_walk_arguments --walk ${_gf_walk})
        string(REGEX REPLACE ":.*$" "" _gf_walk_name "${_gf_walk}")
        list(APPEND _gf_walk_names ${_gf_walk_name})
    endforeach()
    foreach(_gf_walk IN LISTS _gf_graphics_walks)
        list(APPEND _gf_walk_arguments --graphics-walk ${_gf_walk})
    endforeach()
    set(_gf_shard_tests "")
    foreach(_gf_test IN LISTS _gf_registered)
        foreach(_gf_walk_name IN LISTS _gf_walk_names)
            string(FIND "${_gf_test}" "${_gf_walk_name}_" _gf_at)
            if(_gf_at EQUAL 0)
                list(APPEND _gf_shard_tests ${_gf_test})
            endif()
        endforeach()
    endforeach()
    list(REMOVE_DUPLICATES _gf_shard_tests)
    add_test(NAME gui_forms_accessibility_gallery_walk_shards_check
             COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tests/gallery_walk_shards.py
                     --specs ${GUI_FORMS_SOURCE_DIR}/demo/gallery_page_specs.hpp
                     --registry ${GUI_FORMS_SOURCE_DIR}/manifests/controls.json
                     --shards ${GUI_FORMS_GALLERY_WALK_SHARDS}
                     --graphics-shards ${GUI_FORMS_GRAPHICS_WALK_SHARDS}
                     ${_gf_walk_arguments}
                     --tests ${_gf_shard_tests})
endfunction()
