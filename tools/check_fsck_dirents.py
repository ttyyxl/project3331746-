"""A4-05A standalone synthetic tests, no disk image required."""
from pathlib import Path
import hashlib, json, struct, subprocess
from datetime import datetime, timezone
from fsck.dirents import check_dirents

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build' / datetime.now(timezone.utc).strftime('fsck-dirents-check-%Y%m%dT%H%M%S%fZ')
OUT.mkdir(parents=True)
results = []


def save(name, obj):
    (OUT / (name+'.json')).write_text(json.dumps(obj, indent=2)+chr(10))


def run(label, edits=(), want=None, slots=3, child=None):
    buf = bytearray(128*512)
    blocks = [60, 90, 67, 103][: (slots+15)//16]
    active = {1:dict(type=2, size=slots*32, data_blocks=blocks), 2:dict(type=1), 255:dict(type=1)}

    def write(b, s, t, n):
        struct.pack_into('<I28s', buf, b*512 + (s%16)*32, t, n)

    write(60, 0, 1, b'.')
    write(60, 1, 1, b'..')
    if child is not None:
        active[3] = dict(type=2, size=64, data_blocks=[70])
        write(60, 2, 3, b'sub')
        write(70, 0, 3, b'.')
        write(70, 1, child, b'..')
    for s,t,n in edits:
        write(blocks[s//16],s,t,n)
    r = dict(status='INCOMPLETE', structural_ok=None, semantic_ok=None, errors=[], checks_completed=[])
    before = hashlib.sha256(buf).hexdigest()
    edges, parents = check_dirents(buf, active, r)
    save(label, r)
    if before != hashlib.sha256(buf).hexdigest() or r['semantic_ok'] is not None:
        raise ValueError(label)
    if want:
        if not any(e['code']=='F08' and e['field']==want for e in r['errors']) or r['status']!='INVALID' or r['structural_ok'] is not False:
            raise ValueError((label,r))
    else:
        if r['errors'] or r['status']!='INCOMPLETE' or r['structural_ok'] is not None:
            raise ValueError((label,r))
        expected = [(n,t,s) for s,t,n in edits if t and 2<=s<slots]
        if child is not None:
            expected = [(b'sub',3,2)]
        if edges[1]!=expected or parents != ({1:1,3:1} if child else {1:1}):
            raise ValueError((label,edges,parents))
    results.append({'case':label,'pass':True,'input_unchanged':True})
    save('results',results)
    print('PASS',label)


if __name__ == '__main__':
    print('Logs:', OUT)
    files = [Path(__file__).resolve(), ROOT/'tools/fsck/dirents.py']
    save('manifest',dict(baseline=subprocess.check_output(['git','rev-parse','HEAD'],cwd=ROOT,text=True).strip(),
                         source_sha256={str(p.relative_to(ROOT)):hashlib.sha256(p.read_bytes()).hexdigest() for p in files}))
    try:
        run('root',slots=2)
        run('empty-slot')
        run('max-name',[(2,255,b'x'*27)])
        run('byte-name',[(2,2,bytes([255]))])
        run('case-sensitive',[(2,2,b'a'),(3,255,b'A')],slots=4)
        run('noncontiguous',[(15,2,b'a'),(16,255,b'b')],slots=17)
        run('slot-63',[(63,2,b'z')],slots=64)
        run('tail-ignored',[(3,99,b'bad')])
        run('child',child=1)
        run('child-self',child=3,want='dotdot')
        run('parent-file',child=2,want='dotdot')
        run('root-other',[(1,3,b'..')],child=1,want='dotdot')
        run('dup-cross',[(2,2,b'a'),(16,255,b'a')],'duplicate_name',17)
        for label,s,t,n,field in [
            ('dirty-empty',2,0,b'a','empty_slot'),('blank',2,2,b'','name'),
            ('no-nul',2,2,b'x'*28,'name'),('slash',2,2,b'a/b','name'),
            ('inactive',2,77,b'x','target'),('outside',2,256,b'x','target'),
            ('max-u32',2,4294967295,b'x','target'),('no-dot',0,0,b'','dot'),
            ('no-parent',1,0,b'','dotdot'),('wrong-dot',0,2,b'.','dot'),
            ('dup-dot',2,1,b'.','duplicate_name'),('dup-parent',2,1,b'..','duplicate_name')]:
            run(label,[(s,t,n)],field)
        if len({x['case'] for x in results})!=25:
            raise ValueError('unexpected count')
        save('summary',dict(result='PASS',cases=len(results),scope='standalone F08 only'))
        print('F08 directory slots: ALL PASS')
    except Exception as e:
        save('summary',dict(result='FAIL',completed=len(results),error=str(e)))
        raise
