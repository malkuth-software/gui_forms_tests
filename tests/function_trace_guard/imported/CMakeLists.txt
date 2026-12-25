# A subdirectory of the function trace guard's cases that imports a target
# without GLOBAL, as find_package(Git) imports Git::Git: the target is
# visible here and below, never in the directory that runs the guard.
add_library(Sub::Imported INTERFACE IMPORTED)
set_target_properties(Sub::Imported PROPERTIES INTERFACE_COMPILE_DEFINITIONS SUB_IMPORTED=1)
add_library(user STATIC plain.cpp)
set_source_files_properties(plain.cpp PROPERTIES GENERATED TRUE)
target_link_libraries(user PRIVATE Sub::Imported)
if(GUARD_CASE STREQUAL "imported_subdirectory")
    # Traced, with the runtime, beside the unseen import.
    target_compile_options(user PRIVATE "$<$<COMPILE_LANGUAGE:CXX,OBJCXX>:-fstx-trace>")
    target_link_libraries(user PUBLIC stxlib::boundary)
endif()
