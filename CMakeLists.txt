cmake_minimum_required(VERSION 3.25)
# GUI.Forms' tests (owner, 2026-10-29 and 2026-11-17: the tests live apart
# from the library). They never compile GUI.Forms: they link the libraries of
# the test cache that gui_forms.lock names (gui_forms tools/test_cache.py),
# through imported targets of the same names, so editing a test recompiles
# that test alone.
#
# Configure through tools/ci_tests.py, which fetches the cache and passes
# GUI_FORMS_TEST_CACHE, the toolchain file and the settings the cache was
# built with; by hand:
#   python3 tools/fetch_test_cache.py            (prints the cache directory)
#   cmake -S . -B build -G Ninja -C <cache>/settings.cmake -DGUI_FORMS_TEST_CACHE=<cache>
project(GUIFormsTests LANGUAGES C CXX)
# The compilation database: tools/api_reference.py (target
# gui_forms_api_reference) takes its flags from one unit in it. On unless
# turned off by name: a normal variable, so it holds over an older cache's
# empty CMAKE_EXPORT_COMPILE_COMMANDS:BOOL= entry.
if(NOT DEFINED CMAKE_EXPORT_COMPILE_COMMANDS OR "${CMAKE_EXPORT_COMPILE_COMMANDS}" STREQUAL "")
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
endif()
if(APPLE)
    enable_language(OBJCXX)
endif()

set(GUI_FORMS_TEST_CACHE "" CACHE PATH "The unpacked gui_forms test cache (tools/fetch_test_cache.py)")
if(NOT EXISTS "${GUI_FORMS_TEST_CACHE}/GUIFormsTestCache.cmake")
    message(FATAL_ERROR "GUI_FORMS_TEST_CACHE must name an unpacked gui_forms test cache "
                        "(tools/fetch_test_cache.py prints one); it is \"${GUI_FORMS_TEST_CACHE}\"")
endif()
file(READ "${GUI_FORMS_TEST_CACHE}/manifest.json" _gf_tests_manifest)
string(JSON _gf_tests_cache_compiler GET "${_gf_tests_manifest}" cxx_compiler_version)
string(JSON _gf_tests_cache_commit GET "${_gf_tests_manifest}" commit)
string(JSON _gf_tests_cache_platform GET "${_gf_tests_manifest}" platform)
string(JSON _gf_tests_cache_kind GET "${_gf_tests_manifest}" kind)
# The tests link the cache's static archives: the compiler must be the one
# that built them.
if(NOT CMAKE_CXX_COMPILER_VERSION STREQUAL _gf_tests_cache_compiler)
    message(FATAL_ERROR "The test cache was built with Clang ${_gf_tests_cache_compiler}; this configure "
                        "uses ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
endif()
message(STATUS "GUI.Forms test cache: ${_gf_tests_cache_commit} ${_gf_tests_cache_platform} (${_gf_tests_cache_kind})")
include("${GUI_FORMS_TEST_CACHE}/GUIFormsTestCache.cmake")

# The tests that reach into gui_forms' private sources include them from the
# root of the gui_forms tree ("src/...", "demo/...", "lab/..."), which the
# cache carries as its source tree.
include_directories("${GUI_FORMS_SOURCE_DIR}")

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Register the hostile-macro conformance objects as tests
# (cmake/HostileMacroConformance.cmake). OFF until they have passed on every
# host; CI builds them in one job, allowed to fail, until then.
option(GUI_FORMS_HOSTILE_MACRO_TESTS "Run the hostile-macro conformance compiles as tests" OFF)
# The tests whose form header the form compiler generates at build time
# (gui_forms_add_form). The state-machine gate turns them off: it parses
# sources syntax-only and builds only generated headers.
# Every compile warning in a test, a fixture or a lab fails its build
# (owner, 2026-11-17); ci_tests.py keeps going past failures, so one build
# lists them all.
option(GUI_FORMS_TESTS_WARNINGS_AS_ERRORS "Compile the tests with -Werror" ON)
option(GUI_FORMS_BUILD_GENERATED_FORM_TESTS "Build the tests that generate a form header at build time" ON)

# The functions the tests call that gui_forms defines (from the cache's
# source tree): forms and controls, themes, PE tables and the
# localizable-literal plugin; the fuzz-test functions are this tree's
# (cmake/FuzzTargets.cmake). The plugin is the one gui_forms built (its path
# is the cache's); this configure does not build it again.
# The build-time tools those functions run (gui_forms cmake/HostTools.cmake,
# from the cache's source): a cross-built cache's form compiler is a target
# program, so a cross build runs the native build's, GUI_FORMS_HOST_TOOLS_DIR
# (recorded in the cache's settings; ci_tests.py takes it from the
# environment when set). A missing tool stops the configure.
if(EXISTS "${GUI_FORMS_SOURCE_DIR}/cmake/HostTools.cmake")
    include("${GUI_FORMS_SOURCE_DIR}/cmake/HostTools.cmake")
elseif(CMAKE_CROSSCOMPILING)
    message(FATAL_ERROR "This test cache's gui_forms has no cmake/HostTools.cmake, so a cross build cannot run "
                        "its form compiler: pack the cache from a gui_forms with it")
else()
    set(GUI_FORMS_USE_HOST_TOOLS OFF)
endif()
include("${GUI_FORMS_SOURCE_DIR}/cmake/GUIFormsForms.cmake")
include("${GUI_FORMS_SOURCE_DIR}/cmake/GUIFormsThemes.cmake")
include(cmake/FuzzTargets.cmake)
include("${GUI_FORMS_SOURCE_DIR}/cmake/PeTables.cmake")
set(_gf_tests_plugin_path "${GUI_FORMS_LOCALIZABLE_PLUGIN_PATH}")
set(_gf_tests_plugin "${GUI_FORMS_LOCALIZABLE_PLUGIN}")
set(_gf_tests_effects_verified "${GUI_FORMS_EFFECTS_VERIFIED}")
set(GUI_FORMS_LOCALIZABLE_PLUGIN OFF)
include("${GUI_FORMS_SOURCE_DIR}/cmake/LocalizablePlugin.cmake")
set(GUI_FORMS_LOCALIZABLE_PLUGIN "${_gf_tests_plugin}")
set(GUI_FORMS_LOCALIZABLE_PLUGIN_PATH "${_gf_tests_plugin_path}")
set(GUI_FORMS_EFFECTS_VERIFIED "${_gf_tests_effects_verified}")
# LocalizablePlugin.cmake's functions read the plugin and the verification
# from global properties, which the include above set from its own (empty)
# plugin: they take the cache's plugin back too.
set_property(GLOBAL PROPERTY GUI_FORMS_LOCALIZABLE_PLUGIN_PATH "${_gf_tests_plugin_path}")
set_property(GLOBAL PROPERTY GUI_FORMS_EFFECTS_VERIFIED "${_gf_tests_effects_verified}")

enable_testing()

# The run-time paths of fixtures, assets and child programs, which the test
# programs resolve wherever they run (cmake/TestPaths.cmake).
include(cmake/TestPaths.cmake)

# The in-process test watchdog's option and rule (cmake/TestWatchdog.cmake);
# cmake/sections/runtime_and_runners.cmake links it.
include(cmake/TestWatchdog.cmake)

# The tests, in the order gui_forms' CMakeLists.txt defined them; each
# section was cut from it (or from the cmake module named) on 2026-11-17.
include(cmake/sections/desktop_launchers.cmake)
# A high-integrity cache (gui_forms cmake/HighIntegrity.cmake) leaves out
# entries the suite calls: its tree runs the high-integrity tests alone.
if(GUI_FORMS_HIGH_INTEGRITY)
    include(cmake/sections/high_integrity.cmake)
    include(cmake/sections/first_party_options.cmake)
    return()
endif()
# A guest cache (gui_forms cmake/Guest.cmake) is its own configuration: its
# tree runs the guest tests alone.
if(GUI_FORMS_GUEST)
    include(cmake/sections/guest.cmake)
    include(cmake/sections/first_party_options.cmake)
    return()
endif()
include(cmake/sections/font_pack.cmake)                # cmake/FontPack.cmake
include(cmake/sections/module.cmake)                   # cmake/Module.cmake
include(cmake/sections/windows_drawing_probe.cmake)
include(cmake/sections/macos_live_resize_probe.cmake)
include(cmake/sections/font_metrics_differential.cmake)
include(cmake/GalleryWalkShards.cmake)                 # the Gallery walks' programs and shards
include(cmake/sections/main.cmake)
include(cmake/sections/audio.cmake)                    # cmake/Audio.cmake
include(cmake/sections/audio_fuzz.cmake)
include(cmake/sections/application_text.cmake)         # cmake/ApplicationText.cmake
include(cmake/sections/c_abi.cmake)                    # cmake/CAbi.cmake
include(cmake/sections/high_integrity.cmake)
include(cmake/sections/linux_accessibility.cmake)
include(cmake/sections/windows_application.cmake)
include(cmake/sections/window_guidelines.cmake)       # the Gallery's rendered text contrast
gui_forms_add_gallery_walk_shards_check()
include(cmake/sections/windows_swizzle.cmake)
include(cmake/sections/sdk_consumer.cmake)
include(cmake/sections/installed_consumers.cmake)  # module and SDK consumers, one configure
include(cmake/sections/c_abi_1.cmake)                  # cmake/CAbi.cmake: the c_abi label
include(cmake/sections/function_trace.cmake)        # gui_forms cmake/FunctionTrace.cmake
include(cmake/sections/test_areas.cmake)
include(cmake/sections/runtime_and_runners.cmake)
include(cmake/sections/first_party_options.cmake)
include(cmake/sections/reference_arithmetic_warning.cmake)
include(cmake/sections/precompiled_header.cmake)
include(cmake/sections/reference_labels.cmake)
include(cmake/sections/desktop_tests.cmake)
include(cmake/sections/benchmarks.cmake)
include(cmake/sections/kernel_lab.cmake)
include(cmake/sections/fuzzers.cmake)

# The gui_forms tools a test runs from the cache's source tree find this
# checkout (its consumer projects, probes and generated sources) through
# GUI_FORMS_TESTS_ROOT (gui_forms tools/tests_checkout.py); a test script
# finds gui_forms' tools in the cache's source tree through GUI_FORMS_SOURCE_DIR.
# On macOS the window-host tests (label area_host) share the one desktop:
# they order windows front, take key focus and capture the screen, so two at
# once (ctest --parallel, as CI runs) take each other's focus or front place
# (macos_message_dialog_key, macos_compositor_probe and
# macos_damage_rectangles failed that way, and pass one at a time). They take
# the desktop_foreground lock the desktop launchers take; X11 tests each have
# their own Xvfb display.
#
# On Windows a test finds the cache's DLLs (gui_forms_abi1.dll and any other
# shared library the cache imports) through PATH, since nothing stages them
# beside the test programs: CTest prepends each one's directory, the cache's
# bin directory (Shadow, 2026-11-23, question 3).
set(_gf_tests_dll_directories "")
if(WIN32)
    get_property(_gf_tests_imported DIRECTORY PROPERTY IMPORTED_TARGETS)
    foreach(_gf_tests_target IN LISTS _gf_tests_imported)
        get_target_property(_gf_tests_type ${_gf_tests_target} TYPE)
        if(_gf_tests_type STREQUAL "SHARED_LIBRARY")
            foreach(_gf_tests_property IN ITEMS IMPORTED_LOCATION IMPORTED_LOCATION_RELEASE IMPORTED_LOCATION_NOCONFIG)
                get_target_property(_gf_tests_location ${_gf_tests_target} ${_gf_tests_property})
                if(_gf_tests_location)
                    get_filename_component(_gf_tests_directory "${_gf_tests_location}" DIRECTORY)
                    list(APPEND _gf_tests_dll_directories "${_gf_tests_directory}")
                endif()
            endforeach()
        endif()
    endforeach()
    list(REMOVE_DUPLICATES _gf_tests_dll_directories)
endif()
# Every test ends within a minute (owner, 2026-11-29: "if any test goes over
# 1 minute this is a problem"): a test's own TIMEOUT above the cap comes down
# to it, and a test without one gets it, so a hang fails in a minute with its
# name (ctest's "***Timeout") instead of holding the job to its limit, as
# gui_forms_automation_attach_tests held the Windows job for 100 minutes
# (gui_forms_tests#11). The slowest test under the cap took 50.5 s
# (gui_forms_abi_csharp on Windows). A TIMEOUT written in the sections is a
# normal-suite limit, at most 60 s: tools/check_test_registration.py refuses
# a larger one that its SLOW_TESTS does not list with a reason.
set(_gf_tests_cap_seconds 60)
# The sanitizer trees run the same programs slower by design: there each
# test's limit is its normal one times the tree's slowdown (ASan with UBSan
# about 2 to 3 times on most tests, ThreadSanitizer 5 to 15; the factors leave
# room above that), or the GUI_FORMS_SANITIZER_TIMEOUT a test that measured
# more names. Before 2026-11-29 a sanitize run had no limit for a test without
# a TIMEOUT. The profile cache's workloads do not run through ctest.
if(_gf_tests_cache_kind STREQUAL "sanitize")
    set(_gf_tests_slowdown 10)
elseif(_gf_tests_cache_kind STREQUAL "tsan")
    set(_gf_tests_slowdown 15)
else()
    set(_gf_tests_slowdown 1)
endif()
# The optimisation divergence job (tools/divergence/divergence_builds.py)
# builds the suite at -O0 too, and gives all three of its builds the same
# slowdown, so a limit cannot end a test in one build and not another.
# 1 (no change) everywhere else.
set(GUI_FORMS_DIVERGENCE_SLOWDOWN 1 CACHE STRING "The divergence job's test limit factor (1: none)")
if(_gf_tests_slowdown EQUAL 1 AND GUI_FORMS_DIVERGENCE_SLOWDOWN GREATER 1)
    set(_gf_tests_divergence_slowdown ${GUI_FORMS_DIVERGENCE_SLOWDOWN})
else()
    set(_gf_tests_divergence_slowdown 1)
endif()
get_property(_gf_tests_all DIRECTORY PROPERTY TESTS)
foreach(_gf_tests_one IN LISTS _gf_tests_all)
    get_test_property(${_gf_tests_one} TIMEOUT _gf_tests_timeout)
    if(NOT _gf_tests_timeout OR _gf_tests_timeout GREATER _gf_tests_cap_seconds)
        set(_gf_tests_limit ${_gf_tests_cap_seconds})
    else()
        set(_gf_tests_limit ${_gf_tests_timeout})
    endif()
    if(NOT _gf_tests_divergence_slowdown EQUAL 1)
        math(EXPR _gf_tests_limit "${_gf_tests_limit} * ${_gf_tests_divergence_slowdown}")
    endif()
    if(NOT _gf_tests_slowdown EQUAL 1)
        math(EXPR _gf_tests_limit "${_gf_tests_limit} * ${_gf_tests_slowdown}")
        get_test_property(${_gf_tests_one} GUI_FORMS_SANITIZER_TIMEOUT _gf_tests_sanitizer_timeout)
        if(_gf_tests_sanitizer_timeout)
            set(_gf_tests_limit ${_gf_tests_sanitizer_timeout})
        endif()
    endif()
    set_property(TEST ${_gf_tests_one} PROPERTY TIMEOUT ${_gf_tests_limit})
    foreach(_gf_tests_directory IN LISTS _gf_tests_dll_directories)
        set_property(TEST ${_gf_tests_one} APPEND PROPERTY ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${_gf_tests_directory}")
    endforeach()
    set_property(TEST ${_gf_tests_one} APPEND PROPERTY ENVIRONMENT
        "GUI_FORMS_TESTS_ROOT=${CMAKE_CURRENT_SOURCE_DIR}" "GUI_FORMS_SOURCE_DIR=${GUI_FORMS_SOURCE_DIR}"
        # No attach endpoint per test process (MCP 1.0.5): every GUI.Forms
        # program listens for attach by default, and a suite run would make
        # a socket or pipe for each. The attach tests open their endpoints
        # directly and do not read this.
        "GUI_FORMS_MCP_ATTACH=0")
    if(APPLE)
        get_test_property(${_gf_tests_one} LABELS _gf_tests_labels)
        if(_gf_tests_labels AND "area_host" IN_LIST _gf_tests_labels)
            set_property(TEST ${_gf_tests_one} APPEND PROPERTY RESOURCE_LOCK desktop_foreground)
        endif()
    endif()
endforeach()

# What a test bundle carries (cmake/TestPaths.cmake), and the step that lays
# one out: a folder of the programs, the DLLs they load, the build's themes
# and the fixtures, with a manifest of the tests and a runner, that runs from
# any folder on any machine of the target platform
# (tools/make_test_bundle.py; `cmake --build <build> --target
# gui_forms_test_bundle` writes <build>/test_bundle).
gui_forms_write_test_paths("${_gf_tests_dll_directories}")
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_custom_target(gui_forms_test_bundle
        COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tools/make_test_bundle.py"
                --build "${CMAKE_CURRENT_BINARY_DIR}" --output "${CMAKE_CURRENT_BINARY_DIR}/test_bundle"
                --ctest "${CMAKE_CTEST_COMMAND}" --replace
        COMMENT "Laying out the test bundle in ${CMAKE_CURRENT_BINARY_DIR}/test_bundle"
        VERBATIM)
endif()

# Nothing here is compiled with -fstx-trace without the trace runtime: not by
# a directory option or flag the cache carries, nor by a target of this tree
# or of the cache (gui_forms cmake/FunctionTrace.cmake). After the last target.
if(EXISTS "${GUI_FORMS_SOURCE_DIR}/cmake/FunctionTrace.cmake")
    include("${GUI_FORMS_SOURCE_DIR}/cmake/FunctionTrace.cmake")
    gui_forms_check_function_trace("${CMAKE_CURRENT_SOURCE_DIR}")
endif()
