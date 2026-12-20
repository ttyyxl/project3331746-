set -ex
out=$1
mkdir "$out"
make -C user OUT="../$out/bin-build" check-programs
make MODE=phase3 B_FS_V1=1 build/phase3-v1/init.elf
python3 tools/check_user_elf.py build/phase3-v1/init.elf
cc -Wall -Wextra -Werror -DHOST_WORKLOAD user/crash_workload.c -o "$out/workload"
for name in create overwrite append mkdir unlink reuse; do
    mkdir "$out/$name"
    (cd "$out/$name" && timeout 5 ../workload "$name")
    python3 - "$name" "$out" <<'PY'
import sys,json,hashlib,pathlib
name=sys.argv[1]
path=pathlib.Path(sys.argv[2])/name/"probe"
states=json.loads(pathlib.Path("tests/workloads",name+".expect.json").read_text())["allowed_states"]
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
(cd "$out" && timeout 5 ./workload unknown) || test $? = 2
