# The SDK-consumer link test: the tree installed into a temporary prefix, and
# tests/sdk_consumer built against that prefix alone, using every public
# component (the controls, a composite, an application font family, the
# drawing raster seam, the text masks with the prepared-text vocabulary, and
# the C ABI with gd_get_api_v0). A symbol the installed archives lack fails
# its link; the one-module SDK once shipped an empty TextMasks interface and
# an Application archive without the text masks (b68c80ecc, 2d4bb797b). The
# consumer is configured as this tree was, so the same compiler and flags
# link the archives. Only an installable tree registers it: a native host
# (Application), and no development prepared-text interface, whose install is
# refused. tools/verify_install.py --sdk-consumer runs the same consumer
# against a prefix built elsewhere.
if(TARGET gui_forms_application AND NOT GUI_FORMS_BUILD_PREPARED_TEXT)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        set(gui_forms_sdk_consumer_text_masks OFF)
        if(TARGET gui_forms_text_masks)
            set(gui_forms_sdk_consumer_text_masks ON)
        endif()
        set(gui_forms_sdk_consumer_c_abi OFF)
        if(TARGET gui_forms_abi)
            set(gui_forms_sdk_consumer_c_abi ON)
        endif()
        set(gui_forms_sdk_consumer_cmake_arguments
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
            "-DCMAKE_OSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}")
        # The Windows toolchain's own-runtime cache entries: without them the
        # consumer links the Microsoft runtime's default libraries
        # (winspool.lib, oldnames.lib), which the own runtime has not.
        foreach(_gf_setting IN ITEMS GUI_FORMS_MSVC_RUNTIME GUI_FORMS_OWN_RUNTIME_SOURCE
                                     GUI_FORMS_OWN_RUNTIME_PREFIX GUI_FORMS_LIBCXX_PREFIX)
            if(DEFINED CACHE{${_gf_setting}})
                list(APPEND gui_forms_sdk_consumer_cmake_arguments "-D${_gf_setting}=$CACHE{${_gf_setting}}")
            endif()
        endforeach()
        add_test(NAME gui_forms_sdk_consumer_link
            COMMAND ${Python3_EXECUTABLE} -B ${GUI_FORMS_SOURCE_DIR}/tools/sdk_consumer_link.py
                --prefix ${GUI_FORMS_TEST_CACHE_PREFIX}
                --scratch ${CMAKE_CURRENT_BINARY_DIR}/sdk-consumer-link
                --config $<CONFIG>
                --text-masks ${gui_forms_sdk_consumer_text_masks}
                --c-abi ${gui_forms_sdk_consumer_c_abi}
                -- ${gui_forms_sdk_consumer_cmake_arguments})
        # It installs the whole tree and builds a program; in the normal suite it
        # has the minute every test has (CMakeLists.txt), which it was under when
        # the cap came in (2026-11-29).
        # A tree without the text masks or the C ABI library proves less:
        # the tool says so and exits 77, which CTest reports as skipped
        # instead of passed (CI's tree builds the masks, tools/ci_build.py).
        set_tests_properties(gui_forms_sdk_consumer_link PROPERTIES TIMEOUT 60 LABELS sdk SKIP_RETURN_CODE 77)
    endif()
    # The paint contract consumer (tests/paint_contract_consumer; gui_forms'
    # examples/paint_contract until STXC audit J5, run only by hand through
    # tools/verify_install.py): its own project against the installed
    # prefix, with the Controls and Drawing components, configured as this
    # tree was, built and run.
    list(JOIN gui_forms_sdk_consumer_cmake_arguments "|" gui_forms_paint_contract_arguments)
    add_test(NAME gui_forms_paint_contract_consumer
        COMMAND ${CMAKE_COMMAND}
            "-DCONSUMER_SOURCE=${CMAKE_CURRENT_SOURCE_DIR}/tests/paint_contract_consumer"
            "-DCONSUMER_BUILD=${CMAKE_CURRENT_BINARY_DIR}/paint-contract-consumer"
            "-DCONSUMER_PREFIX=${GUI_FORMS_TEST_CACHE_PREFIX}"
            "-DCONSUMER_ARGUMENTS=${gui_forms_paint_contract_arguments}"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/run_installed_consumer.cmake)
    set_tests_properties(gui_forms_paint_contract_consumer PROPERTIES TIMEOUT 60 LABELS sdk)
endif()
