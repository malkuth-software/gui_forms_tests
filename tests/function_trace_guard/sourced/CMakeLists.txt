# A subdirectory of the function trace guard's cases: one source file traced
# by its own property, in a target the guard reads from the directory above.
add_library(sourced STATIC sourced.cpp)
set_source_files_properties(sourced.cpp PROPERTIES GENERATED TRUE COMPILE_OPTIONS -fstx-trace)
