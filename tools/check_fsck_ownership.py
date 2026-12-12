"""A4 ownership checks on synthetic V1 images; no user image is opened."""
from pathlib import Path
from datetime import datetime, timezone
import hashlib, json, struct, subprocess
from fsck.bitmap import check_bitmap
from fsck.inode import check_inodes
from fsck.ownership import check_ownership

root = Path(__file__).resolve().parents[1]
out = root / 'build' / datetime.now(timezone.utc).strftime('fsck-ownership-check-%Y%m%dT%H%M%S%fZ')
out.mkdir(parents=True)
results = []


def save(name, value):
    (out / (name + '.json')).write_text(json.dumps(value, indent=2) + chr(10))


def sha(data):
    return hashlib.sha256(data).hexdigest()


def run(name, files, want, extra=(), free=(), entries=()):
    data = bytearray(16777216)
    used = set(range(60)) | set(extra)
    for ino, (size, direct, index) in enumerate(files, 2):
        offset = 20*512 + ino*64
        struct.pack_into('<HHI', data, offset, 1, 1, size)
        for j, b in enumerate(direct):
            struct.pack_into('<I', data, offset+8+4*j, b)
            used.add(b)
        if index:
            struct.pack_into('<I', data, offset+40, index)
            used.add(index)
    for index, b in entries:
        struct.pack_into('<I', data, index*512, b)
        used.add(b)
    for b in used - set(free):
        data[52*512+b//8] |= 1 << (b%8)
    before = sha(data)
    r = dict(status='INCOMPLETE', structural_ok=None, semantic_ok=None, errors=[], checks_completed=[])
    bitmap = check_bitmap(data, r)
    _, owners = check_inodes(data, bitmap, r)
    check_ownership(bitmap, owners, r)
    r['input_sha256'] = before
    save(name, r)
    got = [(e['code'], e.get('block')) for e in r['errors']]
    if got != want or before != sha(data) or r['semantic_ok'] is not None:
        raise AssertionError((name, got, want))
    if r['status'] != ('INVALID' if want else 'INCOMPLETE') or r['structural_ok'] is not (False if want else None):
        raise AssertionError(name)
    if r['ownership']['leak_scan_complete'] != (not any(c in ('F04','F05','F07') for c,b in want)):
        raise AssertionError(name)
    for e in r['errors']:
        if e['code'] == 'F06' and len({(x['inode'], x['field']) for x in e['references']}) < 2:
            raise AssertionError(name)
    results.append(dict(case=name, **{'pass': True}))
    save('results', results)
    print('PASS', name)


if __name__ == '__main__':
    print('Logs:', out)
    sources = [Path(__file__).resolve()] + [root / 'tools/fsck' / (n+'.py') for n in ('inode','bitmap','ownership')]
    save('manifest', dict(baseline=subprocess.check_output(['git','rev-parse','HEAD'], cwd=root, text=True).strip(),
                          source_sha256={str(p.relative_to(root)):sha(p.read_bytes()) for p in sources}))
    a = (1,[60],0)
    large = (4097,range(100,108),90)
    try:
        run('reserved-only', [], [])
        run('direct', [a], [])
        run('indirect', [large], [], entries=[(90,108)])
        run('same-inode', [(513,[60,60],0)], [('F06',60)])
        run('two-inodes', [a,a], [('F06',60)])
        run('index-as-data', [large,(1,[90],0)], [('F06',90)], entries=[(90,108)])
        run('index-self', [large], [('F06',90)], entries=[(90,90)])
        run('index-direct', [large], [('F06',100)], entries=[(90,100)])
        run('shared-index', [large,(4097,range(110,118),90)], [('F06',90),('F06',108)], entries=[(90,108)])
        run('leaks', [], [('F11',60),('F11',32767)], extra=[60,32767])
        run('duplicate-and-leak', [a,a], [('F06',60),('F11',61)], extra=[61])
        run('missing-bit', [a], [('F05',60)], free=[60])
        run('unread-index', [large], [('F05',90)], free=[90], entries=[(90,108)])
        run('missing-direct', [(1,[],0)], [('F07',None)])
        run('extra-direct', [(0,[60],0)], [('F07',60)])
        save('summary', dict(result='PASS', cases=len(results), scope='standalone ownership checks'))
    except Exception as e:
        save('summary', dict(result='FAIL', completed=len(results), error=str(e)))
        raise
