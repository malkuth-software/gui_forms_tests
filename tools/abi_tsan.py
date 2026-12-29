#!/usr/bin/env python3
"""Run the C ABI's verification set and the event stack under ThreadSanitizer, against a tsan test cache (stage C8, gap P2).

The C ABI promises release from any thread, deferred destruction on the UI
thread, begin_invoke from any thread and the conformance kit's thread
handover (gf_abi.h, "Threads"); ThreadSanitizer checks those promises on
Linux and macOS. The MinGW runtime on Windows has no ThreadSanitizer.

The instrumented GUI.Forms comes from gui_forms' tools/abi_tsan.py, which
builds a tree with -fsanitize=thread, packs it as the ``tsan`` kind of test
cache (gui_forms tools/test_cache.py) and runs this tool on the archive.
gui_forms CI publishes the tsan cache from its Thread sanitizer job (native.yml:
dispatches, checkpoint pull requests); without --archive this tool fetches
the one gui_forms.lock pins, and an --archive is taken unpinned
(fetch_test_cache.py --unpinned). This tool configures
``.build/<platform>-tsan`` against the cache with its settings (the TSan
flags among them), builds only the programs the selected tests run, and
runs them with every report fatal:

    python3 tools/abi_tsan.py [--archive A] [--set all|c_abi|tsan|whole] [--jobs N] [--tests PATTERN]
                              [--skip-labels PATTERN] [--shard K/N] [--junit FILE] [--slow SECONDS]

The tests are those labelled ``c_abi`` (the C ABI, its conformance kit
including the sub-surface part; cmake/sections/c_abi_1.cmake) and ``tsan``
(the event stack, the dispatcher and timers, threading, and the sub-surface
and live-surface machinery; cmake/sections/main.cmake beside
gui_forms_dispatcher_tests). --set picks both (the default) or one label;
--set whole runs every test of the suite, whatever its labels, less those
that cannot host ThreadSanitizer (STXC F5: the whole suite under TSan on
every integration build).
--tests narrows the run with a ctest -R pattern, and --skip-labels leaves
out tests whose labels match (ctest -LE). --shard K/N keeps the Kth of N
slices of the selection (by name, every Nth test from the Kth), so N jobs
together run it once, each building only its own programs. --junit writes
ctest's JUnit report there; after the run, pass or fail, every test slower
than --slow seconds (60, the suite's line; under TSan's own limits a test
may run longer and still pass) and every failed test is listed, and
appended to $GITHUB_STEP_SUMMARY when that is set. Programs that cannot host
ThreadSanitizer are left out: the C# tests, builds and runs (the .NET host is not
instrumented, and TSan's runtime must be loaded at process start) and the
MSVC test (Windows only). Suppressions live in tools/sanitizer/tsan.supp,
which admits system-library frames only.
"""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ElementTree

import ci_tests
import fetch_test_cache

ROOT: Path = Path(__file__).resolve().parents[1]
CACHE_KIND: str = 'tsan'
# The label sets --set chooses from; an empty set is every test (whole).
LABEL_SETS: dict[str, tuple[str, ...]] = {
    'all': ('c_abi', 'tsan'),
    'c_abi': ('c_abi',),
    'tsan': ('tsan',),
    'whole': (),
}
# Tests of the labels that cannot run under ThreadSanitizer (see the docstring).
EXCLUDED: str = '^(gui_forms_abi_csharp(_build|_window|_forms|_forms_build)?|gui_forms_abi_msvc_consumer)$'
# Test properties whose needs a test's command does not name: such a test
# makes the whole tree build.
OPAQUE_PROPERTIES: frozenset[str] = frozenset({'DEPENDS', 'FIXTURES_REQUIRED', 'REQUIRED_FILES'})


def tsan_options(suppressions: Path) -> str:
    """TSAN_OPTIONS for the run: every report fatal, with the suppressions."""
    return ('halt_on_error=1:abort_on_error=0:print_summary=1:second_deadlock_stack=1:'
            'suppressions=' + suppressions.as_posix())


def test_labels(test: dict) -> list[str]:
    """A ctest json-v1 test's labels."""
    labels: list[str] = []
    prop: dict
    for prop in test.get('properties', []):
        if prop.get('name') == 'LABELS':
            labels = list(prop.get('value', []))
    return labels


def parse_shard(text: str) -> tuple[int, int]:
    """K/N as (K, N), 1 <= K <= N; ValueError otherwise."""
    parts: list[str] = text.split('/')
    if len(parts) != 2 or not parts[0].isdigit() or not parts[1].isdigit():
        raise ValueError(f'a shard is K/N, not {text!r}')
    index: int = int(parts[0])
    count: int = int(parts[1])
    if count < 1 or index < 1 or index > count:
        raise ValueError(f'shard {text}: K must be 1 to N')
    return index, count


def shard_of(tests: list[dict], index: int, count: int) -> list[dict]:
    """The index-th of count slices of tests, by name: every count-th test from the index-th."""
    ordered: list[dict] = sorted(tests, key=lambda test: test['name'])
    return ordered[index - 1::count]


def junit_findings(junit: Path, slow_seconds: float) -> tuple[list[tuple[str, float]], list[str]]:
    """The tests of a ctest JUnit report slower than slow_seconds (name, seconds), and the failed ones."""
    slow: list[tuple[str, float]] = []
    failed: list[str] = []
    if not junit.is_file():
        return slow, failed
    case: ElementTree.Element
    for case in ElementTree.parse(junit).getroot().iter('testcase'):
        name: str = case.get('name', '')
        seconds: float = float(case.get('time', '0') or 0)
        if seconds > slow_seconds:
            slow.append((name, seconds))
        if case.get('status') == 'fail' or case.find('failure') is not None:
            failed.append(name)
    return slow, failed


def report_findings(junit: Path, slow_seconds: float, label: str) -> None:
    """Prints the slow and failed tests, and appends them to the job summary when there is one."""
    slow: list[tuple[str, float]]
    failed: list[str]
    slow, failed = junit_findings(junit, slow_seconds)
    lines: list[str] = [f'### ThreadSanitizer {label}', '']
    lines.append(f'{len(failed)} failed (a ThreadSanitizer report fails its test):' if failed else 'No test failed.')
    lines.extend(f'- {name}' for name in failed)
    lines.append('')
    lines.append(f'{len(slow)} over {slow_seconds:g} s:' if slow else f'No test over {slow_seconds:g} s.')
    lines.extend(f'- {name}: {seconds:.1f} s' for name, seconds in sorted(slow, key=lambda item: -item[1]))
    text: str = '\n'.join(lines) + '\n'
    print(text, flush=True)
    summary: str = os.environ.get('GITHUB_STEP_SUMMARY', '')
    if summary:
        with open(summary, 'a', encoding='utf-8') as stream:
            stream.write(text)


def select_tests(listing: dict, labels_chosen: tuple[str, ...]) -> list[dict]:
    """The listing's tests that carry one of labels_chosen (every test when it is empty), less EXCLUDED."""
    kept: list[dict] = []
    test: dict
    for test in listing.get('tests', []):
        labels: list[str] = test_labels(test)
        chosen: bool = not labels_chosen or any(label in labels for label in labels_chosen)
        if chosen and not re.search(EXCLUDED, test['name']):
            kept.append(test)
    return kept


def program_targets(tests: list[dict], build: Path) -> list[str] | None:
    """The build targets the tests run: the stem of each command's program
    when it lies in the build tree (a program merged into a runner keeps its
    own launcher target of that name, cmake/TestRunners.cmake). None when a
    test's needs cannot be read from its command (a program outside the
    tree, such as cmake or Python, or a property in OPAQUE_PROPERTIES): the
    caller then builds the whole tree."""
    targets: set[str] = set()
    root: Path = build.resolve()
    test: dict
    for test in tests:
        prop: dict
        for prop in test.get('properties', []):
            if prop.get('name') in OPAQUE_PROPERTIES:
                return None
        command: list[str] = test.get('command', [])
        if not command:
            return None
        program: Path = Path(command[0])
        if not program.is_absolute() or not program.resolve().is_relative_to(root):
            return None
        targets.add(program.stem)
    return sorted(targets)


def main(argv: list[str] | None = None) -> int:
    parser: argparse.ArgumentParser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--archive', type=Path,
                        help='a tsan test cache gui_forms tools/abi_tsan.py packed (default: the one gui_forms.lock pins)')
    parser.add_argument('--platform', default=fetch_test_cache.host_label())
    parser.add_argument('--build-dir', type=Path)
    parser.add_argument('--set', choices=sorted(LABEL_SETS), default='all',
                        help='the labelled tests to run: c_abi, tsan, or both (all)')
    parser.add_argument('--jobs', type=int, default=os.cpu_count() or 4)
    parser.add_argument('--tests', default='', help='narrow the selected set with this ctest -R pattern')
    parser.add_argument('--skip-labels', default='', help='leave out tests with labels matching this ctest -LE pattern')
    parser.add_argument('--shard', default='1/1', help='run the Kth of N slices of the selection (K/N)')
    parser.add_argument('--junit', type=Path, help='write ctest\'s JUnit report here and list the findings')
    parser.add_argument('--slow', type=float, default=60.0, help='with --junit, list tests slower than this (seconds)')
    arguments: argparse.Namespace = parser.parse_args(argv)
    try:
        shard: tuple[int, int] = parse_shard(arguments.shard)
    except ValueError as error:
        print(f'abi_tsan: {error}', file=sys.stderr)
        return 2
    if platform.system() not in ('Darwin', 'Linux'):
        print(f'abi_tsan: ThreadSanitizer runs on Linux and macOS only, not {platform.system()}', file=sys.stderr)
        return 2
    build: Path = (arguments.build_dir or ROOT / '.build' / (arguments.platform + '-' + CACHE_KIND)).resolve()
    try:
        cache: Path = fetch_test_cache.fetch(fetch_test_cache.Lock(fetch_test_cache.LOCK), arguments.platform,
                                             CACHE_KIND, (ROOT / '.cache' / 'test-cache').resolve(),
                                             arguments.archive, arguments.archive is not None)
        # GUI.Forms' toolchain file finds the pinned linker's tool in
        # template_harness beside the cache's source, as ci_tests places it.
        harness: Path = ci_tests.place_harness(cache)
    except (OSError, ValueError, KeyError) as error:
        print(f'abi_tsan: {error}', file=sys.stderr)
        return 1
    print(f'abi_tsan: test cache {cache}, template_harness {harness}', flush=True)
    manifest: dict = json.loads((cache / 'manifest.json').read_text(encoding='utf-8'))
    if manifest.get('kind') != CACHE_KIND:
        print(f'abi_tsan: {arguments.archive} is a {manifest.get("kind")} cache, not {CACHE_KIND}', file=sys.stderr)
        return 1
    configure: list[str] = ['cmake', '-S', str(ROOT), '-B', str(build), '-G', 'Ninja',
                            '-C', str(ci_tests.local_settings(cache, build)),
                            '-DGUI_FORMS_TEST_CACHE=' + cache.as_posix()]
    launcher: str | None = shutil.which('ccache')
    if launcher:
        configure.extend(f'-DCMAKE_{language}_COMPILER_LAUNCHER={launcher}' for language in ('C', 'CXX', 'OBJCXX'))
    labels_chosen: tuple[str, ...] = LABEL_SETS[arguments.set]
    try:
        ci_tests.run(configure)
        show: list[str] = ['ctest', '--test-dir', str(build), '--show-only=json-v1']
        if arguments.tests:
            show.extend(['-R', arguments.tests])
        if arguments.skip_labels:
            show.extend(['-LE', arguments.skip_labels])
        listing: dict = json.loads(subprocess.run(show, check=True, capture_output=True, text=True).stdout)
        kept: list[dict] = shard_of(select_tests(listing, labels_chosen), *shard)
        if not kept:
            print('abi_tsan: no test selected', flush=True)
            return 0
        targets: list[str] | None = program_targets(kept, build)
        build_command: list[str] = ['cmake', '--build', str(build), '--parallel', str(arguments.jobs)]
        if targets is None:
            print(f'abi_tsan: {len(kept)} tests; building the whole tree', flush=True)
        else:
            print(f'abi_tsan: {len(kept)} tests; {len(targets)} programs', flush=True)
            build_command.extend(['--target', *targets])
        build_command.extend(['--', '-k', '0'])
        ci_tests.run(build_command)
        os.environ['TSAN_OPTIONS'] = tsan_options(ROOT / 'tools/sanitizer/tsan.supp')
        names: str = '|'.join(re.escape(test['name']) for test in kept)
        # Every test has its own limit (CMakeLists.txt: the normal one times the tsan
        # tree's slowdown); --timeout covers only a test it missed.
        run_tests: list[str] = ['ctest', '--test-dir', str(build), '--output-on-failure', '--timeout',
                                str(ci_tests.TEST_TIMEOUT_SECONDS), '-R', '^(' + names + ')$']
        if arguments.junit:
            run_tests.extend(['--output-junit', str(arguments.junit.resolve())])
        try:
            ci_tests.run(run_tests)
        finally:
            if arguments.junit:
                report_findings(arguments.junit.resolve(), arguments.slow, f'shard {arguments.shard}')
    except subprocess.CalledProcessError as error:
        return error.returncode or 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
