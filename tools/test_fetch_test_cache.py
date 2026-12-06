#!/usr/bin/env python3
"""Tests for fetch_test_cache.py's platform label (no download is made)."""
from __future__ import annotations
import unittest
from unittest import mock

import fetch_test_cache


class HostLabelTests(unittest.TestCase):
    def label(self, system: str, machine: str, environ: dict[str, str]) -> str:
        with mock.patch.object(fetch_test_cache.host_platform, 'system', return_value=system), \
                mock.patch.object(fetch_test_cache.host_platform, 'machine', return_value=machine):
            return fetch_test_cache.host_label(environ)

    def test_windows_takes_the_named_target_before_the_machine(self) -> None:
        # x64 Python under emulation on an arm64 runner reports AMD64.
        self.assertEqual(self.label('Windows', 'AMD64', {'HARNESS_WINDOWS_ARCH': 'arm64'}), 'windows-arm64')
        self.assertEqual(self.label('Windows', 'AMD64', {'GUI_FORMS_WINDOWS_ARCH': 'arm64',
                                                         'HARNESS_WINDOWS_ARCH': 'x64'}), 'windows-arm64')
        self.assertEqual(self.label('Windows', 'ARM64', {'HARNESS_WINDOWS_ARCH': ''}), 'windows-arm64')

    def test_windows_without_a_named_target_is_the_machine(self) -> None:
        self.assertEqual(self.label('Windows', 'AMD64', {}), 'windows-x64')

    def test_other_hosts_ignore_the_windows_variables(self) -> None:
        self.assertEqual(self.label('Linux', 'x86_64', {'HARNESS_WINDOWS_ARCH': 'arm64'}), 'linux-x64')
        self.assertEqual(self.label('Darwin', 'arm64', {}), 'macos-arm64')
        self.assertEqual(self.label('Linux', 'aarch64', {}), 'linux-arm64')


if __name__ == '__main__':
    unittest.main()
