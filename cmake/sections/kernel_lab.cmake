# The kernel lab (lab/kernel_lab, README.md there is the brief): one proof
# program per stx_skia kernel file. Each compiles that one kernel file from
# an stx_skia source tree beside one proof file, and links the frozen base:
# the test cache's GUI.Forms and stx_skia libraries. The fresh kernel object
# is linked before the archives, so its definitions stand in for the
# archive's member of the same file; the rest of the base is unchanged.
# Measurement programs run by hand on a corpus, not tests: no CTest entry.
option(GUI_FORMS_BUILD_KERNEL_LAB "Build the lab/kernel_lab proof programs" OFF)
if(GUI_FORMS_BUILD_KERNEL_LAB)
    set(GUI_FORMS_KERNEL_LAB_BASE "${GUI_FORMS_TEST_CACHE}" CACHE PATH
        "The frozen base the kernel lab links: an unpacked test cache, the configured GUI_FORMS_TEST_CACHE")
    set(GUI_FORMS_KERNEL_LAB_STX_SKIA_SOURCE "" CACHE PATH
        "The stx_skia source tree whose kernel files the lab compiles (its src/, include/ and skia/)")
    get_filename_component(_gf_lab_base "${GUI_FORMS_KERNEL_LAB_BASE}" REALPATH)
    get_filename_component(_gf_lab_cache "${GUI_FORMS_TEST_CACHE}" REALPATH)
    if(NOT _gf_lab_base STREQUAL _gf_lab_cache)
        message(FATAL_ERROR "GUI_FORMS_KERNEL_LAB_BASE must be the configured test cache "
                            "(\"${GUI_FORMS_TEST_CACHE}\"): one configure links one base")
    endif()
    if(NOT EXISTS "${GUI_FORMS_KERNEL_LAB_STX_SKIA_SOURCE}/src/generator_kernels.cpp"
       OR NOT EXISTS "${GUI_FORMS_KERNEL_LAB_STX_SKIA_SOURCE}/src/blit_kernels.cpp")
        message(FATAL_ERROR "GUI_FORMS_KERNEL_LAB_STX_SKIA_SOURCE must name an stx_skia source tree "
                            "with src/generator_kernels.cpp and src/blit_kernels.cpp; it is "
                            "\"${GUI_FORMS_KERNEL_LAB_STX_SKIA_SOURCE}\"")
    endif()
    if(NOT TARGET gui_forms_skia OR NOT TARGET stx_skia::stx_skia)
        message(FATAL_ERROR "The kernel lab requires a test cache with Skia and stx_skia")
    endif()
    message(STATUS "Kernel lab: base ${_gf_tests_cache_commit}, kernels from ${GUI_FORMS_KERNEL_LAB_STX_SKIA_SOURCE}")

    # gui_forms_kernel_lab_proof(<proof> <kernel file> [<kernel file>...]):
    # the proof program lab/kernel_lab/<proof>.cpp with stx_skia's
    # src/<kernel file>, compiled as stx_skia compiles it. A kernel file the
    # base's archive lacks, or one whose kernels call another edited file's
    # (the painter kinds' kernels call the generators and blitters), names
    # those files after it, compiled the same way.
    function(gui_forms_kernel_lab_proof proof kernel)
        set(kernel_sources "")
        foreach(file IN ITEMS ${kernel} ${ARGN})
            list(APPEND kernel_sources "${GUI_FORMS_KERNEL_LAB_STX_SKIA_SOURCE}/src/${file}")
        endforeach()
        add_executable(${proof} lab/kernel_lab/${proof}.cpp ${kernel_sources})
        # The edited tree's headers first, so the kernel and the proof see one
        # declaration of its types (headers must stay as the base's: the lab
        # edits a kernel file, not its interface).
        target_include_directories(${proof} BEFORE PRIVATE
            "${GUI_FORMS_KERNEL_LAB_STX_SKIA_SOURCE}/include"
            "${GUI_FORMS_KERNEL_LAB_STX_SKIA_SOURCE}/skia")
        target_include_directories(${proof} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/lab/kernel_lab)
        set_source_files_properties(${kernel_sources} TARGET_DIRECTORY ${proof} PROPERTIES
            COMPILE_DEFINITIONS "SKIA_IMPLEMENTATION=1;SK_ENABLE_PRECOMPILE;SKCMS_DISABLE_HSW;SKCMS_DISABLE_SKX;STX_SKIA_SIMD_TIERS"
            COMPILE_OPTIONS "-ffp-contract=off;-fno-exceptions;-fno-rtti;-fvisibility=hidden;-fvisibility-inlines-hidden;-Wno-attributes")
        target_compile_definitions(${proof} PRIVATE
            GUI_FORMS_KERNEL_LAB_BASE_COMMIT="${_gf_tests_cache_commit}")
        # The base's public definitions (SK_DISABLE_TRACING, SK_GAMMA_APPLY_TO_A8,
        # SK_R32_SHIFT=16, SK_DISABLE_EFFECT_DESERIALIZATION) come with stx_skia.
        target_link_libraries(${proof} PRIVATE gui_forms_controls gui_forms_skia stx_skia::stx_skia)
    endfunction()

    gui_forms_kernel_lab_proof(blit_proof blit_kernels.cpp)
    gui_forms_kernel_lab_proof(rrect_proof generator_kernels.cpp)
    gui_forms_kernel_lab_proof(line_proof generator_kernels.cpp)
    gui_forms_kernel_lab_proof(path_proof generator_kernels.cpp)
    # The painter kinds (painter_cases.hpp): each proof draws its own items
    # with the old painter, so it links gui_forms_skia's SkiaRaster too.
    gui_forms_kernel_lab_proof(gradient_proof gradient_kernels.cpp generator_kernels.cpp blit_kernels.cpp)
    gui_forms_kernel_lab_proof(shadow_proof shadow_kernels.cpp generator_kernels.cpp blit_kernels.cpp)
    gui_forms_kernel_lab_proof(glyph_proof glyph_kernels.cpp blit_kernels.cpp)
    gui_forms_kernel_lab_proof(composite_proof blit_kernels.cpp)

    # The split (corpus_split.hpp): one file per kind beside the corpus, so
    # each proof reads only its kinds. No kernel is compiled into it.
    add_executable(corpus_split lab/kernel_lab/corpus_split.cpp)
    target_include_directories(corpus_split PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/lab/kernel_lab)
    target_compile_definitions(corpus_split PRIVATE GUI_FORMS_KERNEL_LAB_BASE_COMMIT="${_gf_tests_cache_commit}")
    target_link_libraries(corpus_split PRIVATE gui_forms_controls)
endif()
