enable_testing()
# The cached gui_forms_lamp_keys names its legend font by the absolute path of
# the tree that built it (GUI_FORMS_LEGEND_FONT, GUI.Forms' CI workspace), which
# no other machine has; the legend test builds the same program from the cache's
# source, as GUI.Forms does, naming the font the cache carries. The program's
# source is gui_forms', so its path stays compiled in (cmake/TestPaths.cmake
# cannot reach it); gui_forms at 22198c923 reads the face from the embedded
# font pack and no longer uses the definition.
if(TARGET gui_forms_lamp_keys)
    add_executable(gui_forms_tests_lamp_keys
        "${GUI_FORMS_SOURCE_DIR}/tools/industrial_surfaces/lamp_keys.cpp"
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    target_link_libraries(gui_forms_tests_lamp_keys PRIVATE gui_drawing_skia gui_forms_core)
    target_compile_definitions(gui_forms_tests_lamp_keys PRIVATE
        GUI_FORMS_LEGEND_FONT="${GUI_FORMS_SOURCE_DIR}/assets/fonts/PortsmouthMono.ttf")
    add_test(NAME gui_forms_lamp_keys_legend_tests COMMAND gui_forms_tests_lamp_keys --legend-test)
endif()
if(TARGET gui_forms_text_masks_impl)
    add_executable(gui_forms_text_mask_cost_probe EXCLUDE_FROM_ALL tests/text_mask_cost_probe.cpp)
    target_link_libraries(gui_forms_text_mask_cost_probe PRIVATE gui_forms_text_masks_impl)
    add_executable(gui_forms_text_mask_native_tests tests/text_mask_native_tests.cpp)
    target_link_libraries(gui_forms_text_mask_native_tests PRIVATE
        gui_forms_text_masks_impl stxlib::algorithms)
    add_test(NAME gui_forms_text_mask_native_tests
        COMMAND gui_forms_text_mask_native_tests "${GUI_FORMS_SOURCE_DIR}/assets/fonts"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/fonts/amiri/Amiri-Regular.ttf")
    set_tests_properties(gui_forms_text_mask_native_tests PROPERTIES TIMEOUT 30)
    add_executable(gui_forms_text_mask_wrapping_tests tests/text_mask_wrapping_tests.cpp)
    target_link_libraries(gui_forms_text_mask_wrapping_tests PRIVATE gui_forms_text_masks_impl)
    add_test(NAME gui_forms_text_mask_wrapping_tests
        COMMAND gui_forms_text_mask_wrapping_tests "${GUI_FORMS_SOURCE_DIR}/assets/fonts"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/fonts/amiri/Amiri-Regular.ttf")
    set_tests_properties(gui_forms_text_mask_wrapping_tests PROPERTIES TIMEOUT 30)
    add_executable(gui_forms_text_mask_lifecycle_tests tests/text_mask_lifecycle_tests.cpp)
    target_link_libraries(gui_forms_text_mask_lifecycle_tests PRIVATE gui_forms_text_masks_impl)
    add_test(NAME gui_forms_text_mask_lifecycle_tests
        COMMAND gui_forms_text_mask_lifecycle_tests "${GUI_FORMS_SOURCE_DIR}/assets/fonts")
    set_tests_properties(gui_forms_text_mask_lifecycle_tests PROPERTIES TIMEOUT 30)
    # Here for the text mask allocators; it holds every family's rules.
    add_executable(gui_forms_allocator_family_tests tests/allocator_family_tests.cpp)
    target_link_libraries(gui_forms_allocator_family_tests PRIVATE gui_forms_text_masks_impl stxlib::boundary)
    add_test(NAME gui_forms_allocator_family_tests
        COMMAND gui_forms_allocator_family_tests "${GUI_FORMS_SOURCE_DIR}/assets/fonts")
    set_tests_properties(gui_forms_allocator_family_tests PROPERTIES TIMEOUT 30)
endif()
if(TARGET gui_forms_prepared_text_impl)
    add_executable(gui_forms_prepared_window_input_tests tests/prepared_window_input_tests.cpp)
    target_link_libraries(gui_forms_prepared_window_input_tests PRIVATE gui_forms_core)
    add_test(NAME gui_forms_prepared_window_input_tests COMMAND gui_forms_prepared_window_input_tests)
    add_executable(gui_forms_prepared_window_batch_tests tests/prepared_window_batch_tests.cpp)
    target_link_libraries(gui_forms_prepared_window_batch_tests PRIVATE gui_forms_core)
    add_test(NAME gui_forms_prepared_window_batch_tests COMMAND gui_forms_prepared_window_batch_tests)
    add_executable(gui_forms_prepared_window_shape_tests tests/prepared_window_shape_tests.cpp)
    target_link_libraries(gui_forms_prepared_window_shape_tests PRIVATE gui_forms_prepared_text_impl gui_forms_text_engine stxlib::algorithms)
    add_test(NAME gui_forms_prepared_window_shape_tests
        COMMAND gui_forms_prepared_window_shape_tests "${GUI_FORMS_SOURCE_DIR}/assets/fonts")
    add_executable(gui_forms_prepared_window_session_tests tests/prepared_window_session_tests.cpp)
    target_link_libraries(gui_forms_prepared_window_session_tests PRIVATE gui_forms_prepared_text_impl gui_forms_text_engine)
    add_test(NAME gui_forms_prepared_window_session_tests
        COMMAND gui_forms_prepared_window_session_tests "${GUI_FORMS_SOURCE_DIR}/assets/fonts")
    set_tests_properties(gui_forms_prepared_window_session_tests PROPERTIES TIMEOUT 60)
    add_executable(gui_forms_prepared_text_service_tests tests/prepared_text_service_tests.cpp)
    target_link_libraries(gui_forms_prepared_text_service_tests PRIVATE gui_forms_prepared_text_impl)
    add_test(NAME gui_forms_prepared_text_service_tests
        COMMAND gui_forms_prepared_text_service_tests "${GUI_FORMS_SOURCE_DIR}/assets/fonts")
    # Prepared text's and the text engine's blocks: none from the program's operator new, none from a
    # finished ManagedThread run's arena.
    add_executable(gui_forms_prepared_text_allocation_tests tests/prepared_text_allocation_tests.cpp)
    target_link_libraries(gui_forms_prepared_text_allocation_tests PRIVATE
        gui_forms_prepared_text_impl gui_forms_text_engine stxlib::boundary)
    add_test(NAME gui_forms_prepared_text_allocation_tests
        COMMAND gui_forms_prepared_text_allocation_tests "${GUI_FORMS_SOURCE_DIR}/assets/fonts")
    set_tests_properties(gui_forms_prepared_text_allocation_tests PROPERTIES TIMEOUT 30)
    add_executable(gui_forms_prepared_text_raster_tests tests/prepared_text_raster_tests.cpp)
    target_link_libraries(gui_forms_prepared_text_raster_tests PRIVATE gui_forms_prepared_text_impl)
    add_test(NAME gui_forms_prepared_text_raster_tests
        COMMAND gui_forms_prepared_text_raster_tests "${GUI_FORMS_SOURCE_DIR}/assets/fonts")
    if(TARGET gui_forms_skia)
        add_executable(gui_forms_prepared_text_skia_tests tests/prepared_text_skia_tests.cpp)
        target_link_libraries(gui_forms_prepared_text_skia_tests PRIVATE
            gui_forms_skia gui_forms_prepared_text_impl stx_skia::stx_skia)
        add_test(NAME gui_forms_prepared_text_skia_tests
            COMMAND gui_forms_prepared_text_skia_tests "${GUI_FORMS_SOURCE_DIR}/assets/fonts")
        set_tests_properties(gui_forms_prepared_text_skia_tests PROPERTIES TIMEOUT 30)
        # draw_prepared_text as a glyphs item: read back, drawn from the
        # payload, and reported stale per batch item (R1 stage 1).
        add_executable(gui_forms_prepared_glyphs_item_tests tests/prepared_glyphs_item_tests.cpp)
        target_link_libraries(gui_forms_prepared_glyphs_item_tests PRIVATE
            gui_forms_skia gui_forms_prepared_text_impl stx_skia::stx_skia)
        add_test(NAME gui_forms_prepared_glyphs_item_tests
            COMMAND gui_forms_prepared_glyphs_item_tests "${GUI_FORMS_SOURCE_DIR}/assets/fonts")
        set_tests_properties(gui_forms_prepared_glyphs_item_tests PROPERTIES TIMEOUT 30)
    endif()
    add_executable(gui_forms_prepared_display_tests tests/prepared_display_tests.cpp)
    target_link_libraries(gui_forms_prepared_display_tests PRIVATE gui_forms_prepared_text_impl)
    add_test(NAME gui_forms_prepared_display_tests
        COMMAND gui_forms_prepared_display_tests "${GUI_FORMS_SOURCE_DIR}/assets/fonts")
endif()
add_executable(gui_forms_cursor_interaction_tests tests/cursor_interaction_tests.cpp)
target_link_libraries(gui_forms_cursor_interaction_tests PRIVATE gui_forms_core)
add_test(NAME cursor_interaction COMMAND gui_forms_cursor_interaction_tests)
add_executable(gui_forms_audio_loop_scheduler_tests
    tests/audio/audio_loop_scheduler_tests.cpp
    ${GUI_FORMS_SOURCE_DIR}/src/audio/loop_transport/scheduler.cpp)
target_include_directories(gui_forms_audio_loop_scheduler_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/src/audio/loop_transport)
target_compile_features(gui_forms_audio_loop_scheduler_tests PRIVATE cxx_std_20)
add_test(NAME gui_forms_audio_loop_scheduler_tests COMMAND gui_forms_audio_loop_scheduler_tests)
# Every GUI.Forms window class takes the program's icon: no Windows source
# names the generic icon outside windows_program_icon.hpp (any host reads
# the sources).
add_test(NAME gui_forms_windows_no_stock_class_icon
         COMMAND ${CMAKE_COMMAND} -DSOURCE=${GUI_FORMS_SOURCE_DIR}
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/windows_program_icon/no_stock_class_icon.cmake)
# Every node field the Linux Gallery clients read is one the fixture's report
# writes (any host reads the sources).
if(Python3_Interpreter_FOUND)
    add_test(NAME gui_forms_gallery_report_fields_check
             COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tests/gallery_report_fields_check.py
                     --writer ${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_accessibility_gallery_session.hpp
                     --readers ${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_accessibility_gallery_client.py)
endif()
if(WIN32)
    # A window's class icon is the executable's icon group 1 when it has one
    # (program_icon.rc gives this executable one), at the system's and a
    # monitor's DPI sizes. No UNICODE here, on purpose: the header is shared
    # by the host and its includers, and must compile under either
    # character set.
    add_executable(gui_forms_windows_program_icon_tests tests/windows_program_icon_tests.cpp
                   tests/windows_program_icon/program_icon.rc)
    target_compile_features(gui_forms_windows_program_icon_tests PRIVATE cxx_std_20)
    target_link_libraries(gui_forms_windows_program_icon_tests PRIVATE user32 gdi32)
    add_test(NAME gui_forms_windows_program_icon_tests COMMAND gui_forms_windows_program_icon_tests)
    add_executable(gui_forms_windows_message_queue_tests tests/windows_message_queue_tests.cpp)
    target_include_directories(gui_forms_windows_message_queue_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/src/surface/windows/input)
    target_compile_features(gui_forms_windows_message_queue_tests PRIVATE cxx_std_20)
    target_link_libraries(gui_forms_windows_message_queue_tests PRIVATE user32)
    add_test(NAME gui_forms_windows_message_queue_tests COMMAND gui_forms_windows_message_queue_tests)
    # Explicit local probe only: needs ownership of an interactive desktop
    # window before injecting a bounded native key sequence. Not a CTest.
    add_executable(gui_forms_windows_message_queue_native_probe tests/windows_message_queue_native_probe.cpp)
    target_include_directories(gui_forms_windows_message_queue_native_probe PRIVATE ${GUI_FORMS_SOURCE_DIR}/src/surface/windows/input)
    target_compile_features(gui_forms_windows_message_queue_native_probe PRIVATE cxx_std_20)
    target_link_libraries(gui_forms_windows_message_queue_native_probe PRIVATE user32)
    add_executable(gui_forms_windows_notify_icon_tests
        tests/windows_notify_icon_tests.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/surface/windows/services/windows_notify_icons.cpp)
    target_include_directories(gui_forms_windows_notify_icon_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/src/surface/windows)
    target_compile_definitions(gui_forms_windows_notify_icon_tests PRIVATE
        ${GUI_FORMS_WINDOWS_DEFINITIONS})
    target_link_libraries(gui_forms_windows_notify_icon_tests PRIVATE gui_forms_core user32 gdi32 shell32)
    add_test(NAME gui_forms_windows_notify_icon_tests COMMAND gui_forms_windows_notify_icon_tests)
    # OLE drag and drop with other programs: conversions, the drag data read
    # back as a destination reads it, and the drop-target registration.
    # Not built in a high-integrity configuration, which compiles none of it.
    if(NOT GUI_FORMS_HIGH_INTEGRITY)
        add_executable(gui_forms_windows_drag_drop_tests
            tests/windows_drag_drop_tests.cpp
            ${GUI_FORMS_SOURCE_DIR}/src/surface/windows/services/windows_drag_drop.cpp)
        target_include_directories(gui_forms_windows_drag_drop_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/src/surface/windows)
        target_compile_definitions(gui_forms_windows_drag_drop_tests PRIVATE
            ${GUI_FORMS_WINDOWS_DEFINITIONS})
        target_link_libraries(gui_forms_windows_drag_drop_tests PRIVATE gui_forms_core user32 ole32 shell32 uuid)
        add_test(NAME gui_forms_windows_drag_drop_tests COMMAND gui_forms_windows_drag_drop_tests)
    endif()
            add_executable(gui_forms_windows_cursor_tests tests/windows_cursor_tests.cpp)
    target_link_libraries(gui_forms_windows_cursor_tests PRIVATE gui_forms_core user32 gdi32)
    add_test(NAME gui_forms_windows_cursors COMMAND gui_forms_windows_cursor_tests)
    add_executable(gui_forms_windows_key_translation_tests tests/windows_key_translation_tests.cpp)
    target_include_directories(gui_forms_windows_key_translation_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/src/surface/windows/input)
    target_link_libraries(gui_forms_windows_key_translation_tests PRIVATE gui_forms_core)
    add_test(NAME gui_forms_windows_key_translation_tests COMMAND gui_forms_windows_key_translation_tests)
    add_executable(gui_forms_windows_dib_band_present_tests tests/windows_dib_band_present_tests.cpp)
    target_include_directories(gui_forms_windows_dib_band_present_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/src/surface/windows/raster)
    target_compile_definitions(gui_forms_windows_dib_band_present_tests PRIVATE
        ${GUI_FORMS_WINDOWS_DEFINITIONS})
    target_link_libraries(gui_forms_windows_dib_band_present_tests PRIVATE gdi32 user32)
    add_test(NAME gui_forms_windows_dib_band_present COMMAND gui_forms_windows_dib_band_present_tests)
    if(GUI_FORMS_WINDOWS_TRANSACTIONAL_DIB)
        add_executable(gui_forms_windows_dib_frame_store_tests
            tests/windows_dib_frame_store_tests.cpp
            $<TARGET_OBJECTS:gui_forms_dib_frame_store_objects>)
        target_include_directories(gui_forms_windows_dib_frame_store_tests PRIVATE
            ${GUI_FORMS_SOURCE_DIR}/include ${GUI_FORMS_SOURCE_DIR}/src/surface/windows/raster)
        target_compile_definitions(gui_forms_windows_dib_frame_store_tests PRIVATE
            ${GUI_FORMS_WINDOWS_DEFINITIONS}
            GUI_FORMS_WINDOWS_TRANSACTIONAL_DIB=1)
        target_link_libraries(gui_forms_windows_dib_frame_store_tests PRIVATE gdi32 user32)
        add_test(NAME gui_forms_windows_dib_frame_store_tests
                 COMMAND gui_forms_windows_dib_frame_store_tests)
        add_executable(gui_forms_windows_dib_lifecycle_tests
            tests/windows_dib_lifecycle_tests.cpp
            ${GUI_FORMS_SOURCE_DIR}/src/surface/windows/application/windows_host.cpp
            $<TARGET_OBJECTS:gui_forms_windows_host_objects>
            $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>
            $<TARGET_OBJECTS:gui_forms_dib_frame_store_objects>)
        target_include_directories(gui_forms_windows_dib_lifecycle_tests PRIVATE
            ${GUI_FORMS_SOURCE_DIR}/include ${GUI_FORMS_SOURCE_DIR}/src/host/windows)
        target_compile_definitions(gui_forms_windows_dib_lifecycle_tests PRIVATE
            ${GUI_FORMS_WINDOWS_DEFINITIONS}
            GUI_FORMS_WINDOWS_TRANSACTIONAL_DIB=1 GUI_FORMS_DIB_LIFECYCLE_TEST=1)
        target_link_libraries(gui_forms_windows_dib_lifecycle_tests PRIVATE
            gui_forms_core gui_forms_skia gui_forms_text_engine user32 gdi32 imm32 ole32 oleaut32 oleacc uiautomationcore uuid
            comdlg32 shell32)
        add_test(NAME gui_forms_windows_dib_lifecycle_tests
                 COMMAND gui_forms_windows_dib_lifecycle_tests)
        set_tests_properties(gui_forms_windows_dib_lifecycle_tests PROPERTIES TIMEOUT 30)
        gui_forms_foreground_test(gui_forms_windows_dib_lifecycle_tests)
        if(TARGET gui_forms_prepared_text_impl)
            add_executable(gui_forms_windows_prepared_text_tests
                tests/windows_prepared_text_tests.cpp
                ${GUI_FORMS_SOURCE_DIR}/src/surface/windows/application/windows_host.cpp
                ${GUI_FORMS_SOURCE_DIR}/src/surface/windows/fonts/sealed_pages_windows.cpp
                ${GUI_FORMS_SOURCE_DIR}/src/surface/windows/accessibility/windows_accessibility.cpp
                ${GUI_FORMS_SOURCE_DIR}/src/surface/windows/accessibility/windows_semantic_source.cpp
                ${GUI_FORMS_SOURCE_DIR}/src/surface/windows/accessibility/windows_automation.cpp
                ${GUI_FORMS_SOURCE_DIR}/src/surface/windows/accessibility/windows_text_automation.cpp
                ${GUI_FORMS_SOURCE_DIR}/src/surface/windows/services/windows_clipboard_image.cpp
                ${GUI_FORMS_SOURCE_DIR}/src/surface/windows/services/windows_notify_icons.cpp
                ${GUI_FORMS_SOURCE_DIR}/src/surface/windows/locale/windows_date_pattern.cpp
                ${GUI_FORMS_SOURCE_DIR}/src/surface/windows/locale/windows_locale.cpp
                ${GUI_FORMS_SOURCE_DIR}/src/surface/windows/paint_endpoint/windows_compatibility_paint_endpoint.cpp
                ${GUI_FORMS_SOURCE_DIR}/src/surface/windows/compositor/windows_compositor.cpp
                $<TARGET_OBJECTS:gui_forms_dib_frame_store_objects>)
            target_include_directories(gui_forms_windows_prepared_text_tests PRIVATE
                ${GUI_FORMS_SOURCE_DIR}/include ${GUI_FORMS_SOURCE_DIR}/src/host/windows)
            target_compile_definitions(gui_forms_windows_prepared_text_tests PRIVATE
                ${GUI_FORMS_WINDOWS_DEFINITIONS}
                GUI_FORMS_WINDOWS_TRANSACTIONAL_DIB=1
                GUI_FORMS_WINDOWS_PREPARED_TEXT=1 GUI_FORMS_WINDOWS_PREPARED_TEXT_TEST=1)
            target_link_libraries(gui_forms_windows_prepared_text_tests PRIVATE
                gui_forms_prepared_text_impl gui_forms_skia gui_forms_text_engine user32 gdi32 imm32 ole32 oleaut32 oleacc uiautomationcore uuid
                comdlg32 shell32)
            add_test(NAME gui_forms_windows_prepared_text_tests
                COMMAND gui_forms_windows_prepared_text_tests "${GUI_FORMS_SOURCE_DIR}/assets/fonts")
            set_tests_properties(gui_forms_windows_prepared_text_tests PROPERTIES TIMEOUT 30)
            gui_forms_foreground_test(gui_forms_windows_prepared_text_tests)
        endif()
    endif()
endif()
if(GUI_FORMS_ENABLE_LINUX_HOST)
    find_package(X11 QUIET)
    if(TARGET X11::Xcursor AND TARGET X11::Xfixes)
        add_executable(gui_forms_x11_cursor_tests tests/x11_cursor_tests.cpp)
        target_link_libraries(gui_forms_x11_cursor_tests PRIVATE gui_forms_core X11::Xcursor X11::Xfixes X11::X11)
        add_test(NAME gui_forms_x11_cursors COMMAND gui_forms_x11_cursor_tests)
    endif()
    # Stage T5, C4's measurement: what the X server and a compositing
    # manager do with premultiplied alpha, the 32-bit visual and the
    # _NET_WM_CM_Sn selection (XWayland included). Xlib, XFixes and XInput;
    # prints JSON lines (kept in CI's LastTest.log evidence) and fails
    # only when it cannot open the display. Serial: it reads the screen
    # and may start xcompmgr.
    if(TARGET X11::Xfixes AND TARGET X11::Xi)
        add_executable(gui_forms_x11_compositor_probe tests/x11_compositor_probe.cpp)
        target_link_libraries(gui_forms_x11_compositor_probe PRIVATE X11::Xfixes X11::Xi X11::X11)
        add_test(NAME gui_forms_x11_compositor_probe COMMAND gui_forms_x11_compositor_probe)
        set_tests_properties(gui_forms_x11_compositor_probe PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)
        # The same probe under a headless Weston's Xwayland; it reports
        # the case not exercised where Weston is missing.
        add_test(NAME gui_forms_xwayland_compositor_probe
            COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/xwayland_compositor_probe.sh
                $<TARGET_FILE:gui_forms_x11_compositor_probe>)
        set_tests_properties(gui_forms_xwayland_compositor_probe PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)
    endif()
endif()
add_executable(gui_forms_cursor_image_tests tests/cursor_image_tests.cpp)
target_link_libraries(gui_forms_cursor_image_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_cursor_images COMMAND gui_forms_cursor_image_tests)

add_executable(gui_forms_application_contract_tests tests/application_contract_tests.cpp)
target_link_libraries(gui_forms_application_contract_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_application_contract_tests COMMAND gui_forms_application_contract_tests)
if(TARGET gui_forms_application)
    add_executable(gui_forms_application_native_tests tests/application_native_tests.cpp)
    target_link_libraries(gui_forms_application_native_tests PRIVATE gui_forms_application)
    add_test(NAME gui_forms_application_native_tests COMMAND gui_forms_application_native_tests)
    set_tests_properties(gui_forms_application_native_tests PROPERTIES TIMEOUT 30)
    gui_forms_foreground_test(gui_forms_application_native_tests)
    # cp37: a program started with --mcp-fcfs answers initialize and
    # tools/list and ends after a hard disconnect (tools/mcp_launch_check.py), so a build
    # whose MCP has no transport fails here.
    if(GUI_FORMS_MCP AND NOT GUI_FORMS_HIGH_INTEGRITY)
        find_package(Python3 COMPONENTS Interpreter QUIET)
        add_executable(gui_forms_mcp_launch_probe tests/mcp_launch_probe.cpp)
        target_link_libraries(gui_forms_mcp_launch_probe PRIVATE gui_forms_application)
        if(Python3_Interpreter_FOUND)
            add_test(NAME gui_forms_mcp_launch_tests
                COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tools/mcp_launch_check.py
                    $<TARGET_FILE:gui_forms_mcp_launch_probe> 30 10)
            set_tests_properties(gui_forms_mcp_launch_tests PROPERTIES TIMEOUT 60)
            # The attach socket end to end (MCP 1.0.5, attach revision 3):
            # JSON mode, console mode, resumed sessions, discovery entries
            # and --mcp-socket against the probe (tools/attach_socket_check.py;
            # skipped, 77, where Python has no AF_UNIX).
            add_test(NAME gui_forms_attach_socket_tests
                COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tools/attach_socket_check.py
                    $<TARGET_FILE:gui_forms_mcp_launch_probe>)
            set_tests_properties(gui_forms_attach_socket_tests PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77)
        endif()
    endif()
    # One stxlib_state in a program that reaches STXlib through the
    # Application archive and through its own stxlib::boundary link: the
    # static state archive is linked once, so a second state (two
    # allocators, two identity issuers) can only come from a duplicated
    # link, and fails it.
    add_executable(gui_forms_stxlib_state_sharing_tests tests/stxlib_state_sharing_tests.cpp)
    target_link_libraries(gui_forms_stxlib_state_sharing_tests PRIVATE gui_forms_application stxlib::boundary)
    add_test(NAME gui_forms_stxlib_state_sharing_tests COMMAND gui_forms_stxlib_state_sharing_tests)
    if(WIN32 AND GUI_FORMS_ENABLE_WINDOWS_HOST)
        # Stage T5, phase C2's gate: a non-opaque window on the Windows
        # host through each grant, read off the composed screen. Serial,
        # as on Linux and macOS: another test's window over the sampled
        # points changes the composed colour.
        add_executable(gui_forms_windows_compositor_tests tests/windows_compositor_tests.cpp)
        target_compile_definitions(gui_forms_windows_compositor_tests PRIVATE
            ${GUI_FORMS_WINDOWS_DEFINITIONS})
        target_link_libraries(gui_forms_windows_compositor_tests PRIVATE gui_forms_application dwmapi
            runtimeobject)
        add_test(NAME gui_forms_windows_compositor_tests COMMAND gui_forms_windows_compositor_tests)
        set_tests_properties(gui_forms_windows_compositor_tests PROPERTIES RUN_SERIAL TRUE TIMEOUT 60)
        # As the pixel readers, the composed screen under a non-opaque window.
        gui_forms_input_desktop_test(gui_forms_windows_compositor_tests)
    endif()
    if(GUI_FORMS_ENABLE_LINUX_HOST)
        # Stage T5, phase C4's gate: a non-opaque window under Xvfb with no
        # compositing manager, then with xcompmgr started, stopped and
        # started again. Serial: it starts a compositor for the display.
        add_executable(gui_forms_linux_compositor_tests tests/linux_compositor_tests.cpp)
        target_link_libraries(gui_forms_linux_compositor_tests PRIVATE gui_forms_application X11::X11)
        if(TARGET stxlib::dbus)
            # The host reads the desktop portal through stxlib::dbus, so it
            # reports presentation_preferences.
            target_compile_definitions(gui_forms_linux_compositor_tests PRIVATE GUI_FORMS_TEST_HOST_DBUS=1)
        endif()
        add_test(NAME gui_forms_linux_compositor_tests COMMAND gui_forms_linux_compositor_tests)
        set_tests_properties(gui_forms_linux_compositor_tests PROPERTIES RUN_SERIAL TRUE TIMEOUT 60)
    endif()
    if(GUI_FORMS_ENABLE_MACOS_HOST)
        # Stage T5, phase C3's gate: a non-opaque window over a green
        # backdrop, read back from AppKit and off the composed screen.
        # Serial: it floats its windows over the desktop while it reads.
        add_executable(gui_forms_macos_compositor_tests tests/macos_compositor_tests.mm)
        target_compile_options(gui_forms_macos_compositor_tests PRIVATE -fobjc-arc)
        target_link_libraries(gui_forms_macos_compositor_tests PRIVATE gui_forms_application
            ${GUI_FORMS_APPKIT} ${GUI_FORMS_COREGRAPHICS})
        add_test(NAME gui_forms_macos_compositor_tests COMMAND gui_forms_macos_compositor_tests)
        set_tests_properties(gui_forms_macos_compositor_tests PROPERTIES RUN_SERIAL TRUE TIMEOUT 60)

        # Native AppKit readback of the window chrome, modal windows and
        # composite focus (Mac handoff 2026-11-09, item 2), and work that
        # must wake a modal session by itself (modal_wake_probe), and
        # click-through on an inactive window (first_click_probe). Launched
        # through LaunchServices so their windows can become key; serial,
        # since they need the key window. The focus probe writes its
        # captures to handoff_focus_captures/ in this directory.
        foreach(handoff_probe IN ITEMS window_chrome_probe modal_probe composite_focus_probe modal_wake_probe first_click_probe)
            set(handoff_target gui_forms_macos_${handoff_probe}_tests)
            add_executable(${handoff_target} MACOSX_BUNDLE tests/macos_${handoff_probe}_tests.mm
                ${GUI_FORMS_PROGRAM_FONT_NOTICES})
            target_compile_options(${handoff_target} PRIVATE -fobjc-arc)
            target_include_directories(${handoff_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
            target_link_libraries(${handoff_target} PRIVATE gui_forms_application ${GUI_FORMS_APPKIT})
            add_test(NAME ${handoff_target}
                     COMMAND ${CMAKE_COMMAND}
                         -DBUNDLE=$<TARGET_BUNDLE_DIR:${handoff_target}>
                         -DOUTPUT_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}
                         -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/run_macos_activated_test.cmake)
            set_tests_properties(${handoff_target} PROPERTIES RUN_SERIAL TRUE TIMEOUT 60)
        endforeach()
        # Files opened through application:openURLs: (Finder, the Dock),
        # sent as open-documents Apple Events by `open -a`, at launch and
        # during the run.
        add_executable(gui_forms_macos_open_files_probe_app MACOSX_BUNDLE
            tests/macos_open_files_probe_app.mm
            ${GUI_FORMS_PROGRAM_FONT_NOTICES})
        target_compile_options(gui_forms_macos_open_files_probe_app PRIVATE -fobjc-arc)
        target_include_directories(gui_forms_macos_open_files_probe_app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
        target_link_libraries(gui_forms_macos_open_files_probe_app PRIVATE gui_forms_application ${GUI_FORMS_APPKIT})
        set_target_properties(gui_forms_macos_open_files_probe_app PROPERTIES
            MACOSX_BUNDLE_GUI_IDENTIFIER "local.guiforms.open-files-probe")
        add_test(NAME gui_forms_macos_open_files_probe_tests
                 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_macos_open_files_probe.sh
                     $<TARGET_BUNDLE_DIR:gui_forms_macos_open_files_probe_app>
                     ${CMAKE_CURRENT_BINARY_DIR})
        set_tests_properties(gui_forms_macos_open_files_probe_tests PROPERTIES RUN_SERIAL TRUE TIMEOUT 60)
        # Quit, logout and restart checks (Mac handoff 2026-11-09, item
        # 2e; cp29 row 14; cp33): a primary and a secondary window whose
        # closes are refused while gf_term_refuse and
        # gf_term_secondary_refuse exist in the user's temporary
        # directory (getconf DARWIN_USER_TEMP_DIR); it logs to
        # gf_term.log there.
        # The driver test types Cmd-Q inside the fixture (no permission
        # grant) and checks the order, the refusals, the saved state and
        # the run's return; logout and restart are started by hand with
        # `open -n -a`.
        add_executable(gui_forms_macos_termination_fixture MACOSX_BUNDLE
            tests/macos_termination_fixture.mm
            ${GUI_FORMS_PROGRAM_FONT_NOTICES})
        target_compile_options(gui_forms_macos_termination_fixture PRIVATE -fobjc-arc)
        target_link_libraries(gui_forms_macos_termination_fixture PRIVATE gui_forms_application ${GUI_FORMS_APPKIT})
        set_target_properties(gui_forms_macos_termination_fixture PROPERTIES
            MACOSX_BUNDLE_GUI_IDENTIFIER "local.guiforms.termination-fixture")
        add_test(NAME gui_forms_macos_termination_fixture_tests
                 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_macos_termination_fixture.sh
                     $<TARGET_BUNDLE_DIR:gui_forms_macos_termination_fixture>)
        set_tests_properties(gui_forms_macos_termination_fixture_tests PROPERTIES
            RUN_SERIAL TRUE TIMEOUT 60 LABELS "mac_conditions")

        # The normative trace on macOS (tests/macos_normative_trace.mm),
        # launched through LaunchServices so the window is active and
        # takes the posted events; it writes normative/macos.trace beside
        # the bundle, then the comparison with the headless reference.
        add_executable(gui_forms_macos_normative_trace MACOSX_BUNDLE
            tests/macos_normative_trace.mm
            tests/support/normative_trace.cpp
            ${GUI_FORMS_GALLERY_FONTS} ${GUI_FORMS_GALLERY_FONT_NOTICES})
        target_compile_options(gui_forms_macos_normative_trace PRIVATE
            $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
        target_include_directories(gui_forms_macos_normative_trace PRIVATE tests)
        target_link_libraries(gui_forms_macos_normative_trace PRIVATE gui_forms_host_macos ${GUI_FORMS_APPKIT})
        set_target_properties(gui_forms_macos_normative_trace PROPERTIES
            MACOSX_BUNDLE_GUI_IDENTIFIER "local.guiforms.normative-trace")
        add_test(NAME gui_forms_macos_normative_trace
                 COMMAND ${CMAKE_COMMAND}
                     -DBUNDLE=$<TARGET_BUNDLE_DIR:gui_forms_macos_normative_trace>
                     -DOUTPUT_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/run_macos_activated_test.cmake)
        set_tests_properties(gui_forms_macos_normative_trace PROPERTIES
            RUN_SERIAL TRUE TIMEOUT 60 FIXTURES_REQUIRED gui_forms_normative_reference
            FIXTURES_SETUP gui_forms_normative_macos LABELS "mac_conditions;normative_trace")
        find_package(Python3 COMPONENTS Interpreter QUIET)
        if(Python3_Interpreter_FOUND)
            add_test(NAME gui_forms_macos_normative_trace_compare
                     COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tools/normative_trace.py compare
                         --reference-dir ${CMAKE_CURRENT_BINARY_DIR}/normative
                         --trace $<TARGET_BUNDLE_DIR:gui_forms_macos_normative_trace>/../normative/macos.trace)
            set_tests_properties(gui_forms_macos_normative_trace_compare PROPERTIES
                FIXTURES_REQUIRED "gui_forms_normative_reference;gui_forms_normative_macos"
                LABELS "mac_conditions;normative_trace")
        endif()
    endif()
    # Stage DK W0 measurement (notes:results/2026-10-18-dk-w0-capture-drag/): it
    # puts windows on the desktop, so it is built but never run by ctest.
    add_executable(gui_forms_frame_drag_probe tests/frame_drag_probe.cpp)
    target_link_libraries(gui_forms_frame_drag_probe PRIVATE gui_forms_application)
endif()
if(GUI_FORMS_ENABLE_LINUX_HOST)
    # The Linux host's internals (src/surface/linux/application/
    # linux_host_internal.hpp) have the layout the host was built with: its
    # Runtime holds the session bus watch only with GUI_FORMS_LINUX_DBUS,
    # which gui_forms_host_linux defines when it links stxlib::dbus. A test
    # that reads those internals is compiled with the same definition, or it
    # reads the runtime at the wrong offsets.
    function(gui_forms_linux_host_internals target)
        if(TARGET stxlib::dbus)
            target_compile_definitions(${target} PRIVATE GUI_FORMS_LINUX_DBUS=1)
        endif()
    endfunction()
    add_executable(gui_forms_linux_host_tests tests/linux_host_tests.cpp)
    target_link_libraries(gui_forms_linux_host_tests PRIVATE gui_forms_host_linux X11::X11)
    gui_forms_linux_host_internals(gui_forms_linux_host_tests)
    add_test(NAME gui_forms_linux_host_tests COMMAND gui_forms_linux_host_tests)
    set_tests_properties(gui_forms_linux_host_tests PROPERTIES TIMEOUT 45)
    # The normative trace on X11 (tests/linux_normative_trace.cpp), then
    # its comparison with the headless reference. Needs an X server.
    add_executable(gui_forms_linux_normative_trace
        tests/linux_normative_trace.cpp
        tests/support/normative_trace.cpp
    )
    target_include_directories(gui_forms_linux_normative_trace PRIVATE tests)
    target_link_libraries(gui_forms_linux_normative_trace PRIVATE gui_forms_host_linux X11::X11)
    add_test(NAME gui_forms_linux_normative_trace
             COMMAND gui_forms_linux_normative_trace
                 --output ${CMAKE_CURRENT_BINARY_DIR}/normative/x11.trace)
    set_tests_properties(gui_forms_linux_normative_trace PROPERTIES
        RUN_SERIAL TRUE TIMEOUT 60 FIXTURES_REQUIRED gui_forms_normative_reference
        FIXTURES_SETUP gui_forms_normative_x11 LABELS "normative_trace")
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME gui_forms_linux_normative_trace_compare
                 COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tools/normative_trace.py compare
                     --reference-dir ${CMAKE_CURRENT_BINARY_DIR}/normative
                     --trace ${CMAKE_CURRENT_BINARY_DIR}/normative/x11.trace)
        set_tests_properties(gui_forms_linux_normative_trace_compare PROPERTIES
            FIXTURES_REQUIRED "gui_forms_normative_reference;gui_forms_normative_x11"
            LABELS "normative_trace")
    endif()
    # Audit N66, option a: the host at Xft.dpi 192 under Xvfb, then at 96
    # and 144 during the run. Serial: it rewrites the display's
    # RESOURCE_MANAGER, which every other runtime on the display reads.
    add_executable(gui_forms_linux_hidpi_tests tests/linux_hidpi_tests.cpp)
    target_link_libraries(gui_forms_linux_hidpi_tests PRIVATE gui_forms_host_linux X11::X11)
    gui_forms_linux_host_internals(gui_forms_linux_hidpi_tests)
    add_test(NAME gui_forms_linux_hidpi_tests COMMAND gui_forms_linux_hidpi_tests)
    set_tests_properties(gui_forms_linux_hidpi_tests PROPERTIES RUN_SERIAL TRUE TIMEOUT 45)
    if(TARGET gui_forms_prepared_text_impl)
        add_executable(gui_forms_linux_prepared_text_host_tests
            tests/linux_prepared_text_host_tests.cpp)
        target_link_libraries(gui_forms_linux_prepared_text_host_tests PRIVATE
            gui_forms_host_linux gui_forms_prepared_text_impl X11::X11)
        gui_forms_linux_host_internals(gui_forms_linux_prepared_text_host_tests)
        add_test(NAME gui_forms_linux_prepared_text_host_tests
            COMMAND gui_forms_linux_prepared_text_host_tests
                "${GUI_FORMS_SOURCE_DIR}/assets/fonts")
        set_tests_properties(gui_forms_linux_prepared_text_host_tests PROPERTIES TIMEOUT 45)
    endif()
endif()
add_library(gui_forms_reference_examples OBJECT
    ${GUI_FORMS_SOURCE_DIR}/examples/reference/clipboard_image.cpp
)
target_link_libraries(gui_forms_reference_examples PRIVATE gui_forms_core)
# A cross build generates them with the host's form compiler
# (GUI_FORMS_HOST_TOOLS_DIR, gui_forms cmake/HostTools.cmake).
if(TARGET GUIForms::form_compiler OR GUI_FORMS_USE_HOST_TOOLS)
    # The windowed references: each window is a form document (forms/),
    # generated at build time as examples/reference/CMakeLists.txt does.
    set(reference_forms ${GUI_FORMS_SOURCE_DIR}/examples/reference)
    add_library(gui_forms_reference_form_examples OBJECT
        ${reference_forms}/owned_events.cpp
        ${reference_forms}/bound_values.cpp
        ${reference_forms}/shared_state.cpp
        ${reference_forms}/collection_state.cpp
        ${reference_forms}/multiline_scrollbars.cpp
        ${reference_forms}/window_rules.cpp
        ${reference_forms}/mouse_events.cpp
        ${reference_forms}/collection_gallery.cpp)
    target_link_libraries(gui_forms_reference_form_examples PRIVATE gui_forms_core)
    target_include_directories(gui_forms_reference_form_examples PRIVATE
        ${GUI_FORMS_SOURCE_DIR}/examples/reference)
    gui_forms_add_form(gui_forms_reference_form_examples ${reference_forms}/forms/owned_events.form
        CLASS ExampleWindow NAMESPACE reference DERIVED
        USED_BY ${reference_forms}/owned_events.cpp)
    gui_forms_add_form(gui_forms_reference_form_examples ${reference_forms}/forms/bound_values.form
        CLASS SettingsWindow NAMESPACE reference DERIVED
        USED_BY ${reference_forms}/bound_values.cpp)
    gui_forms_add_form(gui_forms_reference_form_examples ${reference_forms}/forms/shared_state.form
        CLASS SharedWindow NAMESPACE reference
        MODEL reference::SharedModel MODEL_HEADER shared_state_model.hpp
        USED_BY ${reference_forms}/shared_state.cpp)
    gui_forms_add_form(gui_forms_reference_form_examples ${reference_forms}/forms/collection_state.form
        CLASS CollectionsWindow NAMESPACE reference DERIVED
        USED_BY ${reference_forms}/collection_state.cpp)
    gui_forms_add_form(gui_forms_reference_form_examples ${reference_forms}/forms/multiline_scrollbars.form
        CLASS ViewerWindow NAMESPACE reference DERIVED
        USED_BY ${reference_forms}/multiline_scrollbars.cpp)
    gui_forms_add_form(gui_forms_reference_form_examples ${reference_forms}/forms/window_rules.form
        CLASS RulesWindow NAMESPACE reference DERIVED
        USED_BY ${reference_forms}/window_rules.cpp)
    gui_forms_add_form(gui_forms_reference_form_examples ${reference_forms}/forms/mouse_events.form
        CLASS MouseWindow NAMESPACE reference DERIVED
        USED_BY ${reference_forms}/mouse_events.cpp)
    gui_forms_add_form(gui_forms_reference_form_examples ${reference_forms}/forms/collection_gallery.form
        CLASS GalleryWindow NAMESPACE reference
        MODEL reference::GalleryModel MODEL_HEADER collection_gallery_model.hpp
        USED_BY ${reference_forms}/collection_gallery.cpp)
    gui_forms_add_theme(gui_forms_reference_form_examples ${reference_forms}/themes/collection_gallery
        FUNCTION collection_gallery_theme NAMESPACE reference
        FORMS ${reference_forms}/forms/collection_gallery.form)
endif()

# How the tests that check what compiles call the compiler: the build's own,
# with its target, standard library and SDK. The pinned LLVM has no default
# sysroot, and its default target need not be the build's.
set(_gui_syntax_check)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    separate_arguments(_gui_syntax_flags UNIX_COMMAND "${CMAKE_CXX_FLAGS}")
    set(_gui_syntax_check ${CMAKE_CXX_COMPILER} ${_gui_syntax_flags})
    if(CMAKE_CXX_COMPILER_TARGET)
        list(APPEND _gui_syntax_check --target=${CMAKE_CXX_COMPILER_TARGET})
    endif()
    if(APPLE AND CMAKE_OSX_SYSROOT)
        list(APPEND _gui_syntax_check -isysroot ${CMAKE_OSX_SYSROOT})
    endif()
    list(APPEND _gui_syntax_check -std=c++20 -fsyntax-only -I${GUI_FORMS_SOURCE_DIR}/include)
endif()

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND AND _gui_syntax_check)
    add_test(NAME gui_forms_owned_event_compile_failures
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/owned_event_compile_failures.py
            ${_gui_syntax_check})
    add_test(NAME gui_forms_stable_id_compile_failures
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/stable_id_compile_failures.py
            ${_gui_syntax_check})
endif()
find_program(GUI_FORMS_REFERENCE_CLANG NAMES clang++)
if(Python3_Interpreter_FOUND AND GUI_FORMS_REFERENCE_CLANG)
    add_test(NAME gui_forms_api_reference_tests
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/api_reference_tests.py)
    # tools/api_reference.py compiles the public headers with the flags of
    # one of this tree's units (compile_commands.json, on by default in the
    # top-level CMakeLists.txt): the build's compiler, sysroot, standard
    # library and include directories, nothing of the script's own.
    add_custom_target(gui_forms_api_reference
        COMMAND ${Python3_EXECUTABLE} ${GUI_FORMS_SOURCE_DIR}/tools/api_reference.py
            --build ${CMAKE_BINARY_DIR}
            --output ${CMAKE_CURRENT_BINARY_DIR}/reference
        WORKING_DIRECTORY ${GUI_FORMS_SOURCE_DIR}
        COMMENT "Extracting native C++ API and rendering authored contracts"
        VERBATIM)
endif()
# No test checks with bare assert(): a Release (NDEBUG) build compiles
# it out, and the test then checks nothing.
if(Python3_Interpreter_FOUND)
    add_test(NAME gui_forms_test_assert_check
        COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_test_asserts.py
            --root ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME gui_forms_test_assert_check_unit
        COMMAND ${Python3_EXECUTABLE} -B -m unittest discover -s ${CMAKE_CURRENT_SOURCE_DIR}/tools
            -p test_check_test_asserts.py)
    # The C ABI's termination rule (tools/check_exit_statics.py): static
    # state in src/abi/ is never destroyed or trivially destructible.
    # The sensible-naming audit (tools/naming_audit.py): names that say
    # something other than what they hold. A report, not a gate.
    add_test(NAME gui_forms_naming_audit_unit
        COMMAND ${Python3_EXECUTABLE} -B -m unittest discover -s ${CMAKE_CURRENT_SOURCE_DIR}/tools
            -p test_naming_audit.py)
    # The ThreadSanitizer run's selection (tools/abi_tsan.py).
    add_test(NAME gui_forms_abi_tsan_selection_unit
        COMMAND ${Python3_EXECUTABLE} -B -m unittest discover -s ${CMAKE_CURRENT_SOURCE_DIR}/tools
            -p test_abi_tsan.py)
    add_test(NAME gui_forms_exit_statics_check_unit
        COMMAND ${Python3_EXECUTABLE} -B -m unittest discover -s ${GUI_FORMS_SOURCE_DIR}/tools
            -p test_check_exit_statics.py)
    # Stable IDs written in tests use no '_' (tools/check_stable_id_literals.py):
    # the C ABI's tests pass them as run-time strings the ABI refuses.
    add_test(NAME gui_forms_stable_id_literals_check_unit
        COMMAND ${Python3_EXECUTABLE} -B -m unittest discover -s ${GUI_FORMS_SOURCE_DIR}/tools
            -p test_check_stable_id_literals.py)
    # Every native entry (window procedure, COM method, ATK callback,
    # AppKit selector) runs through the fail-fast boundary, or is listed
    # in tools/native_boundary_baseline.txt, which may only shrink.
    add_test(NAME gui_forms_native_boundary_check
        COMMAND ${Python3_EXECUTABLE} -B ${GUI_FORMS_SOURCE_DIR}/tools/check_native_boundaries.py
            --root ${GUI_FORMS_SOURCE_DIR})
    add_test(NAME gui_forms_native_boundary_check_self_test
        COMMAND ${Python3_EXECUTABLE} -B ${GUI_FORMS_SOURCE_DIR}/tools/check_native_boundaries.py
            --self-test)
    # No consumer macro, known or not, can reach the consumer surface,
    # through the module or the shield (cmake/HostileMacroConformance.cmake).
    # Its objects build on request until they pass on every host.
    include(cmake/HostileMacroConformance.cmake)
    # The export lists under cmake/exports/ match the GUI_FORMS_API and
    # GUI_FORMS_THREADING_API marks, and every public declaration that
    # needs a mark has one (tools/export_annotations.py check, with its
    # glob self-test). A list that drifts from the marks fails here on
    # every host, Windows included, where the marks are dllexport.
    add_test(NAME gui_forms_export_lists_current
        COMMAND ${Python3_EXECUTABLE} -B ${GUI_FORMS_SOURCE_DIR}/tools/export_annotations.py check)
endif()
add_executable(gui_drawing_core_tests tests/drawing_core_tests.cpp)
target_link_libraries(gui_drawing_core_tests PRIVATE gui_drawing_core)
add_test(NAME gui_drawing_core_tests COMMAND gui_drawing_core_tests)
add_executable(gui_drawing_font_substitution_tests tests/drawing_font_substitution_tests.cpp)
target_link_libraries(gui_drawing_font_substitution_tests PRIVATE gui_drawing_core)
add_test(NAME gui_drawing_font_substitution_tests
         COMMAND gui_drawing_font_substitution_tests "${GUI_FORMS_SOURCE_DIR}/assets/fonts")

add_executable(gui_forms_canvas_tests tests/canvas_tests.cpp)
target_link_libraries(gui_forms_canvas_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_canvas_tests COMMAND gui_forms_canvas_tests)
add_executable(gui_forms_painter_text_fitting_tests tests/painter_text_fitting_tests.cpp)
target_link_libraries(gui_forms_painter_text_fitting_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_painter_text_fitting_tests COMMAND gui_forms_painter_text_fitting_tests)
add_executable(gui_forms_drawing_replay_tests tests/drawing_replay_tests.cpp)
target_link_libraries(gui_forms_drawing_replay_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_drawing_replay_tests COMMAND gui_forms_drawing_replay_tests)
if(GUI_FORMS_ENABLE_WINDOWS_HOST)
    add_executable(gui_forms_windows_control_snapshot_tests tests/windows_control_snapshot_tests.cpp)
    target_compile_definitions(gui_forms_windows_control_snapshot_tests PRIVATE
        ${GUI_FORMS_WINDOWS_DEFINITIONS})
    target_link_libraries(gui_forms_windows_control_snapshot_tests PRIVATE
        gui_forms_controls gui_forms_host_windows)
    add_test(NAME gui_forms_windows_control_snapshot_tests COMMAND gui_forms_windows_control_snapshot_tests)
    add_executable(gui_forms_windows_canvas_raster_tests tests/windows_canvas_raster_tests.cpp)
    target_compile_definitions(gui_forms_windows_canvas_raster_tests PRIVATE
        ${GUI_FORMS_WINDOWS_DEFINITIONS})
    target_link_libraries(gui_forms_windows_canvas_raster_tests PRIVATE
        gui_forms_controls gui_forms_host_windows)
    add_test(NAME gui_forms_windows_canvas_raster_tests COMMAND gui_forms_windows_canvas_raster_tests)
    add_executable(gui_forms_windows_damage_rectangles_tests tests/windows_damage_rectangles_tests.cpp)
    target_compile_definitions(gui_forms_windows_damage_rectangles_tests PRIVATE
        ${GUI_FORMS_WINDOWS_DEFINITIONS})
    target_link_libraries(gui_forms_windows_damage_rectangles_tests PRIVATE
        gui_forms_controls gui_forms_host_windows)
    add_test(NAME gui_forms_windows_damage_rectangles_tests
             COMMAND gui_forms_windows_damage_rectangles_tests)
    add_executable(gui_forms_windows_scroll_copy_tests tests/windows_scroll_copy_tests.cpp)
    target_compile_definitions(gui_forms_windows_scroll_copy_tests PRIVATE
        ${GUI_FORMS_WINDOWS_DEFINITIONS}
        GUI_FORMS_WINDOWS_SCROLL_COPY_TEST=1)
    target_link_libraries(gui_forms_windows_scroll_copy_tests PRIVATE
        gui_forms_controls gui_forms_host_windows)
    add_test(NAME gui_forms_windows_scroll_copy_tests
             COMMAND gui_forms_windows_scroll_copy_tests)
    # It reads a scrolled window's pixels back from the screen, which DWM
    # composes only on the desktop the user sees.
    gui_forms_input_desktop_test(gui_forms_windows_scroll_copy_tests)
    add_executable(gui_forms_windows_live_idle_tests tests/windows_live_idle_tests.cpp)
    target_compile_definitions(gui_forms_windows_live_idle_tests PRIVATE
        WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE _WIN32_WINNT=0x0A00 WINVER=0x0A00
        GUI_FORMS_WINDOWS_LIVE_IDLE_TEST=1)
    target_link_libraries(gui_forms_windows_live_idle_tests PRIVATE
        gui_forms_controls gui_forms_host_windows)
    add_test(NAME gui_forms_windows_live_idle_tests
             COMMAND gui_forms_windows_live_idle_tests)
    # The first-frame show: the first frame painted before ShowWindow, the
    # first WM_PAINT a copy, the start-up work after it (it includes
    # windows_host.cpp, so it keeps its own program).
    add_executable(gui_forms_windows_first_frame_tests tests/windows_first_frame_tests.cpp)
    target_compile_definitions(gui_forms_windows_first_frame_tests PRIVATE
        ${GUI_FORMS_WINDOWS_DEFINITIONS}
        GUI_FORMS_WINDOWS_FIRST_FRAME_TEST=1)
    target_link_libraries(gui_forms_windows_first_frame_tests PRIVATE
        gui_forms_controls gui_forms_host_windows)
    add_test(NAME gui_forms_windows_first_frame_tests
             COMMAND gui_forms_windows_first_frame_tests)
    # It shows a maximized window, activated, and reads what DWM composes of
    # it; it failed in session 0 (RAVEN, 2026-12-22).
    gui_forms_input_desktop_test(gui_forms_windows_first_frame_tests)
    # Drops from other programs through the window's registered IDropTarget,
    # onto the Gallery's retained-rows collection (in process; it includes
    # windows_host.cpp, so it keeps its own program).
    if(TARGET gui_forms_gallery_controls)
        add_executable(gui_forms_windows_drop_target_tests tests/windows_drop_target_tests.cpp)
        target_compile_definitions(gui_forms_windows_drop_target_tests PRIVATE
            ${GUI_FORMS_WINDOWS_DEFINITIONS}
            GUI_FORMS_WINDOWS_DROP_TEST=1)
        target_link_libraries(gui_forms_windows_drop_target_tests PRIVATE
            gui_forms_gallery_controls gui_forms_controls gui_forms_host_windows)
        add_test(NAME gui_forms_windows_drop_target_tests
                 COMMAND gui_forms_windows_drop_target_tests)
    endif()
    add_executable(gui_forms_windows_schedule_wake_tests tests/windows_schedule_wake_tests.cpp)
    target_compile_definitions(gui_forms_windows_schedule_wake_tests PRIVATE
        ${GUI_FORMS_WINDOWS_DEFINITIONS}
        GUI_FORMS_WINDOWS_SCHEDULE_WAKE_TEST=1)
    target_link_libraries(gui_forms_windows_schedule_wake_tests PRIVATE
        gui_forms_controls gui_forms_host_windows)
    add_test(NAME gui_forms_windows_schedule_wake_tests
             COMMAND gui_forms_windows_schedule_wake_tests)
    # A window of its own must paint: the armed paint after a schedule wake
    # failed in session 0 on a server with no desktop (rollup 2, 2026-12-01).
    gui_forms_foreground_test(gui_forms_windows_schedule_wake_tests)
    add_executable(gui_forms_windows_message_box_tests tests/windows_message_box_tests.cpp)
    target_compile_definitions(gui_forms_windows_message_box_tests PRIVATE
        ${GUI_FORMS_WINDOWS_DEFINITIONS})
    target_link_libraries(gui_forms_windows_message_box_tests PRIVATE
        gui_forms_controls gui_forms_host_windows)
    add_test(NAME gui_forms_windows_message_box_tests
             COMMAND gui_forms_windows_message_box_tests)
    set_tests_properties(gui_forms_windows_message_box_tests PROPERTIES TIMEOUT 60)
    # Real message boxes, which activate: on a private desktop.
    gui_forms_foreground_test(gui_forms_windows_message_box_tests)
    add_executable(gui_forms_windows_take_back_message_box_tests tests/windows_take_back_message_box_tests.cpp)
    target_compile_definitions(gui_forms_windows_take_back_message_box_tests PRIVATE
        ${GUI_FORMS_WINDOWS_DEFINITIONS})
    target_link_libraries(gui_forms_windows_take_back_message_box_tests PRIVATE
        gui_forms_controls gui_forms_host_windows)
    add_test(NAME gui_forms_windows_take_back_message_box_tests
             COMMAND gui_forms_windows_take_back_message_box_tests)
    set_tests_properties(gui_forms_windows_take_back_message_box_tests PROPERTIES TIMEOUT 60)
    # Real message boxes, which activate: on a private desktop.
    gui_forms_foreground_test(gui_forms_windows_take_back_message_box_tests)
    add_executable(gui_forms_windows_text_tests tests/windows_text_tests.cpp)
    target_compile_definitions(gui_forms_windows_text_tests PRIVATE
        ${GUI_FORMS_WINDOWS_DEFINITIONS})
    target_link_libraries(gui_forms_windows_text_tests PRIVATE
        gui_forms_controls gui_forms_host_windows)
    add_test(NAME gui_forms_windows_text_tests COMMAND gui_forms_windows_text_tests
        "${GUI_FORMS_SOURCE_DIR}/assets/fonts")
    add_executable(gui_forms_windows_backplane_replay_tests tests/windows_backplane_replay_tests.cpp)
    target_compile_definitions(gui_forms_windows_backplane_replay_tests PRIVATE
        ${GUI_FORMS_WINDOWS_DEFINITIONS})
    target_link_libraries(gui_forms_windows_backplane_replay_tests PRIVATE
        gui_forms_controls gui_forms_host_windows)
    add_test(NAME gui_forms_windows_backplane_replay_tests COMMAND gui_forms_windows_backplane_replay_tests
        "${GUI_FORMS_SOURCE_DIR}/assets/fonts")
    # Stage T5, phase C2's measurement: what DWM composes from a
    # premultiplied client through each documented route. Prints JSON
    # lines (kept in CI's LastTest.log evidence); fails only when it
    # cannot make its windows or read the screen. Serial: it reads the
    # composed screen too.
    add_executable(gui_forms_windows_compositor_probe tests/windows_compositor_probe.cpp)
    target_compile_definitions(gui_forms_windows_compositor_probe PRIVATE
        ${GUI_FORMS_WINDOWS_DEFINITIONS})
    target_link_libraries(gui_forms_windows_compositor_probe PRIVATE dwmapi runtimeobject)
    add_test(NAME gui_forms_windows_compositor_probe COMMAND gui_forms_windows_compositor_probe)
    set_tests_properties(gui_forms_windows_compositor_probe PROPERTIES RUN_SERIAL TRUE)
    # DWM does not composite another desktop.
    gui_forms_input_desktop_test(gui_forms_windows_compositor_probe)
    add_executable(gui_forms_windows_content_pixels_tests tests/windows_content_pixels_tests.cpp)
    target_compile_definitions(gui_forms_windows_content_pixels_tests PRIVATE
        ${GUI_FORMS_WINDOWS_DEFINITIONS})
    target_link_libraries(gui_forms_windows_content_pixels_tests PRIVATE
        gui_forms_controls gui_forms_host_windows)
    add_test(NAME gui_forms_windows_content_pixels_tests COMMAND gui_forms_windows_content_pixels_tests
        "${GUI_FORMS_SOURCE_DIR}/assets/fonts")

endif()


# The drawing library's per-thread last error (plain thread_local data).
add_executable(gui_drawing_last_error_tests tests/drawing_last_error_tests.cpp)
target_link_libraries(gui_drawing_last_error_tests PRIVATE gui_drawing_c_api gui_drawing_raster_absent)
add_test(NAME gui_drawing_last_error_tests COMMAND gui_drawing_last_error_tests)

# The drawing C API's entry boundary: an exception under any entry comes
# back as its gd_result (src/abi/drawing_c_api.cpp, ApiGate). Its own
# program, since the throwing raster service it installs stays installed.
add_executable(gui_drawing_entry_boundary_tests tests/drawing_entry_boundary_tests.cpp)
target_include_directories(gui_drawing_entry_boundary_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/src/abi)
target_link_libraries(gui_drawing_entry_boundary_tests PRIVATE gui_drawing_c_api gui_drawing_raster_absent)
add_test(NAME gui_drawing_entry_boundary_tests COMMAND gui_drawing_entry_boundary_tests)

add_executable(gui_drawing_c_api_c11_tests tests/drawing_c_api_c11_tests.c)
target_link_libraries(gui_drawing_c_api_c11_tests PRIVATE gui_drawing_c_api gui_drawing_raster_absent)
add_test(NAME gui_drawing_c_api_c11_tests COMMAND gui_drawing_c_api_c11_tests)

add_executable(gui_drawing_trace_equivalence_tests
    tests/drawing_trace_equivalence_tests.cpp
)
target_link_libraries(gui_drawing_trace_equivalence_tests PRIVATE
    gui_drawing_core
    gui_drawing_c_api
    gui_drawing_raster_absent
)
add_test(NAME gui_drawing_trace_equivalence_tests
         COMMAND gui_drawing_trace_equivalence_tests)

# The stx package stamp's digests ignore line endings
# (cmake/StxDigest.cmake, tests/cmake/stx_digest_test.cmake).
add_test(NAME gui_forms_stx_digest
         COMMAND ${CMAKE_COMMAND} -DWORK_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}/stx_digest_test
                 -DGUI_FORMS_SOURCE_DIR=${GUI_FORMS_SOURCE_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/stx_digest_test.cmake)
# Public headers name no renderer or platform type; comments may. The check
# is gui_forms' own (its cmake/check_public_header_tokens.cmake, which its
# renderer boundary audit includes too). The fixtures prove a comment
# passes and a token in code fails.
add_test(NAME gui_forms_public_header_tokens
         COMMAND ${CMAKE_COMMAND} -DPUBLIC_INCLUDE_DIRECTORY=${GUI_FORMS_SOURCE_DIR}/include
                 -P ${GUI_FORMS_SOURCE_DIR}/cmake/check_public_header_tokens.cmake)
add_test(NAME gui_forms_public_header_tokens_comments_pass
         COMMAND ${CMAKE_COMMAND}
                 -DPUBLIC_INCLUDE_DIRECTORY=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/public_header_tokens/comments_only
                 -P ${GUI_FORMS_SOURCE_DIR}/cmake/check_public_header_tokens.cmake)
add_test(NAME gui_forms_public_header_tokens_code_fails
         COMMAND ${CMAKE_COMMAND}
                 -DPUBLIC_INCLUDE_DIRECTORY=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/public_header_tokens/in_code
                 -P ${GUI_FORMS_SOURCE_DIR}/cmake/check_public_header_tokens.cmake)
set_tests_properties(gui_forms_public_header_tokens_code_fails PROPERTIES
    PASS_REGULAR_EXPRESSION "exposes renderer/platform token: CGContext")

add_test(
    NAME gui_drawing_renderer_boundary_audit
    COMMAND ${CMAKE_COMMAND}
        -DDRAWING_CORE=$<TARGET_FILE:gui_drawing_core>
        -DDRAWING_C_API=$<TARGET_FILE:gui_drawing_c_api_c11_tests>
        -DDRAWING_TEST_BINARY=$<TARGET_FILE:gui_drawing_core_tests>
        -DSOURCE_DIRECTORY=${GUI_FORMS_SOURCE_DIR}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_drawing_boundaries.cmake
)
# The drawing ABI's export policy is the C ABI library's
# (gui_forms_abi_exports_only_entry_points, cmake/CAbi.cmake): it has no
# shared library of its own.

add_executable(gui_forms_host_image_tests tests/host_image_tests.cpp)
target_link_libraries(gui_forms_host_image_tests PRIVATE gui_forms_host_headless)
add_test(NAME gui_forms_host_image_tests COMMAND gui_forms_host_image_tests)

# The deflate contract harness's standalone inputs, in the normal suite.
gui_forms_add_fuzz_test(deflate SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/deflate_fuzz.cpp LIBRARIES stx_zlib::stx_zlib)

add_executable(gui_forms_inflate_protocol_tests ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/inflate_protocol_fuzz.cpp)
target_link_libraries(gui_forms_inflate_protocol_tests PRIVATE gui_forms_core)
target_compile_definitions(gui_forms_inflate_protocol_tests PRIVATE GUI_FORMS_FUZZ_STANDALONE=1)
add_test(NAME gui_forms_inflate_protocol_tests COMMAND gui_forms_inflate_protocol_tests)

add_executable(gui_forms_png_pixels_tests tests/image/png_pixels_tests.cpp)
target_link_libraries(gui_forms_png_pixels_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_png_pixels_tests COMMAND gui_forms_png_pixels_tests)

# The codec-neutral resource seam: admission and decoding.
add_executable(gui_forms_resource_pixels_tests tests/image/resource_pixels_tests.cpp)
target_link_libraries(gui_forms_resource_pixels_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_resource_pixels_tests COMMAND gui_forms_resource_pixels_tests)
# A timing probe for audit P12, built on demand and never a test.
add_executable(gui_forms_png_decode_probe EXCLUDE_FROM_ALL tests/image/png_decode_probe.cpp)
target_link_libraries(gui_forms_png_decode_probe PRIVATE gui_forms_core)

# Deterministic malformed-input sweeps (owner revision of decision 6A).
add_executable(gui_forms_malformed_sweep_tests tests/compression/malformed_sweep_tests.cpp)
target_link_libraries(gui_forms_malformed_sweep_tests PRIVATE stx_zlib::stx_zlib)
add_test(NAME gui_forms_malformed_sweep_tests COMMAND gui_forms_malformed_sweep_tests)
add_executable(gui_forms_png_malformed_sweep_tests tests/image/png_malformed_sweep_tests.cpp)
target_link_libraries(gui_forms_png_malformed_sweep_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_png_malformed_sweep_tests COMMAND gui_forms_png_malformed_sweep_tests)

add_executable(gui_forms_png_color_tests tests/image/png_color_tests.cpp)
target_link_libraries(gui_forms_png_color_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_png_color_tests COMMAND gui_forms_png_color_tests)

# The internal interpolation seam over stxlib::conv (binary64, clamped).
add_executable(gui_forms_interpolation_tests tests/interpolation/interpolation_tests.cpp)
target_link_libraries(gui_forms_interpolation_tests PRIVATE gui_forms_core stxlib::algorithms)
add_test(NAME gui_forms_interpolation_tests COMMAND gui_forms_interpolation_tests)

# By-hand measurement of encoder size and time per level; not a test.
add_executable(gui_forms_png_encode_benchmark tests/image/png_encode_benchmark.cpp)
target_link_libraries(gui_forms_png_encode_benchmark PRIVATE gui_forms_core)

add_executable(gui_forms_png_writer_tests tests/png_writer_tests.cpp)
target_link_libraries(gui_forms_png_writer_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_png_writer_tests COMMAND gui_forms_png_writer_tests)

add_executable(gui_forms_core_tests tests/core_tests.cpp)
target_link_libraries(gui_forms_core_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_core_tests COMMAND gui_forms_core_tests)

add_executable(gui_forms_page_set_tests tests/page_set_tests.cpp)
target_link_libraries(gui_forms_page_set_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_page_set_tests COMMAND gui_forms_page_set_tests)

add_executable(gui_forms_engine_raster_cache_tests tests/engine_raster_cache_tests.cpp)
target_link_libraries(gui_forms_engine_raster_cache_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_engine_raster_cache_tests COMMAND gui_forms_engine_raster_cache_tests)

# Texture generators (owner, 2026-11-30): the LCD film's grain has no
# repeat and keeps its logical size at scales 1, 1.5, 2 and 3; the part
# table keeps a generator's raster per parameters, scale, size and the
# control's inputs, with a memo only while a control moves a number.
add_executable(gui_forms_texture_generator_tests tests/texture_generator_tests.cpp)
target_link_libraries(gui_forms_texture_generator_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_texture_generator_tests COMMAND gui_forms_texture_generator_tests)
add_executable(gui_forms_engine_part_table_tests tests/engine_part_table_tests.cpp)
target_link_libraries(gui_forms_engine_part_table_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_engine_part_table_tests COMMAND gui_forms_engine_part_table_tests)
add_executable(gui_forms_part_painting_tests tests/part_painting_tests.cpp)
target_link_libraries(gui_forms_part_painting_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_part_painting_tests COMMAND gui_forms_part_painting_tests)
add_executable(gui_forms_theme_contrast_tests tests/theme_contrast_tests.cpp)
target_link_libraries(gui_forms_theme_contrast_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_theme_contrast_tests COMMAND gui_forms_theme_contrast_tests)
add_executable(gui_forms_dark_variant_tests tests/dark_variant_tests.cpp)
target_link_libraries(gui_forms_dark_variant_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_dark_variant_tests COMMAND gui_forms_dark_variant_tests)
add_executable(gui_forms_gui_forms_theme_tests tests/gui_forms_theme_tests.cpp)
target_link_libraries(gui_forms_gui_forms_theme_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_gui_forms_theme_tests COMMAND gui_forms_gui_forms_theme_tests)
add_executable(gui_forms_familiar_themes_tests tests/familiar_themes_tests.cpp)
target_link_libraries(gui_forms_familiar_themes_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_familiar_themes_tests COMMAND gui_forms_familiar_themes_tests "${GUI_FORMS_SOURCE_DIR}")
add_executable(gui_forms_hit_partition_tests tests/hit_partition_tests.cpp)
target_link_libraries(gui_forms_hit_partition_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_hit_partition_tests COMMAND gui_forms_hit_partition_tests)
# Text classes and size classes (gui-study item 29).
add_executable(gui_forms_text_class_factor_tests tests/text_class_factor_tests.cpp)
target_link_libraries(gui_forms_text_class_factor_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_text_class_factor_tests COMMAND gui_forms_text_class_factor_tests)
# User colour overrides at two levels (gui-study item 28).
add_executable(gui_forms_user_colour_override_tests tests/user_colour_override_tests.cpp)
target_link_libraries(gui_forms_user_colour_override_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_user_colour_override_tests COMMAND gui_forms_user_colour_override_tests)
# Interaction states from one rule (gui-study item 27).
add_executable(gui_forms_state_layer_tests tests/state_layer_tests.cpp)
target_link_libraries(gui_forms_state_layer_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_state_layer_tests COMMAND gui_forms_state_layer_tests)
add_executable(gui_forms_perception_tests tests/perception_tests.cpp)
target_link_libraries(gui_forms_perception_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_perception_tests COMMAND gui_forms_perception_tests)
add_executable(gui_forms_theme_depth_tests tests/theme_depth_tests.cpp)
target_link_libraries(gui_forms_theme_depth_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_theme_depth_tests COMMAND gui_forms_theme_depth_tests)
add_executable(gui_forms_owner_draw_tests tests/owner_draw_tests.cpp)
target_link_libraries(gui_forms_owner_draw_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_owner_draw_tests COMMAND gui_forms_owner_draw_tests)
add_executable(gui_forms_theme_high_contrast_tests tests/theme_high_contrast_tests.cpp)
target_link_libraries(gui_forms_theme_high_contrast_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_theme_high_contrast_tests COMMAND gui_forms_theme_high_contrast_tests)
add_executable(gui_forms_theme_cascade_tests tests/theme_cascade_tests.cpp)
target_link_libraries(gui_forms_theme_cascade_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_theme_cascade_tests COMMAND gui_forms_theme_cascade_tests)
add_executable(gui_forms_rule_match_index_tests tests/rule_match_index_tests.cpp)
target_link_libraries(gui_forms_rule_match_index_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_rule_match_index_tests COMMAND gui_forms_rule_match_index_tests)
add_executable(gui_forms_style_rows_tests tests/style_rows_tests.cpp)
target_include_directories(gui_forms_style_rows_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/src/core/engine/style_rows)
target_link_libraries(gui_forms_style_rows_tests PRIVATE gui_forms_core stxlib::algorithms)
add_test(NAME gui_forms_style_rows_tests COMMAND gui_forms_style_rows_tests)
add_executable(gui_forms_style_contexts_tests tests/style_contexts_tests.cpp)
target_include_directories(gui_forms_style_contexts_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/src/core/engine/style_rows)
target_link_libraries(gui_forms_style_contexts_tests PRIVATE gui_forms_core stxlib::algorithms)
add_test(NAME gui_forms_style_contexts_tests COMMAND gui_forms_style_contexts_tests)
add_executable(gui_forms_style_place_tests tests/style_place_tests.cpp)
target_link_libraries(gui_forms_style_place_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_style_place_tests COMMAND gui_forms_style_place_tests)
add_executable(gui_forms_theme_user_layer_tests tests/theme_user_layer_tests.cpp)
target_link_libraries(gui_forms_theme_user_layer_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_theme_user_layer_tests COMMAND gui_forms_theme_user_layer_tests)

add_executable(gui_forms_theme_user_fill_selection_tests tests/theme_user_fill_selection_tests.cpp)
target_link_libraries(gui_forms_theme_user_fill_selection_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_user_fill_selection_tests COMMAND gui_forms_theme_user_fill_selection_tests)

add_executable(gui_forms_effect_program_tests tests/effect_program_tests.cpp)
target_link_libraries(gui_forms_effect_program_tests PRIVATE gui_forms_controls)
if(GUI_FORMS_EFFECTS_VERIFIED)
    target_compile_definitions(gui_forms_effect_program_tests PRIVATE GUI_FORMS_EFFECT_TEST_VERIFIED)
endif()
add_test(NAME gui_forms_effect_program_tests COMMAND gui_forms_effect_program_tests)
# The effect pass itself: each case under tests/effect_pass is an object
# library outside `all`, compiled by its test with the plugin (or, for
# `unverified`, without it), its diagnostics matched against the
# `// expect:` line at the head of the case. The tests run the build tool
# in this tree, so they take the tree's lock one at a time.
if(GUI_FORMS_EFFECTS_VERIFIED)
    set(_gf_effect_cases
        passes while_loop unbounded_for loop_variable_written not_equal_past_limit not_equal_below_limit
        recursion virtual_call function_pointer
        allocation global_write cmath_call opaque_call pointer_state oversized_state over_budget unverified
        signal_passes signal_over_budget signal_cmath_call)
    foreach(_gf_case IN LISTS _gf_effect_cases)
        set(_gf_case_target gui_forms_effect_case_${_gf_case})
        add_library(${_gf_case_target} OBJECT EXCLUDE_FROM_ALL tests/effect_pass/${_gf_case}.cpp)
        # A case is deliberately wrong code whose diagnostic the test reads
        # (and `unverified` expects a #warning): warnings stay warnings here,
        # or -Werror would answer first. A source property, so it comes after
        # the targets' -Werror on the command line.
        set_source_files_properties(tests/effect_pass/${_gf_case}.cpp PROPERTIES COMPILE_OPTIONS -Wno-error)
        # For the usage requirements only: with Ninja an object library's
        # compiles do not wait for the libraries it links.
        target_link_libraries(${_gf_case_target} PRIVATE gui_forms_controls)
        if(_gf_case STREQUAL "unverified")
            target_compile_definitions(${_gf_case_target} PRIVATE GUI_FORMS_EFFECTS_UNVERIFIED)
        else()
            gui_forms_compile_with_localizable_plugin(${_gf_case_target})
        endif()
        add_test(NAME gui_forms_effect_pass_${_gf_case}
                 COMMAND ${CMAKE_COMMAND} -DBUILD_DIR=${CMAKE_BINARY_DIR} -DTARGET=${_gf_case_target}
                         -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/tests/effect_pass/${_gf_case}.cpp
                         -DOBJECT_DIR=CMakeFiles/${_gf_case_target}.dir
                         -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_effect_pass.cmake)
        set_tests_properties(gui_forms_effect_pass_${_gf_case} PROPERTIES RESOURCE_LOCK gui_forms_build_tree)
    endforeach()
endif()
# The cast pass (gui_forms tools/localizable_plugin/cast_pass.hpp, STXC G3):
# each case under tests/cast_pass is an object library outside `all`,
# compiled by its test with the pass over tests/cast_pass, its diagnostics
# matched against the case's `// expect:` line by the effect pass's script.
if(GUI_FORMS_LOCALIZABLE_PLUGIN_PATH AND COMMAND gui_forms_compile_with_cast_pass)
    foreach(_gf_case IN ITEMS admitted char16_direct char16_read char8_view const_write)
        set(_gf_case_target gui_forms_cast_case_${_gf_case})
        add_library(${_gf_case_target} OBJECT EXCLUDE_FROM_ALL tests/cast_pass/${_gf_case}.cpp)
        set_source_files_properties(tests/cast_pass/${_gf_case}.cpp PROPERTIES COMPILE_OPTIONS -Wno-error)
        gui_forms_compile_with_cast_pass(${_gf_case_target} ROOT "${CMAKE_CURRENT_SOURCE_DIR}"
                                         DIRECTORIES tests/cast_pass)
        add_test(NAME gui_forms_cast_pass_${_gf_case}
                 COMMAND ${CMAKE_COMMAND} -DBUILD_DIR=${CMAKE_BINARY_DIR} -DTARGET=${_gf_case_target}
                         -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/tests/cast_pass/${_gf_case}.cpp
                         -DOBJECT_DIR=CMakeFiles/${_gf_case_target}.dir
                         -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_effect_pass.cmake)
        set_tests_properties(gui_forms_cast_pass_${_gf_case} PROPERTIES RESOURCE_LOCK gui_forms_build_tree)
    endforeach()
endif()
add_executable(gui_forms_motion_clock_tests tests/motion_clock_tests.cpp)
target_link_libraries(gui_forms_motion_clock_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_motion_clock_tests COMMAND gui_forms_motion_clock_tests)
add_executable(gui_forms_linear_light_tests tests/linear_light_tests.cpp)
target_link_libraries(gui_forms_linear_light_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_linear_light_tests COMMAND gui_forms_linear_light_tests)
# What GUI.Forms takes from STXlib's math (stxlib/math.hpp) since engine_math
# went: exact quarter turns with +0 zeros through the rotations, the effect
# vocabulary's sine, the scales' exact decades.
add_executable(gui_forms_math_seat_tests tests/math_seat_tests.cpp)
target_link_libraries(gui_forms_math_seat_tests PRIVATE gui_forms_plot_primitives gui_forms_core stxlib::algorithms)
add_test(NAME gui_forms_math_seat_tests COMMAND gui_forms_math_seat_tests)
add_executable(gui_forms_engine_expression_tests tests/engine_expression_tests.cpp)
target_link_libraries(gui_forms_engine_expression_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_engine_expression_tests COMMAND gui_forms_engine_expression_tests)
add_executable(gui_forms_engine_input_tests tests/engine_input_tests.cpp)
target_link_libraries(gui_forms_engine_input_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_input_tests COMMAND gui_forms_engine_input_tests)
add_executable(gui_forms_engine_motion_tests tests/engine_motion_tests.cpp)
target_link_libraries(gui_forms_engine_motion_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_motion_tests COMMAND gui_forms_engine_motion_tests)
add_executable(gui_forms_engine_primitive_tests tests/engine_primitive_tests.cpp)
target_link_libraries(gui_forms_engine_primitive_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_engine_primitive_tests COMMAND gui_forms_engine_primitive_tests)
add_executable(gui_forms_engine_relief_tests tests/engine_relief_tests.cpp)
target_link_libraries(gui_forms_engine_relief_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_relief_tests COMMAND gui_forms_engine_relief_tests)
add_executable(gui_forms_engine_scale_slot_tests tests/engine_scale_slot_tests.cpp)
target_link_libraries(gui_forms_engine_scale_slot_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_scale_slot_tests COMMAND gui_forms_engine_scale_slot_tests)
add_executable(gui_forms_engine_motion_curve_tests tests/engine_motion_curve_tests.cpp)
target_link_libraries(gui_forms_engine_motion_curve_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_motion_curve_tests COMMAND gui_forms_engine_motion_curve_tests)
add_executable(gui_forms_engine_material_tests tests/engine_material_tests.cpp)
target_link_libraries(gui_forms_engine_material_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_material_tests COMMAND gui_forms_engine_material_tests)
add_executable(gui_forms_engine_authored_material_tests tests/engine_authored_material_tests.cpp)
target_link_libraries(gui_forms_engine_authored_material_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_authored_material_tests COMMAND gui_forms_engine_authored_material_tests)
add_executable(gui_forms_engine_recipe_field_tests tests/engine_recipe_field_tests.cpp)
target_link_libraries(gui_forms_engine_recipe_field_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_recipe_field_tests COMMAND gui_forms_engine_recipe_field_tests)
add_executable(gui_forms_engine_procedural_tests tests/engine_procedural_tests.cpp)
target_link_libraries(gui_forms_engine_procedural_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_procedural_tests COMMAND gui_forms_engine_procedural_tests)
# Surface finishes (skeudoindustrial surfaces, phase 1): the kernel's
# bytes against the JavaScript reference, damage invariance, the
# material layer and finish(); --measure and --preview <dir>.
add_executable(gui_forms_engine_finish_tests tests/engine_finish_tests.cpp)
target_link_libraries(gui_forms_engine_finish_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_finish_tests COMMAND gui_forms_engine_finish_tests)
add_executable(gui_forms_engine_finish_tile_tests tests/engine_finish_tile_tests.cpp)
target_link_libraries(gui_forms_engine_finish_tile_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_finish_tile_tests COMMAND gui_forms_engine_finish_tile_tests)
# Gradient dithering (MaterialDither): the tables, banding metrics,
# determinism, damage invariance at scales 1 to 3, no swimming under a
# scroll, slices and spans keeping the pattern, gradient-dither and the
# metallic-fade recipe; --preview <dir> writes the fade as PNG files.
add_executable(gui_forms_engine_dither_tests tests/engine_dither_tests.cpp)
target_link_libraries(gui_forms_engine_dither_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_dither_tests COMMAND gui_forms_engine_dither_tests)
# Lamps and lit keys as baked light planes (phase 3): the bake file,
# the composite, the envelopes and the cache; --preview <out> <bakes>.
add_executable(gui_forms_engine_light_planes_tests tests/engine_light_planes_tests.cpp)
target_link_libraries(gui_forms_engine_light_planes_tests PRIVATE gui_forms_controls stxlib::algorithms)
add_test(NAME gui_forms_engine_light_planes_tests COMMAND gui_forms_engine_light_planes_tests)
# The light map's legend-free bakes (key, bezel): the sheets compile, the
# bezel's centre is open, and both are laid in nine slices.
add_executable(gui_forms_light_map_bake_tests tests/light_map_bake_tests.cpp)
target_link_libraries(gui_forms_light_map_bake_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_light_map_bake_tests COMMAND gui_forms_light_map_bake_tests)
# The light map over its part's material (over_material): the material
# alone where the bezel is clear, the bezel laid over it at the rim, the
# material's shadow in the margin; over_material 0 unchanged.
add_executable(gui_forms_light_map_over_material_tests tests/light_map_over_material_tests.cpp)
target_link_libraries(gui_forms_light_map_over_material_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_light_map_over_material_tests COMMAND gui_forms_light_map_over_material_tests)
add_executable(gui_forms_engine_slice_tests tests/engine_slice_tests.cpp)
target_link_libraries(gui_forms_engine_slice_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_slice_tests COMMAND gui_forms_engine_slice_tests)
add_executable(gui_forms_engine_rim_relief_tests tests/engine_rim_relief_tests.cpp)
target_link_libraries(gui_forms_engine_rim_relief_tests PRIVATE gui_forms_controls stxlib::algorithms)
add_test(NAME gui_forms_engine_rim_relief_tests COMMAND gui_forms_engine_rim_relief_tests)
# The overlay image (owner 2026-11-29): overlay-image lowers and assembles,
# weighs nothing in the material bake, and candy's large well is accepted.
add_executable(gui_forms_engine_overlay_image_tests tests/engine_overlay_image_tests.cpp)
target_link_libraries(gui_forms_engine_overlay_image_tests PRIVATE gui_forms_controls stxlib::algorithms)
add_test(NAME gui_forms_engine_overlay_image_tests COMMAND gui_forms_engine_overlay_image_tests)

add_executable(gui_forms_engine_retained_tests tests/engine_retained_tests.cpp)
target_link_libraries(gui_forms_engine_retained_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_retained_tests COMMAND gui_forms_engine_retained_tests)

add_executable(gui_forms_engine_glass_tests tests/engine_glass_tests.cpp)
target_link_libraries(gui_forms_engine_glass_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_glass_tests COMMAND gui_forms_engine_glass_tests)
add_executable(gui_forms_engine_backdrop_tests tests/engine_backdrop_tests.cpp)
target_link_libraries(gui_forms_engine_backdrop_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_backdrop_tests COMMAND gui_forms_engine_backdrop_tests)
add_executable(gui_forms_engine_reflection_tests tests/engine_reflection_tests.cpp)
target_link_libraries(gui_forms_engine_reflection_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_reflection_tests COMMAND gui_forms_engine_reflection_tests)
add_executable(gui_forms_engine_backplane_replay_tests tests/engine_backplane_replay_tests.cpp)
target_link_libraries(gui_forms_engine_backplane_replay_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_backplane_replay_tests COMMAND gui_forms_engine_backplane_replay_tests)
add_executable(gui_forms_engine_light_tests tests/engine_light_tests.cpp)
target_link_libraries(gui_forms_engine_light_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_light_tests COMMAND gui_forms_engine_light_tests)
add_executable(gui_forms_engine_pop_tests tests/engine_pop_tests.cpp)
target_link_libraries(gui_forms_engine_pop_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_pop_tests COMMAND gui_forms_engine_pop_tests)

# T2's gate evidence (E11): every registered primitive's and every feature
# sample's reference images, the census of features, and the idle-frame
# counters, written as a manifest that CI compares across hosts
# (tools/engine_gate.py).
add_executable(gui_forms_engine_gate_tests tests/engine_gate_tests.cpp)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    # The census names every value of the engine's vocabulary in a switch:
    # a value added without a name (and a feature sample) fails the build.
    set_source_files_properties(tests/engine_gate_tests.cpp PROPERTIES COMPILE_OPTIONS "-Werror=switch")
endif()
target_link_libraries(gui_forms_engine_gate_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_gate_tests COMMAND gui_forms_engine_gate_tests)

add_executable(gui_forms_sha256_tests tests/sha256_tests.cpp)
target_link_libraries(gui_forms_sha256_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_sha256_tests COMMAND gui_forms_sha256_tests)

# The bundled font set over the platform's sealed pages (item 4, step 3); the fault mode
# must end in the platform's protection fault (cmake/expect_fault.cmake).
add_executable(gui_forms_bundled_font_set_tests
    tests/bundled_font_set_tests.cpp $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
target_link_libraries(gui_forms_bundled_font_set_tests PRIVATE gui_forms_core)
# The pack tests read the container's index to alter a stored CRC-32C, through the stx
# package's loader, which Core links.
target_link_libraries(gui_forms_bundled_font_set_tests PRIVATE stx_fontpack::stx_fontpack)
gui_forms_test_paths(gui_forms_bundled_font_set_tests GUI_FORMS_SOURCE
    GUI_FORMS_TEST_FONT_DIRECTORY assets/fonts)
add_test(NAME gui_forms_bundled_font_set_tests COMMAND gui_forms_bundled_font_set_tests)
add_test(NAME gui_forms_bundled_font_set_write_faults
         COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_bundled_font_set_tests>
                 -DMODE=--write-sealed
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fault.cmake)

add_executable(gui_forms_engine_fill_shape_tests tests/engine_fill_shape_tests.cpp)
target_link_libraries(gui_forms_engine_fill_shape_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_fill_shape_tests COMMAND gui_forms_engine_fill_shape_tests)
add_executable(gui_forms_engine_filter_blend_tests tests/engine_filter_blend_tests.cpp)
target_link_libraries(gui_forms_engine_filter_blend_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engine_filter_blend_tests COMMAND gui_forms_engine_filter_blend_tests)

add_executable(gui_forms_damage_clip_tests tests/damage_clip_tests.cpp)
target_link_libraries(gui_forms_damage_clip_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_damage_clip_tests COMMAND gui_forms_damage_clip_tests)
add_executable(gui_forms_invalidation_overlay_tests tests/invalidation_overlay_tests.cpp)
target_link_libraries(gui_forms_invalidation_overlay_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_invalidation_overlay_tests COMMAND gui_forms_invalidation_overlay_tests)
add_executable(gui_forms_blend_study_tests tests/blend_study_tests.cpp)
target_link_libraries(gui_forms_blend_study_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_blend_study_tests COMMAND gui_forms_blend_study_tests)
add_executable(gui_forms_business_card_tests tests/business_card_tests.cpp)
target_include_directories(gui_forms_business_card_tests PRIVATE tests)
target_link_libraries(gui_forms_business_card_tests PRIVATE gui_forms_host_headless)
add_test(NAME gui_forms_business_card_tests COMMAND gui_forms_business_card_tests)

add_executable(gui_forms_segment_tests tests/segment_tests.cpp)
target_link_libraries(gui_forms_segment_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_segment_tests COMMAND gui_forms_segment_tests)
add_executable(gui_forms_tracker_record_tests tests/tracker_record_tests.cpp)
target_link_libraries(gui_forms_tracker_record_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_tracker_record_tests COMMAND gui_forms_tracker_record_tests)
# Stage C: state-only marks (enablement, activity) against the routine.
add_executable(gui_forms_state_only_marks_tests tests/state_only_marks_tests.cpp)
target_link_libraries(gui_forms_state_only_marks_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_state_only_marks_tests COMMAND gui_forms_state_only_marks_tests)
add_executable(gui_forms_content_marks_tests tests/content_marks_tests.cpp)
target_link_libraries(gui_forms_content_marks_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_content_marks_tests COMMAND gui_forms_content_marks_tests)
add_executable(gui_forms_frame_bits_tests tests/frame_bits_tests.cpp)
target_link_libraries(gui_forms_frame_bits_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_frame_bits_tests COMMAND gui_forms_frame_bits_tests)
add_executable(gui_forms_paint_list_tests tests/paint_list_tests.cpp)
target_link_libraries(gui_forms_paint_list_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_paint_list_tests COMMAND gui_forms_paint_list_tests)
add_executable(gui_forms_invalidation_fixes_tests tests/invalidation_fixes_tests.cpp)
target_link_libraries(gui_forms_invalidation_fixes_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_invalidation_fixes_tests COMMAND gui_forms_invalidation_fixes_tests)
add_executable(gui_forms_recorded_paint_list_tests tests/recorded_paint_list_tests.cpp)
target_link_libraries(gui_forms_recorded_paint_list_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_recorded_paint_list_tests COMMAND gui_forms_recorded_paint_list_tests)
add_executable(gui_forms_frame_plan_tests tests/frame_plan_tests.cpp)
target_link_libraries(gui_forms_frame_plan_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_frame_plan_tests COMMAND gui_forms_frame_plan_tests)
add_executable(gui_forms_frame_gather_tests tests/frame_gather_tests.cpp)
target_link_libraries(gui_forms_frame_gather_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_frame_gather_tests COMMAND gui_forms_frame_gather_tests)
# LEGACY_INVENTORY R1 stage 1's gate: planned frames with no legacy item,
# whole picture or window-chunk command, on a page and on every Gallery page.
add_executable(gui_forms_legacy_counter_tests tests/legacy_counter_tests.cpp)
target_link_libraries(gui_forms_legacy_counter_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_legacy_counter_tests COMMAND gui_forms_legacy_counter_tests)
if(TARGET gui_forms_gallery_controls)
    add_executable(gui_forms_legacy_gallery_counter_tests tests/legacy_gallery_counter_tests.cpp)
    target_link_libraries(gui_forms_legacy_gallery_counter_tests PRIVATE gui_forms_gallery_controls gui_forms_gallery_graphics)
    add_test(NAME gui_forms_legacy_gallery_counter_tests COMMAND gui_forms_legacy_gallery_counter_tests)
endif()
# Drawing sub-plans 9 and 11: direct emission, list comparison, the keep
# policy and the keeper; sub-plan 8 groups and the Skia maker need the
# renderer.
add_executable(gui_forms_direct_items_tests tests/direct_items_tests.cpp)
target_link_libraries(gui_forms_direct_items_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_direct_items_tests COMMAND gui_forms_direct_items_tests)
add_executable(gui_forms_paint_keep_tests tests/paint_keep_tests.cpp)
target_link_libraries(gui_forms_paint_keep_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_paint_keep_tests COMMAND gui_forms_paint_keep_tests)
if(TARGET gui_forms_skia)
    add_executable(gui_forms_paint_group_items_tests tests/paint_group_items_tests.cpp)
    target_link_libraries(gui_forms_paint_group_items_tests PRIVATE
        gui_forms_skia gui_forms_controls stx_skia::stx_skia)
    add_test(NAME gui_forms_paint_group_items_tests COMMAND gui_forms_paint_group_items_tests)
    add_executable(gui_forms_paint_keep_skia_tests tests/paint_keep_skia_tests.cpp)
    target_link_libraries(gui_forms_paint_keep_skia_tests PRIVATE
        gui_forms_skia gui_forms_controls stx_skia::stx_skia)
    add_test(NAME gui_forms_paint_keep_skia_tests COMMAND gui_forms_paint_keep_skia_tests)
endif()
add_executable(gui_forms_engines_tests tests/engines_tests.cpp)
target_link_libraries(gui_forms_engines_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_engines_tests COMMAND gui_forms_engines_tests)
add_executable(gui_forms_draw_path_tests tests/draw_path_tests.cpp)
target_link_libraries(gui_forms_draw_path_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_draw_path_tests COMMAND gui_forms_draw_path_tests)
add_executable(gui_forms_draw_order_tests tests/draw_order_tests.cpp)
target_link_libraries(gui_forms_draw_order_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_draw_order_tests COMMAND gui_forms_draw_order_tests)
# Stage C: item pieces, kept on a scroll, against pieces off.
add_executable(gui_forms_item_piece_tests tests/item_piece_tests.cpp)
target_link_libraries(gui_forms_item_piece_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_item_piece_tests COMMAND gui_forms_item_piece_tests)
# Stage C: VirtualRowsView's rows as item pieces against pieces off.
add_executable(gui_forms_virtual_rows_piece_tests tests/virtual_rows_piece_tests.cpp)
target_link_libraries(gui_forms_virtual_rows_piece_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_virtual_rows_piece_tests COMMAND gui_forms_virtual_rows_piece_tests)
# Stage C, defect 1: the stable semantic snapshot clears semantic dirt.
add_executable(gui_forms_semantic_dirt_tests tests/semantic_dirt_tests.cpp)
target_link_libraries(gui_forms_semantic_dirt_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_semantic_dirt_tests COMMAND gui_forms_semantic_dirt_tests)
# Stage C: a mark read from another thread does not settle.
add_executable(gui_forms_read_settle_tests tests/read_settle_tests.cpp)
target_link_libraries(gui_forms_read_settle_tests PRIVATE gui_forms_controls Threads::Threads)
add_test(NAME gui_forms_read_settle_tests COMMAND gui_forms_read_settle_tests)
# Stage C: the handover to presenting (an initializing control keeps its
# last specification; the model veil is gathered before presenting).
add_executable(gui_forms_presenting_handover_tests tests/presenting_handover_tests.cpp)
target_link_libraries(gui_forms_presenting_handover_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_presenting_handover_tests COMMAND gui_forms_presenting_handover_tests)
add_executable(gui_forms_published_state_tests tests/published_state_tests.cpp)
target_link_libraries(gui_forms_published_state_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_published_state_tests COMMAND gui_forms_published_state_tests)
# Published checking's negative test: with checking on, a sampled type
# constant that differs from the virtual fails fast (cmake/expect_fail_fast.cmake).
add_executable(gui_forms_published_checking_fail_fast tests/published_checking_fail_fast.cpp)
target_link_libraries(gui_forms_published_checking_fail_fast PRIVATE gui_forms_controls)
add_test(NAME gui_forms_published_checking_plain COMMAND gui_forms_published_checking_fail_fast plain)
set_tests_properties(gui_forms_published_checking_plain PROPERTIES PASS_REGULAR_EXPRESSION "published checking: ok")
add_test(NAME gui_forms_published_checking_fail_fast
         COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_published_checking_fail_fast> -DMODE=shifted
                 "-DEXPECTED=GUI.Forms: fatal exception at control.published_checking: published checking: [a-z_]+ answers differently from its sampled answer: paints_content"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fail_fast.cmake)
# Stage B: a published state sample that differs from the virtual when the
# paint pass reads it fails fast.
add_test(NAME gui_forms_published_states_fail_fast
         COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_published_checking_fail_fast> -DMODE=states
                 "-DEXPECTED=GUI.Forms: fatal exception at control.published_checking: published checking: [a-z_]+ states differ from its published states in the paint pass"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fail_fast.cmake)
# Stage C: a keyed part entry of a class with drawn facts that differs from
# its declaration fails fast; one that agrees passes.
add_test(NAME gui_forms_published_drawn_fail_fast
         COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_published_checking_fail_fast> -DMODE=drawn
                 "-DEXPECTED=GUI.Forms: fatal exception at surface_root.published_checking: published checking: [a-z_]+ part [a-z_]+ drawn at"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fail_fast.cmake)
add_test(NAME gui_forms_published_declared_astray_fail_fast
         COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_published_checking_fail_fast> -DMODE=astray
                 "-DEXPECTED=GUI.Forms: fatal exception at surface_root.published_checking: published checking: [a-z_]+ part [a-z_]+ drawn at"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fail_fast.cmake)
add_test(NAME gui_forms_published_unkeyed_fail_fast
         COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_published_checking_fail_fast> -DMODE=unkeyed
                 "-DEXPECTED=GUI.Forms: fatal exception at surface_root.published_checking: published checking: [a-z_]+ drew an unkeyed part at"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fail_fast.cmake)
# E-4: a control the draw walk reaches with no current description (a hole)
# fails fast under checking.
add_test(NAME gui_forms_published_hole_fail_fast
         COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_published_checking_fail_fast> -DMODE=hole
                 "-DEXPECTED=GUI.Forms: fatal exception at surface_root.frame_hole: published checking: control '[a-z.]+' is drawn with no current description"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fail_fast.cmake)
add_test(NAME gui_forms_published_drawn_plain COMMAND gui_forms_published_checking_fail_fast declared)
set_tests_properties(gui_forms_published_drawn_plain PROPERTIES PASS_REGULAR_EXPRESSION "published checking: ok")
# Stage C: a published visual outset that differs from the virtual when the
# paint pass reads it fails fast.
add_test(NAME gui_forms_published_outsets_fail_fast
         COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_published_checking_fail_fast> -DMODE=outsets
                 "-DEXPECTED=GUI.Forms: fatal exception at control.published_checking: published checking: [a-z_]+ visual outsets differ from its published outsets in the paint pass"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fail_fast.cmake)
# Stage B's reference: retained presenting against the immediate path, the
# same painter calls for every stock specimen in six states, and with the
# skia raster the same pixels.
if(TARGET gui_forms_skia)
    add_executable(gui_forms_retained_reference_tests tests/retained_reference_tests.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/runtime/offscreen/offscreen_raster_create.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    target_compile_definitions(gui_forms_retained_reference_tests PRIVATE GUI_FORMS_REFERENCE_PIXELS
        GUI_FORMS_TEST_FONT_DIR="${GUI_FORMS_SOURCE_DIR}/assets/fonts")
    target_link_libraries(gui_forms_retained_reference_tests PRIVATE gui_forms_controls gui_forms_skia)
else()
    add_executable(gui_forms_retained_reference_tests tests/retained_reference_tests.cpp)
    target_link_libraries(gui_forms_retained_reference_tests PRIVATE gui_forms_controls)
endif()
add_test(NAME gui_forms_retained_reference_tests COMMAND gui_forms_retained_reference_tests)
# Stage B: the specification block, transition frames without the routine,
# late marks, owner-keyed part records, the switch.
add_executable(gui_forms_retained_presenting_tests tests/retained_presenting_tests.cpp)
target_link_libraries(gui_forms_retained_presenting_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_retained_presenting_tests COMMAND gui_forms_retained_presenting_tests)
# Stage B: following the framework's states by remembered variants.
add_executable(gui_forms_following_variant_tests tests/following_variant_tests.cpp)
target_link_libraries(gui_forms_following_variant_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_following_variant_tests COMMAND gui_forms_following_variant_tests)
add_executable(gui_forms_tree_cost_tests tests/tree_cost_tests.cpp)
target_link_libraries(gui_forms_tree_cost_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_tree_cost_tests COMMAND gui_forms_tree_cost_tests)
add_executable(gui_forms_control_core_tests tests/control_core_tests.cpp)
target_link_libraries(gui_forms_control_core_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_control_core_tests COMMAND gui_forms_control_core_tests)
add_executable(gui_forms_window_correctness_tests tests/window_correctness_tests.cpp)
target_link_libraries(gui_forms_window_correctness_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_window_correctness_tests COMMAND gui_forms_window_correctness_tests)
add_executable(gui_forms_property_capability_tests tests/property_capability_tests.cpp)
target_link_libraries(gui_forms_property_capability_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_property_capability_tests COMMAND gui_forms_property_capability_tests)
# STXC H2: the table template (PropertySpec) and the declared ranges.
add_executable(gui_forms_property_spec_tests tests/property_spec_tests.cpp)
target_link_libraries(gui_forms_property_spec_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_property_spec_tests COMMAND gui_forms_property_spec_tests)
# STXC wave 2: index properties as value types (RequestedIndex,
# SelectionIndex) and the requested_index range.
add_executable(gui_forms_property_index_tests tests/property_index_tests.cpp)
target_link_libraries(gui_forms_property_index_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_property_index_tests COMMAND gui_forms_property_index_tests)
# STXC wave 2: geometric growth (storage_growth.hpp's reserve_one_more,
# reserve_more and reserve_at_least) instead of exact reserves.
add_executable(gui_forms_storage_growth_tests tests/storage_growth_tests.cpp)
target_link_libraries(gui_forms_storage_growth_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_storage_growth_tests COMMAND gui_forms_storage_growth_tests)
# Rollup 2: ProcessStatic, a static built once in place and never destroyed,
# in place of a leaked `new` singleton (process_static.hpp).
add_executable(gui_forms_process_static_tests tests/process_static_tests.cpp)
target_link_libraries(gui_forms_process_static_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_process_static_tests COMMAND gui_forms_process_static_tests)
# STXC H1: as_type, the one property-value conversion path.
add_executable(gui_forms_property_conversion_tests tests/property_conversion_tests.cpp)
target_link_libraries(gui_forms_property_conversion_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_property_conversion_tests COMMAND gui_forms_property_conversion_tests)
# STXC H3: the property-range engine. Boundary values through every door
# (table, member API, form loader, C ABI where built), then layout, paint,
# hit test and input, then a reread of every property; the sanitize kind
# runs it under ASan and UBSan. cmake/property_range_engine.cmake resumes
# after an immediate fail_fast in a write (a pass) and fails on anything
# later. `ranges` is the run-time declared-range gate. The nightly run adds
# -DFULL=ON (every value and door). The engine runs as
# GUI_FORMS_PROPERTY_RANGE_SHARDS tests, each a round-robin share of the
# registry types: in one process it outran the 60 s test watchdog on a
# two-core Windows machine (owner, 2026-11-29: any test over a minute is a
# problem; split, never raise the limit).
add_executable(gui_forms_property_range_tests tests/property_range/property_range_tests.cpp)
target_link_libraries(gui_forms_property_range_tests PRIVATE gui_forms_controls)
if(TARGET gui_forms_abi_objects)
    target_link_libraries(gui_forms_property_range_tests PRIVATE gui_forms_abi_objects gui_forms_application)
    target_compile_definitions(gui_forms_property_range_tests PRIVATE GUI_FORMS_PROPERTY_RANGE_ABI=1)
endif()
add_test(NAME gui_forms_property_range_declared_tests COMMAND gui_forms_property_range_tests ranges)
# The declared fail-fast sites of the cache's source tree
# (tools/declared_fail_fast_sites.py): the engine and the bit-flip battery
# accept a fail_fast in a write only at one of them. Without Python every
# site is accepted.
set(GUI_FORMS_DECLARED_FAIL_FAST_SITES "")
add_custom_target(gui_forms_declared_fail_fast_sites)
if(Python3_EXECUTABLE)
    set(GUI_FORMS_DECLARED_FAIL_FAST_SITES ${CMAKE_CURRENT_BINARY_DIR}/declared_fail_fast_sites.txt)
    add_custom_command(OUTPUT ${GUI_FORMS_DECLARED_FAIL_FAST_SITES}
                       COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tools/declared_fail_fast_sites.py
                               ${GUI_FORMS_SOURCE_DIR} ${GUI_FORMS_DECLARED_FAIL_FAST_SITES}
                       DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tools/declared_fail_fast_sites.py
                       COMMENT "Listing the declared fail-fast sites")
    add_custom_target(gui_forms_declared_fail_fast_site_list DEPENDS ${GUI_FORMS_DECLARED_FAIL_FAST_SITES})
    add_dependencies(gui_forms_declared_fail_fast_sites gui_forms_declared_fail_fast_site_list)
endif()
add_dependencies(gui_forms_property_range_tests gui_forms_declared_fail_fast_sites)
# The optimisation divergence job (tools/divergence/divergence_builds.py,
# docs/divergence_builds.md) sets GUI_FORMS_DIVERGENCE_DIGEST_DIR: each
# property-range and bit-flip test then writes its per-case lines and frame
# digests to <dir>/<test>.tsv. Empty (the default) writes none.
set(GUI_FORMS_DIVERGENCE_DIGEST_DIR "" CACHE PATH
    "Where the property-range and bit-flip tests write their per-case digests (the divergence job)")
# The job's probe (tools/divergence/divergence_probe.cpp): seeded divergences
# the job must catch and attribute before it runs the oracle. Not a ctest;
# only the job's trees build it.
option(GUI_FORMS_DIVERGENCE_PROBE "Build gui_forms_divergence_probe for tools/divergence/divergence_builds.py" OFF)
if(GUI_FORMS_DIVERGENCE_PROBE)
    add_executable(gui_forms_divergence_probe tools/divergence/divergence_probe.cpp)
endif()
set(GUI_FORMS_PROPERTY_RANGE_SHARDS 12 CACHE STRING "Tests the property-range engine is split into")
math(EXPR _gui_property_range_last "${GUI_FORMS_PROPERTY_RANGE_SHARDS} - 1")
foreach(_gui_property_range_shard RANGE 0 ${_gui_property_range_last})
    set(_gui_property_range_name gui_forms_property_range_engine_${_gui_property_range_shard}_tests)
    set(_gui_property_range_digest "")
    if(GUI_FORMS_DIVERGENCE_DIGEST_DIR)
        set(_gui_property_range_digest -DDIGEST=${GUI_FORMS_DIVERGENCE_DIGEST_DIR}/${_gui_property_range_name}.tsv)
    endif()
    add_test(NAME ${_gui_property_range_name}
             COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_property_range_tests>
                     -DPROGRESS=${CMAKE_CURRENT_BINARY_DIR}/property_range_engine_${_gui_property_range_shard}.progress
                     -DSHARD=${_gui_property_range_shard}/${GUI_FORMS_PROPERTY_RANGE_SHARDS}
                     -DDECLARED_SITES=${GUI_FORMS_DECLARED_FAIL_FAST_SITES}
                     ${_gui_property_range_digest}
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/property_range_engine.cmake)
endforeach()
# The bit-flip battery (roadmap LTS section 3; the state hunt's run 7
# method): one flipped bit in every writable property's held value, and in
# every byte of a seed form document, theme sheet, theme manifest, composite
# control document and PNG, each then laid out, painted (with an offscreen
# raster where gui_forms_skia is built), hit tested and driven. The sanitize
# kind runs it under ASan and UBSan; cmake/bit_flip_runner.cmake resumes
# after a fail_fast in a write or load at a declared site and fails on
# anything else, on a watchdog time bound and on a memory bound. Sharded so
# each test stays inside the one-minute budget.
add_executable(gui_forms_bit_flip_tests tests/property_range/bit_flip_tests.cpp)
target_link_libraries(gui_forms_bit_flip_tests PRIVATE gui_forms_controls)
if(TARGET gui_forms_skia)
    target_sources(gui_forms_bit_flip_tests PRIVATE
        ${GUI_FORMS_SOURCE_DIR}/src/runtime/offscreen/offscreen_raster_create.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_bit_flip_tests GUI_FORMS_SOURCE GUI_FORMS_TEST_FONT_DIR assets/fonts)
    target_link_libraries(gui_forms_bit_flip_tests PRIVATE gui_forms_skia)
    target_compile_definitions(gui_forms_bit_flip_tests PRIVATE GUI_FORMS_BIT_FLIP_RASTER=1)
endif()
add_dependencies(gui_forms_bit_flip_tests gui_forms_declared_fail_fast_sites)
set(GUI_FORMS_BIT_FLIP_LIVE_SHARDS 16 CACHE STRING "Tests the live bit-flip battery is split into")
set(GUI_FORMS_BIT_FLIP_DOCUMENT_SHARDS 4 CACHE STRING "Tests each document kind of the bit-flip battery is split into")
function(gui_forms_add_bit_flip_tests mode kind shards)
    math(EXPR last "${shards} - 1")
    set(name ${mode})
    set(kind_argument "")
    if(kind)
        set(name ${mode}_${kind})
        set(kind_argument -DKIND=${kind})
    endif()
    foreach(shard RANGE 0 ${last})
        set(digest_argument "")
        if(GUI_FORMS_DIVERGENCE_DIGEST_DIR)
            set(digest_argument
                -DDIGEST=${GUI_FORMS_DIVERGENCE_DIGEST_DIR}/gui_forms_bit_flip_${name}_${shard}_tests.tsv)
        endif()
        add_test(NAME gui_forms_bit_flip_${name}_${shard}_tests
                 COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_bit_flip_tests> -DMODE=${mode}
                         ${kind_argument} -DSHARD=${shard}/${shards}
                         -DPROGRESS=${CMAKE_CURRENT_BINARY_DIR}/bit_flip_${name}_${shard}.progress
                         -DDECLARED_SITES=${GUI_FORMS_DECLARED_FAIL_FAST_SITES}
                         ${digest_argument}
                         -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/bit_flip_runner.cmake)
    endforeach()
endfunction()
gui_forms_add_bit_flip_tests(live "" ${GUI_FORMS_BIT_FLIP_LIVE_SHARDS})
foreach(_gui_bit_flip_kind form theme pack control image)
    gui_forms_add_bit_flip_tests(documents ${_gui_bit_flip_kind} ${GUI_FORMS_BIT_FLIP_DOCUMENT_SHARDS})
endforeach()
gui_forms_add_fuzz_test(property_range SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/property_range_fuzz.cpp
                        LIBRARIES gui_forms_controls)
# Written by tools/property_codemod.py tests from tools/property_families/.
add_executable(gui_forms_property_family_generated_tests tests/property_family_generated_tests.cpp)
target_link_libraries(gui_forms_property_family_generated_tests PRIVATE gui_forms_lab gui_forms_demo_controls)
add_test(NAME gui_forms_property_family_generated_tests COMMAND gui_forms_property_family_generated_tests)

add_executable(gui_forms_damage_rectangles_tests tests/damage_rectangles_tests.cpp)
target_link_libraries(gui_forms_damage_rectangles_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_damage_rectangles_tests COMMAND gui_forms_damage_rectangles_tests)

add_executable(gui_forms_binary_search_tests tests/binary_search_tests.cpp)
target_link_libraries(gui_forms_binary_search_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_binary_search_tests COMMAND gui_forms_binary_search_tests)

add_executable(gui_forms_sort_algorithm_tests tests/sort_algorithm_tests.cpp)
target_link_libraries(gui_forms_sort_algorithm_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_sort_algorithm_tests COMMAND gui_forms_sort_algorithm_tests)

add_executable(gui_forms_sort_lab tools/sort_lab.cpp)
target_link_libraries(gui_forms_sort_lab PRIVATE gui_forms_core)

add_executable(gui_forms_image_patch_lab tools/image_patch_lab.cpp)
target_link_libraries(gui_forms_image_patch_lab PRIVATE gui_forms_core)

add_executable(gui_forms_callback_lab tools/callback_lab.cpp)
target_link_libraries(gui_forms_callback_lab PRIVATE gui_forms_core)
# The dark colour rule as a filter, for tools/relocate_colours.py.
add_executable(gui_forms_dark_colour tools/dark_colour.cpp)
target_link_libraries(gui_forms_dark_colour PRIVATE gui_forms_core)

if(TARGET gui_forms_skia)
    add_executable(gui_forms_concise_authoring_lab tools/concise_authoring_lab.cpp)
    target_link_libraries(gui_forms_concise_authoring_lab PRIVATE gui_forms_controls gui_forms_skia)
endif()
add_executable(gui_forms_owned_event_lab tools/owned_event_lab.cpp)
target_link_libraries(gui_forms_owned_event_lab PRIVATE gui_forms_core)
add_executable(gui_forms_property_capability_lab tools/property_capability_lab.cpp)
target_link_libraries(gui_forms_property_capability_lab PRIVATE gui_forms_controls)

add_executable(gui_forms_delegate_event_tests tests/delegate_event_tests.cpp)
target_link_libraries(gui_forms_delegate_event_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_delegate_event_tests COMMAND gui_forms_delegate_event_tests)

add_executable(gui_forms_live_surface_pacer_tests tests/live_surface_pacer_tests.cpp)
target_link_libraries(gui_forms_live_surface_pacer_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_live_surface_pacer_tests COMMAND gui_forms_live_surface_pacer_tests)
# Preview availability: PublicationGate, PublicationHandle and FramePublication.
add_executable(gui_forms_publication_tests tests/publication_tests.cpp)
target_link_libraries(gui_forms_publication_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_publication_tests COMMAND gui_forms_publication_tests)
add_executable(gui_forms_content_surface_tests tests/content_surface_tests.cpp)
target_link_libraries(gui_forms_content_surface_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_content_surface_tests COMMAND gui_forms_content_surface_tests)
set_tests_properties(gui_forms_content_surface_tests PROPERTIES TIMEOUT 60)
add_executable(gui_forms_content_termination_tests tests/content_termination_tests.cpp)
target_link_libraries(gui_forms_content_termination_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_content_termination_tests COMMAND gui_forms_content_termination_tests)
set_tests_properties(gui_forms_content_termination_tests PROPERTIES TIMEOUT 60)
add_executable(gui_forms_content_text_editor_tests tests/content_text_editor_tests.cpp)
target_link_libraries(gui_forms_content_text_editor_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_content_text_editor_tests COMMAND gui_forms_content_text_editor_tests)
set_tests_properties(gui_forms_content_text_editor_tests PROPERTIES TIMEOUT 60)
# The run-time path rule itself (tests/support/test_paths.hpp,
# cmake/TestPaths.cmake): overrides, bundles, the program's directory and the
# build's paths, with one definition of each kind.
add_executable(gui_forms_test_paths_tests tests/test_paths_tests.cpp)
gui_forms_test_paths(gui_forms_test_paths_tests TESTS_SOURCE
    GUI_FORMS_TEST_PATHS_SELF tests/test_paths_tests.cpp)
gui_forms_test_program_path(gui_forms_test_paths_tests GUI_FORMS_TEST_PATHS_CHILD gui_forms_content_termination_tests)
add_test(NAME gui_forms_test_paths_tests COMMAND gui_forms_test_paths_tests)
set_tests_properties(gui_forms_test_paths_tests PROPERTIES TIMEOUT 60)
add_executable(gui_forms_sub_surface_tests tests/sub_surface_tests.cpp)
target_link_libraries(gui_forms_sub_surface_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_sub_surface_tests COMMAND gui_forms_sub_surface_tests)
set_tests_properties(gui_forms_sub_surface_tests PROPERTIES TIMEOUT 60)
# A program of its own: its one case fills the ManagedThread range, which is
# wholly free only before any other run of the process.
add_executable(gui_forms_sub_surface_full_range_tests tests/sub_surface_full_range_tests.cpp)
target_link_libraries(gui_forms_sub_surface_full_range_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_sub_surface_full_range_tests COMMAND gui_forms_sub_surface_full_range_tests)
set_tests_properties(gui_forms_sub_surface_full_range_tests PROPERTIES TIMEOUT 60)
add_executable(gui_forms_data_grid_view_cells_tests tests/data_grid_view_cells_tests.cpp)
target_link_libraries(gui_forms_data_grid_view_cells_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_data_grid_view_cells_tests COMMAND gui_forms_data_grid_view_cells_tests)
set_tests_properties(gui_forms_data_grid_view_cells_tests PROPERTIES TIMEOUT 60)
add_executable(gui_forms_live_surface_idle_wake_tests tests/live_surface_idle_wake_tests.cpp)
target_link_libraries(gui_forms_live_surface_idle_wake_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_live_surface_idle_wake_tests COMMAND gui_forms_live_surface_idle_wake_tests)
# A hang detector, not a speed budget: the test takes well under a second
# alone and must not fail because a loaded machine schedules its threads late.
set_tests_properties(gui_forms_live_surface_idle_wake_tests PROPERTIES TIMEOUT 60)

add_executable(gui_forms_threading_tests tests/threading_tests.cpp)
target_link_libraries(gui_forms_threading_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_threading_tests COMMAND gui_forms_threading_tests)
set_tests_properties(gui_forms_threading_tests PROPERTIES TIMEOUT 15)

add_executable(gui_forms_owned_event_tests tests/owned_event_tests.cpp)
target_link_libraries(gui_forms_owned_event_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_owned_event_tests COMMAND gui_forms_owned_event_tests)

# Every example in the API reference, generated from docs/library/docstrings/
# by tools/generate_library_docs.py, compiled and run without a host.
add_executable(gui_forms_doc_examples_tests tests/doc_examples_tests.cpp)
target_link_libraries(gui_forms_doc_examples_tests PRIVATE gui_forms_controls)
# The examples are the reference's snippets as written (gui_forms
# tools/generate_library_docs.py): a snippet names a value to show it and
# leaves a record's trailing fields to their defaults, so these two warnings
# do not apply to the generated file. A source property, so it comes after the
# hardening's -Wall -Wextra on the command line.
set_source_files_properties(tests/doc_examples_tests.cpp PROPERTIES
    COMPILE_OPTIONS "-Wno-unused-variable;-Wno-missing-field-initializers")
add_test(NAME gui_forms_doc_examples_tests COMMAND gui_forms_doc_examples_tests)
# The examples marked `// compile only` need a native host: they are
# compiled against the Application library but never linked or run.
if(TARGET gui_forms_application)
    add_library(gui_forms_doc_examples_compile_only OBJECT
        tests/doc_examples_compile_only.cpp)
    target_link_libraries(gui_forms_doc_examples_compile_only PRIVATE gui_forms_application)
endif()

add_executable(gui_forms_part_composite_tests tests/part_composite_tests.cpp)
target_link_libraries(gui_forms_part_composite_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_part_composite_tests COMMAND gui_forms_part_composite_tests)
add_executable(gui_forms_paint_group_tests tests/paint_group_tests.cpp)
target_link_libraries(gui_forms_paint_group_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_paint_group_tests COMMAND gui_forms_paint_group_tests)
add_executable(gui_forms_group_effect_tests tests/group_effect_tests.cpp)
target_link_libraries(gui_forms_group_effect_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_group_effect_tests COMMAND gui_forms_group_effect_tests)
add_executable(gui_forms_text_composite_tests tests/text_composite_tests.cpp)
# clip_mask.hpp's workspace holds stx_skia's polygon workspace (stx_skia/blit_kernels.hpp).
target_link_libraries(gui_forms_text_composite_tests PRIVATE gui_forms_core stx_skia::blit)
add_test(NAME gui_forms_text_composite_tests COMMAND gui_forms_text_composite_tests)
add_executable(gui_forms_live_surface_tests tests/live_surface_tests.cpp)
target_link_libraries(gui_forms_live_surface_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_live_surface_tests COMMAND gui_forms_live_surface_tests)
# Inventory pacing: the buffer ownership machine and buffer age reach into
# the library's private headers (src/core), as the IC declaration's table does.
add_executable(gui_forms_live_surface_slots_tests tests/live_surface_slots_tests.cpp)
target_link_libraries(gui_forms_live_surface_slots_tests PRIVATE gui_forms_core)
target_include_directories(gui_forms_live_surface_slots_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/src/core)
add_test(NAME gui_forms_live_surface_slots_tests COMMAND gui_forms_live_surface_slots_tests)
add_executable(gui_forms_opaque_live_surface_tests tests/opaque_live_surface_tests.cpp
    ${GUI_FORMS_SOURCE_DIR}/src/host/macos/application/live_surface_damage.cpp)
target_link_libraries(gui_forms_opaque_live_surface_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_opaque_live_surface_tests COMMAND gui_forms_opaque_live_surface_tests)

add_executable(gui_forms_text_store_tests tests/text_store_tests.cpp)
target_link_libraries(gui_forms_text_store_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_text_store_tests COMMAND gui_forms_text_store_tests)
# The markdown framework: parsing, source ranges, the cross-check against
# stx_rtf2md's normative reader over its dialect corpus, and RTF round trips.
add_executable(gui_forms_markdown_tests tests/markdown_tests.cpp)
target_link_libraries(gui_forms_markdown_tests PRIVATE gui_forms_core stx_rtf2md::stx_rtf2md)
# The corpus is stx's (stx_rtf2md/tests/corpus), installed with the stx package.
add_test(NAME gui_forms_markdown_tests
    COMMAND gui_forms_markdown_tests ${GUI_FORMS_STX_BUILD_PREFIX_DIR}/share/stx_text/rtf2md_corpus)
gui_forms_add_fuzz_test(markdown SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/markdown_fuzz.cpp LIBRARIES gui_forms_core)
gui_forms_add_fuzz_test(rtf_import SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/rtf_import_fuzz.cpp
    LIBRARIES gui_forms_core stx_rtf2md::stx_rtf2md
    ARGUMENTS ${GUI_FORMS_STX_BUILD_PREFIX_DIR}/share/stx_text/rtf2md_corpus)
add_executable(gui_forms_rtf_conversion_failure_tests tests/rtf_conversion_failure_tests.cpp)
target_link_libraries(gui_forms_rtf_conversion_failure_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_rtf_conversion_failure_tests COMMAND gui_forms_rtf_conversion_failure_tests)

add_executable(gui_forms_bounded_grapheme_tests tests/bounded_grapheme_tests.cpp)
target_include_directories(gui_forms_bounded_grapheme_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/src/core/text/unicode)
target_link_libraries(gui_forms_bounded_grapheme_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_bounded_grapheme_tests COMMAND gui_forms_bounded_grapheme_tests)

add_executable(gui_forms_document_view_tests tests/document_view_tests.cpp)
target_link_libraries(gui_forms_document_view_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_document_view_tests COMMAND gui_forms_document_view_tests)

add_executable(gui_forms_help_system_core_tests tests/help_system_core_tests.cpp)
target_link_libraries(gui_forms_help_system_core_tests PRIVATE gui_forms_controls gui_forms_core)
add_test(NAME gui_forms_help_system_core_tests COMMAND gui_forms_help_system_core_tests)
add_executable(gui_forms_locale_file_tests tests/locale_file_tests.cpp)
target_link_libraries(gui_forms_locale_file_tests PRIVATE gui_forms_controls gui_forms_core)
add_test(NAME gui_forms_locale_file_tests COMMAND gui_forms_locale_file_tests)
# The locale system's message packs, placeholders and language choice.
add_executable(gui_forms_message_catalog_tests tests/message_catalog_tests.cpp)
target_link_libraries(gui_forms_message_catalog_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_message_catalog_tests COMMAND gui_forms_message_catalog_tests)
gui_forms_add_fuzz_test(helpbook_section SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/helpbook_section_fuzz.cpp LIBRARIES gui_forms_core)

add_executable(gui_forms_xml_tests tests/xml_tests.cpp)
target_link_libraries(gui_forms_xml_tests PRIVATE gui_forms_core)
target_include_directories(gui_forms_xml_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/src/core/xml/xml_reader)
add_test(NAME gui_forms_xml_tests COMMAND gui_forms_xml_tests)
add_executable(gui_forms_json_reader_tests tests/json_reader_tests.cpp)
target_link_libraries(gui_forms_json_reader_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_json_reader_tests COMMAND gui_forms_json_reader_tests)
gui_forms_add_fuzz_test(json_reader SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/json_reader_fuzz.cpp LIBRARIES gui_forms_core)

# The theme language (stage T3): numbers, tokens, diagnostics, the syntax
# tree, selectors, values, the compiler, and the deterministic mutation
# run over the tokenizer, parser and value reader.
add_executable(gui_forms_theme_number_tests tests/theme_language/theme_number_tests.cpp)
target_link_libraries(gui_forms_theme_number_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_theme_number_tests COMMAND gui_forms_theme_number_tests)

add_executable(gui_forms_theme_tokenizer_tests tests/theme_language/theme_tokenizer_tests.cpp)
target_link_libraries(gui_forms_theme_tokenizer_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_theme_tokenizer_tests COMMAND gui_forms_theme_tokenizer_tests)

add_executable(gui_forms_theme_syntax_tests tests/theme_language/theme_syntax_tests.cpp)
target_link_libraries(gui_forms_theme_syntax_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_theme_syntax_tests COMMAND gui_forms_theme_syntax_tests)
add_executable(gui_forms_form_syntax_tests tests/form_language/form_syntax_tests.cpp)
target_link_libraries(gui_forms_form_syntax_tests PRIVATE gui_forms_core)
gui_forms_test_paths(gui_forms_form_syntax_tests TESTS_SOURCE
    GUI_FORMS_FORM_CORPUS_DIR tests/form_language/corpus)
add_test(NAME gui_forms_form_syntax_tests COMMAND gui_forms_form_syntax_tests)
add_executable(gui_forms_form_model_tests tests/form_language/form_model_tests.cpp)
target_link_libraries(gui_forms_form_model_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_form_model_tests COMMAND gui_forms_form_model_tests)
add_executable(gui_forms_control_expression_tests tests/control_language/control_expression_tests.cpp)
target_link_libraries(gui_forms_control_expression_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_control_expression_tests COMMAND gui_forms_control_expression_tests)
foreach(control_test control_model_tests control_lock_tests composite_control_tests control_generator_tests
        composite_form_tests)
    add_executable(gui_forms_${control_test} tests/control_language/${control_test}.cpp)
    target_link_libraries(gui_forms_${control_test} PRIVATE gui_forms_controls)
    gui_forms_test_paths(gui_forms_${control_test} GUI_FORMS_SOURCE
        GUI_FORMS_COMPOSITES_DIR demo/composites)
    add_test(NAME gui_forms_${control_test} COMMAND gui_forms_${control_test})
endforeach()
add_executable(gui_forms_layout_audit_tests tests/layout_audit_tests.cpp)
target_link_libraries(gui_forms_layout_audit_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_layout_audit_tests COMMAND gui_forms_layout_audit_tests)

add_executable(gui_forms_spacing_name_tests tests/spacing_name_tests.cpp)
target_link_libraries(gui_forms_spacing_name_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_spacing_name_tests COMMAND gui_forms_spacing_name_tests)

add_executable(gui_forms_scroll_settings_tests tests/scroll_settings_tests.cpp)
target_link_libraries(gui_forms_scroll_settings_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_scroll_settings_tests COMMAND gui_forms_scroll_settings_tests)

add_executable(gui_forms_form_operator_tests tests/form_language/form_operator_tests.cpp)
target_link_libraries(gui_forms_form_operator_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_form_operator_tests COMMAND gui_forms_form_operator_tests)

add_executable(gui_forms_form_loader_tests tests/form_language/form_loader_tests.cpp)
target_link_libraries(gui_forms_form_loader_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_form_loader_tests COMMAND gui_forms_form_loader_tests)
add_executable(gui_forms_form_editor_tests tests/form_language/form_editor_tests.cpp)
target_link_libraries(gui_forms_form_editor_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_form_editor_tests COMMAND gui_forms_form_editor_tests)
# The authored semantic properties (gui-study items 4, 5 and 8): landmark,
# language and required in every registry type, through a document's load,
# edit and reload, into the semantic snapshot.
add_executable(gui_forms_form_semantic_properties_tests tests/form_language/form_semantic_properties_tests.cpp)
target_link_libraries(gui_forms_form_semantic_properties_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_form_semantic_properties_tests COMMAND gui_forms_form_semantic_properties_tests)
# MCP G6: the inspect additions and the forms tools' registry.
add_executable(gui_forms_model_inspection_tests tests/model_inspection/model_inspection_tests.cpp)
target_link_libraries(gui_forms_model_inspection_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_model_inspection_tests COMMAND gui_forms_model_inspection_tests)
# MCP G6: the inspect sections and forms tools registered with the
# automation's tool registry (built with the automation).
if(GUI_FORMS_MCP)
    add_executable(gui_forms_model_tool_registration_tests tests/model_inspection/model_tool_registration_tests.cpp)
    target_link_libraries(gui_forms_model_tool_registration_tests PRIVATE gui_forms_controls)
    add_test(NAME gui_forms_model_tool_registration_tests COMMAND gui_forms_model_tool_registration_tests)
endif()
# The public form documents: the registry schema, a document's check and a
# preview window.
add_executable(gui_forms_form_documents_tests tests/form_language/form_documents_tests.cpp)
target_link_libraries(gui_forms_form_documents_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_form_documents_tests COMMAND gui_forms_form_documents_tests)
# ARINC 661 definition files (gui_forms.a661): every translated widget type
# read, translated and loaded; refusals located; addresses unique and
# stable; no echo of application writes, an event for every crew change;
# each type's routes are the events ARINC 661 defines for it, each driven
# as the crew would (edit sessions included); the flow layout's control
# trees load detached.
if(TARGET gui_forms_a661)
    add_executable(gui_forms_a661_tests tests/a661/a661_tests.cpp)
    target_link_libraries(gui_forms_a661_tests PRIVATE gui_forms_a661)
    add_test(NAME gui_forms_a661_tests COMMAND gui_forms_a661_tests)
    # Addresses by layer and widget ID through MCP: every address resolves
    # through a661_address, parameters apply silently, a crew press through
    # act is the widget's event in a661_events.
    if(GUI_FORMS_MCP)
        add_executable(gui_forms_a661_mcp_tests tests/a661/a661_mcp_tests.cpp)
        target_link_libraries(gui_forms_a661_mcp_tests PRIVATE gui_forms_a661 gui_forms_controls
            gui_forms_host_headless)
        add_test(NAME gui_forms_a661_mcp_tests COMMAND gui_forms_a661_mcp_tests)
    endif()
endif()
# Mockups: a document, its fixture data and a theme sheet loaded at run time
# (gui_forms/forms/form_mockup), and the fixture reader on its own.
add_executable(gui_forms_form_mockup_tests tests/form_language/form_mockup_tests.cpp)
target_link_libraries(gui_forms_form_mockup_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_form_mockup_tests COMMAND gui_forms_form_mockup_tests)
# Layout study, stage C: every form the docs and the examples teach, at
# text scales 1.0 to 2.0 in both directions (tests/form_language/form_overflow_tests.cpp).
add_executable(gui_forms_form_overflow_tests tests/form_language/form_overflow_tests.cpp)
target_link_libraries(gui_forms_form_overflow_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_form_overflow_tests COMMAND gui_forms_form_overflow_tests "${GUI_FORMS_SOURCE_DIR}")
# Layout study, stage C: placement in forms (E822, E823, client-size content)
# over every registry container, and GroupBox in flow.
add_executable(gui_forms_form_placement_tests tests/form_language/form_placement_tests.cpp)
target_link_libraries(gui_forms_form_placement_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_form_placement_tests COMMAND gui_forms_form_placement_tests)
add_executable(gui_forms_form_fixture_tests tests/form_language/form_fixture_tests.cpp)
target_link_libraries(gui_forms_form_fixture_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_form_fixture_tests COMMAND gui_forms_form_fixture_tests)
add_executable(gui_forms_form_generator_tests tests/form_language/form_generator_tests.cpp
    ${GUI_FORMS_SOURCE_DIR}/tools/form_compiler/form_catalog.cpp ${GUI_FORMS_SOURCE_DIR}/tools/form_compiler/form_lab_catalog.cpp)
target_link_libraries(gui_forms_form_generator_tests PRIVATE gui_forms_lab gui_forms_demo_controls)
gui_forms_test_paths(gui_forms_form_generator_tests TESTS_SOURCE
    GUI_FORMS_FORM_GENERATED_DIR tests/form_language/generated)
add_test(NAME gui_forms_form_generator_tests COMMAND gui_forms_form_generator_tests)
if(TARGET gui_forms_form_compiler)
    # The program end to end: the golden header is current, and a
    # document it cannot spell is refused with a located E812.
    add_test(NAME gui_forms_form_compiler_tests
        COMMAND gui_forms_form_compiler
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/form_language/generated/sample_dialog.form
            --class SampleDialogForm --namespace form_generated --check
            --output ${CMAKE_CURRENT_SOURCE_DIR}/tests/form_language/generated/sample_dialog_form.hpp)
    add_test(NAME gui_forms_form_compiler_refusal_tests
        COMMAND gui_forms_form_compiler
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/form_language/generated/refused_dialog.form
            --class RefusedForm --check --output refused_dialog_form.hpp)
    set_tests_properties(gui_forms_form_compiler_refusal_tests PROPERTIES
        PASS_REGULAR_EXPRESSION "E812 form_generation_refused: refused-ok")
    # The control mode refuses what the run time would: the stepper
    # waits for converters (E999).
    add_test(NAME gui_forms_control_compiler_refusal_tests
        COMMAND gui_forms_form_compiler
            ${GUI_FORMS_SOURCE_DIR}/demo/composites/stepper-field.control
            --control --class StepperField --check --output stepper_field_control.hpp)
    set_tests_properties(gui_forms_control_compiler_refusal_tests PROPERTIES
        PASS_REGULAR_EXPRESSION "E999")
    # The schema mode (cp34): the registry and two composites, written
    # for a designer; the content is checked by gui_forms_composite_form_tests.
    add_test(NAME gui_forms_form_compiler_schema_tests
        COMMAND gui_forms_form_compiler --schema
            --output ${CMAKE_CURRENT_BINARY_DIR}/form_compiler_schema_test.json
            --composite "${GUI_FORMS_SOURCE_DIR}/demo/composites/toggle-pill.control,app::TogglePill,toggle_pill_control.hpp"
            --composite "${GUI_FORMS_SOURCE_DIR}/demo/composites/card-with-action.control,app::CardWithAction,card_with_action_control.hpp")
    if(GUI_FORMS_BUILD_GENERATED_FORM_TESTS)
        # gui_forms_add_control end to end (cp34): composite controls
        # generated at build time from the worked examples.
        add_executable(gui_forms_composite_generated_tests tests/control_language/composite_generated_tests.cpp)
        target_link_libraries(gui_forms_composite_generated_tests PRIVATE gui_forms_controls)
        # Their own output directory: the gallery model generates the same
        # two documents into gui_forms_controls/.
        gui_forms_add_control(gui_forms_composite_generated_tests ${GUI_FORMS_SOURCE_DIR}/demo/composites/toggle-pill.control
            CLASS TogglePill NAMESPACE composite_generated COMPILER gui_forms_form_compiler
            OUTPUT composite_generated_controls/toggle_pill_control.hpp)
        gui_forms_add_control(gui_forms_composite_generated_tests ${GUI_FORMS_SOURCE_DIR}/demo/composites/card-with-action.control
            CLASS CardWithAction NAMESPACE composite_generated COMPILER gui_forms_form_compiler
            OUTPUT composite_generated_controls/card_with_action_control.hpp)
        # A form naming both (gui_forms_add_form COMPOSITES): the card's
        # slot takes the form's children.
        gui_forms_add_form(gui_forms_composite_generated_tests tests/control_language/composite_panel.form
            CLASS CompositePanel NAMESPACE composite_generated DERIVED COMPILER gui_forms_form_compiler
            COMPOSITES
                "${GUI_FORMS_SOURCE_DIR}/demo/composites/toggle-pill.control,composite_generated::TogglePill,toggle_pill_control.hpp"
                "${GUI_FORMS_SOURCE_DIR}/demo/composites/card-with-action.control,composite_generated::CardWithAction,card_with_action_control.hpp")
        add_test(NAME gui_forms_composite_generated_tests COMMAND gui_forms_composite_generated_tests)
        # gui_forms_add_form end to end: a header generated at build time,
        # naming an application type.
        add_executable(gui_forms_form_application_type_tests
            tests/form_language/form_application_type_tests.cpp ${GUI_FORMS_SOURCE_DIR}/tools/form_compiler/form_catalog.cpp
            ${GUI_FORMS_SOURCE_DIR}/tools/form_compiler/form_core_catalog.cpp)
        target_link_libraries(gui_forms_form_application_type_tests PRIVATE gui_forms_controls)
        target_include_directories(gui_forms_form_application_type_tests PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/form_language)
        gui_forms_add_form(gui_forms_form_application_type_tests tests/form_language/generated/note_dialog.form
            CLASS NoteDialogForm NAMESPACE form_generated
            TYPES "note_card,form_generated::NoteCard,user_control,generated/note_card.hpp")
        add_test(NAME gui_forms_form_application_type_tests COMMAND gui_forms_form_application_type_tests)
        # gui_forms_add_form on a target sharing a source with the form
        # compiler and another target configures and builds without a
        # dependency cycle, and a changed document rebuilds it (cp33;
        # tests/cmake/form_shared_source_test.cmake).
        # The Windows toolchain's own-runtime settings are cache entries the
        # nested project needs too (cmake/llvm-windows-msvc.cmake in
        # GUI.Forms); without them it links the Microsoft runtime's default
        # libraries (winspool.lib, oldnames.lib), which the own runtime has not.
        set(_gf_runtime_settings "")
        foreach(_gf_setting IN ITEMS GUI_FORMS_MSVC_RUNTIME GUI_FORMS_OWN_RUNTIME_SOURCE
                                     GUI_FORMS_OWN_RUNTIME_PREFIX GUI_FORMS_LIBCXX_PREFIX)
            if(DEFINED CACHE{${_gf_setting}})
                list(APPEND _gf_runtime_settings "${_gf_setting}=$CACHE{${_gf_setting}}")
            endif()
        endforeach()
        string(REPLACE ";" "|" _gf_runtime_settings "${_gf_runtime_settings}")
        add_test(NAME gui_forms_form_shared_source
                 COMMAND ${CMAKE_COMMAND}
                         "-DRUNTIME_SETTINGS=${_gf_runtime_settings}"
                         -DWORK_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}/form_shared_source_test
                         -DSOURCE_DIRECTORY=${CMAKE_CURRENT_SOURCE_DIR}
                         -DGUI_FORMS_SOURCE_DIRECTORY=${GUI_FORMS_SOURCE_DIR}
                         -DGENERATOR=${CMAKE_GENERATOR}
                         -DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}
                         -DCXX_COMPILER=${CMAKE_CXX_COMPILER}
                         "-DCXX_FLAGS=${CMAKE_CXX_FLAGS}"
                         "-DLINKER_FLAGS=${CMAKE_EXE_LINKER_FLAGS}"
                         -DOSX_SYSROOT=${CMAKE_OSX_SYSROOT}
                         "-DOSX_ARCHITECTURES=${CMAKE_OSX_ARCHITECTURES}"
                         -DEXECUTABLE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}
                         "-DTOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}"
                         "-DLLVM_RUNTIME=$ENV{GUI_FORMS_LLVM_RUNTIME}"
                         "-DHARNESS_RUNTIME=$ENV{HARNESS_LLVM_RUNTIME}"
                         -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/form_shared_source_test.cmake)
        # Stage B: the classes deriving from the root's type.
        add_executable(gui_forms_form_derived_class_tests tests/form_language/form_derived_class_tests.cpp)
        target_link_libraries(gui_forms_form_derived_class_tests PRIVATE gui_forms_controls)
        target_include_directories(gui_forms_form_derived_class_tests PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/form_language)
        gui_forms_add_form(gui_forms_form_derived_class_tests tests/form_language/generated/sample_dialog.form
            CLASS SampleDialogWindow NAMESPACE form_generated OUTPUT gui_forms_forms/sample_dialog_window.hpp
            MODEL form_generated::SampleModel MODEL_HEADER generated/sample_model.hpp)
        gui_forms_add_form(gui_forms_form_derived_class_tests tests/form_language/generated/derived_panel.form
            CLASS DerivedPanel NAMESPACE form_generated
            MODEL form_generated::SampleModel MODEL_HEADER generated/sample_model.hpp)
        gui_forms_add_form(gui_forms_form_derived_class_tests tests/form_language/generated/plain_panel.form
            CLASS PlainPanel NAMESPACE form_generated DERIVED)
        # A final root type (a layout panel), composed instead of derived.
        gui_forms_add_form(gui_forms_form_derived_class_tests tests/form_language/generated/flex_root_panel.form
            CLASS FlexRootPanel NAMESPACE form_generated
            MODEL form_generated::SampleModel MODEL_HEADER generated/sample_model.hpp)
        add_test(NAME gui_forms_form_derived_class_tests COMMAND gui_forms_form_derived_class_tests)
    endif()
endif()

add_executable(gui_forms_theme_selector_tests tests/theme_language/theme_selector_tests.cpp)
target_link_libraries(gui_forms_theme_selector_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_theme_selector_tests COMMAND gui_forms_theme_selector_tests)
add_executable(gui_forms_theme_value_tests tests/theme_language/theme_value_tests.cpp)
target_link_libraries(gui_forms_theme_value_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_theme_value_tests COMMAND gui_forms_theme_value_tests)

add_executable(gui_forms_theme_compiler_tests tests/theme_language/theme_compiler_tests.cpp)
target_link_libraries(gui_forms_theme_compiler_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_compiler_tests COMMAND gui_forms_theme_compiler_tests)
add_executable(gui_forms_theme_conformance_tests tests/theme_language/theme_conformance_tests.cpp)
target_link_libraries(gui_forms_theme_conformance_tests PRIVATE gui_forms_controls)
gui_forms_test_paths(gui_forms_theme_conformance_tests TESTS_SOURCE
    GUI_FORMS_THEME_CONFORMANCE_DIR tests/theme_language/conformance)
add_test(NAME gui_forms_theme_conformance_tests COMMAND gui_forms_theme_conformance_tests)
add_executable(gui_forms_theme_hostile_tests tests/theme_language/theme_hostile_tests.cpp)
target_link_libraries(gui_forms_theme_hostile_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_hostile_tests COMMAND gui_forms_theme_hostile_tests)
add_executable(gui_forms_theme_material_css_tests tests/theme_language/theme_material_css_tests.cpp)
target_link_libraries(gui_forms_theme_material_css_tests PRIVATE gui_forms_controls stxlib::algorithms)
add_test(NAME gui_forms_theme_material_css_tests COMMAND gui_forms_theme_material_css_tests)
add_executable(gui_forms_theme_bundle_image_tests tests/theme_language/theme_bundle_image_tests.cpp)
target_link_libraries(gui_forms_theme_bundle_image_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_theme_bundle_image_tests COMMAND gui_forms_theme_bundle_image_tests)
add_executable(gui_forms_theme_runtime_package_tests tests/theme_language/theme_runtime_package_tests.cpp)
target_link_libraries(gui_forms_theme_runtime_package_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_theme_runtime_package_tests COMMAND gui_forms_theme_runtime_package_tests)
add_executable(gui_forms_theme_motion_css_tests tests/theme_language/theme_motion_css_tests.cpp)
target_link_libraries(gui_forms_theme_motion_css_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_motion_css_tests COMMAND gui_forms_theme_motion_css_tests)
add_executable(gui_forms_theme_animation_css_tests tests/theme_language/theme_animation_css_tests.cpp)
target_link_libraries(gui_forms_theme_animation_css_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_animation_css_tests COMMAND gui_forms_theme_animation_css_tests)
add_executable(gui_forms_theme_media_css_tests tests/theme_language/theme_media_css_tests.cpp)
target_link_libraries(gui_forms_theme_media_css_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_media_css_tests COMMAND gui_forms_theme_media_css_tests)

add_executable(gui_forms_theme_important_css_tests tests/theme_language/theme_important_css_tests.cpp)
target_link_libraries(gui_forms_theme_important_css_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_important_css_tests COMMAND gui_forms_theme_important_css_tests)
add_executable(gui_forms_theme_custom_property_css_tests tests/theme_language/theme_custom_property_css_tests.cpp)
target_link_libraries(gui_forms_theme_custom_property_css_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_custom_property_css_tests COMMAND gui_forms_theme_custom_property_css_tests)

add_executable(gui_forms_theme_inline_style_tests tests/theme_language/theme_inline_style_tests.cpp)
target_link_libraries(gui_forms_theme_inline_style_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_inline_style_tests COMMAND gui_forms_theme_inline_style_tests)
add_executable(gui_forms_theme_inline_custom_property_tests
               tests/theme_language/theme_inline_custom_property_tests.cpp)
target_link_libraries(gui_forms_theme_inline_custom_property_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_inline_custom_property_tests COMMAND gui_forms_theme_inline_custom_property_tests)
add_executable(gui_forms_theme_colour_role_css_tests tests/theme_language/theme_colour_role_css_tests.cpp)
target_link_libraries(gui_forms_theme_colour_role_css_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_colour_role_css_tests COMMAND gui_forms_theme_colour_role_css_tests)
# Early theme validation (owner request 2026-11-09): the public
# validate_theme_packages, and the build-time check run on a valid and
# a refused package.
add_executable(gui_forms_theme_validation_tests tests/theme_language/theme_validation_tests.cpp)
target_link_libraries(gui_forms_theme_validation_tests PRIVATE gui_forms_controls)
gui_forms_add_theme(gui_forms_theme_validation_tests tests/theme_language/theme_check/valid
    FUNCTION valid_theme_package NAMESPACE gui_forms_tests)
gui_forms_add_theme(gui_forms_theme_validation_tests tests/theme_language/theme_check/refused
    FUNCTION refused_theme_package NAMESPACE gui_forms_tests)
add_test(NAME gui_forms_theme_validation_tests COMMAND gui_forms_theme_validation_tests)
if(TARGET gui_forms_theme_check)
    add_test(NAME gui_forms_theme_check_accepts
        COMMAND gui_forms_theme_check "${CMAKE_CURRENT_SOURCE_DIR}/tests/theme_language/theme_check/valid")
    add_test(NAME gui_forms_theme_check_refuses
        COMMAND gui_forms_theme_check "${CMAKE_CURRENT_SOURCE_DIR}/tests/theme_language/theme_check/refused")
    set_tests_properties(gui_forms_theme_check_refuses PROPERTIES WILL_FAIL TRUE)
    add_test(NAME gui_forms_theme_check_gallery
        COMMAND gui_forms_theme_check "${GUI_FORMS_SOURCE_DIR}/demo/themes/gallery")
endif()
# Style properties and application primitives (the theme extension):
# validation, kind checking, the cascade, transitions, forced colours,
# primitives, control declarations and a composite's <style-property>.
add_executable(gui_forms_style_property_tests tests/theme_language/style_property_tests.cpp)
target_link_libraries(gui_forms_style_property_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_style_property_tests COMMAND gui_forms_style_property_tests)
if(TARGET gui_forms_theme_check)
    set(theme_check_dir "${CMAKE_CURRENT_SOURCE_DIR}/tests/theme_language/theme_check")
    # A package naming a program's type, its registered properties and a
    # transition of one, its primitive, its effect and its published value
    # passes with the program's declarations ...
    add_test(NAME gui_forms_theme_check_controls_accepts
        COMMAND gui_forms_theme_check --controls "${theme_check_dir}/plant.controls" "${theme_check_dir}/controls")
    # ... without them, a rule naming the program's type is dropped with the
    # unknown-name warning, which is the finding asked for ...
    add_test(NAME gui_forms_theme_check_controls_needed
        COMMAND gui_forms_theme_check "${theme_check_dir}/controls_types")
    set_tests_properties(gui_forms_theme_check_controls_needed PROPERTIES
        PASS_REGULAR_EXPRESSION "unknown_selector_name[^\n]*process-tank")
    # ... and a manifest listing the program's published value is refused
    # (E606) ...
    add_test(NAME gui_forms_theme_check_controls_values_needed
        COMMAND gui_forms_theme_check "${theme_check_dir}/controls")
    set_tests_properties(gui_forms_theme_check_controls_values_needed PROPERTIES
        PASS_REGULAR_EXPRESSION "published_value_invalid[^\n]*mix-temperature")
    # ... while a registered property out of its range is refused (E403).
    add_test(NAME gui_forms_theme_check_controls_refuses
        COMMAND gui_forms_theme_check --controls "${theme_check_dir}/plant.controls"
            "${theme_check_dir}/controls_refused")
    set_tests_properties(gui_forms_theme_check_controls_refuses PROPERTIES WILL_FAIL TRUE)
    # --depth reads the declarations too.
    add_test(NAME gui_forms_theme_check_controls_depth
        COMMAND gui_forms_theme_check --depth --controls "${theme_check_dir}/plant.controls"
            "${theme_check_dir}/controls")
endif()
add_executable(gui_forms_theme_bake_tests tests/theme_bake_tests.cpp)
target_link_libraries(gui_forms_theme_bake_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_bake_tests COMMAND gui_forms_theme_bake_tests)
add_executable(gui_forms_program_theme_bake_tests tests/program_theme_bake_tests.cpp)
target_link_libraries(gui_forms_program_theme_bake_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_program_theme_bake_tests COMMAND gui_forms_program_theme_bake_tests)
add_executable(gui_forms_theme_variant_tests tests/theme_variant_tests.cpp)
target_link_libraries(gui_forms_theme_variant_tests PRIVATE gui_forms_lab gui_forms_demo_controls)
add_test(NAME gui_forms_theme_variant_tests COMMAND gui_forms_theme_variant_tests)
add_executable(gui_forms_theme_sheet_package_tests tests/theme_sheet_package_tests.cpp)
target_link_libraries(gui_forms_theme_sheet_package_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_sheet_package_tests COMMAND gui_forms_theme_sheet_package_tests)
add_executable(gui_forms_theme_font_tests tests/theme_font_tests.cpp)
target_link_libraries(gui_forms_theme_font_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_font_tests COMMAND gui_forms_theme_font_tests)
add_executable(gui_forms_theme_rule_faces_tests tests/theme_rule_faces_tests.cpp)
target_link_libraries(gui_forms_theme_rule_faces_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_rule_faces_tests COMMAND gui_forms_theme_rule_faces_tests)
add_executable(gui_forms_theme_escape_tests tests/theme_language/theme_escape_tests.cpp)
target_link_libraries(gui_forms_theme_escape_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_escape_tests COMMAND gui_forms_theme_escape_tests)
add_executable(gui_forms_theme_em_font_css_tests tests/theme_language/theme_em_font_css_tests.cpp)
target_link_libraries(gui_forms_theme_em_font_css_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_em_font_css_tests COMMAND gui_forms_theme_em_font_css_tests)
add_executable(gui_forms_theme_manifest_tests tests/theme_language/theme_manifest_tests.cpp)
target_link_libraries(gui_forms_theme_manifest_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_theme_manifest_tests COMMAND gui_forms_theme_manifest_tests)
add_executable(gui_forms_theme_package_tests tests/theme_language/theme_package_tests.cpp)
target_link_libraries(gui_forms_theme_package_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_theme_package_tests COMMAND gui_forms_theme_package_tests)
add_executable(gui_forms_accent_family_tests tests/theme_language/accent_family_tests.cpp)
target_link_libraries(gui_forms_accent_family_tests PRIVATE gui_forms_controls)
gui_forms_test_paths(gui_forms_accent_family_tests TESTS_SOURCE
    GUI_FORMS_ACCENT_FAMILY_DIR tests/theme_language/accent16)
add_test(NAME gui_forms_accent_family_tests COMMAND gui_forms_accent_family_tests)
add_executable(gui_forms_theme_package_compile_tests tests/theme_language/theme_package_compile_tests.cpp)
target_link_libraries(gui_forms_theme_package_compile_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_package_compile_tests COMMAND gui_forms_theme_package_compile_tests)
# The GOST paint palette package (skeudoindustrial surfaces, phase 4).
add_executable(gui_forms_theme_gost_palette_tests tests/theme_language/theme_gost_palette_tests.cpp)
target_link_libraries(gui_forms_theme_gost_palette_tests PRIVATE gui_forms_controls)
gui_forms_test_paths(gui_forms_theme_gost_palette_tests GUI_FORMS_SOURCE
    GUI_FORMS_GOST_PALETTE_DIR demo/themes/gost_paints
    GUI_FORMS_INDUSTRIAL_THEME_DIR demo/themes/industrial)
add_test(NAME gui_forms_theme_gost_palette_tests COMMAND gui_forms_theme_gost_palette_tests)
add_executable(gui_forms_theme_user_theme_tests tests/theme_language/theme_user_theme_tests.cpp)
target_link_libraries(gui_forms_theme_user_theme_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_user_theme_tests COMMAND gui_forms_theme_user_theme_tests)

add_executable(gui_forms_theme_user_folder_tests tests/theme_language/theme_user_folder_tests.cpp)
target_link_libraries(gui_forms_theme_user_folder_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_user_folder_tests COMMAND gui_forms_theme_user_folder_tests)

# The theme sheet's tokenizer and parser, then the compiler, over the
# theme sheet corpus; the compiler's run must reach the palette bound
# (N113) with the corpus's palette-enumeration-bound.css.
gui_forms_add_fuzz_test(theme_sheet SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/theme_sheet_fuzz.cpp LIBRARIES gui_forms_core
    ARGUMENTS ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/corpus/theme_sheet)
gui_forms_add_fuzz_test(theme_compile SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/theme_compile_fuzz.cpp LIBRARIES gui_forms_controls
    ARGUMENTS ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/corpus/theme_sheet)
# The theme manifest, form documents, saved dock layouts and the
# clipboard image decoders (audit N115, I3).
gui_forms_add_fuzz_test(theme_manifest SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/theme_manifest_fuzz.cpp LIBRARIES gui_forms_core)
gui_forms_add_fuzz_test(form_document SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/form_document_fuzz.cpp LIBRARIES gui_forms_controls)
gui_forms_add_fuzz_test(dock_layout SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/dock_layout_fuzz.cpp LIBRARIES gui_forms_core)
gui_forms_add_fuzz_test(clipboard_image SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/clipboard_image_fuzz.cpp LIBRARIES gui_forms_core)
# The theme a process is started with (--theme, GUI_FORMS_THEME_SHEET;
# gui_forms/application/user_themes): in process, then programs with no
# theme code of their own launched with each request (the C ABI's in
# cmake/CAbi.cmake). A program's expectation and policy come from its
# environment, so its command line holds only what a user would type.
add_executable(gui_forms_theme_request_tests tests/theme_language/theme_request_tests.cpp)
target_link_libraries(gui_forms_theme_request_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_request_tests COMMAND gui_forms_theme_request_tests)
set(GUI_FORMS_THEME_REQUEST_FIXTURES "${CMAKE_CURRENT_SOURCE_DIR}/tests/theme_language/theme_request")
# gui_forms_theme_request_case(<test> PROGRAM <target> EXPECT <outcome>
#     [POLICY refused|replaces] [SHEET_ENV <path>] [APPLICATION] [ARGS <arguments>...])
function(gui_forms_theme_request_case test)
    cmake_parse_arguments(PARSE_ARGV 1 CASE "APPLICATION" "PROGRAM;EXPECT;POLICY;SHEET_ENV" "ARGS")
    add_test(NAME ${test} COMMAND ${CASE_PROGRAM} ${CASE_ARGS})
    set(_modification "GF_EXPECT_THEME_REQUEST=set:${CASE_EXPECT}")
    if(CASE_POLICY)
        list(APPEND _modification "GF_TEST_POLICY=set:${CASE_POLICY}")
    else()
        list(APPEND _modification "GF_TEST_POLICY=unset:")
    endif()
    if(CASE_SHEET_ENV)
        list(APPEND _modification "GUI_FORMS_THEME_SHEET=set:${CASE_SHEET_ENV}")
    else()
        list(APPEND _modification "GUI_FORMS_THEME_SHEET=unset:")
    endif()
    if(CASE_APPLICATION)
        list(APPEND _modification "GF_TEST_APPLICATION=set:1")
    else()
        list(APPEND _modification "GF_TEST_APPLICATION=unset:")
    endif()
    set_tests_properties(${test} PROPERTIES ENVIRONMENT_MODIFICATION "${_modification}")
endfunction()
# The cases every launched program runs, its tests named <prefix>_<case>.
function(gui_forms_theme_request_cases prefix program)
    set(_fixtures "${GUI_FORMS_THEME_REQUEST_FIXTURES}")
    gui_forms_theme_request_case(${prefix}_none PROGRAM ${program} EXPECT none)
    gui_forms_theme_request_case(${prefix}_sheet PROGRAM ${program} EXPECT applied
        ARGS --theme "${_fixtures}/good.css")
    gui_forms_theme_request_case(${prefix}_built_in PROGRAM ${program} EXPECT built_in ARGS --theme built-in)
    gui_forms_theme_request_case(${prefix}_name PROGRAM ${program} EXPECT applied ARGS --theme harbour)
    gui_forms_theme_request_case(${prefix}_unknown_name PROGRAM ${program} EXPECT unknown_name
        ARGS --theme dusk)
    gui_forms_theme_request_case(${prefix}_bad_sheet PROGRAM ${program} EXPECT refused
        ARGS --theme "${_fixtures}/bad.css")
    gui_forms_theme_request_case(${prefix}_missing_sheet PROGRAM ${program} EXPECT unreadable
        ARGS --theme "${_fixtures}/absent.css")
    gui_forms_theme_request_case(${prefix}_policy_refused PROGRAM ${program} EXPECT ignored_by_policy
        POLICY refused ARGS --theme "${_fixtures}/good.css")
    gui_forms_theme_request_case(${prefix}_policy_replaces PROGRAM ${program} EXPECT applied
        POLICY replaces ARGS --theme "${_fixtures}/good.css")
    gui_forms_theme_request_case(${prefix}_environment PROGRAM ${program} EXPECT applied
        SHEET_ENV "${_fixtures}/good.css")
    gui_forms_theme_request_case(${prefix}_command_line_wins PROGRAM ${program} EXPECT refused
        SHEET_ENV "${_fixtures}/good.css" ARGS --theme "${_fixtures}/bad.css")
    gui_forms_theme_request_case(${prefix}_malformed PROGRAM ${program} EXPECT malformed ARGS --theme)
endfunction()
add_executable(gui_forms_theme_request_app tests/theme_language/theme_request_app.cpp)
target_link_libraries(gui_forms_theme_request_app PRIVATE gui_forms_controls)
# The user theme `harbour`, in the `themes` folder beside the program.
add_custom_command(TARGET gui_forms_theme_request_app POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${GUI_FORMS_THEME_REQUEST_FIXTURES}/harbour.css"
        "$<TARGET_FILE_DIR:gui_forms_theme_request_app>/themes/harbour.css")
gui_forms_theme_request_cases(gui_forms_theme_request_app gui_forms_theme_request_app)
# A user sheet naming an effect the built-in registry does not hold is
# refused (E417), as a program package naming one is.
gui_forms_theme_request_case(gui_forms_theme_request_app_misspelt_effect PROGRAM gui_forms_theme_request_app
    EXPECT refused ARGS --theme "${GUI_FORMS_THEME_REQUEST_FIXTURES}/misspelt-effect.css")

add_executable(gui_forms_dock_layout_tests tests/dock_layout_tests.cpp)
target_link_libraries(gui_forms_dock_layout_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_dock_layout_tests COMMAND gui_forms_dock_layout_tests)
add_executable(gui_forms_dock_layout_frames_tests tests/dock_layout_frames_tests.cpp)
target_link_libraries(gui_forms_dock_layout_frames_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_dock_layout_frames_tests COMMAND gui_forms_dock_layout_frames_tests)

add_executable(gui_forms_grapheme_conformance_tests
    tests/grapheme_conformance_tests.cpp
)
target_include_directories(gui_forms_grapheme_conformance_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
)
target_link_libraries(gui_forms_grapheme_conformance_tests PRIVATE
    gui_forms_core
)
add_test(NAME gui_forms_grapheme_conformance_tests
         COMMAND gui_forms_grapheme_conformance_tests)

add_executable(gui_forms_text_shaping_tests tests/text_shaping_tests.cpp)
target_link_libraries(gui_forms_text_shaping_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_text_shaping_tests COMMAND gui_forms_text_shaping_tests)

if(TARGET gui_forms_text_engine)
    add_executable(gui_forms_glyph_run_raster_tests tests/glyph_run_raster_tests.cpp)
    target_link_libraries(gui_forms_glyph_run_raster_tests PRIVATE gui_forms_text_engine)
    gui_forms_test_paths(gui_forms_glyph_run_raster_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_RAPIDS_REGULAR assets/fonts/PortsmouthRapids.ttf
        GUI_FORMS_TEST_CARLITO_REGULAR assets/fonts/Carlito-Regular.ttf)
    add_test(NAME gui_forms_glyph_run_raster_tests COMMAND gui_forms_glyph_run_raster_tests)
    add_executable(gui_forms_bounded_shape_tests tests/bounded_shape_tests.cpp)
    target_link_libraries(gui_forms_bounded_shape_tests PRIVATE gui_forms_text_engine)
    add_test(NAME gui_forms_bounded_shape_tests COMMAND gui_forms_bounded_shape_tests "${GUI_FORMS_SOURCE_DIR}/assets/fonts")
    add_executable(gui_forms_font_metrics_differential_tests tests/font_metrics_differential_tests.cpp)
    target_link_libraries(gui_forms_font_metrics_differential_tests PRIVATE gui_forms_font_metrics_differential)
    add_test(NAME gui_forms_font_metrics_differential_tests COMMAND gui_forms_font_metrics_differential_tests
        "${GUI_FORMS_SOURCE_DIR}/assets/fonts"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/font_metrics_differential/corpus/forms_latin_v1.txt")
    # Stage F's metric gate (step F4): bundled candidates against the
    # committed reference snapshots, on every host.
    add_executable(gui_forms_font_metrics_gate_tests tests/font_metrics_gate_tests.cpp)
    target_link_libraries(gui_forms_font_metrics_gate_tests PRIVATE
        gui_forms_font_metrics_differential gui_drawing_core)
    add_test(NAME gui_forms_font_metrics_gate_tests COMMAND gui_forms_font_metrics_gate_tests
        "${GUI_FORMS_SOURCE_DIR}/assets/fonts"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/font_metrics_differential/corpus/forms_latin_v1.txt"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/font_metrics_differential/reference_snapshots")

    add_executable(gui_forms_bounded_shape_workspace_tests tests/bounded_shape_workspace_tests.cpp)
    target_link_libraries(gui_forms_bounded_shape_workspace_tests PRIVATE gui_forms_text_engine)
    add_test(NAME gui_forms_bounded_shape_workspace_tests COMMAND gui_forms_bounded_shape_workspace_tests "${GUI_FORMS_SOURCE_DIR}/assets/fonts")

    add_executable(gui_forms_prepared_window_shape_bench tests/prepared_window_shape_bench.cpp)
    target_link_libraries(gui_forms_prepared_window_shape_bench PRIVATE gui_forms_text_engine)
    add_test(NAME gui_forms_prepared_window_shape_preview_verify
        COMMAND gui_forms_prepared_window_shape_bench --fonts "${GUI_FORMS_SOURCE_DIR}/assets/fonts" --scene preview-seven --verify-only)
    add_test(NAME gui_forms_prepared_window_shape_rows_verify
        COMMAND gui_forms_prepared_window_shape_bench --fonts "${GUI_FORMS_SOURCE_DIR}/assets/fonts" --scene window-512 --verify-only)

    # The bundled fallback faces' compiled coverage tables against the faces' own character maps (STXlib).
    add_executable(gui_forms_bundled_font_coverage_tests tests/bundled_font_coverage_tests.cpp)
    target_link_libraries(gui_forms_bundled_font_coverage_tests PRIVATE gui_forms_core stxlib::algorithms)
    gui_forms_test_paths(gui_forms_bundled_font_coverage_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIRECTORY assets/fonts)
    add_test(NAME gui_forms_bundled_font_coverage_tests COMMAND gui_forms_bundled_font_coverage_tests)
    add_executable(gui_forms_text_shape_engine_tests
        tests/text_shape_engine_tests.cpp
    )
    gui_forms_test_paths(gui_forms_text_shape_engine_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_RAPIDS_REGULAR assets/fonts/PortsmouthRapids.ttf
        GUI_FORMS_TEST_RAPIDS_BOLD assets/fonts/PortsmouthRapids-Bold.ttf
        GUI_FORMS_TEST_CARLITO_REGULAR assets/fonts/Carlito-Regular.ttf
        GUI_FORMS_TEST_CARLITO_BOLD assets/fonts/Carlito-Bold.ttf
        GUI_FORMS_TEST_COUSINE_REGULAR assets/fonts/Cousine-Regular.ttf
        GUI_FORMS_TEST_NOTO_ARABIC_REGULAR assets/fonts/NotoSansArabic-Minimal.ttf
        GUI_FORMS_TEST_NOTO_HEBREW_REGULAR assets/fonts/NotoSansHebrew-Regular.ttf
        GUI_FORMS_TEST_NOTO_CJK_REGULAR assets/fonts/NotoSansCJKjp-Subset.otf
        GUI_FORMS_TEST_NOTO_CJK_KOREAN assets/fonts/NotoSansCJKkr-Subset.otf
        GUI_FORMS_TEST_NOTO_EMOJI assets/fonts/NotoEmoji-Regular.ttf
        GUI_FORMS_TEST_SELAWIK_REGULAR assets/fonts/Selawik-Regular.ttf
        GUI_FORMS_TEST_SELAWIK_BOLD assets/fonts/Selawik-Bold.ttf)
    target_link_libraries(gui_forms_text_shape_engine_tests PRIVATE
        gui_forms_text_engine)
    add_test(NAME gui_forms_text_shape_engine_tests
             COMMAND gui_forms_text_shape_engine_tests)
    # Application font families: validation, loading, composite looks, refusal in stock
    # controls, quarantine and unload while in use.
    add_executable(gui_forms_app_font_tests tests/app_font_tests.cpp)
    gui_forms_test_paths(gui_forms_app_font_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_CARLITO_REGULAR assets/fonts/Carlito-Regular.ttf)
    target_link_libraries(gui_forms_app_font_tests PRIVATE gui_forms_controls gui_forms_text_engine)
    add_test(NAME gui_forms_app_font_tests COMMAND gui_forms_app_font_tests)
endif()

add_executable(gui_forms_basic_controls_tests tests/basic_controls_tests.cpp)
target_link_libraries(gui_forms_basic_controls_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_basic_controls_tests COMMAND gui_forms_basic_controls_tests)

add_executable(gui_forms_connected_controls_tests
    tests/connected_controls_tests.cpp)
target_link_libraries(gui_forms_connected_controls_tests PRIVATE
    gui_forms_controls)
add_test(NAME gui_forms_connected_controls_tests
         COMMAND gui_forms_connected_controls_tests)

add_executable(gui_forms_scrollable_control_tests
    tests/scrollable_control_tests.cpp)
target_link_libraries(gui_forms_scrollable_control_tests PRIVATE
    gui_forms_controls)
add_test(NAME gui_forms_scrollable_control_tests
         COMMAND gui_forms_scrollable_control_tests)

# The class of a control echoing an unconstrained proposal as its size.
add_executable(gui_forms_natural_size_tests
    tests/natural_size_tests.cpp
    tests/support/stock_control_fixture.cpp)
target_include_directories(gui_forms_natural_size_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(gui_forms_natural_size_tests PRIVATE
    gui_forms_lab gui_forms_demo_controls)
add_test(NAME gui_forms_natural_size_tests
         COMMAND gui_forms_natural_size_tests)

# The class of a keyboard trap inside a control and of a focused stop not
# wholly in view: over every stock specimen, Tab leaves a control within
# its own stops, each wholly in view (tests/tab_leaves_control_tests.cpp).
add_executable(gui_forms_tab_leaves_control_tests tests/tab_leaves_control_tests.cpp)
target_link_libraries(gui_forms_tab_leaves_control_tests PRIVATE
    gui_forms_lab gui_forms_demo_controls)
add_test(NAME gui_forms_tab_leaves_control_tests
         COMMAND gui_forms_tab_leaves_control_tests)

# The class of a part taking presses outside what it draws, held to the
# window's hit slop switch (SurfaceRoot::set_hit_slop).
add_executable(gui_forms_hit_slop_tests
    tests/hit_slop_tests.cpp)
target_link_libraries(gui_forms_hit_slop_tests PRIVATE
    gui_forms_controls)
add_test(NAME gui_forms_hit_slop_tests
         COMMAND gui_forms_hit_slop_tests)

add_executable(gui_forms_input_controls_tests tests/input_controls_tests.cpp)
target_link_libraries(gui_forms_input_controls_tests PRIVATE
    gui_forms_controls
    gui_forms_host_headless
)
add_test(NAME gui_forms_input_controls_tests COMMAND gui_forms_input_controls_tests)

add_executable(gui_forms_multiline_text_box_tests tests/multiline_text_box_tests.cpp)
target_link_libraries(gui_forms_multiline_text_box_tests PRIVATE
    gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_multiline_text_box_tests COMMAND gui_forms_multiline_text_box_tests)

add_executable(gui_forms_text_decorations_tests tests/text_decorations_tests.cpp)
target_link_libraries(gui_forms_text_decorations_tests PRIVATE
    gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_text_decorations_tests COMMAND gui_forms_text_decorations_tests)

add_executable(gui_forms_semantic_text_tests tests/semantic_text_tests.cpp)
target_link_libraries(gui_forms_semantic_text_tests PRIVATE
    gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_semantic_text_tests COMMAND gui_forms_semantic_text_tests)

add_executable(gui_forms_inspection_controls_tests
    tests/inspection_controls_tests.cpp)
target_link_libraries(gui_forms_inspection_controls_tests PRIVATE
    gui_forms_controls)
add_test(NAME gui_forms_inspection_controls_tests
         COMMAND gui_forms_inspection_controls_tests)

add_executable(gui_forms_visual_inspection_tests
    tests/visual_inspection_tests.cpp)
target_link_libraries(gui_forms_visual_inspection_tests PRIVATE
    gui_forms_controls)
add_test(NAME gui_forms_visual_inspection_tests
         COMMAND gui_forms_visual_inspection_tests)

add_executable(gui_forms_instrument_controls_tests
    tests/instrument_controls_tests.cpp)
target_link_libraries(gui_forms_instrument_controls_tests PRIVATE
    gui_forms_lab)
add_test(NAME gui_forms_instrument_controls_tests
         COMMAND gui_forms_instrument_controls_tests)

add_executable(gui_forms_collection_cell_tests tests/collection_cell_tests.cpp)
target_link_libraries(gui_forms_collection_cell_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_collection_cell_tests COMMAND gui_forms_collection_cell_tests)

add_executable(gui_forms_checked_list_box_tests
    tests/checked_list_box_tests.cpp
)
target_link_libraries(gui_forms_checked_list_box_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_checked_list_box_tests
         COMMAND gui_forms_checked_list_box_tests)

add_executable(gui_forms_collection_controls_tests
    tests/collection_controls_tests.cpp)
target_link_libraries(gui_forms_collection_controls_tests PRIVATE
    gui_forms_lab)
add_test(NAME gui_forms_collection_controls_tests
         COMMAND gui_forms_collection_controls_tests)

add_executable(gui_forms_object_details_failure_tests
    tests/object_details_failure_tests.cpp)
target_link_libraries(gui_forms_object_details_failure_tests PRIVATE
    gui_forms_controls)
add_test(NAME gui_forms_object_details_failure_tests
         COMMAND gui_forms_object_details_failure_tests)

add_executable(gui_forms_menu_controls_tests
    tests/menu_controls_tests.cpp)
target_link_libraries(gui_forms_menu_controls_tests PRIVATE
    gui_forms_controls)
add_test(NAME gui_forms_menu_controls_tests
         COMMAND gui_forms_menu_controls_tests)

add_executable(gui_forms_overlay_controls_tests
    tests/overlay_controls_tests.cpp)
target_link_libraries(gui_forms_overlay_controls_tests PRIVATE
    gui_forms_controls)
add_test(NAME gui_forms_overlay_controls_tests
         COMMAND gui_forms_overlay_controls_tests)

add_executable(gui_forms_range_controls_tests tests/range_controls_tests.cpp)
target_link_libraries(gui_forms_range_controls_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_range_controls_tests COMMAND gui_forms_range_controls_tests)

add_executable(gui_forms_domain_up_down_tests tests/domain_up_down_tests.cpp)
target_link_libraries(gui_forms_domain_up_down_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_domain_up_down_tests COMMAND gui_forms_domain_up_down_tests)
add_executable(gui_forms_editor_composite_capabilities_tests tests/editor_composite_capabilities_tests.cpp)
target_link_libraries(gui_forms_editor_composite_capabilities_tests PRIVATE gui_forms_lab)
add_test(NAME gui_forms_editor_composite_capabilities_tests COMMAND gui_forms_editor_composite_capabilities_tests)
add_executable(gui_forms_item_view_capabilities_tests tests/item_view_capabilities_tests.cpp)
target_link_libraries(gui_forms_item_view_capabilities_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_item_view_capabilities_tests COMMAND gui_forms_item_view_capabilities_tests)
add_executable(gui_forms_picker_capabilities_tests tests/picker_capabilities_tests.cpp)
target_link_libraries(gui_forms_picker_capabilities_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_picker_capabilities_tests COMMAND gui_forms_picker_capabilities_tests)
add_executable(gui_forms_component_capabilities_tests tests/component_capabilities_tests.cpp)
target_link_libraries(gui_forms_component_capabilities_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_component_capabilities_tests COMMAND gui_forms_component_capabilities_tests)
add_executable(gui_forms_display_controls_tests tests/display_controls_tests.cpp)
target_link_libraries(gui_forms_display_controls_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_display_controls_tests COMMAND gui_forms_display_controls_tests)
add_executable(gui_forms_final_controls_tests tests/final_controls_tests.cpp)
target_link_libraries(gui_forms_final_controls_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_final_controls_tests COMMAND gui_forms_final_controls_tests)
# The LCD pane and needle gauge: the dot rule, the lamp's state machine and
# ceiling, the theme settings and the controls in a window (no raster).
add_executable(gui_forms_lcd_pane_tests tests/lcd_pane_tests.cpp)
target_link_libraries(gui_forms_lcd_pane_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_lcd_pane_tests COMMAND gui_forms_lcd_pane_tests)
add_executable(gui_forms_auto_complete_tests tests/auto_complete_tests.cpp)
target_link_libraries(gui_forms_auto_complete_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_auto_complete_tests COMMAND gui_forms_auto_complete_tests)
# Touchpad gestures: shape, routing, latching and the headless pinch.
add_executable(gui_forms_gesture_event_tests tests/gesture_event_tests.cpp)
target_link_libraries(gui_forms_gesture_event_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_gesture_event_tests COMMAND gui_forms_gesture_event_tests)
add_executable(gui_forms_combo_box_filter_tests tests/combo_box_filter_tests.cpp)
target_link_libraries(gui_forms_combo_box_filter_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_combo_box_filter_tests COMMAND gui_forms_combo_box_filter_tests)
add_executable(gui_forms_combo_box_paint_tests tests/combo_box_paint_tests.cpp)
target_link_libraries(gui_forms_combo_box_paint_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_combo_box_paint_tests COMMAND gui_forms_combo_box_paint_tests)
add_executable(gui_forms_token_box_tests tests/token_box_tests.cpp)
target_link_libraries(gui_forms_token_box_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_token_box_tests COMMAND gui_forms_token_box_tests)
add_executable(gui_forms_text_box_escape_tests tests/text_box_escape_tests.cpp)
target_link_libraries(gui_forms_text_box_escape_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_text_box_escape_tests COMMAND gui_forms_text_box_escape_tests)
add_executable(gui_forms_text_box_enter_tests tests/text_box_enter_tests.cpp)
target_link_libraries(gui_forms_text_box_enter_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_text_box_enter_tests COMMAND gui_forms_text_box_enter_tests)

add_executable(gui_forms_tool_strip_tests tests/tool_strip_tests.cpp)
target_link_libraries(gui_forms_tool_strip_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_tool_strip_tests COMMAND gui_forms_tool_strip_tests)
add_executable(gui_forms_strip_merge_tests tests/strip_merge_tests.cpp)
target_link_libraries(gui_forms_strip_merge_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_strip_merge_tests COMMAND gui_forms_strip_merge_tests)
add_executable(gui_forms_sweep_scope_tests tests/sweep_scope_tests.cpp)
target_link_libraries(gui_forms_sweep_scope_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_sweep_scope_tests COMMAND gui_forms_sweep_scope_tests)

# The node canvas's look, theme side (cp31): anatomy, recipes in light,
# dark and high contrast, grid variants, the texture clamp, the paint
# commands and the link_flow effect.
add_executable(gui_forms_canvas_look_tests tests/canvas_look_tests.cpp)
target_link_libraries(gui_forms_canvas_look_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_canvas_look_tests COMMAND gui_forms_canvas_look_tests)
add_executable(gui_forms_plot_view_tests tests/plot_view_tests.cpp)
target_link_libraries(gui_forms_plot_view_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_plot_view_tests COMMAND gui_forms_plot_view_tests)
add_executable(gui_forms_plot3d_view_tests tests/plot3d_view_tests.cpp)
target_link_libraries(gui_forms_plot3d_view_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_plot3d_view_tests COMMAND gui_forms_plot3d_view_tests)
add_executable(gui_forms_event_payload_lifetime_tests tests/event_payload_lifetime_tests.cpp)
target_link_libraries(gui_forms_event_payload_lifetime_tests PRIVATE gui_forms_lab)
add_test(NAME gui_forms_event_payload_lifetime_tests COMMAND gui_forms_event_payload_lifetime_tests)
add_executable(gui_forms_page_strip_tests tests/page_strip_tests.cpp)
target_link_libraries(gui_forms_page_strip_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_page_strip_tests COMMAND gui_forms_page_strip_tests)
add_executable(gui_forms_page_strip_side_tests tests/page_strip_side_tests.cpp)
target_link_libraries(gui_forms_page_strip_side_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_page_strip_side_tests COMMAND gui_forms_page_strip_side_tests)
add_executable(gui_forms_page_strip_drag_tests tests/page_strip_drag_tests.cpp)
target_link_libraries(gui_forms_page_strip_drag_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_page_strip_drag_tests COMMAND gui_forms_page_strip_drag_tests)
add_executable(gui_forms_page_view_tests tests/page_view_tests.cpp)
target_link_libraries(gui_forms_page_view_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_page_view_tests COMMAND gui_forms_page_view_tests)
add_executable(gui_forms_application_instance_tests tests/application_instance_tests.cpp)
target_link_libraries(gui_forms_application_instance_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_application_instance_tests COMMAND gui_forms_application_instance_tests)
add_executable(gui_forms_mouse_events_tests tests/mouse_events_tests.cpp)
target_link_libraries(gui_forms_mouse_events_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_mouse_events_tests COMMAND gui_forms_mouse_events_tests)
add_executable(gui_forms_key_events_tests tests/key_events_tests.cpp)
target_link_libraries(gui_forms_key_events_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_key_events_tests COMMAND gui_forms_key_events_tests)
add_executable(gui_forms_mouse_event_order_tests tests/mouse_event_order_tests.cpp)
target_link_libraries(gui_forms_mouse_event_order_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_mouse_event_order_tests COMMAND gui_forms_mouse_event_order_tests)

# The Windows Forms members of each control family, held to their documented
# behavior (tests/support/member_contracts.hpp gives the shared contracts).
add_executable(gui_forms_members_commands_tests tests/members_commands_tests.cpp)
target_link_libraries(gui_forms_members_commands_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_members_commands_tests COMMAND gui_forms_members_commands_tests)
add_executable(gui_forms_members_value_setting_tests tests/members_value_setting_tests.cpp)
target_link_libraries(gui_forms_members_value_setting_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_members_value_setting_tests COMMAND gui_forms_members_value_setting_tests)
add_executable(gui_forms_members_information_display_tests tests/members_information_display_tests.cpp)
target_link_libraries(gui_forms_members_information_display_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_members_information_display_tests COMMAND gui_forms_members_information_display_tests)
add_executable(gui_forms_control_raiser_tests tests/control_raiser_tests.cpp)
target_link_libraries(gui_forms_control_raiser_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_control_raiser_tests COMMAND gui_forms_control_raiser_tests)

add_executable(gui_forms_scale_settle_tests tests/scale_settle_tests.cpp)
target_link_libraries(gui_forms_scale_settle_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_scale_settle_tests COMMAND gui_forms_scale_settle_tests)
add_executable(gui_forms_key_commands_tests tests/key_commands_tests.cpp)
target_link_libraries(gui_forms_key_commands_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_key_commands_tests COMMAND gui_forms_key_commands_tests)
# The X11 host's XSETTINGS parser takes plain bytes and no Xlib, so it is
# tested on every platform.
add_executable(gui_forms_xsettings_parse_tests
    tests/xsettings_parse_tests.cpp ${GUI_FORMS_SOURCE_DIR}/src/host/linux/settings/xsettings_parse.cpp)
target_include_directories(gui_forms_xsettings_parse_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/include)
# The public headers it includes refer to the checked-borrows link
# marker in a checked build, which only the core library defines.
target_link_libraries(gui_forms_xsettings_parse_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_xsettings_parse_tests COMMAND gui_forms_xsettings_parse_tests)
# The OS presentation preferences a host reports, through the headless host
# (gui-study items 1 and 2), and the rule that only size changes lay out.
add_executable(gui_forms_presentation_host_preferences_tests tests/presentation_host_preferences_tests.cpp)
target_link_libraries(gui_forms_presentation_host_preferences_tests PRIVATE gui_forms_host_headless)
add_test(NAME gui_forms_presentation_host_preferences_tests COMMAND gui_forms_presentation_host_preferences_tests)
# What the AT-SPI bridge publishes for a node: pure, so on every platform;
# its numbers against at-spi2-core's atspi-constants.h where installed (77
# elsewhere).
add_executable(gui_forms_atspi_mapping_tests
    tests/atspi_mapping_tests.cpp ${GUI_FORMS_SOURCE_DIR}/src/host/linux/accessibility/atspi_mapping.cpp)
target_include_directories(gui_forms_atspi_mapping_tests PRIVATE ${GUI_FORMS_SOURCE_DIR} ${GUI_FORMS_SOURCE_DIR}/include)
target_link_libraries(gui_forms_atspi_mapping_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_atspi_mapping_tests COMMAND gui_forms_atspi_mapping_tests)
add_executable(gui_forms_atspi_constants_tests tests/atspi_constants_tests.cpp)
target_include_directories(gui_forms_atspi_constants_tests PRIVATE ${GUI_FORMS_SOURCE_DIR} ${GUI_FORMS_SOURCE_DIR}/include)
target_link_libraries(gui_forms_atspi_constants_tests PRIVATE gui_forms_core)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(GUI_FORMS_TEST_ATSPI QUIET atspi-2)
        if(GUI_FORMS_TEST_ATSPI_FOUND)
            target_include_directories(gui_forms_atspi_constants_tests PRIVATE ${GUI_FORMS_TEST_ATSPI_INCLUDE_DIRS})
        endif()
    endif()
endif()
add_test(NAME gui_forms_atspi_constants_tests COMMAND gui_forms_atspi_constants_tests)
set_tests_properties(gui_forms_atspi_constants_tests PROPERTIES SKIP_RETURN_CODE 77)
# The session-bus readers of the X11 host (the desktop portal's appearance,
# the accessibility status) on STXlib's D-Bus client: pure, on every
# platform where STXlib has stx_dbus; and on Linux a probe of the real
# session bus (77 without one, or without a portal that names appearance).
if(TARGET stxlib::dbus)
    add_executable(gui_forms_desktop_bus_parse_tests
        tests/desktop_bus_parse_tests.cpp ${GUI_FORMS_SOURCE_DIR}/src/host/linux/settings/desktop_bus_parse.cpp)
    target_include_directories(gui_forms_desktop_bus_parse_tests PRIVATE ${GUI_FORMS_SOURCE_DIR})
    target_link_libraries(gui_forms_desktop_bus_parse_tests PRIVATE stxlib::dbus)
    add_test(NAME gui_forms_desktop_bus_parse_tests COMMAND gui_forms_desktop_bus_parse_tests)
    # An X11 guest's file chooser (the XDG desktop portal's OpenFile and
    # Response): pure, on every platform with stx_dbus.
    add_executable(gui_forms_portal_file_chooser_parse_tests
        tests/portal_file_chooser_parse_tests.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/host/linux/services/portal_file_chooser_parse.cpp)
    target_include_directories(gui_forms_portal_file_chooser_parse_tests PRIVATE
        ${GUI_FORMS_SOURCE_DIR} ${GUI_FORMS_SOURCE_DIR}/include)
    target_link_libraries(gui_forms_portal_file_chooser_parse_tests PRIVATE gui_forms_core stxlib::dbus)
    add_test(NAME gui_forms_portal_file_chooser_parse_tests COMMAND gui_forms_portal_file_chooser_parse_tests)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_executable(gui_forms_linux_desktop_bus_probe
            tests/linux_desktop_bus_probe.cpp
            ${GUI_FORMS_SOURCE_DIR}/src/host/linux/settings/desktop_bus_parse.cpp
            ${GUI_FORMS_SOURCE_DIR}/src/surface/linux/services/linux_desktop_bus.cpp
            ${GUI_FORMS_SOURCE_DIR}/src/surface/linux/settings/desktop_bus_watch.cpp)
        target_include_directories(gui_forms_linux_desktop_bus_probe PRIVATE ${GUI_FORMS_SOURCE_DIR})
        target_link_libraries(gui_forms_linux_desktop_bus_probe PRIVATE gui_forms_core stxlib::dbus)
        add_test(NAME gui_forms_linux_desktop_bus_probe COMMAND gui_forms_linux_desktop_bus_probe)
        set_tests_properties(gui_forms_linux_desktop_bus_probe PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 30)
    endif()
endif()
# Items 1 and 2 on the real Windows and macOS desktops: the presentation
# preferences and the assistive-technology fact as each host reads them
# (tests/windows_presentation_probe.cpp, tests/macos_presentation_probe.mm),
# beside the Linux probe above. 77 without a desktop session.
if(TARGET gui_forms_host_windows)
    add_executable(gui_forms_windows_presentation_probe tests/windows_presentation_probe.cpp)
    target_compile_definitions(gui_forms_windows_presentation_probe PRIVATE ${GUI_FORMS_WINDOWS_DEFINITIONS})
    target_include_directories(gui_forms_windows_presentation_probe PRIVATE ${GUI_FORMS_SOURCE_DIR})
    target_link_libraries(gui_forms_windows_presentation_probe PRIVATE gui_forms_host_windows)
    add_test(NAME gui_forms_windows_presentation_probe COMMAND gui_forms_windows_presentation_probe)
    set_tests_properties(gui_forms_windows_presentation_probe PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 30)
endif()
if(TARGET gui_forms_host_macos)
    add_executable(gui_forms_macos_presentation_probe tests/macos_presentation_probe.mm)
    target_compile_options(gui_forms_macos_presentation_probe PRIVATE -fobjc-arc)
    target_include_directories(gui_forms_macos_presentation_probe PRIVATE ${GUI_FORMS_SOURCE_DIR})
    target_link_libraries(gui_forms_macos_presentation_probe PRIVATE gui_forms_host_macos)
    add_test(NAME gui_forms_macos_presentation_probe COMMAND gui_forms_macos_presentation_probe)
    set_tests_properties(gui_forms_macos_presentation_probe PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 30)
endif()
# The X11 host's compositor frame synchronisation takes plain numbers and
# no Xlib, so it is tested on every platform.
add_executable(gui_forms_x11_frame_sync_tests
    tests/x11_frame_sync_tests.cpp ${GUI_FORMS_SOURCE_DIR}/src/host/linux/frame_sync/x11_frame_sync.cpp)
target_include_directories(gui_forms_x11_frame_sync_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/include)
target_link_libraries(gui_forms_x11_frame_sync_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_x11_frame_sync_tests COMMAND gui_forms_x11_frame_sync_tests)
# The hosts' locale pattern conversions (UTS #35 for macOS, strftime for
# Linux, format pictures for Windows) take plain text, so they are tested
# on every platform; each platform's own reader is compiled in where it
# builds.
add_executable(gui_forms_host_locale_tests
    tests/host_locale_tests.cpp
    ${GUI_FORMS_SOURCE_DIR}/src/host/macos/locale/icu_date_pattern.cpp
    ${GUI_FORMS_SOURCE_DIR}/src/host/linux/locale/strftime_date_pattern.cpp
    ${GUI_FORMS_SOURCE_DIR}/src/surface/windows/locale/windows_date_pattern.cpp)
target_include_directories(gui_forms_host_locale_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/include)
target_link_libraries(gui_forms_host_locale_tests PRIVATE gui_forms_core)
if(APPLE)
    find_library(GUI_FORMS_COREFOUNDATION CoreFoundation REQUIRED)
    target_sources(gui_forms_host_locale_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/src/surface/macos/locale/macos_locale.cpp)
    target_compile_definitions(gui_forms_host_locale_tests PRIVATE GUI_FORMS_TEST_MACOS_LOCALE=1)
    target_link_libraries(gui_forms_host_locale_tests PRIVATE ${GUI_FORMS_COREFOUNDATION})
elseif(UNIX)
    target_sources(gui_forms_host_locale_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/src/surface/linux/locale/posix_locale.cpp)
    target_compile_definitions(gui_forms_host_locale_tests PRIVATE GUI_FORMS_TEST_POSIX_LOCALE=1)
elseif(WIN32)
    target_sources(gui_forms_host_locale_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/src/surface/windows/locale/windows_locale.cpp)
    target_compile_definitions(gui_forms_host_locale_tests PRIVATE
        ${GUI_FORMS_WINDOWS_DEFINITIONS} GUI_FORMS_TEST_WINDOWS_LOCALE=1)
endif()
add_test(NAME gui_forms_host_locale_tests COMMAND gui_forms_host_locale_tests)
# The single-surface window manager's desk, input queue and compositing,
# and the browser host's input rules, present record and dialog rules:
# plain C++, tested on every platform.
add_executable(gui_forms_surface_desk_tests
    tests/surface_desk_tests.cpp
    ${GUI_FORMS_SOURCE_DIR}/src/host/surface/compose/surface_compose.cpp
    ${GUI_FORMS_SOURCE_DIR}/src/host/surface/desk/surface_desk.cpp
    ${GUI_FORMS_SOURCE_DIR}/src/host/surface/input/surface_input.cpp)
target_include_directories(gui_forms_surface_desk_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/include)
target_link_libraries(gui_forms_surface_desk_tests PRIVATE gui_forms_core Threads::Threads)
add_test(NAME gui_forms_surface_desk_tests COMMAND gui_forms_surface_desk_tests)
# The presentation shim (docs/user/presentation.md): geometry, the
# normative trace order, and both paths with fallback over in-memory
# fakes. Plain C++, tested on every platform.
add_executable(gui_forms_presentation_shim_tests tests/presentation_shim_tests.cpp)
target_include_directories(gui_forms_presentation_shim_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/include)
target_link_libraries(gui_forms_presentation_shim_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_presentation_shim_tests COMMAND gui_forms_presentation_shim_tests)
# The first-frame show gate (first_frame_show.hpp): the policy each
# host carries out before a new window goes on screen. Plain C++.
add_executable(gui_forms_first_frame_show_tests tests/first_frame_show_tests.cpp)
target_include_directories(gui_forms_first_frame_show_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/include ${GUI_FORMS_SOURCE_DIR})
target_link_libraries(gui_forms_first_frame_show_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_first_frame_show_tests COMMAND gui_forms_first_frame_show_tests)
add_executable(gui_forms_host_scroll_damage_tests tests/host_scroll_damage_tests.cpp)
target_include_directories(gui_forms_host_scroll_damage_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/include)
target_link_libraries(gui_forms_host_scroll_damage_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_host_scroll_damage_tests COMMAND gui_forms_host_scroll_damage_tests)
add_executable(gui_forms_web_host_rules_tests
    tests/web_host_rules_tests.cpp
    ${GUI_FORMS_SOURCE_DIR}/src/host/web/application/web_dialog_rules.cpp
    ${GUI_FORMS_SOURCE_DIR}/src/host/web/input/web_input_rules.cpp
    ${GUI_FORMS_SOURCE_DIR}/src/host/web/page/web_present.cpp)
target_include_directories(gui_forms_web_host_rules_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/include)
target_link_libraries(gui_forms_web_host_rules_tests PRIVATE gui_forms_core)
# The page half and its exports, read as text: the attach order and the
# calls' arity.
gui_forms_test_paths(gui_forms_web_host_rules_tests GUI_FORMS_SOURCE
    GUI_FORMS_WEB_HOST_JS src/surface/web/page/web_host.js
    GUI_FORMS_WEB_PAGE_EXPORTS src/surface/web/page/web_page_exports.cpp)
add_test(NAME gui_forms_web_host_rules_tests COMMAND gui_forms_web_host_rules_tests)
# The X11 host's computed click counts and context keys take plain
# values and no Xlib, so they are tested on every platform.
add_executable(gui_forms_linux_input_rules_tests
    tests/linux_input_rules_tests.cpp ${GUI_FORMS_SOURCE_DIR}/src/host/linux/application/linux_input_rules.cpp)
target_include_directories(gui_forms_linux_input_rules_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/include)
# The public headers it includes refer to the checked-borrows link
# marker in a checked build, which only the core library defines.
target_link_libraries(gui_forms_linux_input_rules_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_linux_input_rules_tests COMMAND gui_forms_linux_input_rules_tests)
# The Windows host's DirectManipulation rules take plain values and no
# windows.h, so they are tested on every platform.
add_executable(gui_forms_windows_manipulation_rules_tests
    tests/windows_manipulation_rules_tests.cpp
    ${GUI_FORMS_SOURCE_DIR}/src/host/windows/input/windows_manipulation_rules.cpp)
target_include_directories(gui_forms_windows_manipulation_rules_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/include)
target_link_libraries(gui_forms_windows_manipulation_rules_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_windows_manipulation_rules_tests COMMAND gui_forms_windows_manipulation_rules_tests)
# The touch and pen contact rules every host feeds take plain values and
# no platform headers, so they are tested on every platform.
add_executable(gui_forms_touch_contact_rules_tests
    tests/touch_contact_rules_tests.cpp
    ${GUI_FORMS_SOURCE_DIR}/src/host/touch/touch_contact_rules.cpp)
target_include_directories(gui_forms_touch_contact_rules_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/include)
target_link_libraries(gui_forms_touch_contact_rules_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_touch_contact_rules_tests COMMAND gui_forms_touch_contact_rules_tests)
# The touch sources against one another: the macOS host's own touch screen
# and pen reader (layouts from synthetic descriptors, contact identities,
# the glass learned from the system pointer's echoes, routes to the surface
# a contact landed on) gives the same events through the shared rules as a
# platform's contacts do. Plain values, every platform.
add_executable(gui_forms_touch_sources_tests
    tests/touch_sources_tests.cpp
    ${GUI_FORMS_SOURCE_DIR}/src/host/touch/touch_contact_rules.cpp
    ${GUI_FORMS_SOURCE_DIR}/src/host/touch/touch_digitizer.cpp
    ${GUI_FORMS_SOURCE_DIR}/src/host/touch/touch_glass_mapping.cpp
    ${GUI_FORMS_SOURCE_DIR}/src/host/touch/touch_hid_descriptor.cpp
    ${GUI_FORMS_SOURCE_DIR}/src/host/touch/touch_surface_routes.cpp)
target_include_directories(gui_forms_touch_sources_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/include)
target_link_libraries(gui_forms_touch_sources_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_touch_sources_tests COMMAND gui_forms_touch_sources_tests)
# Touch-action through a window: the shared rules fed as a host feeds
# them, the window's settle, the pan's target and the fling.
add_executable(gui_forms_touch_action_tests
    tests/touch_action_tests.cpp
    ${GUI_FORMS_SOURCE_DIR}/src/host/touch/touch_contact_rules.cpp)
target_include_directories(gui_forms_touch_action_tests PRIVATE ${GUI_FORMS_SOURCE_DIR}/include)
target_link_libraries(gui_forms_touch_action_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_touch_action_tests COMMAND gui_forms_touch_action_tests)
add_executable(gui_forms_page_view_document_tests tests/page_view_document_tests.cpp)
target_link_libraries(gui_forms_page_view_document_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_page_view_document_tests COMMAND gui_forms_page_view_document_tests)
add_executable(gui_forms_navigation_pane_tests tests/navigation_pane_tests.cpp)
target_link_libraries(gui_forms_navigation_pane_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_navigation_pane_tests COMMAND gui_forms_navigation_pane_tests)
add_executable(gui_forms_dock_site_tests tests/dock_site_tests.cpp)
target_link_libraries(gui_forms_dock_site_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_dock_site_tests COMMAND gui_forms_dock_site_tests)
add_executable(gui_forms_mdi_tests tests/mdi_tests.cpp)
target_link_libraries(gui_forms_mdi_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_mdi_tests COMMAND gui_forms_mdi_tests)
add_executable(gui_forms_dock_auto_hide_tests tests/dock_auto_hide_tests.cpp)
target_link_libraries(gui_forms_dock_auto_hide_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_dock_auto_hide_tests COMMAND gui_forms_dock_auto_hide_tests)
add_executable(gui_forms_tree_list_view_tests tests/tree_list_view_tests.cpp)
target_link_libraries(gui_forms_tree_list_view_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_tree_list_view_tests COMMAND gui_forms_tree_list_view_tests)

add_executable(gui_forms_pie_chart_tests tests/pie_chart_tests.cpp)
target_link_libraries(gui_forms_pie_chart_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_pie_chart_tests COMMAND gui_forms_pie_chart_tests)
add_executable(gui_forms_membrane_string_tests tests/membrane_string_tests.cpp)
target_link_libraries(gui_forms_membrane_string_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_membrane_string_tests COMMAND gui_forms_membrane_string_tests)
add_executable(gui_forms_button_text_box_tests tests/button_text_box_tests.cpp)
target_link_libraries(gui_forms_button_text_box_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_button_text_box_tests COMMAND gui_forms_button_text_box_tests)
add_executable(gui_forms_popup_container_box_tests tests/popup_container_box_tests.cpp)
target_link_libraries(gui_forms_popup_container_box_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_popup_container_box_tests COMMAND gui_forms_popup_container_box_tests)
add_executable(gui_forms_checked_combo_box_tests tests/checked_combo_box_tests.cpp)
target_link_libraries(gui_forms_checked_combo_box_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_checked_combo_box_tests COMMAND gui_forms_checked_combo_box_tests)
add_executable(gui_forms_number_text_tests tests/number_text_tests.cpp)
target_link_libraries(gui_forms_number_text_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_number_text_tests COMMAND gui_forms_number_text_tests)
# 77: the C-locale half passed but no comma locale is installed, so the
# half that proves the parser ignores LC_NUMERIC did not run.
set_tests_properties(gui_forms_number_text_tests PROPERTIES SKIP_RETURN_CODE 77)

add_executable(gui_forms_row_height_index_tests tests/row_height_index_tests.cpp)
target_link_libraries(gui_forms_row_height_index_tests PRIVATE gui_forms_controls)
# The adapter's private header includes STXlib's.
target_link_libraries(gui_forms_row_height_index_tests PRIVATE stxlib::algorithms)
add_test(NAME gui_forms_row_height_index_tests COMMAND gui_forms_row_height_index_tests)

# The window capsule: its gesture rules and the control.
add_executable(gui_forms_window_capsule_tests tests/window_capsule_tests.cpp)
target_link_libraries(gui_forms_window_capsule_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_window_capsule_tests COMMAND gui_forms_window_capsule_tests)

add_executable(gui_forms_virtual_rows_view_tests tests/virtual_rows_view_tests.cpp)
target_link_libraries(gui_forms_virtual_rows_view_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_virtual_rows_view_tests COMMAND gui_forms_virtual_rows_view_tests)

add_executable(gui_forms_list_view_tests tests/list_view_tests.cpp)
target_link_libraries(gui_forms_list_view_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_list_view_tests COMMAND gui_forms_list_view_tests)
add_executable(gui_forms_sibling_measure_tests tests/sibling_measure_tests.cpp)
target_link_libraries(gui_forms_sibling_measure_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_sibling_measure_tests COMMAND gui_forms_sibling_measure_tests)
add_executable(gui_forms_row_part_minimum_tests tests/row_part_minimum_tests.cpp)
target_link_libraries(gui_forms_row_part_minimum_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_row_part_minimum_tests COMMAND gui_forms_row_part_minimum_tests)

# Hostile handlers (house style 5, commit then notify; owner decision
# 2026-11-16): handlers that clear or replace the items, detach the
# control, drop its last reference or destroy the window from inside a
# notification. One test per subject, and the last-reference drop as its
# own test, so a finding names its control; the sanitizer tree runs them.
add_executable(gui_forms_hostile_handlers_tests tests/hostile_handlers/hostile_handlers_tests.cpp)
target_link_libraries(gui_forms_hostile_handlers_tests PRIVATE gui_forms_controls)
foreach(_gui_hostile_subject IN ITEMS list_view list_box checked_list_box combo_box tree_view tab_control
        split_container track_bar h_scroll_bar numeric_up_down data_grid_view menu_strip context_menu
        tree_list_view virtual_rows_view window_keys)
    add_test(NAME gui_forms_hostile_handlers_${_gui_hostile_subject}
             COMMAND gui_forms_hostile_handlers_tests --subject ${_gui_hostile_subject} --actions mutate)
    add_test(NAME gui_forms_hostile_handlers_${_gui_hostile_subject}_release
             COMMAND gui_forms_hostile_handlers_tests --subject ${_gui_hostile_subject} --actions release)
endforeach()

# IC3: the property families' value rules, now clauses of declarations
# beside the families' headers, hold at their bounds through the setters.
add_executable(gui_forms_ic_property_clauses_tests tests/ic/ic_property_clauses_tests.cpp)
target_link_libraries(gui_forms_ic_property_clauses_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_ic_property_clauses_tests COMMAND gui_forms_ic_property_clauses_tests)

add_executable(gui_forms_kept_layout_tests tests/kept_layout_tests.cpp)
target_link_libraries(gui_forms_kept_layout_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_kept_layout_tests COMMAND gui_forms_kept_layout_tests)

add_executable(gui_forms_data_grid_view_tests tests/data_grid_view_tests.cpp)
target_link_libraries(gui_forms_data_grid_view_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_data_grid_view_tests COMMAND gui_forms_data_grid_view_tests)
# The one data engine's million-row workload (cp33); set
# GUI_FORMS_GRID_WORKLOAD_TIMING for each step's time.
add_executable(gui_forms_data_grid_view_workload_tests tests/data_grid_view_workload_tests.cpp)
target_link_libraries(gui_forms_data_grid_view_workload_tests PRIVATE gui_forms_controls)
# Three parts, one ctest entry each, so no part nears the minute.
foreach(part 1 2 3)
    add_test(NAME gui_forms_data_grid_view_workload_tests_${part}
             COMMAND gui_forms_data_grid_view_workload_tests ${part})
endforeach()
add_executable(gui_forms_data_grid_view_order_tests tests/data_grid_view_order_tests.cpp)
target_link_libraries(gui_forms_data_grid_view_order_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_data_grid_view_order_tests COMMAND gui_forms_data_grid_view_order_tests)

add_executable(gui_forms_masked_text_box_tests tests/masked_text_box_tests.cpp)
target_link_libraries(gui_forms_masked_text_box_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_masked_text_box_tests COMMAND gui_forms_masked_text_box_tests)
add_executable(gui_forms_rich_text_box_tests tests/rich_text_box_tests.cpp)
target_link_libraries(gui_forms_rich_text_box_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_rich_text_box_tests COMMAND gui_forms_rich_text_box_tests)

add_executable(gui_forms_month_calendar_tests tests/month_calendar_tests.cpp)
target_link_libraries(gui_forms_month_calendar_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_month_calendar_tests COMMAND gui_forms_month_calendar_tests)

add_executable(gui_forms_breaker_state_copies_tests tests/breaker_state_copies_tests.cpp)
target_link_libraries(gui_forms_breaker_state_copies_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_breaker_state_copies_tests COMMAND gui_forms_breaker_state_copies_tests)

add_executable(gui_forms_ribbon_gallery_tests tests/ribbon_gallery_tests.cpp)
target_link_libraries(gui_forms_ribbon_gallery_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_ribbon_gallery_tests COMMAND gui_forms_ribbon_gallery_tests)
add_executable(gui_forms_quick_access_toolbar_tests tests/quick_access_toolbar_tests.cpp)
target_link_libraries(gui_forms_quick_access_toolbar_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_quick_access_toolbar_tests COMMAND gui_forms_quick_access_toolbar_tests)
add_executable(gui_forms_ribbon_tool_tip_tests tests/ribbon_tool_tip_tests.cpp)
target_link_libraries(gui_forms_ribbon_tool_tip_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_ribbon_tool_tip_tests COMMAND gui_forms_ribbon_tool_tip_tests)
# Every command a Ribbon, RibbonGallery, ToolStrip or Quick Access Toolbar
# presents shows a tooltip on hover (the class of a migration dropping them).
add_executable(gui_forms_command_tool_tip_class_tests tests/command_tool_tip_class_tests.cpp)
target_link_libraries(gui_forms_command_tool_tip_class_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_command_tool_tip_class_tests COMMAND gui_forms_command_tool_tip_class_tests)
add_executable(gui_forms_ribbon_look_tests tests/ribbon_look_tests.cpp)
target_link_libraries(gui_forms_ribbon_look_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_ribbon_look_tests COMMAND gui_forms_ribbon_look_tests)
add_executable(gui_forms_overlay_shadow_tests tests/overlay_shadow_tests.cpp)
target_link_libraries(gui_forms_overlay_shadow_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_overlay_shadow_tests COMMAND gui_forms_overlay_shadow_tests)
add_executable(gui_forms_ribbon_state_tests tests/ribbon_state_tests.cpp)
target_link_libraries(gui_forms_ribbon_state_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_ribbon_state_tests COMMAND gui_forms_ribbon_state_tests)
# gui_forms::Settings over stxlib::settings; an undeclared item and an index
# past a list's count are client defects that fail fast.
add_executable(gui_forms_settings_tests tests/settings_tests.cpp)
target_link_libraries(gui_forms_settings_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_settings_tests COMMAND gui_forms_settings_tests)
add_test(NAME gui_forms_settings_undeclared_stops
         COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_settings_tests> -DMODE=undeclared
                 "-DEXPECTED=GUI.Forms: fatal exception at settings.undeclared_item: gui_forms::Settings: an item was not declared in its SettingsPlan"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fail_fast.cmake)
add_test(NAME gui_forms_settings_past_count_stops
         COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_settings_tests> -DMODE=past_count
                 "-DEXPECTED=GUI.Forms: fatal exception at settings.recent_file: gui_forms::Settings: a list index past the list's count"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fail_fast.cmake)
# Declared settings schemas (gui-study item 31): the reader's refusals, the
# generators, and every type through SettingsFields, a save and a reopen.
# The generated settings form needs the form layout's `pair` element.
add_executable(gui_forms_settings_schema_tests tests/settings_schema_tests.cpp)
target_link_libraries(gui_forms_settings_schema_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_settings_schema_tests COMMAND gui_forms_settings_schema_tests)
# Rating (gui-study item 35) and TimelineStrip (item 32).
add_executable(gui_forms_rating_tests tests/rating_tests.cpp)
target_link_libraries(gui_forms_rating_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_rating_tests COMMAND gui_forms_rating_tests)
add_executable(gui_forms_timeline_strip_tests tests/timeline_strip_tests.cpp)
target_link_libraries(gui_forms_timeline_strip_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_timeline_strip_tests COMMAND gui_forms_timeline_strip_tests)
add_executable(gui_forms_focus_region_tests tests/focus_region_tests.cpp)
target_link_libraries(gui_forms_focus_region_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_focus_region_tests COMMAND gui_forms_focus_region_tests)
add_executable(gui_forms_ribbon_vocabulary_tests tests/ribbon_vocabulary_tests.cpp)
target_link_libraries(gui_forms_ribbon_vocabulary_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_ribbon_vocabulary_tests COMMAND gui_forms_ribbon_vocabulary_tests)
add_executable(gui_forms_control_snapshot_tests tests/control_snapshot_tests.cpp)
target_include_directories(gui_forms_control_snapshot_tests PRIVATE tests)
target_link_libraries(gui_forms_control_snapshot_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_control_snapshot_tests COMMAND gui_forms_control_snapshot_tests)
# The window's ring is the only focus ring (gui-study item 26).
add_executable(gui_forms_focus_part_stand_down_tests tests/focus_part_stand_down_tests.cpp)
target_link_libraries(gui_forms_focus_part_stand_down_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_focus_part_stand_down_tests COMMAND gui_forms_focus_part_stand_down_tests)
add_executable(gui_forms_part_snapshot_tests tests/part_snapshot_tests.cpp)
target_include_directories(gui_forms_part_snapshot_tests PRIVATE tests)
target_link_libraries(gui_forms_part_snapshot_tests PRIVATE gui_forms_controls)
gui_forms_test_paths(gui_forms_part_snapshot_tests TESTS_SOURCE
    GUI_FORMS_PART_SNAPSHOT_GOLDEN tests/part_snapshot/stock_part_snapshot.txt)
add_test(NAME gui_forms_part_snapshot_tests COMMAND gui_forms_part_snapshot_tests)
add_executable(gui_forms_dock_drag_tests tests/dock_drag_tests.cpp)
target_include_directories(gui_forms_dock_drag_tests PRIVATE tests)
target_link_libraries(gui_forms_dock_drag_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_dock_drag_tests COMMAND gui_forms_dock_drag_tests)
add_executable(gui_forms_docking_vocabulary_tests tests/docking_vocabulary_tests.cpp)
target_link_libraries(gui_forms_docking_vocabulary_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_docking_vocabulary_tests COMMAND gui_forms_docking_vocabulary_tests)
add_executable(gui_forms_rules_tests tests/rules_tests.cpp)
target_link_libraries(gui_forms_rules_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_rules_tests COMMAND gui_forms_rules_tests)
add_executable(gui_forms_command_route_tests tests/command_route_tests.cpp)
target_link_libraries(gui_forms_command_route_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_command_route_tests COMMAND gui_forms_command_route_tests)
add_executable(gui_forms_ribbon_tests tests/ribbon_tests.cpp)
target_link_libraries(gui_forms_ribbon_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_ribbon_tests COMMAND gui_forms_ribbon_tests)
add_executable(gui_forms_ribbon_scaling_tests tests/ribbon_scaling_tests.cpp)
target_link_libraries(gui_forms_ribbon_scaling_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_ribbon_scaling_tests COMMAND gui_forms_ribbon_scaling_tests)
add_executable(gui_forms_ribbon_contextual_tests tests/ribbon_contextual_tests.cpp)
target_link_libraries(gui_forms_ribbon_contextual_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_ribbon_contextual_tests COMMAND gui_forms_ribbon_contextual_tests)
add_executable(gui_forms_ribbon_file_area_tests tests/ribbon_file_area_tests.cpp)
target_link_libraries(gui_forms_ribbon_file_area_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_ribbon_file_area_tests COMMAND gui_forms_ribbon_file_area_tests)
add_executable(gui_forms_tool_strip_container_tests tests/tool_strip_container_tests.cpp)
target_link_libraries(gui_forms_tool_strip_container_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_tool_strip_container_tests COMMAND gui_forms_tool_strip_container_tests)
add_executable(gui_forms_binding_navigator_tests tests/binding_navigator_tests.cpp)
target_link_libraries(gui_forms_binding_navigator_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_binding_navigator_tests COMMAND gui_forms_binding_navigator_tests)

add_executable(gui_forms_help_system_tests tests/help_system_tests.cpp)
target_link_libraries(gui_forms_help_system_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_help_system_tests COMMAND gui_forms_help_system_tests)
add_executable(gui_forms_help_book_reference_tests tests/help_book_reference_tests.cpp)
target_link_libraries(gui_forms_help_book_reference_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_help_book_reference_tests COMMAND gui_forms_help_book_reference_tests)
add_executable(gui_forms_laid_text_selection_tests tests/laid_text_selection_tests.cpp)
target_link_libraries(gui_forms_laid_text_selection_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_laid_text_selection_tests COMMAND gui_forms_laid_text_selection_tests)
add_executable(gui_forms_font_dialog_tests tests/font_dialog_tests.cpp)
target_link_libraries(gui_forms_font_dialog_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_font_dialog_tests COMMAND gui_forms_font_dialog_tests)

add_executable(gui_forms_background_worker_tests tests/background_worker_tests.cpp)
target_link_libraries(gui_forms_background_worker_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_background_worker_tests COMMAND gui_forms_background_worker_tests)

add_executable(gui_forms_task_dialog_tests tests/task_dialog_tests.cpp)
target_link_libraries(gui_forms_task_dialog_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_task_dialog_tests COMMAND gui_forms_task_dialog_tests)
add_executable(gui_forms_thread_exception_dialog_tests tests/thread_exception_dialog_tests.cpp)
target_link_libraries(gui_forms_thread_exception_dialog_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_thread_exception_dialog_tests COMMAND gui_forms_thread_exception_dialog_tests)
set_tests_properties(gui_forms_background_worker_tests PROPERTIES TIMEOUT 60)

add_executable(gui_forms_command_chain_tests tests/command_chain_tests.cpp)
target_link_libraries(gui_forms_command_chain_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_command_chain_tests COMMAND gui_forms_command_chain_tests)
add_executable(gui_forms_notify_icon_tests tests/notify_icon_tests.cpp)
target_link_libraries(gui_forms_notify_icon_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_notify_icon_tests COMMAND gui_forms_notify_icon_tests)
add_executable(gui_forms_printing_tests tests/printing_tests.cpp)
target_link_libraries(gui_forms_printing_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_printing_tests COMMAND gui_forms_printing_tests)
add_executable(gui_forms_toast_notification_tests tests/toast_notification_tests.cpp)
target_link_libraries(gui_forms_toast_notification_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_toast_notification_tests COMMAND gui_forms_toast_notification_tests)
add_executable(gui_forms_open_file_dialog_tests tests/open_file_dialog_tests.cpp)
target_link_libraries(gui_forms_open_file_dialog_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_open_file_dialog_tests COMMAND gui_forms_open_file_dialog_tests)
add_executable(gui_forms_save_file_dialog_tests tests/save_file_dialog_tests.cpp)
target_link_libraries(gui_forms_save_file_dialog_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_save_file_dialog_tests COMMAND gui_forms_save_file_dialog_tests)
add_executable(gui_forms_color_dialog_tests tests/color_dialog_tests.cpp)
target_link_libraries(gui_forms_color_dialog_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_color_dialog_tests COMMAND gui_forms_color_dialog_tests)
add_executable(gui_forms_folder_browser_dialog_tests tests/folder_browser_dialog_tests.cpp)
target_link_libraries(gui_forms_folder_browser_dialog_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_folder_browser_dialog_tests COMMAND gui_forms_folder_browser_dialog_tests)
add_executable(gui_forms_message_box_tests tests/message_box_tests.cpp)
target_link_libraries(gui_forms_message_box_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_message_box_tests COMMAND gui_forms_message_box_tests)

add_executable(gui_forms_anatomy_tests tests/anatomy_tests.cpp)
target_link_libraries(gui_forms_anatomy_tests PRIVATE gui_forms_lab)
add_test(NAME gui_forms_anatomy_tests COMMAND gui_forms_anatomy_tests)

add_executable(gui_forms_material_tests tests/material_tests.cpp)
target_link_libraries(gui_forms_material_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_material_tests COMMAND gui_forms_material_tests)

add_executable(gui_forms_theme_tests tests/theme_tests.cpp)
target_link_libraries(gui_forms_theme_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_tests COMMAND gui_forms_theme_tests)

add_executable(gui_forms_composition_controls_tests
    tests/composition_controls_tests.cpp
)
target_link_libraries(gui_forms_composition_controls_tests
    PRIVATE gui_forms_lab
)
add_test(NAME gui_forms_composition_controls_tests
    COMMAND gui_forms_composition_controls_tests)

add_executable(gui_forms_split_container_tests
    tests/split_container_tests.cpp
)
target_link_libraries(gui_forms_split_container_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_split_container_tests
         COMMAND gui_forms_split_container_tests)
add_executable(gui_forms_splitter_tests tests/splitter_tests.cpp)
target_link_libraries(gui_forms_splitter_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_splitter_tests COMMAND gui_forms_splitter_tests)
add_executable(gui_forms_node_graph_tests tests/node_graph_tests.cpp)
target_link_libraries(gui_forms_node_graph_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_node_graph_tests COMMAND gui_forms_node_graph_tests)
add_executable(gui_forms_node_graph_history_tests tests/node_graph_history_tests.cpp)
target_link_libraries(gui_forms_node_graph_history_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_node_graph_history_tests COMMAND gui_forms_node_graph_history_tests)
add_executable(gui_forms_link_router_tests tests/link_router_tests.cpp)
target_link_libraries(gui_forms_link_router_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_link_router_tests COMMAND gui_forms_link_router_tests)
# Non-finite values reaching indices and sorts (audit H4 and H5, a class).
add_executable(gui_forms_non_finite_property_tests tests/non_finite_property_tests.cpp)
target_link_libraries(gui_forms_non_finite_property_tests PRIVATE gui_forms_controls gui_forms_plot_primitives)
add_test(NAME gui_forms_non_finite_property_tests COMMAND gui_forms_non_finite_property_tests)
# The graph-space scene pieces (gap G8) and the public NodeCanvas (N1).
add_executable(gui_forms_scene_tests tests/scene_tests.cpp)
target_link_libraries(gui_forms_scene_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_scene_tests COMMAND gui_forms_scene_tests)
add_executable(gui_forms_node_canvas_tests tests/node_canvas_tests.cpp)
target_link_libraries(gui_forms_node_canvas_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_node_canvas_tests COMMAND gui_forms_node_canvas_tests)
add_executable(gui_forms_drag_engine_tests tests/drag_engine_tests.cpp)
target_link_libraries(gui_forms_drag_engine_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_drag_engine_tests COMMAND gui_forms_drag_engine_tests)
add_executable(gui_forms_drag_tracker_tests tests/drag_tracker_tests.cpp)
target_link_libraries(gui_forms_drag_tracker_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_drag_tracker_tests COMMAND gui_forms_drag_tracker_tests)
add_executable(gui_forms_scrub_gesture_tests tests/scrub_gesture_tests.cpp)
target_link_libraries(gui_forms_scrub_gesture_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_scrub_gesture_tests COMMAND gui_forms_scrub_gesture_tests)
add_executable(gui_forms_value_text_tests tests/value_text_tests.cpp)
target_link_libraries(gui_forms_value_text_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_value_text_tests COMMAND gui_forms_value_text_tests)
add_executable(gui_forms_value_bar_tests tests/value_bar_tests.cpp)
target_link_libraries(gui_forms_value_bar_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_value_bar_tests COMMAND gui_forms_value_bar_tests)
add_executable(gui_forms_active_border_tests tests/active_border_tests.cpp)
target_link_libraries(gui_forms_active_border_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_active_border_tests COMMAND gui_forms_active_border_tests)

add_executable(gui_forms_layout_contract_tests
    tests/layout_contract_tests.cpp
)
target_link_libraries(gui_forms_layout_contract_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_layout_contract_tests
         COMMAND gui_forms_layout_contract_tests)

# Stage L, phase L2: the layout style reader, against its conformance
# table and the layout corpus's style attributes.
add_executable(gui_forms_layout_style_tests
    tests/layout_style_tests.cpp
)
target_link_libraries(gui_forms_layout_style_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_layout_style_tests
         COMMAND gui_forms_layout_style_tests ${CMAKE_CURRENT_SOURCE_DIR}/tests/layout_corpus)

# Stage L, phase L5: the block flow solver headless, and BlockPanel
# with the 10,000-child counts.
add_executable(gui_forms_block_flow_solver_tests
    tests/block_flow_solver_tests.cpp
)
target_link_libraries(gui_forms_block_flow_solver_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_block_flow_solver_tests
         COMMAND gui_forms_block_flow_solver_tests)

add_executable(gui_forms_block_panel_tests
    tests/block_panel_tests.cpp
)
target_link_libraries(gui_forms_block_panel_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_block_panel_tests
         COMMAND gui_forms_block_panel_tests)

# The ImGui-class demonstrator's I2: ColorPicker and ColorValueEditor's
# drop-down picker.
add_executable(gui_forms_color_picker_tests
    tests/color_picker_tests.cpp
)
target_link_libraries(gui_forms_color_picker_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_color_picker_tests
         COMMAND gui_forms_color_picker_tests)

# The ImGui-class demonstrator's I9: FormLayout's labelled rows.
add_executable(gui_forms_form_layout_tests
    tests/form_layout_tests.cpp
)
target_link_libraries(gui_forms_form_layout_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_form_layout_tests
         COMMAND gui_forms_form_layout_tests)

# Stage L, phase L8a: TextBlock, the CSS text leaf, and the baselines
# the containers align it by.
add_executable(gui_forms_text_block_tests
    tests/text_block_tests.cpp
)
target_link_libraries(gui_forms_text_block_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_text_block_tests
         COMMAND gui_forms_text_block_tests)
# Layout study stage A: every registry control's natural size, the text
# controls' shared baseline through nested CSS containers, resize
# re-measurement, the text fields' columns and rows, and a text area filling
# its slot.
# The bridge composites: their contracts, natural sizes and baselines, colours
# only in the Lodestar palette, a theme without lengths, and reflow under it.
add_executable(gui_forms_bridge_panels_tests tests/bridge_panels_tests.cpp)
target_link_libraries(gui_forms_bridge_panels_tests PRIVATE gui_forms_controls)
gui_forms_test_paths(gui_forms_bridge_panels_tests GUI_FORMS_SOURCE
    GUI_FORMS_BRIDGE_CONTROLS_DIR demo/bridge/controls
    GUI_FORMS_BRIDGE_THEME_SHEET demo/themes/lodestar/lodestar.theme.css)
add_test(NAME gui_forms_bridge_panels_tests COMMAND gui_forms_bridge_panels_tests)
add_executable(gui_forms_intrinsic_size_and_baseline_tests
    tests/intrinsic_size_and_baseline_tests.cpp
)
target_link_libraries(gui_forms_intrinsic_size_and_baseline_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_intrinsic_size_and_baseline_tests
         COMMAND gui_forms_intrinsic_size_and_baseline_tests)
if(TARGET gui_forms_text_engine)
    add_executable(gui_forms_text_block_engine_tests
        tests/text_block_engine_tests.cpp
    )
    target_link_libraries(gui_forms_text_block_engine_tests PRIVATE gui_forms_controls gui_forms_text_engine)
    add_test(NAME gui_forms_text_block_engine_tests
             COMMAND gui_forms_text_block_engine_tests "${GUI_FORMS_SOURCE_DIR}/assets/fonts")
endif()

# Paragraph layout into caller storage (chat_stress gap A1): wrapping
# against TextBlock's lines and the shared greedy wrapper, the storage
# results, counted allocations, long words and emoji clusters; and the
# same against the bundled engine.
add_executable(gui_forms_paragraph_layout_tests
    tests/paragraph_layout_tests.cpp
)
target_link_libraries(gui_forms_paragraph_layout_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_paragraph_layout_tests
         COMMAND gui_forms_paragraph_layout_tests)
if(TARGET gui_forms_text_engine)
    add_executable(gui_forms_paragraph_layout_engine_tests
        tests/paragraph_layout_engine_tests.cpp
    )
    target_link_libraries(gui_forms_paragraph_layout_engine_tests PRIVATE gui_forms_controls gui_forms_text_engine)
    add_test(NAME gui_forms_paragraph_layout_engine_tests
             COMMAND gui_forms_paragraph_layout_engine_tests "${GUI_FORMS_SOURCE_DIR}/assets/fonts")
endif()

# Stage L, phase L5: absolute and relative positioning in the three CSS
# containers, layout diagnostics and the containing-block dependency.
add_executable(gui_forms_positioning_tests
    tests/positioning_tests.cpp
)
target_link_libraries(gui_forms_positioning_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_positioning_tests
         COMMAND gui_forms_positioning_tests)

# Stage L, phase L4: the grid solver headless, and GridPanel with
# the 10,000-child counts.
add_executable(gui_forms_grid_solver_tests
    tests/grid_solver_tests.cpp
)
target_link_libraries(gui_forms_grid_solver_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_grid_solver_tests
         COMMAND gui_forms_grid_solver_tests)

add_executable(gui_forms_grid_panel_tests
    tests/grid_panel_tests.cpp
)
target_link_libraries(gui_forms_grid_panel_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_grid_panel_tests
         COMMAND gui_forms_grid_panel_tests)

# Stage L, phase L3: the flex solver headless, and FlexPanel with
# the 10,000-child counts.
add_executable(gui_forms_flex_solver_tests
    tests/flex_solver_tests.cpp
)
target_link_libraries(gui_forms_flex_solver_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_flex_solver_tests
         COMMAND gui_forms_flex_solver_tests)

add_executable(gui_forms_layout_units_tests
    tests/layout_units_tests.cpp
)
target_link_libraries(gui_forms_layout_units_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_layout_units_tests
         COMMAND gui_forms_layout_units_tests "${GUI_FORMS_SOURCE_DIR}")

add_executable(gui_forms_flex_panel_tests
    tests/flex_panel_tests.cpp
)
target_link_libraries(gui_forms_flex_panel_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_flex_panel_tests
         COMMAND gui_forms_flex_panel_tests)

add_executable(gui_forms_geometry_tests
    tests/geometry_tests.cpp
)
target_link_libraries(gui_forms_geometry_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_geometry_tests
         COMMAND gui_forms_geometry_tests)

add_executable(gui_forms_geometry_facts_tests
    tests/geometry_facts_tests.cpp
)
target_link_libraries(gui_forms_geometry_facts_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_geometry_facts_tests
         COMMAND gui_forms_geometry_facts_tests)

add_executable(gui_forms_physical_length_tests
    tests/physical_length_tests.cpp
)
target_link_libraries(gui_forms_physical_length_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_physical_length_tests
         COMMAND gui_forms_physical_length_tests)

add_executable(gui_forms_geometry_nacre_tests
    tests/geometry_nacre_tests.cpp
)
target_link_libraries(gui_forms_geometry_nacre_tests PRIVATE gui_forms_controls)
gui_forms_add_theme(gui_forms_geometry_nacre_tests tests/fixtures/themes/nacre
    FUNCTION nacre_fixture NAMESPACE gui_forms_tests)
add_test(NAME gui_forms_geometry_nacre_tests
         COMMAND gui_forms_geometry_nacre_tests)

add_executable(gui_forms_layout_panel_tests
    tests/layout_panel_tests.cpp
)
target_link_libraries(gui_forms_layout_panel_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_layout_panel_tests
         COMMAND gui_forms_layout_panel_tests)

add_executable(gui_forms_window_resize_measure_tests
    tests/window_resize_measure_tests.cpp
)
target_link_libraries(gui_forms_window_resize_measure_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_window_resize_measure_tests
         COMMAND gui_forms_window_resize_measure_tests)

add_executable(gui_forms_window_root_slot_tests
    tests/window_root_slot_tests.cpp
)
target_link_libraries(gui_forms_window_root_slot_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_window_root_slot_tests
         COMMAND gui_forms_window_root_slot_tests)

add_executable(gui_forms_window_band_tests
    tests/window_band_tests.cpp
)
target_link_libraries(gui_forms_window_band_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_window_band_tests
         COMMAND gui_forms_window_band_tests)

add_executable(gui_forms_window_chrome_tests
    tests/window_chrome_tests.cpp
)
target_link_libraries(gui_forms_window_chrome_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_window_chrome_tests
         COMMAND gui_forms_window_chrome_tests)

add_executable(gui_forms_focus_restore_tests
    tests/focus_restore_tests.cpp
)
target_link_libraries(gui_forms_focus_restore_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_focus_restore_tests
         COMMAND gui_forms_focus_restore_tests)

add_executable(gui_forms_window_guideline_tests
    tests/window_guideline_tests.cpp
)
target_link_libraries(gui_forms_window_guideline_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_window_guideline_tests
         COMMAND gui_forms_window_guideline_tests)

add_executable(gui_forms_touch_tree_tests
    tests/touch_tree_tests.cpp
)
target_link_libraries(gui_forms_touch_tree_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_touch_tree_tests
         COMMAND gui_forms_touch_tree_tests)

add_executable(gui_forms_semantic_contract_tests
    tests/semantic_contract_tests.cpp
)
target_link_libraries(gui_forms_semantic_contract_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_semantic_contract_tests
         COMMAND gui_forms_semantic_contract_tests)

add_executable(gui_forms_focus_successor_tests
    tests/focus_successor_tests.cpp
)
target_link_libraries(gui_forms_focus_successor_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_focus_successor_tests
         COMMAND gui_forms_focus_successor_tests)

add_executable(gui_forms_layout_direction_tests
    tests/layout_direction_tests.cpp
)
target_link_libraries(gui_forms_layout_direction_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_layout_direction_tests
         COMMAND gui_forms_layout_direction_tests)

add_executable(gui_forms_right_to_left_tests
    tests/right_to_left_tests.cpp
)
target_link_libraries(gui_forms_right_to_left_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_right_to_left_tests
         COMMAND gui_forms_right_to_left_tests)

# The layout fixture corpus against checked-in Chromium references
# (notes:planning/stages/L-layout/PLAN.md section 6). The corpus path on the
# command line also selects this test when the corpus changes.
add_executable(gui_forms_layout_corpus_tests
    tests/layout_corpus_tests.cpp
)
target_link_libraries(gui_forms_layout_corpus_tests PRIVATE gui_forms_controls)
# Text fixtures (phase L8b) are laid out through the bundled text engine;
# a build without it reports them as not run, which fails the test.
set(GUI_FORMS_LAYOUT_CORPUS_FONTS)
if(TARGET gui_forms_text_engine)
    target_link_libraries(gui_forms_layout_corpus_tests PRIVATE gui_forms_text_engine)
    target_compile_definitions(gui_forms_layout_corpus_tests PRIVATE GUI_FORMS_LAYOUT_CORPUS_TEXT_ENGINE=1)
    set(GUI_FORMS_LAYOUT_CORPUS_FONTS --fonts ${GUI_FORMS_SOURCE_DIR}/assets/fonts)
endif()
add_test(NAME gui_forms_layout_corpus_tests
         COMMAND gui_forms_layout_corpus_tests ${CMAKE_CURRENT_SOURCE_DIR}/tests/layout_corpus
                 ${GUI_FORMS_LAYOUT_CORPUS_FONTS})

add_executable(gui_forms_responsive_track_panel_tests
    tests/responsive_track_panel_tests.cpp
)
target_link_libraries(gui_forms_responsive_track_panel_tests PRIVATE
    gui_forms_controls)
add_test(NAME gui_forms_responsive_track_panel_tests
         COMMAND gui_forms_responsive_track_panel_tests)

add_executable(gui_forms_command_overflow_panel_tests
    tests/command_overflow_panel_tests.cpp
)
target_link_libraries(gui_forms_command_overflow_panel_tests PRIVATE
    gui_forms_controls)
add_test(NAME gui_forms_command_overflow_panel_tests
         COMMAND gui_forms_command_overflow_panel_tests)

add_executable(gui_forms_tab_control_tests
    tests/tab_control_tests.cpp
)
target_link_libraries(gui_forms_tab_control_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_tab_control_tests
         COMMAND gui_forms_tab_control_tests)
add_executable(gui_forms_tab_control_strip_tests tests/tab_control_strip_tests.cpp)
target_link_libraries(gui_forms_tab_control_strip_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_tab_control_strip_tests COMMAND gui_forms_tab_control_strip_tests)

add_executable(gui_forms_focus_scope_tests
    tests/focus_scope_tests.cpp
)
target_link_libraries(gui_forms_focus_scope_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_focus_scope_tests
         COMMAND gui_forms_focus_scope_tests)

add_executable(gui_forms_control_depth_tests tests/control_depth_tests.cpp)
target_link_libraries(gui_forms_control_depth_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_control_depth_tests COMMAND gui_forms_control_depth_tests)

add_executable(gui_forms_animation_tests
    tests/animation_tests.cpp
)
target_link_libraries(gui_forms_animation_tests PRIVATE gui_forms_demo_controls)
add_test(NAME gui_forms_animation_tests
         COMMAND gui_forms_animation_tests)

add_executable(gui_forms_semantic_tests
    tests/semantic_tests.cpp
)
target_link_libraries(gui_forms_semantic_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_semantic_tests COMMAND gui_forms_semantic_tests)
# The node facts of the gui-study handoff (items 3 to 11, 13, 17, 30),
# tested by class: relations over random forms, inheritance at depth,
# rebinding, stale custom actions, scroll, landmarks, tab status, and the
# debug build's creating source.
add_executable(gui_forms_semantic_node_facts_tests tests/semantic_node_facts_tests.cpp)
target_link_libraries(gui_forms_semantic_node_facts_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_semantic_node_facts_tests COMMAND gui_forms_semantic_node_facts_tests)
# The semantic halves of the UI Automation provider and text tests'
# checks, on the same fixtures, headless (no host, no foreground).
add_executable(gui_forms_semantic_fixture_tests tests/semantic_fixture_tests.cpp)
target_link_libraries(gui_forms_semantic_fixture_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_semantic_fixture_tests COMMAND gui_forms_semantic_fixture_tests)

# The localizable-literal plugin, dogfooded: a unit with the plugin, one
# without it, a static and a shared library with it. Without the plugin
# the test checks the table reader only.
add_library(gui_forms_localizable_plugin_static STATIC tests/localizable_plugin_static.cpp)
target_link_libraries(gui_forms_localizable_plugin_static PUBLIC gui_forms_controls)
gui_forms_compile_with_localizable_plugin(gui_forms_localizable_plugin_static)
add_library(gui_forms_localizable_plugin_shared SHARED tests/localizable_plugin_shared.cpp)
target_include_directories(gui_forms_localizable_plugin_shared PRIVATE ${GUI_FORMS_SOURCE_DIR}/include)
gui_forms_compile_with_localizable_plugin(gui_forms_localizable_plugin_shared)
add_executable(gui_forms_localizable_plugin_tests
    tests/localizable_plugin_tests.cpp
    tests/localizable_plugin_plain.cpp)
target_link_libraries(gui_forms_localizable_plugin_tests PRIVATE
    gui_forms_localizable_plugin_static gui_forms_localizable_plugin_shared gui_forms_controls)
# The test opens the recorded files (tests/localizable_plugin*) under this
# checkout's root, so a test bundle carries them.
gui_forms_test_paths(gui_forms_localizable_plugin_tests TESTS_SOURCE
    GUI_FORMS_LOCALIZABLE_TEST_SOURCE_DIR "")
gui_forms_test_bundle_files(TESTS_SOURCE tests/localizable_plugin_tests.cpp tests/localizable_plugin_plain.cpp
    tests/localizable_plugin_shared.cpp)
if(GUI_FORMS_LOCALIZABLE_PLUGIN_PATH)
    target_compile_definitions(gui_forms_localizable_plugin_tests PRIVATE GUI_FORMS_LOCALIZABLE_TEST_PLUGIN)
    gui_forms_compile_with_localizable_plugin(gui_forms_localizable_plugin_tests
        SOURCES tests/localizable_plugin_tests.cpp)
endif()
add_test(NAME gui_forms_localizable_plugin_tests COMMAND gui_forms_localizable_plugin_tests)
# The dump tool reads the same tables from the linked program's file.
get_filename_component(_gf_compiler_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
find_program(GUI_FORMS_LLVM_OBJCOPY NAMES llvm-objcopy HINTS "${_gf_compiler_dir}")
if(GUI_FORMS_LOCALIZABLE_PLUGIN_PATH AND GUI_FORMS_LLVM_OBJCOPY AND Python3_EXECUTABLE)
    add_test(NAME gui_forms_localizable_dump_tests
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/dump_localizable_literals.py
                     --objcopy ${GUI_FORMS_LLVM_OBJCOPY} --require Ready --require "Static library text"
                     $<TARGET_FILE:gui_forms_localizable_plugin_tests>)
endif()

add_executable(gui_forms_lifecycle_controls_tests
    tests/lifecycle_controls_tests.cpp
)
target_link_libraries(gui_forms_lifecycle_controls_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_lifecycle_controls_tests
         COMMAND gui_forms_lifecycle_controls_tests)

add_executable(gui_forms_retained_lifetime_tests
    tests/retained_lifetime_tests.cpp
)
target_link_libraries(gui_forms_retained_lifetime_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_retained_lifetime_tests
         COMMAND gui_forms_retained_lifetime_tests)

add_executable(gui_forms_invalidation_damage_tests
    tests/invalidation_damage_tests.cpp
)
target_link_libraries(gui_forms_invalidation_damage_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_invalidation_damage_tests
         COMMAND gui_forms_invalidation_damage_tests)

add_executable(gui_forms_layout_liveness_tests
    tests/layout_liveness_tests.cpp
)
target_link_libraries(gui_forms_layout_liveness_tests PRIVATE gui_forms_controls gui_forms_core)
add_test(NAME gui_forms_layout_liveness_tests
         COMMAND gui_forms_layout_liveness_tests)

add_executable(gui_forms_display_chunk_tests
    tests/display_chunk_tests.cpp
)
target_link_libraries(gui_forms_display_chunk_tests PRIVATE gui_forms_controls gui_forms_core)
add_test(NAME gui_forms_display_chunk_tests COMMAND gui_forms_display_chunk_tests)
add_executable(gui_forms_display_extent_tests tests/display_extent_tests.cpp)
target_link_libraries(gui_forms_display_extent_tests PRIVATE gui_forms_controls gui_forms_core)
add_test(NAME gui_forms_display_extent_tests COMMAND gui_forms_display_extent_tests)

add_executable(gui_forms_paint_marks_tests
    tests/paint_marks_tests.cpp
)
target_link_libraries(gui_forms_paint_marks_tests PRIVATE gui_forms_controls gui_forms_core)
add_test(NAME gui_forms_paint_marks_tests COMMAND gui_forms_paint_marks_tests)

# The plots package's primitives, headless: numeric checks, golden tick
# tables and display traces, and the envelope's pixel-identity proof.
add_executable(gui_forms_plot_primitives_tests tests/plot_primitives_tests.cpp)
target_link_libraries(gui_forms_plot_primitives_tests PRIVATE gui_forms_plot_primitives)
if(GUI_FORMS_EFFECTS_VERIFIED)
    target_compile_definitions(gui_forms_plot_primitives_tests PRIVATE GUI_FORMS_EFFECT_TEST_VERIFIED)
endif()
add_test(NAME gui_forms_plot_primitives_tests COMMAND gui_forms_plot_primitives_tests)
add_executable(gui_forms_plot_decimation_raster_tests tests/plot_decimation_raster_tests.cpp)
target_link_libraries(gui_forms_plot_decimation_raster_tests PRIVATE gui_forms_plot_primitives)
add_test(NAME gui_forms_plot_decimation_raster_tests COMMAND gui_forms_plot_decimation_raster_tests)
# The graphics engine's coverage, buffer-age repair and the chart marks'
# geometry, against reference rasters.
add_executable(gui_forms_graphics_engine_tests tests/graphics_engine_tests.cpp)
target_link_libraries(gui_forms_graphics_engine_tests PRIVATE gui_forms_plot_primitives gui_forms_core)
add_test(NAME gui_forms_graphics_engine_tests COMMAND gui_forms_graphics_engine_tests)

add_executable(gui_forms_splash_baker_tests tests/splash_baker_tests.cpp)
target_link_libraries(gui_forms_splash_baker_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_splash_baker_tests COMMAND gui_forms_splash_baker_tests)
set_tests_properties(gui_forms_splash_baker_tests PROPERTIES TIMEOUT 30)
if(TARGET gui_forms_skia)
    add_executable(gui_forms_skia_splash_bake_tests tests/skia_splash_bake_tests.cpp)
    target_link_libraries(gui_forms_skia_splash_bake_tests PRIVATE gui_forms_skia gui_forms_core)
    add_test(NAME gui_forms_skia_splash_bake_tests COMMAND gui_forms_skia_splash_bake_tests)
    set_tests_properties(gui_forms_skia_splash_bake_tests PROPERTIES TIMEOUT 30)
endif()

add_executable(gui_forms_frame_scheduler_tests
    tests/frame_scheduler_tests.cpp
)
target_include_directories(gui_forms_frame_scheduler_tests PRIVATE ${GUI_FORMS_SOURCE_DIR})
target_link_libraries(gui_forms_frame_scheduler_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_frame_scheduler_tests COMMAND gui_forms_frame_scheduler_tests)

# Housekeeping expectations: a missed wake and a slow paint tick each give
# one telemetry record; a normal run gives none (owner, 2026-11-11).
add_executable(gui_forms_housekeeping_expectation_tests tests/housekeeping_expectation_tests.cpp)
target_link_libraries(gui_forms_housekeeping_expectation_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_housekeeping_expectation_tests COMMAND gui_forms_housekeeping_expectation_tests)

# The bit-flip run's persisting states (state hunt run 7): `repairs` puts the
# corrupted states right; each other mode corrupts state no write makes and
# must end through the fail-fast path with its defect report.
add_executable(gui_forms_flip_persists_tests tests/flip_persists_tests.cpp)
target_link_libraries(gui_forms_flip_persists_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_flip_persists_repairs COMMAND gui_forms_flip_persists_tests repairs)
foreach(_gui_flip_case IN ITEMS
        "lifecycle_bit|component.lifecycle|component lifecycle code is no state"
        "lifecycle_zero|component.lifecycle|component lifecycle code is no state"
        "lifecycle_dispose|component.lifecycle|component lifecycle code is no state"
        "enumerator|property.retained_enumerator|retained enumerator is outside its property enumeration .corrupted storage.: dock_style"
        "container_size|control.retained_size|retained container size is impossible .corrupted storage.: hollow"
        "range_bounds|range_control.bounds|range bounds are not finite and ordered")
    string(REPLACE "|" ";" _gui_flip_fields "${_gui_flip_case}")
    list(GET _gui_flip_fields 0 _gui_flip_mode)
    list(GET _gui_flip_fields 1 _gui_flip_site)
    list(GET _gui_flip_fields 2 _gui_flip_text)
    add_test(NAME gui_forms_flip_persists_${_gui_flip_mode}
             COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_flip_persists_tests>
                     -DMODE=${_gui_flip_mode}
                     "-DEXPECTED=GUI.Forms: fatal exception at ${_gui_flip_site}: ${_gui_flip_text}"
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fail_fast.cmake)
endforeach()

# The fail-fast boundary: each mode must end the process with its report
# (site and exception text) and never print "survived".
add_executable(gui_forms_fail_fast_tests tests/fail_fast_tests.cpp)
# It instantiates STXlib's gate templates itself (invoke_callback_classified).
target_link_libraries(gui_forms_fail_fast_tests PRIVATE gui_forms_host_headless stxlib::boundary)
foreach(_gui_fail_fast_case IN ITEMS
        "direct|test.direct|injected direct failure"
        "ui_timer|scheduler.ui_timer|injected timer failure"
        "motion_listener|delegate.callback|injected listener failure"
        "host_dispatch|host_session.dispatch|injected event failure"
        "long_message|test.long|L+END"
        "invariant|test.invariant|an invariant broke"
        "arrange_not_finite|control.arrange|GUI.Forms arranged bounds must be finite"
        "object|test.object|injected object failure"
        "event_handler|event.handler|injected handler failure"
        "member_handler|event.handler|injected member failure"
        "delegate_callback|delegate.callback|injected delegate failure"
        "delivering_non_standard|event.handler|an exception not derived from std::exception"
        "text_slice|text_slice|slice offset past the end of the text"
        "push_within_capacity|test.push|reserved capacity missing"
        "shrink_to|test.shrink|shrink would grow the sequence"
        "locks_held|test.locks_held|the report finished")
    string(REPLACE "|" ";" _gui_fail_fast_fields "${_gui_fail_fast_case}")
    list(GET _gui_fail_fast_fields 0 _gui_fail_fast_mode)
    list(GET _gui_fail_fast_fields 1 _gui_fail_fast_site)
    list(GET _gui_fail_fast_fields 2 _gui_fail_fast_text)
    # fail_fast() aborts: SIGABRT on Linux and macOS, which CTest counts as a failure
    # whatever the output says, so the mode runs through cmake/expect_fail_fast.cmake.
    add_test(NAME gui_forms_fail_fast_${_gui_fail_fast_mode}
             COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_fail_fast_tests>
                     -DMODE=${_gui_fail_fast_mode}
                     "-DEXPECTED=GUI.Forms: fatal exception at ${_gui_fail_fast_site}: ${_gui_fail_fast_text}"
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fail_fast.cmake)
endforeach()
# Handler exceptions with no channel (owner ruling 2026-11-30, option 1):
# each mode must end the process with its report and never print "survived".
add_executable(gui_forms_handler_fail_fast_tests tests/handler_fail_fast_tests.cpp)
target_link_libraries(gui_forms_handler_fail_fast_tests PRIVATE gui_forms_controls)
foreach(_gui_handler_case IN ITEMS
        "page_set_batch_destructor|page_set.batch_close|a pages_changed handler failed"
        "owner_draw_handler|event.handler|handler failed"
        "object_view_non_standard_observer|event.handler|an exception not derived from std::exception")
    string(REPLACE "|" ";" _gui_handler_fields "${_gui_handler_case}")
    list(GET _gui_handler_fields 0 _gui_handler_mode)
    list(GET _gui_handler_fields 1 _gui_handler_site)
    list(GET _gui_handler_fields 2 _gui_handler_text)
    add_test(NAME gui_forms_handler_fail_fast_${_gui_handler_mode}
             COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_handler_fail_fast_tests>
                     -DMODE=${_gui_handler_mode}
                     "-DEXPECTED=GUI.Forms: fatal exception at ${_gui_handler_site}: ${_gui_handler_text}"
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fail_fast.cmake)
endforeach()
# Callback lifetimes (decision 2026-12-05, option c): the window or the
# control destroyed from inside each kind of callback, (debug builds) a use
# after destruction failing fast at the poison, and the window destroyed
# inside its own layout pass refused.
add_executable(gui_forms_callback_lifetime_tests tests/callback_lifetime_tests.cpp)
target_link_libraries(gui_forms_callback_lifetime_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_callback_lifetime_tests COMMAND gui_forms_callback_lifetime_tests)
add_executable(gui_forms_callback_lifetime_fail_fast_tests tests/callback_lifetime_fail_fast_tests.cpp)
target_link_libraries(gui_forms_callback_lifetime_fail_fast_tests PRIVATE gui_forms_controls)
foreach(_gui_poison_case IN ITEMS
        "component_after_destruction|component.lifecycle|component used after its destruction"
        "window_after_destruction|surface_root.poison|a window or surface root was used after its destruction"
        "window_destroyed_in_layout|window.destroyed_in_layout|a window was destroyed inside its own layout pass")
    string(REPLACE "|" ";" _gui_poison_fields "${_gui_poison_case}")
    list(GET _gui_poison_fields 0 _gui_poison_mode)
    list(GET _gui_poison_fields 1 _gui_poison_site)
    list(GET _gui_poison_fields 2 _gui_poison_text)
    add_test(NAME gui_forms_callback_lifetime_fail_fast_${_gui_poison_mode}
             COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_callback_lifetime_fail_fast_tests>
                     -DMODE=${_gui_poison_mode}
                     "-DEXPECTED=GUI.Forms: fatal exception at ${_gui_poison_site}: ${_gui_poison_text}"
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fail_fast.cmake)
endforeach()
# SurfaceRoot's frame phases (FramePhaseStack, PaintPhase): nesting and
# unwinding, and each refused nesting failing fast with its report.
add_executable(gui_forms_frame_phase_tests tests/frame_phase_tests.cpp)
target_link_libraries(gui_forms_frame_phase_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_frame_phase_tests COMMAND gui_forms_frame_phase_tests)
set_tests_properties(gui_forms_frame_phase_tests PROPERTIES PASS_REGULAR_EXPRESSION "frame phases: ok")
foreach(_gui_frame_phase_case IN ITEMS
        "left_out_of_order|surface_root.frame_phase|a frame phase was left out of order"
        "layout_inside_describing|surface_root.frame_phase|a frame phase was entered where it cannot run"
        "presenting_outside_a_pass|surface_root.paint_phase|presenting began outside a paint pass or a capture"
        "pass_inside_a_pass|surface_root.paint_phase|a paint pass began inside another")
    string(REPLACE "|" ";" _gui_frame_phase_fields "${_gui_frame_phase_case}")
    list(GET _gui_frame_phase_fields 0 _gui_frame_phase_mode)
    list(GET _gui_frame_phase_fields 1 _gui_frame_phase_site)
    list(GET _gui_frame_phase_fields 2 _gui_frame_phase_text)
    add_test(NAME gui_forms_frame_phase_${_gui_frame_phase_mode}
             COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_frame_phase_tests>
                     -DMODE=${_gui_frame_phase_mode}
                     "-DEXPECTED=GUI.Forms: fatal exception at ${_gui_frame_phase_site}: ${_gui_frame_phase_text}"
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fail_fast.cmake)
endforeach()
# The proven-call helpers (STXC A5) keep their library calls' results when
# the caller's proof holds.
add_test(NAME gui_forms_fail_fast_proven_calls COMMAND gui_forms_fail_fast_tests proven_calls)
set_tests_properties(gui_forms_fail_fast_proven_calls PROPERTIES PASS_REGULAR_EXPRESSION "proven calls: ok")
# STXC wave 2: the public fail-fast stop, from a program that sees only the
# installed headers (no src/ include path, no private library).
add_executable(gui_forms_public_fail_fast_tests tests/public_fail_fast_tests.cpp)
target_link_libraries(gui_forms_public_fail_fast_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_public_fail_fast_compiles COMMAND gui_forms_public_fail_fast_tests compiles)
add_test(NAME gui_forms_public_fail_fast_stop
         COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_public_fail_fast_tests> -DMODE=stop
                 "-DEXPECTED=GUI.Forms: fatal exception at test.public_stop: a public invariant broke"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fail_fast.cmake)
# The report prints the failure snapshot's shadow frames: the gate's own
# frame (kind 7, named by the site) and the event frame the target threw
# in, closed by unwinding before the gate caught it.
add_test(NAME gui_forms_fail_fast_shadow_frames
         COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_fail_fast_tests> -DMODE=shadow_frames
                 "-DEXPECTED=GUI.Forms: shadow frames \\(2 open, 2 recorded\\):[^#]*#0 kind 7  test.frames 0[^#]*#1 kind 3 fail-fast.frame click 0"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fail_fast.cmake)
# The report's stack comes from STXlib's walk and names each frame's
# image through describe_address (A2 G2): at least one frame lies in the
# test executable itself (its main and test functions), on every host
# where STXlib's Capability::stack_trace and address_lookup hold (macOS,
# Linux and Windows).
add_test(NAME gui_forms_fail_fast_stack_images
         COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_fail_fast_tests> -DMODE=direct
                 "-DEXPECTED=GUI.Forms: stack:.*#[0-9]+ [^+]*gui_forms_fail_fast_tests[^+]*\\+0x[0-9a-f]+"
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fail_fast.cmake)

# The in-process test watchdog (tests/support/test_watchdog.hpp,
# cmake/TestWatchdog.cmake; hang watchdog layer A, owner 2026-11-29). The
# program links GUI.Forms' core, so it takes the watchdog like every other.
# `limits` checks that a test can lower its limit and never raise it, and
# passes. `hang` lowers the limit to 300 ms and hangs holding a mutex;
# `exit_hang` returns from main and hangs in a static destructor (where the C
# runtime's exit handlers run). Each must end through the fail-fast path with
# the watchdog's reason (program, limit and phase) and a stack, and never
# print "survived". `streams_hang` also holds the standard streams' locks,
# which the fail-fast path can wait on (it did on macOS, rollup 1): the
# watchdog's own line, written past every lock, must name the phase, and the
# process must end with a failing status, through the report or the reaper's
# kill 5 s later.
if(GUI_FORMS_TEST_WATCHDOG)
    add_executable(gui_forms_test_watchdog_tests tests/test_watchdog_tests.cpp)
    target_link_libraries(gui_forms_test_watchdog_tests PRIVATE gui_forms_core)
    add_test(NAME gui_forms_test_watchdog_tests COMMAND gui_forms_test_watchdog_tests limits)
    foreach(_gui_watchdog_case IN ITEMS "hang|deliberate hang" "exit_hang|exit")
        string(REPLACE "|" ";" _gui_watchdog_fields "${_gui_watchdog_case}")
        list(GET _gui_watchdog_fields 0 _gui_watchdog_mode)
        list(GET _gui_watchdog_fields 1 _gui_watchdog_phase)
        add_test(NAME gui_forms_test_watchdog_${_gui_watchdog_mode}
                 COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_test_watchdog_tests>
                         -DMODE=${_gui_watchdog_mode}
                         "-DEXPECTED=GUI.Forms: fatal exception at test.watchdog: test watchdog: gui_forms_test_watchdog_tests exceeded 300 ms in phase ${_gui_watchdog_phase}.*GUI.Forms: stack:"
                         -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fail_fast.cmake)
    endforeach()
    add_test(NAME gui_forms_test_watchdog_streams_hang
             COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_test_watchdog_tests> -DMODE=streams_hang
                     "-DEXPECTED=test watchdog: gui_forms_test_watchdog_tests exceeded 300 ms in phase streams hang"
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fail_fast.cmake)
endif()

# Borrowed views (borrow sanitizer): `plain` uses fresh views and passes
# in both builds; in the checked build each death mode must end the
# process with its report and never print "survived". The modes cover
# each fault on the child list, a collection read, a back link and a
# call-scope payload (tests/borrowed_view_tests.cpp), then stage 3.
add_executable(gui_forms_borrowed_view_tests tests/borrowed_view_tests.cpp)
target_link_libraries(gui_forms_borrowed_view_tests PRIVATE gui_forms_controls gui_forms_core Threads::Threads)
add_test(NAME gui_forms_borrowed_view_plain COMMAND gui_forms_borrowed_view_tests plain)
set_tests_properties(gui_forms_borrowed_view_plain PROPERTIES PASS_REGULAR_EXPRESSION "borrowed views: ok")
if(GUI_FORMS_CHECKED_BORROWS)
    set(_gui_borrow_stale "a borrowed view was used after a structural change of its owner")
    set(_gui_borrow_dead "a borrowed view was used after its owner was destroyed")
    set(_gui_borrow_thread "a borrowed view was used on another thread than the one it was lent on")
    set(_gui_borrow_range "a borrowed view was indexed past its end")
    set(_gui_borrow_null "a null borrowed pointer was dereferenced")
    foreach(_gui_borrow_case IN ITEMS
            "children|stale" "owner_death|dead" "children_thread|thread" "children_range|range"
            "collection|stale" "collection_death|dead" "collection_thread|thread" "collection_range|range"
            "back_link|stale" "back_link_death|dead" "back_link_thread|thread" "back_link_null|null"
            "payload_death|dead" "payload_thread|thread" "payload_range|range"
            "list_items|stale" "text_store|stale" "layout_workspace|stale" "write_lease|stale"
            "raster_death|dead" "tool_strip_items|stale"
            "inline_style|stale" "paint_text|dead")
        string(REPLACE "|" ";" _gui_borrow_fields "${_gui_borrow_case}")
        list(GET _gui_borrow_fields 0 _gui_borrow_mode)
        list(GET _gui_borrow_fields 1 _gui_borrow_fault)
        # Each mode ends in fail_borrow's abort (cmake/expect_fail_fast.cmake).
        add_test(NAME gui_forms_borrowed_view_${_gui_borrow_mode}
                 COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_borrowed_view_tests>
                         -DMODE=${_gui_borrow_mode}
                         "-DEXPECTED=GUI.Forms borrow sanitizer: ${_gui_borrow_${_gui_borrow_fault}}"
                         -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fail_fast.cmake)
    endforeach()
endif()

# The memory-model gaps (roadmap item 12; tests/memory_gaps_tests.cpp): the
# invariants in every build, then one deliberate violation per mode, each of
# which must end the process (cmake/expect_fail_fast.cmake): libc++
# hardening on a plain vector, span and string_view, and a Bounded slot read
# after take_last (AddressSanitizer's use-after-poison). A mode whose build
# lacks what it tests says so and passes.
add_executable(gui_forms_memory_gaps_tests tests/memory_gaps_tests.cpp)
target_link_libraries(gui_forms_memory_gaps_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_memory_gaps COMMAND gui_forms_memory_gaps_tests)
set_tests_properties(gui_forms_memory_gaps PROPERTIES PASS_REGULAR_EXPRESSION "memory gaps: ok")
foreach(_gui_gap_case IN ITEMS
        "hardened_vector_index|memory gaps: indexing past the end"
        "hardened_span_index|memory gaps: indexing past the end"
        "hardened_string_view_index|memory gaps: indexing past the end"
        "bounded_dead_slot|AddressSanitizer: use-after-poison")
    string(REPLACE "|" ";" _gui_gap_fields "${_gui_gap_case}")
    list(GET _gui_gap_fields 0 _gui_gap_mode)
    list(GET _gui_gap_fields 1 _gui_gap_expected)
    add_test(NAME gui_forms_memory_gaps_${_gui_gap_mode}
             COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_memory_gaps_tests>
                     -DMODE=${_gui_gap_mode} "-DEXPECTED=${_gui_gap_expected}"
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fail_fast.cmake)
endforeach()
# The lifetime gate's compile check (tests/memory_gaps_dangling.cpp): the
# sound borrows compile under -Werror=dangling, each dangling one is refused
# with that diagnostic.
if(_gui_syntax_check)
    set(_gui_gap_compile ${_gui_syntax_check} -Werror=dangling -I${GUI_FORMS_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/memory_gaps_dangling.cpp)
    add_test(NAME gui_forms_memory_gaps_lifetime COMMAND ${_gui_gap_compile})
    foreach(_gui_gap_misuse IN ITEMS text through view owner)
        string(TOUPPER ${_gui_gap_misuse} _gui_gap_macro)
        add_test(NAME gui_forms_memory_gaps_lifetime_refuses_${_gui_gap_misuse}
                 COMMAND ${_gui_gap_compile} -DMEMORY_GAPS_MISUSE_${_gui_gap_macro})
        set_tests_properties(gui_forms_memory_gaps_lifetime_refuses_${_gui_gap_misuse} PROPERTIES
            PASS_REGULAR_EXPRESSION "-Werror,-Wdangling")
    endforeach()
endif()

# ThreadRecordsEnd, the guard each GUI.Forms thread entry declares first.
add_executable(gui_forms_thread_records_tests tests/thread_records_tests.cpp)
target_link_libraries(gui_forms_thread_records_tests PRIVATE gui_forms_core stxlib::boundary stxlib::state)
add_test(NAME gui_forms_thread_records_tests COMMAND gui_forms_thread_records_tests)

add_executable(gui_forms_shadow_frames_tests tests/shadow_frames_tests.cpp)
target_link_libraries(gui_forms_shadow_frames_tests PRIVATE gui_forms_core stxlib::boundary)
add_test(NAME gui_forms_shadow_frames_tests COMMAND gui_forms_shadow_frames_tests)

# The private STXlib bridge (A2 T0): round trips, invalid UTF-8 refused.
# gui_forms_core brings STXlib's shared state, which an error record
# (a refused validation) numbers itself from.
add_executable(gui_forms_stxlib_bridge_tests tests/stxlib_bridge_tests.cpp)
target_link_libraries(gui_forms_stxlib_bridge_tests PRIVATE gui_forms_core stxlib::boundary)
add_test(NAME gui_forms_stxlib_bridge_tests COMMAND gui_forms_stxlib_bridge_tests)

# GUI.Forms' file operations on STXlib (src/platform/library_files.hpp, the
# shield): path round trips, exact and bounded reads, listing, copy, removal.
add_executable(gui_forms_library_files_tests tests/library_files_tests.cpp)
target_link_libraries(gui_forms_library_files_tests PRIVATE gui_forms_core stxlib::boundary)
add_test(NAME gui_forms_library_files_tests COMMAND gui_forms_library_files_tests)

add_executable(gui_forms_timer_tests tests/timer_tests.cpp)
target_link_libraries(gui_forms_timer_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_timer_tests COMMAND gui_forms_timer_tests)

add_executable(gui_forms_surface_capability_tests tests/surface_capability_tests.cpp)
target_link_libraries(gui_forms_surface_capability_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_surface_capability_tests COMMAND gui_forms_surface_capability_tests)

add_executable(gui_forms_dispatcher_tests tests/dispatcher_tests.cpp)
target_link_libraries(gui_forms_dispatcher_tests PRIVATE
    gui_forms_host_headless
    gui_forms_controls
)
add_test(NAME gui_forms_dispatcher_tests COMMAND gui_forms_dispatcher_tests)
set_tests_properties(gui_forms_dispatcher_tests PROPERTIES TIMEOUT 60)

# ThreadSanitizer's set beyond the C ABI (gap P2): the event stack and
# the sub-surface and live-surface machinery whose threads the C ABI's
# sub-surface table reaches. tools/abi_tsan.py runs the tests labelled
# c_abi or tsan against a tsan test cache (gui_forms' tools/abi_tsan.py
# builds and packs it); the c_abi conformance kit
# already covers the ABI's sub-surface part (gf_conformance_subsurfaces.c).
set_property(TEST
    gui_forms_sub_surface_tests
    gui_forms_sub_surface_full_range_tests
    gui_forms_live_surface_tests
    gui_forms_live_surface_pacer_tests
    gui_forms_live_surface_idle_wake_tests
    gui_forms_threading_tests
    gui_forms_delegate_event_tests
    gui_forms_owned_event_tests
    gui_forms_event_payload_lifetime_tests
    gui_forms_mouse_event_order_tests
    gui_forms_timer_tests
    gui_forms_dispatcher_tests
    APPEND PROPERTY LABELS tsan)

add_executable(gui_forms_tooltip_tests tests/tooltip_tests.cpp)
target_link_libraries(gui_forms_tooltip_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_tooltip_tests COMMAND gui_forms_tooltip_tests)

add_executable(gui_forms_cut_off_text_tests tests/cut_off_text_tests.cpp)
target_link_libraries(gui_forms_cut_off_text_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_cut_off_text_tests COMMAND gui_forms_cut_off_text_tests)

add_executable(gui_forms_binding_tests tests/binding_tests.cpp)
target_link_libraries(gui_forms_binding_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_binding_tests COMMAND gui_forms_binding_tests)
add_executable(gui_forms_binding_provider_tests tests/binding_provider_tests.cpp)
target_link_libraries(gui_forms_binding_provider_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_binding_provider_tests COMMAND gui_forms_binding_provider_tests)
add_executable(gui_forms_number_format_tests tests/number_format_tests.cpp)
target_link_libraries(gui_forms_number_format_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_number_format_tests COMMAND gui_forms_number_format_tests)

add_executable(gui_forms_validation_tests tests/validation_tests.cpp)
target_link_libraries(gui_forms_validation_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_validation_tests COMMAND gui_forms_validation_tests)

add_executable(gui_forms_guidance_provider_tests
    tests/guidance_provider_tests.cpp)
target_link_libraries(gui_forms_guidance_provider_tests PRIVATE
    gui_forms_controls)
add_test(NAME gui_forms_guidance_provider_tests
         COMMAND gui_forms_guidance_provider_tests)

add_executable(gui_forms_stock_icons_tests tests/stock_icons_tests.cpp)
target_link_libraries(gui_forms_stock_icons_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_stock_icons_tests COMMAND gui_forms_stock_icons_tests)

# VectorDrawing: SVG files through stx_svg, its three emitters.
add_executable(gui_forms_vector_drawing_tests tests/vector_drawing_tests.cpp)
target_link_libraries(gui_forms_vector_drawing_tests PRIVATE gui_forms_controls)
# Where stx_svg's target is visible here, the test writes a pack with it,
# as the build's pack tool does.
if(TARGET stx_svg::stx_svg)
    target_link_libraries(gui_forms_vector_drawing_tests PRIVATE stx_svg::stx_svg)
    target_compile_definitions(gui_forms_vector_drawing_tests PRIVATE GUI_FORMS_TESTS_STX_SVG=1)
endif()
add_test(NAME gui_forms_vector_drawing_tests COMMAND gui_forms_vector_drawing_tests)

# GUI.Forms SvgItem over a VectorDocument: retained (an edit beside the item
# repaints nothing), its natural size the item's own box.
add_executable(gui_forms_svg_item_tests tests/svg_item_tests.cpp)
target_link_libraries(gui_forms_svg_item_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_svg_item_tests COMMAND gui_forms_svg_item_tests)

# VectorDrawing's text input: the same read with no host fonts, with the
# embedded pack's set held and with the font directory's set held.
add_executable(gui_forms_vector_text_determinism_tests tests/vector_text_determinism_tests.cpp
    $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
target_link_libraries(gui_forms_vector_text_determinism_tests PRIVATE gui_forms_controls)
gui_forms_test_paths(gui_forms_vector_text_determinism_tests GUI_FORMS_SOURCE
    GUI_FORMS_TEST_FONT_DIRECTORY assets/fonts)
add_test(NAME gui_forms_vector_text_determinism_tests COMMAND gui_forms_vector_text_determinism_tests)

# A theme's linked SVG files: images and recolourable stock icons.
add_executable(gui_forms_theme_svg_resources_tests tests/theme_svg_resources_tests.cpp)
target_link_libraries(gui_forms_theme_svg_resources_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_theme_svg_resources_tests COMMAND gui_forms_theme_svg_resources_tests)

# The stx_svg proof over a W3C suite subset (tests/svg_proof/): built
# always; run as a test when GUI_FORMS_SVG_PROOF_SUITE names the suite's
# svg/ folder; compared with LunaSVG (pixels and speed) when
# GUI_FORMS_SVG_PROOF_LUNASVG is on and a lunasvg package is found.
set(GUI_FORMS_SVG_PROOF_SUITE "" CACHE PATH "The W3C SVG test suite's svg/ folder, for gui_forms_svg_proof")
option(GUI_FORMS_SVG_PROOF_LUNASVG "Compare gui_forms_svg_proof with LunaSVG" OFF)
add_executable(gui_forms_svg_proof tests/svg_proof/svg_proof.cpp)
target_link_libraries(gui_forms_svg_proof PRIVATE gui_forms_controls)
if(GUI_FORMS_SVG_PROOF_LUNASVG)
    find_package(lunasvg CONFIG REQUIRED)
    target_link_libraries(gui_forms_svg_proof PRIVATE lunasvg::lunasvg)
    target_compile_definitions(gui_forms_svg_proof PRIVATE GUI_FORMS_SVG_PROOF_LUNASVG=1)
endif()
if(GUI_FORMS_SVG_PROOF_SUITE)
    add_test(NAME gui_forms_svg_proof
        COMMAND gui_forms_svg_proof --suite ${GUI_FORMS_SVG_PROOF_SUITE}
            --list ${CMAKE_CURRENT_SOURCE_DIR}/tests/svg_proof/w3c_tiny12_subset.txt)
    # The text cases, outlined on both sides with one bundled face.
    add_test(NAME gui_forms_svg_proof_text
        COMMAND gui_forms_svg_proof --suite ${GUI_FORMS_SVG_PROOF_SUITE}
            --list ${CMAKE_CURRENT_SOURCE_DIR}/tests/svg_proof/w3c_tiny12_text.txt
            --font ${GUI_FORMS_SOURCE_DIR}/assets/fonts/Carlito-Regular.ttf)
endif()
# SVG Tiny 1.2's own suite, for textArea (tests/svg_proof/w3c_tiny12_text_area.txt).
set(GUI_FORMS_SVG_PROOF_TINY12_SUITE "" CACHE PATH "The W3C SVG Tiny 1.2 test suite's svg/ folder, for gui_forms_svg_proof")
if(GUI_FORMS_SVG_PROOF_TINY12_SUITE)
    add_test(NAME gui_forms_svg_proof_text_area
        COMMAND gui_forms_svg_proof --suite ${GUI_FORMS_SVG_PROOF_TINY12_SUITE}
            --list ${CMAKE_CURRENT_SOURCE_DIR}/tests/svg_proof/w3c_tiny12_text_area.txt
            --font ${GUI_FORMS_SOURCE_DIR}/assets/fonts/Carlito-Regular.ttf)
endif()
add_executable(gui_forms_control_locale_tests tests/control_locale_tests.cpp)
target_link_libraries(gui_forms_control_locale_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_control_locale_tests COMMAND gui_forms_control_locale_tests)

add_executable(gui_forms_date_time_picker_tests
    tests/date_time_picker_tests.cpp
)
target_link_libraries(gui_forms_date_time_picker_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_date_time_picker_tests
         COMMAND gui_forms_date_time_picker_tests)

add_executable(gui_forms_png_registry_tests tests/png_registry_tests.cpp)
target_link_libraries(gui_forms_png_registry_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_png_registry_tests COMMAND gui_forms_png_registry_tests)

add_executable(gui_forms_headless_trace_tests
    tests/headless_trace_tests.cpp
    tests/support/headless_trace.cpp
)
target_include_directories(gui_forms_headless_trace_tests PRIVATE tests)
target_link_libraries(gui_forms_headless_trace_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_headless_trace_tests COMMAND gui_forms_headless_trace_tests)

# The normative trace (release-1.0 condition 2; tests/support/
# normative_trace.hpp): the headless reference, replayed and written to
# normative/ in the build tree for the host drivers' comparison
# (tools/normative_trace.py compare).
add_executable(gui_forms_normative_trace_tests
    tests/normative_trace_tests.cpp
    tests/support/normative_trace.cpp
)
target_include_directories(gui_forms_normative_trace_tests PRIVATE tests)
target_link_libraries(gui_forms_normative_trace_tests PRIVATE gui_forms_core)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/normative)
add_test(NAME gui_forms_normative_trace_tests
         COMMAND gui_forms_normative_trace_tests --write ${CMAKE_CURRENT_BINARY_DIR}/normative)
set_tests_properties(gui_forms_normative_trace_tests PROPERTIES
    FIXTURES_SETUP gui_forms_normative_reference LABELS "normative_trace")

add_executable(gui_forms_host_protocol_tests tests/host_protocol_tests.cpp)
target_link_libraries(gui_forms_host_protocol_tests PRIVATE
    gui_forms_host_headless
)
add_test(NAME gui_forms_host_protocol_tests COMMAND gui_forms_host_protocol_tests)
add_executable(gui_forms_window_teardown_tests tests/window_teardown_tests.cpp)
target_link_libraries(gui_forms_window_teardown_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_window_teardown_tests COMMAND gui_forms_window_teardown_tests)
add_executable(gui_forms_runtime_windows_tests tests/runtime_windows_tests.cpp)
target_link_libraries(gui_forms_runtime_windows_tests PRIVATE gui_forms_host_headless)
add_test(NAME gui_forms_runtime_windows_tests COMMAND gui_forms_runtime_windows_tests)
add_executable(gui_forms_compositor_backdrop_tests tests/compositor_backdrop_tests.cpp)
target_link_libraries(gui_forms_compositor_backdrop_tests PRIVATE gui_forms_host_headless)
add_test(NAME gui_forms_compositor_backdrop_tests COMMAND gui_forms_compositor_backdrop_tests)
add_executable(gui_forms_relative_pointer_tests tests/relative_pointer_tests.cpp)
target_link_libraries(gui_forms_relative_pointer_tests PRIVATE gui_forms_host_headless)
add_test(NAME gui_forms_relative_pointer_tests COMMAND gui_forms_relative_pointer_tests)
# The relative pointer example (examples/relative_pointer), driven headless.
add_executable(gui_forms_relative_pointer_example_tests tests/relative_pointer_example_tests.cpp
    ${GUI_FORMS_SOURCE_DIR}/examples/relative_pointer/orbit_toy.cpp)
target_include_directories(gui_forms_relative_pointer_example_tests PRIVATE
    ${GUI_FORMS_SOURCE_DIR}/examples/relative_pointer)
target_link_libraries(gui_forms_relative_pointer_example_tests PRIVATE gui_forms_host_headless)
add_test(NAME gui_forms_relative_pointer_example_tests COMMAND gui_forms_relative_pointer_example_tests)
# The custom-control example (examples/link_page, docs/user/custom-controls.md),
# driven headless: pointer motion, hover, click, scroll and resize over a long
# page lay out and flow no more than they must.
add_executable(gui_forms_link_page_example_tests tests/link_page_example_tests.cpp
    ${GUI_FORMS_SOURCE_DIR}/examples/link_page/link_page.cpp
    ${GUI_FORMS_SOURCE_DIR}/examples/link_page/sample_document.cpp)
target_include_directories(gui_forms_link_page_example_tests PRIVATE
    ${GUI_FORMS_SOURCE_DIR}/examples/link_page)
target_link_libraries(gui_forms_link_page_example_tests PRIVATE gui_forms_controls)
add_test(NAME gui_forms_link_page_example_tests COMMAND gui_forms_link_page_example_tests)
add_executable(gui_forms_floating_windows_tests tests/floating_windows_tests.cpp)
target_link_libraries(gui_forms_floating_windows_tests PRIVATE gui_forms_host_headless)
add_test(NAME gui_forms_floating_windows_tests COMMAND gui_forms_floating_windows_tests)
# Stage VA, phase VA1: the visible-area guarantee: placement, overflow
# records and diagnostics, safe insets and the hosts' window-size clamp.
add_executable(gui_forms_viewport_fit_tests tests/viewport_fit_tests.cpp)
target_link_libraries(gui_forms_viewport_fit_tests PRIVATE gui_forms_host_headless gui_forms_controls)
add_test(NAME gui_forms_viewport_fit_tests COMMAND gui_forms_viewport_fit_tests)
add_executable(gui_forms_native_popup_tests tests/native_popup_tests.cpp)
target_link_libraries(gui_forms_native_popup_tests PRIVATE gui_forms_host_headless gui_forms_controls)
add_test(NAME gui_forms_native_popup_tests COMMAND gui_forms_native_popup_tests)
add_executable(gui_forms_splash_window_tests tests/splash_window_tests.cpp)
target_link_libraries(gui_forms_splash_window_tests PRIVATE gui_forms_host_headless gui_forms_controls)
add_test(NAME gui_forms_splash_window_tests COMMAND gui_forms_splash_window_tests)
add_executable(gui_forms_menu_popup_tests tests/menu_popup_tests.cpp)
target_link_libraries(gui_forms_menu_popup_tests PRIVATE gui_forms_host_headless gui_forms_controls)
add_test(NAME gui_forms_menu_popup_tests COMMAND gui_forms_menu_popup_tests)
add_executable(gui_forms_shared_resources_tests tests/shared_resources_tests.cpp)
target_link_libraries(gui_forms_shared_resources_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_shared_resources_tests COMMAND gui_forms_shared_resources_tests)
add_executable(gui_forms_image_atlas_tests tests/image_atlas_tests.cpp)
target_link_libraries(gui_forms_image_atlas_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_image_atlas_tests COMMAND gui_forms_image_atlas_tests)
add_executable(gui_forms_allocation_statistics_tests tests/allocation_statistics_tests.cpp)
target_link_libraries(gui_forms_allocation_statistics_tests PRIVATE gui_forms_core)
add_test(NAME gui_forms_allocation_statistics_tests COMMAND gui_forms_allocation_statistics_tests)
# GUI.Forms' own code on STXlib's allocator, the program's own allocations
# its own (gui_forms include/gui_forms/allocation/library_memory).
add_executable(gui_forms_library_allocation_tests tests/library_allocation_tests.cpp)
target_link_libraries(gui_forms_library_allocation_tests PRIVATE gui_forms_controls stxlib::boundary)
add_test(NAME gui_forms_library_allocation_tests COMMAND gui_forms_library_allocation_tests)
# The teardown reserve: refusals after the module's teardown began, and the
# fail-fast record when the reserve cannot hold one (a forked child).
add_executable(gui_forms_library_teardown_tests tests/library_teardown_tests.cpp)
target_link_libraries(gui_forms_library_teardown_tests PRIVATE gui_forms_memory stxlib::boundary)
add_test(NAME gui_forms_library_teardown_tests COMMAND gui_forms_library_teardown_tests)
# The opt-in whole-program allocator, compiled in as
# gui_forms_use_library_allocator does.
add_executable(gui_forms_program_allocator_opt_in_tests tests/program_allocator_opt_in_tests.cpp
    ${GUI_FORMS_SOURCE_DIR}/src/runtime/program_allocator/program_allocator_replacement.cpp)
# The replacement uses the teardown reserve of gui_forms_memory, which
# gui_forms_use_library_allocator links; nothing of the engine.
target_link_libraries(gui_forms_program_allocator_opt_in_tests PRIVATE gui_forms_memory stxlib::boundary stxlib::state)
target_compile_features(gui_forms_program_allocator_opt_in_tests PRIVATE cxx_std_20)
add_test(NAME gui_forms_program_allocator_opt_in_tests COMMAND gui_forms_program_allocator_opt_in_tests)
add_executable(gui_forms_dock_floating_tests tests/dock_floating_tests.cpp)
target_link_libraries(gui_forms_dock_floating_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_dock_floating_tests COMMAND gui_forms_dock_floating_tests)
add_executable(gui_forms_workspace_transaction_tests tests/workspace_transaction_tests.cpp)
target_link_libraries(gui_forms_workspace_transaction_tests PRIVATE gui_forms_controls gui_forms_host_headless)
add_test(NAME gui_forms_workspace_transaction_tests COMMAND gui_forms_workspace_transaction_tests)
# The portable core and headless host carry nothing of AppKit, and the
# headless program links no platform or render library
# (tools/check_host_boundaries.py: both nm runs at once, read in one block;
# it was a cmake -P script that took 38.9 s and then timed out on Windows).
find_package(Python3 COMPONENTS Interpreter REQUIRED)
add_test(
    NAME gui_forms_host_boundary_audit
    COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_host_boundaries.py
        --target-system ${CMAKE_SYSTEM_NAME}
        --nm=${CMAKE_NM}
        --objdump=${CMAKE_OBJDUMP}
        --core-library $<TARGET_FILE:gui_forms_core>
        --headless-library $<TARGET_FILE:gui_forms_host_headless>
        --headless-test-binary $<TARGET_FILE:gui_forms_host_protocol_tests>
        --portable-source-directory ${GUI_FORMS_SOURCE_DIR}/src
        --public-include-directory ${GUI_FORMS_SOURCE_DIR}/include
)


# The semantic half of the Windows MSAA and UI Automation Gallery
# clients' checks (registry coverage, identities, and one default
# action per control type and role by each client's rules), headless.
if(TARGET gui_forms_gallery_controls)
    add_executable(gui_forms_semantic_gallery_tests tests/semantic_gallery_tests.cpp)
    target_link_libraries(gui_forms_semantic_gallery_tests PRIVATE gui_forms_gallery_controls gui_forms_gallery_graphics)
    add_test(NAME gui_forms_semantic_gallery_tests COMMAND gui_forms_semantic_gallery_tests)
    # Names, label in name, target size, keyboard reach and reflow at text
    # scale 2 over every walked Gallery page (accessibility study F1, F13, F14,
    # F15, F19).
    add_executable(gui_forms_accessibility_gallery_lint_tests tests/accessibility_gallery_lint_tests.cpp)
    target_link_libraries(gui_forms_accessibility_gallery_lint_tests PRIVATE
        gui_forms_gallery_controls gui_forms_gallery_graphics)
    add_test(NAME gui_forms_accessibility_gallery_lint_tests COMMAND gui_forms_accessibility_gallery_lint_tests)
endif()

if(TARGET gui_forms_gallery_controls)
add_executable(gui_forms_gallery_interaction_tests
    tests/gallery_interaction_tests.cpp
    )
    target_link_libraries(gui_forms_gallery_interaction_tests PRIVATE
        gui_forms_gallery_controls
    )
    # The partial-paint check's rasters (tests/support/partial_paint_check.hpp).
    if(TARGET gui_forms_skia)
        target_link_libraries(gui_forms_gallery_interaction_tests PRIVATE gui_forms_skia)
        target_compile_definitions(gui_forms_gallery_interaction_tests PRIVATE GUI_FORMS_PARTIAL_PAINT_RASTER=1)
    endif()
add_test(NAME gui_forms_gallery_interaction_tests
         COMMAND gui_forms_gallery_interaction_tests)
gui_forms_foreground_test(gui_forms_gallery_interaction_tests)

    add_executable(gui_forms_gallery_pages_tests
        tests/gallery_pages/main.cpp
        tests/gallery_pages/catalog_tests.cpp
        tests/gallery_pages/shell_tests.cpp
        tests/gallery_pages/scroll_extent_tests.cpp
        tests/gallery_pages/flow_pages_tests.cpp
        tests/gallery_pages/display_trace_tests.cpp
        tests/gallery_pages/ranges-and-progress_tests.cpp
        tests/gallery_pages/containers-and-focus_tests.cpp
        tests/gallery_pages/animation-laboratory_tests.cpp
        tests/gallery_pages/text-and-input_tests.cpp
        tests/gallery_pages/collections-and-overlays_tests.cpp
        tests/gallery_pages/values-and-spinners_tests.cpp
        tests/gallery_pages/images-and-drawing_tests.cpp
        tests/gallery_pages/tabs-and-pages_tests.cpp
        tests/gallery_pages/checked-collections_tests.cpp
        tests/gallery_pages/timing-and-tooltips_tests.cpp
        tests/gallery_pages/dates-and-calendar_tests.cpp
        tests/gallery_pages/dialogs-and-host-services_tests.cpp
        tests/gallery_pages/states-and-diagnostics_tests.cpp
        tests/gallery_pages/dock-and-anchor_tests.cpp
        tests/gallery_pages/docking-workspace_tests.cpp
        tests/gallery_pages/docking-panels_tests.cpp
        tests/gallery_pages/retained-layout-panels_tests.cpp
        tests/gallery_pages/css-layout-panels_tests.cpp
        tests/gallery_pages/control-spectrum_tests.cpp
        tests/gallery_pages/commands-and-menus_tests.cpp
        tests/gallery_pages/tree-and-object-views_tests.cpp
        tests/gallery_pages/choices-and-sections_tests.cpp
        tests/gallery_pages/value-editors_tests.cpp
        tests/gallery_pages/responsive-layouts_tests.cpp
        tests/gallery_pages/anchored-overlays_tests.cpp
        tests/gallery_pages/live-surfaces_tests.cpp
        tests/gallery_pages/graphics_exhibits_tests.cpp
        tests/gallery_pages/typography-and-inspection_tests.cpp
        tests/gallery_pages/semantic-feedback_tests.cpp
        tests/gallery_pages/notices-and-badges_tests.cpp
        tests/gallery_pages/input-and-rules_tests.cpp
        tests/gallery_pages/theme-settings_tests.cpp
        tests/gallery_pages/spinners-and-rings_tests.cpp
        tests/gallery_pages/instrument_tests.cpp
        tests/gallery_pages/instruments_tests.cpp
        tests/gallery_pages/guided-tasks_tests.cpp
        tests/gallery_pages/help-book_tests.cpp
        tests/gallery_pages/industrial-surfaces_tests.cpp
        tests/gallery_pages/node-graphs_tests.cpp
        tests/gallery_pages/composite-controls_tests.cpp
        tests/gallery_pages/page-source_tests.cpp
        tests/gallery_pages/raster_reuse_tests.cpp
        tests/gallery_pages/lcd-panes_tests.cpp
        tests/gallery_pages/anatomy_coverage_tests.cpp
        tests/gallery_pages/schema_export_tests.cpp
    )
    # The theme switch test compiles the Gallery's embedded theme package
    # (gui_forms_add_theme writes its header there: in the gui_forms tree the
    # cache was packed from, which carries it).
    target_include_directories(gui_forms_gallery_pages_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${GUI_FORMS_BINARY_DIR}/gui_forms_themes
    )
    target_link_libraries(gui_forms_gallery_pages_tests PRIVATE
        gui_forms_gallery_controls gui_forms_gallery_graphics
        gui_forms_host_headless
    )
    # The bridge composites the schema export carries
    # (tests/support/bridge_composites.hpp).
    gui_forms_test_paths(gui_forms_gallery_pages_tests GUI_FORMS_SOURCE
        GUI_FORMS_BRIDGE_CONTROLS_DIR demo/bridge/controls)
    # The M0 measurement on the real Gallery (tools/gallery_dirty_lab.cpp);
    # a measurement program, not a test.
    add_executable(gui_forms_gallery_dirty_lab tools/gallery_dirty_lab.cpp)
    target_include_directories(gui_forms_gallery_dirty_lab PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(gui_forms_gallery_dirty_lab PRIVATE gui_forms_gallery_controls gui_forms_gallery_graphics gui_forms_host_headless)
    # Five parts, one process each (tests/gallery_pages/main.cpp,
    # page_test_parts), so each stays inside the one-minute test budget: the
    # whole suite ran 45 to over 60 s on macOS.
    foreach(gui_forms_gallery_pages_part RANGE 1 5)
        add_test(NAME gui_forms_gallery_pages_tests_part_${gui_forms_gallery_pages_part}
                 COMMAND gui_forms_gallery_pages_tests --part ${gui_forms_gallery_pages_part})
        # The fourth part compares its control-schema export with the
        # committed manifest (stage T1).
        set_tests_properties(gui_forms_gallery_pages_tests_part_${gui_forms_gallery_pages_part} PROPERTIES
            ENVIRONMENT "GUI_FORMS_CONTROL_SCHEMA=${GUI_FORMS_SOURCE_DIR}/manifests/control-schema.json")
    endforeach()
    # Every Gallery page's display trace and the theme round trip (the
    # call-order tables are retired; pixels are the equivalence). A process of its own, so that no
    # other test makes a control first (see display_trace_tests.cpp).
    add_test(NAME gui_forms_gallery_display_trace_tests
             COMMAND gui_forms_gallery_pages_tests --display-trace)
    # The policy script takes one comma-separated argument; a CMake list
    # would be split into separate COMMAND arguments.
    set(gui_forms_gallery_policy_files
        ${GUI_FORMS_SOURCE_DIR}/src/controls/gallery_pages.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/controls/gallery_pages.hpp
        ${GUI_FORMS_SOURCE_DIR}/src/controls/gallery/pages/page_context.hpp
        ${GUI_FORMS_SOURCE_DIR}/src/controls/gallery/pages/pages.hpp
        ${GUI_FORMS_SOURCE_DIR}/src/controls/gallery/programs/controls_fixtures.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/controls/gallery/programs/controls_program.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/controls/gallery/programs/graphics_program.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/controls/gallery/programs/theme_strip.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/controls/gallery/raster_reuse.cpp
    )
    foreach(gui_forms_gallery_page_source IN LISTS gui_forms_gallery_controls_page_sources
                                                   gui_forms_gallery_graphics_page_sources)
        list(APPEND gui_forms_gallery_policy_files
            ${GUI_FORMS_SOURCE_DIR}/${gui_forms_gallery_page_source})
    endforeach()
    string(REPLACE ";" "," gui_forms_gallery_policy_file_list
        "${gui_forms_gallery_policy_files}")
    add_test(
        NAME gui_forms_gallery_pages_public_control_policy
        COMMAND ${CMAKE_COMMAND}
            -DGALLERY_PAGE_FILES=${gui_forms_gallery_policy_file_list}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_gallery_pages_public_controls.cmake
    )
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_EXECUTABLE)
        add_test(
            NAME gui_forms_gallery_catalog_current
            COMMAND ${Python3_EXECUTABLE} ${GUI_FORMS_SOURCE_DIR}/tools/control_registry.py emit-cpp --check
        )
    endif()

endif()

if(TARGET gui_forms_host_macos)
    add_executable(gui_forms_macos_clipboard_image_tests tests/macos_clipboard_image_tests.mm)
target_compile_options(gui_forms_macos_clipboard_image_tests PRIVATE -fobjc-arc)
target_link_libraries(gui_forms_macos_clipboard_image_tests PRIVATE gui_forms_host_macos)
add_test(NAME gui_forms_macos_clipboard_image_tests COMMAND gui_forms_macos_clipboard_image_tests)

# The release a drag to other programs gives back to its window when the
# dragging session ends. Not built in a high-integrity configuration.
if(NOT GUI_FORMS_HIGH_INTEGRITY)
    add_executable(gui_forms_macos_drag_release_tests tests/macos_drag_release_tests.mm)
    target_compile_options(gui_forms_macos_drag_release_tests PRIVATE -fobjc-arc)
    target_link_libraries(gui_forms_macos_drag_release_tests PRIVATE gui_forms_host_macos)
    add_test(NAME gui_forms_macos_drag_release_tests COMMAND gui_forms_macos_drag_release_tests)
endif()

# The application menu names the running program, not the Gallery.
add_executable(gui_forms_macos_application_menu_tests tests/macos_application_menu_tests.mm)
target_compile_options(gui_forms_macos_application_menu_tests PRIVATE -fobjc-arc)
target_link_libraries(gui_forms_macos_application_menu_tests PRIVATE gui_forms_host_macos)
target_include_directories(gui_forms_macos_application_menu_tests PRIVATE
    ${GUI_FORMS_SOURCE_DIR}/src/surface/macos/application)
add_test(NAME gui_forms_macos_application_menu_tests COMMAND gui_forms_macos_application_menu_tests)

    # Stage T5, C3's measurement: what the window server composes from a
    # non-opaque window and a behind-window effect view, AppKit only.
    # An application bundle launched through LaunchServices, so that its
    # windows are active as a real application's are; the script prints
    # its JSON lines (kept in CI's LastTest.log evidence) and fails when
    # a material case was read in an inactive window. Serial: it reads
    # the screen.
    add_executable(gui_forms_macos_compositor_probe MACOSX_BUNDLE tests/macos_compositor_probe.mm)
    target_compile_options(gui_forms_macos_compositor_probe PRIVATE -fobjc-arc)
    target_link_libraries(gui_forms_macos_compositor_probe PRIVATE
        "-framework AppKit" "-framework ApplicationServices")
    set_target_properties(gui_forms_macos_compositor_probe PROPERTIES
        MACOSX_BUNDLE_BUNDLE_NAME "T5 Compositor Probe"
        MACOSX_BUNDLE_GUI_IDENTIFIER "local.guiforms.t5-compositor-probe"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "0.3"
        MACOSX_BUNDLE_BUNDLE_VERSION "1")
    add_test(NAME gui_forms_macos_compositor_probe
        COMMAND /bin/sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/support/run_macos_probe_bundle.sh
            $<TARGET_BUNDLE_DIR:gui_forms_macos_compositor_probe>
            ${CMAKE_CURRENT_BINARY_DIR}/macos_compositor_probe.jsonl)
    set_tests_properties(gui_forms_macos_compositor_probe PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)

    add_executable(gui_forms_macos_exposure_tests tests/macos_exposure_tests.mm)
    target_compile_options(gui_forms_macos_exposure_tests PRIVATE -fobjc-arc)
    target_link_libraries(gui_forms_macos_exposure_tests PRIVATE gui_forms_host_macos)
    add_test(NAME gui_forms_macos_exposure_tests COMMAND gui_forms_macos_exposure_tests)

    # The first-frame show gate (first_frame_show.hpp): the first frame is
    # presented off screen and the window shown with it.
    add_executable(gui_forms_macos_first_frame_show_tests tests/macos_first_frame_show_tests.mm)
    target_compile_options(gui_forms_macos_first_frame_show_tests PRIVATE -fobjc-arc)
    target_link_libraries(gui_forms_macos_first_frame_show_tests PRIVATE gui_forms_host_macos)
    add_test(NAME gui_forms_macos_first_frame_show_tests COMMAND gui_forms_macos_first_frame_show_tests)
    set_tests_properties(gui_forms_macos_first_frame_show_tests PROPERTIES TIMEOUT 30)

    # Audit P13: a PDF recording of the view outlives the raster's frame.
    add_executable(gui_forms_macos_recorded_draw_tests tests/macos_recorded_draw_tests.mm)
    target_compile_options(gui_forms_macos_recorded_draw_tests PRIVATE -fobjc-arc)
    target_link_libraries(gui_forms_macos_recorded_draw_tests PRIVATE gui_forms_host_macos)
    add_test(NAME gui_forms_macos_recorded_draw_tests COMMAND gui_forms_macos_recorded_draw_tests)
    set_tests_properties(gui_forms_macos_recorded_draw_tests PROPERTIES TIMEOUT 60)

    # Stage DP gate on macOS (notes:results/2026-10-25-dp-gate-macos).
    add_executable(gui_forms_macos_damage_rectangles_tests tests/macos_damage_rectangles_tests.mm)
    target_compile_options(gui_forms_macos_damage_rectangles_tests PRIVATE -fobjc-arc)
    target_link_libraries(gui_forms_macos_damage_rectangles_tests PRIVATE gui_forms_host_macos)
    add_test(NAME gui_forms_macos_damage_rectangles_tests COMMAND gui_forms_macos_damage_rectangles_tests)
    # Serial: it hides, reveals and captures its window from the screen, which
    # another test's window would cover.
    set_tests_properties(gui_forms_macos_damage_rectangles_tests PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)

    add_executable(gui_forms_macos_scroll_phase_tests tests/macos_scroll_phase_tests.mm)
    target_compile_options(gui_forms_macos_scroll_phase_tests PRIVATE -fobjc-arc)
    target_link_libraries(gui_forms_macos_scroll_phase_tests PRIVATE gui_forms_host_macos)
    add_test(NAME gui_forms_macos_scroll_phase_tests COMMAND gui_forms_macos_scroll_phase_tests)
    set_tests_properties(gui_forms_macos_scroll_phase_tests PROPERTIES TIMEOUT 15 LABELS "mac_conditions")

    add_executable(gui_forms_macos_display_link_tests tests/macos_display_link_tests.mm)
    target_compile_options(gui_forms_macos_display_link_tests PRIVATE -fobjc-arc)
    target_link_libraries(gui_forms_macos_display_link_tests PRIVATE gui_forms_host_macos gui_forms_controls)
    add_test(NAME gui_forms_macos_display_link_tests COMMAND gui_forms_macos_display_link_tests)
    add_test(NAME gui_forms_macos_display_link_overlay_tests COMMAND gui_forms_macos_display_link_tests --overlay)
    # Serial: another test's window covering or uncovering this one makes the
    # idle phase present again (an occlusion change), and the probe then sees
    # ticks it did not cause.
    set_tests_properties(gui_forms_macos_display_link_tests gui_forms_macos_display_link_overlay_tests PROPERTIES
        TIMEOUT 45 RUN_SERIAL TRUE)

    add_executable(gui_forms_macos_text_input_caret_tests tests/macos_text_input_caret_tests.mm)
    target_compile_options(gui_forms_macos_text_input_caret_tests PRIVATE -fobjc-arc)
    target_link_libraries(gui_forms_macos_text_input_caret_tests PRIVATE gui_forms_host_macos gui_forms_controls)
    add_test(NAME gui_forms_macos_text_input_caret_tests COMMAND gui_forms_macos_text_input_caret_tests)
    set_tests_properties(gui_forms_macos_text_input_caret_tests PROPERTIES TIMEOUT 15)

    add_executable(gui_forms_macos_text_composition_tests tests/macos_text_composition_tests.mm)
    target_compile_options(gui_forms_macos_text_composition_tests PRIVATE -fobjc-arc)
    target_link_libraries(gui_forms_macos_text_composition_tests PRIVATE gui_forms_host_macos gui_forms_controls)
    add_test(NAME gui_forms_macos_text_composition_tests COMMAND gui_forms_macos_text_composition_tests)
    set_tests_properties(gui_forms_macos_text_composition_tests PROPERTIES TIMEOUT 15)

    add_executable(gui_forms_macos_idle_visibility_tests tests/macos_idle_visibility_tests.mm)
    target_compile_options(gui_forms_macos_idle_visibility_tests PRIVATE -fobjc-arc)
    target_link_libraries(gui_forms_macos_idle_visibility_tests PRIVATE
        gui_forms_host_macos gui_forms_controls)
    add_test(NAME gui_forms_macos_idle_visibility_tests COMMAND gui_forms_macos_idle_visibility_tests)
    # The fixture waits on the window server's occlusion reports without a
    # limit of its own (about 4 s on an idle machine); this is the hang guard,
    # inside the one-minute test budget.
    set_tests_properties(gui_forms_macos_idle_visibility_tests PROPERTIES TIMEOUT 60)

add_executable(gui_forms_macos_host_close_tests tests/macos_host_close_tests.mm)
    target_compile_options(gui_forms_macos_host_close_tests PRIVATE -fobjc-arc)
    target_link_libraries(gui_forms_macos_host_close_tests PRIVATE
        gui_forms_host_macos
    )
    add_test(NAME gui_forms_macos_host_close_tests
             COMMAND gui_forms_macos_host_close_tests)

    add_executable(gui_forms_macos_message_dialog_key_tests MACOSX_BUNDLE
        tests/macos_message_dialog_key_tests.mm)
    target_compile_options(gui_forms_macos_message_dialog_key_tests PRIVATE -fobjc-arc)
    target_link_libraries(gui_forms_macos_message_dialog_key_tests PRIVATE
        gui_forms_host_macos)
    # Launched through LaunchServices so the alert can become the key
    # window; see cmake/run_macos_activated_test.cmake.
    add_test(NAME gui_forms_macos_message_dialog_key_tests
             COMMAND ${CMAKE_COMMAND}
                 -DBUNDLE=$<TARGET_BUNDLE_DIR:gui_forms_macos_message_dialog_key_tests>
                 -DOUTPUT_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/run_macos_activated_test.cmake)
    # Serial: each case needs its alert to be the key window, which another
    # test's window activating at the same time takes away.
    set_tests_properties(gui_forms_macos_message_dialog_key_tests PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)

    # Round 3: the take-back dialog over a native alert the program runs
    # while a model holds control.
    add_executable(gui_forms_macos_take_back_alert_tests MACOSX_BUNDLE
        tests/macos_take_back_alert_tests.mm)
    target_compile_options(gui_forms_macos_take_back_alert_tests PRIVATE -fobjc-arc)
    target_link_libraries(gui_forms_macos_take_back_alert_tests PRIVATE
        gui_forms_host_macos)
    add_test(NAME gui_forms_macos_take_back_alert_tests
             COMMAND ${CMAKE_COMMAND}
                 -DBUNDLE=$<TARGET_BUNDLE_DIR:gui_forms_macos_take_back_alert_tests>
                 -DOUTPUT_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/run_macos_activated_test.cmake)
    set_tests_properties(gui_forms_macos_take_back_alert_tests PROPERTIES
        TIMEOUT 60 RUN_SERIAL TRUE)

    # Stage A: the NSAccessibility tree of every stock control, read in
    # process (no Accessibility permission needed).
    add_executable(gui_forms_macos_accessibility_tests MACOSX_BUNDLE
        tests/macos_accessibility_tests.mm
        tests/support/accessibility_actions.cpp
        tests/support/macos_accessibility_contract.cpp
        tests/support/stock_control_fixture.cpp)
    target_compile_options(gui_forms_macos_accessibility_tests PRIVATE -fobjc-arc)
    target_include_directories(gui_forms_macos_accessibility_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_link_libraries(gui_forms_macos_accessibility_tests PRIVATE
        gui_forms_host_macos gui_forms_lab gui_forms_demo_controls)
    add_test(NAME gui_forms_macos_accessibility_tests
             COMMAND gui_forms_macos_accessibility_tests)
    set_tests_properties(gui_forms_macos_accessibility_tests PROPERTIES TIMEOUT 60)

    # Stage A: the out-of-process AX client and the app it inspects. The
    # client needs the Accessibility permission; without it it reports
    # unsupported and exits 77, which ctest shows as skipped.
    add_executable(gui_forms_macos_accessibility_fixture_app MACOSX_BUNDLE
        tests/macos_accessibility_fixture_app.mm
        tests/support/stock_control_fixture.cpp)
    target_compile_options(gui_forms_macos_accessibility_fixture_app PRIVATE -fobjc-arc)
    target_include_directories(gui_forms_macos_accessibility_fixture_app PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_link_libraries(gui_forms_macos_accessibility_fixture_app PRIVATE
        gui_forms_host_macos gui_forms_lab gui_forms_demo_controls)
    set_target_properties(gui_forms_macos_accessibility_fixture_app PROPERTIES
        MACOSX_BUNDLE_GUI_IDENTIFIER "local.guiforms.ax-fixture")
    find_library(GUI_FORMS_APPLICATION_SERVICES ApplicationServices REQUIRED)
    add_executable(gui_forms_macos_accessibility_client_tests
        tests/macos_accessibility_client_tests.mm
        tests/support/accessibility_actions.cpp
        tests/support/macos_accessibility_contract.cpp)
    target_compile_options(gui_forms_macos_accessibility_client_tests PRIVATE -fobjc-arc)
    target_include_directories(gui_forms_macos_accessibility_client_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_link_libraries(gui_forms_macos_accessibility_client_tests PRIVATE
        gui_forms_controls ${GUI_FORMS_APPKIT} ${GUI_FORMS_APPLICATION_SERVICES})
    add_dependencies(gui_forms_macos_accessibility_client_tests gui_forms_macos_accessibility_fixture_app)
    # The fixture runs from a copy on the startup volume
    # (tests/support/local_bundle.sh).
    add_test(NAME gui_forms_macos_accessibility_client_tests
             COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/support/run_with_local_bundle.sh
                 $<TARGET_BUNDLE_DIR:gui_forms_macos_accessibility_fixture_app>
                 $<TARGET_FILE:gui_forms_macos_accessibility_client_tests>
                 --app $<TARGET_BUNDLE_DIR:gui_forms_macos_accessibility_fixture_app>
                 --dump ${CMAKE_CURRENT_BINARY_DIR}/accessibility_fixture_semantics.json)
    set_tests_properties(gui_forms_macos_accessibility_client_tests PROPERTIES
        SKIP_RETURN_CODE 77 TIMEOUT 60)
    if(TARGET gui_forms_gallery_controls)
        add_executable(gui_forms_macos_accessibility_gallery_app MACOSX_BUNDLE
            tests/macos_accessibility_fixture_app.mm
            tests/support/stock_control_fixture.cpp
            ${GUI_FORMS_PROGRAM_FONT_NOTICES})
        target_compile_options(gui_forms_macos_accessibility_gallery_app PRIVATE -fobjc-arc)
        target_compile_definitions(gui_forms_macos_accessibility_gallery_app PRIVATE GUI_FORMS_AX_GALLERY=1)
        target_include_directories(gui_forms_macos_accessibility_gallery_app PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/tests)
        target_link_libraries(gui_forms_macos_accessibility_gallery_app PRIVATE
            gui_forms_gallery_controls gui_forms_host_macos)
        set_target_properties(gui_forms_macos_accessibility_gallery_app PROPERTIES
            MACOSX_BUNDLE_GUI_IDENTIFIER "local.guiforms.ax-gallery")
        gui_forms_add_graphics_walk_program(gui_forms_macos_accessibility_graphics_app
            gui_forms_macos_accessibility_gallery_app)
        set_target_properties(gui_forms_macos_accessibility_graphics_app PROPERTIES
            MACOSX_BUNDLE_GUI_IDENTIFIER "local.guiforms.ax-graphics")
        add_dependencies(gui_forms_macos_accessibility_client_tests
            gui_forms_macos_accessibility_gallery_app gui_forms_macos_accessibility_graphics_app)
        add_test(NAME gui_forms_macos_accessibility_client_gallery_tests
                 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/support/run_with_local_bundle.sh
                     $<TARGET_BUNDLE_DIR:gui_forms_macos_accessibility_gallery_app>
                     $<TARGET_FILE:gui_forms_macos_accessibility_client_tests> --gallery
                     --app $<TARGET_BUNDLE_DIR:gui_forms_macos_accessibility_gallery_app>
                     --dump ${CMAKE_CURRENT_BINARY_DIR}/accessibility_gallery_semantics.json)
        add_test(NAME gui_forms_macos_accessibility_client_graphics_tests
                 COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/support/run_with_local_bundle.sh
                     $<TARGET_BUNDLE_DIR:gui_forms_macos_accessibility_graphics_app>
                     $<TARGET_FILE:gui_forms_macos_accessibility_client_tests> --gallery
                     --app $<TARGET_BUNDLE_DIR:gui_forms_macos_accessibility_graphics_app>
                     --dump ${CMAKE_CURRENT_BINARY_DIR}/accessibility_graphics_semantics.json)
        # Gallery-wide: they walk every walked page; `ctest -LE gallery_accessibility` skips it.
        set_property(TEST gui_forms_macos_accessibility_client_gallery_tests
            gui_forms_macos_accessibility_client_graphics_tests APPEND PROPERTY LABELS gallery_accessibility)
        set_tests_properties(gui_forms_macos_accessibility_client_gallery_tests
            gui_forms_macos_accessibility_client_graphics_tests PROPERTIES
            SKIP_RETURN_CODE 77 TIMEOUT 60)
    endif()

    add_executable(gui_forms_macos_multi_window_tests
        tests/macos_multi_window_tests.mm)
    target_compile_options(gui_forms_macos_multi_window_tests PRIVATE -fobjc-arc)
    target_link_libraries(gui_forms_macos_multi_window_tests PRIVATE
        gui_forms_host_macos
        gui_forms_controls)
    add_test(NAME gui_forms_macos_multi_window_tests
             COMMAND gui_forms_macos_multi_window_tests)
    # Bundled like applications, carrying the font licences in
    # Resources/fonts; the faces come from the embedded pack.
    set_source_files_properties(
        ${GUI_FORMS_PROGRAM_FONT_NOTICES}
        PROPERTIES MACOSX_PACKAGE_LOCATION "Resources/fonts")
    foreach(native_fixture IN ITEMS
            gui_forms_macos_clipboard_image_tests
            gui_forms_macos_exposure_tests
            gui_forms_macos_first_frame_show_tests
            gui_forms_macos_damage_rectangles_tests
            gui_forms_macos_idle_visibility_tests
            gui_forms_macos_host_close_tests
            gui_forms_macos_multi_window_tests
            gui_forms_macos_accessibility_tests
            gui_forms_macos_accessibility_fixture_app)
        set_target_properties(${native_fixture} PROPERTIES MACOSX_BUNDLE TRUE)
        target_sources(${native_fixture} PRIVATE
            ${GUI_FORMS_PROGRAM_FONT_NOTICES})
    endforeach()
    if(TARGET gui_forms_prepared_text_impl)
        add_executable(gui_forms_macos_prepared_text_host_tests MACOSX_BUNDLE
            tests/macos_prepared_text_host_tests.mm
            ${GUI_FORMS_PROGRAM_FONT_NOTICES})
        target_compile_options(gui_forms_macos_prepared_text_host_tests PRIVATE -fobjc-arc)
        target_link_libraries(gui_forms_macos_prepared_text_host_tests PRIVATE
            gui_forms_host_macos gui_forms_prepared_text_impl)
        add_test(NAME gui_forms_macos_prepared_text_host_tests
            COMMAND gui_forms_macos_prepared_text_host_tests
                "${GUI_FORMS_SOURCE_DIR}/assets/fonts")
        set_tests_properties(gui_forms_macos_prepared_text_host_tests PROPERTIES TIMEOUT 60)
    endif()
endif()

if(TARGET gui_forms_skia)
    add_executable(gui_forms_live_surface_benchmark EXCLUDE_FROM_ALL ${CMAKE_CURRENT_SOURCE_DIR}/benchmarks/live_surface_benchmark.cpp)
    target_link_libraries(gui_forms_live_surface_benchmark PRIVATE gui_forms_skia)
    # The canvas pan workload (felt pattern, gradient, sheet shadow and live
    # surface, panned in 8-unit steps at scales 1 and 2); run by hand.
    add_executable(gui_forms_canvas_pan_benchmark EXCLUDE_FROM_ALL ${CMAKE_CURRENT_SOURCE_DIR}/benchmarks/canvas_pan_benchmark.cpp)
    target_link_libraries(gui_forms_canvas_pan_benchmark PRIVATE gui_forms_skia)
    # Threaded sub-surfaces measurements M1, M2, M4-M9 for the grid's cell
    # region (stage S7); run by hand, not by ctest.
    add_executable(gui_forms_sub_surface_cells_benchmark EXCLUDE_FROM_ALL ${CMAKE_CURRENT_SOURCE_DIR}/benchmarks/sub_surface_cells_benchmark.cpp)
    target_link_libraries(gui_forms_sub_surface_cells_benchmark PRIVATE gui_forms_controls gui_forms_skia)
    add_executable(gui_forms_opaque_live_surface_raster_tests tests/opaque_live_surface_raster_tests.cpp)
    target_link_libraries(gui_forms_opaque_live_surface_raster_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_opaque_live_surface_raster_tests COMMAND gui_forms_opaque_live_surface_raster_tests)
    add_executable(gui_forms_frame_generate_tests tests/frame_generate_tests.cpp)
    target_link_libraries(gui_forms_frame_generate_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_frame_generate_tests COMMAND gui_forms_frame_generate_tests)
    # Generate from the payloads R1 stage 1 added (radii, patterns, hatches,
    # turned maps), each against the call drawn through the painter.
    add_executable(gui_forms_generate_payload_tests tests/generate_payload_tests.cpp)
    target_link_libraries(gui_forms_generate_payload_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_generate_payload_tests COMMAND gui_forms_generate_payload_tests)
    add_executable(gui_forms_frame_corpus_tests tests/frame_corpus_tests.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_frame_corpus_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIRECTORY assets/fonts)
    target_link_libraries(gui_forms_frame_corpus_tests PRIVATE gui_forms_controls gui_forms_skia stx_skia::stx_skia)
    target_include_directories(gui_forms_frame_corpus_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/lab/kernel_lab)
    add_test(NAME gui_forms_frame_corpus_tests COMMAND gui_forms_frame_corpus_tests)
    # One blend arithmetic: every operation's bytes on a window's batch and on a framebuffer.
    add_executable(gui_forms_one_blend_raster_tests tests/one_blend_raster_tests.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_one_blend_raster_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIRECTORY assets/fonts)
    target_link_libraries(gui_forms_one_blend_raster_tests PRIVATE gui_forms_controls gui_forms_skia stx_skia::stx_skia)
    add_test(NAME gui_forms_one_blend_raster_tests COMMAND gui_forms_one_blend_raster_tests)
    # A producer driven only by its pacer, on every route a frame takes to the screen.
    add_executable(gui_forms_live_surface_pacer_routes_tests tests/live_surface_pacer_routes_tests.cpp)
    target_link_libraries(gui_forms_live_surface_pacer_routes_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_live_surface_pacer_routes_tests COMMAND gui_forms_live_surface_pacer_routes_tests)
    add_executable(gui_forms_live_surface_frame_tests tests/live_surface_frame_tests.cpp)
    target_link_libraries(gui_forms_live_surface_frame_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_live_surface_frame_tests COMMAND gui_forms_live_surface_frame_tests)
    # The control point's live-surface rules on the batch path (one case per rule).
    add_executable(gui_forms_live_surface_control_point_tests tests/live_surface_control_point_tests.cpp)
    target_link_libraries(gui_forms_live_surface_control_point_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_live_surface_control_point_tests COMMAND gui_forms_live_surface_control_point_tests)
    # The invalidation trace: every kind of mark the overlay draws writes its line.
    add_executable(gui_forms_invalidation_trace_tests tests/invalidation_trace_tests.cpp)
    target_link_libraries(gui_forms_invalidation_trace_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_invalidation_trace_tests COMMAND gui_forms_invalidation_trace_tests)
    set_tests_properties(gui_forms_invalidation_trace_tests PROPERTIES ENVIRONMENT GUI_FORMS_TRACE_INVALIDATION=1)
    add_executable(gui_forms_canvas_occlusion_raster_tests tests/canvas_occlusion_raster_tests.cpp)
    target_link_libraries(gui_forms_canvas_occlusion_raster_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_canvas_occlusion_raster_tests COMMAND gui_forms_canvas_occlusion_raster_tests)
    add_executable(gui_forms_live_item_and_dropped_calls_tests tests/live_item_and_dropped_calls_tests.cpp)
    target_link_libraries(gui_forms_live_item_and_dropped_calls_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_live_item_and_dropped_calls_tests COMMAND gui_forms_live_item_and_dropped_calls_tests)
    add_executable(gui_forms_planned_group_edge_tests tests/planned_group_edge_tests.cpp)
    target_link_libraries(gui_forms_planned_group_edge_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_planned_group_edge_tests COMMAND gui_forms_planned_group_edge_tests)
    add_executable(gui_forms_part_composite_identity_tests tests/part_composite_identity_tests.cpp)
    target_link_libraries(gui_forms_part_composite_identity_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_part_composite_identity_tests COMMAND gui_forms_part_composite_identity_tests)
    add_executable(gui_forms_ribbon_scale_raster_tests tests/ribbon_scale_raster_tests.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_ribbon_scale_raster_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIRECTORY assets/fonts)
    target_include_directories(gui_forms_ribbon_scale_raster_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(gui_forms_ribbon_scale_raster_tests PRIVATE gui_forms_gallery_controls gui_forms_skia)
    add_test(NAME gui_forms_ribbon_scale_raster_tests COMMAND gui_forms_ribbon_scale_raster_tests)
    add_executable(gui_forms_rotated_text_raster_tests tests/rotated_text_raster_tests.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_rotated_text_raster_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIRECTORY assets/fonts)
    target_include_directories(gui_forms_rotated_text_raster_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(gui_forms_rotated_text_raster_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_rotated_text_raster_tests COMMAND gui_forms_rotated_text_raster_tests)
    add_executable(gui_forms_surface_material_kernel_tests tests/surface_material_kernel_tests.cpp)
    target_link_libraries(gui_forms_surface_material_kernel_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_surface_material_kernel_tests COMMAND gui_forms_surface_material_kernel_tests)
    if(TARGET gui_forms_text_engine)
        add_executable(gui_forms_text_identity_raster_tests tests/text_identity_raster_tests.cpp)
        target_link_libraries(gui_forms_text_identity_raster_tests PRIVATE gui_forms_controls gui_forms_skia)
        gui_forms_test_paths(gui_forms_text_identity_raster_tests GUI_FORMS_SOURCE
            GUI_FORMS_TEST_CONTROL_FONT assets/fonts/Carlito-Regular.ttf)
        add_test(NAME gui_forms_text_identity_raster_tests COMMAND gui_forms_text_identity_raster_tests)
        add_executable(gui_forms_backplane_replay_identity_tests tests/backplane_replay_identity_tests.cpp)
        target_link_libraries(gui_forms_backplane_replay_identity_tests PRIVATE gui_forms_controls gui_forms_skia)
        gui_forms_test_paths(gui_forms_backplane_replay_identity_tests GUI_FORMS_SOURCE
            GUI_FORMS_TEST_CONTENT_FONT assets/fonts/Carlito-Regular.ttf)
        add_test(NAME gui_forms_backplane_replay_identity_tests COMMAND gui_forms_backplane_replay_identity_tests)
    endif()
    add_executable(gui_forms_retained_draw_cache_raster_tests tests/retained_draw_cache_raster_tests.cpp)
    target_link_libraries(gui_forms_retained_draw_cache_raster_tests PRIVATE gui_forms_controls gui_forms_skia)
    gui_forms_test_paths(gui_forms_retained_draw_cache_raster_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_CONTROL_FONT assets/fonts/Carlito-Regular.ttf
        GUI_FORMS_TEST_FALLBACK_FONT assets/fonts/NotoEmoji-Regular.ttf)
    add_test(NAME gui_forms_retained_draw_cache_raster_tests COMMAND gui_forms_retained_draw_cache_raster_tests)
    # Skia's and GUI.Forms' process caches outlive a killed ManagedThread run that filled them.
    add_executable(gui_forms_managed_thread_skia_tests tests/managed_thread_skia_tests.cpp)
    target_link_libraries(gui_forms_managed_thread_skia_tests PRIVATE gui_forms_controls gui_forms_skia)
    gui_forms_test_paths(gui_forms_managed_thread_skia_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_CONTENT_FONT assets/fonts/Carlito-Regular.ttf)
    add_test(NAME gui_forms_managed_thread_skia_tests COMMAND gui_forms_managed_thread_skia_tests)
    add_executable(gui_forms_retained_products_raster_tests tests/retained_products_raster_tests.cpp)
    target_link_libraries(gui_forms_retained_products_raster_tests PRIVATE gui_forms_controls gui_forms_skia)
    gui_forms_test_paths(gui_forms_retained_products_raster_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_CONTROL_FONT assets/fonts/Carlito-Regular.ttf)
    add_test(NAME gui_forms_retained_products_raster_tests COMMAND gui_forms_retained_products_raster_tests)
    if(TARGET gui_forms_text_engine)
        add_executable(gui_forms_paragraph_glyph_tests tests/paragraph_glyph_tests.cpp)
        target_link_libraries(gui_forms_paragraph_glyph_tests PRIVATE
            gui_forms_controls gui_forms_skia gui_forms_text_engine)
        add_test(NAME gui_forms_paragraph_glyph_tests
                 COMMAND gui_forms_paragraph_glyph_tests "${GUI_FORMS_SOURCE_DIR}/assets/fonts")
    endif()
    add_executable(gui_forms_skia_smoke tests/skia_raster_smoke.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_skia_smoke GUI_FORMS_SOURCE
        GUI_FORMS_TEST_CONTROL_FONT assets/fonts/PortsmouthRapids.ttf
        GUI_FORMS_TEST_CJK_FONT assets/fonts/NotoSansCJKjp-Subset.otf
        GUI_FORMS_TEST_EMOJI_FONT assets/fonts/NotoEmoji-Regular.ttf)
    target_link_libraries(gui_forms_skia_smoke PRIVATE gui_forms_skia)
    add_test(NAME gui_forms_skia_smoke COMMAND gui_forms_skia_smoke)
    # The paint groups' isolation surfaces are sized to what a frame needs
    # and let go after it, and their size never changes the pixels.
    add_executable(gui_forms_paint_group_scratch_tests tests/paint_group_scratch_tests.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    target_link_libraries(gui_forms_paint_group_scratch_tests PRIVATE gui_forms_skia)
    add_test(NAME gui_forms_paint_group_scratch_tests COMMAND gui_forms_paint_group_scratch_tests)
    # A window raster's resize on its growable block (gui_forms skia_raster.cpp,
    # replace_surface): no byte a resize leaves is another extent's.
    add_executable(gui_forms_raster_resize_tests tests/raster_resize_tests.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    target_link_libraries(gui_forms_raster_resize_tests PRIVATE gui_forms_skia)
    add_test(NAME gui_forms_raster_resize_tests COMMAND gui_forms_raster_resize_tests)
    # Process memory of the bundled fonts per configuration (item 4, step 6); a report, not a test.
    # A measuring program, kept with the benchmarks (it reads the host's memory counters).
    add_executable(gui_forms_bundled_font_memory_report ${CMAKE_CURRENT_SOURCE_DIR}/benchmarks/bundled_font_memory_report.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    target_link_libraries(gui_forms_bundled_font_memory_report PRIVATE gui_forms_skia)

    # The specimen sheet (stage T4, phase 2): every stock control of the
    # Gallery in its states, light, dark and high contrast, scales 1 and 2,
    # as contact sheets with a hash manifest and pixel contrast. The test
    # captures the first page twice and requires identical pixels; a full
    # run is `gui_forms_specimen_sheet --out <directory> --repeat`.
    if(TARGET gui_forms_gallery_controls)
        add_executable(gui_forms_specimen_sheet tests/specimen/specimen_sheet.cpp
            $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
        target_include_directories(gui_forms_specimen_sheet PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
        gui_forms_test_paths(gui_forms_specimen_sheet GUI_FORMS_SOURCE
            GUI_FORMS_SPECIMEN_FONT_DIR assets/fonts)
        target_link_libraries(gui_forms_specimen_sheet PRIVATE gui_forms_gallery_controls gui_forms_gallery_graphics gui_forms_skia)
        add_test(NAME gui_forms_specimen_sheet_tests COMMAND gui_forms_specimen_sheet --smoke)
    endif()

    # Windowless capture (owner request 2026-11-11, the theme palette):
    # OffscreenRaster with the bundled fonts named, Window::capture_control,
    # specimen states, and the stock specimen catalogue's completeness
    # against stock_control_anatomies().
    add_executable(gui_forms_offscreen_capture_tests tests/offscreen_capture_tests.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/runtime/offscreen/offscreen_raster_create.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_offscreen_capture_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIR assets/fonts)
    target_link_libraries(gui_forms_offscreen_capture_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_offscreen_capture_tests COMMAND gui_forms_offscreen_capture_tests)
    # Automatic opaque covers (2026-12-01): the market board's pattern, a
    # large opaque board whose elements repaint it whole each frame, over a themed panel, with
    # automatic covers on and off. Built on request, run by hand.
    add_executable(gui_forms_opaque_cover_benchmark EXCLUDE_FROM_ALL benchmarks/opaque_cover_benchmark.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/runtime/offscreen/offscreen_raster_create.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_opaque_cover_benchmark GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIR assets/fonts)
    target_link_libraries(gui_forms_opaque_cover_benchmark PRIVATE gui_forms_controls gui_forms_skia)
    # The overlay image on screen (owner 2026-11-29): a panel face's window
    # light, drawn over its raster, lights the lower right and leaves the
    # upper left's bytes as they were (offscreen raster, scales 1 and 2).
    add_executable(gui_forms_overlay_image_capture_tests tests/overlay_image_capture_tests.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/runtime/offscreen/offscreen_raster_create.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_overlay_image_capture_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIR assets/fonts)
    target_link_libraries(gui_forms_overlay_image_capture_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_overlay_image_capture_tests COMMAND gui_forms_overlay_image_capture_tests)

    # Skeudoindustrial surfaces follow-ups 4 and 5: the indicator lamp
    # and the danger key, their timing, and that each lights only its
    # own lens or face (offscreen raster). GUI_FORMS_PREVIEW_DIR, when
    # set, receives preview shots.
    # The single-surface window manager driven headless by a test host:
    # composing, frames, states, focus and modal blocking.
    add_executable(gui_forms_surface_window_manager_tests tests/surface_window_manager_tests.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_surface_window_manager_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIR assets/fonts)
    target_link_libraries(gui_forms_surface_window_manager_tests PRIVATE gui_forms_host_surface gui_forms_controls
        gui_forms_skia)
    add_test(NAME gui_forms_surface_window_manager_tests COMMAND gui_forms_surface_window_manager_tests)
    # The window manager's turn against a host that takes frames at once,
    # later or never: one paint per frame taken, receipts at the take,
    # timers per frame, no stall, moves handed to the host.
    add_executable(gui_forms_surface_frame_loop_tests tests/surface_frame_loop_tests.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_surface_frame_loop_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIR assets/fonts)
    target_link_libraries(gui_forms_surface_frame_loop_tests PRIVATE gui_forms_host_surface gui_forms_controls
        gui_forms_skia)
    add_test(NAME gui_forms_surface_frame_loop_tests COMMAND gui_forms_surface_frame_loop_tests)
    # The window manager on a region host (the static web build's): N
    # windows in N areas, each laid out, drawn, presented and given input on
    # its own, the run made in turns that never wait.
    add_executable(gui_forms_surface_region_windows_tests tests/surface_region_windows_tests.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_surface_region_windows_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIR assets/fonts)
    target_link_libraries(gui_forms_surface_region_windows_tests PRIVATE gui_forms_host_surface gui_forms_controls
        gui_forms_skia)
    add_test(NAME gui_forms_surface_region_windows_tests COMMAND gui_forms_surface_region_windows_tests)
    add_executable(gui_forms_indicator_lamp_tests tests/indicator_lamp_tests.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/runtime/offscreen/offscreen_raster_create.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_indicator_lamp_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIR assets/fonts)
    target_link_libraries(gui_forms_indicator_lamp_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_indicator_lamp_tests COMMAND gui_forms_indicator_lamp_tests)
    # The familiar themes' accent, default and plain buttons in pixels: the
    # label stands apart from the face, light and dark (1.0.7: macos-style's
    # light parts sheet painted the accent face white under white text).
    add_executable(gui_forms_familiar_accent_button_raster_tests tests/familiar_accent_button_raster_tests.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/runtime/offscreen/offscreen_raster_create.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_familiar_accent_button_raster_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIR assets/fonts)
    target_link_libraries(gui_forms_familiar_accent_button_raster_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_familiar_accent_button_raster_tests COMMAND gui_forms_familiar_accent_button_raster_tests)
    # ContentSurface's frame, veil and caption in pixels (cp32 census
    # return): default theme and forced high contrast.
    add_executable(gui_forms_content_surface_raster_tests tests/content_surface_raster_tests.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/runtime/offscreen/offscreen_raster_create.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_content_surface_raster_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIR assets/fonts)
    target_link_libraries(gui_forms_content_surface_raster_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_content_surface_raster_tests COMMAND gui_forms_content_surface_raster_tests)
    # ColorPicker's colour areas as content parts drawn by the themes'
    # content rules (W-7), in pixels.
    add_executable(gui_forms_color_picker_raster_tests tests/color_picker_raster_tests.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/runtime/offscreen/offscreen_raster_create.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_color_picker_raster_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIR assets/fonts)
    target_link_libraries(gui_forms_color_picker_raster_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_color_picker_raster_tests COMMAND gui_forms_color_picker_raster_tests)
    # The theme's state looks in pixels (Plan Paint dogfood, 2026-12-04):
    # checked ribbon gold, retained and immediate, the selected gallery
    # item's gold, the keyboard focus ring, hover, pressed and disabled.
    add_executable(gui_forms_state_look_raster_tests tests/state_look_raster_tests.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/runtime/offscreen/offscreen_raster_create.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_state_look_raster_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIR assets/fonts)
    target_link_libraries(gui_forms_state_look_raster_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_state_look_raster_tests COMMAND gui_forms_state_look_raster_tests)
    # The LCD pane and needle gauge in pixels, in gui.material: the dots,
    # the film, the lamp, the needle and forced high contrast.
    add_executable(gui_forms_lcd_pane_raster_tests tests/lcd_pane_raster_tests.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/runtime/offscreen/offscreen_raster_create.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    target_compile_definitions(gui_forms_lcd_pane_raster_tests PRIVATE
        GUI_FORMS_TEST_FONT_DIR="${GUI_FORMS_SOURCE_DIR}/assets/fonts")
    target_link_libraries(gui_forms_lcd_pane_raster_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_lcd_pane_raster_tests COMMAND gui_forms_lcd_pane_raster_tests)
    # DataGridView's row_pre_paint and row_post_paint answers, in pixels.
    add_executable(gui_forms_data_grid_view_row_paint_raster_tests tests/data_grid_view_row_paint_raster_tests.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/runtime/offscreen/offscreen_raster_create.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_data_grid_view_row_paint_raster_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIR assets/fonts)
    target_link_libraries(gui_forms_data_grid_view_row_paint_raster_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_data_grid_view_row_paint_raster_tests COMMAND gui_forms_data_grid_view_row_paint_raster_tests)
    # The window's focus ring in pixels (gui-study item 26), and its
    # captures for the owner: GUI_FORMS_PREVIEW_DIR=<directory>.
    add_executable(gui_forms_focus_ring_raster_tests tests/focus_ring_raster_tests.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/runtime/offscreen/offscreen_raster_create.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_focus_ring_raster_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIR assets/fonts)
    target_link_libraries(gui_forms_focus_ring_raster_tests PRIVATE gui_forms_controls gui_forms_skia
        gui_forms_host_headless)
    add_test(NAME gui_forms_focus_ring_raster_tests COMMAND gui_forms_focus_ring_raster_tests)
    # The window band's sweep in pixels: each step hands the host only its
    # glint's old and new place (window-band.md).
    add_executable(gui_forms_band_sweep_raster_tests tests/band_sweep_raster_tests.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/runtime/offscreen/offscreen_raster_create.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_band_sweep_raster_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIR assets/fonts)
    target_link_libraries(gui_forms_band_sweep_raster_tests PRIVATE gui_forms_controls gui_forms_skia
        gui_forms_host_headless)
    add_test(NAME gui_forms_band_sweep_raster_tests COMMAND gui_forms_band_sweep_raster_tests)
    add_executable(gui_forms_danger_key_tests tests/danger_key_tests.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/runtime/offscreen/offscreen_raster_create.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_danger_key_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIR assets/fonts)
    target_link_libraries(gui_forms_danger_key_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_danger_key_tests COMMAND gui_forms_danger_key_tests)
    # The node canvas's look in pixels (cp31), and its preview set:
    # gui_forms_canvas_look_raster_tests --preview <directory>.
    add_executable(gui_forms_canvas_look_raster_tests tests/canvas_look_raster_tests.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/runtime/offscreen/offscreen_raster_create.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_canvas_look_raster_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIR assets/fonts)
    target_link_libraries(gui_forms_canvas_look_raster_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_canvas_look_raster_tests COMMAND gui_forms_canvas_look_raster_tests)

    add_executable(gui_forms_node_canvas_raster_tests tests/node_canvas_raster_tests.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/runtime/offscreen/offscreen_raster_create.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_node_canvas_raster_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIR assets/fonts)
    target_link_libraries(gui_forms_node_canvas_raster_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_node_canvas_raster_tests COMMAND gui_forms_node_canvas_raster_tests)

    add_executable(gui_forms_canvas_raster_tests tests/canvas_raster_tests.cpp)
    target_link_libraries(gui_forms_canvas_raster_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_canvas_raster_tests COMMAND gui_forms_canvas_raster_tests)
    # draw_image below 1x resamples through stxlib::conv (audit P11).
    add_executable(gui_forms_skia_image_downscale_tests tests/skia_image_downscale_tests.cpp)
    target_link_libraries(gui_forms_skia_image_downscale_tests PRIVATE gui_forms_core gui_forms_skia stxlib::algorithms)
    add_test(NAME gui_forms_skia_image_downscale_tests COMMAND gui_forms_skia_image_downscale_tests)

    add_executable(gui_forms_content_scroll_raster_tests tests/content_scroll_raster_tests.cpp)
    target_link_libraries(gui_forms_content_scroll_raster_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_content_scroll_raster_tests COMMAND gui_forms_content_scroll_raster_tests)

    # A scroll container's bars are its overlay: above its children, hit
    # before them, shown and hidden by their strips, never left behind by a copy.
    add_executable(gui_forms_scroll_bar_overlay_raster_tests tests/scroll_bar_overlay_raster_tests.cpp)
    target_link_libraries(gui_forms_scroll_bar_overlay_raster_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_scroll_bar_overlay_raster_tests COMMAND gui_forms_scroll_bar_overlay_raster_tests)

    add_executable(gui_forms_skia_edge_snapping_tests tests/skia_edge_snapping_tests.cpp)
    target_link_libraries(gui_forms_skia_edge_snapping_tests PRIVATE gui_forms_skia)
    add_test(NAME gui_forms_skia_edge_snapping_tests COMMAND gui_forms_skia_edge_snapping_tests)

    add_executable(gui_forms_paint_marks_raster_tests tests/paint_marks_raster_tests.cpp)
    target_link_libraries(gui_forms_paint_marks_raster_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_paint_marks_raster_tests COMMAND gui_forms_paint_marks_raster_tests)

    # Bundled images decoded only when a theme names them (first-paint audit, 2026-12-05).
    add_executable(gui_forms_bundled_image_naming_raster_tests tests/bundled_image_naming_raster_tests.cpp)
    target_link_libraries(gui_forms_bundled_image_naming_raster_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_bundled_image_naming_raster_tests COMMAND gui_forms_bundled_image_naming_raster_tests)

    # A shaped clip is rasterised once: a paint list's kept clip coverage draws
    # again with no rasterisation, and clip_path shares its mask with Skia.
    add_executable(gui_forms_kept_clip_raster_tests tests/kept_clip_raster_tests.cpp)
    target_link_libraries(gui_forms_kept_clip_raster_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_kept_clip_raster_tests COMMAND gui_forms_kept_clip_raster_tests)
    add_executable(gui_forms_plot_decimation_skia_tests tests/plot_decimation_skia_tests.cpp)
    target_link_libraries(gui_forms_plot_decimation_skia_tests PRIVATE
        gui_forms_plot_primitives gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_plot_decimation_skia_tests COMMAND gui_forms_plot_decimation_skia_tests)

    add_executable(gui_forms_skia_damage_edge_tests tests/skia_damage_edge_tests.cpp)
    target_link_libraries(gui_forms_skia_damage_edge_tests PRIVATE gui_forms_skia)
    add_test(NAME gui_forms_skia_damage_edge_tests COMMAND gui_forms_skia_damage_edge_tests)
    # A resize through several sizes presents what a full repaint draws.
    add_executable(gui_forms_resize_damage_equivalence_tests tests/resize_damage_equivalence_tests.cpp)
    target_link_libraries(gui_forms_resize_damage_equivalence_tests PRIVATE gui_forms_controls gui_forms_skia)
    add_test(NAME gui_forms_resize_damage_equivalence_tests COMMAND gui_forms_resize_damage_equivalence_tests)


    add_test(
        NAME gui_forms_skia_archive_policy
        COMMAND ${CMAKE_COMMAND}
            -DSKIA_ARCHIVE=$<TARGET_FILE:stx_skia::stx_skia>
            -DTOOL_NM=${CMAKE_NM}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_skia_archive.cmake
    )
endif()

if(TARGET gui_drawing_skia)
    add_executable(gui_drawing_skia_tests tests/drawing_skia_tests.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_drawing_skia_tests GUI_FORMS_SOURCE
        GUI_DRAWING_TEST_FONT assets/fonts/PortsmouthRapids.ttf
        GUI_DRAWING_TEST_BOLD_FONT assets/fonts/PortsmouthRapids-Bold.ttf
        GUI_DRAWING_TEST_ITALIC_FONT assets/fonts/PortsmouthRapids-Italic.ttf
        GUI_DRAWING_TEST_ARIMO_FONT assets/fonts/Arimo-Regular.ttf)
    target_link_libraries(gui_drawing_skia_tests PRIVATE gui_drawing_skia gui_forms_core)
    target_include_directories(gui_drawing_skia_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    add_test(NAME gui_drawing_skia_tests COMMAND gui_drawing_skia_tests)

    # The sealed pages as the program's own objects: GNU ld reads the
    # raster archive (which holds them too) before gui_drawing_skia's
    # executor asks for them, and this program links no host archive.
    add_executable(gui_drawing_raster_c_api_tests
        tests/drawing_raster_c_api_tests.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>
    )
    target_link_libraries(gui_drawing_raster_c_api_tests PRIVATE
        gui_drawing_c_api
        gui_drawing_raster_c_api
        stxlib::boundary
        stxlib::state
    )
    add_test(NAME gui_drawing_raster_c_api_tests
             COMMAND gui_drawing_raster_c_api_tests)

    # The C++ seam's execute_recorder (drawing/recorder_raster/), from
    # the static drawing raster archive the Application archive carries.
    add_executable(gui_drawing_raster_cxx_tests
        tests/drawing_raster_cxx_tests.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    target_link_libraries(gui_drawing_raster_cxx_tests PRIVATE
        gui_drawing_skia
        gui_forms_core
        stxlib::boundary
        stxlib::state
    )
    add_test(NAME gui_drawing_raster_cxx_tests
             COMMAND gui_drawing_raster_cxx_tests)
endif()

if(TARGET gui_forms_renderer_benchmark)
    add_test(
        NAME gui_forms_renderer_boundary_audit
        COMMAND ${CMAKE_COMMAND}
            -DCORE_LIBRARY=$<TARGET_FILE:gui_forms_core>
            -DSKIA_ADAPTER=$<TARGET_FILE:gui_forms_skia>
            -DBENCHMARK_BINARY=$<TARGET_FILE:gui_forms_renderer_benchmark>
            -DPUBLIC_INCLUDE_DIRECTORY=${GUI_FORMS_SOURCE_DIR}/include
            -DSKIA_ARCHIVE=$<TARGET_FILE:stx_skia::stx_skia>
            -P ${GUI_FORMS_SOURCE_DIR}/cmake/check_renderer_boundaries.cmake
    )
endif()

# The automation core driven headless (G1 of the MCP automation study).
if(GUI_FORMS_MCP)
    add_executable(gui_forms_automation_core_tests tests/automation_core_tests.cpp)
    target_link_libraries(gui_forms_automation_core_tests PRIVATE gui_forms_controls gui_forms_host_headless)
    # capture's points draw through the bundled faces' offscreen raster, as
    # gui_forms_offscreen_capture_tests builds it.
    if(TARGET gui_forms_skia AND TARGET gui_forms_sealed_pages_objects)
        target_sources(gui_forms_automation_core_tests PRIVATE
            ${GUI_FORMS_SOURCE_DIR}/src/runtime/offscreen/offscreen_raster_create.cpp
            $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
        gui_forms_test_paths(gui_forms_automation_core_tests GUI_FORMS_SOURCE
            GUI_FORMS_TEST_FONT_DIR assets/fonts)
        target_link_libraries(gui_forms_automation_core_tests PRIVATE gui_forms_skia)
    endif()
    # The launch checks (--mcp-appearance-review refused in a release build)
    # where the archive carries the automation run.
    if(TARGET gui_forms_automation)
        target_link_libraries(gui_forms_automation_core_tests PRIVATE gui_forms_automation)
        target_compile_definitions(gui_forms_automation_core_tests PRIVATE GUI_FORMS_TEST_AUTOMATION_RUN=1)
    endif()
    add_test(NAME gui_forms_automation_core_tests COMMAND gui_forms_automation_core_tests)
    # What a window shows in its Popup slots, read and acted on by a model.
    add_executable(gui_forms_automation_popup_tests tests/automation_popup_tests.cpp)
    target_link_libraries(gui_forms_automation_popup_tests PRIVATE gui_forms_host_headless gui_forms_controls)
    add_test(NAME gui_forms_automation_popup_tests COMMAND gui_forms_automation_popup_tests)
    # Guest automation (notes: work/embedded/PLAN.md, section 8): guests of
    # one form kept apart by scope and instance ID, revocation across a
    # detach, the embedder's operations on every path, a guest beside the
    # embedder's own automation, and the host's providers of two modules.
    add_executable(gui_forms_guest_automation_tests tests/guest_automation_tests.cpp)
    target_link_libraries(gui_forms_guest_automation_tests PRIVATE gui_forms_controls gui_forms_host_headless)
    add_test(NAME gui_forms_guest_automation_tests COMMAND gui_forms_guest_automation_tests)
    # The MCP console's record and the owner's colour formula (MCP 1.0.5).
    add_executable(gui_forms_automation_console_tests tests/automation_console_tests.cpp)
    target_link_libraries(gui_forms_automation_console_tests PRIVATE gui_forms_controls)
    add_test(NAME gui_forms_automation_console_tests COMMAND gui_forms_automation_console_tests)
    # The MCP skills GUI.Forms generates (SEP-2640): same inputs, same bytes,
    # and every skill complete against what it is derived from.
    add_executable(gui_forms_automation_skills_tests tests/automation_skills_tests.cpp)
    target_link_libraries(gui_forms_automation_skills_tests PRIVATE gui_forms_controls)
    add_test(NAME gui_forms_automation_skills_tests COMMAND gui_forms_automation_skills_tests)
    # The attach endpoint and protocol (MCP 1.0.5, attach revision 3): the
    # first line (MCP or console), console commands, discovery entries, a
    # same-user connection with a peeked line, the peer rule, the
    # endpoint's permissions, timed accept, interrupt and abort.
    if(TARGET gui_forms_automation)
        add_executable(gui_forms_automation_attach_tests tests/automation_attach_tests.cpp)
        target_link_libraries(gui_forms_automation_attach_tests PRIVATE gui_forms_automation stxlib::state)
        add_test(NAME gui_forms_automation_attach_tests COMMAND gui_forms_automation_attach_tests)
        # The stdio end against attaching socket clients (AttachSessionGate,
        # MCP 1.0.6): a client is live from its accept.
        add_executable(gui_forms_automation_session_gate_tests tests/automation_session_gate_tests.cpp)
        target_link_libraries(gui_forms_automation_session_gate_tests PRIVATE gui_forms_automation)
        add_test(NAME gui_forms_automation_session_gate_tests COMMAND gui_forms_automation_session_gate_tests)
    endif()
endif()

# The lab suites that read GUI.Forms' private sources stay with the library
# (coordinator, 2026-11-25): the models are gui_forms' test-cache targets
# (demo/labs); the lab programs are gui_forms_devkit's.
if(TARGET gui_forms_layered_material_lab_model)
    add_executable(gui_forms_layered_material_lab_tests
        tests/layered_material_lab_tests.cpp)
    target_include_directories(gui_forms_layered_material_lab_tests PRIVATE
        ${GUI_FORMS_SOURCE_DIR}/demo)
    target_link_libraries(gui_forms_layered_material_lab_tests PRIVATE
        gui_forms_layered_material_lab_model)
    add_test(NAME gui_forms_layered_material_lab_tests
             COMMAND gui_forms_layered_material_lab_tests)

    if(TARGET gui_forms_skia)
        add_executable(gui_forms_layered_material_raster_tests
            tests/layered_material_raster_tests.cpp)
        target_include_directories(gui_forms_layered_material_raster_tests PRIVATE
            ${GUI_FORMS_SOURCE_DIR}/demo
            ${GUI_FORMS_SOURCE_DIR}/src/render/skia/raster)
        target_link_libraries(gui_forms_layered_material_raster_tests PRIVATE
            gui_forms_layered_material_lab_model
            gui_forms_skia)
        add_test(NAME gui_forms_layered_material_raster_tests
                 COMMAND gui_forms_layered_material_raster_tests)
    endif()
endif()

if(TARGET gui_forms_compositor_lab_model AND TARGET gui_forms_skia)
    # The lab in each compositor state, drawn on the Skia raster every
    # host presents with: grants, fallbacks and the frame's alpha.
    add_executable(gui_forms_compositor_lab_tests
        tests/compositor_lab_tests.cpp)
    target_include_directories(gui_forms_compositor_lab_tests PRIVATE
        ${GUI_FORMS_SOURCE_DIR}/demo
        ${GUI_FORMS_SOURCE_DIR}/src/render/skia/raster)
    target_link_libraries(gui_forms_compositor_lab_tests PRIVATE
        gui_forms_compositor_lab_model
        gui_forms_skia)
    add_test(NAME gui_forms_compositor_lab_tests
             COMMAND gui_forms_compositor_lab_tests)
endif()

if(TARGET gui_forms_custom_chrome_lab_model)
    add_executable(gui_forms_custom_chrome_lab_tests
        tests/custom_chrome_lab_tests.cpp)
    target_include_directories(gui_forms_custom_chrome_lab_tests PRIVATE
        ${GUI_FORMS_SOURCE_DIR}/demo
        ${GUI_FORMS_SOURCE_DIR}/src/host/headless)
    target_link_libraries(gui_forms_custom_chrome_lab_tests PRIVATE
        gui_forms_custom_chrome_lab_model
        gui_forms_host_headless)
    add_test(NAME gui_forms_custom_chrome_lab_tests
             COMMAND gui_forms_custom_chrome_lab_tests)
endif()
