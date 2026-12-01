#!/usr/bin/env python3
"""Runs the tests of a test bundle (tools/make_test_bundle.py writes it, and
copies this file into it as run_tests.py; run_tests.ps1 beside it does the
same with Windows PowerShell alone), one at a time, as ctest would:
each test's command, working directory, environment, timeout, WILL_FAIL,
SKIP_RETURN_CODE and pass, fail and skip expressions, with the bundle's
directory in place of "{bundle}".

A test whose command is not a program of the bundle (a CMake script, a Python
tool) runs only with --host-commands, and then only when a program of its
command's name is on PATH; otherwise it is listed as not run.

Usage (in the bundle's directory, or with its path):
  python run_tests.py [-R REGEX] [-E REGEX] [-L LABEL]... [-LE LABEL]...
                      [--host-commands] [--timeout-cap SECONDS] [--results FILE] [--list]

Exit status 0 when every test run passed or was skipped, 1 otherwise.
"""
from __future__ import annotations

import argparse
import csv
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time
from typing import Any

PLACEHOLDER: str = '{bundle}'
MANIFEST: str = 'gui_forms_test_bundle.json'


def substitute(text: str, bundle: Path) -> str:
    """`text` with the bundle's directory in place of the placeholder; a text
    that is one bundle path comes out in the host's separators."""
    if PLACEHOLDER not in text:
        return text
    replaced = text.replace(PLACEHOLDER, str(bundle))
    if text.startswith(PLACEHOLDER + '/') and not any(character in text for character in ';|= '):
        replaced = os.path.normpath(replaced)
    return replaced


def as_list(value: Any) -> list[str]:
    """A property's value as a list of strings."""
    if value is None:
        return []
    if isinstance(value, list):
        return [str(element) for element in value]
    return [str(value)]


def modify_environment(environment: dict[str, str], modification: str) -> None:
    """Applies one ENVIRONMENT_MODIFICATION entry (NAME=operation:value)."""
    name, _, rest = modification.partition('=')
    operation, _, value = rest.partition(':')
    current = environment.get(name)
    separator = os.pathsep
    if operation == 'reset':
        environment.pop(name, None)
        if name in os.environ:
            environment[name] = os.environ[name]
    elif operation == 'set':
        environment[name] = value
    elif operation == 'unset':
        environment.pop(name, None)
    elif operation == 'string_append':
        environment[name] = (current or '') + value
    elif operation == 'string_prepend':
        environment[name] = value + (current or '')
    elif operation == 'path_list_append':
        environment[name] = value if not current else current + separator + value
    elif operation == 'path_list_prepend':
        environment[name] = value if not current else value + separator + current
    elif operation == 'cmake_list_append':
        environment[name] = value if not current else current + ';' + value
    elif operation == 'cmake_list_prepend':
        environment[name] = value if not current else value + ';' + current
    else:
        print(f'run_tests: unknown environment operation {operation!r} in {modification!r}', file=sys.stderr)


def selected(test: dict[str, Any], arguments: argparse.Namespace) -> bool:
    """Whether the filters select `test`."""
    name = test['name']
    labels = set(as_list(test.get('labels')))
    if arguments.include and not re.search(arguments.include, name):
        return False
    if arguments.exclude and re.search(arguments.exclude, name):
        return False
    if arguments.label and not all(any(re.search(pattern, label) for label in labels) for pattern in arguments.label):
        return False
    if arguments.exclude_label and any(re.search(pattern, label) for pattern in arguments.exclude_label
                                       for label in labels):
        return False
    return True


def run_one(test: dict[str, Any], bundle: Path, arguments: argparse.Namespace) -> tuple[str, str, float, str]:
    """Runs `test`; returns its status (PASS, FAIL, TIMEOUT, SKIP, NOT RUN),
    exit code text, seconds and output."""
    command = [substitute(word, bundle) for word in as_list(test.get('command'))]
    if not command:
        return 'NOT RUN', '', 0.0, 'no command'
    if not test.get('in_bundle'):
        if not arguments.host_commands:
            return 'NOT RUN', '', 0.0, f'host command {Path(command[0]).name} (pass --host-commands)'
        found = shutil.which(Path(command[0]).name)
        if found is None:
            return 'NOT RUN', '', 0.0, f'{Path(command[0]).name} is not on PATH'
        command[0] = found
    environment = dict(os.environ)
    environment['GUI_FORMS_TEST_ROOT'] = str(bundle)
    for assignment in as_list(test.get('environment')):
        name, _, value = substitute(assignment, bundle).partition('=')
        environment[name] = value
    for modification in as_list(test.get('environment_modification')):
        modify_environment(environment, substitute(modification, bundle))
    working = Path(substitute(str(test.get('working_directory', PLACEHOLDER + '/bin')), bundle))
    working.mkdir(parents=True, exist_ok=True)
    limit = float(test.get('timeout') or 0) or None
    if arguments.timeout_cap > 0:
        limit = arguments.timeout_cap if limit is None else min(limit, arguments.timeout_cap)
    started = time.monotonic()
    try:
        completed = subprocess.run(command, cwd=working, env=environment, capture_output=True, timeout=limit,
                                   check=False)
    except subprocess.TimeoutExpired as expired:
        seconds = time.monotonic() - started
        output = (expired.stdout or b'').decode('utf-8', 'replace') + (expired.stderr or b'').decode('utf-8', 'replace')
        return 'TIMEOUT', '', seconds, output
    except OSError as failure:
        return 'FAIL', '', time.monotonic() - started, f'cannot start {command[0]}: {failure}'
    seconds = time.monotonic() - started
    output = completed.stdout.decode('utf-8', 'replace') + completed.stderr.decode('utf-8', 'replace')
    code = completed.returncode
    code_text = f'0x{code & 0xFFFFFFFF:08X}' if os.name == 'nt' else str(code)
    skip_code = test.get('skip_return_code')
    if skip_code is not None and str(skip_code) != '' and code == int(skip_code):
        return 'SKIP', code_text, seconds, output
    if any(re.search(pattern, output) for pattern in as_list(test.get('skip_regular_expression'))):
        return 'SKIP', code_text, seconds, output
    passes = as_list(test.get('pass_regular_expression'))
    if passes:
        passed = any(re.search(pattern, output) for pattern in passes)
    else:
        passed = code == 0
    if any(re.search(pattern, output) for pattern in as_list(test.get('fail_regular_expression'))):
        passed = False
    if test.get('will_fail') in (True, 'ON', 'TRUE', '1', 1):
        passed = not passed
    return ('PASS' if passed else 'FAIL'), code_text, seconds, output


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n', 1)[0])
    parser.add_argument('--bundle', type=Path, default=Path(__file__).resolve().parent,
                        help='the bundle directory (default: this file\'s)')
    parser.add_argument('-R', dest='include', help='run the tests whose names match')
    parser.add_argument('-E', dest='exclude', help='leave out the tests whose names match')
    parser.add_argument('-L', dest='label', action='append', default=[], help='run the tests with a matching label')
    parser.add_argument('-LE', dest='exclude_label', action='append', default=[],
                        help='leave out the tests with a matching label')
    parser.add_argument('--host-commands', action='store_true',
                        help='also run tests whose command is a host program found on PATH (cmake, python)')
    parser.add_argument('--timeout-cap', type=float, default=60.0,
                        help='the most seconds any test may take (0: the tests\' own limits only)')
    parser.add_argument('--results', type=Path, help='write one CSV row per test here')
    parser.add_argument('--list', action='store_true', help='list the selected tests and run none')
    arguments = parser.parse_args(argv)
    bundle = arguments.bundle.resolve()
    with (bundle / MANIFEST).open(encoding='utf-8') as stream:
        manifest = json.load(stream)
    tests = [test for test in manifest['tests'] if not test.get('disabled') and selected(test, arguments)]
    if arguments.list:
        for test in tests:
            labels = ','.join(as_list(test.get('labels')))
            print(f'{test["name"]}  [{labels}]' + ('' if test.get('in_bundle') else '  (host command)'))
        return 0
    rows: list[list[str]] = []
    counts: dict[str, int] = {}
    for test in tests:
        status, code, seconds, output = run_one(test, bundle, arguments)
        counts[status] = counts.get(status, 0) + 1
        print(f'{status:8} {code:>10} {seconds:7.2f}s  {test["name"]}', flush=True)
        if status in ('FAIL', 'TIMEOUT'):
            for line in output.strip().splitlines()[-20:]:
                print(f'         {line}')
        elif status == 'NOT RUN':
            print(f'         {output}')
        rows.append([test['name'], status, code, f'{seconds:.2f}', ','.join(as_list(test.get('labels')))])
    if arguments.results is not None:
        with arguments.results.open('w', newline='', encoding='utf-8') as stream:
            writer = csv.writer(stream)
            writer.writerow(['test', 'status', 'exit', 'seconds', 'labels'])
            writer.writerows(rows)
    print('Totals: ' + ', '.join(f'{status.lower()}={count}' for status, count in sorted(counts.items())) +
          f' (of {len(tests)})')
    failed = counts.get('FAIL', 0) + counts.get('TIMEOUT', 0)
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
