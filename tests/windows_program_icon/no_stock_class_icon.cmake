# Fails when a GUI.Forms Windows source names Windows' generic application
# icon outside windows_program_icon.hpp, the one place that falls back to
# it: a window class registered with IDI_APPLICATION shows the generic icon
# in the title bar, taskbar and Alt+Tab even though the executable carries
# its own (gui_forms_application_identity).
#   cmake -DSOURCE=<gui_forms source> -P no_stock_class_icon.cmake
file(GLOB_RECURSE sources "${SOURCE}/src/surface/windows/*.cpp" "${SOURCE}/src/surface/windows/*.hpp"
     "${SOURCE}/src/surface/windows/*.inc" "${SOURCE}/src/host/windows/*.cpp" "${SOURCE}/src/host/windows/*.hpp")
set(found "")
foreach(source IN LISTS sources)
    get_filename_component(name "${source}" NAME)
    if(name STREQUAL "windows_program_icon.hpp")
        continue()
    endif()
    file(STRINGS "${source}" lines REGEX "IDI_APPLICATION")
    if(lines)
        list(APPEND found "${source}")
    endif()
endforeach()
if(found)
    string(REPLACE ";" "\n  " listed "${found}")
    message(FATAL_ERROR "Windows' generic icon is named outside windows_program_icon.hpp; take the program's icon "
                        "through fill_program_class_icons:\n  ${listed}")
endif()
message(STATUS "no window class names Windows' generic icon")
