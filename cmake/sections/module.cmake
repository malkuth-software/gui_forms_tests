# The `import gui_forms;` consumer (tests/module_consumer; gui_forms'
# examples/module_consumer until STXC audit J5): its own project, built
# against the test cache's installed SDK and run, as a program that imports
# the module is (the interface unit is compiled by the consumer's build, so
# it cannot come from the cache as an imported target). Only an SDK built
# with GUI_FORMS_BUILD_MODULE has the module (gui_forms cmake/Module.cmake;
# tools/ci_build.py builds it on macOS and Linux), and the consumer needs
# CMake 3.28 or later with Ninja.
set(_gf_module_targets "${GUI_FORMS_TEST_CACHE_PREFIX}/lib/cmake/GUIForms/GUIFormsModuleTargets.cmake")
if(EXISTS "${_gf_module_targets}" AND NOT CMAKE_VERSION VERSION_LESS 3.28 AND CMAKE_GENERATOR MATCHES "Ninja")
    set(_gf_module_consumer_arguments
        "-G${CMAKE_GENERATOR}"
        "-DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
        "-DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}"
        "-DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
        "-DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}"
        "-DCMAKE_CXX_FLAGS=${CMAKE_CXX_FLAGS}"
        "-DCMAKE_EXE_LINKER_FLAGS=${CMAKE_EXE_LINKER_FLAGS}"
        "-DCMAKE_OSX_SYSROOT=${CMAKE_OSX_SYSROOT}"
        "-DCMAKE_OSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}")
    list(JOIN _gf_module_consumer_arguments "|" _gf_module_consumer_joined)
    add_test(NAME gui_forms_module_consumer
        COMMAND ${CMAKE_COMMAND}
            "-DCONSUMER_SOURCE=${CMAKE_CURRENT_SOURCE_DIR}/tests/module_consumer"
            "-DCONSUMER_BUILD=${CMAKE_CURRENT_BINARY_DIR}/module-consumer"
            "-DCONSUMER_PREFIX=${GUI_FORMS_TEST_CACHE_PREFIX}"
            "-DCONSUMER_ARGUMENTS=${_gf_module_consumer_joined}"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/run_installed_consumer.cmake)
    # It compiles the module's interface unit, the whole consumer surface.
    set_tests_properties(gui_forms_module_consumer PROPERTIES TIMEOUT 1200 LABELS sdk)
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
