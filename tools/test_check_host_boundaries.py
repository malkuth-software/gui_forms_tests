"""Unit tests for check_host_boundaries.py (gui_forms_host_boundary_audit)."""
from __future__ import annotations

import argparse
import os
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_host_boundaries  # noqa: E402

# A stand-in for nm: prints the file it is given, so a "library" holds its
# own symbol list.
FAKE_NM: str = '#!/bin/sh\nshift\nshift\ncat "$1"\n'


class SymbolTests(unittest.TestCase):
    def test_string_literal_lines_are_dropped(self) -> None:
        symbols: str = '0000 R ??_C@_0BA@AppKit@theme\n0000 T gf_create\n'
        self.assertEqual(check_host_boundaries.without_string_literals(symbols), '0000 T gf_create')
        self.assertIsNone(check_host_boundaries.symbol_finding([symbols, '']))

    def test_first_pattern_in_either_library(self) -> None:
        self.assertEqual(check_host_boundaries.symbol_finding(['U _objc_msgSend', 'U _OBJC_CLASS_$_NSView']),
                         'NSView')
        self.assertEqual(check_host_boundaries.symbol_finding(['T gf_create', 'U _objc_msgSend']), 'objc_msgSend')
        self.assertIsNone(check_host_boundaries.symbol_finding(['T gf_create', 'T gf_destroy']))


class SourceTests(unittest.TestCase):
    def setUp(self) -> None:
        self.directory: tempfile.TemporaryDirectory[str] = tempfile.TemporaryDirectory()
        self.root: Path = Path(self.directory.name)
        self.include: Path = self.root / 'include'
        self.source: Path = self.root / 'src'
        path: Path
        for path in (self.include / 'gui_forms' / 'core.hpp', self.include / 'gui_forms' / 'c.h',
                     self.source / 'core' / 'a.cpp', self.source / 'host' / 'headless' / 'b.hpp',
                     self.source / 'host' / 'macos' / 'window.mm', self.source / 'host' / 'macos' / 'm.cpp',
                     self.include / 'gui_forms' / 'notes.txt'):
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text('int portable;\n', encoding='utf-8')

    def tearDown(self) -> None:
        self.directory.cleanup()

    def test_sources_are_the_portable_ones(self) -> None:
        found: list[Path] = check_host_boundaries.portable_sources(self.source, self.include)
        names: list[str] = [path.relative_to(self.root).as_posix() for path in found]
        self.assertEqual(names, ['include/gui_forms/c.h', 'include/gui_forms/core.hpp',
                                 'src/core/a.cpp', 'src/host/headless/b.hpp'])

    def test_token_in_a_portable_source(self) -> None:
        found: list[Path] = check_host_boundaries.portable_sources(self.source, self.include)
        self.assertIsNone(check_host_boundaries.source_finding(found))
        (self.source / 'host' / 'macos' / 'm.cpp').write_text('NSWindow* w;\n', encoding='utf-8')
        self.assertIsNone(check_host_boundaries.source_finding(found))
        (self.source / 'core' / 'a.cpp').write_text('// Objective-C bridge\n', encoding='utf-8')
        finding: tuple[Path, bytes] | None = check_host_boundaries.source_finding(found)
        self.assertEqual(finding, (self.source / 'core' / 'a.cpp', b'Objective-C'))


class DependencyTests(unittest.TestCase):
    def test_platform_libraries(self) -> None:
        finding = check_host_boundaries.dependency_finding
        self.assertEqual(finding('DLL Name: USER32.dll\n'), r'[Uu][Ss][Ee][Rr]32\.dll')
        self.assertEqual(finding(' NEEDED libGL.so.1\n'), r'libGL\.so')
        self.assertEqual(finding('/System/Library/Frameworks/AppKit.framework/AppKit\n'), 'AppKit.framework')
        self.assertIsNone(finding('DLL Name: KERNEL32.dll\nDLL Name: msvcrt.dll\n'))

    def test_command_per_system(self) -> None:
        self.assertEqual(check_host_boundaries.dependency_command('Darwin', None), ['otool', '-L'])
        self.assertEqual(check_host_boundaries.dependency_command('Windows', 'llvm-objdump'), ['llvm-objdump', '-p'])


@unittest.skipUnless(os.name == 'posix', 'the stand-in nm is a shell script')
class AuditTests(unittest.TestCase):
    def setUp(self) -> None:
        self.directory: tempfile.TemporaryDirectory[str] = tempfile.TemporaryDirectory()
        self.root: Path = Path(self.directory.name)
        self.nm: Path = self.root / 'nm'
        self.nm.write_text(FAKE_NM, encoding='utf-8')
        self.nm.chmod(0o755)
        self.core: Path = self.root / 'libcore.a'
        self.headless: Path = self.root / 'libheadless.a'
        self.core.write_text('0000 T gf_create\n', encoding='utf-8')
        self.headless.write_text('0000 T gf_headless\n', encoding='utf-8')
        (self.root / 'include').mkdir()
        (self.root / 'src' / 'core').mkdir(parents=True)
        (self.root / 'include' / 'a.hpp').write_text('int a;\n', encoding='utf-8')

    def tearDown(self) -> None:
        self.directory.cleanup()

    def arguments(self) -> argparse.Namespace:
        listed: list[str] = ['--core-library', str(self.core), '--headless-library', str(self.headless),
                             '--portable-source-directory', str(self.root / 'src'),
                             '--public-include-directory', str(self.root / 'include'),
                             '--target-system', 'Linux', f'--nm={self.nm}', '--objdump=']
        parsed: argparse.Namespace = check_host_boundaries.parse_arguments(listed)
        return parsed

    def test_passes_and_reports(self) -> None:
        timings: check_host_boundaries.Timings = check_host_boundaries.Timings()
        report: str = check_host_boundaries.audit(self.arguments(), timings)
        self.assertTrue(report.startswith('host_boundary_audit=passed\ncore_bytes=17\n'))
        self.assertTrue(report.endswith('dependencies:\nnot supplied'))

    def test_symbol_in_the_headless_library_fails(self) -> None:
        self.headless.write_text('0000 T gf_headless\n     U _OBJC_CLASS_$_NSWindow\n', encoding='utf-8')
        timings: check_host_boundaries.Timings = check_host_boundaries.Timings()
        with self.assertRaisesRegex(check_host_boundaries.AuditFailure, 'AppKit symbol: NSWindow'):
            check_host_boundaries.audit(self.arguments(), timings)

    def test_absent_input_fails(self) -> None:
        self.core.unlink()
        timings: check_host_boundaries.Timings = check_host_boundaries.Timings()
        with self.assertRaisesRegex(check_host_boundaries.AuditFailure, 'input is absent'):
            check_host_boundaries.audit(self.arguments(), timings)

    def test_failing_nm_is_reported(self) -> None:
        self.nm.write_text('#!/bin/sh\necho broken >&2\nexit 3\n', encoding='utf-8')
        timings: check_host_boundaries.Timings = check_host_boundaries.Timings()
        with self.assertRaisesRegex(check_host_boundaries.AuditFailure, 'nm failed for portable core: broken'):
            check_host_boundaries.audit(self.arguments(), timings)


if __name__ == '__main__':
    unittest.main()
