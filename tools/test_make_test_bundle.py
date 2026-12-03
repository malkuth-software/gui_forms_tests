#!/usr/bin/env python3
"""Tests for make_test_bundle.py and run_test_bundle.py: the bundle's layout
(programs, DLLs, themes and the fixtures under each root), the rewriting of
the build's paths in the manifest, and the runner's verdicts, environment and
working directory, against a fake build tree."""
from __future__ import annotations

import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from argparse import Namespace

sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_test_bundle  # noqa: E402
import run_test_bundle  # noqa: E402

RUNNER: Path = Path(__file__).resolve().parent / 'run_test_bundle.py'


def write(path: Path, text: str = 'x') -> Path:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding='utf-8')
    return path


class FakeBuild:
    """A build tree inside the tests checkout, a gui_forms tree and a DLL
    directory, as cmake/TestPaths.cmake would describe them."""

    def __init__(self, root: Path) -> None:
        self.source = root / 'gui_forms_tests'
        self.build = self.source / 'build'
        self.gui_forms = root / 'cache' / 'source'
        self.dlls = root / 'cache' / 'bin'
        write(self.build / 'gui_forms_alpha_tests.exe')
        write(self.build / 'gui_forms_test_runner_abc123_0.exe')
        write(self.build / 'gui_forms_hosted_child.exe')
        write(self.build / 'build.ninja')
        write(self.build / 'themes' / 'harbour.css')
        (self.build / 'normative').mkdir(parents=True)
        write(self.build / 'CMakeFiles' / 'junk.txt')
        write(self.dlls / 'gui_forms_abi1.dll')
        write(self.dlls / 'gui_forms_abi1.lib')
        write(self.gui_forms / 'assets' / 'fonts' / 'Carlito-Regular.ttf')
        write(self.gui_forms / 'demo' / 'composites' / 'card.control')
        write(self.gui_forms / 'src' / 'big.cpp')
        write(self.source / 'tests' / 'form_language' / 'corpus' / 'a.form')
        write(self.source / 'tools' / 'font_metrics_differential' / 'corpus' / 'forms_latin_v1.txt')
        write(self.source / 'cmake' / 'expect_fault.cmake')
        inputs = {
            'schema': 'gui_forms.test_bundle_inputs.v1',
            'roots': {'TESTS_SOURCE': str(self.source), 'GUI_FORMS_SOURCE': str(self.gui_forms),
                      'BUILD': str(self.build)},
            'executable_suffix': '.exe',
            'dll_directories': [str(self.dlls)],
            'paths': [
                {'root': 'GUI_FORMS_SOURCE', 'path': 'demo/composites'},
                {'root': 'TESTS_SOURCE', 'path': 'tests/form_language/corpus'},
                {'root': 'BUILD', 'path': 'gui_forms_hosted_child.exe'},
            ],
        }
        write(self.build / make_test_bundle.INPUTS, json.dumps(inputs))

    def tests(self) -> list[dict]:
        """ctest's description of three tests: a program with font and corpus
        arguments, a CMake death test and an environment of paths."""
        build = str(self.build)
        return [
            {'name': 'gui_forms_alpha_tests',
             'command': [f'{build}/gui_forms_alpha_tests.exe', f'{self.gui_forms}/assets/fonts',
                         f'{self.source}/tools/font_metrics_differential/corpus/forms_latin_v1.txt',
                         '--write', f'{build}/normative'],
             'properties': [
                 {'name': 'WORKING_DIRECTORY', 'value': build},
                 {'name': 'LABELS', 'value': ['area_text', 'foreground']},
                 {'name': 'TIMEOUT', 'value': 60},
                 {'name': 'ENVIRONMENT', 'value': [f'GUI_FORMS_TESTS_ROOT={self.source}',
                                                   f'GUI_FORMS_SOURCE_DIR={self.gui_forms}']},
                 {'name': 'ENVIRONMENT_MODIFICATION', 'value': [f'PATH=path_list_prepend:{self.dlls}']},
                 {'name': 'BACKTRACE', 'value': 1},
             ]},
            {'name': 'gui_forms_alpha_faults',
             'command': ['/opt/homebrew/bin/cmake', f'-DPROGRAM={build}/gui_forms_alpha_tests.exe', '-P',
                         f'{self.source}/cmake/expect_fault.cmake'],
             'properties': []},
        ]


class BundleTests(unittest.TestCase):
    def setUp(self) -> None:
        self.scratch = tempfile.TemporaryDirectory()
        self.root = Path(self.scratch.name).resolve()
        self.fake = FakeBuild(self.root)
        self.output = self.fake.build / 'test_bundle'
        self.summary = make_test_bundle.make_bundle(self.fake.build, self.output, self.fake.tests(), False, RUNNER)
        self.manifest = json.loads((self.output / make_test_bundle.MANIFEST).read_text(encoding='utf-8'))

    def tearDown(self) -> None:
        self.scratch.cleanup()

    def test_programs_libraries_and_themes_are_in_bin(self) -> None:
        bin_directory = self.output / 'bin'
        for name in ('gui_forms_alpha_tests.exe', 'gui_forms_test_runner_abc123_0.exe', 'gui_forms_hosted_child.exe',
                     'gui_forms_abi1.dll', 'themes/harbour.css'):
            self.assertTrue((bin_directory / name).is_file(), name)
        self.assertFalse((bin_directory / 'build.ninja').exists())
        self.assertFalse((bin_directory / 'gui_forms_abi1.lib').exists())
        self.assertFalse((bin_directory / 'CMakeFiles').exists())
        self.assertFalse((bin_directory / 'test_bundle').exists(), 'the bundle does not copy itself')
        self.assertEqual(self.summary['programs'], 3)
        self.assertTrue((self.output / 'run_tests.py').is_file())
        self.assertTrue((self.output / 'run_tests.ps1').is_file(), 'Windows runs the bundle with PowerShell alone')

    def test_fixtures_follow_the_roots(self) -> None:
        self.assertTrue((self.output / 'gui_forms' / 'demo' / 'composites' / 'card.control').is_file())
        self.assertTrue((self.output / 'gui_forms' / 'assets' / 'fonts' / 'Carlito-Regular.ttf').is_file())
        self.assertFalse((self.output / 'gui_forms' / 'src').exists(), 'only what the tests name is carried')
        self.assertTrue((self.output / 'source' / 'tests' / 'form_language' / 'corpus' / 'a.form').is_file())
        self.assertTrue((self.output / 'source' / 'cmake' / 'expect_fault.cmake').is_file())
        self.assertTrue((self.output / 'bin' / 'normative').is_dir(), 'a directory a test writes into is made')
        self.assertFalse((self.output / 'source' / 'build').exists(),
                         'a build tree inside the checkout is the build\'s, not the checkout\'s')

    def test_manifest_paths_are_the_bundles(self) -> None:
        tests = {test['name']: test for test in self.manifest['tests']}
        alpha = tests['gui_forms_alpha_tests']
        self.assertEqual(alpha['command'], [
            '{bundle}/bin/gui_forms_alpha_tests.exe', '{bundle}/gui_forms/assets/fonts',
            '{bundle}/source/tools/font_metrics_differential/corpus/forms_latin_v1.txt', '--write',
            '{bundle}/bin/normative'])
        self.assertTrue(alpha['in_bundle'])
        self.assertEqual(alpha['working_directory'], '{bundle}/bin')
        self.assertEqual(alpha['labels'], ['area_text', 'foreground'])
        self.assertEqual(alpha['environment'], ['GUI_FORMS_TESTS_ROOT={bundle}/source',
                                                'GUI_FORMS_SOURCE_DIR={bundle}/gui_forms'])
        self.assertNotIn('backtrace', alpha)
        faults = tests['gui_forms_alpha_faults']
        self.assertFalse(faults['in_bundle'])
        self.assertEqual(faults['command'][1], '-DPROGRAM={bundle}/bin/gui_forms_alpha_tests.exe')
        self.assertEqual(faults['working_directory'], '{bundle}/bin')
        text = json.dumps(self.manifest['tests'])
        self.assertNotIn(str(self.root), text, 'no path of the build host is left in the tests')

    def test_existing_bundle_needs_replace(self) -> None:
        with self.assertRaises(make_test_bundle.BundleError):
            make_test_bundle.make_bundle(self.fake.build, self.output, [], False, RUNNER)
        make_test_bundle.make_bundle(self.fake.build, self.output, [], True, RUNNER)

    def test_missing_inputs_are_reported(self) -> None:
        (self.fake.build / make_test_bundle.INPUTS).unlink()
        with self.assertRaises(make_test_bundle.BundleError):
            make_test_bundle.make_bundle(self.fake.build, self.root / 'other', [], False, RUNNER)


class RunnerTests(unittest.TestCase):
    def setUp(self) -> None:
        self.scratch = tempfile.TemporaryDirectory()
        self.bundle = Path(self.scratch.name).resolve()
        self.options = Namespace(host_commands=False, timeout_cap=60.0, include=None, exclude=None, label=[],
                                 exclude_label=[])

    def tearDown(self) -> None:
        self.scratch.cleanup()

    def python_test(self, code: str, **properties: object) -> dict:
        test = {'name': 'probe', 'command': [sys.executable, '-c', code], 'in_bundle': True}
        test.update(properties)
        return test

    def test_substitution(self) -> None:
        self.assertEqual(run_test_bundle.substitute('{bundle}/bin/a.exe', self.bundle),
                         os.path.normpath(str(self.bundle) + '/bin/a.exe'))
        self.assertEqual(run_test_bundle.substitute('-DPROGRAM={bundle}/bin/a', self.bundle),
                         f'-DPROGRAM={self.bundle}/bin/a')
        self.assertEqual(run_test_bundle.substitute('plain', self.bundle), 'plain')

    def test_environment_modification(self) -> None:
        environment = {'PATH': 'old'}
        run_test_bundle.modify_environment(environment, 'PATH=path_list_prepend:new')
        self.assertEqual(environment['PATH'], 'new' + os.pathsep + 'old')
        run_test_bundle.modify_environment(environment, 'EXTRA=set:1')
        run_test_bundle.modify_environment(environment, 'EXTRA=string_append:2')
        self.assertEqual(environment['EXTRA'], '12')
        run_test_bundle.modify_environment(environment, 'EXTRA=unset:')
        self.assertNotIn('EXTRA', environment)

    def test_verdicts(self) -> None:
        run = run_test_bundle.run_one
        self.assertEqual(run(self.python_test('pass'), self.bundle, self.options)[0], 'PASS')
        self.assertEqual(run(self.python_test('raise SystemExit(3)'), self.bundle, self.options)[0], 'FAIL')
        self.assertEqual(run(self.python_test('raise SystemExit(3)', will_fail=True), self.bundle,
                             self.options)[0], 'PASS')
        self.assertEqual(run(self.python_test('raise SystemExit(77)', skip_return_code=77), self.bundle,
                             self.options)[0], 'SKIP')
        self.assertEqual(run(self.python_test('print("all good")', pass_regular_expression=['good']), self.bundle,
                             self.options)[0], 'PASS')
        self.assertEqual(run(self.python_test('print("broken")', fail_regular_expression=['broken']), self.bundle,
                             self.options)[0], 'FAIL')
        self.assertEqual(run(self.python_test('import time; time.sleep(5)', timeout=0.5), self.bundle,
                             self.options)[0], 'TIMEOUT')

    def test_environment_and_working_directory(self) -> None:
        code = ('import os, sys; '
                'sys.exit(0 if os.environ["GUI_FORMS_TEST_ROOT"] == sys.argv[1] '
                'and os.path.normpath(os.environ["FIXTURE"]) == os.path.join(sys.argv[1], "gui_forms") '
                'and os.getcwd() == os.path.join(sys.argv[1], "bin", "work") else 1)')
        test = {'name': 'probe', 'command': [sys.executable, '-c', code, str(self.bundle)], 'in_bundle': True,
                'environment': ['FIXTURE={bundle}/gui_forms'], 'working_directory': '{bundle}/bin/work'}
        status = run_test_bundle.run_one(test, self.bundle, self.options)
        self.assertEqual(status[0], 'PASS', status[3])

    def test_host_commands_need_the_option(self) -> None:
        test = {'name': 'script', 'command': ['/opt/somewhere/cmake', '-P', 'x.cmake'], 'in_bundle': False}
        self.assertEqual(run_test_bundle.run_one(test, self.bundle, self.options)[0], 'NOT RUN')

    def test_label_filters(self) -> None:
        test = {'name': 'gui_forms_windows_scroll_copy_tests', 'labels': ['input_desktop']}
        self.assertTrue(run_test_bundle.selected(test, self.options))
        excluding = Namespace(**{**vars(self.options), 'exclude_label': ['input_desktop|foreground']})
        self.assertFalse(run_test_bundle.selected(test, excluding))
        including = Namespace(**{**vars(self.options), 'label': ['area_text']})
        self.assertFalse(run_test_bundle.selected(test, including))


if __name__ == '__main__':
    unittest.main()
