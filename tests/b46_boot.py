"""Fourth-stage AB only. A parked guest must reach the expected terminal line."""
import json
from pathlib import Path
import subprocess
import sys
import time

mode, kernel, folder = sys.argv[1:]
marker = {
    'normal':'P3-03-B07: meminfo syscall PASS',
    'phase3':'Phase3: INIT retired',
    'blocked':'B46 launch refused -38',
    'exec':'H2: exec probe PASS',
    'missing':'PANIC: missing workload configuration',
}[mode]
out = Path(folder)
out.mkdir()
serial = out/'serial.txt'
cmd = ['qemu-system-riscv64','-machine','virt','-m','128M','-smp','1','-bios','default',
       '-display','none','-serial',f'file:{serial}','-qmp','stdio','-kernel',kernel]
print(cmd,flush=True)
with (out/'qmp.txt').open('xb') as log, subprocess.Popen(cmd,stdin=subprocess.PIPE,stdout=log) as q:
    try:
        limit = time.monotonic()+30
        while q.poll() is None and time.monotonic()<limit:
            lines = serial.read_text(errors='replace').splitlines() if serial.exists() else []
            if marker in lines or (mode!='missing' and any('PANIC:' in s or ' FAIL' in s for s in lines)):
                break
            time.sleep(.04)
        else:
            raise SystemExit('early exit or timeout')
        q.communicate(b'{"execute":"qmp_capabilities"}\n{"execute":"quit"}\n',timeout=4)
    finally:
        if q.poll() is None:
            q.kill()
            q.wait()
        print('QEMU exit',q.returncode)
messages = [json.loads(x) for x in (out/'qmp.txt').read_text().splitlines()]
assert q.returncode==0 and sum('return' in m for m in messages)==2
assert any(m.get('data',{}).get('reason')=='host-qmp-quit' for m in messages)
text = serial.read_text()
assert text.splitlines().count(marker)==1 and ' FAIL' not in text
assert text.count('PANIC:')==int(mode=='missing')
if mode=='missing':
    assert not any(s in text for s in ('ELF published','starting scheduler','OP_BEGIN','TRACE_END'))
if mode=='phase3':
    assert 'P3-03-B09: process snapshot accounting PASS' in text
if mode=='blocked':
    assert not any(s in text for s in ('ELF published','OP_BEGIN','TRACE_END'))
if mode=='exec':
    assert text.count('B46 exec snapshot checked')==4
print(mode,marker)
