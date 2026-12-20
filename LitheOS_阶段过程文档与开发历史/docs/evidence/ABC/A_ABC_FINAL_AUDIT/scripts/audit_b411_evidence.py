from pathlib import Path
import sys,json,hashlib,collections,subprocess,concurrent.futures
ROOT=Path('tmp/b411-evidence/b411-build').resolve()
sys.path.insert(0,str(ROOT/'tree/tools/crash'))
from core import parse,validate_ops
from batch import recovery
OUT=Path('output/B411_INDEPENDENT_AUDIT');OUT.mkdir(exist_ok=True)
FSCK=Path('tmp/final/A/tools/fsck/main.py').resolve()
def digest(p):
 h=hashlib.sha256()
 with p.open('rb') as f:
  for b in iter(lambda:f.read(1048576),b''):h.update(b)
 return h.hexdigest()
def replay(data,writes):
 b=bytearray(data)
 for block,payload in writes:b[block*512:(block+1)*512]=payload
 return b
results=sorted((ROOT/'matrix').rglob('result.json'))
assert len(results)==982
captures={}
for trace in (ROOT/'matrix').glob('*/*/*/capture/trace.txt'):
 ev,wr=parse(trace)
 workload=json.loads((trace.parent/'workload.json').read_text())
 validate_ops(ev,workload,trace.parts[-4])
 captures[trace.parent.parent]=(ev,wr)
assert len(captures)==12
primary={}
for p in results:
 if 'second' not in p.relative_to(ROOT/'matrix').parts:
  row=json.loads(p.read_text());k=p.parent.name
  primary[(p.relative_to(ROOT/'matrix').parts[0],p.relative_to(ROOT/'matrix').parts[1],row['cut_index'])]=p

def audit(p):
 rel=p.relative_to(ROOT/'matrix');parts=rel.parts;row=json.loads(p.read_text());d=p.parent
 ev,writes=parse(d/'trace.txt');rec=recovery(ev)
 assert ev[0]['git_commit']=='559d64eb545607a619cd34ece36c2b31b3f4dd91'
 for filename,key in [('input.img','input_image_sha256'),('recovered.img','recovered_image_sha256'),('trace.txt','trace_sha256'),('expect.json','expected_sha256')]:
  assert digest(d/filename)==row[key],(str(rel),key)
 data=(d/'input.img').read_bytes();final=(d/'recovered.img').read_bytes()
 assert replay(data,writes)==final,'trace output mismatch'
 if 'second' in parts:
  ix=parts.index('second');parent_cut=int(parts[ix+1].split('-')[1])
  par=primary[(parts[0],'log',parent_cut)].parent
  _,pw=parse(par/'trace.txt')
  assert replay((par/'input.img').read_bytes(),pw[:row['cut_index']])==data,'second input prefix mismatch'
  assert final==(par/'recovered.img').read_bytes(),'second final not idempotent'
 else:
  cap=ROOT/'matrix'/parts[0]/parts[1]/parts[2]
  _,cw=captures[cap]
  assert replay((ROOT/'base.img').read_bytes(),cw[:row['cut_index']])==data,'primary input mismatch'
 assert row['recovery_exit']==0 and rec['result']==0
 assert row['recovery_writes']==len(writes) and row['replayed_blocks']==rec['replayed_blocks']
 report=OUT/('case-'+str(results.index(p))+'.json')
 cmd=[sys.executable,'-B',str(FSCK),'--image',str(d/'recovered.img'),'--expect',str(d/'expect.json'),'--json',str(report)]
 completed=subprocess.run(cmd,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
 assert completed.returncode==row['fsck_exit'],(str(rel),completed.stdout.decode(errors='replace'))
 actual=json.loads(report.read_text())
 assert actual['structural_ok']==row['structural_ok'] and actual['semantic_ok']==row['semantic_ok']
 status='PASS' if completed.returncode==0 else 'STRUCT_FAIL' if actual['structural_ok'] is False else 'SEMANTIC_FAIL'
 assert status==row['status']
 return dict(case=rel.as_posix(),policy=parts[1],second='second' in parts,status=status,trace_writes=len(writes))
rows=[]
with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
 for i,row in enumerate(pool.map(audit,results),1):
  rows.append(row)
  if i%100==0:print('Audited',i,flush=True)
counts=collections.Counter(r['status'] for r in rows)
assert counts=={'PASS':960,'STRUCT_FAIL':22}
assert sum(r['second'] for r in rows)==637
assert all(r['policy']=='no-log' and not r['second'] for r in rows if r['status']!='PASS')
# Check each primary workload has every cut exactly once.
for cap,(_,writes) in captures.items():
 rel=cap.relative_to(ROOT/'matrix');selected=[json.loads(p.read_text())['cut_index'] for p in results if p in primary.values() and p.relative_to(ROOT/'matrix').parts[:2]==rel.parts[:2]]
 assert sorted(selected)==list(range(len(writes)+1))
summary=dict(archive_sha256='b20e4064d77a9028d2470695d6a3d60c8491c7379a95db45626aa485534c6f05',tested_sha='559d64eb545607a619cd34ece36c2b31b3f4dd91',cases=len(rows),counts=dict(counts),primary=345,secondary=637,captures=12,independently_reran_fsck=True,reran_qemu=False,checks=['raw trace parser and recovery fence/context','12 workload OP/TX validation','all input/output/trace/expect hashes','all prefix bytes','all recovered disk bytes versus trace replay','all 637 second recovery final bytes versus parent','982 independent A fsck structure/expected-content invocations'],newer_integration_coverage='source equivalence comparison required; trace identity remains old B start')
(OUT/'summary.json').write_text(json.dumps(summary,indent=2)+'\n');(OUT/'cases.json').write_text(json.dumps(rows,indent=2)+'\n')
print(json.dumps(summary,indent=2),flush=True)
