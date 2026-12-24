#!/usr/bin/env python3
"""The Gallery-wide accessibility walks' shards, and the check that they cover the Gallery.

Every test ends within a minute (owner, 2026-11-29: "if any test goes over
1 minute this is a problem"), so the three Gallery-wide walks (the AT-SPI
client tests/linux_accessibility_gallery_client.py, the MSAA client
tests/windows_accessibility_msaa_gallery_tests.cpp and the UI Automation
client tests/windows_accessibility_uia_gallery_tests.cpp) each run as
GUI_FORMS_GALLERY_WALK_SHARDS page shards plus one shard for their second
window (cmake/GalleryWalkShards.cmake registers them).

The shard rule, here and in tests/support/gallery_walk_shards.hpp: shard K
of N (K from 1) takes the pages at positions [P*(K-1)/N, P*K/N) of the
Gallery's page list (demo/gallery_page_specs.hpp's gallery_pages, P pages),
rounded down. The shards are contiguous runs in the Gallery's own order, so
together they hold every page once, whatever pages the list holds: a page
added to the Gallery lands in a shard without any list to update.

As a program it checks that, for the build that registered the walks:

    gallery_walk_shards.py --specs gallery_page_specs.hpp --shards N [--walk NAME:SECOND ...] [--tests NAME ...]

- the page ids parsed from the specs number what the gallery_pages array
  declares, with no repeat;
- shards 1..N hold every page exactly once, and none is empty;
- every walk named by --walk (its test name and its second shard's suffix)
  has each of its N page shards and its second-window shard among --tests,
  the names ctest registered.

Exit 0 when clean; 1 with one line per finding.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
from pathlib import Path
import re
import sys

# The array declaration and its entries' leading id, in the specs header.
PAGE_ARRAY: re.Pattern[str] = re.compile(r'std::array<GalleryPageSpec,\s*([^>]+)>\s*gallery_pages\s*\{\{(.*?)\}\};', re.DOTALL)
# The array's size: a number, or `gallery_has_bridge_panels ? WITH : WITHOUT`
# when the four bridge panels are built in (GUI_FORMS_GALLERY_BRIDGE_PANELS).
PLAIN_SIZE: re.Pattern[str] = re.compile(r'^\s*(\d+)U?\s*$')
BRIDGE_SIZE: re.Pattern[str] = re.compile(r'^\s*gallery_has_bridge_panels\s*\?\s*(\d+)U?\s*:\s*(\d+)U?\s*$')
BRIDGE_PAGES: re.Pattern[str] = re.compile(r'gallery_bridge_panel_pages\s*\{(.*?)\};', re.DOTALL)
PAGE_ENTRY: re.Pattern[str] = re.compile(r'^\s*\{"([a-z0-9-]+)",', re.MULTILINE)


@dataclass(frozen=True)
class Shard:
    """One shard of a walk: page shard `index` of `count` (from 1), or the
    walk's second window (index 0)."""
    index: int
    count: int
    second_window: bool

    def label(self) -> str:
        if self.second_window:
            return 'second window'
        text: str = 'shard ' + str(self.index) + ' of ' + str(self.count)
        return text


def page_range(index: int, count: int, pages: int) -> tuple[int, int]:
    """The positions [first, last) of shard `index` of `count` over `pages` pages."""
    first: int = pages * (index - 1) // count
    last: int = pages * index // count
    return first, last


def shard_pages(pages: list[str], index: int, count: int) -> list[str]:
    """The pages of shard `index` of `count`, in Gallery order."""
    first: int
    last: int
    first, last = page_range(index, count, len(pages))
    chosen: list[str] = pages[first:last]
    return chosen


def parse_shard(text: str, second_window: str) -> Shard:
    """'K/N' with 1 <= K <= N, or the walk's second-window name. Raises ValueError otherwise."""
    if text == second_window:
        return Shard(0, 0, True)
    match: re.Match[str] | None = re.fullmatch(r'(\d+)/(\d+)', text)
    if match is None:
        raise ValueError('a shard is K/N or ' + second_window + ', not ' + repr(text))
    index: int = int(match.group(1))
    count: int = int(match.group(2))
    if count < 1 or index < 1 or index > count:
        raise ValueError('shard ' + text + ' is outside 1..N')
    shard: Shard = Shard(index, count, False)
    return shard


def partition_findings(pages: list[str], count: int) -> list[str]:
    """Pages held by no shard or by more than one, and empty shards."""
    found: list[str] = []
    holders: dict[str, list[int]] = {}
    index: int
    for index in range(1, count + 1):
        chosen: list[str] = shard_pages(pages, index, count)
        if not chosen:
            found.append('shard ' + str(index) + ' of ' + str(count) + ' holds no page (' + str(len(pages)) + ' pages)')
        page: str
        for page in chosen:
            holders.setdefault(page, []).append(index)
    for page in pages:
        held: list[int] = holders.get(page, [])
        if len(held) != 1:
            found.append('page ' + page + ' is in shards ' + str(held) + ', not exactly one')
    return found


def page_ids(specs: str, bridge_panels: bool = True) -> tuple[list[str], int]:
    """The page ids of the gallery_pages array, and the size it declares (-1 when not found).

    Without the bridge panels, the ids gallery_bridge_panel_pages names are
    left out and the size is the conditional's second."""
    match: re.Match[str] | None = PAGE_ARRAY.search(specs)
    if match is None:
        return [], -1
    ids: list[str] = PAGE_ENTRY.findall(match.group(2))
    plain: re.Match[str] | None = PLAIN_SIZE.match(match.group(1))
    if plain is not None:
        return ids, int(plain.group(1))
    bridged: re.Match[str] | None = BRIDGE_SIZE.match(match.group(1))
    if bridged is None:
        return ids, -1
    if bridge_panels:
        return ids, int(bridged.group(1))
    named: re.Match[str] | None = BRIDGE_PAGES.search(specs)
    bridge: set[str] = set(re.findall(r'"([a-z0-9-]+)"', named.group(1))) if named is not None else set()
    kept: list[str] = [page for page in ids if page not in bridge]
    return kept, int(bridged.group(2))


def registration_findings(walks: list[str], tests: list[str], count: int) -> list[str]:
    """Each walk NAME:SECOND whose shards ctest did not all register."""
    found: list[str] = []
    registered: set[str] = set(tests)
    walk: str
    for walk in walks:
        name: str
        second: str
        name, _, second = walk.partition(':')
        wanted: list[str] = []
        index: int
        for index in range(1, count + 1):
            wanted.append(name + '_shard_' + str(index))
        wanted.append(name + '_' + second)
        test: str
        for test in wanted:
            if test not in registered:
                found.append(walk + ': ' + test + ' is not registered')
    return found


def findings(specs: str, count: int, walks: list[str], tests: list[str], bridge_panels: bool = True) -> list[str]:
    found: list[str] = []
    ids: list[str]
    declared: int
    ids, declared = page_ids(specs, bridge_panels)
    if declared < 0:
        found.append('no gallery_pages array in the specs')
        return found
    if len(ids) != declared:
        found.append(str(len(ids)) + ' page ids parsed, the array declares ' + str(declared))
    if len(set(ids)) != len(ids):
        found.append('a page id repeats')
    if count < 1:
        found.append('GUI_FORMS_GALLERY_WALK_SHARDS is ' + str(count))
        return found
    found.extend(partition_findings(ids, count))
    found.extend(registration_findings(walks, tests, count))
    return found


def main(arguments: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--specs', type=Path, required=True)
    parser.add_argument('--shards', type=int, required=True)
    parser.add_argument('--walk', action='append', default=[])
    parser.add_argument('--tests', nargs='*', default=[])
    parser.add_argument('--bridge-panels', type=int, choices=[0, 1], default=1,
                        help='GUI_FORMS_GALLERY_BRIDGE_PANELS of the build (the header defaults it to 1)')
    options = parser.parse_args(arguments)
    specs: str = options.specs.read_text(encoding='utf-8')
    bridge_panels: bool = options.bridge_panels != 0
    found: list[str] = findings(specs, options.shards, options.walk, options.tests, bridge_panels)
    ids: list[str]
    ids, _ = page_ids(specs, bridge_panels)
    index: int
    for index in range(1, max(options.shards, 0) + 1):
        print('shard ' + str(index) + ': ' + ' '.join(shard_pages(ids, index, options.shards)))
    line: str
    for line in found:
        print(line)
    print('gallery walk shards: ' + str(len(ids)) + ' pages, ' + str(options.shards) + ' shards, ' +
          str(len(options.walk)) + ' walks, ' + str(len(found)) + ' findings')
    status: int = 1 if found else 0
    return status


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
