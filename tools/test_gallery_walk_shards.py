#!/usr/bin/env python3
"""Tests for tests/gallery_walk_shards.py: the shard rule and its coverage check."""
from __future__ import annotations

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tests'))
import gallery_walk_shards  # noqa: E402

SPECS: str = ('inline constexpr std::array<GalleryPageSpec, 3> gallery_controls_pages {{\n'
              '    {"basics", "Basic controls",\n'
              '     "Buttons and labels.",\n'
              '     false, "Information display"},\n'
              '    {"values", "Values and state",\n'
              '     "Bound values.", false, "Value setting"},\n'
              '    {"help-book", "Help book",\n'
              '     "A help book.", false, "Components"},\n'
              '}};\n'
              'inline constexpr std::array<GalleryPageSpec, 1> gallery_graphics_pages {{\n'
              '    {"instrument", "Custom instrument",\n'
              '     "A sweep.", false, "Components"},\n'
              '}};\n')


def gallery(pages: int) -> list[str]:
    names: list[str] = []
    index: int
    for index in range(pages):
        names.append('page-' + str(index))
    return names


class ShardRuleTests(unittest.TestCase):
    def test_every_page_lands_in_exactly_one_shard(self) -> None:
        pages: int
        for pages in range(1, 80):
            count: int
            for count in range(1, min(pages, 12) + 1):
                held: list[str] = []
                index: int
                for index in range(1, count + 1):
                    held.extend(gallery_walk_shards.shard_pages(gallery(pages), index, count))
                self.assertEqual(held, gallery(pages), str(pages) + ' pages in ' + str(count) + ' shards')

    def test_shards_differ_in_size_by_at_most_one(self) -> None:
        sizes: list[int] = []
        index: int
        for index in range(1, 7):
            sizes.append(len(gallery_walk_shards.shard_pages(gallery(51), index, 6)))
        self.assertEqual(sum(sizes), 51)
        self.assertLessEqual(max(sizes) - min(sizes), 1)

    def test_parse_shard(self) -> None:
        self.assertEqual(gallery_walk_shards.parse_shard('2/6', 'supplement'),
                         gallery_walk_shards.Shard(2, 6, False))
        self.assertTrue(gallery_walk_shards.parse_shard('supplement', 'supplement').second_window)
        text: str
        for text in ('0/6', '7/6', '1/0', 'two', 'off-tree'):
            with self.assertRaises(ValueError):
                gallery_walk_shards.parse_shard(text, 'supplement')


class CoverageCheckTests(unittest.TestCase):
    def test_specs_parse(self) -> None:
        # The walks hold the Controls pages; the Graphics table is not theirs.
        ids: list[str]
        declared: int
        ids, declared = gallery_walk_shards.page_ids(SPECS)
        self.assertEqual(ids, ['basics', 'values', 'help-book'])
        self.assertEqual(declared, 3)

    def test_clean_registration_passes(self) -> None:
        tests: list[str] = ['walk_shard_1', 'walk_shard_2', 'walk_supplement']
        self.assertEqual(gallery_walk_shards.findings(SPECS, 2, ['walk:supplement'], tests), [])

    def test_missing_shard_is_a_finding(self) -> None:
        found: list[str] = gallery_walk_shards.findings(SPECS, 2, ['walk:supplement'],
                                                        ['walk_shard_1', 'walk_supplement'])
        self.assertEqual(found, ['walk:supplement: walk_shard_2 is not registered'])

    def test_empty_shard_is_a_finding(self) -> None:
        found: list[str] = gallery_walk_shards.findings(SPECS, 4, [], [])
        self.assertEqual(len(found), 1)
        self.assertIn('holds no page', found[0])

    def test_unparsed_page_is_a_finding(self) -> None:
        found: list[str] = gallery_walk_shards.findings(SPECS.replace('<GalleryPageSpec, 3>', '<GalleryPageSpec, 4>'),
                                                        1, [], [])
        self.assertEqual(found, ['3 page ids parsed, the array declares 4'])


if __name__ == '__main__':
    unittest.main()
