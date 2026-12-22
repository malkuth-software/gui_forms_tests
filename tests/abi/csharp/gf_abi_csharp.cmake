# The C# interop's tests, one step per ctest test (cmake -P from ctest):
#
#   MODE=build_interop  checks the generated C# is current and builds the
#                       interop's test program (gui_forms_abi_csharp_build,
#                       the fixture gf_abi_csharp_interop);
#   MODE=run_interop    runs it against the built library
#                       (gui_forms_abi_csharp);
#   MODE=run_window     runs its checks that need a running window
#                       (gui_forms_abi_csharp_window);
#   MODE=build_forms    builds the class tables' test program: GuiForms.Forms,
#                       its source generator and the generated hook cases
#                       (gui_forms_abi_csharp_forms_build, the fixture
#                       gf_abi_csharp_forms);
#   MODE=run_forms      runs it (gui_forms_abi_csharp_forms).
#
# The builds are offline with the .NET SDK (an empty package source, no
# package references). Each program has its own obj/ and bin/ under WORK_DIR,
# so the two builds run side by side and a rerun is incremental. Until
# gui_forms_tests#11 one test built and ran both in turn and took 50.5 s on
# the Windows runner, then 60 s, the per-test cap; the class tables'
# staleness check it also ran is gui_forms_abi_class_tables_current.
#
# Every mode skips (the tests' SKIP_REGULAR_EXPRESSION) with a notice when
# the host has no .NET SDK of version 10 or later, or in an AddressSanitizer
# tree: nothing is downloaded or installed.
#
# Inputs (-D): MODE, DOTNET (the dotnet program, or a -NOTFOUND value),
# PYTHON, SANITIZED, SOURCE_DIR (this gui_forms_tests checkout: the C# test
# projects), GUI_FORMS_DIR (the test cache's GUI.Forms source: the binding
# tools, which stayed in GUI.Forms), LIBRARY_DIR (the directory holding the
# DLL and the libraries it loads), WORK_DIR (scratch: each program's obj/ and
# bin/, and the empty package source).
foreach(required MODE PYTHON SOURCE_DIR GUI_FORMS_DIR LIBRARY_DIR WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "gf_abi_csharp: ${required} is not set")
    endif()
endforeach()

set(program_arguments "")
if(MODE STREQUAL "run_window")
    set(program_arguments window)
endif()
if(MODE STREQUAL "build_interop" OR MODE STREQUAL "run_interop" OR MODE STREQUAL "run_window")
    set(program GuiForms.Interop.Tests)
    set(program_dir "${WORK_DIR}/interop")
elseif(MODE STREQUAL "build_forms" OR MODE STREQUAL "run_forms")
    set(program GuiForms.Forms.Tests)
    set(program_dir "${WORK_DIR}/forms")
else()
    message(FATAL_ERROR "gf_abi_csharp: unknown MODE ${MODE}")
endif()

if(SANITIZED)
    message(STATUS "gui_forms_abi_csharp: SKIPPED: ASan runtime is dlopen'ed into dotnet; "
                   "interceptors unavailable; C# runs in the plain tree")
    return()
endif()

# The host's SDKs: one of major 10 or later builds the net10.0 projects.
set(sdk_found FALSE)
set(sdk_list "")
if(DOTNET AND EXISTS "${DOTNET}")
    execute_process(COMMAND "${DOTNET}" --list-sdks OUTPUT_VARIABLE sdk_list ERROR_QUIET)
    string(REPLACE "\n" ";" sdk_lines "${sdk_list}")
    foreach(sdk_line IN LISTS sdk_lines)
        if(sdk_line MATCHES "^([0-9]+)\\.")
            if(CMAKE_MATCH_1 GREATER_EQUAL 10)
                set(sdk_found TRUE)
            endif()
        endif()
    endforeach()
endif()
if(NOT sdk_found)
    string(STRIP "${sdk_list}" sdk_list)
    if(sdk_list STREQUAL "")
        set(sdk_list "none")
    endif()
    message(STATUS "gui_forms_abi_csharp: SKIPPED: no .NET SDK 10 or later on this host (found: ${sdk_list}); "
                   "nothing is downloaded or installed")
    return()
endif()

# No first-run work, telemetry, workload update check or logo in any dotnet
# call; MSBuild nodes end with the build instead of lingering for reuse.
set(ENV{DOTNET_CLI_TELEMETRY_OPTOUT} 1)
set(ENV{DOTNET_NOLOGO} 1)
set(ENV{DOTNET_SKIP_FIRST_TIME_EXPERIENCE} 1)
set(ENV{DOTNET_CLI_WORKLOAD_UPDATE_NOTIFY_DISABLE} 1)
set(ENV{DOTNET_GENERATE_ASPNET_CERTIFICATE} false)
set(ENV{MSBUILDDISABLENODEREUSE} 1)
set(ENV{NUGET_XMLDOC_MODE} skip)

if(MODE MATCHES "^build_")
    if(MODE STREQUAL "build_interop")
        execute_process(COMMAND "${PYTHON}" -B "${GUI_FORMS_DIR}/tools/abi_bindings.py" csharp --check
                        RESULT_VARIABLE check_result)
        if(NOT check_result EQUAL 0)
            message(FATAL_ERROR "gf_abi_csharp: the generated C# is stale")
        endif()
    endif()
    file(MAKE_DIRECTORY "${WORK_DIR}/empty_source")
    # Quiet verbosity still prints every error and warning; the compiler
    # server (shared compilation, the default) serves both builds.
    execute_process(
        COMMAND "${DOTNET}" build "${SOURCE_DIR}/tests/abi/csharp/${program}/${program}.csproj"
            --nologo --verbosity quiet --configuration Release
            --source "${WORK_DIR}/empty_source" --output "${program_dir}/bin"
            -nodeReuse:false
            -p:GfIntermediateRoot=${program_dir}/obj
            -p:GuiFormsDir=${GUI_FORMS_DIR}
        RESULT_VARIABLE build_result OUTPUT_VARIABLE build_output ERROR_VARIABLE build_output)
    if(NOT build_result EQUAL 0)
        message(FATAL_ERROR "gf_abi_csharp: the ${program} build failed:\n${build_output}")
    endif()
    message(STATUS "gf_abi_csharp: built ${program_dir}/bin/${program}.dll")
    return()
endif()

set(program_dll "${program_dir}/bin/${program}.dll")
if(NOT EXISTS "${program_dll}")
    message(FATAL_ERROR "gf_abi_csharp: ${program_dll} is absent; its build test (FIXTURES_SETUP) builds it")
endif()
file(TO_NATIVE_PATH "${LIBRARY_DIR}" library_native)
if(WIN32)
    set(ENV{PATH} "${library_native};$ENV{PATH}")
elseif(APPLE)
    set(ENV{DYLD_LIBRARY_PATH} "${library_native}:$ENV{DYLD_LIBRARY_PATH}")
else()
    set(ENV{LD_LIBRARY_PATH} "${library_native}:$ENV{LD_LIBRARY_PATH}")
endif()
execute_process(COMMAND "${DOTNET}" "${program_dll}" ${program_arguments}
                RESULT_VARIABLE run_result OUTPUT_VARIABLE run_output ERROR_VARIABLE run_output)
message(STATUS "${run_output}")
if(NOT run_result EQUAL 0)
    message(FATAL_ERROR "gf_abi_csharp: the ${program} checks failed (${run_result})")
endif()
