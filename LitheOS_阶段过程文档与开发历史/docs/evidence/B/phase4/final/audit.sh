set -euxo pipefail
out=$1
mkdir "$out"
rev=$(git rev-parse cf309c6)
git archive "$rev" Makefile arch include kernel mm drivers tools | tar xf - -C "$out"
# The archived tree has no .git. Bind the source revision explicitly.
printf 'CFLAGS += -UTRACE_GIT_COMMIT -DTRACE_GIT_COMMIT=\\"%s\\"\n' "$rev" >"$out/provenance.mk"
make -C "$out" -f Makefile -f provenance.mk MODE=block-write-trace all
kernel=$out/build/block-write-trace/kernel.elf
python3 -B tools/crash/capture.py --base build/zero.img --workload tests/workloads/block-probe.json --kernel "$kernel" --out "$out/probe"
python3 -B tools/crash/rebuild.py --base build/zero.img --trace "$out/probe/trace.txt" --all --out "$out/cuts"
grep -a "$rev" "$out/probe/trace.txt"
cmp "$out/cuts/cut-12.img" "$out/probe/disk.img"
python3 -B tools/crash/scenarios.py --base build/b45/c/base.img --out "$out/spec"
python3 -B - "$out" <<'PY'
import json,sys,subprocess
from pathlib import Path
out=Path(sys.argv[1])
for path in sorted((out/'spec').glob('*.expect.json')):
    first=json.loads(path.read_text())['allowed_states'][0]
    expect=out/(path.stem+'.initial.json')
    expect.write_text(json.dumps(dict(schema=1,allowed_states=[first])))
    cmd=[sys.executable,'-B',str(out/'tools/fsck/main.py'),'--image','build/b45/c/base.img',
         '--expect',str(expect),'--json',str(out/(path.stem+'.check.json'))]
    print(cmd,flush=True)
    code=subprocess.call(cmd,timeout=30)
    print('initial state fsck exit',code)
    assert code==0
PY
