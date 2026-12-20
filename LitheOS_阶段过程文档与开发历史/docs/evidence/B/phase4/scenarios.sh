set -ex
make crash-workload
cc -Wall -Wextra -Werror -DHOST_WORKLOAD user/crash_workload.c -o build/b4/workload
PYTHONPATH=build/a4/tools python3 -B -c 'from check_fsck_e2e import base_image; open("build/b4/root.img","xb").write(base_image())'
python3 -B tools/crash/scenarios.py --base build/b4/root.img --out build/b4/spec
for name in create overwrite append mkdir unlink reuse; do
    mkdir build/b4/"$name"
    (cd build/b4/"$name" && timeout 5 ../workload "$name")
    python3 - "$name" <<'PY'
import sys,json,hashlib,pathlib
name=sys.argv[1]
root=pathlib.Path("build/b4")
path=root/name/"probe"
states=json.loads((root/"spec"/(name+".expect.json")).read_text())["allowed_states"]
rule=states[-1]["/probe"]
assert path.exists()==rule["exists"]
if path.exists():
    assert path.is_dir()==(rule["type"]=="dir")
    if path.is_file():
        assert path.stat().st_size==rule["size"]
        assert hashlib.sha256(path.read_bytes()).hexdigest()==rule["sha256"]
print(name,len(states),"states PASS")
PY
done
python3 -B build/a4/tools/fsck/main.py --image build/b4/root.img --expect build/b4/spec/create.expect.json --json build/b4/fsck.json
