# The `import gui_forms;` consumer (tests/module_consumer; gui_forms'
# examples/module_consumer until STXC audit J5): its own project, built
# against the test cache's installed SDK and run, as a program that imports
# the module is (the interface unit is compiled by the consumer's build, so
# it cannot come from the cache as an imported target). Only an SDK built
# with GUI_FORMS_BUILD_MODULE has the module (gui_forms cmake/Module.cmake;
# tools/ci_build.py builds it on macOS and Linux), and the consumer needs
# CMake 3.28 or later with Ninja.
set(_gf_installed_module_consumer OFF)
set(_gf_module_targets "${GUI_FORMS_TEST_CACHE_PREFIX}/lib/cmake/GUIForms/GUIFormsModuleTargets.cmake")
if(EXISTS "${_gf_module_targets}" AND NOT CMAKE_VERSION VERSION_LESS 3.28 AND CMAKE_GENERATOR MATCHES "Ninja")
    # Registered with the other installed consumers, sharing their one
    # configure (cmake/sections/installed_consumers.cmake).
    set(_gf_installed_module_consumer ON)
endif()
# The options the installed module hands its consumers' BMI compile carry
# none of GUI.Forms' warning, hardening or arithmetic options (gui_forms
# CMakeLists.txt and cmake/Hardening.cmake keep them to the toolkit's
# build). The consumer above fails on an exported -Werror only with a CMake
# that passes Clang an unused flag; this reads the export itself, on any
# CMake.
if(EXISTS "${_gf_module_targets}")
    add_test(NAME gui_forms_module_export_options
        COMMAND ${CMAKE_COMMAND}
            "-DCONSUMER_PREFIX=${GUI_FORMS_TEST_CACHE_PREFIX}"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_module_export_options.cmake)
    set_tests_properties(gui_forms_module_export_options PROPERTIES LABELS sdk)
endif()
