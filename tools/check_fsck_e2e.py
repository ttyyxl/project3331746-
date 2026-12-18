"""A4-04C CLI regression; synthetic V1 images only. Run with python3 -B."""
import hashlib
import json
import struct
import subprocess
import sys
import tempfile
import zlib
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / 'tools/fsck/main.py'
BIT = 52 * 512
INO = 20 * 512


def sha(data):
    return hashlib.sha256(data).hexdigest()


def put(buf, pos, n):
    struct.pack_into('<I', buf, pos, n)


def mark(buf, b):
    buf[BIT + b // 8] |= 1 << (b % 8)


def base_image():
    buf = bytearray(16777216)
    struct.pack_into('<16I', buf, 512, 0x4c495448, 1, 512, 32768, 256,
                     20, 32, 52, 8, 60, 2, 3, 4, 16, 1, 0)
    put(buf, 1020, zlib.crc32(buf[512:1024]))
    for b in range(61):
        mark(buf, b)
    struct.pack_into('<HHII', buf, INO+64, 2, 1, 64, 60)
    struct.pack_into('<I28sI28s', buf, 60*512, 1, b'.', 1, b'..')
    if sha(buf) != '909612ebc901c15cd708053e1c09358114ad98b9dc181c8d4751baf70bac332b':
        raise ValueError('fixture differs from reference control')
    return buf


def cases():
    buf = base_image()
    yield 'root', buf, 0, []
    mark(buf, 32767)
    yield 'last-leak', buf, 1, [('F11', 32767)]
    buf = base_image()
    buf[BIT+7] &= ~8
    yield 'reserved-59', buf, 1, [('F03', 59)]
    buf = base_image()
    buf[BIT+7] &= ~16
    yield 'root-free', buf, 1, [('F05', 60)]
    buf = base_image()
    struct.pack_into('<HHII', buf, INO+128, 1, 1, 1, 60)
    yield 'shared-root', buf, 1, [('F06', 60)]
    mark(buf, 61)
    yield 'duplicate-and-leak', buf, 1, [('F06', 60), ('F11', 61)]
    buf = base_image()
    struct.pack_into('<HHI', buf, INO+128, 1, 1, 69633)
    yield 'oversize', buf, 1, [('F04', None)]
    put(buf, INO+132, 1)
    yield 'hole', buf, 1, [('F07', None)]
    buf = base_image()
    struct.pack_into('<HHI8II', buf, INO+128, 1, 1, 4097, *range(61,69), 69)
    for b in range(61,71):
        mark(buf, b)
    put(buf, 69*512, 70)
    buf[BIT+8] &= ~(1 << 5)
    yield 'free-index-no-false-leak', buf, 1, [('F05', 69)]
    buf = base_image()
    buf[BIT] = 0  # Must not be inspected until the transaction has been replayed.
    struct.pack_into('<IIQIIQII', buf, 1536, 0x4c444553, 1, 8, 1, 0, 0, 52, zlib.crc32(bytes(512)))
    crc = zlib.crc32(buf[1536:2048])
    put(buf, 1556, crc)
    struct.pack_into('<IIQIIII', buf, 1024, 0x4c434f4d, 1, 8, 1, crc, 0, 0)
    put(buf, 1048, zlib.crc32(buf[1024:1536]))
    yield 'pending-gate', buf, 3, []
    buf[2048] ^= 1
    yield 'bad-journal-gate', buf, 4, [('F02', 4)]
    buf[1020] ^= 1
    yield 'bad-super-gate', buf, 1, [('F01', 1)]


def main():
    out = ROOT / 'build' / datetime.now(timezone.utc).strftime('fsck-e2e-check-%Y%m%dT%H%M%S%fZ')
    out.mkdir(parents=True)
    print('Logs:', out, flush=True)
    results, commands = [], []

    def save(name, value):
        (out / (name + '.json')).write_text(json.dumps(value, indent=2) + '\n')

    name = 'setup'
    try:
        paths = sorted(MAIN.parent.glob('*.py')) + [Path(__file__).resolve()]
        save('manifest', {'baseline': subprocess.check_output(['git','rev-parse','HEAD'], cwd=ROOT, text=True).strip(),
                          'source_sha256': {str(p.relative_to(ROOT)):sha(p.read_bytes()) for p in paths}})
        with tempfile.TemporaryDirectory(dir=out) as tmp:
            image = Path(tmp) / 'fixture.img'
            for name, buf, rc, expected in cases():
                image.write_bytes(buf)
                digest = sha(buf)
                report = out / (name + '.json')
                cmd = [sys.executable,'-B',str(MAIN),'--image',str(image),'--json',str(report)]
                commands.append(cmd)
                save('commands', commands)
                proc = subprocess.run(cmd, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
                (out / (name + '.log')).write_bytes(proc.stdout)
                if proc.returncode != rc:
                    raise ValueError((name, proc.returncode, proc.stdout))
                r = json.loads(report.read_text())
                if sha(image.read_bytes()) != digest or r['image_sha256'] != digest:
                    raise ValueError(name + ': input hash mismatch')
                got = [(e['code'],e.get('block')) for e in r['errors']]
                if got != expected or r['status'] != {0:'STRUCTURAL_OK',1:'INVALID',3:'RECOVERY_REQUIRED',4:'CORRUPT_JOURNAL'}[rc]:
                    raise ValueError((name, got, r['status']))
                if r['structural_ok'] is not (None if rc == 3 else rc == 0) or r['semantic_checked'] or r['semantic_ok'] is not None:
                    raise ValueError(name + ': wrong verdict')
                gated = name.endswith('-gate')
                keys = {'bitmap','inode_summary','ownership'}
                if (gated and keys.intersection(r)) or (not gated and not keys.issubset(r)):
                    raise ValueError(name + ': wrong scan order')
                state = {'bad-super-gate':None,'bad-journal-gate':'CORRUPT','pending-gate':'RECOVERY_REQUIRED'}.get(name,'EMPTY')
                if r.get('journal',{}).get('state') != state:
                    raise ValueError(name + ': journal state')
                if name == 'root' and (r['bitmap']['allocated_blocks'] != 61 or r['inode_summary']['directories'] != 1 or r['ownership']['leaked_blocks'] != []):
                    raise ValueError('wrong root accounting')
                if name == 'free-index-no-false-leak' and r['ownership']['leak_scan_complete']:
                    raise ValueError('leak scan should be incomplete')
                results.append({'case':name,'pass':True,'input_unchanged':True,'returncode':rc,'image_sha256':digest})
                save('results', results)
                print('PASS', name, flush=True)
        if len({x['case'] for x in results}) != 12:
            raise ValueError('unexpected count')
        save('summary', {'result':'PASS','cases':len(results),'scope':'A4-04C CLI only; no directory or semantic verdict'})
        print('A4-04C CLI regression: ALL PASS')
    except Exception as e:
        save('summary', {'result':'FAIL_OR_ENV_ERROR','case':name,'completed':len(results),'error':str(e)})
        raise


if __name__ == '__main__':
    main()
