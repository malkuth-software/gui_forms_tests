#!/usr/bin/env python3
"""The host boundary audit (ctest gui_forms_host_boundary_audit).

The portable core and the headless host carry nothing of AppKit, and the
headless host's conformance program links no platform or rendering library:

- the external symbols of gui_forms_core and gui_forms_host_headless
  (`nm -g`) name no AppKit symbol;
- the public headers and the core and headless sources spell no AppKit
  token;
- the headless test program's dependencies (otool -L on macOS, objdump -p
  on Windows, readelf -d elsewhere) name no platform or render library.

It was cmake/check_host_boundaries.cmake until gui_forms_tests#11: there the
symbol lists went through CMake's process pipes and strings, and on the
Windows runner the audit took 38.9 s and then timed out at 60 s under `ctest
--parallel 4` (0.3 s on Linux and macOS). Here the two nm runs go at once,
unsorted (-p), each into a temporary file read in one block, and every
pattern is matched as plain text. The timing line after the report says
where the time goes. The checks and their messages are
the script's.

Usage:
    python3 -I tools/check_host_boundaries.py --core-library FILE
        --headless-library FILE --portable-source-directory DIR
        --public-include-directory DIR [--headless-test-binary FILE]
        [--target-system NAME] [--nm TOOL] [--objdump TOOL]
        [--output-file FILE]

Exit status 0 when the audit passes, 1 with the first finding.
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass
import platform
import re
import shutil
import subprocess
import sys
import tempfile
import time
import typing
from pathlib import Path

# AppKit's symbols, as text in an external symbol's name.
SYMBOL_PATTERNS: tuple[str, ...] = ('AppKit', 'NSWindow', 'NSEvent', 'NSView', 'NSApplication', 'objc_msgSend')

# AppKit's tokens, as text in a portable source.
SOURCE_PATTERNS: tuple[bytes, ...] = (b'<AppKit/', b'NSWindow', b'NSEvent', b'NSView', b'NSApplication',
                                      b'Objective-C')

# The portable sources, relative to the source directory, and the public
# headers' suffixes.
SOURCE_DIRECTORIES: tuple[str, ...] = ('core', 'host/headless')
SOURCE_SUFFIXES: tuple[str, ...] = ('.cpp', '.hpp')
HEADER_SUFFIXES: tuple[str, ...] = ('.h', '.hpp')

# A platform or render library in the headless program's dependencies
# (regular expressions over the dependency tool's output).
DEPENDENCY_PATTERNS: tuple[str, ...] = (
    r'AppKit.framework', r'CoreGraphics.framework', r'CoreText.framework', r'ImageIO.framework',
    r'Metal.framework', r'OpenGL.framework', r'WebKit.framework', r'libgtk', r'libgdk', r'libcairo',
    r'libpango', r'libvulkan', r'libGL\.so', r'[Uu][Ss][Ee][Rr]32\.dll', r'[Gg][Dd][Ii]32\.dll')

# The Microsoft ABI names a string literal after its first characters
# (??_C@...), so a theme sheet that mentions AppKit in a comment shows up as
# a symbol on Windows. Those are data, not a reference to AppKit: dropped.
STRING_LITERAL_SYMBOL: str = '??_C@'


class AuditFailure(Exception):
    """A finding, or an input or tool the audit cannot use."""


@dataclass
class Timings:
    """Seconds spent per stage, reported after the result."""
    symbols: float = 0.0
    sources: float = 0.0
    dependencies: float = 0.0


def required_tool(given: str | None, names: tuple[str, ...]) -> str:
    """given when set, else the first of names on PATH."""
    if given:
        return given
    name: str
    for name in names:
        found: str | None = shutil.which(name)
        if found is not None:
            return found
    raise AuditFailure(f'none of {", ".join(names)} is on PATH')


def without_string_literals(symbols: str) -> str:
    """symbols less every line naming a Microsoft string literal."""
    if STRING_LITERAL_SYMBOL not in symbols:
        return symbols
    kept: list[str] = [line for line in symbols.splitlines() if STRING_LITERAL_SYMBOL not in line]
    joined: str = '\n'.join(kept)
    return joined


def symbol_finding(symbol_lists: list[str]) -> str | None:
    """The first AppKit pattern any of symbol_lists names, or None."""
    filtered: list[str] = [without_string_literals(symbols) for symbols in symbol_lists]
    pattern: str
    for pattern in SYMBOL_PATTERNS:
        symbols: str
        for symbols in filtered:
            if pattern in symbols:
                return pattern
    return None


def external_symbols(nm_tool: str, libraries: list[tuple[str, Path]]) -> list[str]:
    """`nm -g -p` of each library, all running at once; one text per library.

    Each nm writes to its own temporary file rather than a pipe, so none
    waits on a full pipe while the audit reads another's output."""
    started: list[tuple[str, typing.IO[bytes], subprocess.Popen[bytes]]] = []
    label: str
    library: Path
    for label, library in libraries:
        output_file: typing.IO[bytes] = tempfile.TemporaryFile()
        process: subprocess.Popen[bytes] = subprocess.Popen([nm_tool, '-g', '-p', str(library)],
                                                            stdout=output_file, stderr=subprocess.PIPE)
        started.append((label, output_file, process))
    outputs: list[str] = []
    failures: list[str] = []
    written: typing.IO[bytes]
    running: subprocess.Popen[bytes]
    for label, written, running in started:
        error: bytes = running.communicate()[1]
        written.seek(0)
        output: bytes = written.read()
        written.close()
        if running.returncode != 0:
            failures.append(f'nm failed for {label}: {error.decode("utf-8", "replace")}')
        outputs.append(output.decode('utf-8', 'replace'))
    if failures:
        raise AuditFailure('\n'.join(failures))
    return outputs


def portable_sources(source_directory: Path, include_directory: Path) -> list[Path]:
    """The public headers and the core and headless sources, sorted."""
    found: list[Path] = []
    path: Path
    for path in include_directory.rglob('*'):
        if path.suffix in HEADER_SUFFIXES and path.is_file():
            found.append(path)
    relative: str
    for relative in SOURCE_DIRECTORIES:
        for path in (source_directory / relative).rglob('*'):
            if path.suffix in SOURCE_SUFFIXES and path.is_file():
                found.append(path)
    found.sort(key=str)
    return found


def source_finding(sources: list[Path]) -> tuple[Path, bytes] | None:
    """The first source spelling an AppKit token, with the token, or None."""
    source: Path
    for source in sources:
        text: bytes = source.read_bytes()
        pattern: bytes
        for pattern in SOURCE_PATTERNS:
            if pattern in text:
                return source, pattern
    return None


def dependency_command(target_system: str, objdump_tool: str | None) -> list[str]:
    """The tool that lists a program's dependencies on target_system."""
    if target_system == 'Darwin':
        return ['otool', '-L']
    if target_system == 'Windows':
        # llvm-objdump first: a bare objdump on PATH can be a GNU binutils of another architecture
        # (the windows-11-arm runner's C:\mingw64\bin reads no ARM64 image).
        return [required_tool(objdump_tool, ('llvm-objdump', 'objdump')), '-p']
    return [required_tool(None, ('readelf', 'llvm-readelf')), '-d']


def dependency_finding(dependencies: str) -> str | None:
    """The first platform or render library dependencies names, or None."""
    pattern: str
    for pattern in DEPENDENCY_PATTERNS:
        if re.search(pattern, dependencies) is not None:
            return pattern
    return None


def run_tool(command: list[str], subject: Path) -> str:
    """command's output for subject; AuditFailure when it fails."""
    completed: subprocess.CompletedProcess[bytes] = subprocess.run(command + [str(subject)],
                                                                   stdout=subprocess.PIPE,
                                                                   stderr=subprocess.PIPE, check=False)
    if completed.returncode != 0:
        raise AuditFailure('Dependency inspection failed for headless test: '
                           + completed.stderr.decode('utf-8', 'replace'))
    output: str = completed.stdout.decode('utf-8', 'replace')
    return output


def audit(arguments: argparse.Namespace, timings: Timings) -> str:
    """Runs every check; the report on success, AuditFailure on a finding."""
    core: Path = arguments.core_library
    headless: Path = arguments.headless_library
    path: Path
    for path in (core, headless):
        if not path.exists():
            raise AuditFailure(f'Host audit input is absent: {path}')
    target_system: str = arguments.target_system or platform.system()

    started: float = time.monotonic()
    nm_tool: str = required_tool(arguments.nm, ('nm',))
    symbol_lists: list[str] = external_symbols(nm_tool, [('portable core', core), ('headless host', headless)])
    symbol: str | None = symbol_finding(symbol_lists)
    timings.symbols = time.monotonic() - started
    if symbol is not None:
        raise AuditFailure(f'Portable host surface contains AppKit symbol: {symbol}')

    started = time.monotonic()
    sources: list[Path] = portable_sources(arguments.portable_source_directory, arguments.public_include_directory)
    token: tuple[Path, bytes] | None = source_finding(sources)
    timings.sources = time.monotonic() - started
    if token is not None:
        raise AuditFailure(f'Portable host source {token[0]} contains AppKit token: {token[1].decode()}')

    dependencies: str = 'not supplied'
    test_binary: Path | None = arguments.headless_test_binary
    if test_binary is not None:
        if not test_binary.exists():
            raise AuditFailure(f'Headless test binary is absent: {test_binary}')
        started = time.monotonic()
        command: list[str] = dependency_command(target_system, arguments.objdump)
        dependencies = run_tool(command, test_binary)
        library: str | None = dependency_finding(dependencies)
        timings.dependencies = time.monotonic() - started
        if library is not None:
            raise AuditFailure(f'Headless host conformance binary contains platform/render dependency: {library}')

    report: str = (f'host_boundary_audit=passed\ncore_bytes={core.stat().st_size}\n'
                   f'headless_host_bytes={headless.stat().st_size}\ndependencies:\n{dependencies}')
    return report


def parse_arguments(argv: list[str]) -> argparse.Namespace:
    parser: argparse.ArgumentParser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--core-library', type=Path, required=True)
    parser.add_argument('--headless-library', type=Path, required=True)
    parser.add_argument('--portable-source-directory', type=Path, required=True)
    parser.add_argument('--public-include-directory', type=Path, required=True)
    parser.add_argument('--headless-test-binary', type=Path)
    parser.add_argument('--target-system', help='CMAKE_SYSTEM_NAME (default: this host\'s)')
    parser.add_argument('--nm', help='the nm to use (default: nm on PATH)')
    parser.add_argument('--objdump', help='the objdump to use on Windows (default: objdump on PATH)')
    parser.add_argument('--output-file', type=Path, help='also write the report here')
    arguments: argparse.Namespace = parser.parse_args(argv)
    return arguments


def main(argv: list[str]) -> int:
    arguments: argparse.Namespace = parse_arguments(argv)
    timings: Timings = Timings()
    try:
        report: str = audit(arguments, timings)
    except AuditFailure as failure:
        print(f'check_host_boundaries: {failure}', file=sys.stderr)
        return 1
    if arguments.output_file is not None:
        arguments.output_file.write_text(report, encoding='utf-8')
    print(report)
    print(f'timing: symbols {timings.symbols:.2f} s, sources {timings.sources:.2f} s, '
          f'dependencies {timings.dependencies:.2f} s')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
