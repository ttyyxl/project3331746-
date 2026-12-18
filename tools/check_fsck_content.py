"""Exercise path resolution and SHA256 using decoded V1 structures."""
from pathlib import Path
import hashlib, json, struct, subprocess
from datetime import datetime, timezone
from fsck.content import resolve_path, file_digest
from fsck.bitmap import read_bitmap
from fsck.inode import check_inodes
from fsck.dirents import check_dirents
from fsck.tree import check_tree
from fsck.links import check_links
from fsck.ownership import check_ownership

ROOT=Path(__file__).resolve().parents[1]
out=ROOT/'build'/datetime.now(timezone.utc).strftime('fsck-content-check-%Y%m%dT%H%M%S%fZ')
out.mkdir(parents=True)
print('Logs:',out)
results=[]

def save(name,obj):
    (out/(name+'.json')).write_text(json.dumps(obj,indent=2)+chr(10))

def sha(b):
    return hashlib.sha256(b).hexdigest()

def verify(name, actual, expected):
    if actual != expected:
        raise AssertionError((name,actual,expected))
    results.append({'case':name,'pass':True,'actual':actual,'expected':expected})
    save('results',results)
    print('PASS',name)

def rejects(name,exc,fn,*args):
    try:
        fn(*args)
    except exc:
        verify(name,exc.__name__,exc.__name__)
    else:
        raise AssertionError(name)

def fixture(size):
    buf=bytearray(16777216)
    payload=bytes((i*11+i//512+3)%256 for i in range(size))
    blocks=[400-2*i for i in range((size+511)//512)]
    for b in list(range(62))+blocks+([75] if size>4096 else []):
        buf[52*512+b//8] |= 1 << (b%8)
    for i,kind,length,ptr in [(1,2,96,60),(2,2,96,61),(3,1,size,0)]:
        struct.pack_into('<HHII',buf,10240+i*64,kind,1,length,ptr)
    for b,i,t,name in [(60,1,2,b'd'),(61,2,3,b'f')]:
        struct.pack_into('<I28sI28sI28s',buf,b*512,1 if i==1 else 2,b'.',1,b'..',t,name)
    offset=10240+3*64
    if size>4096:
        struct.pack_into('<I',buf,offset+40,75)
    for j,b in enumerate(blocks):
        pos=offset+8+j*4 if j<8 else 75*512+(j-8)*4
        struct.pack_into('<I',buf,pos,b)
        buf[b*512:(b+1)*512]=payload[j*512:(j+1)*512].ljust(512,b'X')
    return bytes(buf),payload

try:
    paths=sorted((ROOT/'tools/fsck').glob('*.py'))+[Path(__file__).resolve()]
    save('manifest',dict(baseline=subprocess.check_output(['git','rev-parse','HEAD'],cwd=ROOT,text=True).strip(),source_sha256={str(p.relative_to(ROOT)):sha(p.read_bytes()) for p in paths}))
    for size in (0,1,511,512,513,4096,4097,69632):
        data,expected=fixture(size)
        r=dict(errors=[],checks_completed=[],status='INCOMPLETE',semantic_ok=None,structural_ok=None)
        bitmap=read_bitmap(data)
        active,owners=check_inodes(data,bitmap,r)
        check_ownership(bitmap,owners,r)
        edges,parents=check_dirents(data,active,r)
        check_links(active,check_tree(active,edges,r),r)
        if r['errors']:
            raise AssertionError(r['errors'])
        node=active[resolve_path('/d/f',active,edges,parents)]
        verify('digest-'+str(size),file_digest(data,node),sha(expected))
    def lookup(p):
        return resolve_path(p,active,edges,parents)
    for name,p,want in [('root','/',1),('parent','/../d/..',1),('slashes','//d///./f',3),('missing','/d/missing',None),('case','/D',None),('dir','/d/',2),('limit','/'*127,1),('raw',b'/d/f',3),('name27','/'+'a'*27,None)]:
        verify(name,lookup(p),want)
    for name,p in [('empty',''),('relative','d/f'),('embedded-nul',b'/d'+bytes(1)),('path128','/'*128),('name28','/'+'a'*28),('utf8-limit','/'+chr(0x4e2d)*10)]:
        rejects(name,ValueError,lookup,p)
    rejects('file-slash',NotADirectoryError,lookup,'/d/f/')
    rejects('file-parent',NotADirectoryError,lookup,'/d/f/..')
    rejects('hash-directory',IsADirectoryError,file_digest,data,active[1])
    rejects('short-map',ValueError,file_digest,data,dict(node,data_blocks=[]))
    rejects('bad-block',ValueError,file_digest,data,dict(node,size=1,data_blocks=[32768]))
    if len(results)!=28:
        raise AssertionError('case count')
    save('summary',dict(result='PASS',cases=len(results),scope='A4-06A/B path and digest only'))
    print('Path and digest regression: ALL PASS')
except Exception as e:
    save('summary',dict(result='FAIL_OR_ENV_ERROR',completed=len(results),error=str(e)))
    raise
