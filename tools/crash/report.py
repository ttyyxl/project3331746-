"""Account for all requested cases, including absent or malformed results."""
import argparse
import csv
from pathlib import Path
from batch import STATUSES, load, save
from core import check


def summarize(root, output):
    runs = []
    for path in root.rglob('manifest.json'):
        manifest = load(path)
        if 'requested' in manifest:
            check(type(manifest['requested']) is int and manifest['requested']>0,'case count')
            runs.append((path.parent,manifest))
    blocked = [str(f.relative_to(root)) for f in root.rglob('blocked.json')]
    check(runs or blocked,'no runs')
    counts = dict.fromkeys(STATUSES,0)
    rows = [['mode','scenario','case','status','ms','recovery_writes','idempotent','detail']]
    primary = again = executed = compared = matched = 0
    for folder,m in sorted(runs):
        second = 'original_cut' in m
        if second:
            again += m['requested']
        else:
            primary += m['requested']
        for k in range(m['requested']):
            file = folder/m['run_id']/m['scenario']/f'cut-{k}'/'result.json'
            try:
                r = load(file)
                check(r['status'] in STATUSES,'unknown status')
                if r['status']=='PASS':
                    check(r['cut_index']==k and r['scenario']==m['scenario'] and
                          r['structural_ok'] is True and r['semantic_ok'] is True and
                          r['fsck_exit']==0 and (not second or r['idempotent'] is True),
                          'unverified PASS')
            except (OSError,ValueError,TypeError,KeyError) as e:
                r = dict(status='ENV_ERROR',detail=str(e))
            counts[r['status']] += 1
            executed += bool(r.get('recovery_boot_id'))
            compared += 'idempotent' in r
            matched += r.get('idempotent') is True
            rows.append([m['mode'],m['scenario'],str(file.relative_to(root)),r['status'],
                         r.get('duration_ms'),r.get('recovery_writes'),r.get('idempotent'),r.get('detail')])
    output.mkdir(parents=True)
    total = sum(counts.values())
    save(output/'summary.json',dict(counts=counts,total=total,blocked_parents=len(blocked),
         blocked_records=blocked,original=primary,participating=sum('original_cut' in m for _,m in runs),
         second_prefixes=again,boots=executed,compared=compared,matched=matched,
         denominator=total-counts['IO_UNCERTAIN']))
    with (output/'cases.csv').open('x',newline='') as stream:
        csv.writer(stream,lineterminator="\n").writerows(rows)
    print(counts)
    return 2 if counts['ENV_ERROR'] else int(bool(blocked) or counts['PASS']!=total)


if __name__=='__main__':
    p = argparse.ArgumentParser()
    p.add_argument('--input',required=True,type=Path)
    p.add_argument('--output',required=True,type=Path)
    a = p.parse_args()
    try:
        raise SystemExit(summarize(a.input,a.output))
    except (OSError,KeyError,ValueError,TypeError) as e:
        p.error(str(e))
