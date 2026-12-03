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
set(_gf_installed_sdk_consumer OFF)
set(_gf_installed_paint_consumer OFF)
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
        # Registered with the other installed consumers, sharing their one
        # configure (cmake/sections/installed_consumers.cmake): the run builds
        # tests/sdk_consumer's directory of that tree through
        # tools/sdk_consumer_link.py --configured, which reports a tree
        # without the text masks or the C ABI library as skipped (77).
        set(_gf_installed_sdk_consumer ON)
    endif()
    # The paint contract consumer (tests/paint_contract_consumer; gui_forms'
    # examples/paint_contract until STXC audit J5, run only by hand through
    # tools/verify_install.py): its own project against the installed
    # prefix, with the Controls and Drawing components, configured as this
    # tree was, built and run (cmake/sections/installed_consumers.cmake).
    set(_gf_installed_paint_consumer ON)
endif()
