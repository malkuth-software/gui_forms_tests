# Tests that open native windows which take focus, capture or activation fall
# in two groups, by what they need from the desktop:
# - `foreground`: a desktop of their own is enough. On a development machine
#   they run on a private desktop of the same window station (projects
#   tools/run_on_desktop.py), where nothing is ever foreground, so they never
#   take the user's foreground and may run in parallel, without a lock.
# - `input_desktop`: they need the desktop the user sees. The UI Automation
#   and MSAA clients (off the input desktop every UI Automation pattern call
#   waits 2 s inside UIAutomationCore) and the compositor probe (DWM does not
#   composite another desktop). They carry the desktop_foreground resource
#   lock, which serializes them within one ctest run; across ctest runs
#   (several workers on one machine) a launcher holds a machine-wide lock.
# Each group has a launcher, a CMake list run in front of the test executable
# (CMake 3.29 or later, for TEST_LAUNCHER). The cache value wins; when it is
# empty, the environment variable of the same name is read at every
# configure. For example:
#   GUI_FORMS_FOREGROUND_LAUNCHER="python;-B;D:/malkuth/projects/tools/run_on_desktop.py;--"
#   GUI_FORMS_INPUT_DESKTOP_LAUNCHER="python;-B;D:/malkuth/projects/tools/foreground_lock.py;--"
# CI leaves both empty: each runner has a desktop of its own.
set(GUI_FORMS_FOREGROUND_LAUNCHER "" CACHE STRING
    "Command that runs a foreground test on a private desktop (empty: the environment's, else none)")
set(GUI_FORMS_INPUT_DESKTOP_LAUNCHER "" CACHE STRING
    "Command that runs an input-desktop test under a machine-wide lock (empty: the environment's, else none)")
# Sets the TEST_LAUNCHER of test `test_name` (whose executable target has the
# same name) from cache variable `variable`, or from the environment variable
# of that name when the cache value is empty. A Gallery walk's shards run the
# walk's executable, so its launcher is set once, on that target.
function(gui_forms_desktop_launcher test_name variable)
    set(launcher "${${variable}}")
    if(NOT launcher)
        set(launcher "$ENV{${variable}}")
    endif()
    if(NOT launcher)
        return()
    endif()
    if(CMAKE_VERSION VERSION_LESS 3.29)
        message(FATAL_ERROR "${variable} needs CMake 3.29 or later (TEST_LAUNCHER)")
    endif()
    set_property(TARGET ${test_name} PROPERTY TEST_LAUNCHER ${launcher})
endfunction()
# The tests registered as `test_name`: itself, or the shards of a Gallery walk
# of that name, as gui_forms_add_gallery_walk_shards registered them
# (<name>_SHARD_TESTS). A name that is neither stops the configure, so that a
# test renamed or split never loses its label, lock and launcher unseen.
function(gui_forms_desktop_test_names test_name result)
    if(TEST ${test_name})
        set(${result} ${test_name} PARENT_SCOPE)
    elseif(${test_name}_SHARD_TESTS)
        set(${result} ${${test_name}_SHARD_TESTS} PARENT_SCOPE)
    else()
        message(FATAL_ERROR "${test_name} needs the desktop, but no test or Gallery walk of that name "
                            "is registered: name the test it became, or the condition it is built under "
                            "(cmake/sections/desktop_tests.cmake)")
    endif()
endfunction()
function(gui_forms_foreground_test test_name)
    gui_forms_desktop_test_names(${test_name} _gf_desktop_names)
    set_property(TEST ${_gf_desktop_names} APPEND PROPERTY LABELS foreground)
    gui_forms_desktop_launcher(${test_name} GUI_FORMS_FOREGROUND_LAUNCHER)
endfunction()
function(gui_forms_input_desktop_test test_name)
    gui_forms_desktop_test_names(${test_name} _gf_desktop_names)
    set_property(TEST ${_gf_desktop_names} APPEND PROPERTY LABELS input_desktop)
    set_property(TEST ${_gf_desktop_names} APPEND PROPERTY RESOURCE_LOCK desktop_foreground)
    gui_forms_desktop_launcher(${test_name} GUI_FORMS_INPUT_DESKTOP_LAUNCHER)
endfunction()
