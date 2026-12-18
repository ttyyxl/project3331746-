"""Execute both journal configurations; never lose a failed capture."""
import argparse
import subprocess
import sys
from pathlib import Path
from core import save
from scenarios import NAMES

p = argparse.ArgumentParser()
for key in ('base','kernel','fsck','out'):
    p.add_argument('--'+key,type=Path,required=True)
p.add_argument('--spec',type=Path,default=Path('tests/workloads'))
p.add_argument('--names',nargs='+',choices=NAMES,default=NAMES)
a = p.parse_args()
if len(set(a.names)) != len(a.names):
    p.error("duplicate scenario")
try:
    a.out.mkdir(parents=True)
except OSError as e:
    p.error(str(e))
save(a.out/'plan.json',dict(scenarios=a.names))
codes = {}
for mode in ('no-log','log'):
    for name in a.names:
        folder = a.out/mode/name
        folder.mkdir(parents=True)
        plan = [
            ('capture',['--base',a.base,'--workload',a.spec/(name+'.json'),'--kernel',a.kernel,
                        '--mode',mode,'--out',folder/'capture']),
            ('rebuild',['--base',a.base,'--trace',folder/'capture'/'trace.txt','--all','--out',folder/'cuts']),
            ('run',['--cuts',folder/'cuts','--kernel',a.kernel,'--expect',a.spec/(name+'.expect.json'),
                    '--fsck',a.fsck,'--out',folder/'results'])]
        if mode=='log':
            plan.append(('recovery_again',['--run',folder/'results','--out',folder/'second']))
        for step,args in plan:
            command = [sys.executable,str(Path(__file__).with_name(step+'.py')),*map(str,args)]
            with (folder/(step+'.txt')).open('xb') as log:
                code = subprocess.call(command,stdout=log,stderr=subprocess.STDOUT)
            codes[f'{mode}/{name}/{step}']=code
            save(folder/(step+'.json'),dict(command=command,exit=code))
            if code and step in ('capture','rebuild'):
                save(folder/'blocked.json',dict(step=step,exit=code))
                break
            if step=='run' and not (folder/'results'/'manifest.json').exists():
                save(folder/'blocked.json',dict(step=step,exit=code))
                break
save(a.out/'suite.json',codes)
raise SystemExit(2 if 2 in codes.values() else int(any(codes.values())))
