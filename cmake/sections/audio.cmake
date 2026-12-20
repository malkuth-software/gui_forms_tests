# Only a cache built with GUI_FORMS_BUILD_AUDIO has the audio service (gui_forms cmake/Audio.cmake).
if(TARGET gui_forms_audio)
    # gui_forms compiles gui_forms_audio with GUI_FORMS_AUDIO_TESTING for the test cache (its cmake/Audio.cmake).
    add_executable(gui_forms_audio_tests "${CMAKE_CURRENT_SOURCE_DIR}/tests/audio/audio_service_tests.cpp")
    target_compile_definitions(gui_forms_audio_tests PRIVATE GUI_FORMS_AUDIO_TESTING)
    # Audio alone, without the engine: its buffers come from GUIForms::Memory,
    # which it links (gui_forms cmake/Audio.cmake), so this link checks that.
    target_link_libraries(gui_forms_audio_tests PRIVATE GUIForms::Audio)
    add_test(NAME gui_forms_audio_tests COMMAND gui_forms_audio_tests)
    # Layers (a) and (b), and the mixer, on the null backend: no device, so
    # they run on every host and in CI.
    add_executable(gui_forms_audio_stream_tests "${CMAKE_CURRENT_SOURCE_DIR}/tests/audio/audio_stream_tests.cpp")
    target_link_libraries(gui_forms_audio_stream_tests PRIVATE GUIForms::Audio)
    add_test(NAME gui_forms_audio_stream_tests COMMAND gui_forms_audio_stream_tests)
    set_tests_properties(gui_forms_audio_stream_tests PROPERTIES TIMEOUT 60)
    add_executable(gui_forms_audio_mixer_tests "${CMAKE_CURRENT_SOURCE_DIR}/tests/audio/audio_mixer_tests.cpp")
    target_link_libraries(gui_forms_audio_mixer_tests PRIVATE GUIForms::Audio)
    add_test(NAME gui_forms_audio_mixer_tests COMMAND gui_forms_audio_mixer_tests)
    set_tests_properties(gui_forms_audio_mixer_tests PROPERTIES TIMEOUT 60)
    if(GUI_FORMS_BUILD_AUDIO_LOOP_TRANSPORT)
        add_executable(gui_forms_audio_loop_transport_tests
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/audio/audio_loop_transport_tests.cpp")
        target_compile_definitions(gui_forms_audio_loop_transport_tests PRIVATE GUI_FORMS_AUDIO_TESTING)
        target_link_libraries(gui_forms_audio_loop_transport_tests PRIVATE GUIForms::Audio)
        add_test(NAME gui_forms_audio_loop_transport_tests COMMAND gui_forms_audio_loop_transport_tests)
        set_tests_properties(gui_forms_audio_loop_transport_tests PROPERTIES TIMEOUT 30)
    endif()
endif()
