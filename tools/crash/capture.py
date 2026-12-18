import argparse
import re
import shutil
import uuid
from pathlib import Path
from core import boot, check, load, sha, SIZE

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
    check([(e['op_id'],e['op']) for e in events if e['event']=='OP_BEGIN'] ==
          [(op['op_id'],op['op']) for op in w['operations']], 'workload')
    check([(e['op_id'],e['return_value']) for e in events if e['event']=='OP_END'] ==
          [(op['op_id'],op['return_value']) for op in w['operations']], 'returns')
    print('capture writes',len(writes))
except OSError as exc:
    p.error(str(exc))
except (TimeoutError,ValueError,KeyError,TypeError,AttributeError) as exc:
    raise SystemExit(str(exc))
