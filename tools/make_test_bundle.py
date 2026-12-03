#!/usr/bin/env python3
"""Lays out a test bundle: a folder that runs this build's tests from any
directory on any machine of the build's target platform (2026-12-01: rollup
2's Windows programs, cross-built on the M4, ran only in the tree that built
them).

A bundle holds
  bin/                       the build's programs and the shared runners, the
                             DLLs they load (the test cache's, beside them so
                             Windows finds them), and the build's themes/
                             (the theme request tests read <program dir>/themes);
  source/                    the files of this checkout the tests read;
  gui_forms/                 the files of the test cache's gui_forms tree the
                             tests read (fonts, demo/composites, themes, ...);
  gui_forms_test_bundle.json the tests, as ctest would run them, with every
                             path of the build rewritten to "{bundle}/...";
  run_tests.ps1              a runner for the manifest that needs only Windows
                             PowerShell 5.1 (tools/run_test_bundle.ps1; for
                             Windows machines with nothing installed);
  run_tests.py               the same runner in Python (tools/run_test_bundle.py)
                             for other hosts.

The programs find their fixtures in it on their own (tests/support/
test_paths.hpp: the manifest beside bin/ marks a bundle), and a shared
runner's launchers find their runner beside them (tests/support/
test_launcher.c). What the bundle must carry comes from the build's
gui_forms_test_bundle_inputs.json (cmake/TestPaths.cmake: every compiled-in
test path, the roots and the DLL directories) and from the paths the tests'
commands, working directories and environments name.

Usage:
  python3 -B tools/make_test_bundle.py --build <build dir> --output <bundle dir>
      [--ctest <ctest>] [--replace]

or `cmake --build <build dir> --target gui_forms_test_bundle`, which writes
<build dir>/test_bundle. Copy the folder anywhere and run
`powershell -ExecutionPolicy Bypass -File run_tests.ps1` (Windows) or
`python run_tests.py` (elsewhere) in it; see each runner's help.

Exit status 0 when the bundle is written, 1 with a message otherwise.
"""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
from typing import Any, Iterable

PLACEHOLDER: str = '{bundle}'
MANIFEST: str = 'gui_forms_test_bundle.json'
INPUTS: str = 'gui_forms_test_bundle_inputs.json'
# Each root of cmake/TestPaths.cmake and its directory in a bundle.
BUNDLE_DIRECTORIES: dict[str, str] = {
    'BUILD': 'bin',
    'TESTS_SOURCE': 'source',
    'GUI_FORMS_SOURCE': 'gui_forms',
}
# Shared libraries a program may load from its own directory.
LIBRARY_SUFFIXES: tuple[str, ...] = ('.dll', '.so', '.dylib')
# Characters that end a path inside a longer string (a -DNAME=<path>
# argument, a CMake list, an a|b list of programs).
PATH_DELIMITERS: str = ';|"\' \t\n,'
# ctest properties copied into the manifest, by their manifest names.
PROPERTIES: dict[str, str] = {
    'WORKING_DIRECTORY': 'working_directory',
    'ENVIRONMENT': 'environment',
    'ENVIRONMENT_MODIFICATION': 'environment_modification',
    'LABELS': 'labels',
    'TIMEOUT': 'timeout',
    'WILL_FAIL': 'will_fail',
    'SKIP_RETURN_CODE': 'skip_return_code',
    'PASS_REGULAR_EXPRESSION': 'pass_regular_expression',
    'FAIL_REGULAR_EXPRESSION': 'fail_regular_expression',
    'SKIP_REGULAR_EXPRESSION': 'skip_regular_expression',
    'RESOURCE_LOCK': 'resource_lock',
    'RUN_SERIAL': 'run_serial',
    'DISABLED': 'disabled',
}


class BundleError(Exception):
    """A bundle that cannot be written, with the reason."""


class Roots:
    """The build's roots and the rewriting of their paths into a bundle's."""

    def __init__(self, roots: dict[str, str], output: Path, library_directories: Iterable[str] = ()) -> None:
        self.output = output
        for name in roots:
            if name not in BUNDLE_DIRECTORIES:
                raise BundleError(f'{INPUTS} names an unknown root {name}')
        self.roots: dict[str, str] = {name: path.rstrip('/') for name, path in roots.items() if path}
        # Each path to rewrite, its root, and whether a path under it is a
        # reference to carry (a DLL directory's files go flat into bin/ and
        # are copied apart). Longest first, so a build tree inside the
        # checkout is the build's.
        entries = [(name, path, True) for name, path in self.roots.items()]
        entries += [('BUILD', directory.rstrip('/'), False) for directory in library_directories if directory]
        self.prefixes: list[tuple[str, str, bool]] = sorted(entries, key=lambda entry: len(entry[1]), reverse=True)

    def bundle_prefix(self, name: str) -> str:
        """Root `name`'s directory in the manifest's terms."""
        return f'{PLACEHOLDER}/{BUNDLE_DIRECTORIES[name]}'

    def _match(self, text: str, index: int) -> tuple[str, int, bool] | None:
        """The root whose path starts at `index` in `text`, the index after
        it and whether a path under it is a reference, or None; the longest
        root path wins, and it must end there (at the text's end, a
        separator or a delimiter)."""
        for name, prefix, referable in self.prefixes:
            if text.startswith(prefix, index):
                end = index + len(prefix)
                if end == len(text) or text[end] in '/=:' + PATH_DELIMITERS:
                    return name, end, referable
        return None

    def rewrite(self, text: str) -> str:
        """`text` with every root path in it written as the bundle's."""
        result: list[str] = []
        index = 0
        while index < len(text):
            match = self._match(text, index)
            if match is None:
                result.append(text[index])
                index += 1
                continue
            name, index, _ = match
            result.append(self.bundle_prefix(name))
        return ''.join(result)

    def references(self, text: str) -> Iterable[tuple[str, str]]:
        """The (root, relative path) of each root path inside `text`; the
        root itself gives no reference."""
        index = 0
        while index < len(text):
            match = self._match(text, index)
            if match is None:
                index += 1
                continue
            name, end, referable = match
            stop = end
            if referable and end < len(text) and text[end] == '/':
                stop = end + 1
                while stop < len(text) and text[stop] not in PATH_DELIMITERS:
                    stop += 1
                relative = text[end + 1:stop].rstrip('/')
                if relative:
                    yield name, relative
            index = max(stop, end)

    def host_path(self, name: str, relative: str) -> Path:
        """Where `relative` under root `name` is on this machine."""
        return Path(self.roots[name]) / relative

    def bundle_path(self, name: str, relative: str) -> Path:
        """Where `relative` under root `name` goes in the bundle."""
        return self.output / BUNDLE_DIRECTORIES[name] / relative


def read_json(path: Path) -> Any:
    """The JSON document in `path`; BundleError when it is missing or bad."""
    try:
        with path.open(encoding='utf-8') as stream:
            return json.load(stream)
    except FileNotFoundError as missing:
        raise BundleError(f'{path} is missing (configure the build with this checkout first)') from missing
    except json.JSONDecodeError as bad:
        raise BundleError(f'{path} is not JSON: {bad}') from bad


def ctest_tests(build: Path, ctest: str) -> list[dict[str, Any]]:
    """ctest's description of the build's tests (--show-only=json-v1)."""
    try:
        completed = subprocess.run([ctest, '--show-only=json-v1', '--test-dir', str(build)],
                                   capture_output=True, text=True, check=False)
    except OSError as failure:
        raise BundleError(f'cannot run {ctest}: {failure}') from failure
    if completed.returncode != 0:
        raise BundleError(f'{ctest} --show-only failed ({completed.returncode}): {completed.stderr.strip()}')
    try:
        document = json.loads(completed.stdout)
    except json.JSONDecodeError as bad:
        raise BundleError(f'{ctest} --show-only wrote no JSON: {bad}') from bad
    tests = document.get('tests', [])
    return tests


def is_program(path: Path, executable_suffix: str) -> bool:
    """Whether `path` is a program of the build (by suffix where the
    platform has one, else by its executable bit)."""
    if not path.is_file():
        return False
    if executable_suffix:
        return path.name.endswith(executable_suffix)
    if path.suffix in LIBRARY_SUFFIXES or path.suffix in ('.a', '.o', '.json', '.txt', '.cmake', '.ninja'):
        return False
    return os.access(path, os.X_OK)


def is_library(path: Path) -> bool:
    """Whether `path` is a shared library a program may load."""
    name = path.name
    return path.is_file() and (name.endswith(LIBRARY_SUFFIXES) or '.so.' in name)


def copy_path(source: Path, destination: Path, skip: Path | None = None) -> int:
    """Copies the file or directory `source` to `destination` (merging into
    a directory already there) and returns the bytes copied. `skip` is a
    directory never entered (the bundle itself, when it is in the build)."""
    if source.is_dir():
        copied = 0
        for entry in sorted(source.iterdir()):
            if skip is not None and entry.resolve() == skip.resolve():
                continue
            if entry.name == 'CMakeFiles':
                continue
            copied += copy_path(entry, destination / entry.name, skip)
        destination.mkdir(parents=True, exist_ok=True)
        return copied
    destination.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, destination)
    return source.stat().st_size


def manifest_test(test: dict[str, Any], roots: Roots) -> dict[str, Any]:
    """One test of ctest's description in the manifest's terms."""
    entry: dict[str, Any] = {'name': test.get('name', '')}
    command = [roots.rewrite(str(word)) for word in test.get('command', [])]
    entry['command'] = command
    entry['in_bundle'] = bool(command) and command[0].startswith(PLACEHOLDER + '/')
    for item in test.get('properties', []):
        manifest_name = PROPERTIES.get(item.get('name', ''))
        if manifest_name is None:
            continue
        value = item.get('value')
        if isinstance(value, str):
            value = roots.rewrite(value)
        elif isinstance(value, list):
            value = [roots.rewrite(element) if isinstance(element, str) else element for element in value]
        entry[manifest_name] = value
    entry.setdefault('working_directory', roots.bundle_prefix('BUILD'))
    return entry


def test_strings(test: dict[str, Any]) -> Iterable[str]:
    """Every string of a test's command and properties."""
    for word in test.get('command', []):
        yield str(word)
    for item in test.get('properties', []):
        value = item.get('value')
        if isinstance(value, str):
            yield value
        elif isinstance(value, list):
            yield from (element for element in value if isinstance(element, str))


def make_bundle(build: Path, output: Path, tests: list[dict[str, Any]], replace: bool,
                runner: Path, powershell_runner: Path | None = None) -> dict[str, Any]:
    """Writes the bundle of `build` to `output` and returns a summary."""
    inputs = read_json(build / INPUTS)
    if inputs.get('schema') != 'gui_forms.test_bundle_inputs.v1':
        raise BundleError(f'{build / INPUTS} has an unknown schema {inputs.get("schema")!r}')
    if output.exists():
        if not replace:
            raise BundleError(f'{output} exists; pass --replace to write it again')
        shutil.rmtree(output)
    output.mkdir(parents=True)
    roots = Roots(inputs['roots'], output, inputs.get('dll_directories', []))
    executable_suffix = inputs.get('executable_suffix', '')
    bin_directory = output / 'bin'
    bin_directory.mkdir()
    copied = 0
    programs = 0
    missing: list[str] = []

    # The programs, the shared libraries beside them and the build's themes.
    for entry in sorted(build.iterdir()):
        if entry.resolve() == output.resolve():
            continue
        if is_program(entry, executable_suffix) or is_library(entry):
            copied += copy_path(entry, bin_directory / entry.name)
            programs += 1 if is_program(entry, executable_suffix) else 0
        elif entry.is_dir() and entry.name == 'themes':
            copied += copy_path(entry, bin_directory / entry.name)
    for directory in inputs.get('dll_directories', []):
        library_directory = Path(directory)
        if not library_directory.is_dir():
            missing.append(directory)
            continue
        for entry in sorted(library_directory.iterdir()):
            if is_library(entry):
                copied += copy_path(entry, bin_directory / entry.name)

    # What the programs and the tests' commands name under each root.
    wanted: set[tuple[str, str]] = set()
    for record in inputs.get('paths', []):
        wanted.add((record['root'], record['path']))
    for test in tests:
        for text in test_strings(test):
            wanted.update(roots.references(text))
    for name, relative in sorted(wanted):
        source = roots.host_path(name, relative)
        destination = roots.bundle_path(name, relative)
        if destination.exists() and destination.is_file():
            continue
        if not source.exists():
            # An output a test writes, or a path of the build host only.
            missing.append(f'{name}/{relative}')
            continue
        if name == 'BUILD' and source.resolve() == output.resolve():
            continue
        copied += copy_path(source, destination, skip=output)

    manifest = {
        'schema': 'gui_forms.test_bundle.v1',
        'placeholder': PLACEHOLDER,
        'made_from': {name: path for name, path in inputs['roots'].items()},
        'directories': BUNDLE_DIRECTORIES,
        'tests': [manifest_test(test, roots) for test in tests],
    }
    with (output / MANIFEST).open('w', encoding='utf-8', newline='\n') as stream:
        json.dump(manifest, stream, indent=1)
        stream.write('\n')
    shutil.copy2(runner, output / 'run_tests.py')
    if powershell_runner is None:
        powershell_runner = runner.with_suffix('.ps1')
    shutil.copy2(powershell_runner, output / 'run_tests.ps1')
    summary = {
        'programs': programs,
        'tests': len(tests),
        'in_bundle': sum(1 for test in manifest['tests'] if test['in_bundle']),
        'bytes': copied,
        'missing': sorted(set(missing)),
    }
    return summary


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n', 1)[0])
    parser.add_argument('--build', required=True, type=Path, help='the configured and built test tree')
    parser.add_argument('--output', required=True, type=Path, help='the bundle directory to write')
    parser.add_argument('--ctest', default='ctest', help='the ctest of the build host (default: ctest on PATH)')
    parser.add_argument('--replace', action='store_true', help='remove an existing bundle directory first')
    parser.add_argument('--tests-json', type=Path,
                        help="a saved `ctest --show-only=json-v1` document to use instead of running ctest")
    arguments = parser.parse_args(argv)
    build = arguments.build.resolve()
    output = arguments.output.resolve()
    runner = Path(__file__).resolve().parent / 'run_test_bundle.py'
    try:
        if arguments.tests_json is not None:
            tests = read_json(arguments.tests_json).get('tests', [])
        else:
            tests = ctest_tests(build, arguments.ctest)
        summary = make_bundle(build, output, tests, arguments.replace, runner)
    except (BundleError, OSError) as failure:
        print(f'make_test_bundle: {failure}', file=sys.stderr)
        return 1
    print(f'make_test_bundle: {output}: {summary["programs"]} programs, {summary["tests"]} tests '
          f'({summary["in_bundle"]} run a bundled program), {summary["bytes"] / 1048576.0:.1f} MiB')
    for path in summary['missing']:
        print(f'make_test_bundle: not on this machine, left out: {path}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
