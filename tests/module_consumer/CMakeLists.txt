# The `import gui_forms;` consumer, built as its own project against an SDK
# installed with GUI_FORMS_BUILD_MODULE (gui_forms cmake/Module.cmake). It
# was gui_forms' examples/module_consumer until STXC audit J5, built by
# nothing in CI; cmake/sections/module.cmake now runs it against the test
# cache's installed prefix. Needs CMake 3.28 or later with Ninja.
cmake_minimum_required(VERSION 3.28)
project(GUIFormsModuleConsumer LANGUAGES CXX)
# ISO C++20, as the module's BMI is compiled (gui_forms cmake/Module.cmake):
# Clang refuses to import it into a gnu++20 unit, CMake's default.
set(CMAKE_CXX_EXTENSIONS OFF)
find_package(GUIForms 1.0 CONFIG REQUIRED COMPONENTS Controls)
if(NOT TARGET GUIForms::Module)
    message(FATAL_ERROR "the SDK at ${CMAKE_PREFIX_PATH} has no GUIForms::Module (built without GUI_FORMS_BUILD_MODULE)")
endif()
add_executable(gui_forms_module_consumer main.cpp)
target_compile_features(gui_forms_module_consumer PRIVATE cxx_std_20)
target_link_libraries(gui_forms_module_consumer PRIVATE GUIForms::Module)
set_target_properties(gui_forms_module_consumer PROPERTIES CXX_SCAN_FOR_MODULES ON)
enable_testing()
add_test(NAME gui_forms_module_consumer COMMAND gui_forms_module_consumer)
