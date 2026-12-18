"""Build fixed inputs independently of the guest and observed transaction log."""
import argparse
import hashlib
from pathlib import Path
from core import save, sha

NAMES = ('create','overwrite','append','mkdir','unlink','reuse')


def scenario(name, digest):
    operations = []
    states = [{'/probe':dict(exists=False)}]

    def step(op, payload, data):
        operations.append(dict(op_id=len(operations)+1, op=op, path='/probe',
                               data=payload, return_value=len(payload)))
        if data is None:
            rule = dict(exists=False)
        elif op=='mkdir':
            rule = dict(exists=True,type='dir')
        else:
            rule = dict(exists=True,type='file',size=len(data),
                        sha256=hashlib.sha256(data.encode()).hexdigest())
        states.append({'/probe':rule})

    if name=='mkdir':
        step('mkdir','','')
    else:
        step('create','','')
        data = 'a'*(511 if name=='append' else 3)
        step('write',data,data)
        if name=='append':
            step('write','bc',data+'bc')
        if name=='overwrite':
            step('write','new','new')
        if name=='unlink':
            step('unlink','',None)
        if name=='reuse':
            for i in range(20):
                data+='x'
                step('write','x',data)
    return (dict(schema=1,scenario=name,base_image_sha256=digest,operations=operations,
                 allowed_states_file=name+'.expect.json'),dict(schema=1,allowed_states=states))


if __name__=='__main__':
    p = argparse.ArgumentParser()
    p.add_argument('--base',type=Path,required=True)
    p.add_argument('--out',type=Path,required=True)
    a = p.parse_args()
    a.out.mkdir(parents=True)
    digest = sha(a.base)
    for name in NAMES:
        w,expected = scenario(name,digest)
        save(a.out/(name+'.json'),w)
        save(a.out/w['allowed_states_file'],expected)
