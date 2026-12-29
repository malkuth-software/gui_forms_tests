# The high-integrity configuration's tests (cmake/HighIntegrity.cmake), all
# labelled high_integrity.
#
# Every test tree (against an ordinary test cache, or a high-integrity one,
# where these are the only tests; CMakeLists.txt) runs:
#   - gui_forms_build_profile_tests: build_profile() reports the tree's
#     profile and allowances;
#   - gui_forms_high_integrity_refuses_*: a configure of this source with
#     GUI_FORMS_HIGH_INTEGRITY and a contradicting setting, or an allowance
#     without the option, stops before anything is built, naming the setting.
# A high-integrity tree also runs gui_forms_high_integrity_damaged_pack_fails_fast,
# gui_forms_high_integrity_xml_tests and gui_forms_high_integrity_surface
# (below).


add_executable(gui_forms_build_profile_tests tests/build_profile_tests.cpp)
target_link_libraries(gui_forms_build_profile_tests PRIVATE gui_forms_core gui_forms_host_headless)
add_test(NAME gui_forms_build_profile_tests COMMAND gui_forms_build_profile_tests)
set_tests_properties(gui_forms_build_profile_tests PROPERTIES LABELS high_integrity)

# The refusals configure this source in a scratch tree with this tree's
# toolchain. They stop in cmake/HighIntegrity.cmake, before the stx package
# or anything else is built, so each costs a project() call.
set(_gf_high_integrity_refusal_arguments
    "-G${CMAKE_GENERATOR}"
    "-DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
    "-DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}"
    "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}"
    "-DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
    "-DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}")
# The Windows toolchain's own-runtime cache entries: without them the scratch
# configure looks for Visual Studio and stops before the refusal.
foreach(_gf_setting IN ITEMS GUI_FORMS_MSVC_RUNTIME GUI_FORMS_OWN_RUNTIME_SOURCE
                             GUI_FORMS_OWN_RUNTIME_PREFIX GUI_FORMS_LIBCXX_PREFIX)
    if(DEFINED CACHE{${_gf_setting}})
        list(APPEND _gf_high_integrity_refusal_arguments "-D${_gf_setting}=$CACHE{${_gf_setting}}")
    endif()
endforeach()
# Each record: the test's name suffix, the settings it adds, and the text the
# configure must print.
set(_gf_high_integrity_refusals
    "hardening_off|-DGUI_FORMS_HIGH_INTEGRITY=ON,-DGUI_FORMS_HARDENING=OFF|GUI_FORMS_HARDENING=OFF: needs ON"
    "mcp_on|-DGUI_FORMS_HIGH_INTEGRITY=ON,-DGUI_FORMS_MCP=ON|GUI_FORMS_MCP=ON: needs OFF"
    "math_dispatch_on|-DGUI_FORMS_HIGH_INTEGRITY=ON,-DSTXLIB_MATH_DISPATCH=ON|STXLIB_MATH_DISPATCH=ON: needs OFF"
    "crc32c_dispatch_on|-DGUI_FORMS_HIGH_INTEGRITY=ON,-DSTXLIB_CRC32C_DISPATCH=ON|STXLIB_CRC32C_DISPATCH=ON: needs OFF"
    "gallery_on|-DGUI_FORMS_HIGH_INTEGRITY=ON,-DGUI_FORMS_BUILD_GALLERY_MODEL=ON|GUI_FORMS_BUILD_GALLERY_MODEL=ON: needs OFF"
    "allowance_alone|-DGUI_FORMS_HIGH_INTEGRITY=OFF,-DGUI_FORMS_HIGH_INTEGRITY_ALLOW_CLIPBOARD_TEXT=ON|needs GUI_FORMS_HIGH_INTEGRITY=ON")
foreach(_gf_high_integrity_refusal IN LISTS _gf_high_integrity_refusals)
    string(REPLACE "|" ";" _gf_high_integrity_fields "${_gf_high_integrity_refusal}")
    list(GET _gf_high_integrity_fields 0 _gf_high_integrity_suffix)
    list(GET _gf_high_integrity_fields 1 _gf_high_integrity_settings)
    list(GET _gf_high_integrity_fields 2 _gf_high_integrity_expected)
    string(REPLACE "," ";" _gf_high_integrity_settings "${_gf_high_integrity_settings}")
    # A fresh scratch tree each run: the refused settings stay in its cache.
    set(_gf_high_integrity_scratch "${CMAKE_CURRENT_BINARY_DIR}/high-integrity-refusals/${_gf_high_integrity_suffix}")
    add_test(NAME gui_forms_high_integrity_refuses_${_gf_high_integrity_suffix}
        COMMAND "${CMAKE_COMMAND}" --fresh -S "${GUI_FORMS_SOURCE_DIR}" -B "${_gf_high_integrity_scratch}"
            ${_gf_high_integrity_refusal_arguments} ${_gf_high_integrity_settings})
    # PASS_REGULAR_EXPRESSION ignores the exit code; the text appears only on
    # the refusal (a FATAL_ERROR), so it proves the configure stopped there.
    set_tests_properties(gui_forms_high_integrity_refuses_${_gf_high_integrity_suffix} PROPERTIES
        LABELS high_integrity
        PASS_REGULAR_EXPRESSION "${_gf_high_integrity_expected}"
        TIMEOUT 60)
endforeach()

if(NOT GUI_FORMS_HIGH_INTEGRITY)
    return()
endif()

# A font pack that does not open fails fast (record_pack_refusal in
# src/core/resources/fonts/bundled_font_set.cpp); the test reaches the set's
# private header. The abort is a signal on POSIX, so the mode runs through
# cmake/expect_fail_fast.cmake.
target_include_directories(gui_forms_build_profile_tests PRIVATE
    ${GUI_FORMS_SOURCE_DIR}/src/core/resources/fonts)
add_test(NAME gui_forms_high_integrity_damaged_pack_fails_fast
    COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:gui_forms_build_profile_tests> -DMODE=damaged_pack
            "-DEXPECTED=fonts\\.bundled_pack"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/expect_fail_fast.cmake)
set_tests_properties(gui_forms_high_integrity_damaged_pack_fails_fast PROPERTIES LABELS high_integrity)

# The XML readers and writers in their fixed storage (gui_forms
# src/core/xml/xml_document, set up once and never grown): each reader's
# storage reached exactly and exceeded by one with the storage refusal's
# name, a held storage refusing a second read, a writer's block at its
# capacity and one past it, and dock layout and locale round trips through
# the bounded writers (the dock one byte for byte with the ordinary
# writer's fixture). The test reaches the internal xml_document.hpp.
add_executable(gui_forms_high_integrity_xml_tests tests/high_integrity_xml_tests.cpp)
target_link_libraries(gui_forms_high_integrity_xml_tests PRIVATE gui_forms_core gui_forms_host_headless)
target_include_directories(gui_forms_high_integrity_xml_tests PRIVATE
    ${GUI_FORMS_SOURCE_DIR}/src/core/xml/xml_document)
add_test(NAME gui_forms_high_integrity_xml_tests COMMAND gui_forms_high_integrity_xml_tests)
set_tests_properties(gui_forms_high_integrity_xml_tests PROPERTIES LABELS high_integrity)

# The object surface (gui_forms_high_integrity_surface), checked on a linked
# program (owner, 2026-11-16: a high-integrity build holds exactly what the
# program uses): tests/high_integrity_example (gui_forms' examples/high_integrity
# until STXC audit J5), an application with its embedded
# theme and two stock controls on the native host, linked as a shipped
# program is (Release, static, dead stripping; cmake/HighIntegrity.cmake).
# What it reaches is in it; what it does not reach is stripped. The test
# fails when the program defines or imports a symbol of
# manifests/high_integrity/absent_symbols.txt (cmake/CheckSystemImports.cmake
# with FORBIDDEN): an environment read, a user-locale read, a theme request
# from the arguments, or an entry the configuration compiles out. The text
# stack (STXlib's) and the C++ runtime are inside the program too, so a getenv
# they make fails it as well (as HarfBuzz's HB_OPTIONS and FreeType's
# FREETYPE_PROPERTIES did, until they left on 2026-11-16).
# The same proof, as a component file for template_harness's
# check_object_surface.py, is manifests/high_integrity/object_surface/gui_forms.toml.
set(_gf_high_integrity_binaries "")
if(TARGET gui_forms_application)
    add_executable(gui_forms_high_integrity_example ${CMAKE_CURRENT_SOURCE_DIR}/tests/high_integrity_example/high_integrity_example.cpp)
    target_compile_features(gui_forms_high_integrity_example PRIVATE cxx_std_20)
    target_link_libraries(gui_forms_high_integrity_example PRIVATE gui_forms_application)
    gui_forms_add_theme(gui_forms_high_integrity_example ${CMAKE_CURRENT_SOURCE_DIR}/tests/high_integrity_example/theme
                        FUNCTION high_integrity_example_theme NAMESPACE high_integrity_example)
    set(_gf_high_integrity_binaries "$<TARGET_FILE:gui_forms_high_integrity_example>")
endif()
# The list the test reads: absent_symbols.txt, and the clipboard text
# entries unless the build keeps that allowance.
file(READ "${GUI_FORMS_SOURCE_DIR}/manifests/high_integrity/absent_symbols.txt" _gf_high_integrity_absent)
if(NOT GUI_FORMS_HIGH_INTEGRITY_ALLOW_CLIPBOARD_TEXT)
    file(READ "${GUI_FORMS_SOURCE_DIR}/manifests/high_integrity/absent_clipboard_text.txt"
         _gf_high_integrity_clipboard_text)
    string(APPEND _gf_high_integrity_absent "${_gf_high_integrity_clipboard_text}")
endif()
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/high_integrity_absent_symbols.txt" "${_gf_high_integrity_absent}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${GUI_FORMS_SOURCE_DIR}/manifests/high_integrity/absent_symbols.txt"
    "${GUI_FORMS_SOURCE_DIR}/manifests/high_integrity/absent_clipboard_text.txt")
if(NOT _gf_high_integrity_binaries STREQUAL "")
    add_test(NAME gui_forms_high_integrity_surface
        COMMAND "${CMAKE_COMMAND}" "-DTOOL_NM=${CMAKE_NM}" "-DTOOL_OBJDUMP=${CMAKE_OBJDUMP}"
            "-DBINARIES=${_gf_high_integrity_binaries}"
            "-DFORBIDDEN=${CMAKE_CURRENT_BINARY_DIR}/high_integrity_absent_symbols.txt"
            -P "${GUI_FORMS_SOURCE_DIR}/cmake/CheckSystemImports.cmake")
    set_tests_properties(gui_forms_high_integrity_surface PROPERTIES LABELS high_integrity TIMEOUT 60)
endif()
