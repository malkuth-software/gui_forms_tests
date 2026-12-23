# The guest configuration's tests (gui_forms cmake/Guest.cmake,
# docs/user/guest-ui.md), all labelled guest. A guest test cache (built with
# GUI_FORMS_GUEST=ON) runs these alone (CMakeLists.txt).
#
# gui_forms_guest_embedder_tests is a minimal embedder that links no
# GUI.Forms. It loads two separately built guest modules
# (gui_forms_guest_test_module_first and _second, each made with
# gui_forms_guest_module, so each has its own GUI.Forms, STXlib state and
# Objective-C class prefix) and checks the classes of defect a guest brings
# into another program: process citizenship, several copies, repeatable
# attach and detach (1,000 cycles per guest), paint first through the
# embedder's loop, and unload leaving nothing behind across three rounds
# (tests/guest/guest_embedder_tests.cpp). Under the sanitize cache,
# LeakSanitizer fails it on any leak. Skipped (77) without a window server
# or an X display.

set(GUI_FORMS_GUEST_FUNCTIONS_ONLY ON)
include("${GUI_FORMS_SOURCE_DIR}/cmake/Guest.cmake")

foreach(_gf_guest_module IN ITEMS first second)
    add_library(gui_forms_guest_test_module_${_gf_guest_module} MODULE tests/guest/guest_test_module.cpp)
    target_include_directories(gui_forms_guest_test_module_${_gf_guest_module} PRIVATE
        "${GUI_FORMS_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/guest")
    gui_forms_guest_module(gui_forms_guest_test_module_${_gf_guest_module}
        OBJC_PREFIX GUIFormsGuestTest_${_gf_guest_module}_)
endforeach()

if(WIN32)
    set(_gf_guest_platform tests/guest/guest_embedder_windows.cpp)
elseif(APPLE)
    set(_gf_guest_platform tests/guest/guest_embedder_macos.mm)
else()
    set(_gf_guest_platform tests/guest/guest_embedder_x11.cpp)
endif()
add_executable(gui_forms_guest_embedder_tests tests/guest/guest_embedder_tests.cpp ${_gf_guest_platform})
target_include_directories(gui_forms_guest_embedder_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests/guest")
if(WIN32)
    target_link_libraries(gui_forms_guest_embedder_tests PRIVATE user32 ole32)
elseif(APPLE)
    target_compile_options(gui_forms_guest_embedder_tests PRIVATE "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>")
    target_link_libraries(gui_forms_guest_embedder_tests PRIVATE "-framework AppKit")
else()
    find_package(X11 REQUIRED)
    find_package(Threads REQUIRED)
    target_link_libraries(gui_forms_guest_embedder_tests PRIVATE X11::X11 ${CMAKE_DL_LIBS} Threads::Threads)
endif()
add_dependencies(gui_forms_guest_embedder_tests gui_forms_guest_test_module_first gui_forms_guest_test_module_second)
add_test(NAME gui_forms_guest_embedder_tests
    COMMAND gui_forms_guest_embedder_tests
            $<TARGET_FILE:gui_forms_guest_test_module_first>
            $<TARGET_FILE:gui_forms_guest_test_module_second>)
set_tests_properties(gui_forms_guest_embedder_tests PROPERTIES
    LABELS guest
    SKIP_RETURN_CODE 77
    TIMEOUT 60)
if(WIN32)
    # The guest is shown once its first frame is painted, and a window of a
    # session with no desktop never paints.
    gui_forms_input_desktop_test(gui_forms_guest_embedder_tests)
endif()
