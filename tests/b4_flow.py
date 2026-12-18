"""Host orchestration fixture only. No recovery implementation or guest PASS.
Use an unchanged sector to test prefix identity; fsck itself is the real A4 CLI.
"""
import base64
import shutil
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0,'tools/crash')
import batch
from core import PREFIX, load, parse, save, sha
import json


def fixture(folder,kernel,disk,mode,scenario,workload,action,run):
    assert action=='recovery-only'
    with disk.open('rb') as stream:
        stream.seek(60*512)
        data=stream.read(512)
    events=[
        dict(event='BOOT',git_commit='HOST_FIXTURE',disk_version=1,trace_version=1,profile='model-ordered-512'),
        dict(event='RECOVERY_BEGIN',commit_state='valid'),
        dict(event='WRITE_OK',phase='RECOVERY_HOME',txn_id=1,length=512,block=60,write_index=1,
             data_crc32=f'{zlib.crc32(data):08x}',data_b64=base64.b64encode(data).decode()),
        dict(event='MODEL_FENCE',fence_index=1,after_write_index=1),
        dict(event='WRITE_OK',phase='RECOVERY_CLEAR',txn_id=1,length=512,block=2,write_index=2,
             data_crc32=f'{zlib.crc32(bytes(512)):08x}',data_b64=base64.b64encode(bytes(512)).decode()),
        dict(event='MODEL_FENCE',fence_index=2,after_write_index=2),
        dict(event='RECOVERY_END',replayed_blocks=1,result=0,after_write_index=2),
        dict(event='TRACE_END',event_count=8,success_write_count=2)]
    trace=folder/'trace.txt'
    trace.write_bytes(b''.join(PREFIX+json.dumps(dict(e,seq=i,schema=1,run_id=run,
                      boot_id='fixture')).encode()+b'\n' for i,e in enumerate(events,1)))
    return parse(trace)


def exercise(d):
    base=Path('build/b4/root.img')
    fsck=Path('build/a4/tools/fsck/main.py')
    assert fsck.is_file()
    cuts=d/'cuts'
    cuts.mkdir()
    for k in range(3):
        shutil.copyfile(base,cuts/f'cut-{k}.img')
    with (cuts/'cut-1.img').open('r+b') as disk:
        disk.seek(52*512+7)
        disk.write(b'\xff')
    hashes=[sha(cuts/f'cut-{k}.img') for k in range(3)]
    save(cuts/'cuts.json',dict(images=hashes,base_image_sha256=hashes[0]))
    states=load(Path('tests/workloads/create.expect.json'))['allowed_states']
    expectations=[dict(schema=1,allowed_states=[states[i]]) for i in (0,0,1)]
    m=dict(host_fixture=True,kernel=__file__,kernel_sha256=sha(Path(__file__)),mode='log',scenario='fixture',
           fsck=str(fsck),workload_sha256='fixture')
    results=d/'first'
    with patch('batch.boot',side_effect=fixture):
        statuses=batch.execute(results,cuts,m,expectations)
        assert statuses==['PASS','STRUCT_FAIL','SEMANTIC_FAIL'],statuses
        with patch.object(sys,'argv',['again','--run',str(results),'--out',str(d/'second')]):
            assert batch.main(True)==1
        stats=load(d/'second'/'second.json')
        print('HOST fixture',stats)
        assert stats==dict(original=3,participating=3,blocked=0,prefixes=9,executed=0,results=9,matched=9)
    cmd=[sys.executable,'tools/crash/report.py','--input',str(d),'--output',str(d/'summary')]
    assert subprocess.call(cmd,timeout=10)==1
    summary=load(d/'summary'/'summary.json')
    assert summary['total']==0 and summary['counts']['PASS']==0
    assert summary['fixtures']['STRUCT_FAIL']==summary['fixtures']['SEMANTIC_FAIL']==4
    assert summary['fixtures']['PASS']==4
    print('HOST fixture only:',summary)


with tempfile.TemporaryDirectory() as tmp:
    exercise(Path(tmp))
