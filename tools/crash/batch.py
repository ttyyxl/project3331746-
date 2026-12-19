"""Run each sample on an exclusive copy. Keep failures in the denominator."""
import argparse
import base64
import subprocess as sp
import sys
import time
import uuid
from pathlib import Path
from core import write_image, verify_disk, boot, check, load, parse, prefixes, save, sha

STATUSES = 'PASS STRUCT_FAIL SEMANTIC_FAIL RECOVERY_FAIL TIMEOUT TRACE_INVALID ENV_ERROR IO_UNCERTAIN'.split()


def verdict(code, report):
    if code not in (0,1,3,4):
        return 'ENV_ERROR'
    if code in (3,4):
        return 'RECOVERY_FAIL'
    if code == 0 and report.get('structural_ok') is not True:
        return 'ENV_ERROR'
    if report.get('structural_ok') is False:
        return 'STRUCT_FAIL'
    if report.get('structural_ok') is not True or report.get('semantic_checked') is not True:
        return 'ENV_ERROR'
    if code == 1 and report.get('semantic_ok') is False:
        return 'SEMANTIC_FAIL'
    return 'PASS' if code == 0 and report.get('semantic_ok') is True else 'ENV_ERROR'


def recovery(events):
    kinds = [e['event'] for e in events]
    check(kinds.count('RECOVERY_BEGIN') == kinds.count('RECOVERY_END') == 1, 'missing recovery')
    check(kinds[1]=='RECOVERY_BEGIN' and kinds[-2]=='RECOVERY_END', 'recovery order')
    for e in events[2:-2]:
        check(e['event'] in ('WRITE_OK','MODEL_FENCE','FLUSH_OK'), 'non-recovery event')
        if e['event']=='WRITE_OK':
            check(e['phase'] in ('RECOVERY_HOME','RECOVERY_CLEAR'), 'ordinary write')
    end = events[-2]
    # A failed recovery may legitimately stop midway. For a successful
    # replay V1 requires unique home blocks, fence, clear and final fence.
    check(type(end.get('result')) is int, 'missing recovery result')
    if end['result'] == 0:
        check(type(end.get('replayed_blocks')) is int, 'missing replay count')
        state = events[1]['commit_state']
        writes = [e for e in events if e['event']=='WRITE_OK']
        if state=='empty':
            check(not events[2:-2] and end['replayed_blocks']==0,'empty commit replayed')
        else:
            check(state=='valid' and 2<=len(writes)<=17,'invalid replay size')
            homes, clear = writes[:-1], writes[-1]
            check(clear['phase']=='RECOVERY_CLEAR' and clear['block']==2,'missing commit clear')
            check(all(e['phase']=='RECOVERY_HOME' and 20<=e['block']<32768 for e in homes)
                  and len({e['block'] for e in homes})==len(homes)==end['replayed_blocks'],
                  'home ownership or count')
            txn = clear.get('txn_id')
            check(type(txn) is int and txn > 0 and
                  all(e.get('txn_id') == txn for e in homes), 'recovery transaction')
            check(isinstance(clear.get('data_b64'), str), 'missing commit clear data')
            check(base64.b64decode(clear['data_b64'], validate=True) == bytes(512),
                  'nonzero commit clear')
            phases = [e.get('phase',e['event']) for e in events[2:-2]]
            check(phases == ['RECOVERY_HOME']*len(homes) +
                  ['MODEL_FENCE','RECOVERY_CLEAR','MODEL_FENCE'], 'recovery fence order')
    return end


def sample(folder, image, digest, expected, m, k, count):
    folder.mkdir(parents=True)
    start = time.monotonic()
    result = dict(scenario=m['scenario'], cut_index=k, successful_writes_total=count,
                  input_image_sha256=digest, recovered_image_sha256=None, recovery_boot_id=None,
                  recovery_exit=None, fsck_exit=None, structural_ok=None, semantic_ok=None,
                  status='ENV_ERROR', artifact_paths={}, duration_ms=0)
    disk = folder/'recovered.img'
    try:
        kernel = Path(m['kernel'])
        check(sha(kernel)==m['kernel_sha256'], 'kernel changed')
        data = image.read_bytes()
        write_image(folder/'input.img', data)
        check(sha(folder/'input.img')==digest,'cut changed')
        write_image(disk, data)
        del data
        save(folder/'expect.json',expected)
        result['status']='TRACE_INVALID'
        events,writes = boot(folder,kernel,disk,m['mode'],m['scenario'],m['workload_sha256'],
                             'recovery-only',m['run_id'])
        verify_disk(folder/'input.img',writes,disk)
        if any(e.get('phase')=='RECOVERY_CLEAR' for e in events):
            check(writes and writes[-1]==(2,bytes(512)), 'commit not zeroed')
        result['status']='RECOVERY_FAIL'
        end = recovery(events)
        check(end['result']==0,'recovery failed')
        check(events[1]['commit_state'] in ('valid','empty') and
              end['replayed_blocks']==sum(e.get('phase')=='RECOVERY_HOME' for e in events),
              'recovery counters')
        result.update(recovery_writes=len(writes),replayed_blocks=end['replayed_blocks'],
                      trace_sha256=sha(folder/'trace.txt'),expected_sha256=sha(folder/'expect.json'))
        result['status']='ENV_ERROR'
        before_check = sha(disk)
        cmd = [sys.executable,m['fsck'],'--image',str(disk),'--expect',str(folder/'expect.json'),
               '--json',str(folder/'fsck.json')]
        save(folder/'checker.json',cmd)
        with (folder/'fsck.txt').open('xb') as log:
            code = sp.call(cmd, stdout=log, stderr=sp.STDOUT,timeout=max(0,120-time.monotonic()+start))
        result['fsck_exit']=code
        report = load(folder/'fsck.json')
        check(report.get('image_sha256')==sha(disk)==before_check,'fsck image mismatch')
        if code==0:
            check(report.get('schema')==report.get('disk_version')==1 and
                  report.get('structural_checked') is True and report.get('needs_recovery') is False
                  and not report.get('errors'),'incomplete fsck')
        result.update(structural_ok=report.get('structural_ok'), semantic_ok=report.get('semantic_ok'),
                      status=verdict(code,report))
        if 'parent_sha256' in m:
            result['idempotent'] = sha(disk)==m['parent_sha256']
            if (not result['idempotent'] or m.get('parent_status')!='PASS') and result['status']=='PASS':
                result.update(status='SEMANTIC_FAIL',detail='parent failed or second recovery diverged')
    except (TimeoutError,sp.TimeoutExpired):
        result['status']='TIMEOUT'
    except (OSError,sp.CalledProcessError) as e:
        result.update(status='ENV_ERROR',detail=str(e))
    except (KeyError,ValueError,TypeError,AttributeError,IndexError) as e:
        result['detail']=str(e)
        if str(e)=='WRITE_ERROR':
            result['status']='IO_UNCERTAIN'
    finally:
        if disk.exists():
            result['recovered_image_sha256']=sha(disk)
        if (folder/'manifest.json').exists():
            try:
                launch = load(folder/'manifest.json')
                result.update(recovery_boot_id=launch['boot_id'], recovery_exit=launch['qemu_exit'])
            except (OSError,KeyError,TypeError,ValueError) as exc:
                result.update(status='ENV_ERROR',detail=str(exc))
        if result['status']=='PASS' and not m.get('host_fixture') and not result['recovery_boot_id']:
            result.update(status='ENV_ERROR',detail='missing recovery boot')
        if time.monotonic()-start > 120:
            result['status']='TIMEOUT'
        result.update(duration_ms=int(1000*(time.monotonic()-start)),
                      artifact_paths={f.name:str(f) for f in folder.iterdir()})
        save(folder/'result.json',result)
    return result['status']


def oracle(events, states, mode):
    """One externally defined whole state per committed transaction prefix."""
    markers = [e for e in events if e.get('phase')=='LOG_COMMIT' and e['event']=='WRITE_OK']
    n = sum(e['event']=='WRITE_OK' for e in events)
    if mode=='no-log':
        check(not markers and n>0,'wrong mode or no writes')
        boundaries = [e['after_write_index'] for e in events if e['event']=='OP_END']
        check(len(boundaries)==len(states)-1 and boundaries[-1]==n and
              all(a<b for a,b in zip([0]+boundaries,boundaries)), 'operation boundaries')
        decisions = []
        for k in range(n+1):
            completed = sum(b<=k for b in boundaries)
            # At a completed operation only that state is valid. While writing
            # the next operation, allow either whole state, never mixed fields.
            width = 1 if k==0 or k in boundaries else 2
            decisions.append(dict(schema=1,allowed_states=states[completed:completed+width]))
        return decisions
    check(len(states)==len(markers)+1 and markers,'transaction count')
    check([e['txn_id'] for e in markers]==[e['txn_id'] for e in events if e['event']=='TX_COMMITTED'],
          'unconfirmed commits')
    return [dict(schema=1,allowed_states=[states[sum(e['write_index']<=k for e in markers)]])
            for k in range(n+1)]


def execute(out, cuts, m, expectations):
    info = load(cuts/'cuts.json')
    count = len(info['images'])-1
    check(len(expectations)==count+1,'expectations')
    out.mkdir(parents=True)
    m = dict(m, run_id=uuid.uuid4().hex, requested=count+1, base_image_sha256=info['base_image_sha256'])
    save(out/'manifest.json',m)
    statuses = []
    for k,digest in enumerate(info['images']):
        folder = out/m['run_id']/m['scenario']/f'cut-{k}'
        status = sample(folder,cuts/f'cut-{k}.img',digest,expectations[k],m,k,count)
        statuses.append(status)
        print(folder,status,flush=True)
    return statuses


def main(second=False):
    p = argparse.ArgumentParser()
    for key in (['run','out'] if second else ['cuts','kernel','expect','out']):
        p.add_argument('--'+key,required=True,type=Path)
    p.add_argument('--fsck',type=Path,default=Path('tools/fsck/main.py'))
    a = p.parse_args()
    try:
        if second:
            m = load(a.run/'manifest.json')
            check(type(m['requested']) is int and m['requested']>0,'empty parent run')
            a.out.mkdir(parents=True)
            statuses = []
            for k in range(m['requested']):
                parent = a.run/m['run_id']/m['scenario']/f'cut-{k}'
                sub = a.out/f'original-{k}'
                try:
                    r = load(parent/'result.json')
                    check(r['cut_index']==k and r['scenario']==m['scenario'],'parent identity')
                    check(type(r.get('recovery_writes')) is int and r['recovery_writes']>=0,
                          'no recovery trace')
                    check(sha(parent/'trace.txt')==r['trace_sha256'] and
                          sha(parent/'expect.json')==r['expected_sha256'],'parent changed')
                    prefixes(parent/'input.img',parent/'trace.txt',sub/'cuts',r['input_image_sha256'])
                    final = r['recovered_image_sha256']
                    check(sha(parent/'recovered.img')==final and
                          load(sub/'cuts'/'cuts.json')['images'][-1]==final,'recovered disk changed')
                    child = dict(m,parent_sha256=final,original_cut=k,parent_status=r['status'])
                    statuses.extend(execute(sub/'results',sub/'cuts',child,
                                    [load(parent/'expect.json')]*(r['recovery_writes']+1)))
                except (ValueError,KeyError,OSError,TypeError,IndexError,AttributeError) as e:
                    sub.mkdir(exist_ok=True)
                    save(sub/'blocked.json',dict(cut=k,detail=str(e)))
                    statuses.append('TRACE_INVALID')
            participating = list(a.out.glob('original-*/results/manifest.json'))
            results = [load(f) for f in a.out.rglob('result.json')]
            save(a.out/'second.json',dict(original=m['requested'],participating=len(participating),
                 blocked=len(list(a.out.rglob('blocked.json'))),
                 prefixes=sum(load(f)['requested'] for f in participating),
                 executed=sum(r['recovery_boot_id'] is not None for r in results),
                 results=len(results),matched=sum(r.get('idempotent') is True for r in results)))
        else:
            m = load(a.cuts/'capture.json')
            info = load(a.cuts/'cuts.json')
            check(m['disk_version']==1 and sha(a.kernel)==m['kernel_sha256'],'need same V1 kernel')
            check(sha(a.cuts/'trace.txt')==info['trace_sha256']==m['trace_sha256'],'trace changed')
            check(sha(a.expect)==m['expected_sha256'],'oracle changed')
            events,_ = parse(a.cuts/'trace.txt',(m['run_id'],m['boot_id']))
            check(info['images'][0]==m['base_image_sha256'] and
                  info['images'][-1]==m['final_sha256'],'prefix endpoints')
            m.update(kernel=str(a.kernel.resolve()),fsck=str(a.fsck.resolve()))
            expectations = oracle(events,load(a.expect)['allowed_states'],m['mode'])
            statuses = execute(a.out,a.cuts,m,expectations)
        if 'ENV_ERROR' in statuses:
            return 2
        return int(not statuses or bool(m.get('host_fixture')) or any(s!='PASS' for s in statuses))
    except (ValueError,KeyError,TypeError,OSError,IndexError,AttributeError) as e:
        p.error(str(e))
