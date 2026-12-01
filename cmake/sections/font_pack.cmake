# The stx package's tool; in a cross build the host's (gui_forms
# cmake/HostTools.cmake), which runs here and reads the target's pack.
set(_gf_fontpack_tool stx_fontpack::tool)
if(COMMAND gui_forms_host_tool_for)
    gui_forms_host_tool_for(_gf_fontpack_tool stx_fontpack::tool)
endif()
set(_gf_fontpack_tool_file $<TARGET_FILE:${_gf_fontpack_tool}>)
add_test(NAME gui_forms_font_pack_round_trip
         COMMAND ${_gf_fontpack_tool_file} verify ${GUI_FORMS_FONT_PACK} ${GUI_FORMS_FONT_PACK_FACES})
