"""Account for all requested cases, including absent or malformed results."""
import argparse
import csv
from pathlib import Path
from html import escape
from batch import STATUSES, load, save
from core import check, sha, parse, verify_disk
from batch import recovery, verdict


def audit_pass(folder, manifest, result):
    """Re-open local evidence. A result label alone cannot establish recovery."""
    boot = load(folder/'manifest.json')
    check(boot['action']=='recovery-only' and boot['disk_version']==1 and
          boot['kernel_sha256']==manifest['kernel_sha256'] and
          boot['scenario']==manifest['scenario'] and boot['mode']==manifest['mode'] and
          boot['run_id']==manifest['run_id'] and boot['boot_id']==result['recovery_boot_id']
          and boot['qemu_exit']==result['recovery_exit'] in (0,-15),'boot evidence')
    trace = folder/'trace.txt'
    check(sha(trace)==result['trace_sha256'],'trace hash')
    events,writes = parse(trace,(boot['run_id'],boot['boot_id']))
    check(recovery(events)['result']==0 and len(writes)==result['recovery_writes'],'recovery trace')
    if writes:
        check(writes[-1]==(2,bytes(512)),'commit not zeroed')
    base,disk = folder/'input.img',folder/'recovered.img'
    check(sha(base)==result['input_image_sha256']==boot['base_image_sha256'],'input hash')
    verify_disk(base,writes,disk)
    check(sha(folder/'expect.json')==result['expected_sha256'],'expectation hash')
    report = load(folder/'fsck.json')
    check(sha(disk)==report['image_sha256']==result['recovered_image_sha256'] and
          report['schema']==report['disk_version']==1 and report['structural_checked'] is True
          and report['needs_recovery'] is False and not report['errors'] and
          verdict(result['fsck_exit'],report)=='PASS','checker evidence')
    if 'original_cut' in manifest:
        check(result['recovered_image_sha256']==manifest['parent_sha256'] and
              manifest['parent_status']=='PASS','parent failed or diverged')



def summarize(root, output):
    runs = []
    for path in root.rglob('manifest.json'):
        manifest = load(path)
        if 'requested' in manifest:
            check(type(manifest['requested']) is int and manifest['requested']>0,'case count')
            runs.append((path.parent,manifest))
    blocked = [str(f.relative_to(root)) for f in root.rglob('blocked.json')]
    incomplete = []
    failed_steps = []
    for plan in root.rglob('plan.json'):
        names = load(plan)['scenarios']
        check(names and len(set(names))==len(names),'invalid suite plan')
        for mode in ('no-log','log'):
            for name in names:
                case = plan.parent/mode/name
                try:
                    for step in ['capture','rebuild','run'] + (['recovery_again'] if mode=='log' else []):
                        code = load(case/(step+'.json'))['exit']
                        check(type(code) is int and code in (0,1),step+' environment error')
                        if code:
                            failed_steps.append(str((case/step).relative_to(root)))
                    n = load(case/'results/manifest.json')['requested']
                    if mode=='log':
                        stats = load(case/'second/second.json')
                        check(stats['original']==stats['participating']==n,'missing parents')
                        for k in range(n):
                            child = case/'second'/f'original-{k}'/'results/manifest.json'
                            check(load(child)['original_cut']==k,'wrong parent')
                except (OSError,KeyError,TypeError,ValueError) as exc:
                    incomplete.append(dict(case=str(case.relative_to(root)),detail=str(exc)))
    check(runs or blocked or incomplete,'no runs')
    counts = dict.fromkeys(STATUSES,0)
    fixtures = dict.fromkeys(STATUSES,0)
    rows = [['source','mode','scenario','case','status','ms','recovery_writes','idempotent','detail']]
    groups = {}
    primary = again = executed = compared = matched = 0
    for folder,m in sorted(runs):
        second = 'original_cut' in m
        fixture = m.get('host_fixture') is True
        if not fixture:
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
                    if not fixture:
                        audit_pass(file.parent,m,r)
            except (OSError,ValueError,TypeError,KeyError,IndexError,AttributeError) as e:
                r = dict(status='ENV_ERROR',detail=str(e))
            rows.append(['host_fixture' if fixture else 'guest',m['mode'],m['scenario'],
                         str(file.relative_to(root)),r['status'],r.get('duration_ms'),
                         r.get('recovery_writes'),r.get('idempotent'),r.get('detail')])
            if fixture:
                fixtures[r['status']]+=1
                continue
            counts[r['status']] += 1
            stage = 'second' if second else 'original'
            group = groups.setdefault((m['mode'],m['scenario'],stage),dict.fromkeys(STATUSES,0))
            group[r['status']] += 1
            executed += bool(r.get('recovery_boot_id'))
            compared += 'idempotent' in r
            matched += r.get('idempotent') is True
    output.mkdir(parents=True)
    total = sum(counts.values())
    save(output/'summary.json',dict(counts=counts,fixtures=fixtures,total=total,blocked_parents=len(blocked),
         failed_steps=failed_steps,incomplete_suites=incomplete,blocked_records=blocked,original=primary,participating=sum('original_cut' in m and not m.get('host_fixture') for _,m in runs),
         second_prefixes=again,boots=executed,compared=compared,matched=matched,
         denominator=total-counts['IO_UNCERTAIN']))
    with (output/'cases.csv').open('x',newline='') as stream:
        csv.writer(stream,lineterminator="\n").writerows(rows)
    with (output/'comparison.csv').open('x',newline='') as stream:
        writer = csv.writer(stream,lineterminator="\n")
        writer.writerow(['mode','scenario','stage','total','denominator',*STATUSES])
        for key, group in sorted(groups.items()):
            size = sum(group.values())
            writer.writerow([*key,size,size-group['IO_UNCERTAIN'],*group.values()])
    # Static comparison uses the same audited groups as CSV. No boot is not a pass.
    with (output/'comparison.html').open('x') as page:
        page.write('<!doctype html><meta charset="utf-8"><title>Recovery results</title>'
                   '<h1>Guest recovery results</h1>'
                   '<p>PASS / eligible cases. IO_UNCERTAIN excluded. See summary.json for '
                   'blocked cases and Host fixtures.</p>')
        if not groups:
            page.write('<p>No guest cases recorded.</p>')
        for key, group in sorted(groups.items()):
            eligible = sum(group.values()) - group['IO_UNCERTAIN']
            passed = group['PASS']
            page.write('<p>'+escape(' / '.join(key))+' ')
            if eligible:
                page.write(f'<meter min="0" max="{eligible}" value="{passed}"></meter> '
                           f'{passed}/{eligible}')
            else:
                page.write('N/A')
            page.write('</p>')
    print(counts)
    return 2 if counts['ENV_ERROR'] or incomplete else int(bool(blocked or failed_steps) or not total or counts['PASS']!=total or any(fixtures.values()))


if __name__=='__main__':
    p = argparse.ArgumentParser()
    p.add_argument('--input',required=True,type=Path)
    p.add_argument('--output',required=True,type=Path)
    a = p.parse_args()
    try:
        raise SystemExit(summarize(a.input,a.output))
    except (OSError,KeyError,ValueError,TypeError) as e:
        p.error(str(e))
