"""Standalone F12 draft tests. In-memory fixtures only."""
from pathlib import Path
from datetime import datetime, timezone
import hashlib, json, subprocess
from fsck.expect import parse_expect, evaluate

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT/'build'/datetime.now(timezone.utc).strftime('fsck-expect-check-%Y%m%dT%H%M%S%fZ')
OUT.mkdir(parents=True)
print('Logs:',OUT)
results=[]


def save(name,obj):
    (OUT/(name+'.json')).write_text(json.dumps(obj,indent=2)+chr(10))


def sha(b):
    return hashlib.sha256(b).hexdigest()


def file(b):
    return dict(exists=True,type='file',size=len(b),sha256=sha(b))


def spec(*states):
    return json.dumps(dict(schema=1,allowed_states=states))


def passed(name):
    results.append({'case':name,'pass':True})
    save('results',results)
    print('PASS',name)


def check(name,text,match):
    out=evaluate(data,active,edges,parents,parse_expect(text))
    save(name,out)
    if out['matched_state']!=match or out['semantic_ok']!=(match is not None) or not out['semantic_checked']:
        raise AssertionError(name)
    if match is None:
        if len(out['errors'])!=len(parse_expect(text)) or any(e['code']!='F12' or not e['path'] for e in out['errors']):
            raise AssertionError(name)
    elif out['errors']:
        raise AssertionError(name)
    passed(name)


data=bytes(60*512)+b'A'+bytes(511)+b'B'+bytes(511)
active={1:dict(type=2),2:dict(type=1,size=1,data_blocks=[60]),3:dict(type=1,size=1,data_blocks=[61]),4:dict(type=1,size=0,data_blocks=[])}
edges={1:[(b'a',2,2),(b'b',3,3),(b'empty',4,4)]}
parents={1:1}
a,b=file(b'A'),file(b'B')
absent={'exists':False}
directory=dict(exists=True,type='dir')
actual={'/a':a,'/b':b}
old={'/a':a,'/b':a}
new={'/a':b,'/b':b}
try:
    sources=[Path(__file__).resolve(), ROOT/'tools/fsck/content.py', ROOT/'tools/fsck/expect.py']
    save('manifest',dict(baseline=subprocess.check_output(['git','rev-parse','HEAD'],cwd=ROOT,text=True).strip(),source_sha256={str(p.relative_to(ROOT)):sha(p.read_bytes()) for p in sources}))
    check('exact',spec(actual),0)
    check('second-state',spec(old,actual),1)
    check('reject-mixed',spec(old,new),None)
    check('hash',spec({'/a':b}),None)
    check('length',spec({'/a':dict(a,size=2)}),None)
    check('absent',spec({'/gone':absent}),0)
    check('unexpected',spec({'/a':absent}),None)
    check('missing',spec({'/gone':a}),None)
    check('directory',spec({'/':directory}),0)
    check('wrong-kind',spec({'/a':directory}),None)
    check('empty-file',spec({'/empty':file(b'')}),0)
    check('nondir-prefix',spec({'/a/x':absent}),None)
    for name,text in [('bad-json','{'),('empty-list',spec()),('empty-state',spec({})),('version','{"schema":2,"allowed_states":[]}'),('dup-key','{"schema":1,"schema":1,"allowed_states":[{"/a":{"exists":false}}]}'),('path-set',spec(actual,{'/a':a})),('relative',spec({'a':a})),('alias',spec({'/d/../a':a})),('bad-hash',spec({'/a':dict(a,sha256='xx')})),('bool-size',spec({'/a':dict(a,size=True)})),('unknown',spec({'/a':dict(a,extra=0)})),('absent-size',spec({'/a':dict(absent,size=1)}))]:
        try:
            parse_expect(text)
        except ValueError:
            passed(name)
        else:
            raise AssertionError(name)
    if len(results)!=24:
        raise AssertionError('count')
    save('summary',dict(result='PASS',cases=24,scope='draft F12 only, not CLI integration'))
    print('F12 expectation regression: ALL PASS')
except Exception as exc:
    save('summary',dict(result='FAIL',completed=len(results),error=str(exc)))
    raise
