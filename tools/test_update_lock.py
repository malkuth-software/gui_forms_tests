"""update_lock moves the pin only to a commit whose test caches were published
for every platform this checkout's workflows fetch.

Each case gives the tool a temporary checkout (workflows and a lock) and
answers its two GitHub reads (the commit's push runs, its test-cache release)
from fixtures, so nothing is fetched.
"""
from __future__ import annotations
from pathlib import Path
import contextlib
import io
import tempfile
import unittest
from unittest import mock

import fetch_test_cache
import update_lock

COMMIT: str = '0123456789abcdef0123456789abcdef01234567'
OLD_LOCK: str = ('# the pin\n[gui_forms]\nrepository = "owner/gui_forms"\n'
                 'commit = "fedcba9876543210fedcba9876543210fedcba98"\n\n[digests]\nlinux-x64 = "aa"\n')
# One of each way a workflow names a platform, and a comparison that names
# one without fetching it.
WORKFLOW: str = """jobs:
  linux:
    strategy:
      matrix:
        platform: [macos-arm64, linux-x64]
        include:
          - {platform: linux-arm64, runner: ubuntu-24.04-arm}
  windows:
    strategy:
      matrix:
        platform: ${{ fromJSON(github.event_name == 'schedule' && '["windows-x64", "windows-arm64"]' || '["windows-x64"]') }}
    env:
      ARCH: ${{ matrix.platform == 'freebsd-x64' && 'x' || '' }}
    steps:
      - run: python tools/fetch_test_cache.py --platform linux-x64
"""
EVERY: tuple[str, ...] = ('linux-arm64', 'linux-x64', 'macos-arm64', 'windows-arm64', 'windows-x64')
PUBLISHED: dict = {'workflow_runs': [{'path': '.github/workflows/native.yml', 'event': 'push'}]}


def release(platforms: tuple[str, ...]) -> dict:
    """A test-cache release with a digest asset for each of `platforms`."""
    return {'assets': [{'name': f'gui_forms_test_cache-{platform}.tar.gz.sha256',
                        'browser_download_url': f'https://example.invalid/{platform}'} for platform in platforms]}


class Checkout:
    """A temporary checkout: the workflow above and a lock."""

    def __init__(self, directory: str) -> None:
        self.root: Path = Path(directory)
        workflows: Path = self.root / '.github' / 'workflows'
        workflows.mkdir(parents=True)
        (workflows / 'tests.yml').write_text(WORKFLOW, encoding='utf-8')
        self.lock: Path = self.root / 'gui_forms.lock'
        self.lock.write_text(OLD_LOCK, encoding='utf-8')

    def run(self, runs: dict, cache: dict) -> tuple[int, str]:
        """update_lock's exit status and its messages, for these answers."""
        def fetch_json(url: str) -> dict:
            return runs if '/actions/runs' in url else cache
        def fetch_text(url: str) -> str:
            return 'ab' * 32 + '  archive\n'
        out: io.StringIO = io.StringIO()
        with mock.patch.object(update_lock, 'ROOT', self.root), \
                mock.patch.object(fetch_test_cache, 'LOCK', self.lock), \
                mock.patch.object(update_lock, 'fetch_json', fetch_json), \
                mock.patch.object(update_lock, 'fetch_text', fetch_text), \
                contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
            status: int = update_lock.main([COMMIT])
        return status, out.getvalue()


class PlatformTests(unittest.TestCase):
    def test_every_naming_is_read_and_a_comparison_is_not(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            found: set[str] = update_lock.workflow_platforms(Checkout(directory).root / '.github' / 'workflows')
        self.assertEqual(sorted(found), list(EVERY))

    def test_this_checkouts_workflows_ask_for_windows_x64(self) -> None:
        # The platform whose cache the 1032b9c71 pin lacked.
        self.assertIn('windows-x64', update_lock.workflow_platforms(update_lock.ROOT / '.github' / 'workflows'))


class MoveTests(unittest.TestCase):
    def test_a_full_set_moves_the_pin(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            checkout: Checkout = Checkout(directory)
            status, _ = checkout.run(PUBLISHED, release(EVERY))
            text: str = checkout.lock.read_text(encoding='utf-8')
        self.assertEqual(status, 0)
        self.assertIn(f'commit = "{COMMIT}"', text)
        self.assertIn('windows-x64 = ', text)

    def test_a_release_without_windows_x64_is_refused(self) -> None:
        # The negative control: the release the 1032b9c71 pin was taken from.
        with tempfile.TemporaryDirectory() as directory:
            checkout: Checkout = Checkout(directory)
            status, said = checkout.run(PUBLISHED, release(tuple(p for p in EVERY if p != 'windows-x64')))
            text: str = checkout.lock.read_text(encoding='utf-8')
        self.assertEqual(status, 1)
        self.assertIn('windows-x64', said)
        self.assertEqual(text, OLD_LOCK)

    def test_a_commit_with_no_publishing_run_is_refused(self) -> None:
        # A [skip ci] commit: no push run of native.yml, whatever release there is.
        with tempfile.TemporaryDirectory() as directory:
            checkout: Checkout = Checkout(directory)
            other_runs: dict = {'workflow_runs': [{'path': '.github/workflows/docs-notes.yml', 'event': 'push'},
                                                  {'path': '.github/workflows/native.yml', 'event': 'pull_request'}]}
            status, said = checkout.run(other_runs, release(EVERY))
            text: str = checkout.lock.read_text(encoding='utf-8')
        self.assertEqual(status, 1)
        self.assertIn('native.yml', said)
        self.assertEqual(text, OLD_LOCK)


if __name__ == '__main__':
    unittest.main()
