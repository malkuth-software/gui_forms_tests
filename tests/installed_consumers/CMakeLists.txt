# The installed-SDK consumers (tests/module_consumer, tests/sdk_consumer and
# tests/paint_contract_consumer) as one project, so their three tests share
# one configure (cmake/sections/installed_consumers.cmake): the compiler
# checks and the package search run once, in the fixture
# gui_forms_installed_consumers_configure, and each test then builds only its
# own directory (Ninja's <directory>/all) and runs its tests.
#
#   GUI_FORMS_INSTALLED_CONSUMERS  the consumers' directory names, separated
#                                  by commas (module_consumer,
#                                  paint_contract_consumer, sdk_consumer)
#
# Each consumer stays a project of its own that also builds alone
# (tools/verify_install.py, tools/sdk_consumer_link.py --prefix).
cmake_minimum_required(VERSION 3.25)
project(GUIFormsInstalledConsumers LANGUAGES CXX)
set(GUI_FORMS_INSTALLED_CONSUMERS "" CACHE STRING "The consumers to add, by directory name, comma-separated")
string(REPLACE "," ";" _gf_consumers "${GUI_FORMS_INSTALLED_CONSUMERS}")
if(NOT _gf_consumers)
    message(FATAL_ERROR "GUI_FORMS_INSTALLED_CONSUMERS names no consumer")
endif()
# Found once here, with every installed target, so the consumers' own
# find_package calls see the targets already imported and search nothing.
find_package(GUIForms 1.0 CONFIG REQUIRED)
enable_testing()
foreach(_gf_consumer IN LISTS _gf_consumers)
    if(NOT _gf_consumer MATCHES "^(module_consumer|paint_contract_consumer|sdk_consumer)$")
        message(FATAL_ERROR "GUI_FORMS_INSTALLED_CONSUMERS: no consumer named ${_gf_consumer}")
    endif()
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../${_gf_consumer}" "${_gf_consumer}")
endforeach()
