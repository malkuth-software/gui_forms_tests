# Runs a macOS test bundle through LaunchServices (`open`) so that it is an
# activated application whose window can become key. A process started
# directly from a shell outside the console session (ssh, some CI agents)
# cannot activate and receives no keyboard focus.
#
# `open -W` waits for the program but does not return its exit status, and it
# does not pass the caller's environment on. The sanitizer options are
# forwarded with --env, and the run passes only when the program's last
# output line is "failures=0" and its standard error holds no sanitizer
# report.
#
# Inputs: BUNDLE, the .app directory; OUTPUT_DIRECTORY, where the program's
# standard output and error are kept (written first in the temporary
# directory, see below).

if(NOT IS_DIRECTORY "${BUNDLE}")
    message(FATAL_ERROR "Test bundle is missing: ${BUNDLE}")
endif()
get_filename_component(bundle_name "${BUNDLE}" NAME_WE)
set(stdout_file "${OUTPUT_DIRECTORY}/${bundle_name}.stdout.txt")
set(stderr_file "${OUTPUT_DIRECTORY}/${bundle_name}.stderr.txt")
file(REMOVE "${stdout_file}" "${stderr_file}")
# LaunchServices opens --stdout and --stderr for the launched program, which
# macOS refuses on a removable volume (a build tree on an external disk:
# privacy approval per application, error -10810): the program writes into
# a directory on the startup volume, and the files are copied beside the build after.
# The directory is on the startup volume whatever TMPDIR names
# (tests/support/startup_scratch.sh), and the run fails at once where none is.
execute_process(
    COMMAND sh "${CMAKE_CURRENT_LIST_DIR}/../tests/support/startup_scratch.sh" "activated_${bundle_name}"
    OUTPUT_VARIABLE launch_directory
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_VARIABLE scratch_error
    RESULT_VARIABLE scratch_result)
if(NOT scratch_result EQUAL 0 OR NOT IS_DIRECTORY "${launch_directory}")
    message(FATAL_ERROR "no directory on the startup volume for ${bundle_name}: ${scratch_error}")
endif()
set(launch_stdout "${launch_directory}/stdout.txt")
set(launch_stderr "${launch_directory}/stderr.txt")

# Files the program leaves behind (handoff_probe::beside_bundle, such as the
# focus probe's captures) go to GUI_FORMS_PROBE_FILES in the same directory,
# and are copied beside the bundle after: a copy by the program itself would
# be the refused write.
set(launch_files "${launch_directory}/files")
file(MAKE_DIRECTORY "${launch_files}")

# The bundle runs from a copy on the startup volume: from a removable volume
# macOS asks a privacy approval of every newly built application, and the
# test waits on the prompt until it times out (tests/support/local_bundle.sh).
execute_process(
    COMMAND sh "${CMAKE_CURRENT_LIST_DIR}/../tests/support/local_bundle.sh" "${BUNDLE}"
    OUTPUT_VARIABLE launch_bundle
    OUTPUT_STRIP_TRAILING_WHITESPACE
    RESULT_VARIABLE copy_result)
if(NOT copy_result EQUAL 0 OR NOT IS_DIRECTORY "${launch_bundle}")
    file(REMOVE_RECURSE "${launch_directory}")
    message(FATAL_ERROR "could not copy ${BUNDLE} to the startup volume")
endif()
get_filename_component(launch_bundle_directory "${launch_bundle}" DIRECTORY)

set(open_arguments -W -n --stdout "${launch_stdout}" --stderr "${launch_stderr}"
    --env "GUI_FORMS_PROBE_FILES=${launch_files}")
foreach(variable IN ITEMS ASAN_OPTIONS UBSAN_OPTIONS LSAN_OPTIONS)
    if(DEFINED ENV{${variable}})
        list(APPEND open_arguments --env "${variable}=$ENV{${variable}}")
    endif()
endforeach()

execute_process(
    COMMAND open ${open_arguments} "${launch_bundle}"
    RESULT_VARIABLE open_result
    TIMEOUT 120)

foreach(stream IN ITEMS stdout stderr)
    if(EXISTS "${launch_directory}/${stream}.txt")
        file(COPY_FILE "${launch_directory}/${stream}.txt" "${OUTPUT_DIRECTORY}/${bundle_name}.${stream}.txt")
    endif()
endforeach()
file(GLOB launch_kept LIST_DIRECTORIES true "${launch_files}/*")
if(launch_kept)
    get_filename_component(bundle_parent "${BUNDLE}" DIRECTORY)
    file(COPY ${launch_kept} DESTINATION "${bundle_parent}")
endif()
file(REMOVE_RECURSE "${launch_directory}" "${launch_bundle_directory}")
set(program_output "")
set(program_errors "")
if(EXISTS "${stdout_file}")
    file(READ "${stdout_file}" program_output)
endif()
if(EXISTS "${stderr_file}")
    file(READ "${stderr_file}" program_errors)
endif()
message("${program_output}")
if(NOT program_errors STREQUAL "")
    message("${program_errors}")
endif()

if(NOT open_result EQUAL 0)
    message(FATAL_ERROR "open failed for ${BUNDLE}: ${open_result}")
endif()
if(program_errors MATCHES "Sanitizer|runtime error")
    message(FATAL_ERROR "${bundle_name} reported a sanitizer finding")
endif()
if(NOT program_output MATCHES "\nfailures=0\n$")
    message(FATAL_ERROR "${bundle_name} did not finish with failures=0")
endif()
