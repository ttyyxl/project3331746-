"""Driver trace-disabled count test, retaining the fixed boot MMIO mapping."""
import argparse,json,hashlib,shutil,sys
from pathlib import Path
from b47_verify import run
from b49_shell import boot
BASE="619bb0163880f13ef3c728e89577c6a8e48fea77"
def main():
    p=argparse.ArgumentParser()
    p.add_argument("--build",type=Path,required=True)
    p.add_argument("--out",type=Path,required=True)
    a=p.parse_args()
    base=a.build.resolve()
    out=a.out.resolve()
    out.mkdir()
    tree=base/"tree"
    assert (base/"special-final/summary.json").exists()
    makefile=tree/"tests/abc_b_traceoff.mk"
    makefile.write_text(
        "include tests/b410.mk\n"
        "SOURCES := $(filter-out drivers/virtio_blk.c,$(SOURCES)) build/abc-b-driver-off.o\n"
        "$(KERNEL): build/abc-b-driver-off.o\n"
        "build/abc-b-driver-off.o: drivers/virtio_blk.c drivers/virtio_internal.h include/kernel/block.h Makefile tests/abc_b_traceoff.mk\n"
        "\tmkdir -p build\n"
        "\t$(CC) $(CFLAGS) -UCONFIG_BLOCK_TRACE -c $< -o $@\n")
    run(["make","-C",str(tree),"-f","Makefile","-f","tests/abc_b_traceoff.mk",
         "MODE=phase3","B_A_P4=1","B_FS_V1=1","B_P4_INTEGRATED=1","B_P4_SHELL=1",
         "B_TRACE_REV="+BASE,"BUILD=build/abc-b-stats-driver-off","all"],out/"build.log")
    disk=out/"disk.img"
    shutil.copyfile(base/"special-final/stats.img",disk)
    boot(tree/"build/abc-b-stats-driver-off/kernel.elf",disk,out/"run",
         b"/bin/bprobe\necho B49_DONE\n",
         (b"B410_STATS_USER_PASS\n",b"B410_REAL_STATS_FAILURE_ZERO\n"))
    raw=(out/"run/serial.log").read_bytes()
    assert b'"WRITE_OK"' not in raw and raw.count(b"B410_STATS call=")==8
    assert b"B410_STATS_USER_FAIL" not in raw
    run([sys.executable,"-B",str(tree/"tools/fsck/main.py"),"--image",str(disk),
         "--json",str(out/"fsck.json")],out/"fsck.log")
    elf=tree/"build/abc-b-stats-driver-off/kernel.elf"
    (out/"summary.json").write_text(json.dumps(dict(status="PASS",integration_sha=BASE,
        driver_trace_enabled=False,boot_mmio_mapping=True,statistics_calls=8,write_events=0,
        kernel_sha256=hashlib.sha256(elf.read_bytes()).hexdigest()),indent=2)+"\n")
    print("ABC_B_TRACE_OFF: PASS real device count and user error paths")
if __name__=="__main__":
    main()
