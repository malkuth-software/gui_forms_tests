# The in-process test watchdog (hang watchdog layer A; owner, 2026-11-29:
# "a hang watchdog capability to kill builds early from within"; any test
# over 1 minute is a problem). tests/support/test_watchdog.hpp says what it
# does: armed before main, it ends a test program that runs past 60 s
# through GUI.Forms' fail-fast path, naming the program and its last phase.
#
# CMakeLists.txt includes this file before the test sections, so the option
# is known to main.cmake (which registers the watchdog's own tests);
# cmake/sections/runtime_and_runners.cmake calls
# gui_forms_link_tests_to_watchdog() after the shared runners are made.
#
# The watchdog calls gui_forms::detail::fail_fast, so it goes only where
# GUI.Forms' core is already linked: a program (or a shared runner) whose
# links reach gui_forms_core. Every other program links as before. It is an
# object library, linked as objects rather than from an archive, so the
# object that arms the watchdog is in every image that names it, and it is
# compiled once.
#
# GUI_FORMS_TEST_WATCHDOG (default ON) arms it. OFF still links it, so the
# tests that name their phases (watchdog_phase) link as before, but compiles
# it with GUI_FORMS_TEST_WATCHDOG_DISARMED=1: nothing arms, no thread
# starts, and the watchdog's own tests are not registered.
option(GUI_FORMS_TEST_WATCHDOG "Arm the in-process test watchdog (tests/support/test_watchdog.cpp: 60 s per test program, through GUI.Forms' fail-fast path) in every test program that links GUI.Forms' core" ON)

# Sets `result` to TRUE when `links` (a target's LINK_LIBRARIES) reach
# gui_forms_core through the targets' INTERFACE_LINK_LIBRARIES, FALSE
# otherwise. A library behind any generator expression other than
# $<LINK_ONLY:...> is not followed, so the answer errs towards no watchdog,
# never towards a program linking core that did not before.
function(gui_forms_test_watchdog_applies links result)
    set(${result} FALSE PARENT_SCOPE)
    if(NOT TARGET gui_forms_core)
        return()
    endif()
    set(pending ${links})
    set(seen "")
    while(TRUE)
        list(LENGTH pending remaining)
        if(remaining EQUAL 0)
            break()
        endif()
        list(POP_FRONT pending library)
        if(library MATCHES "^\\$<LINK_ONLY:([^$<>]+)>$")
            set(library "${CMAKE_MATCH_1}")
        endif()
        if(library MATCHES "[$<>]" OR library IN_LIST seen OR NOT TARGET "${library}")
            continue()
        endif()
        list(APPEND seen "${library}")
        if(library STREQUAL "gui_forms_core")
            set(${result} TRUE PARENT_SCOPE)
            return()
        endif()
        get_target_property(interface "${library}" INTERFACE_LINK_LIBRARIES)
        if(interface)
            list(APPEND pending ${interface})
        endif()
    endwhile()
endfunction()

# Builds gui_forms_test_watchdog and links it into the calling directory's
# test programs (executables named *_tests) and shared runners
# (gui_forms_test_runner_*) whose links reach gui_forms_core. Call once,
# after gui_forms_merge_test_programs() (a program merged into a runner is a
# launcher by then, with no links, and its runner takes the watchdog
# instead, as its registry expects) and before the directory's first-party
# options are applied (they then apply to the object library too).
function(gui_forms_link_tests_to_watchdog)
    if(NOT TARGET gui_forms_core)
        message(STATUS "Test programs: no test watchdog (the test cache has no gui_forms_core)")
        return()
    endif()
    add_library(gui_forms_test_watchdog OBJECT ${CMAKE_CURRENT_SOURCE_DIR}/tests/support/test_watchdog.cpp)
    # For the headers (gui_forms' src/core/failure/fail_fast.hpp and
    # STXlib's); every program that links the objects links core already.
    target_link_libraries(gui_forms_test_watchdog PRIVATE gui_forms_core)
    # The sanitizer trees run the same programs slower by design: there the
    # ceiling is 60 s times the tree's slowdown, the factors ctest's limits
    # use there (claude/ci-step-watchdog's CMakeLists.txt; keep them in step).
    if(_gf_tests_cache_kind STREQUAL "sanitize")
        set(slowdown 10)
    elseif(_gf_tests_cache_kind STREQUAL "tsan")
        set(slowdown 15)
    else()
        set(slowdown 1)
    endif()
    target_compile_definitions(gui_forms_test_watchdog PRIVATE GUI_FORMS_TEST_WATCHDOG_SLOWDOWN=${slowdown})
    set(state "armed, ceiling 60 s x ${slowdown}")
    if(NOT GUI_FORMS_TEST_WATCHDOG)
        target_compile_definitions(gui_forms_test_watchdog PRIVATE GUI_FORMS_TEST_WATCHDOG_DISARMED=1)
        set(state "disarmed: GUI_FORMS_TEST_WATCHDOG=OFF")
    endif()
    get_property(directory_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    set(watched 0)
    foreach(target IN LISTS directory_targets)
        get_target_property(target_type ${target} TYPE)
        if(NOT target_type STREQUAL "EXECUTABLE")
            continue()
        endif()
        if(NOT target MATCHES "_tests$" AND NOT target MATCHES "^gui_forms_test_runner_")
            continue()
        endif()
        get_target_property(links ${target} LINK_LIBRARIES)
        if(NOT links)
            continue()
        endif()
        gui_forms_test_watchdog_applies("${links}" applies)
        if(NOT applies)
            continue()
        endif()
        # The property, not target_link_libraries: programs here use both of
        # its signatures, which may not be mixed on one target.
        set_property(TARGET ${target} APPEND PROPERTY LINK_LIBRARIES gui_forms_test_watchdog)
        math(EXPR watched "${watched} + 1")
    endforeach()
    message(STATUS "Test programs: ${watched} programs and runners link the test watchdog, ${state} (cmake/TestWatchdog.cmake)")
endfunction()
