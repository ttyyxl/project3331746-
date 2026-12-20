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

B_REV = '3ac4ee37349030caa4ef59053af996f6cae04419'
A_REV = '3ac4ee37349030caa4ef59053af996f6cae04419'
HARNESS = 'LyogVGVzdCBvbmx5OiBwaW5uZWQgQiBzY2hlZHVsZXIvbXV0ZXg7IG5vIHByb2R1Y3Rpb24gQiBzb3VyY2UgbW9kaWZpY2F0aW9ucy4gKi8KI2luY2x1ZGUgPGtlcm5lbC9hcmNoLmg+CiNpbmNsdWRlIDxrZXJuZWwvYmxvY2suaD4KI2luY2x1ZGUgPGtlcm5lbC9tbS5oPgojaW5jbHVkZSA8a2VybmVsL3BhbmljLmg+CiNpbmNsdWRlIDxrZXJuZWwvcHJvYy5oPgojaW5jbHVkZSA8a2VybmVsL3N5bmMuaD4KI2luY2x1ZGUgPGtlcm5lbC90cmFjZS5oPgojaW5jbHVkZSA8a2VybmVsL3VhcnQuaD4KI2luY2x1ZGUgPHVhcGkvZXJybm8uaD4KI2luY2x1ZGUgInByb2NfaW50ZXJuYWwuaCIKCnZvaWQga2VybmVsX3BhZ2luZ19zZWxmdGVzdCh2b2lkKTsKc3RhdGljIHN0cnVjdCBtdXRleCBpb19tdXRleDsKc3RhdGljIHN0cnVjdCBwcm9jICp3b3JrZXJzWzJdOwpzdGF0aWMgdW5zaWduZWQgZG9uZSwgbG9ja3MsIHVubG9ja3MsIHNsZXB0X29ic2VydmVkLCBpcnFfZXZlbnRzLCBpbl9pcnE7CnN0YXRpYyB1aW50NjRfdCBtb25pdG9yX2Jhc2VsaW5lOwpzdGF0aWMgdWludDhfdCBzb3VyY2VbMl1bNTEyXSwgcmVzdWx0WzJdWzUxMl07CnN0YXRpYyBpbnQgYWxsb3dfaW8odm9pZCkKewogICAgaWYgKGluX2lycSkgcmV0dXJuIDA7CiAgICBzdHJ1Y3QgcHJvYyAqcCA9IHByb2NfY3VycmVudCgpOwogICAgaWYgKCFwIHx8IHByb2NfcGlkKHApIDw9IDAgfHwgaW9fbXV0ZXgubG9ja2VkID09IHByb2NfcGlkKHApKSByZXR1cm4gMDsKICAgIHNwaW5fYXNzZXJ0X3NjaGVkdWxhYmxlKCk7CiAgICByZXR1cm4gMTsKfQpzdGF0aWMgaW50IGFjcXVpcmUodm9pZCkKewogICAgbXV0ZXhfbG9jaygmaW9fbXV0ZXgpOwogICAgKytsb2NrczsKICAgIHJldHVybiAwOwp9CnN0YXRpYyB2b2lkIHJlbGVhc2Uodm9pZCkKewogICAgKyt1bmxvY2tzOwogICAgbXV0ZXhfdW5sb2NrKCZpb19tdXRleCk7Cn0KX05vcmV0dXJuIHZvaWQgYXJjaF9rZXJuZWxfZmF1bHQodWludDY0X3QsIHVpbnQ2NF90LCB1aW50NjRfdCwgdWludDY0X3QpOwp2b2lkIGFyY2hfa2VybmVsX2lycV9kaXNwYXRjaCh1aW50NjRfdCBjYXVzZSwgdWludDY0X3QgZXBjLAogICAgICAgICAgICAgICAgICAgICAgICAgICAgICB1aW50NjRfdCB0dmFsLCB1aW50NjRfdCBzdGF0dXMpCnsKICAgIGlmIChjYXVzZSAhPSAoKDFVTCA8PCA2MykgfCA1KSB8fCAhKHN0YXR1cyAmICgxVUwgPDwgOCkpKQogICAgICAgIGFyY2hfa2VybmVsX2ZhdWx0KGNhdXNlLCBlcGMsIHR2YWwsIHN0YXR1cyk7CiAgICBpbl9pcnEgPSAxOwogICAgYXJjaF90aW1lcl9yZWFybSgpOwogICAgcHJvY190aWNrKGZhbHNlKTsKICAgIGlmIChzdG9yYWdlX2ZlbmNlKCkgIT0gLUVQRVJNKSBwYW5pYygiQiBydW50aW1lIElSUSBjYWxsIGFjY2VwdGVkIik7CiAgICArK2lycV9ldmVudHM7CiAgICBpbl9pcnEgPSAwOwp9Ci8qIEZvcmNlIGEgcmVhbCBzY2hlZHVsaW5nIGJvdW5kYXJ5IEFGVEVSIHB1Ymxpc2hpbmcgdGhlIERNQSByZXF1ZXN0LgogKiBUaGUgbmV4dCB3b3JrZXIgZW50ZXJzIEIgbXV0ZXhfbG9jayBhbmQgbXVzdCBzbGVlcCB3aXRob3V0IHRvdWNoaW5nIERNQS4KICogVGhpcyBob29rIGV4aXN0cyBvbmx5IGluIHRoaXMgcHJvYmU7IHByb2R1Y3Rpb24gcG9sbGluZyBuZXZlciB5aWVsZHMgaGVyZS4gKi8Kdm9pZCBibG9ja19ydW50aW1lX3BvbGxfaG9vayh2b2lkKQp7CiAgICB1aW50NjRfdCBzYXRwOwogICAgX19hc21fXyB2b2xhdGlsZSgiY3NyciAlMCwgc2F0cCIgOiAiPXIiKHNhdHApKTsKICAgIGlmICgoc2F0cCA+PiA2MCkgIT0gOCkgcGFuaWMoInJ1bnRpbWUgcHJvYmUgcmVxdWlyZXMgU3YzOSIpOwogICAgc3RydWN0IHByb2MgKm93bmVyID0gcHJvY19jdXJyZW50KCk7CiAgICB1aW50NjRfdCBpcnEgPSBhcmNoX2lycV9zYXZlKCk7CiAgICBpZiAoaXJxICE9IEFSQ0hfU1NUQVRVU19TSUUgfHwgaW9fbXV0ZXgubG9ja2VkICE9IHByb2NfcGlkKG93bmVyKSkKICAgICAgICBwYW5pYygiQiBydW50aW1lIGxvc3QgSVJRIHN0YXRlIG9yIG11dGV4IG93bmVyIik7CiAgICBpZiAoYmxvY2tfcmVhZCgyLCByZXN1bHRbMF0pICE9IC1FUEVSTSkKICAgICAgICBwYW5pYygiQiBydW50aW1lIHJlY3Vyc2l2ZSByZXF1ZXN0IGFjY2VwdGVkIik7CiAgICBwcm9jX3lpZWxkKCk7CiAgICBpZiAocHJvY19jdXJyZW50KCkgIT0gb3duZXIgfHwgaW9fbXV0ZXgubG9ja2VkICE9IHByb2NfcGlkKG93bmVyKSkKICAgICAgICBwYW5pYygiQiBydW50aW1lIG93bmVyIGNoYW5nZWQgYWNyb3NzIHlpZWxkIik7CiAgICBmb3IgKHVuc2lnbmVkIGkgPSAwOyBpIDwgMjsgKytpKQogICAgICAgIGlmICh3b3JrZXJzW2ldICE9IG93bmVyICYmIHdvcmtlcnNbaV0tPnN0YXRlID09IFNMRUVQSU5HKQogICAgICAgICAgICArK3NsZXB0X29ic2VydmVkOwogICAgYXJjaF9pcnFfcmVzdG9yZShpcnEpOwogICAgdW5zaWduZWQgYmVmb3JlID0gaXJxX2V2ZW50czsKICAgIHVpbnQ2NF90IHN0YXJ0ID0gYXJjaF90aW1lX3JlYWQoKTsKICAgIHdoaWxlIChpcnFfZXZlbnRzID09IGJlZm9yZSkKICAgICAgICBpZiAoYXJjaF90aW1lX3JlYWQoKSAtIHN0YXJ0ID4gMTAwMDAwMDBVTCkKICAgICAgICAgICAgcGFuaWMoIkIgcnVudGltZSBJUlEgcHJvZ3Jlc3Mgc3RhbGxlZCIpOwp9CnN0YXRpYyBfTm9yZXR1cm4gdm9pZCB3b3JrZXIoc3RydWN0IHByb2MgKnApCnsKICAgIHVuc2lnbmVkIGlkID0gcCA9PSB3b3JrZXJzWzBdID8gMCA6IDE7CiAgICBpZiAocCAhPSB3b3JrZXJzW2lkXSkgcGFuaWMoInVua25vd24gcnVudGltZSB3b3JrZXIiKTsKICAgIGFyY2hfaXJxX3Jlc3RvcmUoQVJDSF9TU1RBVFVTX1NJRSk7CiAgICBmb3IgKHVuc2lnbmVkIGl0ZXJhdGlvbiA9IDA7IGl0ZXJhdGlvbiA8IDQ7ICsraXRlcmF0aW9uKSB7CiAgICAgICAgZm9yICh1bnNpZ25lZCBpID0gMDsgaSA8IDUxMjsgKytpKQogICAgICAgICAgICBzb3VyY2VbaWRdW2ldID0gKHVpbnQ4X3QpKGlkICogNjcgKyBpdGVyYXRpb24gKiAyOSArIGkgKiA3ICsgMTEpOwogICAgICAgIGludCByYyA9IGJsb2NrX3dyaXRlX2N0eCgyICsgaWQsIHNvdXJjZVtpZF0sIFRSQUNFX1BIQVNFX0RJUkVDVF9IT01FLCAwKTsKI2lmIGRlZmluZWQoVEVTVF9CTE9DS19USU1FT1VUKSB8fCBkZWZpbmVkKFRFU1RfQkxPQ0tfQkFEX0lEKQojaWZkZWYgVEVTVF9CTE9DS19USU1FT1VUCiAgICAgICAgaWYgKHJjICE9IC1FVElNRURPVVQgJiYgcmMgIT0gLUVJTykgcGFuaWMoIkIgdGltZW91dCBzdGF0dXMiKTsKI2Vsc2UKICAgICAgICBpZiAocmMgIT0gLUVJTykgcGFuaWMoIkIgYmFkIElEIHN0YXR1cyIpOwojZW5kaWYKICAgICAgICBpZiAoYmxvY2tfcmVhZCgyICsgaWQsIHJlc3VsdFtpZF0pICE9IC1FSU8gfHwgc3RvcmFnZV9mZW5jZSgpICE9IC1FSU8pCiAgICAgICAgICAgIHBhbmljKCJCIHJ1bnRpbWUgZmFpbHVyZSBub3QgY2xvc2VkIik7CiAgICAgICAgYnJlYWs7CiNlbHNlCiAgICAgICAgaWYgKHJjIHx8IGJsb2NrX3JlYWQoMiArIGlkLCByZXN1bHRbaWRdKSB8fCBzdG9yYWdlX2ZlbmNlKCkpCiAgICAgICAgICAgIHBhbmljKCJCIHJ1bnRpbWUgcmVhZC93cml0ZS9mZW5jZSIpOwogICAgICAgIGZvciAodW5zaWduZWQgaSA9IDA7IGkgPCA1MTI7ICsraSkKICAgICAgICAgICAgaWYgKHJlc3VsdFtpZF1baV0gIT0gc291cmNlW2lkXVtpXSkgcGFuaWMoIkIgcnVudGltZSByZWFkYmFjayIpOwogICAgICAgIHByb2NfeWllbGQoKTsKI2VuZGlmCiAgICB9CiAgICBpZiAoYXJjaF9pcnFfc2F2ZSgpICE9IEFSQ0hfU1NUQVRVU19TSUUpCiAgICAgICAgcGFuaWMoIkIgcnVudGltZSBjYWxsZXIgSVJRIHN0YXRlIGNoYW5nZWQiKTsKICAgICsrZG9uZTsKICAgIHByb2NfZXhpdCgwKTsKfQpzdGF0aWMgX05vcmV0dXJuIHZvaWQgbW9uaXRvcihzdHJ1Y3QgcHJvYyAqcCkKewogICAgKHZvaWQpcDsKICAgIHdoaWxlIChkb25lICE9IDIpIHsKICAgICAgICBpZiAocHJvY19zbGVlcF90aWNrcygxKSkgcGFuaWMoIkIgcnVudGltZSBtb25pdG9yIHNsZWVwIik7CiAgICB9CiAgICBpZiAod29ya2Vyc1swXS0+a3N0YWNrIHx8IHdvcmtlcnNbMV0tPmtzdGFjayB8fCB3b3JrZXJzWzBdLT5hc3BhY2UgfHwKICAgICAgICB3b3JrZXJzWzFdLT5hc3BhY2UgfHwgcGFnZV9mcmVlX2NvdW50KCkgIT0gbW9uaXRvcl9iYXNlbGluZSB8fAogICAgICAgIGlvX211dGV4LmxvY2tlZCB8fCBsb2NrcyAhPSB1bmxvY2tzIHx8ICFzbGVwdF9vYnNlcnZlZCB8fCAhaXJxX2V2ZW50cykKICAgICAgICBwYW5pYygiQiBydW50aW1lIHJlY2xhaW0vbG9jay9zbGVlcCBpbnZhcmlhbnQiKTsKI2lmIGRlZmluZWQoVEVTVF9CTE9DS19USU1FT1VUKSB8fCBkZWZpbmVkKFRFU1RfQkxPQ0tfQkFEX0lEKQogICAgaWYgKHRyYWNlX3dyaXRlX2NvdW50KCkgIT0gMCB8fCBibG9ja19pbml0KCkgIT0gLUVJTykKICAgICAgICBwYW5pYygiQiBydW50aW1lIGZhdWx0IGN1cnNvci9zZXJ2aWNlIik7CiNlbHNlCiAgICBpZiAodHJhY2Vfd3JpdGVfY291bnQoKSAhPSA4KSBwYW5pYygiQiBydW50aW1lIHdyaXRlIGNvdW50Iik7CiNlbmRpZgogICAgaWYgKGJsb2NrX3N1Y2Nlc3NmdWxfd3JpdGVfY291bnQoKSAhPSB0cmFjZV93cml0ZV9jb3VudCgpKQogICAgICAgIHBhbmljKCJibG9jayBjb3VudGVyIGRpZmZlcnMgZnJvbSB2YWxpZGF0ZWQgdHJhY2Ugd3JpdGVzIik7CiAgICB1aW50NjRfdCBiZWZvcmUgPSBibG9ja19zdWNjZXNzZnVsX3dyaXRlX2NvdW50KCk7CiAgICBpZiAoYmxvY2tfd3JpdGVfY3R4KDIsIHNvdXJjZVswXSwgKGVudW0gdHJhY2Vfd3JpdGVfcGhhc2UpOTksIDApICE9IC1FSU5WQUwgfHwKICAgICAgICBibG9ja19zdWNjZXNzZnVsX3dyaXRlX2NvdW50KCkgIT0gYmVmb3JlKQogICAgICAgIHBhbmljKCJpbnZhbGlkIHJlcXVlc3QgY2hhbmdlZCBibG9jayBjb3VudGVyIik7CiAgICB0cmFjZV9lbmQoKTsKICAgIGlmIChibG9ja19zdWNjZXNzZnVsX3dyaXRlX2NvdW50KCkgIT0gYmVmb3JlKQogICAgICAgIHBhbmljKCJ0cmFjZSBlbmQgY2hhbmdlZCBkcml2ZXIgY291bnRlciIpOwogICAgYXJjaF90aW1lcl9zdG9wKCk7CiAgICB1YXJ0X3B1dHMoIkJMT0NLX1JVTlRJTUVfQl9TVjM5OiBQQVNTIChyZWFsIEIgbXV0ZXggc2xlZXAvd2FrZXVwLCB0d28gd29ya2VycywgSVJRcywgcmVjbGFpbSlcbiIpOwogICAgZm9yICg7OykgX19hc21fXyB2b2xhdGlsZSgid2ZpIik7Cn0Kc3RhdGljIHN0cnVjdCBwcm9jICpjcmVhdGUocHJvY19maXJzdF9lbnRyeV9mbiBlbnRyeSkKewogICAgc3RydWN0IHByb2MgKnAgPSAwOwogICAgc3RydWN0IGFzcGFjZSAqYXMgPSAwOwogICAgaWYgKHByb2NfcmVzZXJ2ZV9zbG90KCZwKSB8fCBhc19jcmVhdGUoJmFzKSB8fCBwcm9jX2JpbmRfYXNwYWNlKHAsIGFzKSB8fAogICAgICAgIHByb2NfcHJlcGFyZV9maXJzdF9ydW4ocCwgZW50cnkpIHx8IHByb2NfcHVibGlzaF9ydW5uYWJsZShwKSkKICAgICAgICBwYW5pYygiQiBydW50aW1lIHByb2Nlc3MgY29uc3RydWN0aW9uIik7CiAgICByZXR1cm4gcDsKfQp2b2lkIGtlcm5lbF9tYWluKHVpbnQ2NF90IGhhcnQsIHVpbnQ2NF90IGR0YikKewogICAgaWYgKGhhcnQpIHBhbmljKCJ1bmV4cGVjdGVkIGhhcnQiKTsKICAgIGFyY2hfdHJhcF9pbml0KCk7CiAgICBwYWdlX2luaXQoZHRiKTsKICAgIGtlcm5lbF9wYWdpbmdfc2VsZnRlc3QoKTsKICAgIHRyYWNlX2JlZ2luKCJiLXJ1bnRpbWUiLCAiYm9vdC0xIiwgVFJBQ0VfR0lUX0NPTU1JVCwgMSk7CiAgICBpZiAoYmxvY2tfaW5pdCgpKSBwYW5pYygiQiBydW50aW1lIGRldmljZSBpbml0Iik7CiAgICBwcm9jX2luaXQoKTsKICAgIG11dGV4X2luaXQoJmlvX211dGV4LCAiQSBibG9jayBydW50aW1lIik7CiAgICBzdHJ1Y3QgYmxvY2tfcnVudGltZV9vcHMgb3BzID0ge2FsbG93X2lvLCBhY3F1aXJlLCByZWxlYXNlfTsKICAgIGlmIChibG9ja19ydW50aW1lX2VuYWJsZSgmb3BzKSkgcGFuaWMoIkIgcnVudGltZSBhZGFwdGVyIGluc3RhbGwiKTsKICAgICh2b2lkKWNyZWF0ZShtb25pdG9yKTsKICAgIG1vbml0b3JfYmFzZWxpbmUgPSBwYWdlX2ZyZWVfY291bnQoKTsKICAgIHdvcmtlcnNbMF0gPSBjcmVhdGUod29ya2VyKTsKICAgIHdvcmtlcnNbMV0gPSBjcmVhdGUod29ya2VyKTsKICAgIGFyY2hfdGltZXJfaW5pdCgxMDAwMCk7CiAgICBwcm9jX3NjaGVkdWxlcl9zdGFydCgpOwp9Cg=='
root=Path(sys.argv[1]).resolve()
repo=Path(sys.argv[2]).resolve() if len(sys.argv)>2 else root.parents[2]
assert subprocess.check_output(['git','-C',str(root),'rev-parse','HEAD']).decode().strip()==A_REV
assert 'int block_runtime_enable(' in (root/'drivers/virtio_blk.c').read_text()
subprocess.run(['git','-C',str(root),'diff','--check'],check=True)
subprocess.run(['git','-C',str(repo),'cat-file','-e',B_REV+'^{commit}'],check=True)
run=Path(tempfile.mkdtemp(prefix='abc-unified-counter-on-',dir=root.parent))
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
         'mm/uaccess.c','mm/kvm.c','arch/riscv/tlb.c','drivers/virtio_blk.c','drivers/trace.c','drivers/trace_codec.c']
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
         '-ffunction-sections','-fdata-sections','-DH2_KERNEL_IRQ',
         '-DBLOCK_RUNTIME_TEST','-DTEST_BLOCK_PAGING','-DTEST_BLOCK_MMIO','-DCONFIG_BLOCK_TRACE',f'-DTRACE_GIT_COMMIT="{A_REV}"',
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
                if 'BLOCK_RUNTIME_B_SV39: PASS' in text:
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
    assert 'Sv39 kernel paging enabled: OK' in text
    assert 'Kernel DMA address checks: OK' in text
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
                scope='Sv39 identity-mapped kernel; real B scheduler/mutex; two kernel workers with real aspace/stack; test-only forced yield; not user FS recovery')
    (out/'result.json').write_text(json.dumps(result,indent=2)+'\n')
    results.append(result)
    print('PASS:',fault,flush=True)
(run/'summary.json').write_text(json.dumps(results,indent=2)+'\n')
print('ALL PASS: driver counter equals trace cursor; real B mutex/Sv39; faults count zero; trace end preserves counter')
print('Evidence directory:',run)
