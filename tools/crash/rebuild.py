import argparse
from pathlib import Path
from core import prefixes, load, check, sha

p = argparse.ArgumentParser()
for arg in ('base','trace','out'):
    p.add_argument('--'+arg,type=Path,required=True)
p.add_argument('--all',action='store_true',required=True)
a = p.parse_args()
try:
    m = load(a.trace.parent/'manifest.json')
    receipt = load(a.trace.parent/'complete.json')
    check(receipt['trace_sha256']==sha(a.trace) and
          receipt['manifest_sha256']==sha(a.trace.parent/'manifest.json'), 'capture changed')
    m.update(receipt)
    prefixes(a.base,a.trace,a.out,m['base_image_sha256'],m['disk_version'])
    check(load(a.out/'cuts.json')['images'][-1]==receipt['final_sha256'],'final prefix')
    from core import save
    save(a.out/"capture.json",m)
except OSError as exc:
    p.error(str(exc))
except (ValueError,KeyError,TypeError,AttributeError) as exc:
    raise SystemExit(str(exc))
