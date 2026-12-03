#!/usr/bin/env python3
"""Configure gui_forms' profile tree as tools/profile_cache.py does and compile one shard of its objects.

  python3 gui_forms_tests/tools/profile_compile_shard.py --shard K/N [--jobs J] [--gui-forms DIR]

profile-linux.yml builds the toolkit whole with frame pointers (gui_forms
tools/profile_cache.py at the pinned commit). Cold, that took 34m42s, over
the 30-minute budget (gui_forms_tests#12, job 143986675363): the static
runtimes built from source, a 3-minute configure, and every object of the
969-step tree compiled. Its compile shards run this tool: each configures the
same tree with the same options and paths (profile_cache.py's own main(),
stopped where it would build) and compiles every Nth object of the
build-time tools' closure (gui_forms tools/ci_compile_shard.py: the core,
controls and drawing objects, which need no generated header) into its
compiler cache. The profile job adds the shards' caches to its own and hits
for those objects.

The configure is profile_cache.py's, not a copy, so the compile commands and
with them the cache keys stay the same as the profile job's. Its build step
is the first command it runs through its `run` helper; this tool replaces
that helper and stops there. When profile_cache.py runs another command
first, or none, this tool fails rather than build or pack anything: it
knows profile_cache.py's steps only up to the build.
"""
from __future__ import annotations
import argparse
from pathlib import Path
import sys
from types import ModuleType
from typing import Callable

ROOT: Path = Path(__file__).resolve().parents[1]


class Configured(Exception):
    """profile_cache.py reached its build: the tree it configured."""

    def __init__(self, tree: Path) -> None:
        super().__init__(str(tree))
        self.tree: Path = tree


def stop_at_build(*command: object) -> None:
    """profile_cache.py's `run` in a shard: raises Configured at `cmake --build <tree>`, refuses anything else."""
    words: list[str] = [str(word) for word in command]
    if len(words) >= 3 and words[0] == 'cmake' and words[1] == '--build':
        raise Configured(Path(words[2]))
    raise RuntimeError('profile_compile_shard: profile_cache.py ran ' + ' '.join(words)
                       + ' before its build; this tool knows its steps only up to the build')


def configured_tree(module: ModuleType, main: Callable[[], int], argv: list[str]) -> Path:
    """The tree module's main() configures, run with argv as its arguments and stopped at its build."""
    saved_run: object = getattr(module, 'run')
    saved_argv: list[str] = sys.argv
    setattr(module, 'run', stop_at_build)
    sys.argv = [str(getattr(module, '__file__', 'profile_cache.py')), *argv]
    try:
        main()
    except Configured as configured:
        return configured.tree
    finally:
        setattr(module, 'run', saved_run)
        sys.argv = saved_argv
    raise RuntimeError('profile_compile_shard: profile_cache.py ended without building its tree')


def main(argv: list[str] | None = None) -> int:
    parser: argparse.ArgumentParser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--shard', required=True, help='K/N: this shard and the number of shards')
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--gui-forms', type=Path, default=ROOT.parent / 'gui_forms',
                        help='the gui_forms checkout at the pinned commit (default: beside this one)')
    arguments: argparse.Namespace = parser.parse_args(argv)
    tools: Path = arguments.gui_forms.resolve() / 'tools'
    sys.path.insert(0, str(tools))
    import ci_compile_shard  # noqa: E402  (gui_forms' tool, at the pinned commit)
    import profile_cache  # noqa: E402
    shard: tuple[int, int]
    try:
        shard = ci_compile_shard.parse_shard(arguments.shard)
    except ValueError as error:
        parser.error(str(error))
    tree: Path = configured_tree(profile_cache, profile_cache.main, ['--pack-only', '--jobs', str(arguments.jobs)])
    print(f'profile_compile_shard: configured {tree}', flush=True)
    status: int = ci_compile_shard.compile_shard(tree, shard[0], shard[1], arguments.jobs)
    return status


if __name__ == '__main__':
    sys.exit(main())
