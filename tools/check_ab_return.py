from pathlib import Path
from datetime import datetime, timezone
import hashlib
import json
import subprocess

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / (
    "ab-return-" + datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S%fZ")
)
A = "e8af4bf"
B = "13dfb51"

a_files = [
    "arch/riscv/entry.S", "arch/riscv/kernel.ld",
    "arch/riscv/irq.c", "arch/riscv/trampoline.S",
    "arch/riscv/trap_entry.S", "arch/riscv/trap.c",
    "arch/riscv/tlb.c", "arch/riscv/user_trap_entry.S",
    "arch/riscv/user_return.c", "arch/riscv/user_probe.S",
    "include/kernel/asm_offsets.h", "include/kernel/arch.h",
    "include/kernel/mm.h", "include/kernel/panic.h",
    "include/kernel/uart.h",
    "include/uapi/abi.h", "include/uapi/errno.h",
    "include/uapi/syscall.h",
    "kernel/uart.c", "kernel/panic.c",
    "mm/page.c", "mm/pt.c", "mm/pt.h",
    "mm/aspace.c", "mm/aspace_internal.h", "mm/kvm.c",
]
b_files = [
    "include/kernel/proc.h", "include/kernel/sync.h",
    "kernel/proc.c", "kernel/proc_internal.h", "kernel/sync.c",
]
local_files = [
    "arch/riscv/proc_return.c",
    "tests/ab/bind_test.c",
    "tests/ab/return_test.c",
]

def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT)

# Resolve and read all required objects before creating the output directory.
manifest = {
    "A_commit": git("rev-parse", A).decode().strip(),
    "B_commit": git("rev-parse", B).decode().strip(),
    "branch_integration": False,
    "sources": {},
}
blobs = {}
for commit, names in ((A, a_files), (B, b_files)):
    for name in names:
        blobs[name] = git("show", f"{commit}:{name}")
for name in local_files:
    blobs[name] = (ROOT / name).read_bytes()

OUT.mkdir(parents=True)
src = OUT / "source"
for name, data in blobs.items():
    path = src / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)
    manifest["sources"][name] = hashlib.sha256(data).hexdigest()

(OUT / "manifest.json").write_text(
    json.dumps(manifest, indent=2) + "\n"
)

commands = []
def run(command, log):
    commands.append(command)
    (OUT / "commands.json").write_text(
        json.dumps(commands, indent=2) + "\n"
    )
    result = subprocess.run(
        command, cwd=src, stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT, timeout=60
    )
    (OUT / log).write_bytes(result.stdout)
    if result.returncode:
        raise RuntimeError(f"command failed: {log}")
    return result.stdout

run(["riscv64-unknown-elf-gcc", "--version"], "gcc-version.log")
run(["qemu-system-riscv64", "--version"], "qemu-version.log")

common = [
    "arch/riscv/entry.S", "arch/riscv/irq.c",
    "arch/riscv/trampoline.S",
    "kernel/uart.c", "kernel/panic.c",
    "kernel/proc.c", "kernel/sync.c",
    "mm/page.c", "mm/pt.c", "mm/aspace.c",
]
extra = [
    "arch/riscv/trap_entry.S", "arch/riscv/trap.c",
    "arch/riscv/tlb.c", "arch/riscv/user_trap_entry.S",
    "arch/riscv/user_return.c", "arch/riscv/user_probe.S",
    "arch/riscv/proc_return.c", "mm/kvm.c",
]
cases = [
    ("bind", common + ["tests/ab/bind_test.c"], [
        "A2/B real aspace binding selftest: OK"
    ]),
    ("return", common + extra + ["tests/ab/return_test.c"], [
        "B-owned kernel stack handler: OK",
        "A/B accessor-based user return: OK",
        "A/B kernel stack U-mode roundtrip: OK"
    ]),
]
results = []

for name, sources, markers in cases:
    elf = OUT / f"{name}.elf"
    command = [
        "riscv64-unknown-elf-gcc",
        "-march=rv64ima", "-mabi=lp64", "-mcmodel=medany",
        "-msmall-data-limit=0", "-std=c11", "-O2", "-g",
        "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-pie", "-Wall", "-Wextra", "-Werror",
        "-Iinclude", "-I.", "-nostdlib", "-nostartfiles",
        "-static", "-no-pie", "-Wl,--build-id=none",
        "-Wl,-T,arch/riscv/kernel.ld",
        "-Wl,-Map," + str(OUT / f"{name}.map"),
        *sources, "-o", str(elf),
    ]
    run(command, f"{name}-build.log")
    undefined = run(
        ["riscv64-unknown-elf-nm", "-u", str(elf)],
        f"{name}-undefined.log"
    )
    if undefined.strip():
        raise RuntimeError("unresolved symbols")

    command = [
        "qemu-system-riscv64", "-machine", "virt",
        "-bios", "default", "-m", "128M", "-smp", "1",
        "-nographic", "-kernel", str(elf),
    ]
    commands.append(command)
    (OUT / "commands.json").write_text(
        json.dumps(commands, indent=2) + "\n"
    )
    process = subprocess.Popen(
        command, cwd=src, stdin=subprocess.DEVNULL,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT
    )
    bounded = False
    try:
        data, _ = process.communicate(timeout=15)
    except subprocess.TimeoutExpired:
        bounded = True
        process.terminate()
        try:
            data, _ = process.communicate(timeout=5)
        except subprocess.TimeoutExpired:
            process.kill()
            data, _ = process.communicate()

    (OUT / f"{name}-run.log").write_bytes(data)
    log = data.decode(errors="replace")
    passed = (
        bounded and all(marker in log for marker in markers)
        and "PANIC:" not in log and "TEST FAILED" not in log
    )
    results.append({
        "case": name,
        "pass": passed,
        "bounded_stop": bounded,
        "elf_sha256": hashlib.sha256(elf.read_bytes()).hexdigest(),
    })
    (OUT / "results.json").write_text(
        json.dumps(results, indent=2) + "\n"
    )
    print("PASS" if passed else "FAIL", name, flush=True)
    if not passed:
        raise SystemExit("A/B regression failed; inspect " + str(OUT))

print("Logs:", OUT)
print("A/B binding and user return: ALL PASS")
