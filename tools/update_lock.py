#!/usr/bin/env python3
"""Move gui_forms.lock to a gui_forms commit and copy its test caches' digests.

    python3 tools/update_lock.py <commit>

Reads the .sha256 assets of gui_forms' prerelease test-cache-<commit> (public,
no token needed) and rewrites gui_forms.lock with that commit and one digest
per published platform. The lock is left as it was, and the tool exits 1,
when the commit has no push run of gui_forms' native.yml (the workflow that
publishes test caches: a [skip ci] commit has none), when it has no
test-cache release, or when the release lacks a cache for any platform this
checkout's workflows fetch (workflow_platforms).
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import re
import sys
import urllib.request

import fetch_test_cache

ROOT: Path = Path(__file__).resolve().parents[1]
DIGEST_ASSET: re.Pattern[str] = re.compile(r'^gui_forms_test_cache-([a-z0-9-]+)\.tar\.gz\.sha256$')
# The workflow whose push runs on gui_forms' main publish test-cache-<commit>.
PUBLISHER: str = '.github/workflows/native.yml'
PLATFORM: str = r'(?:linux|macos|windows)-(?:x64|arm64)'
# How the workflows name the platforms they fetch: the rest of a line that
# sets a matrix platform (a list, an item, or the JSON a fromJSON matrix
# reads: platform:, {platform: ...}, "platform":"..."), and a
# fetch_test_cache.py --platform argument. A comparison such as
# matrix.platform == '...' sets nothing and is not read.
PLATFORM_FORMS: tuple[re.Pattern[str], ...] = (
    re.compile(r'(?:^|[\s{,"])platform"?\s*:(.*)$', re.MULTILINE),
    re.compile(r'--platform\s+(' + PLATFORM + r')\b'),
)


def fetch_json(url: str) -> dict:
    """GET url and decode its JSON."""
    request: urllib.request.Request = urllib.request.Request(url, headers={'User-Agent': 'gui-forms-tests',
                                                                           'Accept': 'application/vnd.github+json'})
    with urllib.request.urlopen(request, timeout=60) as response:
        return json.loads(response.read().decode('utf-8'))


def fetch_text(url: str) -> str:
    """GET url as text."""
    request: urllib.request.Request = urllib.request.Request(url, headers={'User-Agent': 'gui-forms-tests'})
    with urllib.request.urlopen(request, timeout=60) as response:
        return response.read().decode('utf-8')


def workflow_platforms(workflows: Path) -> set[str]:
    """Every platform the workflows in `workflows` fetch a test cache for."""
    found: set[str] = set()
    path: Path
    for path in sorted(workflows.glob('*.yml')):
        text: str = path.read_text(encoding='utf-8')
        form: re.Pattern[str]
        for form in PLATFORM_FORMS:
            match: re.Match[str]
            for match in form.finditer(text):
                found.update(re.findall(PLATFORM, match.group(1)))
    return found


def missing_platforms(digests: dict[str, str], wanted: set[str]) -> list[str]:
    """The wanted platforms the release has no cache digest for."""
    return sorted(wanted - set(digests))


def has_publishing_run(runs: dict) -> bool:
    """Whether a push run of the publishing workflow ran on the commit."""
    run: dict
    return any(run.get('path') == PUBLISHER and run.get('event') == 'push' for run in runs.get('workflow_runs', []))


def main(argv: list[str] | None = None) -> int:
    parser: argparse.ArgumentParser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('commit', help='the full gui_forms commit')
    arguments: argparse.Namespace = parser.parse_args(argv)
    commit: str = arguments.commit
    if not fetch_test_cache.COMMIT_PATTERN.match(commit):
        print('update_lock: give the full 40-digit commit', file=sys.stderr)
        return 1
    lock: fetch_test_cache.Lock = fetch_test_cache.Lock(fetch_test_cache.LOCK)
    runs: dict = fetch_json(f'https://api.github.com/repos/{lock.repository}/actions/runs?head_sha={commit}&event=push')
    if not has_publishing_run(runs):
        print(f'update_lock: {commit} has no push run of {PUBLISHER}, so nothing publishes its test caches '
              '(a [skip ci] commit has none): pin a commit main\'s CI ran on', file=sys.stderr)
        return 1
    release: dict = fetch_json(f'https://api.github.com/repos/{lock.repository}/releases/tags/test-cache-{commit}')
    digests: dict[str, str] = {}
    asset: dict
    for asset in release.get('assets', []):
        match: re.Match[str] | None = DIGEST_ASSET.match(asset['name'])
        if match is None:
            continue
        digests[match.group(1)] = fetch_text(asset['browser_download_url']).split()[0]
    if not digests:
        print(f'update_lock: test-cache-{commit} has no .sha256 asset', file=sys.stderr)
        return 1
    missing: list[str] = missing_platforms(digests, workflow_platforms(ROOT / '.github' / 'workflows'))
    if missing:
        print(f'update_lock: test-cache-{commit} has no cache for {", ".join(missing)}, which this checkout\'s '
              'workflows fetch: pin a commit whose release has them all', file=sys.stderr)
        return 1
    text: str = fetch_test_cache.LOCK.read_text(encoding='utf-8')
    head: str = text.split('[gui_forms]')[0]
    lines: list[str] = [head.rstrip('\n'), '[gui_forms]', f'repository = "{lock.repository}"',
                        f'commit = "{commit}"', '', '[digests]']
    key: str
    for key in sorted(digests):
        lines.append(f'{key} = "{digests[key]}"')
    fetch_test_cache.LOCK.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    print(f'update_lock: gui_forms.lock names {commit} with {", ".join(sorted(digests))}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
