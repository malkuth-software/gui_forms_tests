#!/usr/bin/env python3
"""Tests for abi_tsan.py's selection: the labelled tests, the exclusions,
and the programs to build (or the whole tree when a test's needs are opaque)."""
from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import abi_tsan  # noqa: E402


def entry(name: str, command: list[str], labels: list[str], **properties: object) -> dict:
    listed: list[dict] = [{'name': 'LABELS', 'value': labels}]
    key: str
    for key, value in properties.items():
        listed.append({'name': key, 'value': value})
    return {'name': name, 'command': command, 'properties': listed}


class SelectionTests(unittest.TestCase):
    def setUp(self) -> None:
        self.directory = tempfile.TemporaryDirectory()
        self.build = Path(self.directory.name).resolve()
        program: str = str(self.build / 'gui_forms_abi_conformance')
        self.listing: dict = {'tests': [
            entry('gui_forms_abi_conformance', [program], ['c_abi', 'area_abi']),
            entry('gui_forms_timer_tests', [str(self.build / 'gui_forms_timer_tests')], ['tsan']),
            entry('gui_forms_abi_csharp', [str(self.build / 'gui_forms_abi_csharp')], ['c_abi']),
            entry('gui_forms_abi_csharp_build', ['cmake', '-DMODE=build_interop'], ['c_abi']),
            entry('gui_forms_abi_csharp_forms_build', ['cmake', '-DMODE=build_forms'], ['c_abi']),
            entry('gui_forms_abi_csharp_forms', ['cmake', '-DMODE=run_forms'], ['c_abi']),
            entry('gui_forms_tooltip_tests', [str(self.build / 'gui_forms_tooltip_tests')], []),
        ]}

    def tearDown(self) -> None:
        self.directory.cleanup()

    def names(self, labels: tuple[str, ...]) -> list[str]:
        return [test['name'] for test in abi_tsan.select_tests(self.listing, labels)]

    def test_labels_choose_and_exclusions_leave_out(self) -> None:
        self.assertEqual(self.names(abi_tsan.LABEL_SETS['all']),
                         ['gui_forms_abi_conformance', 'gui_forms_timer_tests'])
        self.assertEqual(self.names(abi_tsan.LABEL_SETS['tsan']), ['gui_forms_timer_tests'])
        self.assertEqual(self.names(abi_tsan.LABEL_SETS['c_abi']), ['gui_forms_abi_conformance'])
        # whole: every test, labelled or not, less the exclusions (STXC F5).
        self.assertEqual(self.names(abi_tsan.LABEL_SETS['whole']),
                         ['gui_forms_abi_conformance', 'gui_forms_timer_tests', 'gui_forms_tooltip_tests'])

    def test_programs_in_the_tree_are_targets(self) -> None:
        kept: list[dict] = abi_tsan.select_tests(self.listing, abi_tsan.LABEL_SETS['all'])
        self.assertEqual(abi_tsan.program_targets(kept, self.build),
                         ['gui_forms_abi_conformance', 'gui_forms_timer_tests'])

    def test_opaque_needs_build_the_whole_tree(self) -> None:
        script: dict = entry('gui_forms_abi_schema_catalog_current', ['/usr/bin/cmake', '-P', 'x.cmake'], ['c_abi'])
        self.assertIsNone(abi_tsan.program_targets([script], self.build))
        bare: dict = entry('gui_forms_abi_audit', ['python3', 'audit.py'], ['c_abi'])
        self.assertIsNone(abi_tsan.program_targets([bare], self.build))
        fixture: dict = entry('gui_forms_abi_exports', [str(self.build / 'gui_forms_abi_exports')], ['c_abi'],
                              FIXTURES_REQUIRED=['abi'])
        self.assertIsNone(abi_tsan.program_targets([fixture], self.build))

    def test_options_name_the_suppressions(self) -> None:
        options: str = abi_tsan.tsan_options(Path('/x/tsan.supp'))
        self.assertIn('halt_on_error=1', options)
        self.assertTrue(options.endswith('suppressions=/x/tsan.supp'))


class ShardTests(unittest.TestCase):
    """Shards partition the selection: every test in exactly one shard, for any count."""

    def test_every_test_runs_once_across_the_shards(self) -> None:
        tests: list[dict] = [{'name': f'gui_forms_case_{index:03d}'} for index in range(37)]
        count: int
        for count in (1, 2, 5, 6, 13, 37, 40):
            seen: list[str] = []
            index: int
            for index in range(1, count + 1):
                seen.extend(test['name'] for test in abi_tsan.shard_of(tests, index, count))
            self.assertEqual(sorted(seen), sorted(test['name'] for test in tests), count)

    def test_shard_text(self) -> None:
        self.assertEqual(abi_tsan.parse_shard('2/6'), (2, 6))
        text: str
        for text in ('0/6', '7/6', '1/0', '6', 'a/b', '1/2/3'):
            with self.assertRaises(ValueError):
                abi_tsan.parse_shard(text)


class FindingsTests(unittest.TestCase):
    def test_slow_and_failed_tests_are_found(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            junit: Path = Path(directory) / 'tsan.xml'
            junit.write_text('<testsuite>'
                             '<testcase name="fast" time="1.5" status="run"/>'
                             '<testcase name="slow" time="75.0" status="run"/>'
                             '<testcase name="raced" time="3" status="fail"><failure message="x"/></testcase>'
                             '</testsuite>', encoding='utf-8')
            slow, failed = abi_tsan.junit_findings(junit, 60.0)
            self.assertEqual(slow, [('slow', 75.0)])
            self.assertEqual(failed, ['raced'])
            self.assertEqual(abi_tsan.junit_findings(Path(directory) / 'missing.xml', 60.0), ([], []))


if __name__ == '__main__':
    unittest.main()
