set -ex
export PYTHONPATH=tools/crash
python3 -B - <<'PY'
from batch import sample,sha,load,Path
kernel=Path('build/a4/build/block-write-trace/kernel.elf')
base=Path('build/b4/root.img')
m=dict(scenario='create',mode='log',workload_sha256=sha(Path('tests/workloads/create.json')),
       run_id='negative',kernel=str(kernel),kernel_sha256=sha(kernel),fsck='build/a4/tools/fsck/main.py')
folder=Path('build/b4/negative')
status=sample(folder,base,sha(base),load(Path('tests/workloads/create.expect.json')),m,0,0)
print(status)
assert status=='TRACE_INVALID' and load(folder/'result.json')['fsck_exit'] is None
assert sha(base)==sha(folder/'input.img')
PY
