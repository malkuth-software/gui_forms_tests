"""tools/profile_compile_shard.py: profile_cache.py's configure, stopped at its build."""
from __future__ import annotations
from pathlib import Path
import sys
import types
import unittest

import profile_compile_shard


def fake_profile_cache(*commands: tuple[object, ...]) -> types.ModuleType:
    """A stand-in profile_cache module whose main() runs commands through its own `run`."""
    module: types.ModuleType = types.ModuleType('profile_cache')
    ran: list[tuple[object, ...]] = []

    def run(*command: object) -> None:
        ran.append(command)

    def main() -> int:
        module.seen_argv = list(sys.argv[1:])  # type: ignore[attr-defined]
        command: tuple[object, ...]
        for command in commands:
            module.run(*command)  # type: ignore[attr-defined]
        return 0

    module.run = run  # type: ignore[attr-defined]
    module.main = main  # type: ignore[attr-defined]
    module.ran = ran  # type: ignore[attr-defined]
    return module


class ConfiguredTreeTests(unittest.TestCase):
    def test_the_build_command_names_the_tree(self) -> None:
        tree: Path = Path('/w/.build/native-linux-x64/gui-forms-profile')
        module: types.ModuleType = fake_profile_cache(('cmake', '--build', tree, '--parallel', 4),
                                                      ('python3', 'test_cache.py', 'pack'))
        argv_before: list[str] = list(sys.argv)
        found: Path = profile_compile_shard.configured_tree(module, module.main, ['--pack-only', '--jobs', '4'])
        self.assertEqual(found, tree)
        self.assertEqual(module.seen_argv, ['--pack-only', '--jobs', '4'])
        # Nothing ran past the build, and the module and sys.argv are restored.
        self.assertEqual(module.ran, [])
        self.assertEqual(sys.argv, argv_before)
        self.assertIsNot(module.run, profile_compile_shard.stop_at_build)

    def test_another_command_before_the_build_is_refused(self) -> None:
        module: types.ModuleType = fake_profile_cache(('python3', 'test_cache.py', 'pack'),
                                                      ('cmake', '--build', 'tree'))
        with self.assertRaisesRegex(RuntimeError, 'before its build'):
            profile_compile_shard.configured_tree(module, module.main, [])

    def test_a_main_that_never_builds_is_refused(self) -> None:
        module: types.ModuleType = fake_profile_cache()
        with self.assertRaisesRegex(RuntimeError, 'without building'):
            profile_compile_shard.configured_tree(module, module.main, [])


if __name__ == '__main__':
    unittest.main()
