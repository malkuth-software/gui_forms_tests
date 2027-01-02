#!/usr/bin/env python3
"""Runs one CI step's command under a watchdog that ends a hang early.

The owner's budget (2026-11-29): "30 minutes is the budget. if it goes over
50 minutes this is a problem. if any test goes over 1 minute this is a
problem." GitHub's timeout-minutes cancels a job with no record of what was
running (gui_forms_tests#11 lost 100 minutes to one hung test that way); this
module ends the step from within, first, and says what hung.

supervise(command, phase) starts the command and streams its output through
unbuffered (stdout and stderr merged, written as it arrives), so the log stays
live. It trips when either rule fires:

- over budget: the phase's wall-clock deadline passes;
- stalled: no progress line for phase.stall_seconds. What counts as progress
  is the phase's patterns: ninja's "[n/N]" lines for a build (NINJA_PROGRESS),
  ctest's completion lines for a test run (CTEST_FINISHED), any line at all
  when the phase names no pattern.

On a trip it prints the ctest tests that started without finishing (ctest's
"Start" lines less its completion lines), kills the whole process tree and
returns WATCHDOG_STATUS with the message "watchdog: <phase> stalled" or
"watchdog: <phase> over budget (<n> min)".

The tree: on Windows the command starts suspended, joins a Job Object with
JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE (through ctypes, no dependency) and only
then runs, so every process it starts is in the job; a kill terminates the
job, and the job also dies with this process. On POSIX the command leads a
new session, and a kill signals its process group (SIGTERM, then SIGKILL after
KILL_GRACE_SECONDS). A process that leaves the job (a breakaway) or the group
(its own setsid) escapes; no first-party test does either.

A command that exits while something it started still holds the output pipe
(the shape of the attach test's hang: ctest waits on a grandchild's pipe) is
given DRAIN_SECONDS to close it; then the tree is killed, the step is told so,
and the command's own status stands.

The module is self-contained (standard library only) so it can move to
template_harness for every repository's CI. tools/ci_tests.py uses it;
tools/test_step_watchdog.py tests it with fake child scripts.
"""
from __future__ import annotations

from dataclasses import dataclass, field
import os
import re
import signal
import subprocess
import sys
import threading
import time
from typing import BinaryIO

# The status a trip returns: timeout(1)'s, so a caller can tell a trip from a
# failing command.
WATCHDOG_STATUS: int = 124
STALLED: str = 'stalled'
OVER_BUDGET: str = 'over budget'
# Seconds between a POSIX group's SIGTERM and its SIGKILL.
KILL_GRACE_SECONDS: float = 5.0
# Seconds the output pipe may stay open after the command exits.
DRAIN_SECONDS: float = 10.0
# Seconds between the supervisor's checks.
TICK_SECONDS: float = 0.25

NINJA_PROGRESS: re.Pattern[str] = re.compile(r'^\[\d+/\d+\]')
CTEST_STARTED: re.Pattern[str] = re.compile(r'^\s*Start\s+\d+:\s+(\S+)')
# "  12/645 Test  #12: gui_forms_x_tests ......   Passed    0.05 sec", and the
# same prefix for ***Failed, ***Timeout, ***Skipped and ***Not Run.
# The name ends at a space, or at the padding dots when it is too long for a
# space before them.
CTEST_FINISHED: re.Pattern[str] = re.compile(r'^\s*\d+/\d+\s+Test\s+#\d+:\s+(\S+?)(?=\s|\.\.|$)')


@dataclass(frozen=True)
class Phase:
    """One supervised command's limits.

    deadline is a time.monotonic() value; budget_minutes is what the trip
    message names (a phase sharing another's budget names the shared one).
    progress empty means any output line is progress."""
    name: str
    deadline: float
    stall_seconds: float
    budget_minutes: float
    progress: tuple[re.Pattern[str], ...] = ()


@dataclass
class TestLedger:
    """The ctest tests seen starting and finishing, in start order."""
    started: dict[str, None] = field(default_factory=dict)
    finished: set[str] = field(default_factory=set)

    def feed(self, line: str) -> None:
        found: re.Match[str] | None = CTEST_STARTED.match(line)
        if found is not None:
            self.started[found.group(1)] = None
            return
        found = CTEST_FINISHED.match(line)
        if found is not None:
            self.finished.add(found.group(1))

    def unfinished(self) -> list[str]:
        return [name for name in self.started if name not in self.finished]


def is_progress(phase: Phase, line: str) -> bool:
    """Whether line counts as progress for phase."""
    if not phase.progress:
        return bool(line.strip())
    return any(pattern.search(line) is not None for pattern in phase.progress)


@dataclass
class Outcome:
    """What supervise() saw: the status to return (the command's, or
    WATCHDOG_STATUS on a trip), the trip's reason and message (None when it did
    not trip) and the tests that had started without finishing."""
    status: int
    reason: str | None = None
    message: str | None = None
    unfinished: list[str] = field(default_factory=list)
    # The command's first CMake error, its lines joined: "" when it printed none.
    first_cmake_error: str = ''


class _WindowsJob:
    """A Job Object that kills its processes when closed (Windows only)."""

    def __init__(self) -> None:
        import ctypes
        from ctypes import wintypes
        self._ctypes = ctypes
        kernel32 = ctypes.WinDLL('kernel32', use_last_error=True)
        kernel32.CreateJobObjectW.argtypes = (wintypes.LPVOID, wintypes.LPCWSTR)
        kernel32.CreateJobObjectW.restype = wintypes.HANDLE
        kernel32.SetInformationJobObject.argtypes = (wintypes.HANDLE, ctypes.c_int, wintypes.LPVOID,
                                                     wintypes.DWORD)
        kernel32.SetInformationJobObject.restype = wintypes.BOOL
        kernel32.AssignProcessToJobObject.argtypes = (wintypes.HANDLE, wintypes.HANDLE)
        kernel32.AssignProcessToJobObject.restype = wintypes.BOOL
        kernel32.TerminateJobObject.argtypes = (wintypes.HANDLE, wintypes.UINT)
        kernel32.TerminateJobObject.restype = wintypes.BOOL
        kernel32.OpenProcess.argtypes = (wintypes.DWORD, wintypes.BOOL, wintypes.DWORD)
        kernel32.OpenProcess.restype = wintypes.HANDLE
        kernel32.CloseHandle.argtypes = (wintypes.HANDLE,)
        kernel32.CloseHandle.restype = wintypes.BOOL
        self._kernel32 = kernel32
        ntdll = ctypes.WinDLL('ntdll')
        ntdll.NtResumeProcess.argtypes = (wintypes.HANDLE,)
        ntdll.NtResumeProcess.restype = ctypes.c_long
        self._ntdll = ntdll

        class BasicLimits(ctypes.Structure):
            _fields_ = [('PerProcessUserTimeLimit', ctypes.c_int64), ('PerJobUserTimeLimit', ctypes.c_int64),
                        ('LimitFlags', wintypes.DWORD), ('MinimumWorkingSetSize', ctypes.c_size_t),
                        ('MaximumWorkingSetSize', ctypes.c_size_t), ('ActiveProcessLimit', wintypes.DWORD),
                        ('Affinity', ctypes.c_size_t), ('PriorityClass', wintypes.DWORD),
                        ('SchedulingClass', wintypes.DWORD)]

        class IoCounters(ctypes.Structure):
            _fields_ = [(name, ctypes.c_uint64) for name in
                        ('ReadOperationCount', 'WriteOperationCount', 'OtherOperationCount', 'ReadTransferCount',
                         'WriteTransferCount', 'OtherTransferCount')]

        class ExtendedLimits(ctypes.Structure):
            _fields_ = [('BasicLimitInformation', BasicLimits), ('IoInfo', IoCounters),
                        ('ProcessMemoryLimit', ctypes.c_size_t), ('JobMemoryLimit', ctypes.c_size_t),
                        ('PeakProcessMemoryUsed', ctypes.c_size_t), ('PeakJobMemoryUsed', ctypes.c_size_t)]

        self._handle = kernel32.CreateJobObjectW(None, None)
        if not self._handle:
            raise OSError(ctypes.get_last_error(), 'CreateJobObjectW failed')
        limits: ExtendedLimits = ExtendedLimits()
        limits.BasicLimitInformation.LimitFlags = 0x2000  # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
        job_object_extended_limit_information: int = 9
        if not kernel32.SetInformationJobObject(self._handle, job_object_extended_limit_information,
                                                ctypes.byref(limits), ctypes.sizeof(limits)):
            error: int = ctypes.get_last_error()
            self.close()
            raise OSError(error, 'SetInformationJobObject failed')

    def assign_and_resume(self, pid: int) -> None:
        """Puts the suspended process pid into the job, then resumes it. The
        process is resumed even when the assignment fails (then raises)."""
        # PROCESS_SET_QUOTA | PROCESS_TERMINATE | PROCESS_SUSPEND_RESUME
        process = self._kernel32.OpenProcess(0x0100 | 0x0001 | 0x0800, False, pid)
        if not process:
            raise OSError(self._ctypes.get_last_error(), f'OpenProcess({pid}) failed')
        try:
            assigned: bool = bool(self._kernel32.AssignProcessToJobObject(self._handle, process))
            error: int = self._ctypes.get_last_error()
            self._ntdll.NtResumeProcess(process)
        finally:
            self._kernel32.CloseHandle(process)
        if not assigned:
            raise OSError(error, 'AssignProcessToJobObject failed')

    def terminate(self) -> None:
        if self._handle:
            self._kernel32.TerminateJobObject(self._handle, 1)

    def close(self) -> None:
        if self._handle:
            self._kernel32.CloseHandle(self._handle)
            self._handle = None


class _Tree:
    """The started command and everything it starts, killed as one."""

    def __init__(self, command: list[str], cwd: str | None, env: dict[str, str] | None) -> None:
        self.job: _WindowsJob | None = None
        if os.name == 'nt':
            create_suspended: int = 0x00000004
            self.process: subprocess.Popen[bytes] = subprocess.Popen(
                command, cwd=cwd, env=env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT, bufsize=0,
                creationflags=create_suspended | subprocess.CREATE_NEW_PROCESS_GROUP)
            try:
                self.job = _WindowsJob()
                self.job.assign_and_resume(self.process.pid)
            except OSError as error:
                # Without the job the kill falls back to taskkill /T, which
                # walks the tree the parent links still describe.
                print(f'watchdog: no job object ({error}); a kill uses taskkill /T', flush=True)
                if self.job is not None:
                    self.job.close()
                    self.job = None
                # Resuming a running process is a no-op, so this is safe
                # whether or not assign_and_resume got as far as its resume.
                self._resume_without_job()
        else:
            self.process = subprocess.Popen(command, cwd=cwd, env=env, stdin=subprocess.DEVNULL,
                                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, bufsize=0,
                                            start_new_session=True)

    def _resume_without_job(self) -> None:
        """Resumes the suspended process when the job could not be made or
        joined (NtResumeProcess leaves a running process's threads as they are)."""
        import ctypes
        from ctypes import wintypes
        kernel32 = ctypes.WinDLL('kernel32', use_last_error=True)
        kernel32.OpenProcess.argtypes = (wintypes.DWORD, wintypes.BOOL, wintypes.DWORD)
        kernel32.OpenProcess.restype = wintypes.HANDLE
        kernel32.CloseHandle.argtypes = (wintypes.HANDLE,)
        ntdll = ctypes.WinDLL('ntdll')
        ntdll.NtResumeProcess.argtypes = (wintypes.HANDLE,)
        process =kernel32.OpenProcess(0x0800, False, self.process.pid)  # PROCESS_SUSPEND_RESUME
        if process:
            ntdll.NtResumeProcess(process)
            kernel32.CloseHandle(process)

    def kill(self) -> None:
        """Kills every process of the tree; returns once the command is reaped."""
        if os.name == 'nt':
            if self.job is not None:
                self.job.terminate()
            else:
                subprocess.run(['taskkill', '/T', '/F', '/PID', str(self.process.pid)], check=False,
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        else:
            self._signal_group(signal.SIGTERM)
            try:
                self.process.wait(timeout=KILL_GRACE_SECONDS)
            except subprocess.TimeoutExpired:
                pass
            self._signal_group(signal.SIGKILL)
        try:
            self.process.wait(timeout=KILL_GRACE_SECONDS)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()

    def _signal_group(self, number: int) -> None:
        try:
            os.killpg(self.process.pid, number)
        except (ProcessLookupError, PermissionError):
            pass

    def close(self) -> None:
        if self.job is not None:
            self.job.close()
            self.job = None
        if self.process.stdout is not None:
            self.process.stdout.close()


# The most lines of the first CMake error an Outcome keeps.
CMAKE_ERROR_LINES: int = 6


class _Reader(threading.Thread):
    """Copies the command's output to out as it arrives and notes progress."""

    def __init__(self, source: BinaryIO, out: BinaryIO, phase: Phase, ledger: TestLedger, started: float) -> None:
        super().__init__(daemon=True)
        self.source: BinaryIO = source
        self.out: BinaryIO = out
        self.phase: Phase = phase
        self.ledger: TestLedger = ledger
        self.lock: threading.Lock = threading.Lock()
        self.last_progress: float = started
        self.last_line: str = ''
        # The first "CMake Error" message: its header and the indented lines under it.
        self.cmake_error: list[str] = []
        self.cmake_error_open: bool = False

    def run(self) -> None:
        pending: bytes = b''
        while True:
            try:
                chunk: bytes = os.read(self.source.fileno(), 65536)
            except OSError:
                break
            if not chunk:
                break
            self.out.write(chunk)
            self.out.flush()
            pending += chunk
            lines: list[bytes] = pending.split(b'\n')
            pending = lines.pop()
            raw: bytes
            for raw in lines:
                self._note(raw.decode('utf-8', errors='replace').rstrip('\r'))
        if pending:
            self._note(pending.decode('utf-8', errors='replace').rstrip('\r'))

    def _note(self, line: str) -> None:
        with self.lock:
            self.ledger.feed(line)
            self._note_cmake_error(line)
            if is_progress(self.phase, line):
                self.last_progress = time.monotonic()
                self.last_line = line

    def _note_cmake_error(self, line: str) -> None:
        if self.cmake_error_open:
            if line and not line[0].isspace():
                self.cmake_error_open = False
            elif line.strip() and len(self.cmake_error) < CMAKE_ERROR_LINES:
                self.cmake_error.append(line.strip())
        elif not self.cmake_error and line.startswith('CMake Error'):
            self.cmake_error.append(line.strip())
            self.cmake_error_open = True

    def first_cmake_error(self) -> str:
        with self.lock:
            return ' '.join(self.cmake_error)

    def progress(self) -> tuple[float, str]:
        with self.lock:
            return self.last_progress, self.last_line


def _report(out: BinaryIO, text: str) -> None:
    out.write((text + '\n').encode('utf-8'))
    out.flush()


def _minutes(seconds: float) -> str:
    value: float = seconds / 60.0
    return f'{value:.0f}' if value >= 1 or value == 0 else f'{value:.2g}'


def supervise(command: list[str], phase: Phase, *, cwd: str | None = None, env: dict[str, str] | None = None,
              out: BinaryIO | None = None, tick: float = TICK_SECONDS, drain: float = DRAIN_SECONDS) -> Outcome:
    """Runs command under phase's limits (see the module docstring).

    out receives the command's output and the watchdog's lines (default: this
    process's stdout, flushed first). Returns the command's status, or
    WATCHDOG_STATUS after a trip. A KeyboardInterrupt kills the tree and is
    raised again."""
    if out is None:
        sys.stdout.flush()
        out = sys.stdout.buffer
    started: float = time.monotonic()
    ledger: TestLedger = TestLedger()
    tree: _Tree = _Tree(command, cwd, env)
    assert tree.process.stdout is not None
    reader: _Reader = _Reader(tree.process.stdout, out, phase, ledger, started)
    reader.start()
    try:
        while True:
            try:
                status: int = tree.process.wait(timeout=tick)
                break
            except subprocess.TimeoutExpired:
                pass
            now: float = time.monotonic()
            reason: str | None = None
            if now >= phase.deadline:
                reason = OVER_BUDGET
            else:
                last_progress, _ = reader.progress()
                if now - last_progress >= phase.stall_seconds:
                    reason = STALLED
            if reason is not None:
                return _trip(tree, reader, ledger, phase, reason, out, now)
        reader.join(timeout=drain)
        if reader.is_alive():
            _report(out, f'watchdog: {phase.name} exited ({status}) but something it started still holds its '
                         f'output after {drain:.0f} s; killing the process tree')
            tree.kill()
            reader.join(timeout=drain)
        return Outcome(status=status, unfinished=ledger.unfinished(), first_cmake_error=reader.first_cmake_error())
    except KeyboardInterrupt:
        tree.kill()
        raise
    finally:
        tree.close()


def _trip(tree: _Tree, reader: _Reader, ledger: TestLedger, phase: Phase, reason: str, out: BinaryIO,
          now: float) -> Outcome:
    last_progress, last_line = reader.progress()
    with reader.lock:
        unfinished: list[str] = ledger.unfinished()
    if reason == STALLED:
        message: str = f'watchdog: {phase.name} stalled'
        detail: str = f'no progress for {_minutes(now - last_progress)} min'
    else:
        message = f'watchdog: {phase.name} over budget ({_minutes(phase.budget_minutes * 60)} min)'
        detail = f'last progress {_minutes(now - last_progress)} min ago'
    _report(out, f'{message}: {detail}' + (f'; last progress line: {last_line}' if last_line else ''))
    if unfinished:
        _report(out, f'watchdog: {len(unfinished)} tests started without finishing: {", ".join(unfinished)}')
    _report(out, 'watchdog: killing the process tree')
    tree.kill()
    reader.join(timeout=DRAIN_SECONDS)
    _report(out, message)
    if os.environ.get('GITHUB_ACTIONS') == 'true':
        names: str = (' (unfinished: ' + ', '.join(unfinished) + ')') if unfinished else ''
        _report(out, f'::error title=step watchdog::{message}{names}')
    return Outcome(status=WATCHDOG_STATUS, reason=reason, message=message, unfinished=unfinished,
                   first_cmake_error=reader.first_cmake_error())
