#!/usr/bin/env python3
"""Write the declared fail-fast sites of a gui_forms source tree, one per line.

Every "<area>.<entry>" string literal on a line that names fail_fast, a
fail-fast gate (call_failing_fast, call_object_failing_fast,
fail_fast_at_gate) or an stxlib::Operation. A fail-fast stop names its site as
such a literal (gui_forms/diagnostics/fail_fast/fail_fast.hpp: "an
stxlib::Operation, so it is a string literal"), so a report whose site is not
in the list stopped somewhere no source declares: an undeclared site. The
bit-flip battery (cmake/bit_flip_runner.cmake) and the property-range engine
(cmake/property_range_engine.cmake) accept a fail_fast in a write only at a
declared site.

Usage: declared_fail_fast_sites.py SOURCE OUTPUT
"""
import re
import sys
from pathlib import Path

LINE = re.compile(r'fail_fast|failing_fast|Operation')
SITE = re.compile(r'"([a-z0-9_]+(?:\.[a-z0-9_]+)+)"')
SUFFIXES = {'.cpp', '.hpp', '.h', '.inc', '.mm'}


def main() -> int:
    source, output = Path(sys.argv[1]), Path(sys.argv[2])
    sites: set[str] = set()
    for root in (source / 'src', source / 'include'):
        for path in root.rglob('*'):
            if path.suffix not in SUFFIXES or not path.is_file():
                continue
            for line in path.read_text(encoding='utf-8', errors='replace').splitlines():
                if LINE.search(line):
                    sites.update(SITE.findall(line))
    if not sites:
        print(f'declared_fail_fast_sites: no fail-fast site under {source}', file=sys.stderr)
        return 1
    output.write_text(''.join(site + '\n' for site in sorted(sites)), encoding='utf-8')
    print(f'declared fail-fast sites: {len(sites)}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
