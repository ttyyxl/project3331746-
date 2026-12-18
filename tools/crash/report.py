import argparse
from pathlib import Path
from batch import STATUSES, load, save

p = argparse.ArgumentParser()
p.add_argument('--input',required=True,type=Path)
p.add_argument('--output',required=True,type=Path)
a = p.parse_args()
try:
    manifests = list(a.input.rglob('manifest.json'))
    runs = [(f.parent,load(f)) for f in manifests if 'requested' in load(f)]
    blocked = len(list(a.input.rglob('blocked.json')))
    if not runs and not blocked:
        p.error('no runs')
    counts = dict.fromkeys(STATUSES,0)
    rows = ['mode,scenario,case,status,ms,recovery_writes']
    for root,m in runs:
        for k in range(m['requested']):
            file = root/m['run_id']/m['scenario']/f'cut-{k}'/'result.json'
            r = load(file) if file.exists() else {'status':'ENV_ERROR'}
            counts[r['status']]+=1
            rows.append(','.join(map(str,[m['mode'],m['scenario'],file.relative_to(a.input),
                         r['status'],r.get('duration_ms',''),r.get('recovery_writes','')])))
    a.output.mkdir(parents=True)
    total = sum(counts.values())
    save(a.output/'summary.json',dict(counts=counts,total=total,blocked_parents=blocked,
                                     denominator=total-counts['IO_UNCERTAIN']))
    (a.output/'cases.csv').write_text('\n'.join(rows)+'\n')
    print(counts)
    raise SystemExit(2 if counts['ENV_ERROR'] else int(blocked>0 or counts['PASS']!=total))
except (OSError,KeyError,ValueError) as e:
    p.error(str(e))
