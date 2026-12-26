#!/usr/bin/env python3
"""The optimisation divergence job for GUI.Forms: one tree, three builds, one oracle.

A local job (docs/divergence_builds.md), run on the M4 or the Linux build
host once per checkpoint; never in CI. STXlib has its own job
(STXlib's tools/divergence/divergence_builds.py); this one covers
GUI.Forms, with the stx package (STXlib included) rebuilt with each build's
flags by gui_forms' cmake/Stx.cmake.

1. For each build, configures gui_forms (the checkout --gui-forms names, at
   gui_forms.lock's commit) as CI's test-cache tree is configured
   (gui_forms tools/toolkit_configure.py), with the build's flags added
   through CFLAGS, CXXFLAGS and OBJCXXFLAGS, so the toolchain's own flags
   stay:
     A  the shipped flags (Release) plus -ftrivial-auto-var-init=zero;
     B  the same optimisation level with -fwrapv -fno-strict-aliasing
        -fno-delete-null-pointer-checks -fno-finite-loops
        -ftrivial-auto-var-init=pattern;
     C  -O0 -DNDEBUG with -ftrivial-auto-var-init=pattern;
   builds and installs it, packs its test cache (gui_forms
   tools/test_cache.py), and configures and builds these tests against it
   with GUI_FORMS_DIVERGENCE_DIGEST_DIR and GUI_FORMS_DIVERGENCE_PROBE.
2. Checks with gui_forms_divergence_probe that the comparison sees a seeded
   uninitialised read as `A|B=C` and a seeded address as
   `nondeterministic`, and that the clean probe agrees; stops if not.
3. Runs the oracle with the time zone and locale fixed and address
   randomisation left on:
     run1/tests.tsv          every ctest outcome;
     runN/digests/*.tsv      the property-range engine's and the bit-flip
                             battery's per-case lines, with `<case>/frame`,
                             the digest of each case's rendered frame;
     runN/tests_repeat.tsv   (runs 2 and later) the outcomes of the tests
                             --repeat-tests selects, rerun to show
                             non-determinism.
4. Compares the outputs (tools/divergence/compare_divergence.py) against the
   shrink-only baseline tools/divergence/baseline.txt and writes
   WORK/report.txt and WORK/report.json.

Usage:
  divergence_builds.py --work DIR --gui-forms DIR [--jobs N] [--repeats N]
                       [--repeat-tests REGEX] [--ctest-args "..."]
                       [--case-seconds N] [--slowdown N] [--skip-build]
                       [--baseline-base REV]

--slowdown (default 10) multiplies every test's limit in all three test
trees alike (GUI_FORMS_DIVERGENCE_SLOWDOWN), so the -O0 build is not ended
by a limit the others pass; --case-seconds does the same for a bit-flip
case.

Run it in the environment a local tools/ci_tests.py run uses (the pinned
LLVM on PATH; on macOS SDKROOT and GUI_FORMS_LLVM_RUNTIME as tests.yml
sets them).

Exit status: 0 when the self-check holds and every divergence is in the
baseline; 1 on a divergence, a baseline problem or a failed self-check; 2 on
a configure, build, pack or usage failure.
"""

import argparse
import os
import platform
import re
import shlex
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
TESTS_ROOT = HERE.parent.parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(TESTS_ROOT / "tools"))

import compare_divergence  # noqa: E402

BASELINE = Path("tools/divergence/baseline.txt")

LICENCES_REMOVED = ["-fwrapv", "-fno-strict-aliasing", "-fno-delete-null-pointer-checks", "-fno-finite-loops"]

BUILDS = {
    "A": {"extra": ["-ftrivial-auto-var-init=zero"], "release": None},
    "B": {"extra": LICENCES_REMOVED + ["-ftrivial-auto-var-init=pattern"], "release": None},
    "C": {"extra": ["-ftrivial-auto-var-init=pattern"], "release": "-O0 -DNDEBUG"},
}

LANGUAGES = ("C", "CXX", "OBJCXX")
FLAG_VARIABLES = {"C": "CFLAGS", "CXX": "CXXFLAGS", "OBJCXX": "OBJCXXFLAGS"}

CTEST_LINE = re.compile(r"Test\s+#\d+:\s+(\S+)\s+\.*\s*(.*?)\s+[0-9.]+\s+sec\s*$")

REPEAT_DEFAULT = r"^gui_forms_(property_range_engine|bit_flip)_"

SEEDED = {("probe.tsv", "seeded.uninitialised"): "A|B=C",
          ("probe.tsv", "seeded.address"): "nondeterministic"}

CACHED_FLAGS = tuple("CMAKE_%s_FLAGS%s" % (language, suffix) for language in LANGUAGES for suffix in ("", "_RELEASE"))


class JobError(Exception):
    pass


def say(text):
    print("divergence_builds: %s" % text, flush=True)


def run(command, environment=None):
    say(" ".join(str(part) for part in command))
    if subprocess.run([str(part) for part in command], env=environment, check=False).returncode != 0:
        raise JobError("failed: %s" % " ".join(str(part) for part in command[:4]))


def command_output(command):
    try:
        completed = subprocess.run(command, capture_output=True, text=True, check=False)
    except OSError:
        return ""
    return completed.stdout.strip()


def oracle_environment(options):
    """The runs' environment: time zone and locale fixed, a bit-flip case
    bound long enough for -O0 and the same in all three builds."""
    environment = dict(os.environ)
    environment["TZ"] = "UTC"
    environment["LC_ALL"] = "C"
    environment["GUI_FORMS_BIT_FLIP_CASE_SECONDS"] = str(options.case_seconds)
    environment.pop("STX_SIMD_LEVEL", None)
    environment.pop("GUI_FORMS_BIT_FLIP_TRACE", None)
    environment.pop("GUI_FORMS_PROPERTY_RANGE_TRACE", None)
    return environment


def build_environment(name):
    """CFLAGS, CXXFLAGS and OBJCXXFLAGS carry the build's flags: CMake adds
    them to the toolchain's own (CMAKE_<LANG>_FLAGS_INIT) in a fresh tree."""
    environment = dict(os.environ)
    extra = " ".join(BUILDS[name]["extra"])
    for language in LANGUAGES:
        variable = FLAG_VARIABLES[language]
        environment[variable] = (environment.get(variable, "") + " " + extra).strip()
    return environment


def release_options(name):
    release = BUILDS[name]["release"]
    if release is None:
        return []
    return ["-DCMAKE_%s_FLAGS_RELEASE=%s" % (language, release) for language in LANGUAGES]


def cached_flags(tree):
    found = []
    cache = tree / "CMakeCache.txt"
    if not cache.is_file():
        return found
    for line in cache.read_text(encoding="utf-8", errors="replace").split("\n"):
        name = line.split(":", 1)[0]
        if name in CACHED_FLAGS and "=" in line:
            found.append(("cache %s %s" % (tree.name, name), line.split("=", 1)[1]))
    return found


def gui_forms_modules(gui_forms):
    sys.path.insert(0, str(gui_forms / "tools"))
    try:
        import toolkit_configure  # noqa: E402
    except ImportError as error:
        raise JobError("%s has no tools/toolkit_configure.py (%s)" % (gui_forms, error))
    return toolkit_configure


def build_gui_forms(options, name, work, toolkit_configure):
    """Configures, builds and installs gui_forms with build `name`'s flags
    and packs its test cache; returns the packed archive."""
    tree = work / ("gui_forms-%s" % name)
    sdk = work / ("sdk-%s" % name)
    host = toolkit_configure.host_label().split("-", 1)[0]
    configure = ["cmake", "-S", options.gui_forms, "-B", tree, "-G", "Ninja",
                 *toolkit_configure.toolkit_options(options.gui_forms, sdk, True),
                 *toolkit_configure.host_options(host),
                 *toolkit_configure.stx_options("", str(work / ("stx-package-%s" % name))),
                 "-DGUI_FORMS_BUILD_TEXT_MASKS=ON", *release_options(name)]
    if options.launcher:
        configure += ["-DCMAKE_%s_COMPILER_LAUNCHER=%s" % (language, options.launcher) for language in LANGUAGES]
    environment = build_environment(name)
    run(configure, environment)
    run(["cmake", "--build", tree, "--parallel", str(options.jobs)], environment)
    run(["cmake", "--install", tree], environment)
    packed = work / ("packed-%s" % name)
    if packed.exists():
        shutil.rmtree(packed)
    packed.mkdir(parents=True)
    completed = subprocess.run([sys.executable, "-B", str(options.gui_forms / "tools" / "test_cache.py"), "pack",
                                "--build-dir", str(tree), "--platform", toolkit_configure.host_label(),
                                "--kind", "normal", "--output", str(packed)],
                               capture_output=True, text=True, check=False, env=environment)
    sys.stdout.write(completed.stdout)
    sys.stderr.write(completed.stderr)
    archives = sorted(packed.glob("*.tar.gz"))
    if completed.returncode != 0 or len(archives) != 1:
        raise JobError("packing the test cache of build %s failed" % name)
    return tree, archives[0]


def build_tests(options, name, work, archive):
    """Configures and builds these tests against `archive`, as ci_tests.py
    does, with the digest directory and the probe."""
    import ci_tests  # noqa: E402
    import fetch_test_cache  # noqa: E402
    tree = work / ("tests-%s" % name)
    cache = fetch_test_cache.fetch(fetch_test_cache.Lock(fetch_test_cache.LOCK), fetch_test_cache.host_label(),
                                   "normal", work / ("test-cache-%s" % name), archive, True)
    ci_tests.place_harness(cache)
    tree.mkdir(parents=True, exist_ok=True)
    configure = ["cmake", "-S", TESTS_ROOT, "-B", tree, "-G", "Ninja",
                 "-C", ci_tests.local_settings(cache, tree), "-DGUI_FORMS_TEST_CACHE=" + cache.as_posix(),
                 "-DGUI_FORMS_DIVERGENCE_DIGEST_DIR=" + (tree / "digests").as_posix(),
                 "-DGUI_FORMS_DIVERGENCE_PROBE=ON", "-DGUI_FORMS_DIVERGENCE_SLOWDOWN=%d" % options.slowdown,
                 *release_options(name)]
    if options.launcher:
        configure += ["-DCMAKE_%s_COMPILER_LAUNCHER=%s" % (language, options.launcher) for language in LANGUAGES]
    run(configure)
    difference = ci_tests.check_linker(cache, tree)
    if difference is not None:
        raise JobError(difference)
    run(["cmake", "--build", tree, "--parallel", str(options.jobs), "--", "-k", "0"])
    return tree


def find_program(tree, program):
    for path in sorted(tree.rglob(program)):
        if path.is_file() and os.access(path, os.X_OK):
            return path
    return None


def ctest_outcomes(options, tree, output, environment, selection):
    command = ["ctest", "--test-dir", str(tree), "--parallel", str(options.test_jobs)]
    if selection:
        command += ["-R", selection]
    command += shlex.split(options.ctest_args)
    completed = subprocess.run(command, capture_output=True, text=True, check=False, env=environment)
    lines = []
    for line in completed.stdout.split("\n"):
        match = CTEST_LINE.search(line)
        if match is None:
            continue
        status = " ".join(match.group(2).replace("*", " ").split())
        lines.append("%s\t%s" % (match.group(1), status or "Passed"))
    lines.sort()
    output.write_text("\n".join(lines) + "\n", encoding="utf-8")


def self_check(trees, work, environment):
    for seeded, label in ((True, "seeded"), (False, "clean")):
        results = work / "self_check" / label
        if results.exists():
            shutil.rmtree(results)
        for name, tree in trees.items():
            probe = find_program(tree, "gui_forms_divergence_probe")
            if probe is None:
                raise JobError("build %s has no gui_forms_divergence_probe" % name)
            for number in (1, 2):
                run_directory = results / name / ("run%d" % number)
                run_directory.mkdir(parents=True)
                arguments = ["--seed-uninitialised", "--seed-address"] if seeded else []
                completed = subprocess.run([str(probe)] + arguments, capture_output=True, check=False,
                                           env=environment)
                if completed.returncode != 0:
                    raise JobError("the probe in build %s exited %d" % (name, completed.returncode))
                (run_directory / "probe.tsv").write_bytes(completed.stdout)
        runs, _ = compare_divergence.load(results, list(trees))
        divergences, _, _ = compare_divergence.compare(runs, list(trees))
        found = {(divergence["output"], divergence["key"]): divergence["class"] for divergence in divergences}
        expected = SEEDED if seeded else {}
        if found != expected:
            for key in sorted(set(found) | set(expected)):
                say("self-check %s: %s %s expected %s, saw %s"
                    % (label, key[0], key[1], expected.get(key, "no divergence"), found.get(key, "no divergence")))
            if seeded and ("probe.tsv", "seeded.address") not in found:
                say("self-check: the address did not change between runs; is address randomisation off?")
            return False
    say("self-check: seeded uninitialised read caught as A|B=C, seeded address as nondeterministic, "
        "clean probe agrees")
    return True


def oracle(options, name, tree, results, environment):
    digests = tree / "digests"
    for number in range(1, options.repeats + 1):
        run_directory = results / name / ("run%d" % number)
        if run_directory.exists():
            shutil.rmtree(run_directory)
        run_directory.mkdir(parents=True)
        if digests.exists():
            shutil.rmtree(digests)
        digests.mkdir(parents=True)
        if number == 1:
            say("ctest %s run 1 (the suite)" % name)
            ctest_outcomes(options, tree, run_directory / "tests.tsv", environment, "")
        else:
            say("ctest %s run %d (%s)" % (name, number, options.repeat_tests))
            ctest_outcomes(options, tree, run_directory / "tests_repeat.tsv", environment, options.repeat_tests)
        shutil.copytree(digests, run_directory / "digests")


def baseline_from(options, work):
    if not options.baseline_base:
        return None
    completed = subprocess.run(["git", "-C", str(TESTS_ROOT), "show",
                                "%s:%s" % (options.baseline_base, BASELINE.as_posix())],
                               capture_output=True, text=True, check=False)
    if completed.returncode != 0:
        raise JobError("no baseline at %s" % options.baseline_base)
    path = work / "baseline_base.txt"
    path.write_text(completed.stdout, encoding="utf-8")
    return path


def write_tsv(path, pairs):
    path.write_text("".join("%s\t%s\n" % (key, value) for key, value in pairs), encoding="utf-8")


def main(arguments):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--work", required=True, type=Path)
    parser.add_argument("--gui-forms", required=True, type=Path)
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    parser.add_argument("--test-jobs", type=int, default=4)
    parser.add_argument("--repeats", type=int, default=2)
    parser.add_argument("--repeat-tests", default=REPEAT_DEFAULT)
    parser.add_argument("--ctest-args", default="")
    parser.add_argument("--case-seconds", type=int, default=120)
    parser.add_argument("--slowdown", type=int, default=10)
    parser.add_argument("--launcher", default="")
    parser.add_argument("--skip-build", action="store_true")
    parser.add_argument("--baseline-base", default="")
    parser.add_argument("--limit", type=int, default=0)
    options = parser.parse_args(arguments)
    if options.repeats < 1:
        print("divergence_builds: --repeats is at least 1", file=sys.stderr)
        return 2
    options.gui_forms = options.gui_forms.resolve()
    work = options.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    results = work / "results"
    lock = (TESTS_ROOT / "gui_forms.lock").read_text(encoding="utf-8")
    pinned = re.search(r'^commit = "([0-9a-f]+)"', lock, re.MULTILINE)
    gui_forms_commit = command_output(["git", "-C", str(options.gui_forms), "rev-parse", "HEAD"])
    tests_commit = command_output(["git", "-C", str(TESTS_ROOT), "rev-parse", "HEAD"])
    if pinned is not None and gui_forms_commit != pinned.group(1):
        say("note: --gui-forms is at %s, gui_forms.lock pins %s" % (gui_forms_commit, pinned.group(1)))
    common = [("gui_forms commit", gui_forms_commit), ("tests commit", tests_commit),
              ("compiler", command_output(["clang++", "--version"]).split("\n")[0]),
              ("system", "%s %s" % (platform.system(), platform.machine()))]
    trees = {name: work / ("tests-%s" % name) for name in BUILDS}
    try:
        if not options.skip_build:
            toolkit_configure = gui_forms_modules(options.gui_forms)
            for name in BUILDS:
                gui_forms_tree, archive = build_gui_forms(options, name, work, toolkit_configure)
                trees[name] = build_tests(options, name, work, archive)
                (results / name).mkdir(parents=True, exist_ok=True)
                identity = [("build", name), ("added flags", " ".join(BUILDS[name]["extra"])),
                            ("release flags", BUILDS[name]["release"] or "CMake Release")]
                write_tsv(results / name / "identity.tsv",
                          identity + cached_flags(gui_forms_tree) + cached_flags(trees[name]) + common)
        environment = oracle_environment(options)
        if not self_check(trees, work, environment):
            say("self-check failed: the comparison cannot be trusted to see divergences; stopping")
            return 1
        for name, tree in trees.items():
            oracle(options, name, tree, results, environment)
        shrink_from = baseline_from(options, work)
    except (JobError, OSError, ValueError, KeyError) as error:
        say(str(error))
        return 2
    compare = ["--results", str(results), "--builds", ",".join(BUILDS),
               "--baseline", str(TESTS_ROOT / BASELINE), "--json", str(work / "report.json"),
               "--limit", str(options.limit)]
    if shrink_from is not None:
        compare += ["--shrink-from", str(shrink_from)]
    with open(work / "report.txt", "w", encoding="utf-8") as stream:
        status = compare_divergence.run(compare, stream)
    sys.stdout.write((work / "report.txt").read_text(encoding="utf-8"))
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
