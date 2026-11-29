# Checks the compile options an installed SDK exports for compiling the
# gui_forms module's interface unit (IMPORTED_CXX_MODULES_COMPILE_OPTIONS,
# which CMake's install export copies from the module target's own options,
# private ones included). A consumer compiles the interface unit with them,
# so GUI.Forms' own build policy must stay out (gui_forms cmake/Module.cmake,
# STXC audit J5): an exported -Werror made the consumer's BMI compile fail
# on a flag CMake itself passes (Clang's "argument unused during
# compilation: '-c'" beside --precompile), and an exported stack protector
# made the BMI differ from the importing units ("stack protector mode
# differs in precompiled file"). Run with cmake -P:
#
#   -DCONSUMER_PREFIX=<prefix>   the installed SDK (a test cache's prefix/)
if(NOT DEFINED CONSUMER_PREFIX OR NOT IS_DIRECTORY "${CONSUMER_PREFIX}/lib/cmake/GUIForms")
    message(FATAL_ERROR "check_module_export_options.cmake: no lib/cmake/GUIForms under '${CONSUMER_PREFIX}'")
endif()
file(GLOB_RECURSE _gf_export_files "${CONSUMER_PREFIX}/lib/cmake/GUIForms/*.cmake")
set(_gf_module_properties 0)
set(_gf_failures "")
foreach(_gf_file IN LISTS _gf_export_files)
    file(READ "${_gf_file}" _gf_text)
    string(REGEX MATCHALL "IMPORTED_CXX_MODULES_[A-Z_]+" _gf_found "${_gf_text}")
    list(LENGTH _gf_found _gf_count)
    math(EXPR _gf_module_properties "${_gf_module_properties} + ${_gf_count}")
    # Each property's value runs to the closing parenthesis of its
    # set_target_properties or set_property call; the options themselves
    # hold none.
    string(REGEX MATCHALL "IMPORTED_CXX_MODULES_COMPILE_OPTIONS[^)]*" _gf_options "${_gf_text}")
    foreach(_gf_value IN LISTS _gf_options)
        foreach(_gf_pattern IN ITEMS "-Werror" "-Wall([^a-z-]|$)" "-Wextra([^a-z-]|$)" "-Wno-error="
                                     "-fstack-protector" "_FORTIFY_SOURCE" "-fcf-protection"
                                     "-mbranch-protection" "-mguard=" "-cfguard" "-ffp-contract")
            if(_gf_value MATCHES "${_gf_pattern}")
                string(APPEND _gf_failures "\n  ${_gf_file}: matches ${_gf_pattern}: ${_gf_value}")
            endif()
        endforeach()
    endforeach()
endforeach()
if(_gf_module_properties EQUAL 0)
    message(FATAL_ERROR "no IMPORTED_CXX_MODULES_ property in ${CONSUMER_PREFIX}/lib/cmake/GUIForms (was the SDK built with GUI_FORMS_BUILD_MODULE?)")
endif()
if(NOT _gf_failures STREQUAL "")
    message(FATAL_ERROR "the installed module exports GUI.Forms' own warning, hardening or arithmetic options to its consumers:${_gf_failures}")
endif()
message(STATUS "the installed module's ${_gf_module_properties} IMPORTED_CXX_MODULES_ properties carry none of GUI.Forms' build options")
