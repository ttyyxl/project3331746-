"""Fixed-version B scheduler with current A sources; no branch merge."""
from pathlib import Path
from datetime import datetime, timezone
import hashlib
import json
import subprocess

ROOT = Path(__file__).resolve().parents[1]
COMMIT = '555cd59923df4327c7aa04f5a1f78413ecf663f0'
OUT = ROOT / 'build' / ('ab-coop-check-' +
    datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ'))
OUT.mkdir(parents=True)
commands, results = [], []

def save(name, value):
    (OUT / name).write_text(json.dumps(value, indent=2) + '\n')

def sha(data):
    return hashlib.sha256(data).hexdigest()

def run(cmd, log):
    commands.append(cmd)
    save('commands.json', commands)
    r = subprocess.run(cmd, cwd=ROOT, stdout=subprocess.PIPE,
                       stderr=subprocess.STDOUT, timeout=60)
    (OUT / log).write_bytes(r.stdout)
    if r.returncode:
        raise RuntimeError(log + ': command failed')
    return r.stdout

try:
    snap = OUT / 'b_snapshot'
    names = [
        'include/kernel/proc.h', 'include/kernel/sync.h',
        'include/kernel/runqueue.h', 'include/uapi/abi.h',
        'include/uapi/errno.h', 'kernel/proc.c',
        'kernel/proc_internal.h', 'kernel/runqueue.c', 'kernel/sync.c',
    ]
    b_hashes = {}
    for name in names:
        data = subprocess.check_output(
            ['git', 'show', COMMIT + ':' + name], cwd=ROOT)
        target = snap / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
        b_hashes[name] = sha(data)

    sources = [
        'arch/riscv/entry.S', 'arch/riscv/irq.c',
        'arch/riscv/trampoline.S', 'arch/riscv/context_switch.S',
        'arch/riscv/trap_entry.S', 'arch/riscv/trap.c',
        'kernel/uart.c', 'kernel/panic.c',
        'mm/page.c', 'mm/pt.c', 'mm/aspace.c',
        'tests/ab_coop_scheduler.c',
    ]
    dependencies = sources + [
        'mm/kvm.c', 'arch/riscv/tlb.c', 'arch/riscv/kernel.ld',
        'include/kernel/arch.h', 'include/kernel/mm.h',
        'include/kernel/asm_offsets.h', 'mm/pt.h',
        'mm/aspace_internal.h', 'tools/check_ab_coop.py',
    ]
    save('manifest.json', {
        'a_baseline': subprocess.check_output(
            ['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip(),
        'git_status': subprocess.check_output(
            ['git', 'status', '--short'], cwd=ROOT, text=True),
        'b_commit': COMMIT, 'b_sha256': b_hashes,
        'a_sha256': {n: sha((ROOT / n).read_bytes()) for n in dependencies},
        'scope': 'single-hart cooperative kernel execution; no user mode, preemption or reaping',
    })
    for tool in ('riscv64-unknown-elf-gcc', 'qemu-system-riscv64'):
        run([tool, '--version'], tool + '-version.log')

    for mode in ('bare', 'paging'):
        print('RUN', mode, flush=True)
        elf = OUT / (mode + '.elf')
        cmd = [
            'riscv64-unknown-elf-gcc', '-I' + str(snap / 'include'),
            '-I' + str(snap / 'kernel'), '-Iinclude',
            '-march=rv64ima', '-mabi=lp64', '-mcmodel=medany',
            '-msmall-data-limit=0', '-std=c11', '-O2', '-g',
            '-ffreestanding', '-fno-builtin', '-fno-stack-protector',
            '-fno-pie', '-Wall', '-Wextra', '-Werror',
            '-nostdlib', '-nostartfiles', '-static', '-no-pie',
            '-Wl,--build-id=none', '-Wl,-T,arch/riscv/kernel.ld',
        ] + sources + [str(snap / n) for n in
                      ('kernel/proc.c', 'kernel/sync.c', 'kernel/runqueue.c')]
        if mode == 'paging':
            cmd += ['-DTEST_AB_COOP_PAGING', 'mm/kvm.c', 'arch/riscv/tlb.c']
        cmd += ['-o', str(elf)]
        run(cmd, mode + '-build.log')
        undefined = run(['riscv64-unknown-elf-nm', '-u', str(elf)],
                        mode + '-undefined.log')
        if undefined.strip():
            raise RuntimeError(mode + ': undefined symbols')
        cmd = ['qemu-system-riscv64', '-machine', 'virt', '-bios', 'default',
               '-m', '128M', '-smp', '1', '-nographic', '-kernel', str(elf)]
        commands.append(cmd)
        save('commands.json', commands)
        process = subprocess.Popen(cmd, cwd=ROOT, stdin=subprocess.DEVNULL,
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        bounded = False
        try:
            try:
                data, _ = process.communicate(timeout=5)
            except subprocess.TimeoutExpired:
                bounded = True
                process.terminate()
                data, _ = process.communicate(timeout=5)
        finally:
            if process.poll() is None:
                process.kill()
                process.communicate()
        (OUT / (mode + '-run.log')).write_bytes(data)
        ok = (bounded and
              b'A3/B cooperative scheduler: 3 processes, 48 turns OK' in data
              and b'PANIC:' not in data and b'KERNEL TRAP' not in data)
        if mode == 'paging':
            ok = ok and b'Sv39 kernel paging enabled: OK' in data
        results.append({'mode': mode, 'pass': ok,
                        'elf_sha256': sha(elf.read_bytes()),
                        'bounded_stop': bounded,
                        'qemu_returncode': process.returncode})
        save('results.json', results)
        print('PASS' if ok else 'FAIL', mode, flush=True)
        if not ok:
            raise RuntimeError(mode + ': inspect run log')
    save('summary.json', {'result': 'PASS', 'cases': len(results)})
    print('A3/B cooperative scheduler regression: ALL PASS')
except Exception as error:
    save('summary.json', {'result': 'FAIL_OR_ENV_ERROR', 'error': str(error)})
    raise
finally:
    print('Logs:', OUT, flush=True)
