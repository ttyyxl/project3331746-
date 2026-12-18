import argparse
import re
import shutil
import uuid
from pathlib import Path
from scenarios import scenario
from core import metrics, verify_disk, validate_ops, boot, check, load, sha, SIZE, save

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
    if w['scenario']!='block-probe':
        from scenarios import NAMES
        check(w['scenario'] in NAMES,'unknown scenario')
        spec, oracle = scenario(w['scenario'],w['base_image_sha256'])
        check(w==spec and load(a.workload.parent/spec['allowed_states_file'])==oracle,'scenario mismatch')
    a.out.mkdir(parents=True)
    image = a.out/'disk.img'
    shutil.copyfile(a.base,image)
    shutil.copyfile(a.workload,a.out/'workload.json')
    events, writes = boot(a.out,a.kernel,image,a.mode,w['scenario'],sha(a.workload),
                          'workload',uuid.uuid4().hex)
    verify_disk(a.base, writes, image)
    if w['scenario']!='block-probe':
        validate_ops(events,w,a.mode)
    else:
        check(not w['operations'] and writes,'probe')
    save(a.out/'metrics.json',metrics(events))
    receipt = dict(final_sha256=sha(image),trace_sha256=sha(a.out/'trace.txt'), manifest_sha256=sha(a.out/'manifest.json'))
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
