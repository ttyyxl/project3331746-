"""Verify completion before accepting the parked guest's external timeout."""
import json
import re
import sys
from pathlib import Path

text = Path(sys.argv[1]).read_text()
match = re.search(r'B4 exits=(\d+) switches=(\d+) user_ticks=(\d+) multi_dispatch_with_ticks=(\d+) free_pages=(\d+)',text)
if not match or 'panic:' in text.lower():
    raise SystemExit('missing counters or panic')
exits,switches,ticks,multi,free = map(int,match.groups())
if not (switches>=exits>=4 and ticks>=multi>=3 and free>0):
    raise SystemExit('accounting')
for marker in ('multi-process scheduling stress PASS','process capacity and orphan reaping PASS',
               'INIT reclaimed and shell returned','mutex pipe and post-reap PASS',
               'B-owned production runtime closure PASS'):
    if marker not in text:
        raise SystemExit(marker)
print(json.dumps(dict(exits=exits,switches=switches,user_ticks=ticks,
                      multi_dispatch_with_ticks=multi,free_pages=free)))
