#!/usr/bin/env python3
"""Refuses test programs that the build never runs.

A test file whose program is not registered runs nowhere: it compiles in no
target, or its target is no ctest's command, and its checks pass silently by
never executing (tests/theme_font_tests.cpp was one, until T4 registered it).
This tool reads every tests/**/*.cpp that defines a main function, and every
add_executable and add_test in CMakeLists.txt, cmake/*.cmake and
cmake/sections/*.cmake, and fails
on a test program that:

- no add_executable lists, or
- whose executables no add_test names (by target name, $<TARGET_FILE:...>
  or a COMMAND word; a gui_forms_add_gallery_walk_shards call counts as an
  add_test).

A file listed in SHARED with its reason is exempt (a program run by a script
or another harness rather than ctest).

It also refuses a test limit over TIMEOUT_CAP_SECONDS (owner, 2026-11-29: "if
any test goes over 1 minute this is a problem") that SLOW_TESTS does not list
with a reason: a TIMEOUT above 60 in set_tests_properties or
set_property(TEST ...), any GUI_FORMS_SANITIZER_TIMEOUT (a sanitizer-tree
limit above the scaled minute, CMakeLists.txt), and the tests CMakeLists.txt's
_gf_tests_over_cap names. An entry nothing needs any more is a finding too.

Exit status 0 when clean, 1 with one line per finding.

Usage: python3 -B tools/check_test_registration.py [--root DIR]
"""
from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

# Test programs registered some other way than add_test, with the reason.
SHARED: dict[str, str] = {
    'tests/frame_drag_probe.cpp': 'stage DK W0 measurement; puts windows on the desktop, run by hand',
    'tests/image/png_encode_benchmark.cpp': 'by-hand encoder size and time measurement, not a test',
    'tests/image/png_decode_probe.cpp': 'audit P12 decode timing probe, built on demand (EXCLUDE_FROM_ALL), never a test',
    'tests/text_mask_cost_probe.cpp': 'by-hand text mask cost probe (EXCLUDE_FROM_ALL)',
    'tests/windows_message_queue_native_probe.cpp': 'local probe that needs an interactive desktop window',
    'tests/hosted_child.cpp': 'the hosted program gui_forms_hosted_content_tests starts (GUI_FORMS_HOSTED_CHILD)',
    'tests/hosted_client_consumer/parent.cpp': 'installed-package hosted-content parent, built by tools/verify_install.py --hosted-client',
    'tests/hosted_client_consumer/child.cpp': 'installed-package hosted program, built by tools/verify_install.py --hosted-client',
    'tests/cmake/form_shared_source/fake_form_compiler.cpp': 'built inside gui_forms_form_shared_source\'s nested project (tests/cmake/form_shared_source_test.cmake), which runs it',
    'tests/cmake/form_shared_source/form_reader.cpp': 'built and run inside gui_forms_form_shared_source\'s nested project (tests/cmake/form_shared_source_test.cmake)',
    'tests/cmake/form_shared_source/other_reader.cpp': 'built inside gui_forms_form_shared_source\'s nested project, the target that shares a source with the form target',
    'tests/control_language/control_model_tests.cpp': 'added and registered by CMakeLists.txt\'s foreach(control_test ...): add_executable and add_test of gui_forms_${control_test}',
    'tests/control_language/control_lock_tests.cpp': 'added and registered by CMakeLists.txt\'s foreach(control_test ...)',
    'tests/control_language/composite_control_tests.cpp': 'added and registered by CMakeLists.txt\'s foreach(control_test ...)',
    'tests/control_language/control_generator_tests.cpp': 'added and registered by CMakeLists.txt\'s foreach(control_test ...)',
    'tests/control_language/composite_form_tests.cpp': 'added and registered by CMakeLists.txt\'s foreach(control_test ...)',
    'tests/high_integrity_example/high_integrity_example.cpp': 'linked program whose symbols gui_forms_high_integrity_surface checks (named through _gf_high_integrity_binaries); it opens a window and waits, so ctest never runs it',
    'tests/theme_language/theme_request_app.cpp': 'launched by the gui_forms_theme_request_app_* tests, whose add_test names it through gui_forms_theme_request_case',
    'tests/frame_document_probe.cpp': 'the document program gui_forms_frame_lifecycle_tests starts (GUI_FORMS_FRAME_DOCUMENT_PROBE, gui_forms_test_program_path)',
    'tests/hosted_program_child.cpp': 'the hosted program the gui_forms_hosted_program_* and gui_forms_frame_lifecycle_tests start (GUI_FORMS_HOSTED_PROGRAM_CHILD, gui_forms_test_program_path)',
    'tests/memory_gaps_dangling.cpp': 'compiled, never linked, by gui_forms_memory_gaps_lifetime and its _refuses_* tests (-fsyntax-only -Werror=dangling)',
}

# The longest a test may take in the normal suite, in seconds (CMakeLists.txt
# _gf_tests_cap_seconds).
TIMEOUT_CAP_SECONDS: int = 60

# Tests whose limit is over the cap, with the reason (keyed by the test name
# as the build files write it).
# Empty since the Gallery-wide accessibility walks run in shards under the
# cap (cmake/GalleryWalkShards.cmake, 2026-11-30).
SLOW_TESTS: dict[str, str] = {}

MAIN: re.Pattern[str] = re.compile(r'^\s*int\s+main\s*\(', re.MULTILINE)
COMMENT: re.Pattern[str] = re.compile(r'#[^\n]*')
EXECUTABLE: re.Pattern[str] = re.compile(r'\badd_executable\s*\(')
# add_test, and cmake/GalleryWalkShards.cmake's function that registers a
# walk's shards with add_test (its COMMAND names the walk's program).
TEST: re.Pattern[str] = re.compile(r'\b(?:add_test|gui_forms_add_gallery_walk_shards)\s*\(')
TOKEN: re.Pattern[str] = re.compile(r'[A-Za-z0-9_.+\-/${}:<>]+')
PROPERTIES_CALL: re.Pattern[str] = re.compile(r'\bset_tests_properties\s*\(')
PROPERTY_CALL: re.Pattern[str] = re.compile(r'\bset_property\s*\(')
OVER_CAP: re.Pattern[str] = re.compile(r'\bset\s*\(\s*_gf_tests_over_cap\s+([^)]*)\)')
# A CMake argument: a quoted string whole, or a bare word.
ARGUMENT: re.Pattern[str] = re.compile(r'"[^"]*"|[^\s"]+')
SET_PROPERTY_KEYWORDS: frozenset[str] = frozenset({'APPEND', 'APPEND_STRING', 'PROPERTY'})


def call_body(text: str, start: int) -> str:
    """The arguments of the CMake call whose '(' ends at start, up to its matching ')'."""
    depth: int = 1
    index: int = start
    while index < len(text) and depth > 0:
        character: str = text[index]
        if character == '(':
            depth += 1
        elif character == ')':
            depth -= 1
        index += 1
    body: str = text[start:index - 1]
    return body


def cmake_texts(root: Path) -> list[tuple[str, str]]:
    """Each build file's text without comments, with the directory its
    relative sources name: the root for the root's own files and the
    .cmake files it includes, the file's own directory for a subdirectory's
    CMakeLists.txt."""
    texts: list[tuple[str, str]] = []
    included: list[Path] = [root / 'CMakeLists.txt']
    included.extend(sorted((root / 'cmake').glob('*.cmake')))
    included.extend(sorted((root / 'cmake' / 'sections').glob('*.cmake')))
    for path in included:
        if path.is_file():
            texts.append((COMMENT.sub('', path.read_text(encoding='utf-8')), ''))
    for path in sorted((root / 'tests').rglob('CMakeLists.txt')):
        base: str = path.parent.relative_to(root).as_posix() + '/'
        texts.append((COMMENT.sub('', path.read_text(encoding='utf-8')), base))
    return texts


def source_path(word: str, base: str) -> str:
    """The repository path a source word names: from its tests/ component
    when it has one (a variable prefix such as ${_gui_audio_root}), else
    relative to the file's directory."""
    marker: int = word.find('tests/')
    if marker >= 0:
        return word[marker:]
    return base + word


def registrations(texts: list[tuple[str, str]]) -> tuple[dict[str, set[str]], set[str]]:
    """Each source path's executables, and every word any add_test uses."""
    sources: dict[str, set[str]] = {}
    tested: set[str] = set()
    for text, base in texts:
        for match in EXECUTABLE.finditer(text):
            words: list[str] = TOKEN.findall(call_body(text, match.end()))
            if not words:
                continue
            target: str = words[0]
            for word in words[1:]:
                path: str = source_path(word.strip('"'), base)
                if path.startswith('tests/'):
                    sources.setdefault(path, set()).add(target)
        for match in TEST.finditer(text):
            body: str = call_body(text, match.end())
            for word in re.findall(r'[A-Za-z0-9_]+', body):
                tested.add(word)
    return sources, tested


def limit_words(words: list[str]) -> list[str]:
    """The limits over the cap among a property list's words: 'TIMEOUT <n>'
    for n above TIMEOUT_CAP_SECONDS, and every 'GUI_FORMS_SANITIZER_TIMEOUT <n>'."""
    limits: list[str] = []
    index: int
    for index in range(len(words) - 1):
        name: str = words[index]
        value: str = words[index + 1]
        if name == 'TIMEOUT' and value.isdigit() and int(value) > TIMEOUT_CAP_SECONDS:
            limits.append(f'TIMEOUT {value}')
        elif name == 'GUI_FORMS_SANITIZER_TIMEOUT':
            limits.append(f'GUI_FORMS_SANITIZER_TIMEOUT {value}')
    return limits


def long_limits(texts: list[tuple[str, str]]) -> dict[str, list[str]]:
    """Each test whose limit is over the cap, with the settings that make it so."""
    found: dict[str, list[str]] = {}
    name: str
    for text, _ in texts:
        for match in PROPERTIES_CALL.finditer(text):
            words: list[str] = [word.strip('"') for word in ARGUMENT.findall(call_body(text, match.end()))]
            if 'PROPERTIES' not in words:
                continue
            split: int = words.index('PROPERTIES')
            limits: list[str] = limit_words(words[split + 1:])
            if limits:
                for name in words[:split]:
                    found.setdefault(name, []).extend(limits)
        for match in PROPERTY_CALL.finditer(text):
            words = [word.strip('"') for word in ARGUMENT.findall(call_body(text, match.end()))]
            if not words or words[0] != 'TEST' or 'PROPERTY' not in words:
                continue
            names: list[str] = []
            word: str
            for word in words[1:]:
                if word in SET_PROPERTY_KEYWORDS:
                    break
                names.append(word)
            limits = limit_words(words[words.index('PROPERTY') + 1:])
            if limits:
                for name in names:
                    found.setdefault(name, []).extend(limits)
        for match in OVER_CAP.finditer(text):
            for name in ARGUMENT.findall(match.group(1)):
                found.setdefault(name.strip('"'), []).append('_gf_tests_over_cap')
    return found


def test_programs(root: Path) -> list[str]:
    programs: list[str] = []
    for path in sorted((root / 'tests').rglob('*.cpp')):
        if MAIN.search(path.read_text(encoding='utf-8', errors='replace')):
            programs.append(path.relative_to(root).as_posix())
    return programs


def findings(root: Path, shared: dict[str, str] | None = None, slow: dict[str, str] | None = None) -> list[str]:
    exempt: dict[str, str] = SHARED if shared is None else shared
    reasons: dict[str, str] = SLOW_TESTS if slow is None else slow
    texts: list[tuple[str, str]] = cmake_texts(root)
    sources, tested = registrations(texts)
    found: list[str] = []
    for program in test_programs(root):
        if program in exempt:
            continue
        targets: set[str] = sources.get(program, set())
        if not targets:
            found.append(f'{program}: defines main but no add_executable lists it')
        elif not targets & tested:
            names: str = ', '.join(sorted(targets))
            found.append(f'{program}: its executable ({names}) is named by no add_test')
    for listed in sorted(exempt):
        if not (root / listed).is_file():
            found.append(f'{listed}: listed in SHARED but missing (remove the entry)')
    limits: dict[str, list[str]] = long_limits(texts)
    name: str
    for name in sorted(limits):
        if name not in reasons:
            found.append(f'{name}: {", ".join(limits[name])} is over {TIMEOUT_CAP_SECONDS} s and SLOW_TESTS gives '
                         f'no reason (cut it to {TIMEOUT_CAP_SECONDS} or list it with one)')
    for name in sorted(reasons):
        if name not in limits:
            found.append(f'{name}: listed in SLOW_TESTS but no limit of it is over {TIMEOUT_CAP_SECONDS} s '
                         '(remove the entry)')
    return found


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--root', type=Path, default=Path(__file__).resolve().parents[1])
    arguments = parser.parse_args(argv)
    found: list[str] = findings(arguments.root)
    for line in found:
        print(line)
    print(f'test registration: {len(test_programs(arguments.root))} test programs, {len(found)} findings')
    status: int = 1 if found else 0
    return status


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
