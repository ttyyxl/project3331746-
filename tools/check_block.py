from check_write_trace import validate as validate_write_trace
from pathlib import Path
from datetime import datetime, timezone
import hashlib
import json
import subprocess

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build' / ('block-check-' + datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ'))
OUT.mkdir(parents=True)

def sha(data):
    return hashlib.sha256(data).hexdigest()

def save(name, value):
    (OUT / name).write_text(json.dumps(value, indent=2) + '\n')

commands = []
results = []
manifest = {
    'git_commit': subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=ROOT).decode().strip(),
    'git_status': subprocess.check_output(['git', 'status', '--porcelain'], cwd=ROOT).decode(),
    'profile': 'model-ordered-512',
    'scope': 'startup polling, bare and kernel paging; injected completion-observation timeout; no power-loss validation',
    'source_sha256': {},
}
# Record tracked files and untracked files that are not ignored.
names = subprocess.check_output(
    ['git', 'ls-files', '--cached', '--others', '--exclude-standard', '-z'], cwd=ROOT
).decode().split('\0')
for name in sorted(set(names)):
    if name and (ROOT / name).is_file():
        manifest['source_sha256'][name] = sha((ROOT / name).read_bytes())
save('manifest.json', manifest)

base = bytearray(16 * 1024 * 1024)
for sector in (0, 1, 32767):
    base[sector * 512:(sector + 1) * 512] = bytes(
        (sector + i * 17 + 3) & 255 for i in range(512))

cases = [
    ('block-read', [
        'Public block read-only write rejection: OK',
        'Public block initialization and caps: OK',
        'Public block invalid arguments: OK',
        'Public block read and ring wrap: 12 requests OK',
    ]),
    ('block-write', ['Public block write/readback: 12 writes OK']),
]

cases += [
    ('block-read-paging', cases[0][1]),
    ('block-write-paging', cases[1][1]),
]

cases += [
    ('block-timeout', ['Block timeout and fail-closed selftest: OK']),
    ('block-timeout-paging', ['Block timeout and fail-closed selftest: OK']),
]

cases += [
    ('block-bad-id', ['Block bad ID and fail-closed selftest: OK']),
    ('block-bad-id-paging', ['Block bad ID and fail-closed selftest: OK']),
]

cases += [
    ('block-read-irq-paging', cases[0][1]),
    ('block-write-irq-paging', cases[1][1]),
]

cases += [
    ('block-write-trace', cases[1][1]),
    ('block-write-trace-paging', cases[1][1]),
]

try:
    for tool in ('riscv64-unknown-elf-gcc', 'qemu-system-riscv64'):
        version = subprocess.run([tool, '--version'], stdout=subprocess.PIPE,
                                 stderr=subprocess.STDOUT, check=True, timeout=15)
        (OUT / (tool + '-version.log')).write_bytes(version.stdout)

    for mode, markers in cases:
        print('RUN', mode, flush=True)
        build_cmd = ['make', '-B', 'MODE=' + mode, 'all']
        commands.append(build_cmd)
        save('commands.json', commands)
        build = subprocess.run(build_cmd, cwd=ROOT, stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, timeout=60)
        (OUT / (mode + '-build.log')).write_bytes(build.stdout)
        if build.returncode:
            raise RuntimeError(mode + ': build failed')

        image = OUT / (mode + '.img')
        with image.open('xb') as f:
            f.write(base)
        elf = ROOT / 'build' / mode / 'kernel.elf'
        elf_hash = sha(elf.read_bytes())
        drive = f'file={image},if=none,format=raw,id=testdisk,cache=writethrough'
        if mode.startswith(('block-read', 'block-timeout', 'block-bad-id')):
            drive += ',readonly=on'
        command = [
            'qemu-system-riscv64', '-machine', 'virt',
            '-global', 'virtio-mmio.force-legacy=false',
            '-bios', 'default', '-m', '128M', '-smp', '1', '-nographic',
            '-kernel', str(elf), '-drive', drive,
            '-device', 'virtio-blk-device,drive=testdisk',
        ]
        host_trace_ids = None
        if mode.startswith('block-write-trace'):
            host_trace_ids = {'run_id': OUT.name, 'boot_id': mode}
            config_files = {}
            for key, value in host_trace_ids.items():
                path = OUT / (mode + '-' + key + '.txt')
                data = value.encode('ascii')
                with path.open('xb') as f:
                    f.write(data)
                command += ['-fw_cfg', f'name=opt/litheos/{key},file={path}']
                config_files[key] = {'value': value, 'sha256': sha(data)}
            save(mode + '-host-config.json', config_files)
        commands.append(command)
        save('commands.json', commands)
        process = subprocess.Popen(command, cwd=ROOT, stdin=subprocess.DEVNULL,
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        bounded = False
        try:
            try:
                output, _ = process.communicate(timeout=15)
            except subprocess.TimeoutExpired:
                bounded = True
                process.terminate()
                output, _ = process.communicate(timeout=5)
        finally:
            if process.poll() is None:
                process.kill()
                output, _ = process.communicate()
        # communicate has waited for QEMU exit; only now open its image.
        (OUT / (mode + '-run.log')).write_bytes(output)
        text = output.decode(errors='replace')
        required = markers + [
            'Storage profile: model-ordered-512',
            'MODEL_FENCE: model-ordered-512',
            'Block flush rejection and model fence: OK',
            'Early platform interfaces: OK',
        ]
        if mode.startswith(('block-timeout', 'block-bad-id')):
            required = markers + [
                'Storage profile: model-ordered-512',
                'Early platform interfaces: OK',
            ]
        if mode.endswith('-paging'):
            required += [
                'Sv39 kernel paging enabled: OK',
                'Paged virtio MMIO access and permissions: OK',
                'Kernel DMA address checks: OK',
            ]
        missing = [marker for marker in required if marker not in text]
        if '-irq-' in mode:
            expected_irqs = 12 if mode.startswith('block-read') else 24
            observed_irqs = text.splitlines().count('Virtio completion IRQ verified: OK')
            if observed_irqs != expected_irqs:
                missing.append(f'completion IRQ count: expected {expected_irqs}, got {observed_irqs}')
        trace_report = None
        if mode.startswith('block-write-trace'):
            trace_report = validate_write_trace(output)
            if any(trace_report[key] != value
                   for key, value in host_trace_ids.items()):
                raise RuntimeError(mode + ': host identifier mismatch')
            if (trace_report['successful_writes'] != 12 or
                    trace_report['events'] != 15 or
                    trace_report['fences'] != 1):
                raise RuntimeError(mode + ': unexpected trace counts')
            # Independently check every write snapshot, including overwritten data.
            import base64
            records = [
                json.loads(line[len(b'@@LITHE1 '):])
                for line in output.splitlines()
                if line.startswith(b'@@LITHE1 ')
            ]
            writes = [r for r in records if r['event'] == 'WRITE_OK']
            for iteration, record in enumerate(writes):
                sector = (2, 17, 32766)[iteration % 3]
                expected_data = bytes(
                    (iteration * 29 + i * 7 + 11) & 255
                    for i in range(512))
                if (record['block'] != sector or
                        base64.b64decode(record['data_b64'], validate=True)
                        != expected_data):
                    raise RuntimeError(mode + ': write snapshot mismatch')
        actual = image.read_bytes()
        expected = bytearray(base)
        if mode.startswith('block-write'):
            for sector, iteration in ((2, 9), (17, 10), (32766, 11)):
                expected[sector * 512:(sector + 1) * 512] = bytes(
                    (iteration * 29 + i * 7 + 11) & 255 for i in range(512))
        changed = [s for s in range(32768)
                   if actual[s*512:(s+1)*512] != base[s*512:(s+1)*512]]
        ok = (bounded and not missing and 'PANIC:' not in text
              and 'TEST FAILED' not in text and actual == expected)
        results.append({
            'mode': mode, 'pass': ok, 'missing': missing,
            'trace_validation': trace_report,
            'bounded_stop': bounded, 'qemu_returncode': process.returncode,
            'elf_sha256': elf_hash, 'base_sha256': sha(base),
            'image_sha256': sha(actual), 'full_image_matches': actual == expected,
            'changed_sectors': changed,
        })
        save('results.json', results)
        print('PASS' if ok else 'FAIL', mode, flush=True)
        if not ok:
            raise RuntimeError(mode + ': inspect run log and results.json')
    save('summary.json', {'result': 'PASS', 'cases': len(results)})
    print('Block regression and host image verification: ALL PASS')
except Exception as error:
    save('summary.json', {'result': 'FAIL_OR_ENV_ERROR', 'error': str(error)})
    raise
finally:
    print('Logs:', OUT, flush=True)
