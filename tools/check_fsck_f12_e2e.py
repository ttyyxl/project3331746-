"""A4-06E: exercise F12 through the real fsck CLI using synthetic V1 images."""
from datetime import datetime, timezone
from pathlib import Path
import hashlib
import json
import struct
import subprocess
import sys
import tempfile

from check_fsck_e2e import base_image, cases, mark, put

ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / 'tools/fsck/main.py'
OUT = ROOT / 'build' / datetime.now(timezone.utc).strftime('fsck-f12-e2e-check-%Y%m%dT%H%M%S%fZ')
DATA = bytes(range(256))*16 + b'X'


def sha(b):
    return hashlib.sha256(b).hexdigest()


def save(name, obj):
    (OUT / (name+'.json')).write_text(json.dumps(obj, indent=2)+'\n', encoding='utf8')


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def fixture():
    b = base_image()
    start = 20*512
    put(b, start+68, 128)
    struct.pack_into('<I28sI28s', b, 60*512+64, 2,b'a',3,b'b')
    blocks = [66,61,68,65,64,63,62,67,70]
    struct.pack_into('<HHI8II', b, start+128, 1,1,len(DATA),*blocks[:8],69)
    struct.pack_into('<HHI', b, start+192, 1,1,0)
    mark(b,69)
    put(b,69*512,70)
    for i,block in enumerate(blocks):
        mark(b,block)
        b[block*512:(block+1)*512] = DATA[i*512:i*512+512].ljust(512,b'!')
    return b


def file(raw):
    return dict(type='file',exists=True,size=len(raw),sha256=sha(raw))


def spec(*states):
    return json.dumps(dict(schema=1, allowed_states=states)).encode()


def tests():
    b = fixture()
    gone = dict(exists=False)
    directory = dict(exists=True,type='dir')
    a = file(DATA)
    empty = file(b'')
    exact = spec({'/':directory,'/a':a,'/b':empty,'/gone':gone})
    yield 'structure-only', b,None,0,'STRUCTURAL_OK',None
    yield 'exact', b,exact,0,'PASS',0
    yield 'second-state', b,spec({'/a':gone},{'/a':a}),0,'PASS',1
    yield 'mixed', b,spec({'/a':a,'/b':gone},{'/a':gone,'/b':empty}),1,'SEMANTIC_MISMATCH',['/b','/a']
    for name,path,rule in [('hash','/a',dict(a,sha256='0'*64)),('size','/a',dict(a,size=4096)),
                           ('missing','/gone',empty),('unexpected','/b',gone),('wrong-kind','/a',directory),
                           ('nondir','/a/x',gone)]:
        yield name,b,spec({path:rule}),1,'SEMANTIC_MISMATCH',[path]
    for name,offset in [('direct',66*512+1),('indirect',70*512)]:
        bad = b.copy()
        bad[offset] ^= 1
        yield name,bad,exact,1,'SEMANTIC_MISMATCH',['/a']
    b[70*512+1] ^= 1
    yield 'tail',b,exact,0,'PASS',0
    for name,raw in [('malformed',b'{'),('utf8',b'\xff'),('schema',b'{"schema":2,"allowed_states":[{"/a":{"exists":false}}]}')]:
        yield name,b,raw,2,None,None
    gates = {'pending-gate':(3,'RECOVERY_REQUIRED',None),'bad-journal-gate':(4,'CORRUPT_JOURNAL','F02'),
             'bad-super-gate':(1,'INVALID','F01'),'last-leak':(1,'INVALID','F11')}
    for name,buf,_,_ in cases():
        if name in gates:
            yield name,buf,exact,*gates[name]


def verify(r, rc, status, detail, digest, supplied):
    semantic = status in ('PASS','SEMANTIC_MISMATCH')
    valid = semantic or status == 'STRUCTURAL_OK'
    expected = dict(schema=1, status=status, exit_code=rc, image_sha256=digest, disk_version=1,
                    expect_supplied=supplied, structural_checked=rc!=3, needs_recovery=rc==3,
                    structural_ok=None if rc==3 else valid, semantic_checked=semantic,
                    semantic_ok=(rc==0) if semantic else None, matched_state=detail if status=='PASS' else None)
    for key,v in expected.items():
        require(type(r[key]) is type(v) and r[key]==v, (key,r[key],v))
    require(('semantic_expectations' in r['checks_completed']) == semantic,'F12 gate')
    if valid:
        require(r['counts']==dict(allocated_inodes=3,owned_data_blocks=11),r['counts'])
    errors = r['errors']
    if status=='SEMANTIC_MISMATCH':
        require([(e['code'],e['state_index'],e['path']) for e in errors]==[('F12',i,p) for i,p in enumerate(detail)],errors)
        require(all(e['actual']!=e['expected'] and e['message'] for e in errors),errors)
    elif rc in (1,4):
        require([e['code'] for e in errors]==[detail],errors)
    else:
        require(not errors,errors)


def main():
    OUT.mkdir(parents=True)
    print('Logs:',OUT,flush=True)
    results,commands = [],[]
    name = 'setup'
    try:
        paths = sorted(MAIN.parent.glob('*.py'))+[Path(__file__).resolve(),ROOT/'tools/check_fsck_e2e.py']
        save('manifest',dict(baseline=subprocess.check_output(['git','rev-parse','HEAD'],cwd=ROOT,text=True).strip(),
                             source_sha256={p.relative_to(ROOT).as_posix():sha(p.read_bytes()) for p in paths}))
        with tempfile.TemporaryDirectory(dir=OUT) as tmp:
            img = Path(tmp)/'input.img'
            for name,b,raw,rc,status,detail in tests():
                img.write_bytes(b)
                digest = sha(b)
                report = OUT/(name+'.json')
                cmd = [sys.executable,'-B',str(MAIN),'--image',str(img),'--json',str(report)]
                if raw is not None:
                    exp = Path(tmp)/(name+'.json')
                    exp.write_bytes(raw)
                    cmd.extend(['--expect',str(exp)])
                commands.append(cmd)
                save('commands',commands)
                proc = subprocess.run(cmd,cwd=ROOT,capture_output=True,timeout=30)
                (OUT/(name+'.log')).write_bytes(proc.stdout+proc.stderr)
                require(proc.returncode==rc,(name,proc.returncode,proc.stderr))
                require(sha(img.read_bytes())==digest and (raw is None or exp.read_bytes()==raw),'changed input')
                if status is None:
                    require(not report.exists() and b'fsck:' in proc.stderr,'invalid input not rejected cleanly')
                else:
                    verify(json.loads(report.read_text(encoding='utf8')),rc,status,detail,digest,raw is not None)
                results.append({'case':name,'pass':True,'returncode':rc,'input_unchanged':True,
                                'image_sha256':digest,'expect_sha256':sha(raw) if raw is not None else None})
                save('results',results)
                print('PASS',name)
        require(len(results)==len({x['case'] for x in results})==20,'case count')
        save('summary',dict(result='PASS',cases=len(results),scope='F12 CLI synthetic V1 images only'))
        print('F12 CLI regression: ALL PASS')
    except Exception as exc:
        save('summary',dict(result='FAIL',cases=len(results),case=name,error=str(exc)))
        raise


if __name__ == '__main__':
    main()
