# GUI.Forms tests

The tests of [GUI.Forms](https://github.com/malkuth-software/gui_forms), kept
apart from the library (owner, 2026-10-29 and 2026-11-17) so that a test edit
recompiles that test and nothing of the toolkit.

The tests never compile GUI.Forms. They build against a **test cache**: one
archive per gui_forms commit and platform, packed by gui_forms'
`tools/test_cache.py` and published by gui_forms CI to the prerelease
`test-cache-<commit>`. It holds the installed SDK, the gui_forms tree at that
commit (public and private headers, assets, the CMake modules and tools the
tests call), every library, object library and program the tree built, and a
loader that defines each of them as an imported target of the same name.
[`gui_forms.lock`](gui_forms.lock) names the commit and each archive's SHA-256.

## Running

Prerequisites are those of gui_forms (CMake 3.25+, Ninja, LLVM 23.1 with the
static runtime `GUI_FORMS_LLVM_RUNTIME` names, Python 3.12+). CI and a local
run use the same entry point:

```sh
python3 tools/ci_tests.py                    # fetch the pinned cache, build and run everything
python3 tools/ci_tests.py --changed origin/main   # only the test programs a change touched
python3 tools/ci_tests.py --tests 'gui_forms_png_.*'
```

Against a gui_forms tree of your own (a change not yet published):

```sh
# in gui_forms
python3 tools/ci_build.py --test-cache ../caches
# here
python3 tools/ci_tests.py --archive ../caches/gui_forms_test_cache-<platform>.tar.gz --unpinned
```

`--kind sanitize` runs against the sanitize cache (`ci_build.py --sanitize`).

### Building the Windows tests on a Mac

A cache packed from a cross build (Windows x64 configured on a Mac with
gui_forms `tools/own_runtime.py`'s toolchain wrapper) builds the tests too,
but cannot run them. Its form compiler and other build-time tools are
Windows programs, so the tests' generators run those of a native gui_forms
build of the same commit (`GUI_FORMS_HOST_TOOLS_DIR`, gui_forms
`cmake/HostTools.cmake`). The cache records the directory from the cross
build. `GUI_FORMS_HOST_TOOLS_DIR` in the environment replaces it. The
configure stops if a tool it needs is missing there. The cache carries the
cross build's toolchain wrapper (`toolchain/` in the cache). The wrapper
still names the host's clang and lld-link, so build on a machine that has
them where the packing machine did:

```sh
python3 tools/ci_tests.py --platform windows-x64 --archive <cache>.tar.gz --unpinned --no-test
```

### Running the tests on another machine

A test bundle is a folder that runs a build's tests from any directory on any
machine of the build's platform: the programs and shared runners, the DLLs
they load, the build's themes, the fixtures they read from this checkout and
from the cache's gui_forms tree, a manifest of the tests and a runner. Lay it
out after the build, copy it over and run it there:

```sh
cmake --build <build> --target gui_forms_test_bundle      # writes <build>/test_bundle
# or: python3 -B tools/make_test_bundle.py --build <build> --output <folder> --replace
# on the target, in the folder: Windows needs only its own PowerShell
powershell -ExecutionPolicy Bypass -File run_tests.ps1 -LE 'foreground|input_desktop'
python run_tests.py -LE 'foreground|input_desktop'        # hosts with Python
```

The programs find their fixtures in the bundle themselves
(`tests/support/test_paths.hpp`, `cmake/TestPaths.cmake`), so a program may
also be started by hand there. `GUI_FORMS_TEST_ROOT` names a bundle
elsewhere; `GUI_FORMS_TESTS_ROOT`, `GUI_FORMS_SOURCE_DIR` and
`GUI_FORMS_TEST_BUILD_DIR` override one root each. Tests labelled
`foreground` or `input_desktop` need a desktop session (not a service or an
ssh session in session 0). To keep the other tests' windows, and those of the
programs they start, off the interactive desktop, run ctest (or the bundle's
runner) under `tools/desk_run.ps1`: it starts the command on a private
desktop it names at the start, which every descendant inherits; a runner that
only moves its own thread there (SetThreadDesktop) leaves them on the
interactive one. `run_tests.ps1` writes results.csv (exit codes in
hex) and summary.txt, with the WerFault processes left and the WER report
folders that appeared; `run_tests.py` prints the totals and writes a CSV with
`--results`. `-HostCommands`
(`--host-commands`) also runs the CMake and Python tests when those programs
are on PATH.

### Cross-compiled on one machine, run on another

CI's linux-arm64 tests run on our own machines when the organization names
them (`.github/workflows/tests.yml`, its header): the Linux build host
cross-compiles and packs, the arm64 test host, which never compiles, runs
ctest over the pack. The pack (`tools/run_pack.py`) is the build tree
without objects, the unpacked cache without archives, and the selection;
it runs only on its platform, at its revision and at the same checkout path,
since the tests' CTest files name absolute paths (both runners keep the
workspace at one path). A test bundle (above) runs anywhere, one test at a
time; a pack runs ctest itself, in parallel, under the watchdog.

```sh
# on the build host (needs the linux-arm64 sysroot and runtime, and the
# linux-x64 cache's build-time tools in GUI_FORMS_HOST_TOOLS_DIR)
python3 tools/ci_tests.py --platform linux-arm64 --cross-pack .ci/tests-run-pack.tar.gz
# on the test host, in a checkout at the same path and commit
python3 tools/ci_tests.py --run-pack .ci/tests-run-pack.tar.gz
```

## Moving the pin

```sh
python3 tools/update_lock.py <gui_forms commit>
```

copies the published digests into `gui_forms.lock`. A pin moves when a
gui_forms change the tests need has been published; a test that needs a
library change lands after it.

## Layout

- `tests/`: every test source, fixture and golden. The history of this
  repository is gui_forms' history of the files that moved here (filtered at
  gui_forms 2b60b1451), followed by the move.
- `CMakeLists.txt` and `cmake/sections/`: the test programs and `add_test`
  blocks, cut from gui_forms' CMakeLists.txt and modules in their order.
- `cmake/TestRuntime.cmake`, `TestRunners.cmake`, `TestPrecompiledHeader.cmake`,
  `TestAreas.cmake`: the shared test runtime, the runner programs, the shared
  precompiled headers and the area labels.
- `tools/`: `ci_tests.py`, `fetch_test_cache.py`, `update_lock.py`, the engine
  gate, the sanitizer suppressions and the test-only checks and labs.
- `benchmarks/` and `fuzz/` (from gui_forms on 2026-11-22): the measurement
  harnesses and probes, none a CTest entry (`cmake/sections/benchmarks.cmake`),
  and the fuzz targets with their seed corpora: the suite's standalone runs
  and the libFuzzer programs (`cmake/FuzzTargets.cmake`,
  `cmake/sections/fuzzers.cmake`, `.github/workflows/fuzz-smoke.yml`), and
  the Gallery workloads with their tools: the hot-path profile
  (`tools/profile_hot_paths.py`, `.github/workflows/profile-linux.yml`,
  against the profile test cache gui_forms `tools/profile_cache.py` packs),
  the blend study (`tools/blend_study.py`) and the present measurement the
  tests job takes (`.github/workflows/tests.yml`).
- `tools/font_metrics_differential/` (stage F's differential, library and
  program), the menu, popup-margin and contention drivers, the PNG admission
  probe, the managed facade laboratories and smoke programs.
