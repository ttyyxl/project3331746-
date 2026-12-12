"""Independent F03 bitmap regression for LitheOS V1."""
from pathlib import Path
from datetime import datetime, timezone
import hashlib
import json
import subprocess
import sys

from fsck.bitmap import (
    read_bitmap, is_allocated, allocated_data_blocks, check_bitmap,
)

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build' / ('fsck-bitmap-check-' +
    datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ'))
OUT.mkdir(parents=True)
SIZE = 16 * 1024 * 1024
OFFSET = 52 * 512
results = []


def save(name, value):
    (OUT / name).write_text(json.dumps(value, indent=2) + '\n')


def sha(data):
    return hashlib.sha256(data).hexdigest()


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def passed(name):
    results.append({'case': name, 'pass': True})
    save('results.json', results)
    print('PASS', name, flush=True)


def run(name, allocated, expected_missing):
    data = bytearray(SIZE)
    bits = sum(1 << block for block in allocated)
    data[OFFSET:OFFSET + 4096] = bits.to_bytes(4096, 'little')
    before = sha(data)
    report = {
        'status': 'INCOMPLETE',
        'structural_ok': None,
        'semantic_ok': None,
        'errors': [],
        'checks_completed': [],
    }
    bitmap = check_bitmap(data, report)
    require(sha(data) == before, name + ': input changed')
    require(len(bitmap) == 4096, name + ': bitmap length')
    info = report['bitmap']
    require(info['allocated_blocks'] == len(allocated), name)
    require(info['free_blocks'] == 32768 - len(allocated), name)
    require(info['missing_reserved_blocks'] == expected_missing, name)
    require(info['allocated_reserved_blocks'] == 60 - len(expected_missing), name)
    expected_data = {n for n in allocated if n >= 60}
    require(info['allocated_data_blocks'] == len(expected_data), name)
    require(allocated_data_blocks(bitmap) == expected_data, name)
    require(report['semantic_ok'] is None, name)
    require(len(report['errors']) == len(expected_missing), name)
    if expected_missing:
        require(report['status'] == 'INVALID', name)
        require(report['structural_ok'] is False, name)
        require([e['block'] for e in report['errors']] == expected_missing, name)
        require(all(e['code'] == 'F03' for e in report['errors']), name)
    else:
        require(report['status'] == 'INCOMPLETE', name)
        require(report['structural_ok'] is None, name)
    report['image_sha256'] = before
    report['input_unchanged'] = True
    save(name + '.json', report)
    passed(name)


def reject(name, function):
    try:
        function()
    except ValueError:
        passed(name)
        return
    raise RuntimeError(name + ': invalid input accepted')


try:
    save('manifest.json', {
        'baseline': subprocess.check_output(
            ['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip(),
        'source_sha256': {
            str(p.relative_to(ROOT)): sha(p.read_bytes())
            for p in [ROOT / 'tools/fsck/bitmap.py', Path(__file__).resolve()]},
        'scope': 'standalone F03; no inode ownership interpretation',
    })
    reserved = set(range(60))
    run('initial-root-bitmap', set(range(61)), [])
    run('reserved-only', reserved, [])
    run('empty-bitmap', set(), list(range(60)))

    for block in (0, 1, 2, 3, 4, 7, 8, 19, 20, 51, 52, 59):
        run('missing-reserved-' + str(block),
            reserved - {block}, [block])

    run('multiple-missing', reserved - {0, 19, 52, 59}, [0, 19, 52, 59])
    run('last-data-block', reserved | {32767}, [])
    run('bitmap-block-boundaries',
        reserved | {4095, 4096, 8191, 8192, 16383, 16384, 32767}, [])
    run('all-allocated', set(range(32768)), [])

    blank = bytes(4096)
    reject('negative-index', lambda: is_allocated(blank, -1))
    reject('excess-index', lambda: is_allocated(blank, 32768))
    reject('boolean-index', lambda: is_allocated(blank, True))
    reject('short-bitmap', lambda: is_allocated(bytes(4095), 0))
    reject('oversized-bitmap', lambda: is_allocated(bytes(4097), 0))
    reject('short-image', lambda: read_bitmap(bytes(512)))
    reject('oversized-image', lambda: read_bitmap(bytes(SIZE + 1)))

    require(len(results) == 26, 'unexpected case count')
    save('summary.json', {
        'result': 'PASS', 'cases': len(results),
        'scope': 'standalone F03 bitmap validation only',
    })
    print('F03 bitmap regression: ALL PASS')
except Exception as error:
    save('summary.json', {
        'result': 'FAIL_OR_ENV_ERROR',
        'completed': len(results), 'error': str(error),
    })
    raise
finally:
    print('Logs:', OUT)
