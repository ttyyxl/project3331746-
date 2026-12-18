import argparse
import re
import shutil
import uuid
from pathlib import Path
from core import boot, check, load, sha, SIZE, save

p = argparse.ArgumentParser()
for arg in ('base','workload','out'):
    p.add_argument('--'+arg, type=Path, required=True)
p.add_argument('--kernel', type=Path, default=Path('build/kernel.elf'))
p.add_argument('--mode',choices=['log','no-log'], default='log')
a = p.parse_args()
try:
    w = load(a.workload)
    check(w['schema']==1 and re.fullmatch('[a-zA-Z0-9_-]+',w['scenario']), 'scenario')
    check(a.base.stat().st_size == SIZE and sha(a.base)==w['base_image_sha256'], 'base')
    a.out.mkdir(parents=True)
    image = a.out/'disk.img'
    shutil.copyfile(a.base,image)
    shutil.copyfile(a.workload,a.out/'workload.json')
    events, writes = boot(a.out,a.kernel,image,a.mode,w['scenario'],sha(a.workload),
                          'workload',uuid.uuid4().hex)
    ops = [e for e in events if e['event'] in ('OP_BEGIN','OP_END')]
    check(len(ops)==2*len(w['operations']), 'operation count')
    for i, spec in enumerate(w['operations']):
        begin,end = ops[2*i:2*i+2]
        check(begin['event']=='OP_BEGIN' and end['event']=='OP_END'
              and begin['op_id']==end['op_id']==spec['op_id']
              and begin['op']==spec['op'], 'workload')
        ret = end['return_value']
        check(ret>=0 if spec['op']=='create' else ret==spec['return_value'], 'return')
    check(w['operations'] or w['scenario']=='block-probe', 'empty workload')
    receipt = dict(trace_sha256=sha(a.out/'trace.txt'), manifest_sha256=sha(a.out/'manifest.json'))
    if w['operations']:
        expected = a.workload.parent/w['allowed_states_file']
        shutil.copyfile(expected,a.out/'expected.json')
        receipt['expected_sha256']=sha(a.out/'expected.json')
    save(a.out/'complete.json',receipt)
    print('capture writes',len(writes))
except TimeoutError:
    raise SystemExit("TIMEOUT")
except OSError as exc:
    p.error(str(exc))
except (TimeoutError,ValueError,KeyError,TypeError,AttributeError) as exc:
    raise SystemExit(str(exc))
