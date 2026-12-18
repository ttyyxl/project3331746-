"""Stop a verification guest via QMP only after its terminal invariant."""
import argparse
import json
import subprocess as sp
import sys
import time
from pathlib import Path

p = argparse.ArgumentParser()
p.add_argument('--kernel', type=Path, required=True)
p.add_argument('--out', type=Path, required=True)
p.add_argument('--workload', action='store_true')
a = p.parse_args()
a.out.mkdir(parents=True)
serial = a.out/'serial.txt'
cmd = ['qemu-system-riscv64','-machine','virt','-bios','default','-m','128M','-smp','1',
       '-display','none','-serial','file:'+str(serial),'-qmp','stdio','-kernel',str(a.kernel)]
print(cmd,flush=True)
marker = 'B4 workload retired' if a.workload else 'B4 COMPLETE idle-resumed live=0 pages=baseline'
with (a.out/'qmp.txt').open('xb') as log:
    with sp.Popen(cmd,stdin=sp.PIPE,stdout=log,stderr=sp.STDOUT) as q:
        try:
            deadline = time.monotonic()+30
            while q.poll() is None and time.monotonic()<deadline:
                if serial.exists() and marker in serial.read_text(errors='replace').splitlines():
                    break
                time.sleep(.03)
            else:
                raise SystemExit('early exit or timeout')
            q.communicate(b'{"execute":"qmp_capabilities"}\n{"execute":"quit"}\n',timeout=4)
        finally:
            if q.poll() is None:
                q.kill()
                q.wait()
            print('QEMU exit',q.returncode)
messages = [json.loads(x) for x in (a.out/'qmp.txt').read_text().splitlines()]
if (q.returncode or sum('return' in x for x in messages)!=2 or
        not any(x.get('data',{}).get('reason')=='host-qmp-quit' for x in messages)):
    raise SystemExit('QMP failure')
text = serial.read_text()
if 'panic' in text.lower() or ' FAIL' in text or text.count(marker)!=1:
    raise SystemExit('guest failure')
if not a.workload:
    sp.run([sys.executable,str(Path(__file__).with_name('runtime.py')),serial],check=True,timeout=5)
