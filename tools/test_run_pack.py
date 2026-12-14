#!/usr/bin/env python3
"""Tests for run_pack.py: a cross-compiled suite reaches its test host whole, and runs nowhere else."""
from __future__ import annotations
from pathlib import Path
import subprocess
import tarfile
import tempfile
import unittest

import ci_tests
import run_pack


def checkout(root: Path) -> Path:
    """A git checkout with one commit, a build tree and an unpacked cache, as ci_tests.py leaves them."""
    work: Path = root / 'gui_forms_tests'
    build: Path = work / '.build' / 'linux-arm64'
    cache: Path = work / '.cache' / 'test-cache' / ('0' * 40 + '-linux-arm64')
    files: dict[str, str] = {
        'README.md': 'tests\n',
        '.build/linux-arm64/CTestTestfile.cmake': 'add_test(a "a")\n',
        '.build/linux-arm64/gui_forms_widget_tests': 'program\n',
        '.build/linux-arm64/themes/harbour.css': 'fixture\n',
        '.build/linux-arm64/tests/CTestTestfile.cmake': 'subdirs()\n',
        '.build/linux-arm64/CMakeFiles/gui_forms_widget_tests.dir/widget.cpp.o': 'object\n',
        '.build/linux-arm64/runner.main.o': 'object\n',
        '.build/linux-arm64/.ninja_deps': 'deps\n',
        '.build/linux-arm64/.ninja_log': 'log\n',
        f'.cache/test-cache/{cache.name}/GUIFormsTestCache.cmake': 'loader\n',
        f'.cache/test-cache/{cache.name}/lib/libgui_forms_core.a': 'archive\n',
        f'.cache/test-cache/{cache.name}/source/assets/fonts/a.ttf': 'font\n',
        f'.cache/test-cache/{cache.name}/template_harness/.git/HEAD': 'ref\n',
        f'.cache/test-cache/{cache.name}/template_harness/harness/pinned_lld.py': 'tool\n',
    }
    name: str
    text: str
    for name, text in files.items():
        path: Path = work / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding='utf-8')
    (build / 'gui_forms_widget_tests').chmod(0o755)
    (work / '.gitignore').write_text('.build/\n.cache/\n.ci/\n', encoding='utf-8')
    for command in (['init', '-q'], ['add', '-A'],
                    ['-c', 'user.name=t', '-c', 'user.email=t@example.invalid', 'commit', '-q', '-m', 'c']):
        subprocess.run(['git', '-C', str(work), *command], check=True, capture_output=True)
    return work


def names(pack: Path) -> set[str]:
    archive: tarfile.TarFile
    with tarfile.open(pack, 'r:gz') as archive:
        return {member.name for member in archive.getmembers() if member.isfile()}


class PackContentClass(unittest.TestCase):
    """What a run reads goes in; what only a build reads stays out."""

    def test_the_pack_holds_what_a_run_reads_and_no_build_scratch(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            work: Path = checkout(Path(scratch))
            build: Path = work / '.build' / 'linux-arm64'
            cache: Path = next((work / '.cache' / 'test-cache').iterdir())
            pack: Path = Path(scratch) / 'pack.tar.gz'
            run_pack.write(pack, 'linux-arm64', build, cache, None, work)
            held: set[str] = names(pack)
            for name in (run_pack.MANIFEST, '.build/linux-arm64/CTestTestfile.cmake',
                         '.build/linux-arm64/gui_forms_widget_tests', '.build/linux-arm64/themes/harbour.css',
                         '.build/linux-arm64/tests/CTestTestfile.cmake', '.build/linux-arm64/.ninja_log',
                         f'.cache/test-cache/{cache.name}/GUIFormsTestCache.cmake',
                         f'.cache/test-cache/{cache.name}/source/assets/fonts/a.ttf',
                         f'.cache/test-cache/{cache.name}/template_harness/harness/pinned_lld.py'):
                self.assertIn(name, held)
            for name in held:
                self.assertFalse(name.endswith(('.o', '.obj', '.a', '.ninja_deps')), name)
                self.assertNotIn('/CMakeFiles/', name)
                self.assertNotIn('/.git/', name)

    def test_an_unpacked_pack_keeps_the_programs_runnable(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            work: Path = checkout(Path(scratch))
            build: Path = work / '.build' / 'linux-arm64'
            cache: Path = next((work / '.cache' / 'test-cache').iterdir())
            pack: Path = Path(scratch) / 'pack.tar.gz'
            run_pack.write(pack, 'linux-arm64', build, cache, ['a'], work)
            subprocess.run(['rm', '-rf', str(work / '.build'), str(work / '.cache'), str(work / '.ci')], check=True)
            manifest: dict = run_pack.unpack(pack, 'linux-arm64', work)
            self.assertEqual(manifest['tests'], ['a'])
            self.assertTrue((build / 'gui_forms_widget_tests').stat().st_mode & 0o111)

    def test_a_tree_without_tests_is_not_packed(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            work: Path = checkout(Path(scratch))
            empty: Path = work / '.build' / 'other'
            empty.mkdir()
            with self.assertRaises(run_pack.PackRefused):
                run_pack.write(Path(scratch) / 'pack.tar.gz', 'linux-arm64', empty, empty, None, work)


class PackPlaceClass(unittest.TestCase):
    """A pack runs only on its platform, at its revision and at its checkout path, refused before unpacking."""

    def pack(self, scratch: Path) -> tuple[Path, Path]:
        work: Path = checkout(scratch)
        build: Path = work / '.build' / 'linux-arm64'
        cache: Path = next((work / '.cache' / 'test-cache').iterdir())
        pack: Path = scratch / 'pack.tar.gz'
        run_pack.write(pack, 'linux-arm64', build, cache, None, work)
        return work, pack

    def test_its_own_place_is_accepted(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            work, pack = self.pack(Path(scratch))
            run_pack.check(run_pack.read_manifest(pack), 'linux-arm64', work)

    def test_another_platform_is_refused(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            work, pack = self.pack(Path(scratch))
            with self.assertRaises(run_pack.PackRefused):
                run_pack.unpack(pack, 'linux-x64', work)

    def test_another_revision_is_refused(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            work, pack = self.pack(Path(scratch))
            (work / 'README.md').write_text('changed\n', encoding='utf-8')
            subprocess.run(['git', '-C', str(work), '-c', 'user.name=t', '-c', 'user.email=t@example.invalid',
                            'commit', '-q', '-am', 'd'], check=True, capture_output=True)
            with self.assertRaises(run_pack.PackRefused):
                run_pack.unpack(pack, 'linux-arm64', work)

    def test_another_checkout_path_is_refused(self) -> None:
        with tempfile.TemporaryDirectory() as scratch:
            work, pack = self.pack(Path(scratch))
            moved: Path = Path(scratch) / 'elsewhere'
            work.rename(moved)
            with self.assertRaises(run_pack.PackRefused):
                run_pack.unpack(pack, 'linux-arm64', moved)


class CtestSelectionClass(unittest.TestCase):
    """The test host runs the selection the build host made, and only that."""

    def test_a_selection_runs_exactly_its_names(self) -> None:
        command: list[str] = ci_tests.ctest_command(Path('/b'), 4, ['x', 'y'], 'ignored', None, 'j.xml')
        self.assertEqual(command[command.index('-R') + 1], '^(x|y)$')

    def test_no_selection_runs_the_regex_or_everything(self) -> None:
        self.assertIn('-R', ci_tests.ctest_command(Path('/b'), 4, None, 'z', None, 'j.xml'))
        self.assertNotIn('-R', ci_tests.ctest_command(Path('/b'), 4, None, None, None, 'j.xml'))

    def test_the_linux_target_follows_the_platform(self) -> None:
        self.assertEqual(ci_tests.linux_target('linux-arm64'), 'arm64')
        self.assertIsNone(ci_tests.linux_target('windows-arm64'))


if __name__ == '__main__':
    unittest.main()
