"""Feed A's RX interrupt path. Only the final test ecall synthesizes EOF."""
import json
import socket
import subprocess as sp
import sys
import time
import tempfile
from pathlib import Path

out=Path(sys.argv[1])
with tempfile.TemporaryDirectory() as tmp, socket.socket(socket.AF_UNIX) as host,(out/'qmp.txt').open('xb') as log,(out/'serial.txt').open('xb') as serial:
    path=tmp+'/line'
    cmd=['qemu-system-riscv64','-machine','virt','-bios','default','-m','128M','-smp','1',
         '-display','none','-chardev',f'socket,id=line,path={path},server=on,wait=on','-serial','chardev:line',
         '-qmp','stdio','-kernel',str(out/'tree/build/phase3-verify/kernel.elf')]
    print(cmd,flush=True)
    with sp.Popen(cmd,stdin=sp.PIPE,stdout=log,stderr=None) as q:

        received=b''
        sent=0
        deadline=time.monotonic()+45
        try:
            while not Path(path).exists() and q.poll() is None and time.monotonic()<deadline:
                time.sleep(.01)
            host.connect(path)
            while b'B4 COMPLETE idle-resumed live=0 pages=baseline\r\n' not in received:
                host.settimeout(max(.01,deadline-time.monotonic()))
                data=host.recv(4096)
                if not data or time.monotonic()>deadline:
                    raise RuntimeError('missing terminal invariant')
                serial.write(data)
                serial.flush()
                received+=data
                if b'PANIC' in received or b' FAIL' in received:
                    raise RuntimeError('guest failure')
                if received.count(b'B4 UART next\r\n')>sent:
                    time.sleep(.05)
                    host.sendall(b'echo ox'+(b'\x7f' if sent%2 else b'\b')+b'k\r')
                    sent+=1
            assert sent==6 and b'B4 UART six reads resumed, zero drops' in received
            q.communicate(b'{"execute":"qmp_capabilities"}\n{"execute":"quit"}\n',timeout=4)
            assert q.returncode==0
        finally:
            if q.poll() is None:
                q.kill()
                q.wait()
            print('sent',sent,'QEMU exit',q.returncode)
messages=[json.loads(x) for x in (out/'qmp.txt').read_text().splitlines()]
assert sum('return' in x for x in messages)==2
assert any(x.get('data',{}).get('reason')=='host-qmp-quit' for x in messages)
sp.run([sys.executable,'tools/crash/runtime.py',out/'serial.txt'],check=True,timeout=5)
