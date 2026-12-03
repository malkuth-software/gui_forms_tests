#!/usr/bin/env python3
"""Tests for ci_tests.py: the cache's settings remapped to this machine, and template_harness beside the cache's
source at its pin."""
from __future__ import annotations
import hashlib
import json
import os
import subprocess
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


def git(*arguments: str) -> str:
    completed: subprocess.CompletedProcess[str] = subprocess.run(['git', *arguments], capture_output=True, text=True,
                                                                 check=True)
    return completed.stdout.strip()


def harness_repository(root: Path) -> tuple[Path, str]:
    """A local template_harness with one commit, and that commit."""
    harness: Path = root / 'template_harness'
    (harness / 'harness').mkdir(parents=True)
    (harness / 'harness' / 'pinned_lld.py').write_text('# stand-in\n', encoding='utf-8')
    git('init', '-q', str(harness))
    git('-C', str(harness), 'add', '-A')
    git('-C', str(harness), '-c', 'user.name=t', '-c', 'user.email=t@example.invalid', 'commit', '-q', '-m', 'h')
    return harness, git('-C', str(harness), 'rev-parse', 'HEAD')


def cache_with_lock(root: Path, commit: str) -> Path:
    cache: Path = root / 'cache'
    (cache / 'source').mkdir(parents=True)
    (cache / 'source' / 'harness.lock').write_text(
        f'[harness]\nrepository = "malkuth-software/template_harness"\ncommit = "{commit}"\n', encoding='utf-8')
    return cache


class HarnessPlacementTests(unittest.TestCase):
    """GUI.Forms' cmake/llvm22.cmake finds template_harness beside the cache's source/ (pinned macOS linker)."""

    def test_the_pinned_harness_is_placed_beside_the_source_and_kept(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            root: Path = Path(scratch)
            sibling, commit = harness_repository(root)
            cache: Path = cache_with_lock(root, commit)
            placed: Path = ci_tests.place_harness(cache, sibling)
            self.assertEqual(placed, cache / 'template_harness')
            self.assertEqual(ci_tests.git_head(placed), commit)
            self.assertTrue((placed / 'harness' / 'pinned_lld.py').is_file())
            marker: Path = placed / 'kept'
            marker.write_text('', encoding='utf-8')
            ci_tests.place_harness(cache, sibling)
            self.assertTrue(marker.exists(), 'a harness already at the pin is kept')

    def test_a_harness_at_another_commit_is_replaced(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            root: Path = Path(scratch)
            sibling, first = harness_repository(root)
            (sibling / 'harness' / 'toolchain.lock').write_text('schema = 1\n', encoding='utf-8')
            git('-C', str(sibling), 'add', '-A')
            git('-C', str(sibling), '-c', 'user.name=t', '-c', 'user.email=t@example.invalid', 'commit', '-q', '-m',
                'second')
            second: str = git('-C', str(sibling), 'rev-parse', 'HEAD')
            cache: Path = cache_with_lock(root, first)
            ci_tests.place_harness(cache, sibling)
            (cache / 'source' / 'harness.lock').write_text(
                f'[harness]\nrepository = "malkuth-software/template_harness"\ncommit = "{second}"\n',
                encoding='utf-8')
            placed: Path = ci_tests.place_harness(cache, sibling)
            self.assertEqual(ci_tests.git_head(placed), second)
            self.assertTrue((placed / 'harness' / 'toolchain.lock').is_file())

    def test_a_lock_without_a_pin_is_refused(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            cache: Path = Path(scratch) / 'cache'
            (cache / 'source').mkdir(parents=True)
            (cache / 'source' / 'harness.lock').write_text('[harness]\n', encoding='utf-8')
            with self.assertRaisesRegex(ValueError, 'names no'):
                ci_tests.place_harness(cache, Path(scratch) / 'none')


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


CI_LLD: str = '/Users/runner/work/gui_forms/gui_forms/.toolchain/lld/4929db7/ld64.lld'


class CompileShardTests(unittest.TestCase):
    """gui_forms_tests#12: a cold Windows build of the suite outgrew one job
    (1411 of 2005 steps in 20 minutes), so shards compile its objects into
    ccache for the tests job."""

    COMMANDS: str = (
        '/usr/bin/ccache /usr/bin/clang++ -DX -I/a/include -o CMakeFiles/a.dir/tests/a.cpp.o -c /a/tests/a.cpp\n'
        'D:\\toolchain\\ccache.EXE D:\\toolchain\\clang++.exe -isystem "D:/a/own runtime/include" '
        '-o CMakeFiles/b.dir/tests/b.cpp.obj -c D:/a/tests/b.cpp\n'
        'clang++ -o "CMakeFiles/c d.dir/tests/c.cpp.obj" -c "D:/a/tests/c d.cpp"\n'
        'clang++ CMakeFiles/a.dir/tests/a.cpp.o -o gui_forms_a_tests.exe\n'
        'cmake -E echo "unbalanced\n'
        'clang++ -o CMakeFiles/a.dir/tests/a.cpp.o -c /a/tests/a.cpp\n')

    def test_the_shard_argument(self) -> None:
        self.assertEqual(ci_tests.parse_shard('2/3'), (2, 3))
        for text in ('0/3', '4/3', '3', '1/0', 'a/b', '1/2/3'):
            with self.assertRaises(ValueError):
                ci_tests.parse_shard(text)

    def test_the_objects_are_the_compile_outputs_once_each(self) -> None:
        self.assertEqual(ci_tests.command_objects(self.COMMANDS),
                         ['CMakeFiles/a.dir/tests/a.cpp.o', 'CMakeFiles/b.dir/tests/b.cpp.obj',
                          'CMakeFiles/c d.dir/tests/c.cpp.obj'])

    def test_the_shards_deal_every_object_once(self) -> None:
        objects: list[str] = [f'o{number:02}.obj' for number in range(10)]
        shards: list[list[str]] = [ci_tests.shard_objects(list(reversed(objects)), index, 3) for index in (1, 2, 3)]
        self.assertEqual([len(shard) for shard in shards], [4, 3, 3])
        self.assertEqual(sorted(sum(shards, [])), objects)
        self.assertEqual(shards[0][:2], ['o00.obj', 'o03.obj'])

    def test_the_sources_are_the_compile_inputs(self) -> None:
        self.assertEqual(ci_tests.command_sources(self.COMMANDS),
                         {'CMakeFiles/a.dir/tests/a.cpp.o': '/a/tests/a.cpp',
                          'CMakeFiles/b.dir/tests/b.cpp.obj': 'D:/a/tests/b.cpp',
                          'CMakeFiles/c d.dir/tests/c.cpp.obj': 'D:/a/tests/c d.cpp'})

    def test_the_weights_are_the_source_sizes(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            build: Path = Path(directory) / 'build'
            build.mkdir()
            (Path(directory) / 'big.cpp').write_text('x' * 900, encoding='utf-8')
            (build / 'small.cpp').write_text('x' * 100, encoding='utf-8')
            (build / 'empty.cpp').write_text('', encoding='utf-8')
            weights: dict[str, int] = ci_tests.object_weights(build, {
                'big.o': str(Path(directory) / 'big.cpp'), 'small.o': 'small.cpp', 'empty.o': 'empty.cpp',
                'gone.o': 'gone.cpp'})
        self.assertEqual(weights, {'big.o': 900, 'small.o': 100, 'empty.o': 1, 'gone.o': 100})

    def test_weighted_shards_balance_and_cover_every_object_once(self) -> None:
        weights: dict[str, int] = {'a': 50, 'b': 40, 'c': 30, 'd': 20, 'e': 10, 'f': 10, 'g': 5}
        objects: list[str] = list(weights) + ['h']
        shards: list[list[str]] = [ci_tests.shard_objects(objects, index, 3, weights) for index in (1, 2, 3)]
        self.assertEqual(sorted(sum(shards, [])), sorted(objects))
        loads: list[int] = [sum(weights.get(name, 1) for name in shard) for shard in shards]
        self.assertLessEqual(max(loads) - min(loads), 10)
        self.assertEqual(shards, [['a', 'f'], ['b', 'e', 'g'], ['c', 'd', 'h']])
        self.assertEqual(ci_tests.shard_objects(objects, 2, 3), ['b', 'e', 'h'])

    def test_the_batches_keep_the_command_line_within_the_limit(self) -> None:
        prefix: list[str] = ['ninja', '-C', 'build']
        items: list[str] = [f'CMakeFiles/t.dir/tests/unit_{number:03}.cpp.obj' for number in range(100)]
        batches: list[list[str]] = ci_tests.command_batches(prefix, items, 400)
        self.assertGreater(len(batches), 1)
        self.assertTrue(all(len(' '.join(batch)) <= 400 for batch in batches))
        self.assertTrue(all(batch[:3] == prefix for batch in batches))
        self.assertEqual([item for batch in batches for item in batch[3:]], items)
        self.assertEqual(ci_tests.command_batches(prefix, ['a-name-longer-than-the-limit'], 10),
                         [[*prefix, 'a-name-longer-than-the-limit']])
        self.assertEqual(ci_tests.command_batches(prefix, []), [])

    def shard_run(self, statuses: list[int]) -> tuple[int, list[list[str]]]:
        """compile_shard over 300 objects in batches of 100, each batch ending with the next status."""
        commands: str = ''.join(f'clang++ -o CMakeFiles/t.dir/u{number:03}.cpp.o -c u{number:03}.cpp\n'
                                for number in range(300))
        ran: list[list[str]] = []

        def supervised(command: list[str], limits: step_watchdog.Phase) -> None:
            ran.append(command)
            status: int = statuses[len(ran) - 1]
            if status != 0:
                raise subprocess.CalledProcessError(status, command)

        limits: step_watchdog.Phase = ci_tests.phase('compile shard', time.monotonic(), 20.0, 5.0, None, ())
        with tempfile.TemporaryDirectory() as directory, \
                mock.patch.object(ci_tests.subprocess, 'check_output', return_value=commands), \
                mock.patch.object(ci_tests, 'run_supervised', side_effect=supervised), \
                mock.patch.object(ci_tests, 'command_batches',
                                  side_effect=lambda prefix, items: [[*prefix, *items[at:at + 100]]
                                                                     for at in range(0, len(items), 100)]):
            status: int = ci_tests.compile_shard(Path(directory), 1, 1, 4, limits)
        return status, ran

    def test_a_failed_batch_leaves_the_others_running(self) -> None:
        status, ran = self.shard_run([0, 1, 0])
        self.assertEqual(status, 1)
        self.assertEqual(len(ran), 3)
        self.assertEqual(ran[0][:6], ['ninja', '-C', ran[0][2], '-k', '0', '-j'])
        self.assertEqual(sum(len(command) - 7 for command in ran), 300)

    def test_a_watchdog_trip_stops_the_shard(self) -> None:
        status, ran = self.shard_run([step_watchdog.WATCHDOG_STATUS, 0, 0])
        self.assertEqual(status, step_watchdog.WATCHDOG_STATUS)
        self.assertEqual(len(ran), 1)


class LinkerTests(unittest.TestCase):
    """gui_forms_tests#12: the cache's settings named gui_forms CI's pinned
    ld64.lld by path; the consumer finds the pinned lld itself and checks it
    by identity."""

    def test_the_lld_flags_leave_the_link_settings(self) -> None:
        recorded: str = (f'set(CMAKE_EXE_LINKER_FLAGS "-fuse-ld=lld \\"--ld-path={CI_LLD}\\" -Wl,-adhoc_codesign '
                         f'-nostdlib++" CACHE STRING "gui_forms test cache setting")\n'
                         f'set(CMAKE_SHARED_LINKER_FLAGS "-fsanitize=address -fuse-ld=lld --ld-path={CI_LLD}" '
                         f'CACHE STRING "gui_forms test cache setting")\n'
                         'set(CMAKE_CXX_FLAGS "-fuse-ld=lld" CACHE STRING "gui_forms test cache setting")\n')
        text: str
        changed: int
        text, changed = ci_tests.without_lld_flags(recorded)
        self.assertEqual(changed, 2)
        self.assertNotIn('ld-path', text)
        self.assertIn('set(CMAKE_EXE_LINKER_FLAGS "-Wl,-adhoc_codesign -nostdlib++" CACHE STRING', text)
        self.assertIn('set(CMAKE_SHARED_LINKER_FLAGS "-fsanitize=address" CACHE STRING', text)
        self.assertIn('set(CMAKE_CXX_FLAGS "-fuse-ld=lld" CACHE STRING', text)

    def test_settings_without_lld_flags_stay(self) -> None:
        recorded: str = 'set(CMAKE_EXE_LINKER_FLAGS "-Wl,-x" CACHE STRING "")\n'
        self.assertEqual(ci_tests.without_lld_flags(recorded), (recorded, 0))

    def test_local_settings_drop_the_recorded_linker(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            root: Path = Path(scratch)
            (root / 'cache').mkdir()
            (root / 'cache' / 'settings.cmake').write_text(
                f'set(CMAKE_EXE_LINKER_FLAGS "-fuse-ld=lld \\"--ld-path={CI_LLD}\\"" CACHE STRING "")\n',
                encoding='utf-8')
            with mock.patch.dict('os.environ', {}, clear=False):
                for name in ('GUI_FORMS_LLVM_RUNTIME', 'GUI_FORMS_HOST_TOOLS_DIR'):
                    os.environ.pop(name, None)
                text: str = ci_tests.local_settings(root / 'cache', root / 'build').read_text(encoding='utf-8')
        self.assertEqual(text, 'set(CMAKE_EXE_LINKER_FLAGS "" CACHE STRING "")\n')

    def configured(self, root: Path, program: Path | None, identity: dict[str, str] | None) -> str | None:
        (root / 'cache').mkdir()
        (root / 'build').mkdir()
        manifest: dict[str, object] = {'format': 1}
        if identity is not None:
            manifest['linker'] = identity
        (root / 'cache' / 'manifest.json').write_text(json.dumps(manifest), encoding='utf-8')
        entry: str = f'GUI_FORMS_LLD:FILEPATH={program.as_posix()}\n' if program is not None else ''
        (root / 'build' / 'CMakeCache.txt').write_text('CMAKE_BUILD_TYPE:STRING=Release\n' + entry, encoding='utf-8')
        return ci_tests.check_linker(root / 'cache', root / 'build')

    def test_the_pinned_linker_found_here_matches(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            root: Path = Path(scratch)
            program: Path = root / 'here' / 'ld64.lld'
            program.parent.mkdir()
            program.write_bytes(b'patched lld')
            identity: dict[str, str] = {'name': 'ld64.lld', 'tag': 'lld-22.1.8-gf1',
                                        'program_sha256': hashlib.sha256(b'patched lld').hexdigest()}
            self.assertIsNone(self.configured(root, program, identity))

    def test_another_linker_is_refused(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            root: Path = Path(scratch)
            program: Path = root / 'here' / 'ld64.lld'
            program.parent.mkdir()
            program.write_bytes(b'homebrew lld')
            identity: dict[str, str] = {'name': 'ld64.lld', 'tag': 'lld-22.1.8-gf1',
                                        'program_sha256': hashlib.sha256(b'patched').hexdigest()}
            self.assertIn('not the cache', self.configured(root, program, identity) or '')

    def test_an_unpinned_linker_is_not_checked(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            root: Path = Path(scratch)
            program: Path = root / 'here' / 'ld.lld'
            program.parent.mkdir()
            program.write_bytes(b'distribution lld')
            identity: dict[str, str] = {'name': 'ld.lld', 'program_sha256': 'b' * 64}
            self.assertIsNone(self.configured(root, program, identity))

    def test_no_linker_configured_is_refused_when_the_cache_records_one(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            identity: dict[str, str] = {'name': 'ld64.lld', 'tag': 'lld-22.1.8-gf1', 'program_sha256': 'a' * 64}
            self.assertIn('names no linker', self.configured(Path(scratch), None, identity) or '')

    def test_a_cache_without_an_identity_is_not_checked(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            self.assertIsNone(self.configured(Path(scratch), None, None))


if __name__ == '__main__':
    unittest.main()
