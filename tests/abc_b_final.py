"""Build and test exact ABC integration production sources, without overlays."""
import argparse,hashlib,json,os,shutil,subprocess,sys
from pathlib import Path
from b47_verify import archive,run
BASE="619bb0163880f13ef3c728e89577c6a8e48fea77"
TEST_BASE="70b297c914abda757378af7f411484904224fc23"
def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()
def main():
    p=argparse.ArgumentParser()
    p.add_argument("--out",type=Path,required=True)
    a=p.parse_args()
    out=a.out.resolve()
    out.mkdir(parents=True,exist_ok=False)
    repo=Path(__file__).resolve().parents[1]
    tree=out/"tree"
    tree.mkdir()
    archive(repo,BASE,[],tree)
    # Tests are linked only into the separate fault-injection kernel.
    inputs={}
    for name in ("b410.mk","b410_fsstat.c","b410_stats_user.c","b410_capacity_user.c",
                 "b410_elf.S","b410_check.py","abc_b_final.py"):
        src=repo/"tests"/name
        shutil.copyfile(src,tree/"tests"/name)
        inputs[name]=sha(src)
    sources=json.loads((tree/"docs/evidence/ABC_FINAL_SMOKE/sources.json").read_text())
    for name,item in sources["overlays"].items():
        assert sha(tree/name)==item["sha256"],name
    evidence=tree/"docs/evidence/ABC_FINAL_SMOKE"
    for name,value in json.loads((evidence/"manifest.json").read_text()).items():
        assert sha(evidence/name)==value,name
    manifest=dict(integration_sha=BASE,test_source_sha=TEST_BASE,test_inputs=inputs,
                  provider_manifest_sha256=sha(evidence/"sources.json"))
    common=["make","-C",str(tree),"MODE=phase3","B_A_P4=1","B_FS_V1=1",
            "B_P4_INTEGRATED=1","B_TRACE_REV="+BASE]
    run(common+["B_WORKLOAD=runtime","all"],out/"workload-build.log")
    run(common+["B_P4_SHELL=1","all"],out/"shell-build.log")
    run(["make","-C",str(tree/"user"),"OUT="+str(out/"user"),"all","check-programs"],out/"user-build.log")
    flags=["riscv64-unknown-elf-gcc","-march=rv64ima","-mabi=lp64","-mcmodel=medany",
           "-msmall-data-limit=0","-std=c11","-O2","-g","-ffreestanding","-fno-builtin",
           "-fno-stack-protector","-fno-pie","-Wall","-Wextra","-Werror",
           "-I"+str(tree/"include"),"-I"+str(tree/"user/include"),"-nostdlib","-nostartfiles",
           "-static","-no-pie","-Wl,--build-id=none","-Wl,-z,max-page-size=4096",
           "-Wl,-T,"+str(tree/"user/user.ld")]
    run(flags+[str(tree/"user/crt0.S"),str(tree/"tests/b49_user_probe.c"),
               str(tree/"user/syscall.c"),"-o",str(out/"user/bin/bprobe")],out/"probe-build.log")
    run([sys.executable,"-B",str(tree/"tools/b_p4_image.py"),"--programs",str(out/"user/bin"),
         "--mkfs",str(tree/"tools/mkfs/mkfs.py"),"--out",str(out/"shell.img"),"--probe"],out/"image.log")
    with (out/"mkfs.log").open("wb") as log:
        subprocess.run([sys.executable,"-B",str(tree/"tools/mkfs/mkfs.py")],cwd=out,stdout=log,stderr=subprocess.STDOUT,check=True)
    # Record every production file and normal kernel hash against the commit.
    names=subprocess.check_output(["git","ls-tree","-r","--name-only","-z",BASE,
        "Makefile","arch","drivers","include","kernel","mm","user"],cwd=repo).decode().strip("\0").split("\0")
    manifest["production_sha256"]={name:sha(tree/name) for name in names}
    manifest["kernels"]={str(p.relative_to(tree)):sha(p) for p in (tree/"build").glob("*/kernel.elf")}
    manifest["base_sha256"]=sha(out/"base.img")
    (out/"provenance.json").write_text(json.dumps(manifest,indent=2)+"\n")
    # b410_check reads only this B label to set test-kernel trace metadata.
    (out/"sources.json").write_text(json.dumps(dict(B=BASE),indent=2)+"\n")
    workload=tree/"build/phase3-v1-workload-runtime-a-p4/kernel.elf"
    shell=tree/"build/phase3-v1-a-p4-shell/kernel.elf"
    fsck=tree/"tools/fsck/main.py"
    run([sys.executable,"-B",str(tree/"tests/b49_shell.py"),"--kernel",str(shell),"--image",
         str(out/"shell.img"),"--fsck",str(fsck),"--out",str(out/"shell")],out/"shell.log")
    run([sys.executable,"-B",str(tree/"tests/b49_gate.py"),"--base",str(out/"base.img"),
         "--kernel",str(workload),"--out",str(out/"gate")],out/"gate.log")
    run([sys.executable,"-B",str(repo/"tests/b410_check.py"),"--build",str(out),
         "--out",str(out/"special-final")],out/"special.log")
    print("ABC_B_USER: PASS",flush=True)
    run([sys.executable,"-B",str(tree/"tests/b49_suite.py"),"--base",str(out/"base.img"),
         "--kernel",str(workload),"--fsck",str(fsck),"--out",str(out/"matrix"),"--jobs","3"],out/"matrix.log")
    print("ABC_B_MATRIX: PASS",flush=True)
if __name__=="__main__":
    main()
