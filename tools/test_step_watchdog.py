#!/usr/bin/env python3
"""Tests for step_watchdog.py: the stall rule, the budget, the unfinished-test
listing and the tree kill, each against a fake child script."""
from __future__ import annotations

import io
import os
from pathlib import Path
import sys
import tempfile
import textwrap
import time
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import step_watchdog  # noqa: E402
from step_watchdog import CTEST_FINISHED, NINJA_PROGRESS, Outcome, Phase  # noqa: E402

# Seconds a trip test may take before it counts as a failure to trip.
TRIP_WITHIN_SECONDS: float = 20.0


def alive(pid: int) -> bool:
    """Whether process pid is still running."""
    if os.name == 'nt':
        import ctypes
        from ctypes import wintypes
        kernel32 = ctypes.WinDLL('kernel32')
        kernel32.OpenProcess.argtypes = (wintypes.DWORD, wintypes.BOOL, wintypes.DWORD)
        kernel32.OpenProcess.restype = wintypes.HANDLE
        kernel32.CloseHandle.argtypes = (wintypes.HANDLE,)
        handle = kernel32.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
        if not handle:
            return False
        code: wintypes.DWORD = wintypes.DWORD()
        kernel32.GetExitCodeProcess(handle, ctypes.byref(code))
        kernel32.CloseHandle(handle)
        return code.value == 259  # STILL_ACTIVE
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return False
    except PermissionError:
        return True
    return True


def gone_within(pid: int, seconds: float) -> bool:
    end: float = time.monotonic() + seconds
    while time.monotonic() < end:
        if not alive(pid):
            return True
        time.sleep(0.05)
    return not alive(pid)


def phase(name: str = 'build', budget: float = 60.0, stall: float = 60.0,
          progress: tuple = (NINJA_PROGRESS,)) -> Phase:
    return Phase(name=name, deadline=time.monotonic() + budget, stall_seconds=stall, budget_minutes=budget / 60.0,
                 progress=progress)


class SuperviseTests(unittest.TestCase):
    def setUp(self) -> None:
        self.directory = tempfile.TemporaryDirectory()
        self.root = Path(self.directory.name)

    def tearDown(self) -> None:
        self.directory.cleanup()

    def child(self, body: str) -> list[str]:
        """A command running body as a Python script; its first argument is a
        scratch file for a pid."""
        script: Path = self.root / 'child.py'
        script.write_text('import os, subprocess, sys, time\n' + textwrap.dedent(body), encoding='utf-8')
        return [sys.executable, '-u', str(script), str(self.root / 'pid.txt')]

    def supervise(self, command: list[str], limits: Phase, drain: float = 1.0) -> tuple[Outcome, str, float]:
        out: io.BytesIO = io.BytesIO()
        started: float = time.monotonic()
        outcome: Outcome = step_watchdog.supervise(command, limits, out=out, tick=0.05, drain=drain)
        return outcome, out.getvalue().decode('utf-8'), time.monotonic() - started

    def pid(self) -> int:
        return int((self.root / 'pid.txt').read_text(encoding='utf-8'))

    def test_output_streams_through_and_the_status_stands(self) -> None:
        outcome, text, _ = self.supervise(self.child('''
            print('[1/2] Building a')
            print('[2/2] Linking b')
            sys.exit(3)
        '''), phase())
        self.assertEqual(outcome.status, 3)
        self.assertIsNone(outcome.reason)
        self.assertIn('[1/2] Building a', text)
        self.assertIn('[2/2] Linking b', text)
        self.assertNotIn('watchdog:', text)

    def test_the_first_cmake_error_is_kept_and_the_rest_are_not(self) -> None:
        outcome, _, _ = self.supervise(self.child('''
            print('-- Configuring done (9.5s)')
            print('CMake Error at cmake/sections/main.cmake:2518 (add_executable):')
            print('  Cannot find source file:')
            print('')
            print('    /cache/source/src/host/linux/services/portal_file_chooser_parse.cpp')
            print('Call Stack (most recent call first):')
            print('CMake Error at CMakeLists.txt:9 (message):')
            print('  a second error')
            sys.exit(1)
        '''), phase())
        self.assertEqual(outcome.status, 1)
        self.assertEqual(outcome.first_cmake_error,
                         'CMake Error at cmake/sections/main.cmake:2518 (add_executable): Cannot find source file: '
                         '/cache/source/src/host/linux/services/portal_file_chooser_parse.cpp')

    def test_a_command_without_a_cmake_error_keeps_none(self) -> None:
        outcome, _, _ = self.supervise(self.child('''
            print('[1/1] Building a')
            sys.exit(2)
        '''), phase())
        self.assertEqual(outcome.first_cmake_error, '')

    def test_no_progress_trips_the_stall(self) -> None:
        outcome, text, elapsed = self.supervise(self.child('''
            print('[1/3] Building a')
            time.sleep(60)
        '''), phase(stall=0.5))
        self.assertEqual(outcome.status, step_watchdog.WATCHDOG_STATUS)
        self.assertEqual(outcome.reason, step_watchdog.STALLED)
        self.assertEqual(outcome.message, 'watchdog: build stalled')
        self.assertIn('watchdog: build stalled', text)
        self.assertLess(elapsed, TRIP_WITHIN_SECONDS)

    def test_lines_that_are_not_progress_do_not_reset_the_stall(self) -> None:
        outcome, _, elapsed = self.supervise(self.child('''
            while True:
                print('warning: still compiling')
                time.sleep(0.05)
        '''), phase(stall=0.5))
        self.assertEqual(outcome.reason, step_watchdog.STALLED)
        self.assertLess(elapsed, TRIP_WITHIN_SECONDS)

    def test_a_phase_without_patterns_counts_any_line(self) -> None:
        outcome, _, _ = self.supervise(self.child('''
            for _ in range(40):
                print('-- configuring')
                time.sleep(0.1)
        '''), phase(name='configure', stall=2.0, progress=()))
        self.assertEqual(outcome.status, 0)

    def test_the_budget_trips_while_progress_continues(self) -> None:
        outcome, text, elapsed = self.supervise(self.child('''
            count = 0
            while True:
                count += 1
                print(f'[{count}/100000] Building')
                time.sleep(0.05)
        '''), phase(budget=1.0, stall=60.0))
        self.assertEqual(outcome.status, step_watchdog.WATCHDOG_STATUS)
        self.assertEqual(outcome.reason, step_watchdog.OVER_BUDGET)
        self.assertTrue(outcome.message.startswith('watchdog: build over budget ('), outcome.message)
        self.assertIn(outcome.message, text)
        self.assertLess(elapsed, TRIP_WITHIN_SECONDS)

    def test_tests_that_started_without_finishing_are_listed(self) -> None:
        outcome, text, _ = self.supervise(self.child('''
            print('Test project /work/build')
            print('    Start   1: alpha_tests')
            print('    Start   2: beta_tests')
            print('    Start   3: gamma_tests')
            print('1/3 Test   #2: beta_tests .......................   Passed    0.01 sec')
            time.sleep(60)
        '''), phase(name='tests', stall=2.0, progress=(CTEST_FINISHED,)))
        self.assertEqual(outcome.reason, step_watchdog.STALLED)
        self.assertEqual(outcome.unfinished, ['alpha_tests', 'gamma_tests'])
        self.assertIn('2 tests started without finishing: alpha_tests, gamma_tests', text)
        self.assertIn('watchdog: tests stalled', text)

    def test_a_trip_kills_the_whole_tree(self) -> None:
        outcome, _, _ = self.supervise(self.child('''
            grandchild = subprocess.Popen([sys.executable, '-c', 'import time; time.sleep(60)'])
            with open(sys.argv[1], 'w') as stream:
                stream.write(str(grandchild.pid))
            print('[1/2] started a helper')
            time.sleep(60)
        '''), phase(stall=2.0))
        self.assertEqual(outcome.reason, step_watchdog.STALLED)
        self.assertTrue(gone_within(self.pid(), 10.0), 'the grandchild outlived the trip')

    def test_a_process_left_holding_the_output_is_killed(self) -> None:
        outcome, text, elapsed = self.supervise(self.child('''
            # It inherits the output pipe explicitly (Windows passes standard
            # handles only when asked).
            grandchild = subprocess.Popen([sys.executable, '-c', 'import time; time.sleep(60)'], stdout=sys.stdout)
            with open(sys.argv[1], 'w') as stream:
                stream.write(str(grandchild.pid))
            print('[1/1] done')
        '''), phase(), drain=0.5)
        self.assertEqual(outcome.status, 0)
        self.assertIsNone(outcome.reason)
        self.assertIn('still holds its output', text)
        self.assertLess(elapsed, TRIP_WITHIN_SECONDS)
        self.assertTrue(gone_within(self.pid(), 10.0), 'the straggler outlived the step')


class LedgerTests(unittest.TestCase):
    def test_names_are_read_from_start_and_completion_lines(self) -> None:
        ledger: step_watchdog.TestLedger = step_watchdog.TestLedger()
        line: str
        for line in ('      Start  9: gui_forms_short_tests',
                     '      Start 10: gui_forms_a_name_long_enough_to_meet_the_dots',
                     '      Start 11: gui_forms_hung_tests',
                     ' 1/11 Test  #9: gui_forms_short_tests ..........***Failed    0.20 sec',
                     ' 2/11 Test #10: gui_forms_a_name_long_enough_to_meet_the_dots.....***Timeout  60.01 sec'):
            ledger.feed(line)
        self.assertEqual(ledger.unfinished(), ['gui_forms_hung_tests'])

    def test_progress_patterns(self) -> None:
        build: Phase = phase()
        self.assertTrue(step_watchdog.is_progress(build, '[12/345] Building CXX object tests/a.cpp.o'))
        self.assertFalse(step_watchdog.is_progress(build, 'ninja: build stopped: subcommand failed.'))
        tests: Phase = phase(name='tests', progress=(CTEST_FINISHED,))
        self.assertTrue(step_watchdog.is_progress(tests, '  3/645 Test   #3: gui_forms_x ....   Passed    0.05 sec'))
        self.assertFalse(step_watchdog.is_progress(tests, '    Start   4: gui_forms_y'))
        anything: Phase = phase(progress=())
        self.assertTrue(step_watchdog.is_progress(anything, '-- Configuring done'))
        self.assertFalse(step_watchdog.is_progress(anything, '   '))


if __name__ == '__main__':
    unittest.main()
