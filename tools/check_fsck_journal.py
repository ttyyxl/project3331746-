"""LitheOS independent F02 journal regression."""
from pathlib import Path
from datetime import datetime, timezone
import hashlib
import json
import struct
import subprocess
import sys
import zlib

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build' / ('fsck-journal-check-' +
    datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ'))
OUT.mkdir(parents=True)
CHECKER = ROOT / 'tools/fsck/main.py'
IMAGE = OUT / 'test.img'
results = []
commands = []


def save(name, data):
    (OUT / name).write_text(json.dumps(data, indent=2) + '\n')


def sha(data):
    return hashlib.sha256(data).hexdigest()


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def put(raw, offset, value):
    struct.pack_into('<I', raw, offset, value)


def seal(raw, offset):
    put(raw, offset, 0)
    put(raw, offset, zlib.crc32(raw))


base = bytearray(16 * 1024 * 1024)
sb = bytearray(512)
struct.pack_into('<16I', sb, 0,
    0x4c495448, 1, 512, 32768, 256, 20, 32, 52,
    8, 60, 2, 3, 4, 16, 1, 0)
seal(sb, 508)
base[512:1024] = sb
# Fixed V1 reserved blocks 0..59 must be allocated.
base[52 * 512:52 * 512 + 8] = ((1 << 61) - 1).to_bytes(8, 'little')
# V1 root inode and dot entries for directory validation.
struct.pack_into('<HHII', base, 20 * 512 + 64, 2, 1, 64, 60)
struct.pack_into('<I28sI28s', base, 60 * 512, 1, b'.', 1, b'..')



def make(targets, variant=''):
    raw = bytearray(base)
    desc = bytearray(512)
    count = len(targets)
    struct.pack_into('<IIQIIQ', desc, 0,
        0x4c444553, 1, 7, count, 0, 0)
    for i, target in enumerate(targets):
        payload = bytes((i * 31 + j * 7 + 3) & 255 for j in range(512))
        start = (4 + i) * 512
        raw[start:start + 512] = payload
        struct.pack_into('<II', desc, 32 + 8 * i,
                         target, zlib.crc32(payload))
    if variant == 'desc-magic':
        put(desc, 0, 0)
    if variant == 'desc-version':
        put(desc, 4, 2)
    if variant == 'txn-mismatch':
        struct.pack_into('<Q', desc, 8, 8)
    if variant == 'count-mismatch':
        put(desc, 16, count + 1)
    if variant == 'desc-reserved':
        desc[24] = 1
    if variant == 'unused-entry':
        desc[32 + count * 8] = 1
    if variant == 'desc-padding':
        desc[511] = 1
    seal(desc, 20)
    dcrc = struct.unpack_from('<I', desc, 20)[0]
    commit = bytearray(512)
    struct.pack_into('<IIQIIII', commit, 0,
        0x4c434f4d, 1, 7, count, dcrc, 0, 0)
    if variant == 'commit-magic':
        put(commit, 0, 0)
    if variant == 'commit-version':
        put(commit, 4, 2)
    if variant == 'commit-flags':
        put(commit, 28, 1)
    if variant == 'commit-padding':
        commit[511] = 1
    if variant == 'desc-reference':
        put(commit, 20, dcrc ^ 1)
    if variant == 'zero-count':
        put(commit, 16, 0)
    if variant == 'excess-count':
        put(commit, 16, 17)
    seal(commit, 24)
    if variant == 'commit-crc':
        commit[24] ^= 1
    if variant == 'desc-crc':
        desc[20] ^= 1
    if variant == 'payload-crc':
        raw[4 * 512] ^= 1
    if variant == 'last-payload-crc':
        raw[19 * 512 + 511] ^= 1
    if variant == 'stale':
        commit = bytearray(512)
    raw[1024:1536] = commit
    raw[1536:2048] = desc
    return raw


def run(name, raw, state, field=None, block=None, targets=None):
    print('RUN', name, flush=True)
    IMAGE.write_bytes(raw)
    before = sha(raw)
    report = OUT / (name + '.json')
    cmd = [sys.executable, '-B', str(CHECKER),
           '--image', str(IMAGE), '--json', str(report)]
    commands.append(cmd)
    save('commands.json', commands)
    r = subprocess.run(cmd, stdout=subprocess.PIPE,
                       stderr=subprocess.STDOUT, timeout=30)
    (OUT / (name + '.log')).write_bytes(r.stdout)
    expected_rc = {'EMPTY': 0, 'RECOVERY_REQUIRED': 3, 'CORRUPT': 4}[state]
    require(r.returncode == expected_rc, name + ': wrong exit code')
    require(sha(IMAGE.read_bytes()) == before, name + ': image changed')
    data = json.loads(report.read_text())
    require(data['image_sha256'] == before, name + ': wrong hash')
    require(data['journal']['state'] == state, name + ': wrong journal state')
    require(data['needs_recovery'] is (state == 'RECOVERY_REQUIRED'), name)
    require(not data['semantic_checked'] and data['semantic_ok'] is None, name + ': semantic overclaim')
    if field is not None:
        require(data['status'] == 'CORRUPT_JOURNAL', name)
        require(data['structural_ok'] is False, name)
        require(len(data['errors']) == 1, name)
        error = data['errors'][0]
        require(error['code'] == 'F02', name)
        require(error['field'] == field, name + ': wrong field')
        require(error['block'] == block, name + ': wrong block')
    else:
        require(not data['errors'], name)
        require(data['structural_ok'] is (True if state == 'EMPTY' else None), name)
        expected = 'STRUCTURAL_OK' if state == 'EMPTY' else state
        require(data['status'] == expected, name)
        if targets is not None:
            require(data['journal']['targets'] == targets, name)
            require(data['journal']['count'] == len(targets), name)
            require(data['journal']['txn_id'] == 7, name)
    results.append({'case': name, 'pass': True,
                    'journal_state': state, 'returncode': r.returncode,
                    'expected_field': field, 'expected_block': block,
                    'input_unchanged': True, 'image_sha256': before})
    save('results.json', results)
    print('PASS', name, flush=True)


try:
    save('manifest.json', {
        'baseline': subprocess.check_output(
            ['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip(),
        'source_sha256': {
            str(p.relative_to(ROOT)): sha(p.read_bytes())
            for p in sorted((ROOT / 'tools/fsck').glob('*.py')) +
                     [Path(__file__).resolve()]},
        'scope': 'independent synthetic F02 journal tests; no replay',
    })
    run('empty', base, 'EMPTY')
    run('stale', make([61], 'stale'), 'EMPTY')
    run('single', make([61]), 'RECOVERY_REQUIRED', targets=[61])
    run('lower-bound', make([20]), 'RECOVERY_REQUIRED', targets=[20])
    run('upper-bound', make([32767]), 'RECOVERY_REQUIRED', targets=[32767])
    maximum = list(range(60, 76))
    run('capacity-16', make(maximum), 'RECOVERY_REQUIRED', targets=maximum)

    for variant, field, block in [
        ('commit-magic', 'magic', 2),
        ('commit-version', 'version', 2),
        ('commit-flags', 'reserved', 2),
        ('commit-padding', 'reserved', 2),
        ('commit-crc', 'commit_crc', 2),
        ('zero-count', 'count', 2),
        ('excess-count', 'count', 2),
        ('desc-magic', 'magic', 3),
        ('desc-version', 'version', 3),
        ('txn-mismatch', 'txn_id', 3),
        ('count-mismatch', 'count', 3),
        ('desc-reserved', 'reserved', 3),
        ('unused-entry', 'reserved', 3),
        ('desc-padding', 'reserved', 3),
        ('desc-crc', 'descriptor_crc', 3),
        ('desc-reference', 'descriptor_crc', 2),
        ('payload-crc', 'payload_crc', 4),
    ]:
        run(variant, make([61], variant), 'CORRUPT', field, block)

    for target in (0, 1, 2, 3, 4, 19, 32768, 0xffffffff):
        run('bad-target-' + str(target), make([target]),
            'CORRUPT', 'target', 3)
    run('duplicate-target', make([61, 61]), 'CORRUPT', 'target', 3)
    run('last-payload-crc', make(maximum, 'last-payload-crc'),
        'CORRUPT', 'payload_crc', 19)
    require(len(results) == 33, 'unexpected case count')
    save('summary.json', {'result': 'PASS', 'cases': len(results),
        'scope': 'F02 journal validation only; no recovery or full fsck'})
    print('F02 journal regression: ALL PASS')
except Exception as error:
    save('summary.json', {'result': 'FAIL_OR_ENV_ERROR',
        'completed': len(results), 'error': str(error)})
    raise
finally:
    print('Logs:', OUT)
