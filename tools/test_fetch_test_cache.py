#!/usr/bin/env python3
"""Tests for fetch_test_cache.py: its platform label, and that stdout carries
only the unpacked directory (no download is made)."""
from __future__ import annotations
import contextlib
import hashlib
import io
import json
from pathlib import Path
import re
import shutil
import tarfile
import tempfile
import unittest
from unittest import mock

import fetch_test_cache


class HostLabelTests(unittest.TestCase):
    def label(self, system: str, machine: str, environ: dict[str, str]) -> str:
        with mock.patch.object(fetch_test_cache.host_platform, 'system', return_value=system), \
                mock.patch.object(fetch_test_cache.host_platform, 'machine', return_value=machine):
            return fetch_test_cache.host_label(environ)

    def test_windows_takes_the_named_target_before_the_machine(self) -> None:
        # x64 Python under emulation on an arm64 runner reports AMD64.
        self.assertEqual(self.label('Windows', 'AMD64', {'HARNESS_WINDOWS_ARCH': 'arm64'}), 'windows-arm64')
        self.assertEqual(self.label('Windows', 'AMD64', {'GUI_FORMS_WINDOWS_ARCH': 'arm64',
                                                         'HARNESS_WINDOWS_ARCH': 'x64'}), 'windows-arm64')
        self.assertEqual(self.label('Windows', 'ARM64', {'HARNESS_WINDOWS_ARCH': ''}), 'windows-arm64')

    def test_windows_without_a_named_target_is_the_machine(self) -> None:
        self.assertEqual(self.label('Windows', 'AMD64', {}), 'windows-x64')

    def test_other_hosts_ignore_the_windows_variables(self) -> None:
        self.assertEqual(self.label('Linux', 'x86_64', {'HARNESS_WINDOWS_ARCH': 'arm64'}), 'linux-x64')
        self.assertEqual(self.label('Darwin', 'arm64', {}), 'macos-arm64')
        self.assertEqual(self.label('Linux', 'aarch64', {}), 'linux-arm64')


class StdoutIsThePathTests(unittest.TestCase):
    """The class: a line the tool prints on stdout besides the directory is
    taken for the directory by a caller that captures stdout (a progress
    line read as a path by sed). Every line but the directory goes to
    stderr, through every path the tool takes: download, unpack, reuse."""

    def setUp(self) -> None:
        self.work: Path = Path(tempfile.mkdtemp(prefix='fetch-test-cache-'))
        self.addCleanup(shutil.rmtree, self.work, True)
        tree: Path = self.work / 'tree' / fetch_test_cache.ARCHIVE_ROOT
        tree.mkdir(parents=True)
        (tree / 'GUIFormsTestCache.cmake').write_text('', encoding='utf-8')
        manifest: dict = {'commit': '0' * 40, 'platform': 'linux-x64', 'kind': 'normal', 'targets': 1,
                          'cxx_compiler_version': '23'}
        (tree / 'manifest.json').write_text(json.dumps(manifest), encoding='utf-8')
        self.archive: Path = self.work / 'published.tar.gz'
        with tarfile.open(self.archive, 'w:gz') as tar:
            tar.add(tree, arcname=fetch_test_cache.ARCHIVE_ROOT)
        digest: str = hashlib.sha256(self.archive.read_bytes()).hexdigest()
        self.lock: Path = self.work / 'gui_forms.lock'
        self.lock.write_text(f'[gui_forms]\nrepository = "example/gui_forms"\ncommit = "{"0" * 40}"\n\n'
                             f'[digests]\nlinux-x64 = "{digest}"\n', encoding='utf-8')

    def published(self, url: str, destination: Path) -> None:
        shutil.copyfile(self.archive, destination)

    def run_main(self) -> tuple[int, str]:
        out: io.StringIO = io.StringIO()
        with mock.patch.object(fetch_test_cache, 'LOCK', self.lock), \
                mock.patch.object(fetch_test_cache, 'download', self.published), \
                contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()):
            code: int = fetch_test_cache.main(['--platform', 'linux-x64', '--cache-root', str(self.work / 'cache')])
        return code, out.getvalue()

    def test_a_download_prints_only_the_directory(self) -> None:
        code, out = self.run_main()
        self.assertEqual(code, 0)
        lines: list[str] = out.splitlines()
        self.assertEqual(len(lines), 1, out)
        self.assertTrue((Path(lines[0]) / 'GUIFormsTestCache.cmake').is_file(), out)

    def test_a_reuse_prints_only_the_directory(self) -> None:
        self.run_main()
        code, out = self.run_main()
        self.assertEqual(code, 0)
        self.assertEqual(len(out.splitlines()), 1, out)

    def test_a_failed_fetch_prints_nothing(self) -> None:
        # Negative control: the digest no longer matches, so the fetch fails;
        # stdout must be empty, never the progress line.
        self.lock.write_text(self.lock.read_text(encoding='utf-8').replace('linux-x64 = "', 'linux-x64 = "f'),
                             encoding='utf-8')
        code, out = self.run_main()
        self.assertEqual(code, 1)
        self.assertEqual(out, '')


# A workflow's call of the tool: a plain assignment of its stdout, whole.
CAPTURE: re.Pattern[str] = re.compile(r'^\s*[A-Za-z_]+="\$\(python3? [^|)]*fetch_test_cache\.py[^|)]*\)"\s*$')


class CallersCaptureStdoutWholeTests(unittest.TestCase):
    """Every workflow that runs the tool captures its stdout whole, as a plain
    assignment: no pipe (tail -1 hid the failure and kept the progress line)
    and no capture inside an echo (whose status hides the tool's)."""

    def test_workflows(self) -> None:
        workflows: Path = fetch_test_cache.ROOT / '.github' / 'workflows'
        call: re.Pattern[str] = re.compile(r'fetch_test_cache\.py')
        assignment: re.Pattern[str] = CAPTURE
        found: int = 0
        path: Path
        for path in sorted(workflows.glob('*.yml')):
            line: str
            for line in path.read_text(encoding='utf-8').splitlines():
                if call.search(line) and '$(' in line:
                    found += 1
                    self.assertRegex(line, assignment, f'{path.name}: {line.strip()}')
        self.assertGreater(found, 0)

    def test_the_rule_rejects_a_pipe(self) -> None:
        # Negative control: the form the workflows had is refused.
        assignment: re.Pattern[str] = CAPTURE
        self.assertNotRegex('  directory="$(python tools/fetch_test_cache.py --platform x | tail -1)"', assignment)
        self.assertNotRegex('  run: echo "directory=$(python tools/fetch_test_cache.py)" >> "$GITHUB_OUTPUT"',
                            assignment)


if __name__ == '__main__':
    unittest.main()
