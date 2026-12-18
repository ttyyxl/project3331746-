"""Validate host trace IDs on fixed QEMU virt, bare and Sv39."""
from pathlib import Path
from datetime import datetime, timezone
import hashlib
import json
import subprocess
from check_write_trace import validate

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build' / ('trace-host-check-' +
    datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ'))
OUT.mkdir(parents=True)
commands, results = [], []

def sha(data):
    return hashlib.sha256(data).hexdigest()

def save(name, value):
    (OUT / name).write_text(json.dumps(value, indent=2) + '\n')

cases = [
    ('missing-run', None, b'boot', 'trace host identifier missing'),
    ('missing-boot', b'run', None, 'trace host identifier missing'),
    ('empty-run', b'', b'boot', 'trace host identifier size invalid'),
    ('empty-boot', b'run', b'', 'trace host identifier size invalid'),
    ('long-run', b'r' * 64, b'boot', 'trace host identifier size invalid'),
    ('long-boot', b'run', b'b' * 64, 'trace host identifier size invalid'),
    ('bad-run', b'bad/id', b'boot', 'trace host identifier character invalid'),
    ('nul-boot', b'run', b'boot\x00', 'trace host identifier character invalid'),
    ('minimum', b'r', b'b', None),
    ('maximum', b'r' * 63, b'b' * 63, None),
]
try:
    tracked = subprocess.check_output(
        ['git', 'ls-files', '--cached', '--others', '--exclude-standard', '-z'],
        cwd=ROOT).decode().split('\0')
    save('manifest.json', {
        'baseline': subprocess.check_output(
            ['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip(),
        'git_status': subprocess.check_output(
            ['git', 'status', '--short'], cwd=ROOT, text=True),
        'source_sha256': {n: sha((ROOT / n).read_bytes())
                          for n in sorted(set(tracked))
                          if n and (ROOT / n).is_file()},
    })
    for tool in ('riscv64-unknown-elf-gcc', 'qemu-system-riscv64'):
        r = subprocess.run([tool, '--version'], stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, timeout=15, check=True)
        (OUT / (tool + '-version.log')).write_bytes(r.stdout)

    for mode in ('block-write-trace', 'block-write-trace-paging'):
        cmd = ['make', '-B', 'MODE=' + mode, 'all']
        commands.append(cmd)
        save('commands.json', commands)
        r = subprocess.run(cmd, cwd=ROOT, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, timeout=60)
        (OUT / (mode + '-build.log')).write_bytes(r.stdout)
        if r.returncode:
            raise RuntimeError(mode + ': build failed')
        elf = ROOT / 'build' / mode / 'kernel.elf'
        cmd = ['riscv64-unknown-elf-nm', '-u', str(elf)]
        commands.append(cmd)
        r = subprocess.run(cmd, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, timeout=15)
        (OUT / (mode + '-undefined.log')).write_bytes(r.stdout)
        if r.returncode or r.stdout.strip():
            raise RuntimeError(mode + ': undefined symbols')

        for name, run_id, boot_id, error in cases:
            label = mode + '-' + name
            print('RUN', label, flush=True)
            folder = OUT / label
            folder.mkdir()
            image = folder / 'disk.img'
            with image.open('xb') as f:
                f.truncate(16 * 1024 * 1024)
            cmd = [
                'qemu-system-riscv64', '-machine', 'virt',
                '-global', 'virtio-mmio.force-legacy=false',
                '-bios', 'default', '-m', '128M', '-smp', '1', '-nographic',
                '-kernel', str(elf),
                '-drive', f'file={image},if=none,format=raw,id=testdisk,cache=writethrough',
                '-device', 'virtio-blk-device,drive=testdisk',
            ]
            config = {}
            for key, data in [('run_id', run_id), ('boot_id', boot_id)]:
                if data is not None:
                    path = folder / (key + '.bin')
                    path.write_bytes(data)
                    config[key] = {'hex': data.hex(), 'sha256': sha(data)}
                    cmd += ['-fw_cfg', f'name=opt/litheos/{key},file={path}']
                else:
                    config[key] = None
            (folder / 'config.json').write_text(json.dumps(config, indent=2))
            commands.append(cmd)
            save('commands.json', commands)
            process = subprocess.Popen(cmd, cwd=ROOT, stdin=subprocess.DEVNULL,
                                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            bounded = False
            try:
                try:
                    raw, _ = process.communicate(timeout=5)
                except subprocess.TimeoutExpired:
                    bounded = True
                    process.terminate()
                    raw, _ = process.communicate(timeout=5)
            finally:
                if process.poll() is None:
                    process.kill()
                    process.communicate()
            (folder / 'run.log').write_bytes(raw)
            text = raw.decode(errors='replace')
            panics = [line.strip() for line in text.splitlines() if 'PANIC:' in line]
            actual = image.read_bytes()
            expected = bytearray(16 * 1024 * 1024)
            report = None
            if error:
                ok = (panics == ['PANIC: ' + error]
                      and b'@@LITHE1 ' not in raw
                      and b'Storage profile:' not in raw)
            else:
                report = validate(raw)
                ok = (not panics and report['events'] == 15
                      and report['successful_writes'] == 12
                      and report['run_id'] == run_id.decode('ascii')
                      and report['boot_id'] == boot_id.decode('ascii')
                      and 'Public block write/readback: 12 writes OK' in text)
                for sector, iteration in ((2, 9), (17, 10), (32766, 11)):
                    expected[sector*512:(sector+1)*512] = bytes(
                        (iteration*29 + i*7 + 11) & 255 for i in range(512))
            ok = (ok and bounded and actual == expected
                  and 'KERNEL TRAP' not in text and 'TEST FAILED' not in text)
            if mode.endswith('-paging'):
                ok = ok and 'Sv39 kernel paging enabled: OK' in text
            results.append({
                'mode': mode, 'case': name, 'pass': ok,
                'expected_panic': error, 'trace_validation': report,
                'image_matches': actual == expected,
                'image_sha256': sha(actual), 'elf_sha256': sha(elf.read_bytes()),
                'bounded_stop': bounded, 'qemu_returncode': process.returncode,
            })
            save('results.json', results)
            print('PASS' if ok else 'FAIL', label, flush=True)
            if not ok:
                raise RuntimeError(label + ': inspect run.log')
    save('summary.json', {'result': 'PASS', 'cases': len(results)})
    print('Host trace configuration regression: ALL PASS')
except Exception as error:
    save('summary.json', {'result': 'FAIL_OR_ENV_ERROR', 'error': str(error)})
    raise
finally:
    print('Logs:', OUT, flush=True)
