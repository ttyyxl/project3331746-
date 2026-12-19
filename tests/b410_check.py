"""User-mode fsstat fault tests and a 12,584-byte indirect-block disk Exec."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import sys
from b47_verify import run
from b49_shell import boot

def capacity(base, out):
    out.mkdir()
    repo=Path(__file__).resolve().parents[1]
    tree=base/"tree"
    programs=out/"bin"
    shutil.copytree(base/"user/bin",programs)
    flags=["riscv64-unknown-elf-gcc","-march=rv64ima","-mabi=lp64",
           "-mcmodel=medany","-msmall-data-limit=0","-std=c11","-O2","-g",
           "-ffreestanding","-fno-builtin","-fno-stack-protector","-fno-pie",
           "-Wall","-Wextra","-Werror","-I"+str(tree/"include"),
           "-I"+str(tree/"user/include"),"-nostdlib","-nostartfiles","-static","-no-pie",
           "-Wl,--build-id=none","-Wl,-z,max-page-size=4096",
           "-Wl,-T,"+str(tree/"user/user.ld")]
    run(flags+[str(tree/"user/crt0.S"),str(repo/"tests/b410_capacity_user.c"),
               str(tree/"user/syscall.c"),"-o",str(programs/"bprobe")],out/"build.log")
    run([sys.executable,"-B",str(repo/"tools/b_p4_image.py"),"--programs",str(programs),
         "--mkfs",str(tree/"tools/mkfs/mkfs.py"),"--out",str(out/"disk.img"),"--probe"],
        out/"image.log")
    boot(tree/"build/phase3-v1-a-p4-shell/kernel.elf",out/"disk.img",out/"run",
         b"/bin/bprobe\necho B49_DONE\n",(b"B410_CAPACITY_PASS\n",))
    assert b"B410_CAPACITY_FAIL" not in (out/"run/serial.log").read_bytes()
    run([sys.executable,"-B",str(tree/"tools/fsck/main.py"),"--image",str(out/"disk.img"),
         "--json",str(out/"fsck.json")],out/"fsck.log")
    (out/"summary.json").write_text(json.dumps(dict(status="PASS",children=2,
        successful_requests=1,rejected_requests=1,final_size=69632,
        source_sha256=hashlib.sha256((repo/"tests/b410_capacity_user.c").read_bytes()).hexdigest()),
        indent=2)+"\n")
    print("B410_CAPACITY: PASS, shared fd, one full write and one EFBIG")

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--build",type=Path,required=True)
    p.add_argument("--out",type=Path,required=True)
    a=p.parse_args()
    out=a.out.resolve()
    out.mkdir(parents=True,exist_ok=False)
    repo=Path(__file__).resolve().parents[1]
    base=a.build.resolve()
    tree=base/"tree"
    sources=("b410.mk","b410_fsstat.c","b410_stats_user.c","b410_elf.S")
    for name in sources:
        shutil.copyfile(repo/"tests"/name,tree/"tests"/name)
    flags=["riscv64-unknown-elf-gcc","-march=rv64ima","-mabi=lp64",
           "-mcmodel=medany","-msmall-data-limit=0","-ffreestanding","-fno-builtin",
           "-fno-stack-protector","-fno-pie","-Wall","-Wextra","-Werror",
           "-I"+str(tree/"include"),"-I"+str(tree/"user/include")]
    programs=out/"bin"
    shutil.copytree(base/"user/bin",programs)
    run(flags+["-std=c11","-O2","-g","-nostdlib","-nostartfiles","-static","-no-pie",
               "-Wl,--build-id=none","-Wl,-z,max-page-size=4096",
               "-Wl,-T,"+str(tree/"user/user.ld"),str(tree/"user/crt0.S"),
               str(tree/"tests/b410_stats_user.c"),str(tree/"user/syscall.c"),
               "-o",str(programs/"bprobe")],out/"user-build.log")
    run([sys.executable,"-B",str(repo/"tools/b_p4_image.py"),"--programs",str(programs),
         "--mkfs",str(tree/"tools/mkfs/mkfs.py"),"--out",str(out/"stats.img"),"--probe"],
        out/"stats-image.log")
    run(["make","-C",str(tree),"-f","Makefile","-f","tests/b410.mk","MODE=phase3",
         "B_A_P4=1","B_FS_V1=1","B_P4_INTEGRATED=1","B_P4_SHELL=1",
         "BUILD=build/b410-stats",
         "B_TRACE_REV="+json.loads((base/"sources.json").read_text())["B"],
         "all"],out/"kernel-build.log")
    disk=out/"stats-run.img"
    shutil.copyfile(out/"stats.img",disk)
    boot(tree/"build/b410-stats/kernel.elf",disk,out/"stats",
         b"/bin/bprobe\necho B49_DONE\n",
         (b"B410_STATS_USER_PASS\n",b"B410_REAL_STATS_FAILURE_ZERO\n"))
    raw=(out/"stats/serial.log").read_bytes()
    assert raw.count(b"B410_STATS call=")==8 and b"B410_STATS_USER_FAIL" not in raw
    run([sys.executable,"-B",str(tree/"tools/fsck/main.py"),"--image",str(disk),
         "--json",str(out/"stats-fsck.json")],out/"stats-fsck.log")
    # A minimal ELF contains two real PT_LOAD segments. The final 296 bytes
    # at disk offset 12288 are mapped and checked by its entry point.
    run(flags+["-nostdlib","-nostartfiles","-static","-no-pie","-Wl,--build-id=none",
               "-Wl,-Ttext=0x1000",
               str(tree/"tests/b410_elf.S"),"-o",str(out/"elf-code.elf")],
        out/"elf-build.log")
    run(["riscv64-unknown-elf-objcopy","-O","binary","-j",".text",
         str(out/"elf-code.elf"),str(out/"elf-code.bin")],out/"elf-objcopy.log")
    code=(out/"elf-code.bin").read_bytes()
    assert 0<len(code)<4096
    ident=b"\x7fELF\x02\x01\x01"+bytes(9)
    header=struct.pack("<16sHHIQQQIHHHHHH",ident,2,243,1,0x1000,64,0,0,64,56,2,0,0,0)
    text=struct.pack("<IIQQQQQQ",1,5,4096,0x1000,0x1000,len(code),len(code),4096)
    data=struct.pack("<IIQQQQQQ",1,6,12288,0x4000,0x4000,296,4096,4096)
    elf=bytearray(12584)
    elf[:176]=header+text+data
    elf[4096:4096+len(code)]=code
    elf[12288:]=bytes(i%256 for i in range(296))
    (programs/"bprobe").write_bytes(elf)
    assert (programs/"bprobe").stat().st_size==12584
    run(["riscv64-unknown-elf-readelf","-h","-l",str(programs/"bprobe")],
        out/"elf-layout.log")
    run([sys.executable,"-B",str(repo/"tools/b_p4_image.py"),"--programs",str(programs),
         "--mkfs",str(tree/"tools/mkfs/mkfs.py"),"--out",str(out/"elf.img"),"--probe"],
        out/"elf-image.log")
    disk=out/"elf-run.img"
    shutil.copyfile(out/"elf.img",disk)
    image=disk.read_bytes()
    # /bin/bprobe is the last installed file, inode 14 in the fixed program list.
    number=14
    inode=struct.unpack_from("<HHI8III4I",image,20*512+number*64)
    assert inode[0]==1 and inode[2]==12584 and inode[11]
    blocks=inode[3:11]+struct.unpack_from("<128I",image,inode[11]*512)
    actual=b"".join(image[b*512:(b+1)*512] for b in blocks[:25])[:12584]
    assert actual==elf
    for name in ("elf-first","elf-reboot"):
        boot(tree/"build/phase3-v1-a-p4-shell/kernel.elf",disk,out/name,
             b"/bin/bprobe\necho B49_DONE\n",(b"B410_ELF12584_PASS\n",))
        serial=(out/name/"serial.log").read_bytes()
        assert b"B410_ELF12584_FAIL" not in serial
    run([sys.executable,"-B",str(tree/"tools/fsck/main.py"),"--image",str(disk),
         "--json",str(out/"elf-fsck.json")],out/"elf-fsck.log")
    capacity(base,out/"capacity")
    result=dict(status="PASS",fsstat_calls=8,provider_failure="real bitmap read",
                elf_bytes=len(elf),elf_sha256=hashlib.sha256(elf).hexdigest(),
                elf_indirect_block=inode[11],elf_disk_sha256=hashlib.sha256(image).hexdigest(),
                boots=4,files={name:hashlib.sha256((repo/"tests"/name).read_bytes()).hexdigest()
                               for name in sources})
    (out/"summary.json").write_text(json.dumps(result,indent=2)+"\n")
    print("B410_USER: PASS, fsstat errors and 12584-byte Exec across two boots")

if __name__=="__main__":
    main()
