set -ex
out=$1
mkdir "$out"
PYTHONPATH=tools/crash python3 -B - "$out" <<'PY'
from batch import *
out=Path(sys.argv[1])
kernel=Path('build/a4/build/block-write-trace/kernel.elf')
cuts=Path('build/b45/cuts')
m=load(cuts/'capture.json')
m.update(scenario='create',kernel=str(kernel),requested=3,run_id='negative',action='recovery-only')
save(out/'manifest.json',m)
for i,k in enumerate([0,6,12]):
    folder=out/'negative'/'create'/f'cut-{i}'
    image=cuts/f'cut-{k}.img'
    status=sample(folder,image,sha(image),load(Path('tests/workloads/create.expect.json')),m,i,2)
    r=load(folder/'result.json')
    print('raw prefix',k,status,r['recovery_exit'],r['detail'])
    assert status=='TRACE_INVALID' and r['fsck_exit'] is None
    assert sha(image)==sha(folder/'input.img')
PY
python3 -B tools/crash/recovery_again.py --run "$out" --out "$out/second" || test $? = 1
python3 -B tools/crash/report.py --input "$out" --output "$out/report" || test $? = 1
cat "$out/second/second.json" "$out/report/summary.json"
