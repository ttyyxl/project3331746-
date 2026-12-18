"""Replay A's archived fw_cfg bytes. Never execute commands from the archive."""
import json
from pathlib import Path
import subprocess as sp
import sys
import time
sys.path.insert(0,'tools/crash')
from core import parse, sha

source, kernel, out = map(Path,sys.argv[1:4])
ab = sys.argv[4]=='ab'
out.mkdir()
digest = sha(kernel)
inputs = source/'docs/evidence/A_P4_BOOT_CONFIG/runs'
cases = [('config-smoke','default',True),('config-smoke','workload',True)]
cases.extend(('config-matrix',r['case'],r['accepted'])
             for r in json.loads((inputs/'config-matrix/summary.json').read_text())['cases'])
assert len(cases)==42
print('kernel',digest)
for group,name,valid in cases:
    directory = inputs/group/name
    serial = out/(name+'.txt')
    cmd = ['qemu-system-riscv64','-machine','virt','-bios','default','-m','128M','-smp','1',
           '-display','none','-serial','file:'+str(serial),'-qmp','stdio','-kernel',str(kernel)]
    fields = {}
    for key in ('run_id','boot_id','mode','scenario','journal','unexpected'):
        path = directory/key
        if path.exists():
            cmd.extend(['-fw_cfg',f'name=opt/litheos/{key},file={path}'])
            fields[key] = path.read_bytes().decode('ascii')
    mode = fields.get('mode','normal')
    legacy = fields.get('scenario')=='block-probe'
    if not ab:
        marker = 'BOOT_CONFIG: '+('ACCEPT' if valid else 'REJECT')
    elif not valid:
        marker = 'B46 invalid'
    elif mode=='normal':
        marker = 'B46 normal'
    elif legacy:
        marker = 'B46 legacy'
    elif mode=='recovery-only':
        marker = 'B46 recovery blocked'
    else:
        marker = 'B4 workload retired'
    print(name,cmd,flush=True)
    with sp.Popen(cmd,stdin=sp.PIPE,stdout=sp.PIPE) as q:
        try:
            deadline = time.monotonic()+30
            while q.poll() is None and time.monotonic()<deadline:
                raw = serial.read_bytes() if serial.exists() else b''
                if (marker+'\n').encode() in raw.replace(b'\r',b'') or b'PANIC:' in raw:
                    break
                time.sleep(.025)
            else:
                raise RuntimeError('timeout or premature exit')
            resp,_ = q.communicate(b'{"execute":"qmp_capabilities"}\n{"execute":"quit"}\n',timeout=4)
        finally:
            if q.poll() is None:
                q.kill()
                q.wait()
            print(name,'QEMU exit',q.returncode)
    print(resp.decode())
    messages = [json.loads(x) for x in resp.splitlines()]
    assert q.returncode==0 and sum('return' in x for x in messages)==2
    assert any(x.get('data',{}).get('reason')=='host-qmp-quit' for x in messages)
    text = serial.read_text()
    assert text.splitlines().count(marker)==1 and 'PANIC:' not in text and ' FAIL' not in text
    if not ab and valid:
        for key in ('run_id','boot_id','mode','scenario','journal'):
            assert key+'='+fields.get(key,'normal' if key=='mode' else '') in text.splitlines()
    if ab:
        if valid and not legacy and mode!='normal':
            assert 'B46 '+mode+' '+fields['scenario']+' '+fields['journal'] in text.splitlines()
            events,writes = parse(serial,(fields['run_id'],fields['boot_id']),0)
            assert not writes
            kinds = [e['event'] for e in events]
            if mode=='workload':
                assert kinds==['BOOT','OP_BEGIN','OP_END','TRACE_END']
                assert events[1]['op']==('mkdir' if fields['scenario']=='mkdir' else 'create')
                assert events[1]['op_id']==events[2]['op_id']==1 and events[1]['path']=='/probe'
                assert events[2]['return_value']==-38 and events[2]['after_write_index']==0
                assert 'B46 workload failed' in text
            else:
                assert kinds==['BOOT','TRACE_END'] and 'ELF published' not in text
        else:
            assert '@@LITHE1' not in text and 'ELF published' not in text
    assert sha(kernel)==digest
    print(name,marker,'checked')
print('42 configurations checked, accepted',sum(ok for _,_,ok in cases))
