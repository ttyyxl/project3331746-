"""Consume A's actual Host encoder fixtures without treating them as transactions."""
import subprocess
from pathlib import Path
import sys
sys.path.insert(0,'tools/crash')
from core import parse
from batch import recovery

a,out = map(Path,sys.argv[1:])
out.mkdir()
for name in ('runtime_trace_host','runtime_trace_context_host','runtime_trace_tx_host'):
    path = out/(name+'.txt')
    with path.open('xb') as log:
        subprocess.run([a/name],stdout=log,check=True,timeout=5)
    if name=='runtime_trace_context_host':
        try:
            parse(path)
        except ValueError as exc:
            assert str(exc)=='WRITE_ERROR'
            print(name,'rejected WRITE_ERROR')
        else:
            raise AssertionError('accepted uncertain write')
        continue
    events,writes = parse(path)
    assert len(writes)==1 and events[3]['return_value']==-(1<<63)
    print(name,'framing verified',len(events))
    if name=='runtime_trace_tx_host':
        assert [e['event'] for e in events[5:14]]==(
            'TX_BEGIN TX_COMMITTED TX_CLEAN TX_BEGIN TX_ABORT '
            'RECOVERY_BEGIN RECOVERY_END RECOVERY_BEGIN RECOVERY_END').split()
        assert events[9]['errno']==5 and events[13]['result']==-200
        try:
            recovery(events)
        except ValueError:
            print('mixed encoder fixture rejected as recovery')
        else:
            raise AssertionError('mixed trace accepted')
