"""Build B with unmodified, pinned A/C sources in an isolated directory."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
from b47_verify import A, A_FILES, archive, run

C = "89cecb0000ede4598041f8f793be659a574b8082"
C_FILES = [
    "kernel/fs.c", "kernel/journal.c", "kernel/console.c", "kernel/uart_rx.c",
    "kernel/buf.c", "include/kernel/fs.h", "include/kernel/journal.h",
    "include/kernel/console.h", "include/kernel/uart_rx.h", "include/kernel/buf.h",
    "include/shared/fs_disk.h", "arch/riscv/kernel_irq.c",
    "arch/riscv/proc_user_trap.c", "arch/riscv/user_return.c",
    "tools/mkfs/mkfs.py",
]
B_CHANGED = [
    "Makefile", "kernel/main.c", "kernel/boot_p4.c", "kernel/boot_p4.h", "kernel/fd.c",
    "include/kernel/fd.h", "kernel/syscall.c",
    "tools/b_p4_image.py", "tools/crash/core.py", "tools/crash/batch.py", "tools/crash/suite.py",
    "user/user.ld", "tests/b49_user_probe.c",
]


def main():
    p = argparse.ArgumentParser()
    p.add_argument("output", type=Path)
    out = p.parse_args().output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    repo = Path(__file__).resolve().parents[1]
    tree = out / "tree"
    tree.mkdir()
    rev = subprocess.check_output(["git", "-C", str(repo), "rev-parse", "HEAD"], text=True).strip()
    archive(repo, rev, [], tree)
    archive(repo, A, A_FILES + ["tools/fsck"], tree)
    archive(repo, C, C_FILES, tree)
    for name in B_CHANGED:
        shutil.copyfile(repo / name, tree / name)
    files = sorted(set(A_FILES + C_FILES + B_CHANGED))
    hashes = {name: hashlib.sha256((tree/name).read_bytes()).hexdigest() for name in files}
    (out / "sources.json").write_text(json.dumps(dict(A=A, B=rev, C=C, sha256=hashes), indent=2)+"\n")
    common = ["make", "-C", str(tree), "MODE=phase3", "B_A_P4=1", "B_FS_V1=1",
              "B_P4_INTEGRATED=1", f"B_TRACE_REV={rev}"]
    run(common + ["B_WORKLOAD=runtime", "all"], out/"workload-build.log")
    run(common + ["B_P4_SHELL=1", "all"], out/"shell-build.log")
    run(["make", "-C", str(tree/"user"), f"OUT={out}/user", "all", "check-programs"],
        out/"user-build.log")
    run(["riscv64-unknown-elf-gcc", "-march=rv64ima", "-mabi=lp64", "-mcmodel=medany",
         "-msmall-data-limit=0", "-std=c11", "-O2", "-g", "-ffreestanding", "-fno-builtin",
         "-fno-stack-protector", "-fno-pie", "-Wall", "-Wextra", "-Werror",
         "-I"+str(tree/"include"), "-I"+str(tree/"user/include"), "-nostdlib",
         "-nostartfiles", "-static", "-no-pie", "-Wl,--build-id=none",
         "-Wl,-z,max-page-size=4096", "-Wl,-T,"+str(tree/"user/user.ld"),
         str(tree/"user/crt0.S"), str(tree/"tests/b49_user_probe.c"),
         str(tree/"user/syscall.c"), "-o", str(out/"user/bin/bprobe")], out/"probe-build.log")
    run(["python3", "-B", str(tree/"tools/b_p4_image.py"), "--programs", str(out/"user/bin"),
         "--mkfs", str(tree/"tools/mkfs/mkfs.py"), "--out", str(out/"shell.img"),
         "--probe"], out/"image.log")
    print("B49_BUILD: PASS", flush=True)


if __name__ == "__main__":
    main()
