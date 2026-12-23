# The Gallery-wide accessibility walks run in shards (owner, 2026-11-29:
# "if any test goes over 1 minute this is a problem"): the AT-SPI walk
# (cmake/sections/linux_accessibility.cmake) and the MSAA and UI Automation
# walks (cmake/sections/windows_application.cmake) each register
# GUI_FORMS_GALLERY_WALK_SHARDS page shards and one shard for their second
# window, each under the suite's 60 s cap (and its scaled limit in the
# sanitizer trees), instead of one test with a sanitizer-tree limit of 900
# or 3600 s.
#
# Shard K of N takes the pages at positions [P*(K-1)/N, P*K/N) of the
# Controls program's P pages (tests/gallery_walk_shards.py and
# tests/support/gallery_walk_shards.hpp), so a page added to that program
# lands in a shard by itself. gui_forms_gallery_walk_shards_check (registered
# at the end of CMakeLists.txt, where every test is known) checks that the
# shards hold every page exactly once and that each walk registered all of
# them.
#
# Measured whole walks, release trees: AT-SPI 12 s (linux-x64 CI,
# 2026-11-24), MSAA about 10 s, UI Automation about 49 s (2026-10-20); the
# sanitizer tree took 340 s (MSAA) and 741 s to over 1800 s (UI Automation).
# Twelve shards: at six, the longest AT-SPI shard took 39 s of its 45 s
# budget and the longest UI Automation shard 54 s of 60 (2026-12-22).
include_guard(GLOBAL)

set(GUI_FORMS_GALLERY_WALK_SHARDS 12)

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

# gui_forms_add_gallery_walk_shards(<name> <second> COMMAND <command> <arguments>...)
#
# Registers <name>_shard_1 .. <name>_shard_N, each running the command with
# "--shard K/N" appended, and <name>_<second> with "--shard <second>". Every
# shard gets the label gallery_accessibility (`ctest -LE
# gallery_accessibility` skips the walks), the skip code 77 and the tree's
# slowdown in its environment; no shard sets a limit of its own, so each has
# the suite's 60 s cap. Sets <name>_SHARD_TESTS in the caller's scope to the
# names, for further properties.
function(gui_forms_add_gallery_walk_shards name second)
    cmake_parse_arguments(PARSE_ARGV 2 _gf_walk "" "" "COMMAND")
    if(NOT _gf_walk_COMMAND)
        message(FATAL_ERROR "gui_forms_add_gallery_walk_shards(${name}) needs a COMMAND")
    endif()
    set(_gf_walk_tests "")
    foreach(_gf_walk_index RANGE 1 ${GUI_FORMS_GALLERY_WALK_SHARDS})
        add_test(NAME ${name}_shard_${_gf_walk_index}
                 COMMAND ${_gf_walk_COMMAND} --shard ${_gf_walk_index}/${GUI_FORMS_GALLERY_WALK_SHARDS})
        list(APPEND _gf_walk_tests ${name}_shard_${_gf_walk_index})
    endforeach()
    add_test(NAME ${name}_${second} COMMAND ${_gf_walk_COMMAND} --shard ${second})
    list(APPEND _gf_walk_tests ${name}_${second})
    set_property(TEST ${_gf_walk_tests} APPEND PROPERTY LABELS gallery_accessibility)
    set_property(TEST ${_gf_walk_tests} APPEND PROPERTY ENVIRONMENT
        "GUI_FORMS_TEST_SLOWDOWN=${_gf_gallery_walk_slowdown}")
    set_tests_properties(${_gf_walk_tests} PROPERTIES SKIP_RETURN_CODE 77)
    set_property(GLOBAL APPEND PROPERTY GUI_FORMS_GALLERY_WALKS "${name}:${second}")
    set(${name}_SHARD_TESTS ${_gf_walk_tests} PARENT_SCOPE)
endfunction()

# Registers gui_forms_accessibility_gallery_walk_shards_check: on every
# platform, tests/gallery_walk_shards.py checks against this build's
# Gallery page list (demo/gallery_page_specs.hpp in the cache's source tree)
# that the shards hold every page exactly once and none is empty, and that
# each walk registered so far has all its shards among the tests registered
# so far. CMakeLists.txt calls it after the sections that register walks.
function(gui_forms_add_gallery_walk_shards_check)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(NOT Python3_EXECUTABLE)
        return()
    endif()
    get_property(_gf_walks GLOBAL PROPERTY GUI_FORMS_GALLERY_WALKS)
    get_property(_gf_registered DIRECTORY PROPERTY TESTS)
    set(_gf_walk_arguments "")
    foreach(_gf_walk IN LISTS _gf_walks)
        list(APPEND _gf_walk_arguments --walk ${_gf_walk})
    endforeach()
    set(_gf_shard_tests "")
    foreach(_gf_test IN LISTS _gf_registered)
        foreach(_gf_walk IN LISTS _gf_walks)
            string(REPLACE ":" ";" _gf_walk_parts "${_gf_walk}")
            list(GET _gf_walk_parts 0 _gf_walk_name)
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
                     --shards ${GUI_FORMS_GALLERY_WALK_SHARDS}
                     ${_gf_walk_arguments}
                     --tests ${_gf_shard_tests})
endfunction()
