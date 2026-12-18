"""A user-trap bridge tests; fixed B snapshot, no scheduler integration."""
from pathlib import Path
from datetime import datetime, timezone
import hashlib
import json
import subprocess

ROOT = Path(__file__).resolve().parents[1]
B_COMMIT = '3642dc6cd32e43999c8c04d54a0f2cf79e2ff142'
OUT = ROOT / 'build' / ('proc-user-check-' +
    datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ'))
OUT.mkdir(parents=True)
commands, results = [], []

def save(name, value):
    (OUT / name).write_text(json.dumps(value, indent=2) + '\n')

def sha(data):
    return hashlib.sha256(data).hexdigest()

def run(argv, log, timeout=60):
    commands.append(argv)
    save('commands.json', commands)
    r = subprocess.run(argv, cwd=ROOT, stdout=subprocess.PIPE,
                       stderr=subprocess.STDOUT, timeout=timeout)
    (OUT / log).write_bytes(r.stdout)
    if r.returncode:
        raise RuntimeError(log + ': command failed')
    return r.stdout

try:
    snap = OUT / 'b_snapshot'
    b_files = [
        'include/kernel/proc.h', 'include/kernel/sync.h',
        'include/kernel/syscall.h', 'kernel/proc_internal.h',
        'kernel/proc.c', 'kernel/sync.c', 'kernel/syscall.c',
    ]
    b_hashes = {}
    for name in b_files:
        data = subprocess.check_output(
            ['git', 'show', B_COMMIT + ':' + name], cwd=ROOT)
        target = snap / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
        b_hashes[name] = sha(data)

    for tool in ('riscv64-unknown-elf-gcc', 'qemu-system-riscv64'):
        run([tool, '--version'], tool + '-version.log', 15)

    common = [
        'arch/riscv/entry.S', 'arch/riscv/irq.c',
        'arch/riscv/trampoline.S', 'arch/riscv/trap_entry.S',
        'arch/riscv/trap.c', 'arch/riscv/tlb.c',
        'arch/riscv/timer.c', 'arch/riscv/proc_user_trap.c',
        'kernel/uart.c', 'kernel/panic.c',
        'mm/page.c', 'mm/pt.c', 'mm/aspace.c',
    ]
    user = [
        'mm/kvm.c', 'tests/proc_user_boot.c',
        'tests/proc_user_roundtrip.c', 'tests/proc_user_probe.S',
        'arch/riscv/user_trap_entry.S', 'arch/riscv/user_return.c',
    ]
    names = common + user + [
        'tests/proc_user_dispatch_test.c',
        'include/kernel/arch.h', 'include/kernel/mm.h',
        'include/kernel/asm_offsets.h', 'arch/riscv/kernel.ld',
        'tools/check_proc_user.py',
    ]
    save('source-manifest.json', {
        'baseline': subprocess.check_output(
            ['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip(),
        'git_status': subprocess.check_output(
            ['git', 'status', '--short'], cwd=ROOT, text=True),
        'b_commit': B_COMMIT, 'b_sha256': b_hashes,
        'a_sha256': {n: sha((ROOT / n).read_bytes()) for n in names},
    })

    cases = [
        ('c-dispatch', [], False,
         'User ecall C dispatch with real B: 3 cases OK', None),
        ('user-ecall', [], True,
         'Real U-mode ecall through A dispatch and B syscall: 3 cases OK', None),
        ('user-fault', ['-DTEST_PROC_USER_FAULT'], True,
         'TEST: real U-mode fault handed to B',
         'PANIC: proc_fault: user lifecycle unavailable in v0.1'),
        ('user-timer', ['-DTEST_PROC_USER_TIMER', '-DTEST_USER_TIMER'], True,
         'TEST: real U-mode timer handed to B',
         'PANIC: proc_tick: user execution unavailable in v0.1'),
    ]
    for name, defines, real_user, marker, expected_panic in cases:
        print('RUN', name, flush=True)
        elf = OUT / (name + '.elf')
        sources = common + (
            user if real_user else ['tests/proc_user_dispatch_test.c'])
        sources += [str(snap / n) for n in
                    ('kernel/proc.c', 'kernel/sync.c', 'kernel/syscall.c')]
        cmd = [
            'riscv64-unknown-elf-gcc', '-I' + str(snap / 'include'),
            '-Iinclude', '-march=rv64ima', '-mabi=lp64',
            '-mcmodel=medany', '-msmall-data-limit=0',
            '-std=c11', '-O2', '-g', '-ffreestanding', '-fno-builtin',
            '-fno-stack-protector', '-fno-pie', '-Wall', '-Wextra',
            '-Werror', '-nostdlib', '-nostartfiles', '-static', '-no-pie',
            '-Wl,--build-id=none', '-Wl,-T,arch/riscv/kernel.ld',
        ] + defines + sources + ['-o', str(elf)]
        run(cmd, name + '-build.log')
        undefined = run(['riscv64-unknown-elf-nm', '-u', str(elf)],
                        name + '-undefined.log', 15)
        if undefined.strip():
            raise RuntimeError(name + ': undefined symbols')

        cmd = ['qemu-system-riscv64', '-machine', 'virt',
               '-bios', 'default', '-m', '128M', '-smp', '1',
               '-nographic', '-kernel', str(elf)]
        commands.append(cmd)
        save('commands.json', commands)
        process = subprocess.Popen(
            cmd, cwd=ROOT, stdin=subprocess.DEVNULL,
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
        (OUT / (name + '-run.log')).write_bytes(data)
        text = data.decode(errors='replace')
        panics = [line.strip() for line in text.splitlines()
                  if 'PANIC:' in line]
        ok = (bounded and marker in text and 'TEST FAILED' not in text
              and 'KERNEL TRAP' not in text
              and panics == ([expected_panic] if expected_panic else []))
        if real_user:
            ok = ok and 'Sv39 kernel paging enabled: OK' in text
        results.append({
            'case': name, 'pass': ok,
            'expected_panic': expected_panic,
            'bounded_stop': bounded,
            'elf_sha256': sha(elf.read_bytes()),
            'qemu_returncode': process.returncode,
        })
        save('results.json', results)
        print('PASS' if ok else 'FAIL', name, flush=True)
        if not ok:
            raise RuntimeError(name + ': inspect run log')
    save('summary.json', {
        'result': 'PASS', 'cases': len(results),
        'scope': 'user-trap routing; test-owned aspace/stack; no scheduler',
    })
    print('User trap bridge regression: ALL PASS')
except Exception as error:
    save('summary.json', {'result': 'FAIL_OR_ENV_ERROR', 'error': str(error)})
    raise
finally:
    print('Logs:', OUT, flush=True)
