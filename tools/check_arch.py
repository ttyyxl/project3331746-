from pathlib import Path
import json
import subprocess
import sys
from datetime import datetime, timezone

root = Path(__file__).resolve().parents[1]
out = root / "build" / (
    "arch-check-" + datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S%fZ")
)
out.mkdir(parents=True)

normal = "Early platform interfaces: OK"
cases = [
    ("normal", [normal], None),
    ("timer-pending", [
        "SBI timer pending and cancel selftest: OK", normal
    ], None),
    ("page", ["Page allocator selftest: OK", normal], None),
    ("pt", ["Sv39 page table selftest: OK", normal], None),
    ("aspace", [
        "User mapping selftest: OK",
        "Address space allocation rollback selftest: OK",
        "User access and copy selftest: OK",
        "Address space deep clone selftest: OK",
        "Address space clone rollback selftest: OK",
        "Heap resize selftest: OK",
        "Memory statistics selftest: OK",
        "Address space lifecycle selftest: OK",
        normal,
    ], None),
    ("double-free", [], "double free or unallocated page"),
    ("invalid-free", [], "invalid page_free address"),
    ("panic", [], "intentional panic test"),
    ("trap", [
        "scause:  0x0000000000000002"
    ], "fatal kernel trap"),
    ("paging", [
        "Sv39 kernel paging enabled: OK",
        "TLB remap selftest: OK", normal
    ], None),
    ("text-write", [
        "scause:  0x000000000000000f",
        "stval:   0x0000000080200000"
    ], "fatal kernel trap"),
    ("data-exec", [
        "scause:  0x000000000000000c"
    ], "fatal kernel trap"),
    ("paging-aspace", [
        "Sv39 kernel paging enabled: OK",
        "TLB remap selftest: OK",
        "Memory statistics selftest: OK",
        "Address space lifecycle selftest: OK", normal
    ], None),
    ("user-regs", [
        "All 31 user registers first round: OK",
        "All 31 user registers restore and save: OK",
        "U-mode full register selftest: OK"
    ], None),
    ("user-timer", [
        "U-mode timer interrupts: 3 received",
        "U-mode progress between timer interrupts: OK",
        "U-mode timer roundtrip selftest: OK"
    ], None),
    ("user-roundtrip", [
        "U-mode ecall and register save: OK",
        "U-mode register restore and second trap: OK",
        "U-mode roundtrip selftest: OK"
    ], None),
    ("user-kernel-read", [
        "U-mode kernel read blocked: OK"
    ], None),
    ("user-trapframe-read", [
        "U-mode trapframe read blocked: OK"
    ], None),
]

results = []

for mode, markers, expected_panic in cases:
    print("RUN", mode, flush=True)
    build = subprocess.run(
        ["make", f"MODE={mode}", "all"], cwd=root,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT
    )
    (out / f"{mode}-build.log").write_bytes(build.stdout)

    if build.returncode != 0:
        results.append({"mode": mode, "pass": False, "reason": "build"})
        print("FAIL", mode, "build", flush=True)
        continue

    command = [
        "qemu-system-riscv64", "-machine", "virt",
        "-bios", "default", "-m", "128M", "-smp", "1",
        "-nographic", "-kernel", f"build/{mode}/kernel.elf"
    ]
    process = subprocess.Popen(
        command, cwd=root, stdin=subprocess.DEVNULL,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT
    )
    stopped_by_runner = False
    try:
        data, _ = process.communicate(timeout=15)
    except subprocess.TimeoutExpired:
        stopped_by_runner = True
        process.terminate()
        try:
            data, _ = process.communicate(timeout=5)
        except subprocess.TimeoutExpired:
            process.kill()
            data, _ = process.communicate()

    (out / f"{mode}-run.log").write_bytes(data)
    log = data.decode(errors="replace")
    missing = [marker for marker in markers if marker not in log]
    panic_lines = [
        line.strip() for line in log.splitlines()
        if "PANIC:" in line
    ]

    if expected_panic is None:
        panic_ok = not panic_lines
    else:
        panic_ok = panic_lines == ["PANIC: " + expected_panic]

    ok = (
        not missing and panic_ok
        and "TEST FAILED" not in log
        and stopped_by_runner
    )

    if expected_panic is not None or mode.startswith("user-"):
        ok = ok and normal not in log

    if mode == "normal":
        ok = ok and all(marker not in log for marker in (
            "Page allocator selftest: OK",
            "Sv39 page table selftest: OK",
            "Address space lifecycle selftest: OK",
        ))

    results.append({
        "mode": mode, "pass": ok,
        "missing": missing, "panic_lines": panic_lines,
        "stopped_by_runner": stopped_by_runner,
        "qemu_returncode": process.returncode,
    })
    print("PASS" if ok else "FAIL", mode, flush=True)

(out / "results.json").write_text(
    json.dumps(results, ensure_ascii=False, indent=2) + "\n"
)
print("Logs:", out, flush=True)

if not all(item["pass"] for item in results):
    sys.exit("Architecture regression: FAILED")
print("Architecture regression: ALL PASS")
