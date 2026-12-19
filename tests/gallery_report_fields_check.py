"""Every node field an accessibility Gallery client reads is one the fixture
writes.

The Linux Gallery clients compare the AT-SPI tree with the fixture's report
of the semantic tree, a JSON object per node that
tests/linux_accessibility_gallery_session.hpp writes. A client that reads a
field the writer never emits fails only where its walk runs, with a KeyError
on the first node (``clipped`` and ``assertive``, on Linux CI only, after
they had been read but never written). This check reads the sources on any
host: the fields the clients read as ``node['name']`` against the names the
writer emits as ``\\"name\\":``.

    gallery_report_fields_check.py --writer SESSION_HPP --readers CLIENT_PY...

Exit 0 when every read field is written; 1 with the missing ones named.
Standard library only.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

READ: re.Pattern[str] = re.compile(r"\bnode\[['\"]([a-z_]+)['\"]\]")
WRITTEN: re.Pattern[str] = re.compile(r'\\"([a-z_]+)\\":')


def main() -> int:
    parser: argparse.ArgumentParser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--writer', required=True, type=Path)
    parser.add_argument('--readers', required=True, nargs='+', type=Path)
    arguments: argparse.Namespace = parser.parse_args()
    written: set[str] = set(WRITTEN.findall(arguments.writer.read_text(encoding='utf-8')))
    missing: list[str] = []
    reader: Path
    for reader in arguments.readers:
        read: set[str] = set(READ.findall(reader.read_text(encoding='utf-8')))
        name: str
        for name in sorted(read - written):
            missing.append(reader.name + ' reads ' + name)
    if missing:
        print('gallery report fields: read but not written by ' + arguments.writer.name + ':\n  ' +
              '\n  '.join(missing), file=sys.stderr)
        return 1
    print('gallery report fields: every field the clients read is written (' + str(len(written)) + ' written)')
    return 0


if __name__ == '__main__':
    sys.exit(main())
