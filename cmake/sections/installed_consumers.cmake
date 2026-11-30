# The installed-SDK consumers (cmake/sections/module.cmake and
# cmake/sections/sdk_consumer.cmake say which this tree runs): each is its
# own project, built against the test cache's installed SDK and run. They
# share one configured tree (tests/installed_consumers): the fixture
# gui_forms_installed_consumers_configure configures it once (the compiler
# checks and the package search), and each test builds only its own
# directory of it and runs its tests.
#
# One resource lock keeps the configure and the three builds from running
# together: three consumer builds at once under ctest -j6 passed the minute
# every test has (module_consumer alone takes about 10 s). Each build uses
# GUI_FORMS_INSTALLED_CONSUMER_JOBS parallel jobs and reserves as many
# processors (PROCESSORS), so the rest of the suite is not starved either.
set(_gf_installed_consumers "")
if(_gf_installed_module_consumer)
    list(APPEND _gf_installed_consumers module_consumer)
endif()
if(_gf_installed_paint_consumer)
    list(APPEND _gf_installed_consumers paint_contract_consumer)
endif()
if(_gf_installed_sdk_consumer)
    list(APPEND _gf_installed_consumers sdk_consumer)
endif()
if(_gf_installed_consumers)
    set(GUI_FORMS_INSTALLED_CONSUMER_JOBS 2 CACHE STRING
        "Parallel jobs (and reserved processors) for each installed-consumer test's build")
    set(_gf_consumer_tree "${CMAKE_CURRENT_BINARY_DIR}/installed-consumers")
    set(_gf_consumer_lock gui_forms_installed_consumers)
    string(JOIN "," _gf_consumer_names ${_gf_installed_consumers})
    if(NOT DEFINED gui_forms_sdk_consumer_text_masks)
        set(gui_forms_sdk_consumer_text_masks OFF)
    endif()
    if(NOT DEFINED gui_forms_sdk_consumer_c_abi)
        set(gui_forms_sdk_consumer_c_abi OFF)
    endif()
    # Configured as this tree was, so the same compiler and flags link the
    # archives; install rules are skipped (nothing is installed from it).
    set(_gf_consumer_arguments
        "-G${CMAKE_GENERATOR}"
        "-DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
        "-DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}"
        "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}"
        "-DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
        "-DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}"
        "-DCMAKE_C_FLAGS=${CMAKE_C_FLAGS}"
        "-DCMAKE_CXX_FLAGS=${CMAKE_CXX_FLAGS}"
        "-DCMAKE_EXE_LINKER_FLAGS=${CMAKE_EXE_LINKER_FLAGS}"
        "-DCMAKE_OSX_SYSROOT=${CMAKE_OSX_SYSROOT}"
        "-DCMAKE_OSX_ARCHITECTURES=${CMAKE_OSX_ARCHITECTURES}"
        "-DCMAKE_OSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}"
        "-DCMAKE_SKIP_INSTALL_RULES=ON"
        "-DGUI_FORMS_INSTALLED_CONSUMERS=${_gf_consumer_names}"
        "-DGUI_FORMS_SDK_CONSUMER_FACE=${GUI_FORMS_SOURCE_DIR}/assets/fonts/Arimo-Regular.ttf"
        "-DGUI_FORMS_SDK_CONSUMER_TEXT_MASKS=${gui_forms_sdk_consumer_text_masks}"
        "-DGUI_FORMS_SDK_CONSUMER_C_ABI=${gui_forms_sdk_consumer_c_abi}")
    # The Windows toolchain's own-runtime cache entries: without them the
    # consumers link the Microsoft runtime's default libraries (winspool.lib,
    # oldnames.lib), which the own runtime has not.
    foreach(_gf_setting IN ITEMS GUI_FORMS_MSVC_RUNTIME GUI_FORMS_OWN_RUNTIME_SOURCE
                                 GUI_FORMS_OWN_RUNTIME_PREFIX GUI_FORMS_LIBCXX_PREFIX)
        if(DEFINED CACHE{${_gf_setting}})
            list(APPEND _gf_consumer_arguments "-D${_gf_setting}=$CACHE{${_gf_setting}}")
        endif()
    endforeach()
    list(JOIN _gf_consumer_arguments "|" _gf_consumer_joined)
    get_property(_gf_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    set(_gf_consumer_config "")
    if(_gf_multi_config)
        set(_gf_consumer_config "$<CONFIG>")
    endif()
    add_test(NAME gui_forms_installed_consumers_configure
        COMMAND ${CMAKE_COMMAND}
            -DCONSUMER_STEP=configure
            "-DCONSUMER_SOURCE=${CMAKE_CURRENT_SOURCE_DIR}/tests/installed_consumers"
            "-DCONSUMER_BUILD=${_gf_consumer_tree}"
            "-DCONSUMER_PREFIX=${GUI_FORMS_TEST_CACHE_PREFIX}"
            "-DCONSUMER_ARGUMENTS=${_gf_consumer_joined}"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/run_installed_consumer.cmake)
    set_tests_properties(gui_forms_installed_consumers_configure PROPERTIES
        TIMEOUT 60 LABELS sdk FIXTURES_SETUP gui_forms_installed_consumers RESOURCE_LOCK ${_gf_consumer_lock})
    set(_gf_consumer_tests "")
    if(_gf_installed_module_consumer)
        # It compiles the module's interface unit, the whole consumer surface.
        add_test(NAME gui_forms_module_consumer
            COMMAND ${CMAKE_COMMAND}
                -DCONSUMER_STEP=build
                "-DCONSUMER_BUILD=${_gf_consumer_tree}"
                -DCONSUMER_DIRECTORY=module_consumer
                "-DCONSUMER_JOBS=${GUI_FORMS_INSTALLED_CONSUMER_JOBS}"
                "-DCONSUMER_CONFIG=${_gf_consumer_config}"
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/run_installed_consumer.cmake)
        list(APPEND _gf_consumer_tests gui_forms_module_consumer)
    endif()
    if(_gf_installed_paint_consumer)
        add_test(NAME gui_forms_paint_contract_consumer
            COMMAND ${CMAKE_COMMAND}
                -DCONSUMER_STEP=build
                "-DCONSUMER_BUILD=${_gf_consumer_tree}"
                -DCONSUMER_DIRECTORY=paint_contract_consumer
                "-DCONSUMER_JOBS=${GUI_FORMS_INSTALLED_CONSUMER_JOBS}"
                "-DCONSUMER_CONFIG=${_gf_consumer_config}"
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/run_installed_consumer.cmake)
        list(APPEND _gf_consumer_tests gui_forms_paint_contract_consumer)
    endif()
    if(_gf_installed_sdk_consumer)
        add_test(NAME gui_forms_sdk_consumer_link
            COMMAND ${Python3_EXECUTABLE} -B ${GUI_FORMS_SOURCE_DIR}/tools/sdk_consumer_link.py
                --configured ${_gf_consumer_tree}
                --directory sdk_consumer
                --jobs ${GUI_FORMS_INSTALLED_CONSUMER_JOBS}
                "--config=${_gf_consumer_config}"
                --text-masks ${gui_forms_sdk_consumer_text_masks}
                --c-abi ${gui_forms_sdk_consumer_c_abi})
        # A tree without the text masks or the C ABI library proves less:
        # the tool says so and exits 77, which CTest reports as skipped
        # instead of passed (CI's tree builds the masks, tools/ci_build.py).
        set_tests_properties(gui_forms_sdk_consumer_link PROPERTIES SKIP_RETURN_CODE 77)
        list(APPEND _gf_consumer_tests gui_forms_sdk_consumer_link)
    endif()
    # The minute every test has (CMakeLists.txt); never raised (owner,
    # 2026-11-29): the shared configure and the lock keep each under it.
    set_tests_properties(${_gf_consumer_tests} PROPERTIES
        TIMEOUT 60 LABELS sdk FIXTURES_REQUIRED gui_forms_installed_consumers
        RESOURCE_LOCK ${_gf_consumer_lock} PROCESSORS ${GUI_FORMS_INSTALLED_CONSUMER_JOBS})
endif()
