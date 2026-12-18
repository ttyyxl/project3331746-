"""Isolated real-B scheduler/mutex probe for A's uncommitted runtime adapter."""
from pathlib import Path
import base64
import hashlib
import json
import shutil
import subprocess
import sys
import tempfile
import time
import zlib

B_REV = '920cc834648ff9974a33814f50551d8a770d53af'
A_REV = '79e07d89f9e3cbd5a7bcf2c3cf8e703ab3d415ec'
HARNESS = 'LyogVGVzdCBvbmx5OiBwaW5uZWQgQiBzY2hlZHVsZXIvbXV0ZXg7IG5vIHByb2R1Y3Rpb24gQiBzb3VyY2UgbW9kaWZpY2F0aW9ucy4gKi8NCiNpbmNsdWRlIDxrZXJuZWwvYXJjaC5oPg0KI2luY2x1ZGUgPGtlcm5lbC9ibG9jay5oPg0KI2luY2x1ZGUgPGtlcm5lbC9tbS5oPg0KI2luY2x1ZGUgPGtlcm5lbC9wYW5pYy5oPg0KI2luY2x1ZGUgPGtlcm5lbC9wcm9jLmg+DQojaW5jbHVkZSA8a2VybmVsL3N5bmMuaD4NCiNpbmNsdWRlIDxrZXJuZWwvdHJhY2UuaD4NCiNpbmNsdWRlIDxrZXJuZWwvdWFydC5oPg0KI2luY2x1ZGUgPHVhcGkvZXJybm8uaD4NCiNpbmNsdWRlICJwcm9jX2ludGVybmFsLmgiDQoNCnN0YXRpYyBzdHJ1Y3QgbXV0ZXggaW9fbXV0ZXg7DQpzdGF0aWMgc3RydWN0IHByb2MgKndvcmtlcnNbMl07DQpzdGF0aWMgdW5zaWduZWQgZG9uZSwgbG9ja3MsIHVubG9ja3MsIHNsZXB0X29ic2VydmVkLCBpcnFfZXZlbnRzLCBpbl9pcnE7DQpzdGF0aWMgdWludDY0X3QgbW9uaXRvcl9iYXNlbGluZTsNCnN0YXRpYyB1aW50OF90IHNvdXJjZVsyXVs1MTJdLCByZXN1bHRbMl1bNTEyXTsNCnN0YXRpYyBpbnQgYWxsb3dfaW8odm9pZCkNCnsNCiAgICBpZiAoaW5faXJxKSByZXR1cm4gMDsNCiAgICBzdHJ1Y3QgcHJvYyAqcCA9IHByb2NfY3VycmVudCgpOw0KICAgIGlmICghcCB8fCBwcm9jX3BpZChwKSA8PSAwIHx8IGlvX211dGV4LmxvY2tlZCA9PSBwcm9jX3BpZChwKSkgcmV0dXJuIDA7DQogICAgc3Bpbl9hc3NlcnRfc2NoZWR1bGFibGUoKTsNCiAgICByZXR1cm4gMTsNCn0NCnN0YXRpYyBpbnQgYWNxdWlyZSh2b2lkKQ0Kew0KICAgIG11dGV4X2xvY2soJmlvX211dGV4KTsNCiAgICArK2xvY2tzOw0KICAgIHJldHVybiAwOw0KfQ0Kc3RhdGljIHZvaWQgcmVsZWFzZSh2b2lkKQ0Kew0KICAgICsrdW5sb2NrczsNCiAgICBtdXRleF91bmxvY2soJmlvX211dGV4KTsNCn0NCl9Ob3JldHVybiB2b2lkIGFyY2hfa2VybmVsX2ZhdWx0KHVpbnQ2NF90LCB1aW50NjRfdCwgdWludDY0X3QsIHVpbnQ2NF90KTsNCnZvaWQgYXJjaF9rZXJuZWxfaXJxX2Rpc3BhdGNoKHVpbnQ2NF90IGNhdXNlLCB1aW50NjRfdCBlcGMsDQogICAgICAgICAgICAgICAgICAgICAgICAgICAgICB1aW50NjRfdCB0dmFsLCB1aW50NjRfdCBzdGF0dXMpDQp7DQogICAgaWYgKGNhdXNlICE9ICgoMVVMIDw8IDYzKSB8IDUpIHx8ICEoc3RhdHVzICYgKDFVTCA8PCA4KSkpDQogICAgICAgIGFyY2hfa2VybmVsX2ZhdWx0KGNhdXNlLCBlcGMsIHR2YWwsIHN0YXR1cyk7DQogICAgaW5faXJxID0gMTsNCiAgICBhcmNoX3RpbWVyX3JlYXJtKCk7DQogICAgcHJvY190aWNrKGZhbHNlKTsNCiAgICBpZiAoc3RvcmFnZV9mZW5jZSgpICE9IC1FUEVSTSkgcGFuaWMoIkIgcnVudGltZSBJUlEgY2FsbCBhY2NlcHRlZCIpOw0KICAgICsraXJxX2V2ZW50czsNCiAgICBpbl9pcnEgPSAwOw0KfQ0KLyogRm9yY2UgYSByZWFsIHNjaGVkdWxpbmcgYm91bmRhcnkgQUZURVIgcHVibGlzaGluZyB0aGUgRE1BIHJlcXVlc3QuDQogKiBUaGUgbmV4dCB3b3JrZXIgZW50ZXJzIEIgbXV0ZXhfbG9jayBhbmQgbXVzdCBzbGVlcCB3aXRob3V0IHRvdWNoaW5nIERNQS4NCiAqIFRoaXMgaG9vayBleGlzdHMgb25seSBpbiB0aGlzIHByb2JlOyBwcm9kdWN0aW9uIHBvbGxpbmcgbmV2ZXIgeWllbGRzIGhlcmUuICovDQp2b2lkIGJsb2NrX3J1bnRpbWVfcG9sbF9ob29rKHZvaWQpDQp7DQogICAgc3RydWN0IHByb2MgKm93bmVyID0gcHJvY19jdXJyZW50KCk7DQogICAgdWludDY0X3QgaXJxID0gYXJjaF9pcnFfc2F2ZSgpOw0KICAgIGlmIChpcnEgIT0gQVJDSF9TU1RBVFVTX1NJRSB8fCBpb19tdXRleC5sb2NrZWQgIT0gcHJvY19waWQob3duZXIpKQ0KICAgICAgICBwYW5pYygiQiBydW50aW1lIGxvc3QgSVJRIHN0YXRlIG9yIG11dGV4IG93bmVyIik7DQogICAgaWYgKGJsb2NrX3JlYWQoMiwgcmVzdWx0WzBdKSAhPSAtRVBFUk0pDQogICAgICAgIHBhbmljKCJCIHJ1bnRpbWUgcmVjdXJzaXZlIHJlcXVlc3QgYWNjZXB0ZWQiKTsNCiAgICBwcm9jX3lpZWxkKCk7DQogICAgaWYgKHByb2NfY3VycmVudCgpICE9IG93bmVyIHx8IGlvX211dGV4LmxvY2tlZCAhPSBwcm9jX3BpZChvd25lcikpDQogICAgICAgIHBhbmljKCJCIHJ1bnRpbWUgb3duZXIgY2hhbmdlZCBhY3Jvc3MgeWllbGQiKTsNCiAgICBmb3IgKHVuc2lnbmVkIGkgPSAwOyBpIDwgMjsgKytpKQ0KICAgICAgICBpZiAod29ya2Vyc1tpXSAhPSBvd25lciAmJiB3b3JrZXJzW2ldLT5zdGF0ZSA9PSBTTEVFUElORykNCiAgICAgICAgICAgICsrc2xlcHRfb2JzZXJ2ZWQ7DQogICAgYXJjaF9pcnFfcmVzdG9yZShpcnEpOw0KICAgIHVuc2lnbmVkIGJlZm9yZSA9IGlycV9ldmVudHM7DQogICAgdWludDY0X3Qgc3RhcnQgPSBhcmNoX3RpbWVfcmVhZCgpOw0KICAgIHdoaWxlIChpcnFfZXZlbnRzID09IGJlZm9yZSkNCiAgICAgICAgaWYgKGFyY2hfdGltZV9yZWFkKCkgLSBzdGFydCA+IDEwMDAwMDAwVUwpDQogICAgICAgICAgICBwYW5pYygiQiBydW50aW1lIElSUSBwcm9ncmVzcyBzdGFsbGVkIik7DQp9DQpzdGF0aWMgX05vcmV0dXJuIHZvaWQgd29ya2VyKHN0cnVjdCBwcm9jICpwKQ0Kew0KICAgIHVuc2lnbmVkIGlkID0gcCA9PSB3b3JrZXJzWzBdID8gMCA6IDE7DQogICAgaWYgKHAgIT0gd29ya2Vyc1tpZF0pIHBhbmljKCJ1bmtub3duIHJ1bnRpbWUgd29ya2VyIik7DQogICAgYXJjaF9pcnFfcmVzdG9yZShBUkNIX1NTVEFUVVNfU0lFKTsNCiAgICBmb3IgKHVuc2lnbmVkIGl0ZXJhdGlvbiA9IDA7IGl0ZXJhdGlvbiA8IDQ7ICsraXRlcmF0aW9uKSB7DQogICAgICAgIGZvciAodW5zaWduZWQgaSA9IDA7IGkgPCA1MTI7ICsraSkNCiAgICAgICAgICAgIHNvdXJjZVtpZF1baV0gPSAodWludDhfdCkoaWQgKiA2NyArIGl0ZXJhdGlvbiAqIDI5ICsgaSAqIDcgKyAxMSk7DQogICAgICAgIGludCByYyA9IGJsb2NrX3dyaXRlX2N0eCgyICsgaWQsIHNvdXJjZVtpZF0sIFRSQUNFX1BIQVNFX0RJUkVDVF9IT01FLCAwKTsNCiNpZiBkZWZpbmVkKFRFU1RfQkxPQ0tfVElNRU9VVCkgfHwgZGVmaW5lZChURVNUX0JMT0NLX0JBRF9JRCkNCiNpZmRlZiBURVNUX0JMT0NLX1RJTUVPVVQNCiAgICAgICAgaWYgKHJjICE9IC1FVElNRURPVVQgJiYgcmMgIT0gLUVJTykgcGFuaWMoIkIgdGltZW91dCBzdGF0dXMiKTsNCiNlbHNlDQogICAgICAgIGlmIChyYyAhPSAtRUlPKSBwYW5pYygiQiBiYWQgSUQgc3RhdHVzIik7DQojZW5kaWYNCiAgICAgICAgaWYgKGJsb2NrX3JlYWQoMiArIGlkLCByZXN1bHRbaWRdKSAhPSAtRUlPIHx8IHN0b3JhZ2VfZmVuY2UoKSAhPSAtRUlPKQ0KICAgICAgICAgICAgcGFuaWMoIkIgcnVudGltZSBmYWlsdXJlIG5vdCBjbG9zZWQiKTsNCiAgICAgICAgYnJlYWs7DQojZWxzZQ0KICAgICAgICBpZiAocmMgfHwgYmxvY2tfcmVhZCgyICsgaWQsIHJlc3VsdFtpZF0pIHx8IHN0b3JhZ2VfZmVuY2UoKSkNCiAgICAgICAgICAgIHBhbmljKCJCIHJ1bnRpbWUgcmVhZC93cml0ZS9mZW5jZSIpOw0KICAgICAgICBmb3IgKHVuc2lnbmVkIGkgPSAwOyBpIDwgNTEyOyArK2kpDQogICAgICAgICAgICBpZiAocmVzdWx0W2lkXVtpXSAhPSBzb3VyY2VbaWRdW2ldKSBwYW5pYygiQiBydW50aW1lIHJlYWRiYWNrIik7DQogICAgICAgIHByb2NfeWllbGQoKTsNCiNlbmRpZg0KICAgIH0NCiAgICBpZiAoYXJjaF9pcnFfc2F2ZSgpICE9IEFSQ0hfU1NUQVRVU19TSUUpDQogICAgICAgIHBhbmljKCJCIHJ1bnRpbWUgY2FsbGVyIElSUSBzdGF0ZSBjaGFuZ2VkIik7DQogICAgKytkb25lOw0KICAgIHByb2NfZXhpdCgwKTsNCn0NCnN0YXRpYyBfTm9yZXR1cm4gdm9pZCBtb25pdG9yKHN0cnVjdCBwcm9jICpwKQ0Kew0KICAgICh2b2lkKXA7DQogICAgd2hpbGUgKGRvbmUgIT0gMikgew0KICAgICAgICBpZiAocHJvY19zbGVlcF90aWNrcygxKSkgcGFuaWMoIkIgcnVudGltZSBtb25pdG9yIHNsZWVwIik7DQogICAgfQ0KICAgIGlmICh3b3JrZXJzWzBdLT5rc3RhY2sgfHwgd29ya2Vyc1sxXS0+a3N0YWNrIHx8IHdvcmtlcnNbMF0tPmFzcGFjZSB8fA0KICAgICAgICB3b3JrZXJzWzFdLT5hc3BhY2UgfHwgcGFnZV9mcmVlX2NvdW50KCkgIT0gbW9uaXRvcl9iYXNlbGluZSB8fA0KICAgICAgICBpb19tdXRleC5sb2NrZWQgfHwgbG9ja3MgIT0gdW5sb2NrcyB8fCAhc2xlcHRfb2JzZXJ2ZWQgfHwgIWlycV9ldmVudHMpDQogICAgICAgIHBhbmljKCJCIHJ1bnRpbWUgcmVjbGFpbS9sb2NrL3NsZWVwIGludmFyaWFudCIpOw0KI2lmIGRlZmluZWQoVEVTVF9CTE9DS19USU1FT1VUKSB8fCBkZWZpbmVkKFRFU1RfQkxPQ0tfQkFEX0lEKQ0KICAgIGlmICh0cmFjZV93cml0ZV9jb3VudCgpICE9IDAgfHwgYmxvY2tfaW5pdCgpICE9IC1FSU8pDQogICAgICAgIHBhbmljKCJCIHJ1bnRpbWUgZmF1bHQgY3Vyc29yL3NlcnZpY2UiKTsNCiNlbHNlDQogICAgaWYgKHRyYWNlX3dyaXRlX2NvdW50KCkgIT0gOCkgcGFuaWMoIkIgcnVudGltZSB3cml0ZSBjb3VudCIpOw0KI2VuZGlmDQogICAgdHJhY2VfZW5kKCk7DQogICAgYXJjaF90aW1lcl9zdG9wKCk7DQogICAgdWFydF9wdXRzKCJCTE9DS19SVU5USU1FX0I6IFBBU1MgKHJlYWwgQiBtdXRleCBzbGVlcC93YWtldXAsIHR3byB3b3JrZXJzLCBJUlFzLCByZWNsYWltKVxuIik7DQogICAgZm9yICg7OykgX19hc21fXyB2b2xhdGlsZSgid2ZpIik7DQp9DQpzdGF0aWMgc3RydWN0IHByb2MgKmNyZWF0ZShwcm9jX2ZpcnN0X2VudHJ5X2ZuIGVudHJ5KQ0Kew0KICAgIHN0cnVjdCBwcm9jICpwID0gMDsNCiAgICBzdHJ1Y3QgYXNwYWNlICphcyA9IDA7DQogICAgaWYgKHByb2NfcmVzZXJ2ZV9zbG90KCZwKSB8fCBhc19jcmVhdGUoJmFzKSB8fCBwcm9jX2JpbmRfYXNwYWNlKHAsIGFzKSB8fA0KICAgICAgICBwcm9jX3ByZXBhcmVfZmlyc3RfcnVuKHAsIGVudHJ5KSB8fCBwcm9jX3B1Ymxpc2hfcnVubmFibGUocCkpDQogICAgICAgIHBhbmljKCJCIHJ1bnRpbWUgcHJvY2VzcyBjb25zdHJ1Y3Rpb24iKTsNCiAgICByZXR1cm4gcDsNCn0NCnZvaWQga2VybmVsX21haW4odWludDY0X3QgaGFydCwgdWludDY0X3QgZHRiKQ0Kew0KICAgIGlmIChoYXJ0KSBwYW5pYygidW5leHBlY3RlZCBoYXJ0Iik7DQogICAgYXJjaF90cmFwX2luaXQoKTsNCiAgICBwYWdlX2luaXQoZHRiKTsNCiAgICB0cmFjZV9iZWdpbigiYi1ydW50aW1lIiwgImJvb3QtMSIsIFRSQUNFX0dJVF9DT01NSVQsIDEpOw0KICAgIGlmIChibG9ja19pbml0KCkpIHBhbmljKCJCIHJ1bnRpbWUgZGV2aWNlIGluaXQiKTsNCiAgICBwcm9jX2luaXQoKTsNCiAgICBtdXRleF9pbml0KCZpb19tdXRleCwgIkEgYmxvY2sgcnVudGltZSIpOw0KICAgIHN0cnVjdCBibG9ja19ydW50aW1lX29wcyBvcHMgPSB7YWxsb3dfaW8sIGFjcXVpcmUsIHJlbGVhc2V9Ow0KICAgIGlmIChibG9ja19ydW50aW1lX2VuYWJsZSgmb3BzKSkgcGFuaWMoIkIgcnVudGltZSBhZGFwdGVyIGluc3RhbGwiKTsNCiAgICAodm9pZCljcmVhdGUobW9uaXRvcik7DQogICAgbW9uaXRvcl9iYXNlbGluZSA9IHBhZ2VfZnJlZV9jb3VudCgpOw0KICAgIHdvcmtlcnNbMF0gPSBjcmVhdGUod29ya2VyKTsNCiAgICB3b3JrZXJzWzFdID0gY3JlYXRlKHdvcmtlcik7DQogICAgYXJjaF90aW1lcl9pbml0KDEwMDAwKTsNCiAgICBwcm9jX3NjaGVkdWxlcl9zdGFydCgpOw0KfQ0K'
root=Path(sys.argv[1]).resolve()
repo=Path(sys.argv[2]).resolve() if len(sys.argv)>2 else root.parents[2]
assert subprocess.check_output(['git','-C',str(root),'rev-parse','HEAD']).decode().strip()==A_REV
assert 'int block_runtime_enable(' in (root/'drivers/virtio_blk.c').read_text()
subprocess.run(['git','-C',str(root),'diff','--check'],check=True)
subprocess.run(['git','-C',str(repo),'cat-file','-e',B_REV+'^{commit}'],check=True)
run=Path(tempfile.mkdtemp(prefix='runtime-b-mutex-',dir=root.parent))
print('Evidence directory:',run,flush=True)
# Pin exactly the reviewed B implementation; no edits to formal or B source.
b=run/'b-provider'
b_files=['kernel/proc.c','kernel/mutex.c','kernel/sync.c','kernel/runqueue.c',
         'kernel/proc_internal.h','kernel/sync_internal.h',
         'include/kernel/proc.h','include/kernel/sync.h','include/kernel/runqueue.h']
manifest={}
for n in b_files:
    raw=subprocess.check_output(['git','-C',str(repo),'show',B_REV+':'+n])
    p=b/n; p.parent.mkdir(parents=True,exist_ok=True); p.write_bytes(raw)
    manifest['B/'+n]=hashlib.sha256(raw).hexdigest()
a=run/'a-provider'
a_files=['arch/riscv/entry.S','arch/riscv/irq.c','arch/riscv/trampoline.S',
         'arch/riscv/context_switch.S','arch/riscv/trap_entry.S',
         'arch/riscv/trap.c','arch/riscv/kernel_irq_entry.S','arch/riscv/timer.c',
         'kernel/uart.c','kernel/panic.c','mm/page.c','mm/pt.c','mm/aspace.c',
         'mm/uaccess.c','drivers/virtio_blk.c','drivers/trace.c','drivers/trace_codec.c']
# Snapshot current A sources and all local quoted includes for reproducibility.
for directory in ['include','mm','drivers']:
    for src in (root/directory).rglob('*.h'):
        n=src.relative_to(root).as_posix()
        p=a/n; p.parent.mkdir(parents=True,exist_ok=True)
        raw=src.read_bytes(); p.write_bytes(raw)
        manifest['A/'+n]=hashlib.sha256(raw).hexdigest()
for n in a_files+['arch/riscv/kernel.ld']:
    raw=(root/n).read_bytes()
    p=a/n; p.parent.mkdir(parents=True,exist_ok=True); p.write_bytes(raw)
    manifest['A/'+n]=hashlib.sha256(raw).hexdigest()
harness=run/'block_runtime_b_probe.c'
harness.write_bytes(base64.b64decode(HARNESS))
manifest['probe.c']=hashlib.sha256(harness.read_bytes()).hexdigest()
(run/'source-sha256.json').write_text(json.dumps(manifest,indent=2)+'\n')
(run/'candidate.patch').write_bytes(subprocess.check_output(['git','-C',str(root),'diff','--binary']))
with (run/'environment.txt').open('wb') as f:
    for cmd in [['riscv64-unknown-elf-gcc','--version'],['qemu-system-riscv64','--version']]:
        subprocess.run(cmd,stdout=f,stderr=subprocess.STDOUT,check=True)
results=[]
for fault in ['none','timeout','bad-id']:
    out=run/fault; out.mkdir()
    kernel=out/'kernel.elf'
    cmd=['riscv64-unknown-elf-gcc','-march=rv64ima','-mabi=lp64','-mcmodel=medany',
         '-msmall-data-limit=0','-ffreestanding','-fno-builtin','-fno-stack-protector',
         '-fno-pie','-std=c11','-Wall','-Wextra','-Werror','-O2','-g',
         '-ffunction-sections','-fdata-sections','-DTEST_KERNEL_IRQ_RETURN',
         '-DBLOCK_RUNTIME_TEST','-DCONFIG_BLOCK_TRACE',f'-DTRACE_GIT_COMMIT="{A_REV}"',
         '-I'+str(b/'include'),'-I'+str(a/'include'),'-I'+str(b/'kernel'),
         '-I'+str(a/'mm')]
    if fault=='timeout': cmd+=['-DTEST_BLOCK_TIMEOUT']
    if fault=='bad-id': cmd+=['-DTEST_BLOCK_BAD_ID']
    cmd += [str(a/n) for n in a_files]
    cmd += [str(b/n) for n in b_files if n.endswith('.c')]
    cmd += [str(harness),'-nostdlib','-nostartfiles','-static','-no-pie',
            '-Wl,--build-id=none','-Wl,--gc-sections','-Wl,-T,'+str(a/'arch/riscv/kernel.ld'),
            '-Wl,-Map,'+str(out/'kernel.map'),'-o',str(kernel)]
    (out/'build-command.json').write_text(json.dumps(cmd,indent=2)+'\n')
    with (out/'build.log').open('wb') as f:
        rc=subprocess.run(cmd,stdout=f,stderr=subprocess.STDOUT).returncode
    if rc:
        print((out/'build.log').read_text(errors='replace')[-10000:])
        raise SystemExit('Build failed: '+fault)
    disk=out/'disposable.img'
    with disk.open('xb') as f: f.truncate(16*1024*1024)
    cmd=['qemu-system-riscv64','-machine','virt','-bios','default',
         '-m','128M','-smp','1','-display','none','-monitor','none','-serial','stdio',
         '-global','virtio-mmio.force-legacy=false','-kernel',str(kernel),
         '-drive',f'file={disk},format=raw,if=none,id=d0','-device','virtio-blk-device,drive=d0']
    (out/'qemu-command.json').write_text(json.dumps(cmd,indent=2)+'\n')
    passed=False
    with (out/'serial.log').open('wb') as f:
        proc=subprocess.Popen(cmd,stdout=f,stderr=subprocess.STDOUT)
        try:
            deadline=time.monotonic()+20
            while time.monotonic()<deadline:
                text=(out/'serial.log').read_text(errors='replace')
                if 'BLOCK_RUNTIME_B: PASS' in text:
                    passed=True; break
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
        print((out/'serial.log').read_text(errors='replace')[-10000:])
        raise SystemExit('B runtime failed: '+fault)
    lines=(out/'serial.log').read_text().splitlines()
    events=[json.loads(s[len('@@LITHE1 '):]) for s in lines if s.startswith('@@LITHE1 ')]
    assert all(len(s.encode())<=1536 for s in lines if s.startswith('@@LITHE1 '))
    assert [e['seq'] for e in events]==list(range(1,len(events)+1))
    assert all(e['run_id']=='b-runtime' and e['boot_id']=='boot-1' for e in events)
    assert events[0]['event']=='BOOT' and events[-1]['event']=='TRACE_END'
    assert events[-1]['event_count']==len(events)
    writes=[e for e in events if e['event']=='WRITE_OK']
    errors=[e for e in events if e['event']=='WRITE_ERROR']
    if fault=='none':
        assert len(writes)==8 and not errors
        assert [e['write_index'] for e in writes]==list(range(1,9))
        assert len([e for e in events if e['event']=='MODEL_FENCE'])==8
        image=bytearray(16*1024*1024)
        for e in writes:
            payload=base64.b64decode(e['data_b64'],validate=True)
            assert len(payload)==512 and e['data_crc32']==f'{zlib.crc32(payload):08x}'
            assert e['phase']=='DIRECT_HOME' and e['txn_id']==0
            image[e['block']*512:(e['block']+1)*512]=payload
        assert disk.read_bytes()==image, 'full disk trace replay mismatch'
        for id in range(2):
            assert image[(2+id)*512:(3+id)*512]==bytes((id*67+3*29+i*7+11)&255 for i in range(512))
    else:
        assert not writes and len(errors)==1
        assert errors[0]['errno']==(110 if fault=='timeout' else 5)
    assert events[-1]['success_write_count']==len(writes)
    result=dict(case=fault,passed=True,a_base=A_REV,b_provider=B_REV,
                kernel_sha256=hashlib.sha256(kernel.read_bytes()).hexdigest(),
                events=len(events),successful_writes=len(writes),qemu_exit=proc.returncode,
                termination='harness terminated after guest PASS',
                scope='real B scheduler/mutex; two kernel workers with real aspace/stack; test-only forced yield; not user FS recovery')
    (out/'result.json').write_text(json.dumps(result,indent=2)+'\n')
    results.append(result)
    print('PASS:',fault,flush=True)
(run/'summary.json').write_text(json.dumps(results,indent=2)+'\n')
print('ALL PASS: pinned real B mutex contention, wakeup, IRQs, trace and reclamation')
print('Evidence directory:',run)
