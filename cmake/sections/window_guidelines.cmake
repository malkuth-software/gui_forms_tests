# Rendered text contrast over the Gallery (gui-study item 16): the stock
# theme, light and dark, every walked page of the Gallery's two programs
# drawn through the offscreen raster and checked with check_text_contrast, in
# the Gallery walks' page shards
# (cmake/GalleryWalkShards.cmake), each under the suite's 60 s cap. The
# off-tree shard has no second window and skips.
if(TARGET gui_forms_skia AND TARGET gui_forms_gallery_controls)
    add_executable(gui_forms_window_guideline_gallery_tests tests/window_guideline_gallery_tests.cpp
        ${GUI_FORMS_SOURCE_DIR}/src/runtime/offscreen/offscreen_raster_create.cpp
        $<TARGET_OBJECTS:gui_forms_sealed_pages_objects>)
    gui_forms_test_paths(gui_forms_window_guideline_gallery_tests GUI_FORMS_SOURCE
        GUI_FORMS_TEST_FONT_DIR assets/fonts)
    target_include_directories(gui_forms_window_guideline_gallery_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(gui_forms_window_guideline_gallery_tests PRIVATE gui_forms_gallery_controls gui_forms_skia)
    gui_forms_add_gallery_walk_shards(gui_forms_window_guideline_gallery_tests PROGRAM controls SECOND off-tree
        COMMAND $<TARGET_FILE:gui_forms_window_guideline_gallery_tests>)
    gui_forms_add_graphics_walk_program(gui_forms_window_guideline_graphics_tests
        gui_forms_window_guideline_gallery_tests)
    gui_forms_add_gallery_walk_shards(gui_forms_window_guideline_graphics_tests PROGRAM graphics
        COMMAND $<TARGET_FILE:gui_forms_window_guideline_graphics_tests>)
endif()
