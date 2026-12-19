"""Run the inherited third-stage production paths against the unified tree."""
import argparse,json
from pathlib import Path
from b47_verify import run,boot
def main():
    p=argparse.ArgumentParser()
    p.add_argument("--build",type=Path,required=True)
    p.add_argument("--out",type=Path,required=True)
    a=p.parse_args()
    tree=a.build.resolve()/"tree"
    out=a.out.resolve()
    out.mkdir()
    cases=[
        ("normal",[],["Init: user exit status 7","P3-03-B07: meminfo syscall PASS"]),
        ("phase3",[],["B user_bytes: heap fork zombie orphan PASS","Phase3: INIT retired"]),
        ("phase3",["B_VERIFY=1"],["B user_bytes: heap fork zombie orphan PASS","P3-03-B10: B-owned production runtime closure PASS"]),
        ("exec-probe",[],["B user_bytes: exec rollback and replacement PASS",
                         "B user_bytes: allocator exhaustion rollback PASS",
                         "B user_bytes: fork sbrk exec exit wait recovery PASS","H2: exec probe PASS"])]
    rows=[]
    for mode,flags,markers in cases:
        tag=mode+("-verify" if flags else "")
        run(["make","-C",str(tree),"MODE="+mode,*flags,"all"],out/(tag+"-build.log"))
        serial=boot(out/tag,tree/"build"/tag/"kernel.elf",markers[-1])
        assert all(m in serial for m in markers),(tag,markers)
        rows.append(dict(mode=tag,status="PASS",markers=markers))
    (out/"summary.json").write_text(json.dumps(rows,indent=2)+"\n")
    print("B411_LIFECYCLE: PASS normal, phase3, verify, exec")
if __name__=="__main__":
    main()
