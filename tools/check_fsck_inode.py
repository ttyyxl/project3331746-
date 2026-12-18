"""A4 standalone inode regression. Run from tools/ using Python 3.10+."""
import hashlib
import json
import struct
import subprocess
from datetime import datetime, timezone
from pathlib import Path

from fsck.bitmap import read_bitmap
from fsck.inode import DINODE, check_inodes, read_inode

ROOT = Path(__file__).resolve().parents[1]
SIZE = 16 * 1024 * 1024
SLOT = 20 * 512 + 2 * 64


def sha(data):
    return hashlib.sha256(data).hexdigest()


def require(ok, message):
    if not ok:
        raise AssertionError(message)


def mark(data, block):
    data[52 * 512 + block // 8] |= 1 << (block % 8)


def make(size=0, direct=(), indirect=0, kind=1, ino=2, generation=1, nlink=1, reserved=0):
    data = bytearray(SIZE)
    for b in range(60):
        mark(data, b)
    off = 20 * 512 + ino * 64
    struct.pack_into('<HHI', data, off, kind, nlink, size)
    for i, b in enumerate(direct):
        struct.pack_into('<I', data, off + 8 + 4*i, b)
    struct.pack_into('<III', data, off + 40, indirect, generation, reserved)
    return data


def regular(size):
    blocks = list(range(100, 100 + (size + 511)//512))
    index = 90 if len(blocks) > 8 else 0
    data = make(size, blocks[:8], index)
    for b in blocks:
        mark(data, b)
    if index:
        mark(data, index)
        for i, b in enumerate(blocks[8:]):
            struct.pack_into('<I', data, 90*512 + 4*i, b)
    return data


def cases():
    for size in (0, 1, 511, 512, 513, 4095, 4096, 4097, 69631, 69632):
        yield f'file-size-{size}', regular(size), None
    yield 'oversized-file', make(69633), ('F04', 'size')
    yield 'invalid-type', make(kind=9), ('F04', 'type')
    yield 'reserved-fields', make(reserved=1), ('F04', 'reserved')
    yield 'free-generation', make(kind=0, nlink=0, generation=42), None
    yield 'free-size', make(1, kind=0, nlink=0), ('F04', 'free_inode')
    yield 'free-pointer', make(direct=[61], kind=0, nlink=0), ('F04', 'free_inode')
    yield 'inode-zero', make(ino=0), ('F04', 'reserved_inode')
    yield 'last-inode', make(ino=255), None
    yield 'missing-direct', make(1), ('F07', 'direct[0]')
    yield 'unused-direct', make(direct=[61]), ('F07', 'direct[0]')
    for b, name in [(59, 'reserved'), (32768, 'outside'), (61, 'unallocated')]:
        yield 'direct-' + name, make(1, [b]), ('F05', 'direct[0]')
    data = make(1, [32767])
    mark(data, 32767)
    yield 'last-disk-block', data, None
    for b in (0, 59, 32768, 0xffffffff):
        data = regular(4097)
        struct.pack_into('<I', data, SLOT + 40, b)
        yield ('missing-index' if b == 0 else f'bad-index-{b}'), data, ('F07' if b == 0 else 'F05', 'indirect')
    data = regular(4097)
    data[52*512 + 90//8] &= ~(1 << (90 % 8))
    yield 'index-unallocated', data, ('F05', 'indirect')
    data = regular(4097)
    struct.pack_into('<I', data, 90*512, 0)
    yield 'missing-indirect-data', data, ('F07', 'indirect[0]')
    data = regular(4097)
    struct.pack_into('<I', data, 90*512 + 4, 500)
    yield 'unused-index-entry', data, ('F07', 'indirect[1]')
    data = regular(69632)
    struct.pack_into('<I', data, 90*512 + 127*4, 32768)
    yield 'last-index-outside', data, ('F05', 'indirect[127]')
    data = regular(69632)
    data[52*512 + 235//8] &= ~(1 << (235 % 8))
    yield 'last-data-unallocated', data, ('F05', 'indirect[127]')
    data = make(2048, [60, 61, 62, 63], kind=2)
    for b in range(60, 64):
        mark(data, b)
    yield 'maximum-directory', data, None
    yield 'directory-too-large', make(2080, kind=2), ('F04', 'size')
    yield 'directory-unaligned', make(33, kind=2), ('F04', 'size')
    data = make(64, [60], indirect=90, kind=2)
    mark(data, 60)
    yield 'directory-indirect', data, ('F07', 'indirect')


def main():
    out = ROOT / 'build' / ('fsck-inode-check-' + datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ'))
    out.mkdir(parents=True)
    results = []
    scope = 'Standalone inode fields and pointers; excludes ownership and reachability'

    def save(filename, value):
        (out / filename).write_text(json.dumps(value, indent=2) + '\n', encoding='utf-8')

    def passed(name):
        results.append({'case': name, 'pass': True})
        save('results.json', results)
        print('PASS', name, flush=True)

    name = 'setup'
    try:
        files = [ROOT / 'tools/fsck/bitmap.py', ROOT / 'tools/fsck/inode.py', Path(__file__).resolve()]
        save('manifest.json', {'baseline': subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip(),
              'source_sha256': {str(p.relative_to(ROOT)): sha(p.read_bytes()) for p in files}, 'scope': scope})
        require(DINODE.size == 64, 'wrong inode size')
        for name, data, error in cases():
            before = sha(data)
            report = dict(status='INCOMPLETE', structural_ok=None, semantic_ok=None, errors=[], checks_completed=[])
            active, owners = check_inodes(data, read_bitmap(data), report)
            report.update(input_sha256=before, input_unchanged=sha(data) == before)
            save(name + '.json', report)
            require(report['input_unchanged'] and report['semantic_ok'] is None, name)
            if error:
                ino = 0 if name == 'inode-zero' else 2
                require(report['status'] == 'INVALID' and report['structural_ok'] is False, name)
                require(any((e['code'], e['field'], e['inode']) == (*error, ino) for e in report['errors']), str(report['errors']))
            else:
                require(not report['errors'] and report['status'] == 'INCOMPLETE' and report['structural_ok'] is None, name)
                if name.startswith('file-size-'):
                    size = int(name.split('-')[-1])
                    ids = list(range(100, 100 + (size + 511)//512))
                    require(active[2]['size'] == size and active[2]['data_blocks'] == ids, name)
                    require(set(owners) == set(ids + ([90] if len(ids) > 8 else [])), name)
                    if len(ids) > 8:
                        require(owners[90] == [{'inode': 2, 'field': 'indirect'}], name)
                elif name == 'free-generation':
                    require(not active and not owners and read_inode(data, 2)['generation'] == 42, name)
                elif name == 'last-inode':
                    require(set(active) == {255}, name)
                elif name == 'last-disk-block':
                    require(active[2]['data_blocks'] == [32767], name)
                elif name == 'maximum-directory':
                    require(active[2]['data_blocks'] == [60, 61, 62, 63], name)
            passed(name)
        data = make()
        for name, buf, ino in [('negative-inode', data, -1), ('excess-inode', data, 256), ('boolean-inode', data, True), ('short-image', bytes(512), 1)]:
            try:
                read_inode(buf, ino)
            except ValueError:
                passed(name)
            else:
                raise AssertionError(name + ': invalid input accepted')
        require(len(results) == len({r['case'] for r in results}) == 41, 'unexpected test count')
        save('summary.json', {'result': 'PASS', 'cases': len(results), 'scope': scope})
        print('Inode boundary regression: ALL PASS')
    except Exception as exc:
        save('summary.json', {'result': 'FAIL_OR_ENV_ERROR', 'case': name, 'completed': len(results), 'error': str(exc)})
        raise
    finally:
        print('Logs:', out)


if __name__ == '__main__':
    main()
