#!/usr/bin/env python3
"""Tests for ci_tests.py: the cache's settings remapped to this machine."""
from __future__ import annotations
import os
from pathlib import Path
import tempfile
import time
import unittest
from unittest import mock

import ci_tests
import step_watchdog

RECORDED: str = 'D:/a/gui_forms/gui_forms/.toolchain/a6c66b10/msys64/clang64/lib/clang/22'


def settings_text(resource: str) -> str:
    """A Windows settings.cmake as GUI.Forms' CI records it with the own runtime."""
    return (f'set(CMAKE_CXX_FLAGS "-isystem \\"D:/a/gui_forms/gui_forms/.ci/own-runtime/libcxx/include/c++/v1\\" '
            f'-nostdinc -isystem \\"{resource}/include\\" -isystem \\"D:/a/gui_forms/gui_forms/.ci/own-runtime/'
            f'stxlib/src/hosted/windows/crt/include\\"" CACHE STRING "")\n'
            f'set(CMAKE_C_FLAGS "-nostdinc -isystem \\"{resource}/include\\"" CACHE STRING "")\n')


class ResourceDirectoryTests(unittest.TestCase):
    def test_a_recorded_directory_not_here_becomes_this_compilers(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            root: Path = Path(scratch)
            (root / 'cache').mkdir()
            (root / 'cache' / 'settings.cmake').write_text(settings_text(RECORDED), encoding='utf-8')
            local: str = 'D:/a/gui_forms_tests/gui_forms_tests/.toolchain/a6c66b10/msys64/clang64/lib/clang/22'
            with mock.patch.object(ci_tests, 'local_resource_dir', return_value=local):
                text: str = ci_tests.local_settings(root / 'cache', root / 'build').read_text(encoding='utf-8')
            self.assertNotIn(RECORDED, text)
            self.assertEqual(text.count(f'-isystem \\"{local}/include\\"'), 2)
            # The own runtime's locations are not the resource directory's to change.
            self.assertIn('D:/a/gui_forms/gui_forms/.ci/own-runtime/libcxx', text)

    def test_a_recorded_directory_that_is_here_is_kept(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            root: Path = Path(scratch)
            resource: Path = root / 'llvm' / 'lib' / 'clang' / '22'
            (resource / 'include').mkdir(parents=True)
            (resource / 'include' / 'stddef.h').write_text('', encoding='utf-8')
            (root / 'cache').mkdir()
            (root / 'cache' / 'settings.cmake').write_text(settings_text(resource.as_posix()), encoding='utf-8')
            with mock.patch.object(ci_tests, 'local_resource_dir', side_effect=AssertionError('not asked')):
                text: str = ci_tests.local_settings(root / 'cache', root / 'build').read_text(encoding='utf-8')
            self.assertIn(f'-isystem \\"{resource.as_posix()}/include\\"', text)

    def test_no_compiler_answer_leaves_the_flags(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            root: Path = Path(scratch)
            (root / 'cache').mkdir()
            (root / 'cache' / 'settings.cmake').write_text(settings_text(RECORDED), encoding='utf-8')
            with mock.patch.object(ci_tests, 'local_resource_dir', return_value=None):
                text: str = ci_tests.local_settings(root / 'cache', root / 'build').read_text(encoding='utf-8')
            self.assertIn(RECORDED, text)


class WatchdogPhaseTests(unittest.TestCase):
    """The step watchdog's phases: a budget from the step's start, cut by the
    job deadline when that comes first."""

    def test_without_a_deadline_the_budget_stands(self) -> None:
        started: float = time.monotonic()
        limits: step_watchdog.Phase = ci_tests.phase('build', started, 20.0, 5.0, None,
                                                     (step_watchdog.NINJA_PROGRESS,))
        self.assertAlmostEqual(limits.deadline, started + 1200.0)
        self.assertEqual(limits.budget_minutes, 20.0)
        self.assertEqual(limits.stall_seconds, 300.0)
        self.assertEqual(limits.progress, (step_watchdog.NINJA_PROGRESS,))

    def test_a_nearer_job_deadline_cuts_the_budget(self) -> None:
        started: float = time.monotonic()
        limits: step_watchdog.Phase = ci_tests.phase('tests', started, 10.0, 5.0, time.time() + 120.0, ())
        self.assertLess(limits.deadline, started + 125.0)
        self.assertLess(limits.budget_minutes, 2.1)

    def test_a_later_job_deadline_leaves_the_budget(self) -> None:
        started: float = time.monotonic()
        limits: step_watchdog.Phase = ci_tests.phase('tests', started, 10.0, 5.0, time.time() + 3600.0, ())
        self.assertAlmostEqual(limits.deadline, started + 600.0)
        self.assertEqual(limits.budget_minutes, 10.0)

    def test_the_deadline_argument(self) -> None:
        self.assertIsNone(ci_tests.deadline_argument(None))
        self.assertIsNone(ci_tests.deadline_argument(''))
        self.assertEqual(ci_tests.deadline_argument('1795000000'), 1795000000.0)


class HostToolsDirectoryTests(unittest.TestCase):
    def local(self, recorded: str, environment: dict[str, str]) -> str:
        with tempfile.TemporaryDirectory() as scratch:
            root: Path = Path(scratch)
            (root / 'cache').mkdir()
            (root / 'cache' / 'settings.cmake').write_text(recorded, encoding='utf-8')
            with mock.patch.dict('os.environ', environment, clear=False):
                if 'GUI_FORMS_HOST_TOOLS_DIR' not in environment:
                    os.environ.pop('GUI_FORMS_HOST_TOOLS_DIR', None)
                return ci_tests.local_settings(root / 'cache', root / 'build').read_text(encoding='utf-8')

    def test_the_environment_replaces_the_recorded_directory(self) -> None:
        text: str = self.local('set(GUI_FORMS_HOST_TOOLS_DIR "/packer/native" CACHE STRING "gui_forms test cache '
                               'setting")\nset(CMAKE_BUILD_TYPE "Release" CACHE STRING "")\n',
                               {'GUI_FORMS_HOST_TOOLS_DIR': '/m4/native'})
        self.assertIn('set(GUI_FORMS_HOST_TOOLS_DIR "/m4/native" CACHE PATH', text)
        self.assertNotIn('/packer/native', text)
        self.assertIn('set(CMAKE_BUILD_TYPE "Release"', text)

    def test_the_environment_adds_a_directory_the_cache_lacks(self) -> None:
        text: str = self.local('set(CMAKE_BUILD_TYPE "Release" CACHE STRING "")\n',
                               {'GUI_FORMS_HOST_TOOLS_DIR': '/m4/native'})
        self.assertTrue(text.endswith('set(GUI_FORMS_HOST_TOOLS_DIR "/m4/native" CACHE PATH "gui_forms test cache setting")\n'))

    def test_without_the_environment_the_settings_stay(self) -> None:
        recorded: str = 'set(GUI_FORMS_HOST_TOOLS_DIR "/packer/native" CACHE STRING "")\n'
        self.assertEqual(self.local(recorded, {}), recorded)


if __name__ == '__main__':
    unittest.main()
