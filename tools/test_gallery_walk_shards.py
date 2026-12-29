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
              'inline constexpr std::array<GalleryPageSpec, 3> gallery_graphics_pages {{\n'
              '    {"instrument", "Custom instrument",\n'
              '     "A sweep.", false, "Components"},\n'
              '    {"lcd-panes", "LCD panes",\n'
              '     "A pane.", false, "Components"},\n'
              '    {"node-graphs", "Node graphs",\n'
              '     "A canvas.", false, "Components"},\n'
              '}};\n')
# The registry places controls on two of the Graphics pages; instrument is an exhibit.
REGISTERED: set[str] = {'basics', 'lcd-panes', 'node-graphs'}


def check(controls: int, graphics: int, walks: list[str], graphics_walks: list[str], tests: list[str],
          specs: str = SPECS, registered: set[str] = REGISTERED) -> list[str]:
    found: list[str] = gallery_walk_shards.findings(specs, registered, {'controls': controls, 'graphics': graphics},
                                                    {'controls': walks, 'graphics': graphics_walks}, tests)
    return found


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

    def test_parse_graphics_shard(self) -> None:
        self.assertEqual(gallery_walk_shards.parse_shard('2/3', 'supplement', 'graphics'),
                         gallery_walk_shards.Shard(2, 3, False, 'graphics'))
        # The second window belongs to the Controls walk.
        with self.assertRaises(ValueError):
            gallery_walk_shards.parse_shard('supplement', 'supplement', 'graphics')
        with self.assertRaises(ValueError):
            gallery_walk_shards.parse_shard('1/3', 'supplement', 'mockups')


class CoverageCheckTests(unittest.TestCase):
    def test_specs_parse(self) -> None:
        self.assertEqual(gallery_walk_shards.page_ids(SPECS, 'controls'), (['basics', 'values', 'help-book'], 3))
        self.assertEqual(gallery_walk_shards.page_ids(SPECS, 'graphics'), (['instrument', 'lcd-panes', 'node-graphs'], 3))

    def test_walked_pages_show_the_control_set(self) -> None:
        # Every Controls page, registered or not; a Graphics page only when the registry names it.
        self.assertEqual(gallery_walk_shards.walked_pages(SPECS, REGISTERED, 'controls'), ['basics', 'values', 'help-book'])
        self.assertEqual(gallery_walk_shards.walked_pages(SPECS, REGISTERED, 'graphics'), ['lcd-panes', 'node-graphs'])

    def test_registry_pages(self) -> None:
        registry: list[dict[str, object]] = [{'id': 'button', 'gallery_page': 'basics'},
                                             {'id': 'lcd_pane', 'gallery_page': 'lcd-panes'}, {'id': 'timer'}]
        self.assertEqual(gallery_walk_shards.registry_pages(registry), {'basics', 'lcd-panes'})

    def test_clean_registration_passes(self) -> None:
        tests: list[str] = ['walk_shard_1', 'walk_shard_2', 'walk_supplement', 'graphics_walk_shard_1']
        self.assertEqual(check(2, 1, ['walk:supplement'], ['graphics_walk'], tests), [])

    def test_missing_shard_is_a_finding(self) -> None:
        self.assertEqual(check(2, 1, ['walk:supplement'], [], ['walk_shard_1', 'walk_supplement']),
                         ['walk:supplement: walk_shard_2 is not registered'])
        self.assertEqual(check(1, 2, [], ['graphics_walk'], ['graphics_walk_shard_1']),
                         ['graphics_walk: graphics_walk_shard_2 is not registered'])

    def test_empty_shard_is_a_finding(self) -> None:
        for controls, graphics in ((4, 1), (1, 3)):
            found: list[str] = check(controls, graphics, [], [], [])
            self.assertEqual(len(found), 1)
            self.assertIn('holds no page', found[0])

    def test_registry_page_outside_the_walks_is_a_finding(self) -> None:
        found: list[str] = check(1, 1, [], [], [], registered=REGISTERED | {'mail-desk'})
        self.assertEqual(found, ['the registry places a control on mail-desk, a page no walk covers'])

    def test_unparsed_page_is_a_finding(self) -> None:
        specs: str = SPECS.replace('<GalleryPageSpec, 3> gallery_controls', '<GalleryPageSpec, 4> gallery_controls')
        self.assertEqual(check(1, 1, [], [], [], specs=specs), ['controls: 3 page ids parsed, the array declares 4'])


if __name__ == '__main__':
    unittest.main()
