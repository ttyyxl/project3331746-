from pathlib import Path
from datetime import datetime, timezone
import hashlib
import json
import subprocess

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build' / ('kernel-irq-check-' + datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ'))
OUT.mkdir(parents=True)
commands = []
results = []

def save(name, value):
    (OUT / name).write_text(json.dumps(value, indent=2) + '\n')

def sha(data):
    return hashlib.sha256(data).hexdigest()

try:
    names = subprocess.check_output(['git', 'ls-files', '--cached', '--others', '--exclude-standard', '-z'], cwd=ROOT).decode().split('\0')
    save('manifest.json', {
        'git_commit': subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=ROOT).decode().strip(),
        'git_status': subprocess.check_output(['git', 'status', '--porcelain'], cwd=ROOT).decode(),
        'scope': 'single-hart kernel timer return; bare and Sv39; 29 GPRs plus SP; fatal illegal instruction with old and new vectors',
        'source_sha256': {n: sha((ROOT / n).read_bytes()) for n in sorted(set(names)) if n and (ROOT / n).is_file()},
    })
    for tool in ('riscv64-unknown-elf-gcc', 'qemu-system-riscv64'):
        r = subprocess.run([tool, '--version'], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=True, timeout=15)
        (OUT / (tool + '-version.log')).write_bytes(r.stdout)

    for mode in ('kernel-irq-return', 'kernel-irq-return-paging', 'trap', 'kernel-irq-fault'):
        print('RUN', mode, flush=True)
        cmd = ['make', '-B', 'MODE=' + mode, 'all']
        commands.append(cmd)
        save('commands.json', commands)
        r = subprocess.run(cmd, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
        (OUT / (mode + '-build.log')).write_bytes(r.stdout)
        if r.returncode:
            raise RuntimeError(mode + ': build failed')
        elf = ROOT / 'build' / mode / 'kernel.elf'
        cmd = ['qemu-system-riscv64', '-machine', 'virt', '-bios', 'default', '-m', '128M', '-smp', '1', '-nographic', '-kernel', str(elf)]
        commands.append(cmd)
        save('commands.json', commands)
        process = subprocess.Popen(cmd, cwd=ROOT, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        bounded = False
        try:
            try:
                output, _ = process.communicate(timeout=5)
            except subprocess.TimeoutExpired:
                bounded = True
                process.terminate()
                output, _ = process.communicate(timeout=5)
        finally:
            if process.poll() is None:
                process.kill()
                output, _ = process.communicate()
        (OUT / (mode + '-run.log')).write_bytes(output)
        text = output.decode(errors='replace')
        fatal = mode in ('trap', 'kernel-irq-fault')
        if fatal:
            required = ['TEST: triggering illegal instruction', 'KERNEL TRAP', 'scause:  0x0000000000000002', 'fatal kernel trap']
            forbidden = ['TEST FAILED', 'Early platform interfaces: OK']
        else:
            required = ['Kernel timer interrupt return: 3 events OK', 'Kernel IRQ registers: 29 GPRs and SP OK', 'Early platform interfaces: OK']
            forbidden = ['KERNEL TRAP', 'TEST FAILED', 'panic']
            if mode.endswith('-paging'):
                required += ['Sv39 kernel paging enabled: OK']
        missing = [x for x in required if x not in text]
        unexpected = [x for x in forbidden if x in text]
        ok = bounded and not missing and not unexpected
        results.append({'mode': mode, 'pass': ok, 'missing': missing, 'unexpected': unexpected, 'bounded_stop': bounded, 'qemu_returncode': process.returncode, 'elf_sha256': sha(elf.read_bytes())})
        save('results.json', results)
        print('PASS' if ok else 'FAIL', mode, flush=True)
        if not ok:
            raise RuntimeError(mode + ': inspect run log')
    save('summary.json', {'result': 'PASS', 'cases': len(results)})
    print('Kernel IRQ return and fatal trap regression: ALL PASS')
except Exception as error:
    save('summary.json', {'result': 'FAIL_OR_ENV_ERROR', 'error': str(error)})
    raise
finally:
    print('Logs:', OUT, flush=True)
