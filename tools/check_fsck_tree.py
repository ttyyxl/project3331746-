"""F09 graph tests plus F08-to-F09 interface tests."""
import hashlib, json, subprocess, struct
from datetime import datetime, timezone
from pathlib import Path
from fsck.dirents import check_dirents
from fsck.tree import check_tree

root = Path(__file__).resolve().parents[1]
out = root / 'build' / datetime.now(timezone.utc).strftime('fsck-tree-check-%Y%m%dT%H%M%S%fZ')
out.mkdir(parents=True)
print('Logs:', out)
results = []


def save(name, obj):
    (out/(name+'.json')).write_text(json.dumps(obj, indent=2)+chr(10))


def run(name, graph, files=(), want=(), reachable=None, slots=False):
    active = {i:dict(type=2) for i in graph}
    active.update({i:dict(type=1) for i in files})
    edges = {i:[(str(k).encode(),j,k+2) for k,j in enumerate(children)] for i,children in graph.items()}
    r = dict(status='INCOMPLETE', structural_ok=None, semantic_ok=None, errors=[], checks_completed=[])
    if slots:
        data = bytearray(128*512)
        for i,entries in edges.items():
            parent = next((p for p,v in graph.items() if i in v),1)
            block = 60+i
            active[i].update(size=32*(2+len(entries)),data_blocks=[block])
            for label,target,k in [(b'.',i,0),(b'..',parent,1)] + entries:
                struct.pack_into('<I28s',data,block*512+32*k,target,label)
        edges,_ = check_dirents(data,active,r)
        if r['errors']:
            raise AssertionError(r)
    counts = check_tree(active,edges,r)
    save(name,r)
    got = sorted((e['field'],e['inode']) for e in r['errors'])
    if got!=sorted(want) or any(e['code']!='F09' for e in r['errors']):
        raise AssertionError((name,got,want))
    if r['tree_summary']['reachable'] != (len(active) if reachable is None else reachable):
        raise AssertionError(name)
    if r['status']!=('INVALID' if want else 'INCOMPLETE') or r['semantic_ok'] is not None or r['structural_ok'] is not (False if want else None):
        raise AssertionError(name)
    if counts!={i:sum(v.count(i) for v in graph.values()) for i in active}:
        raise AssertionError(name)
    results.append({'case':name,'pass':True})
    save('results',results)
    print('PASS',name)


files = [Path(__file__).resolve(),root/'tools/fsck/dirents.py',root/'tools/fsck/tree.py']
save('manifest',dict(baseline=subprocess.check_output(['git','rev-parse','HEAD'],cwd=root,text=True).strip(),source_sha256={str(p.relative_to(root)):hashlib.sha256(p.read_bytes()).hexdigest() for p in files}))
try:
    run('root-only',{1:[]},slots=True)
    run('nested',{1:[2,4],2:[3]},[3,4],slots=True)
    run('last-inode',{1:[255]},[255],slots=True)
    run('deep',{i:[i+1] for i in range(1,255)},[255])
    run('no-root',{},want=[('root',1)])
    run('file-root',{},[1],[('root',1)],0)
    run('orphan-file',{1:[]},[2],[('unreachable',2)],1,True)
    run('orphan-dir',{1:[],2:[]},[],[('unreachable',2)],1,True)
    run('orphan-subtree',{1:[],2:[3]},[3],[('unreachable',2),('unreachable',3)],1)
    run('root-self',{1:[1]},want=[('root_reference',1),('cycle',1)])
    run('back-to-root',{1:[2],2:[1]},want=[('root_reference',1),('cycle',1)])
    run('two-parents',{1:[2,3],2:[4],3:[4],4:[]},want=[('multiple_parents',4)])
    run('two-names',{1:[2,2],2:[]},want=[('multiple_parents',2)],slots=True)
    run('inner-cycle',{1:[2],2:[3],3:[2]},want=[('multiple_parents',2),('cycle',2)])
    run('isolated-cycle',{1:[],2:[3],3:[2]},want=[('unreachable',2),('unreachable',3),('cycle',2)],reachable=1,slots=True)
    run('file-count-for-f10',{1:[2,2]},[2],slots=True)
    save('summary',dict(result='PASS',cases=len(results),scope='F09 graph and F08 interface; file links pending F10'))
except Exception as e:
    save('summary',dict(result='FAIL',completed=len(results),error=str(e)))
    raise
