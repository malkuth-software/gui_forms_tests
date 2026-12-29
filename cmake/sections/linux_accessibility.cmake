# The accessibility service adapter is independently testable without a renderer.
# Stage A on Linux: a real AT-SPI client (tests/linux_accessibility_client.py)
# drives the fixture over D-Bus inside its own session bus with the AT-SPI bus
# launcher and registry. It runs under the system Python, which carries
# PyGObject and the Atspi typelib (not a toolcache Python earlier on PATH).
# On CI a missing prerequisite fails the test; elsewhere the client reports
# the platform as unsupported with ctest's skip code, 77.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_program(GUI_FORMS_SYSTEM_PYTHON3 NAMES python3 PATHS /usr/bin /usr/local/bin NO_DEFAULT_PATH)
    if(NOT GUI_FORMS_SYSTEM_PYTHON3)
        find_program(GUI_FORMS_SYSTEM_PYTHON3 NAMES python3)
    endif()
    set(gui_forms_linux_accessibility_test_ready OFF)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(GUI_FORMS_TEST_ATK QUIET IMPORTED_TARGET atk atk-bridge-2.0 gio-2.0)
        find_package(X11 QUIET)
        if(TARGET PkgConfig::GUI_FORMS_TEST_ATK AND TARGET X11::X11)
            add_executable(gui_forms_linux_accessibility_fixture
                tests/linux_accessibility_fixture.cpp
                ${GUI_FORMS_SOURCE_DIR}/src/surface/linux/accessibility/linux_accessibility.cpp
                ${GUI_FORMS_SOURCE_DIR}/src/surface/linux/application/linux_event_wait.cpp
                ${GUI_FORMS_SOURCE_DIR}/src/surface/linux/services/x11_foreign_window.cpp)
            target_link_libraries(gui_forms_linux_accessibility_fixture PRIVATE
                gui_forms_controls gui_forms_core PkgConfig::GUI_FORMS_TEST_ATK X11::X11)
            set(gui_forms_linux_accessibility_test_ready ON)
            # The same fixture on GUI.Forms' own AT-SPI bridge
            # (GUI_FORMS_LINUX_ACCESSIBILITY=atspi), where STXlib has its
            # D-Bus client: the same client walk, so the two bridges answer
            # it alike before ATK is dropped.
            if(TARGET stxlib::dbus)
                add_executable(gui_forms_linux_accessibility_atspi_fixture
                    tests/linux_accessibility_fixture.cpp
                    ${GUI_FORMS_SOURCE_DIR}/src/surface/linux/accessibility/atspi_bridge.cpp
                    ${GUI_FORMS_SOURCE_DIR}/src/host/linux/accessibility/atspi_mapping.cpp
                    ${GUI_FORMS_SOURCE_DIR}/src/surface/linux/services/linux_desktop_bus.cpp
                    ${GUI_FORMS_SOURCE_DIR}/src/surface/linux/application/linux_event_wait.cpp
                    ${GUI_FORMS_SOURCE_DIR}/src/surface/linux/services/x11_foreign_window.cpp)
                target_compile_definitions(gui_forms_linux_accessibility_atspi_fixture PRIVATE
                    GUI_FORMS_LINUX_DBUS=1 GUI_FORMS_LINUX_ACCESSIBILITY_ATSPI=1)
                target_link_libraries(gui_forms_linux_accessibility_atspi_fixture PRIVATE
                    gui_forms_controls gui_forms_core stxlib::dbus PkgConfig::GUI_FORMS_TEST_ATK X11::X11)
            endif()
        endif()
    endif()
    if(NOT GUI_FORMS_SYSTEM_PYTHON3)
        if("$ENV{CI}" STREQUAL "true")
            message(FATAL_ERROR "The Linux accessibility test needs python3 on CI")
        endif()
        message(STATUS "Linux accessibility test: unsupported (no python3)")
    elseif(gui_forms_linux_accessibility_test_ready)
        add_test(NAME gui_forms_linux_accessibility_tests
                 COMMAND ${GUI_FORMS_SYSTEM_PYTHON3} -B
                         ${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_accessibility_client.py
                         $<TARGET_FILE:gui_forms_linux_accessibility_fixture>)
    else()
        add_test(NAME gui_forms_linux_accessibility_tests
                 COMMAND ${GUI_FORMS_SYSTEM_PYTHON3} -B
                         ${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_accessibility_client.py
                         --unsupported "ATK, atk-bridge-2.0 or X11 development files were not found")
    endif()
    if(TEST gui_forms_linux_accessibility_tests)
        set_tests_properties(gui_forms_linux_accessibility_tests PROPERTIES
            SKIP_RETURN_CODE 77)
    endif()
    if(TARGET gui_forms_linux_accessibility_atspi_fixture AND GUI_FORMS_SYSTEM_PYTHON3)
        add_test(NAME gui_forms_linux_accessibility_atspi_tests
                 COMMAND ${GUI_FORMS_SYSTEM_PYTHON3} -B
                         ${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_accessibility_client.py
                         $<TARGET_FILE:gui_forms_linux_accessibility_atspi_fixture>)
        set_tests_properties(gui_forms_linux_accessibility_atspi_tests PROPERTIES SKIP_RETURN_CODE 77)
        # The bridge's signature table against the registry's introspection
        # and at-spi2-core's interface XML, and every served method's reply
        # against the table (tests/atspi_introspection_client.py).
        add_test(NAME gui_forms_atspi_introspection_tests
                 COMMAND ${GUI_FORMS_SYSTEM_PYTHON3} -B
                         ${CMAKE_CURRENT_SOURCE_DIR}/tests/atspi_introspection_client.py
                         $<TARGET_FILE:gui_forms_linux_accessibility_atspi_fixture>)
        set_tests_properties(gui_forms_atspi_introspection_tests PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)
    endif()
    # A-L2: the whole Gallery through AT-SPI (every stock control's node and
    # default action). The Gallery model exists only with
    # GUI_FORMS_BUILD_GALLERY_MODEL, which the test cache sets; without it
    # there is no Gallery to publish and the test is not configured. It runs
    # in shards, each with the suite's 60 s cap (cmake/GalleryWalkShards.cmake;
    # the whole walk took 12 s on linux-x64 CI): page shards for each of the
    # Gallery's two programs and the supplement window's, each with a bus and
    # a fixture of its own, then
    # gui_forms_linux_accessibility_gallery_summary, which accounts every
    # registry type from the shards' results. `ctest -LE gallery_accessibility`
    # skips them all.
    if(gui_forms_linux_accessibility_test_ready AND GUI_FORMS_SYSTEM_PYTHON3 AND TARGET gui_forms_gallery_controls)
        add_executable(gui_forms_linux_accessibility_gallery_fixture
            tests/linux_accessibility_gallery_fixture.cpp
            ${GUI_FORMS_SOURCE_DIR}/src/surface/linux/accessibility/linux_accessibility.cpp
            ${GUI_FORMS_SOURCE_DIR}/src/surface/linux/application/linux_event_wait.cpp
            ${GUI_FORMS_SOURCE_DIR}/src/surface/linux/services/x11_foreign_window.cpp)
        target_include_directories(gui_forms_linux_accessibility_gallery_fixture PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR})
        target_link_libraries(gui_forms_linux_accessibility_gallery_fixture PRIVATE
            gui_forms_gallery_controls gui_forms_host_headless PkgConfig::GUI_FORMS_TEST_ATK X11::X11)
        set(_gf_atspi_gallery_results ${CMAKE_CURRENT_BINARY_DIR}/linux_accessibility_gallery)
        gui_forms_add_gallery_walk_shards(gui_forms_linux_accessibility_gallery_tests PROGRAM controls SECOND supplement
            COMMAND ${GUI_FORMS_SYSTEM_PYTHON3} -B
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_accessibility_gallery_client.py
                    $<TARGET_FILE:gui_forms_linux_accessibility_gallery_fixture>
                    ${GUI_FORMS_SOURCE_DIR}/manifests/controls.json
                    ${_gf_atspi_gallery_results} controls)
        gui_forms_add_graphics_walk_program(gui_forms_linux_accessibility_graphics_fixture
            gui_forms_linux_accessibility_gallery_fixture)
        gui_forms_add_gallery_walk_shards(gui_forms_linux_accessibility_graphics_tests PROGRAM graphics
            COMMAND ${GUI_FORMS_SYSTEM_PYTHON3} -B
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_accessibility_gallery_client.py
                    $<TARGET_FILE:gui_forms_linux_accessibility_graphics_fixture>
                    ${GUI_FORMS_SOURCE_DIR}/manifests/controls.json
                    ${_gf_atspi_gallery_results} graphics)
        # The run token: written before any shard starts (each shard copies
        # it into its results), so the summary reads only this run's files.
        add_test(NAME gui_forms_linux_accessibility_gallery_run
                 COMMAND ${GUI_FORMS_SYSTEM_PYTHON3} -B
                         ${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_accessibility_gallery_client.py
                         --new-run ${_gf_atspi_gallery_results})
        set_property(TEST gui_forms_linux_accessibility_gallery_run APPEND PROPERTY LABELS gallery_accessibility)
        set_tests_properties(gui_forms_linux_accessibility_gallery_run PROPERTIES
            FIXTURES_SETUP gui_forms_atspi_gallery_run)
        set_tests_properties(${gui_forms_linux_accessibility_gallery_tests_SHARD_TESTS}
            ${gui_forms_linux_accessibility_graphics_tests_SHARD_TESTS} PROPERTIES
            FIXTURES_SETUP gui_forms_atspi_gallery_walk FIXTURES_REQUIRED gui_forms_atspi_gallery_run)
        add_test(NAME gui_forms_linux_accessibility_gallery_summary
                 COMMAND ${GUI_FORMS_SYSTEM_PYTHON3} -B
                         ${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_accessibility_gallery_client.py
                         --summarize ${GUI_FORMS_SOURCE_DIR}/manifests/controls.json
                         ${_gf_atspi_gallery_results} ${GUI_FORMS_GALLERY_WALK_SHARDS}
                         ${GUI_FORMS_GRAPHICS_WALK_SHARDS})
        set_property(TEST gui_forms_linux_accessibility_gallery_summary APPEND PROPERTY LABELS gallery_accessibility)
        set_tests_properties(gui_forms_linux_accessibility_gallery_summary PROPERTIES
            SKIP_RETURN_CODE 77 FIXTURES_REQUIRED "gui_forms_atspi_gallery_run;gui_forms_atspi_gallery_walk")
        # The same walk on GUI.Forms' own AT-SPI bridge, beside the ATK one:
        # its own fixture, results and test fixtures, so both run in one ctest.
        if(TARGET stxlib::dbus)
            add_executable(gui_forms_linux_accessibility_atspi_gallery_fixture
                tests/linux_accessibility_gallery_fixture.cpp
                ${GUI_FORMS_SOURCE_DIR}/src/surface/linux/accessibility/atspi_bridge.cpp
                ${GUI_FORMS_SOURCE_DIR}/src/host/linux/accessibility/atspi_mapping.cpp
                ${GUI_FORMS_SOURCE_DIR}/src/surface/linux/services/linux_desktop_bus.cpp
                ${GUI_FORMS_SOURCE_DIR}/src/surface/linux/application/linux_event_wait.cpp
                ${GUI_FORMS_SOURCE_DIR}/src/surface/linux/services/x11_foreign_window.cpp)
            target_include_directories(gui_forms_linux_accessibility_atspi_gallery_fixture PRIVATE
                ${CMAKE_CURRENT_SOURCE_DIR})
            target_compile_definitions(gui_forms_linux_accessibility_atspi_gallery_fixture PRIVATE
                GUI_FORMS_LINUX_DBUS=1 GUI_FORMS_LINUX_ACCESSIBILITY_ATSPI=1)
            target_link_libraries(gui_forms_linux_accessibility_atspi_gallery_fixture PRIVATE
                gui_forms_gallery_controls gui_forms_host_headless stxlib::dbus PkgConfig::GUI_FORMS_TEST_ATK X11::X11)
            set(_gf_atspi_own_gallery_results ${CMAKE_CURRENT_BINARY_DIR}/linux_accessibility_atspi_gallery)
            gui_forms_add_gallery_walk_shards(gui_forms_linux_accessibility_atspi_gallery_tests PROGRAM controls SECOND supplement
                COMMAND ${GUI_FORMS_SYSTEM_PYTHON3} -B
                        ${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_accessibility_gallery_client.py
                        $<TARGET_FILE:gui_forms_linux_accessibility_atspi_gallery_fixture>
                        ${GUI_FORMS_SOURCE_DIR}/manifests/controls.json
                        ${_gf_atspi_own_gallery_results} controls)
            gui_forms_add_graphics_walk_program(gui_forms_linux_accessibility_atspi_graphics_fixture
                gui_forms_linux_accessibility_atspi_gallery_fixture)
            gui_forms_add_gallery_walk_shards(gui_forms_linux_accessibility_atspi_graphics_tests PROGRAM graphics
                COMMAND ${GUI_FORMS_SYSTEM_PYTHON3} -B
                        ${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_accessibility_gallery_client.py
                        $<TARGET_FILE:gui_forms_linux_accessibility_atspi_graphics_fixture>
                        ${GUI_FORMS_SOURCE_DIR}/manifests/controls.json
                        ${_gf_atspi_own_gallery_results} graphics)
            add_test(NAME gui_forms_linux_accessibility_atspi_gallery_run
                     COMMAND ${GUI_FORMS_SYSTEM_PYTHON3} -B
                             ${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_accessibility_gallery_client.py
                             --new-run ${_gf_atspi_own_gallery_results})
            set_property(TEST gui_forms_linux_accessibility_atspi_gallery_run APPEND PROPERTY LABELS gallery_accessibility)
            set_tests_properties(gui_forms_linux_accessibility_atspi_gallery_run PROPERTIES
                FIXTURES_SETUP gui_forms_own_atspi_gallery_run)
            set_tests_properties(${gui_forms_linux_accessibility_atspi_gallery_tests_SHARD_TESTS}
                ${gui_forms_linux_accessibility_atspi_graphics_tests_SHARD_TESTS} PROPERTIES
                FIXTURES_SETUP gui_forms_own_atspi_gallery_walk FIXTURES_REQUIRED gui_forms_own_atspi_gallery_run)
            add_test(NAME gui_forms_linux_accessibility_atspi_gallery_summary
                     COMMAND ${GUI_FORMS_SYSTEM_PYTHON3} -B
                             ${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_accessibility_gallery_client.py
                             --summarize ${GUI_FORMS_SOURCE_DIR}/manifests/controls.json
                             ${_gf_atspi_own_gallery_results} ${GUI_FORMS_GALLERY_WALK_SHARDS}
                             ${GUI_FORMS_GRAPHICS_WALK_SHARDS})
            set_property(TEST gui_forms_linux_accessibility_atspi_gallery_summary APPEND PROPERTY LABELS
                gallery_accessibility)
            set_tests_properties(gui_forms_linux_accessibility_atspi_gallery_summary PROPERTIES
                SKIP_RETURN_CODE 77
                FIXTURES_REQUIRED "gui_forms_own_atspi_gallery_run;gui_forms_own_atspi_gallery_walk")
        endif()
    endif()
endif()
