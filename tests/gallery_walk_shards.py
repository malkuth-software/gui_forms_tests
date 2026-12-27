#!/usr/bin/env python3
"""The Gallery-wide accessibility walks' shards, and the check that they cover the control set.

Every test ends within a minute (owner, 2026-11-29: "if any test goes over
1 minute this is a problem"), so the Gallery-wide walks (the AT-SPI
client tests/linux_accessibility_gallery_client.py, the MSAA client
tests/windows_accessibility_msaa_gallery_tests.cpp, the UI Automation
client tests/windows_accessibility_uia_gallery_tests.cpp and the rendered
contrast check tests/window_guideline_gallery_tests.cpp) each run in shards
(cmake/GalleryWalkShards.cmake registers them), over each of the Gallery's
two programs: GUI_FORMS_GALLERY_WALK_SHARDS page shards for Controls plus one
for the second window, and GUI_FORMS_GRAPHICS_WALK_SHARDS for Graphics.

The walked pages show the control set: every page of the Controls program
(demo/gallery_page_specs.hpp's gallery_controls_pages), and each page of the
Graphics program (gallery_graphics_pages) that the registry
(manifests/controls.json, gallery_page) places a control on.
tests/support/gallery_programs.hpp's walked_gallery_page is the same rule.

The shard rule, here and in tests/support/gallery_walk_shards.hpp: shard K
of N (K from 1) takes the pages at positions [P*(K-1)/N, P*K/N) of its
program's P walked pages, rounded down. The shards
are contiguous runs in the list's order, so together they hold every page
once, whatever pages the list holds: a page added to the list lands in a
shard without any list to update.

As a program it checks that, for the build that registered the walks:

    gallery_walk_shards.py --specs gallery_page_specs.hpp --registry controls.json
        --shards N --graphics-shards G [--walk NAME:SECOND ...] [--graphics-walk NAME ...] [--tests NAME ...]

- the page ids parsed from the specs number what each array declares, with
  no repeat;
- every page the registry names is a walked page of one of the programs;
- shards 1..N hold every Controls page exactly once, shards 1..G every walked
  Graphics page, and none is empty;
- every walk named by --walk (its test name and its second shard's suffix)
  has each of its N page shards and its second-window shard among --tests,
  the names ctest registered, and every walk named by --graphics-walk its G.

Exit 0 when clean; 1 with one line per finding.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import json
from pathlib import Path
import re
import sys

# The Gallery's programs, in walk order.
CONTROLS: str = 'controls'
GRAPHICS: str = 'graphics'
# A program's array declaration and its entries' leading id, in the specs header.
PAGE_ARRAY: re.Pattern[str] = re.compile(
    r'std::array<GalleryPageSpec,\s*([^>]+)>\s*gallery_(controls|graphics)_pages\s*\{\{(.*?)\}\};', re.DOTALL)
PLAIN_SIZE: re.Pattern[str] = re.compile(r'^\s*(\d+)U?\s*$')
PAGE_ENTRY: re.Pattern[str] = re.compile(r'^\s*\{"([a-z0-9-]+)",', re.MULTILINE)


@dataclass(frozen=True)
class Shard:
    """One shard of a program's walk: page shard `index` of `count` (from
    1), or the Controls walk's second window (index 0)."""
    index: int
    count: int
    second_window: bool
    program: str = CONTROLS

    def label(self) -> str:
        if self.second_window:
            return 'second window'
        text: str = self.program + ' shard ' + str(self.index) + ' of ' + str(self.count)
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


def parse_shard(text: str, second_window: str, program: str = CONTROLS) -> Shard:
    """'K/N' with 1 <= K <= N, or the Controls walk's second-window name. Raises ValueError otherwise."""
    if program not in (CONTROLS, GRAPHICS):
        raise ValueError('a program is ' + CONTROLS + ' or ' + GRAPHICS + ', not ' + repr(program))
    if text == second_window and program == CONTROLS:
        return Shard(0, 0, True)
    match: re.Match[str] | None = re.fullmatch(r'(\d+)/(\d+)', text)
    if match is None:
        raise ValueError('a shard is K/N or ' + second_window + ', not ' + repr(text))
    index: int = int(match.group(1))
    count: int = int(match.group(2))
    if count < 1 or index < 1 or index > count:
        raise ValueError('shard ' + text + ' is outside 1..N')
    shard: Shard = Shard(index, count, False, program)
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


def page_ids(specs: str, program: str) -> tuple[list[str], int]:
    """The page ids of a program's array, and the size it declares (-1 when not found)."""
    match: re.Match[str]
    for match in PAGE_ARRAY.finditer(specs):
        if match.group(2) != program:
            continue
        ids: list[str] = PAGE_ENTRY.findall(match.group(3))
        size: re.Match[str] | None = PLAIN_SIZE.match(match.group(1))
        declared: int = int(size.group(1)) if size is not None else -1
        return ids, declared
    return [], -1


def registry_pages(registry: list[dict[str, object]]) -> set[str]:
    """The pages the registry places a control on."""
    pages: set[str] = set()
    entry: dict[str, object]
    for entry in registry:
        page: str = str(entry.get('gallery_page') or '')
        if page:
            pages.add(page)
    return pages


def walked_pages(specs: str, registered: set[str], program: str) -> list[str]:
    """The program's pages the walks cover, in its table's order."""
    ids: list[str]
    ids, _ = page_ids(specs, program)
    if program == CONTROLS:
        return ids
    walked: list[str] = []
    page: str
    for page in ids:
        if page in registered:
            walked.append(page)
    return walked


def registration_findings(walks: list[str], tests: list[str], count: int) -> list[str]:
    """Each walk NAME:SECOND, or NAME for one with no second window, whose shards ctest did not all register."""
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
        if second:
            wanted.append(name + '_' + second)
        test: str
        for test in wanted:
            if test not in registered:
                found.append(walk + ': ' + test + ' is not registered')
    return found


def table_findings(specs: str, program: str) -> list[str]:
    """A page table that did not parse as its array declares, or repeats a page."""
    found: list[str] = []
    ids: list[str]
    declared: int
    ids, declared = page_ids(specs, program)
    if declared < 0:
        found.append('no gallery_' + program + '_pages array in the specs')
        return found
    if len(ids) != declared:
        found.append(program + ': ' + str(len(ids)) + ' page ids parsed, the array declares ' + str(declared))
    if len(set(ids)) != len(ids):
        found.append(program + ': a page id repeats')
    return found


def findings(specs: str, registered: set[str], counts: dict[str, int], walks: dict[str, list[str]],
             tests: list[str]) -> list[str]:
    """Every finding over both programs: `counts` and `walks` hold each program's shard count and walks."""
    found: list[str] = []
    covered: set[str] = set()
    program: str
    for program in (CONTROLS, GRAPHICS):
        found.extend(table_findings(specs, program))
        pages: list[str] = walked_pages(specs, registered, program)
        covered.update(pages)
        count: int = counts[program]
        if count < 1:
            found.append(program + ': the shard count is ' + str(count))
            continue
        finding: str
        for finding in partition_findings(pages, count):
            found.append(program + ': ' + finding)
        found.extend(registration_findings(walks[program], tests, count))
    page: str
    for page in sorted(registered - covered):
        found.append('the registry places a control on ' + page + ', a page no walk covers')
    return found


def main(arguments: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--specs', type=Path, required=True)
    parser.add_argument('--registry', type=Path, required=True)
    parser.add_argument('--shards', type=int, required=True)
    parser.add_argument('--graphics-shards', type=int, required=True)
    parser.add_argument('--walk', action='append', default=[])
    parser.add_argument('--graphics-walk', action='append', default=[])
    parser.add_argument('--tests', nargs='*', default=[])
    options = parser.parse_args(arguments)
    specs: str = options.specs.read_text(encoding='utf-8')
    registered: set[str] = registry_pages(json.loads(options.registry.read_text(encoding='utf-8'))['controls'])
    counts: dict[str, int] = {CONTROLS: options.shards, GRAPHICS: options.graphics_shards}
    walks: dict[str, list[str]] = {CONTROLS: options.walk, GRAPHICS: options.graphics_walk}
    found: list[str] = findings(specs, registered, counts, walks, options.tests)
    program: str
    for program in (CONTROLS, GRAPHICS):
        pages: list[str] = walked_pages(specs, registered, program)
        index: int
        for index in range(1, max(counts[program], 0) + 1):
            print(program + ' shard ' + str(index) + ': ' + ' '.join(shard_pages(pages, index, counts[program])))
        print(program + ': ' + str(len(pages)) + ' walked pages, ' + str(counts[program]) + ' shards, ' +
              str(len(walks[program])) + ' walks')
    line: str
    for line in found:
        print(line)
    print('gallery walk shards: ' + str(len(found)) + ' findings')
    status: int = 1 if found else 0
    return status


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
