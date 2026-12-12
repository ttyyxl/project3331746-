"""LitheOS fsck CLI and F01 independent regression."""
from pathlib import Path
from datetime import datetime, timezone
import hashlib
import json
import struct
import subprocess
import sys
import zlib

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build' / ('fsck-super-check-' +
    datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ'))
OUT.mkdir(parents=True)
CHECKER = ROOT / 'tools/fsck/main.py'
SIZE = 16 * 1024 * 1024
IMAGE = OUT / 'test.img'
results = []
commands = []


def save(name, value):
    (OUT / name).write_text(json.dumps(value, indent=2) + '\n')


def sha(data):
    return hashlib.sha256(data).hexdigest()


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def invoke(name, image, report, rc, extra=None):
    print('RUN', name, flush=True)
    before = sha(image.read_bytes()) if image.exists() else None
    cmd = [sys.executable, '-B', str(CHECKER),
           '--image', str(image), '--json', str(report)]
    if extra:
        cmd.extend(extra)
    commands.append(cmd)
    save('commands.json', commands)
    r = subprocess.run(cmd, stdout=subprocess.PIPE,
                       stderr=subprocess.STDOUT, timeout=30)
    (OUT / (name + '.log')).write_bytes(r.stdout)
    require(r.returncode == rc, name + ': wrong exit code')
    if before is not None:
        require(sha(image.read_bytes()) == before, name + ': image changed')
    else:
        require(not image.exists(), name + ': unexpected image creation')
    return before


def passed(name, rc, digest):
    results.append({'case': name, 'pass': True,
                    'returncode': rc, 'image_sha256': digest})
    save('results.json', results)
    print('PASS', name, flush=True)


def check(name, raw, field=None, block=1):
    IMAGE.write_bytes(raw)
    report = OUT / (name + '.json')
    rc = 0 if field is None else (2 if field == 'format_version' else 1)
    digest = invoke(name, IMAGE, report, rc)
    data = json.loads(report.read_text())
    require(data['image_sha256'] == digest, name + ': hash mismatch')
    require(data['semantic_ok'] is None, name + ': semantic overclaim')
    if field is None:
        require(data['status'] == 'STRUCTURAL_OK', name)
        require(data['structural_ok'] is True and not data['semantic_checked'], name)
        require(not data['errors'], name)
        require(data['journal']['state'] == 'EMPTY', name)
    else:
        require(data['status'] == ('UNSUPPORTED_VERSION' if rc == 2 else 'INVALID'), name)
        require(data['structural_ok'] is (None if rc == 2 else False), name)
        require('journal' not in data, name + ': journal parsed after F01 error')
        if field == 'all-zero':
            require(any(e.get('field') == 'magic' and e['code'] == 'F01'
                        for e in data['errors']), name)
        else:
            require(len(data['errors']) == 1, name)
            error = data['errors'][0]
            require(error['code'] == 'F01', name)
            require(error['block'] == block, name)
            if block == 1:
                require(error['field'] == field, name)
    passed(name, rc, digest)


def make_sb(values):
    sb = bytearray(512)
    struct.pack_into('<16I', sb, 0, *values)
    return sb


def seal(sb):
    struct.pack_into('<I', sb, 508, 0)
    struct.pack_into('<I', sb, 508, zlib.crc32(sb))


fields = [0x4c495448, 1, 512, 32768, 256, 20, 32, 52,
          8, 60, 2, 3, 4, 16, 1, 0]
valid = make_sb(fields)
seal(valid)
base = bytearray(SIZE)
base[512:1024] = valid
# Fixed V1 reserved blocks 0..59 must be allocated.
base[52 * 512:52 * 512 + 8] = ((1 << 61) - 1).to_bytes(8, 'little')
# V1 root inode and dot entries for directory validation.
struct.pack_into('<HHII', base, 20 * 512 + 64, 2, 1, 64, 60)
struct.pack_into('<I28sI28s', base, 60 * 512, 1, b'.', 1, b'..')



def super_case(name, sb, field):
    raw = bytearray(base)
    raw[512:1024] = sb
    check(name, raw, field)


try:
    save('manifest.json', {
        'baseline': subprocess.check_output(
            ['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip(),
        'source_sha256': {
            str(p.relative_to(ROOT)): sha(p.read_bytes())
            for p in sorted((ROOT / 'tools/fsck').glob('*.py')) +
                     [Path(__file__).resolve()]},
        'scope': 'CLI safety and F01 only; no complete filesystem validation',
    })
    require(struct.unpack_from('<I', valid, 508)[0] == 0x958e4a53,
            'unexpected reference CRC')
    check('valid-superblock', base)
    check('all-zero-image', bytes(SIZE), 'all-zero')

    reserved = bytearray(base)
    reserved[0] = 1
    check('reserved-block', reserved, 'reserved', 0)

    legacy = make_sb(fields)
    struct.pack_into('<I', legacy, 508, zlib.crc32(legacy[:508]))
    require(struct.unpack_from('<I', legacy, 508)[0] == 0x224961f4,
            'unexpected legacy CRC')
    super_case('legacy-508-crc', legacy, 'crc32')

    broken = bytearray(valid)
    broken[508] ^= 1
    super_case('bad-crc', broken, 'crc32')

    padding = bytearray(valid)
    padding[100] = 1
    seal(padding)
    super_case('bad-padding', padding, 'reserved')

    mutations = [
        (0, 0, 'magic'), (1, 2, 'format_version'),
        (2, 4096, 'block_bytes'), (3, 32767, 'total_blocks'),
        (4, 255, 'inode_count'), (5, 19, 'inode_start'),
        (6, 33, 'inode_blocks'), (7, 51, 'bitmap_start'),
        (8, 7, 'bitmap_blocks'), (9, 59, 'data_start'),
        (10, 1, 'log_commit'), (11, 4, 'log_desc'),
        (12, 5, 'log_payload'), (13, 17, 'log_capacity'),
        (14, 0, 'root_ino'), (15, 1, 'features'),
    ]
    for index, value, field in mutations:
        changed = list(fields)
        changed[index] = value
        sb = make_sb(changed)
        seal(sb)
        super_case('bad-' + field, sb, field)

    for name, length in [('short-image', 512), ('large-image', SIZE + 512)]:
        with IMAGE.open('wb') as f:
            f.truncate(length)
        report = OUT / (name + '.json')
        digest = invoke(name, IMAGE, report, 1)
        data = json.loads(report.read_text())
        require(data['status'] == 'INVALID', name)
        require(data['errors'][0]['code'] == 'F01', name)
        require(data['errors'][0]['actual'] == length, name)
        passed(name, 1, digest)

    IMAGE.write_bytes(base)
    name = 'missing-image'
    digest = invoke(name, OUT / 'missing.img', OUT / (name + '.json'), 2)
    passed(name, 2, digest)

    name = 'prevent-image-overwrite'
    digest = invoke(name, IMAGE, IMAGE, 2)
    passed(name, 2, digest)

    name = 'prevent-report-overwrite'
    existing = OUT / 'valid-superblock.json'
    old = sha(existing.read_bytes())
    digest = invoke(name, IMAGE, existing, 2)
    require(sha(existing.read_bytes()) == old, name)
    passed(name, 2, digest)

    name = 'invalid-expect'
    bad = OUT / 'malformed-expect.txt'
    bad.write_text('{broken')
    digest = invoke(name, IMAGE, OUT / (name + '.json'), 2,
                    ['--expect', str(bad)])
    require(bad.read_text() == '{broken', name)
    passed(name, 2, digest)

    require(len(results) == 28, 'unexpected case count')
    save('summary.json', {'result': 'PASS', 'cases': len(results),
        'scope': 'F01 and CLI regression; no full fsck'})
    print('F01 and CLI regression: ALL PASS')
except Exception as error:
    save('summary.json', {'result': 'FAIL_OR_ENV_ERROR',
        'completed': len(results), 'error': str(error)})
    raise
finally:
    print('Logs:', OUT)
