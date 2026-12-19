from pathlib import Path
import hashlib
import json
import shutil
import subprocess
import sys
import tempfile
import time

root = Path(sys.argv[1]).resolve()
run = Path(tempfile.mkdtemp(prefix='block-counter-', dir=root.parent))
results = []
print('Evidence directory:', run, flush=True)
subprocess.run(['git','-C',str(root),'diff','--check'],check=True)
for fault in ['none','timeout','bad-id']:
    out = run / fault
    out.mkdir()
    cmd = ['make','-B','MODE=block-write','RUNTIME_PROBE=1']
    if fault != 'none': cmd.append('RUNTIME_FAULT='+fault)
    with (out/'build.log').open('wb') as f:
        rc = subprocess.run(cmd,cwd=root,stdout=f,stderr=subprocess.STDOUT).returncode
    if rc:
        print((out/'build.log').read_text(errors='replace')[-6000:])
        raise SystemExit('Build failed: '+fault)
    kernel=out/'kernel.elf'
    shutil.copyfile(root/'build/block-write/kernel.elf',kernel)
    disk=out/'disposable.img'
    with disk.open('xb') as f: f.truncate(16*1024*1024)
    cmd=['qemu-system-riscv64','-machine','virt','-bios','default',
         '-m','128M','-smp','1','-display','none','-monitor','none',
         '-serial','stdio','-global','virtio-mmio.force-legacy=false',
         '-kernel',str(kernel),'-drive',f'file={disk},format=raw,if=none,id=d0',
         '-device','virtio-blk-device,drive=d0']
    (out/'command.json').write_text(json.dumps(cmd,indent=2)+'\n')
    with (out/'serial.log').open('wb') as f:
        proc=subprocess.Popen(cmd,stdout=f,stderr=subprocess.STDOUT)
        passed=False
        try:
            deadline=time.monotonic()+15
            while time.monotonic()<deadline:
                text=(out/'serial.log').read_text(errors='replace')
                if 'BLOCK_RUNTIME_PROBE: PASS' in text:
                    passed=True
                    break
                if 'PANIC' in text or 'KERNEL TRAP' in text or proc.poll() is not None:
                    break
                time.sleep(.05)
        finally:
            if proc.poll() is None:
                proc.terminate()
                try: proc.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    proc.kill(); proc.wait()
    if not passed:
        print((out/'serial.log').read_text(errors='replace'))
        raise SystemExit('Runtime probe failed: '+fault)
    if fault=='none':
        image=disk.read_bytes()
        expected=bytearray(len(image))
        expected[1024:1536]=bytes((i*7+11)&255 for i in range(512))
        expected[1536:2048]=expected[1024:1536]
        assert image==expected, 'whole disk mismatch'
    result=dict(case=fault,passed=True,kernel_sha256=hashlib.sha256(kernel.read_bytes()).hexdigest(),
                qemu_exit=proc.returncode,termination='harness after PASS',
                scope='single caller IRQ-enabled I/O; synthetic lock callbacks; not B mutex contention')
    (out/'result.json').write_text(json.dumps(result,indent=2)+'\n')
    results.append(result)
    print('PASS:',fault,flush=True)
# Ensure the unchanged boot/tracing configuration still builds.
with (run/'legacy-trace-build.log').open('wb') as f:
    subprocess.run(['make','-B','MODE=block-write-trace'],cwd=root,
                   stdout=f,stderr=subprocess.STDOUT,check=True)
(run/'summary.json').write_text(json.dumps(results,indent=2)+'\n')
print('ALL PASS; B sleeping mutex and concurrent process integration still pending')
print('Evidence directory:', run)
