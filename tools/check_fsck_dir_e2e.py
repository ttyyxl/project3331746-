"""A4-05C: exercise F08-F10 through the actual fsck CLI on temporary images."""
from datetime import datetime, timezone
from pathlib import Path
import hashlib
import json
import struct
import subprocess
import sys
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / 'tools/fsck/main.py'


def sha(data):
    return hashlib.sha256(data).hexdigest()


def fixture():
    buf = bytearray(16777216)
    struct.pack_into('<16I',buf,512,0x4c495448,1,512,32768,256,20,32,52,8,60,2,3,4,16,1,0)
    struct.pack_into('<I',buf,1020,zlib.crc32(buf[512:1024]))
    buf[52*512:52*512+8] = ((1<<62)-1).to_bytes(8,'little')
    for i,kind,size,b in [(1,2,96,60),(2,2,96,61),(3,1,0,0)]:
        struct.pack_into('<HHII',buf,20*512+i*64,kind,1,size,b)
    for b,i,t,n in [(60,1,2,b'sub'),(61,2,3,b'file')]:
        struct.pack_into('<I28sI28sI28s',buf,b*512,i,b'.',1,b'..',t,n)
    return buf


def cases():
    base = fixture()
    root, sub = 60*512, 61*512
    ri, si, fi = 20*512+64, 20*512+128, 20*512+192
    yield 'valid-nested',base,None
    tests = [
        ('bad-dot',root,'I',2,('F08','dot',1)),
        ('bad-parent',sub+32,'I',3,('F08','dotdot',2)),
        ('missing-nul',sub+68,'28s',b'x'*28,('F08','name',2)),
        ('slash',sub+68,'28s',b'x/y',('F08','name',2)),
        ('duplicate-name',sub+68,'28s',b'.',('F08','duplicate_name',2)),
        ('dirty-slot',sub+64,'I',0,('F08','empty_slot',2)),
        ('free-target',sub+64,'I',4,('F08','target',2)),
        ('orphan-file',sub+64,'32s',b'',('F09','unreachable',3)),
        ('root-nlink',ri+2,'H',2,('F10','nlink',1)),
        ('file-nlink',fi+2,'H',0,('F10','nlink',3)),
    ]
    for name,off,fmt,value,expected in tests:
        buf = base.copy()
        struct.pack_into('<'+fmt,buf,off,value)
        yield name,buf,expected
    for name,target,err in [('directory-alias',2,('F09','multiple_parents',2)),('file-alias',3,('F10','ordinary_references',3))]:
        buf = base.copy()
        struct.pack_into('<I',buf,ri+4,128)
        struct.pack_into('<I28s',buf,root+96,target,b'alias')
        yield name,buf,err
    buf = base.copy()
    struct.pack_into('<I',buf,si+4,128)
    struct.pack_into('<I28s',buf,sub+96,1,b'back')
    yield 'root-parent-conflict',buf,('F08','dotdot',1)

    # Root points to itself through an ordinary name.
    # Its dotdot remains valid, allowing F09 to inspect the cycle.
    buf = base.copy()
    struct.pack_into('<I',buf,ri+4,128)
    struct.pack_into('<I28s',buf,root+96,1,b'back')
    yield 'root-cycle',buf,('F09','cycle',1)
    buf = base.copy()
    buf[52*512+7] &= ~16
    struct.pack_into('<I',buf,root,2)
    yield 'allocation-gate',buf,('F05','direct[0]',1)


def main():
    out = ROOT/'build'/datetime.now(timezone.utc).strftime('fsck-dir-e2e-check-%Y%m%dT%H%M%S%fZ')
    out.mkdir(parents=True)
    print('Logs:',out,flush=True)
    results, commands = [], []
    def save(key,val):
        (out/(key+'.json')).write_text(json.dumps(val,indent=2)+chr(10))
    name='setup'
    try:
        files=sorted(MAIN.parent.glob('*.py'))+[Path(__file__).resolve()]
        save('manifest',dict(baseline=subprocess.check_output(['git','rev-parse','HEAD'],cwd=ROOT,text=True).strip(),source_sha256={str(p.relative_to(ROOT)):sha(p.read_bytes()) for p in files}))
        with tempfile.TemporaryDirectory(dir=out) as temp:
            img=Path(temp)/'fixture.img'
            for name,buf,want in cases():
                img.write_bytes(buf)
                digest=sha(buf)
                path=out/(name+'.json')
                cmd=[sys.executable,'-B',str(MAIN),'--image',str(img),'--json',str(path)]
                commands.append(cmd)
                save('commands',commands)
                r=subprocess.run(cmd,cwd=ROOT,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=30)
                (out/(name+'.log')).write_bytes(r.stdout)
                if r.returncode != (1 if want else 0):
                    raise ValueError((name,r.returncode,r.stdout))
                report=json.loads(path.read_text())
                if sha(img.read_bytes())!=digest or report['image_sha256']!=digest:
                    raise ValueError('input hash mismatch')
                got=[(e['code'],e.get('field'),e.get('inode')) for e in report['errors']]
                if want and (want not in got or any(x[0]!=want[0] for x in got)) or not want and got:
                    raise ValueError((name,want,got))
                n={'F05':0,'F08':1,'F09':2,'F10':3}[want[0]] if want else 3
                stages=['directory_slots','directory_reachability','single_name_ownership']
                if [x for x in report['checks_completed'] if x in stages]!=stages[:n]:
                    raise ValueError(('wrong scan order',report['checks_completed']))
                if report['status']!=('INVALID' if want else 'STRUCTURAL_OK') or report['semantic_ok'] is not None or report['structural_ok'] is not (not want) or report['semantic_checked']:
                    raise ValueError('unexpected verdict')
                results.append({'case':name,'pass':True,'input_unchanged':True,'image_sha256':digest,'returncode':r.returncode})
                save('results',results)
                print('PASS',name,flush=True)
        if len({x['case'] for x in results})!=16:
            raise ValueError('case count')
        save('summary',dict(result='PASS',cases=len(results),scope='A4-05C synthetic directory CLI checks; no semantic verdict'))
        print('Directory CLI regression: ALL PASS')
    except Exception as e:
        save('summary',dict(result='FAIL_OR_ENV_ERROR',case=name,completed=len(results),error=str(e)))
        raise


if __name__=='__main__':
    main()
