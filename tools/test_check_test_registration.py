#!/usr/bin/env python3
"""Tests for check_test_registration.py on a small fixture tree."""
from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_test_registration  # noqa: E402

PROGRAM: str = 'int main() {\n    return 0;\n}\n'


def write(root: Path, relative: str, text: str) -> None:
    path: Path = root / relative
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding='utf-8')


class TestRegistrationTests(unittest.TestCase):
    def setUp(self) -> None:
        self.directory = tempfile.TemporaryDirectory()
        self.root = Path(self.directory.name)
        write(self.root, 'tests/registered.cpp', PROGRAM)
        write(self.root, 'tests/helper.cpp', 'int helper() { return 1; }\n')
        write(self.root, 'tests/sub/CMakeLists.txt', 'add_executable(sub_tests main.cpp)\n'
                                                     'add_test(NAME sub COMMAND sub_tests)\n')
        write(self.root, 'tests/sub/main.cpp', PROGRAM)

    def tearDown(self) -> None:
        self.directory.cleanup()

    def cmake(self, text: str) -> None:
        write(self.root, 'CMakeLists.txt', text)

    def test_registered_programs_pass(self) -> None:
        self.cmake('add_executable(registered_tests tests/registered.cpp tests/helper.cpp)\n'
                   'add_test(NAME registered COMMAND $<TARGET_FILE:registered_tests>)\n')
        self.assertEqual(check_test_registration.findings(self.root, {}, {}), [])

    def test_unlisted_program_fails(self) -> None:
        self.cmake('# add_executable(registered_tests tests/registered.cpp)\n')
        found: list[str] = check_test_registration.findings(self.root, {}, {})
        self.assertEqual(found, ['tests/registered.cpp: defines main but no add_executable lists it'])

    def test_program_without_a_test_fails(self) -> None:
        self.cmake('add_executable(registered_tests tests/registered.cpp)\n')
        found: list[str] = check_test_registration.findings(self.root, {}, {})
        self.assertEqual(len(found), 1)
        self.assertIn('named by no add_test', found[0])

    def test_gallery_walk_shards_register_their_program(self) -> None:
        self.cmake('add_executable(registered_tests tests/registered.cpp)\n'
                   'gui_forms_add_gallery_walk_shards(registered_walk PROGRAM controls SECOND off-tree\n'
                   '    COMMAND registered_tests)\n')
        self.assertEqual(check_test_registration.findings(self.root, {}, {}), [])


class TimeoutTests(unittest.TestCase):
    """The rule that a test limit over a minute needs a listed reason."""

    def setUp(self) -> None:
        self.directory = tempfile.TemporaryDirectory()
        self.root = Path(self.directory.name)
        write(self.root, 'tests/slow.cpp', PROGRAM)

    def tearDown(self) -> None:
        self.directory.cleanup()

    def cmake(self, properties: str) -> None:
        write(self.root, 'CMakeLists.txt', 'add_executable(slow_tests tests/slow.cpp)\n'
                                           'add_test(NAME slow COMMAND slow_tests)\n' + properties)

    def test_a_minute_or_less_passes(self) -> None:
        self.cmake('set_tests_properties(slow PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)\n')
        self.assertEqual(check_test_registration.findings(self.root, {}, {}), [])

    def test_over_a_minute_without_a_reason_fails(self) -> None:
        self.cmake('set_tests_properties(slow other PROPERTIES\n'
                   '    PASS_REGULAR_EXPRESSION "a b"\n    TIMEOUT 120)\n')
        found: list[str] = check_test_registration.findings(self.root, {}, {})
        self.assertEqual(len(found), 2)
        self.assertTrue(found[0].startswith('other: TIMEOUT 120 is over 60 s'))
        self.assertTrue(found[1].startswith('slow: TIMEOUT 120 is over 60 s'))

    def test_set_property_is_read_too(self) -> None:
        self.cmake('set_property(TEST slow PROPERTY TIMEOUT 90)\n'
                   'set_property(TEST slow APPEND PROPERTY LABELS slow_label)\n')
        found: list[str] = check_test_registration.findings(self.root, {}, {})
        self.assertEqual(len(found), 1)
        self.assertIn('slow: TIMEOUT 90', found[0])

    def test_a_listed_reason_passes(self) -> None:
        self.cmake('set_tests_properties(slow PROPERTIES TIMEOUT 120)\n')
        self.assertEqual(check_test_registration.findings(self.root, {}, {'slow': 'measured at 100 s'}), [])

    def test_a_sanitizer_limit_needs_a_reason(self) -> None:
        self.cmake('set_tests_properties(slow PROPERTIES TIMEOUT 60 GUI_FORMS_SANITIZER_TIMEOUT 900)\n')
        found: list[str] = check_test_registration.findings(self.root, {}, {})
        self.assertEqual(len(found), 1)
        self.assertIn('slow: GUI_FORMS_SANITIZER_TIMEOUT 900', found[0])

    def test_the_over_cap_list_needs_a_reason(self) -> None:
        self.cmake('set(_gf_tests_over_cap slow)\n')
        found: list[str] = check_test_registration.findings(self.root, {}, {})
        self.assertEqual(len(found), 1)
        self.assertIn('slow: _gf_tests_over_cap', found[0])

    def test_an_unneeded_reason_fails(self) -> None:
        self.cmake('set_tests_properties(slow PROPERTIES TIMEOUT 30)\n')
        found: list[str] = check_test_registration.findings(self.root, {}, {'slow': 'was slow'})
        self.assertEqual(found, ['slow: listed in SLOW_TESTS but no limit of it is over 60 s (remove the entry)'])

    def test_a_variable_limit_is_not_read(self) -> None:
        self.cmake('set_property(TEST slow PROPERTY TIMEOUT ${_gf_tests_limit})\n')
        self.assertEqual(check_test_registration.findings(self.root, {}, {}), [])


if __name__ == '__main__':
    unittest.main()
