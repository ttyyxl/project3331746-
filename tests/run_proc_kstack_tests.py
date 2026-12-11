"""B stack tests: host stubs or isolated exact-A RV64/QEMU integration.

Never changes Git refs/index or overwrites an output directory. The host mode
does not test A's allocator or B's spin implementation. All logs remain in out.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

COMMIT = "30d2ce9552820f15dc0f17b236c06c8c95f05336"
A_FILES = ["include/kernel/mm.h", "include/kernel/arch.h",
           "include/kernel/panic.h", "include/kernel/uart.h", "mm/page.c",
           "arch/riscv/entry.S", "arch/riscv/irq.c", "arch/riscv/kernel.ld",
           "kernel/panic.c", "kernel/uart.c"]
EXPECTED = [None, "proc_release_slot: invalid reservation",
            "proc_release_slot: invalid reservation",
            "proc_release_slot: resources still owned"]


def save_json(path, value):
    path.write_text(json.dumps(value, indent=2, ensure_ascii=False) + "\n",
                    encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mode", choices=["host", "rv64", "prepare"], required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--cc", help="host compiler; cl in a VS developer prompt, or cc")
    parser.add_argument("--timeout", type=float, default=10)
    parser.add_argument("--a3-root", type=Path, default=Path("build/a3-674010f"),
                        help="A3 worktree supplying the current arch.h declaration")
    args = parser.parse_args()
    if args.timeout <= 0 or args.timeout > 60:
        parser.error("timeout must be in (0, 60]")
    root = Path(__file__).resolve().parents[1]
    a3_root = args.a3_root if args.a3_root.is_absolute() else root / args.a3_root
    a3_root = a3_root.resolve()
    if args.mode == "rv64" and not a3_root.is_dir():
        parser.error("--a3-root must point to the reviewed A3 worktree")
    if args.mode == "rv64":
        check = subprocess.run(
            [sys.executable, "-B", str(root / "tests/check_a_scheduler_dependency.py"),
             "--a3-root", str(a3_root)],
            cwd=root, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            text=True, check=False)
        if check.returncode != 0:
            parser.error("A3 context-switch dependency check failed: " + check.stdout.strip())
    out = args.out.resolve()
    if out.exists() or any(p.is_symlink() for p in [out, *out.parents]):
        parser.error("output must be fresh and not symlinked")
    # Validate Git objects before creating output.
    blobs = {f: subprocess.check_output(["git", "show", COMMIT + ":" + f], cwd=root)
             for f in A_FILES}
    out.mkdir(parents=True)
    a = out / "a-source"
    for f, data in blobs.items():
        path = a / f
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    save_json(out / "source-manifest.json", {
        "A_commit": COMMIT, "branch_integration": False,
        "A3_commit": (subprocess.check_output(
            ["git", "-C", str(a3_root), "rev-parse", "HEAD"], text=True).strip()
            if args.mode == "rv64" else "NOT_USED"),
        "A3_sha256": ({
            "include/kernel/arch.h": hashlib.sha256(
                (a3_root / "include/kernel/arch.h").read_bytes()).hexdigest(),
            "arch/riscv/context_switch.S": hashlib.sha256(
                (a3_root / "arch/riscv/context_switch.S").read_bytes()).hexdigest(),
        } if args.mode == "rv64" else {}),
        "A_sha256": {f: hashlib.sha256(b).hexdigest() for f, b in blobs.items()},
        "B_sha256": {f: hashlib.sha256((root / f).read_bytes()).hexdigest()
                     for f in ["kernel/proc.c", "kernel/runqueue.c", "include/kernel/runqueue.h",
                               "kernel/proc_internal.h", "kernel/sync.c",
                       "include/kernel/proc.h", "include/kernel/sync.h",
                       "tests/proc_kstack_selftest.c",
                               "tests/proc_kstack_host_support.c",
                               "tests/run_proc_kstack_tests.py"]}})
    print("A_MEMORY_ROOT=" + str(a), flush=True)
    if args.mode == "prepare":
        save_json(out / "summary.json", {"mode": "prepare", "tests": "NOT_RUN"})
        return 0
    summary = {"mode": args.mode, "cases": ["NOT_RUN"] * 4,
               "A_B_target_integration": "NOT_RUN"}
    commands = []
    active_case = None

    def run(cmd, log):
        commands.append(cmd)
        save_json(out / "commands.json", commands)
        result = subprocess.run(cmd, cwd=out, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=60)
        (out / log).write_bytes(result.stdout)
        if result.returncode:
            raise RuntimeError(f"command exit {result.returncode}: {log}")
        return result.stdout

    try:
        if args.mode == "host":
            cc = args.cc or ("cl" if os.name == "nt" else "cc")
            if not shutil.which(cc):
                raise RuntimeError("host compiler unavailable; use VS developer prompt or --cc")
            is_cl = Path(cc).name.lower() in ("cl", "cl.exe")
        else:
            cc = "riscv64-unknown-elf-gcc"
            run([cc, "--version"], "gcc-version.log")
            run(["qemu-system-riscv64", "--version"], "qemu-version.log")
        for case in range(4):
            active_case = case
            exe = out / (f"case{case}.exe" if args.mode == "host" else f"case{case}.elf")
            sources = [root / "kernel/proc.c", root / "kernel/runqueue.c",
                       root / "tests/proc_kstack_selftest.c"]
            if args.mode == "host":
                sources += [root / "tests/proc_kstack_host_support.c"]
                if is_cl:
                    cmd = [cc, "/nologo", "/std:c11", "/W4", "/WX",
                           "/DB_KSTACK_HOST", f"/DB_KSTACK_CASE={case}",
                           "/I" + str(root / "include"),
                           "/I" + str(root / "tests/host_include"),
                           "/I" + str(a / "include"),
                           *map(str, sources), "/Fe:" + str(exe),
                           "/link", "/INCREMENTAL:NO"]
                else:
                    cmd = [cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                           "-DB_KSTACK_HOST", f"-DB_KSTACK_CASE={case}",
                           "-I" + str(root / "include"),
                           "-I" + str(root / "tests/host_include"),
                           "-I" + str(a / "include"),
                           *map(str, sources), "-o", str(exe)]
            else:
                sources += [root / "kernel/sync.c", *[a / f for f in
                            ["arch/riscv/entry.S", "arch/riscv/irq.c", "kernel/uart.c",
                             "kernel/panic.c", "mm/page.c"]]]
                # proc.c also contains the v0.1 address-space binding functions,
                # which reference A2's as_trapframe/as_destroy API. The pure
                # kernel-stack test never calls those functions. Function-section
                # GC keeps this test focused on the real allocator + B sync path
                # without inventing an A address-space implementation or linking
                # unrelated A2 objects into the stack-only test.
                cmd = [cc, "-march=rv64ima", "-mabi=lp64", "-mcmodel=medany",
                       "-msmall-data-limit=0", "-std=c11", "-O2", "-g",
                       "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
                       "-fno-pie", "-ffunction-sections", "-fdata-sections",
                       "-Wall", "-Wextra", "-Werror",
                       f"-DB_KSTACK_CASE={case}", "-I" + str(root / "include"),
                       "-I" + str(a3_root / "include"),
                       "-I" + str(a / "include"), "-nostdlib", "-nostartfiles",
                       "-static", "-no-pie", "-Wl,--build-id=none",
                       "-Wl,--gc-sections",
                       "-Wl,-T," + str(a / "arch/riscv/kernel.ld"),
                       *map(str, sources), "-o", str(exe)]
            run(cmd, f"case{case}-build.log")
            if args.mode == "host":
                commands.append([str(exe)])
                save_json(out / "commands.json", commands)
                result = subprocess.run([str(exe)], cwd=out, stdout=subprocess.PIPE,
                                        stderr=subprocess.STDOUT, timeout=args.timeout)
                output = result.stdout
                status = result.returncode
                (out / f"case{case}-run.log").write_bytes(output)
                save_json(out / f"case{case}-status.json", {"exit": status})
                if status != (0 if case == 0 else 90):
                    raise RuntimeError(f"unexpected host exit {status}")
            else:
                run(["riscv64-unknown-elf-readelf", "-h", "-l", str(exe)],
                    f"case{case}-elf.log")
                run(["riscv64-unknown-elf-objdump", "-d", str(exe)], f"case{case}-disassembly.log")
                undefined = run(["riscv64-unknown-elf-nm", "-u", str(exe)], f"case{case}-undefined.log")
                if undefined.strip():
                    raise RuntimeError("unresolved symbols in linked kernel")
                cmd = ["qemu-system-riscv64", "-machine", "virt", "-bios", "default",
                       "-m", "128M", "-smp", "1", "-nographic", "-kernel", str(exe)]
                commands.append(cmd)
                save_json(out / "commands.json", commands)
                process = subprocess.Popen(cmd, cwd=out, stdout=subprocess.PIPE,
                                           stderr=subprocess.STDOUT)
                bounded = False
                try:
                    output, _ = process.communicate(timeout=args.timeout)
                except subprocess.TimeoutExpired:
                    bounded = True
                    process.terminate()
                    try:
                        output, _ = process.communicate(timeout=5)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        output, _ = process.communicate(timeout=5)
                (out / f"case{case}-run.log").write_bytes(output)
                save_json(out / f"case{case}-status.json", {
                    "exit": process.returncode, "bounded_stop": bounded,
                    "ELF_sha256": hashlib.sha256(exe.read_bytes()).hexdigest()})
                if not bounded:
                    raise RuntimeError("QEMU exited before bounded test halt")
            text = output.decode("utf-8", errors="replace")
            if "B_KSTACK resource/alignment/OOM/reuse: PASS" not in text:
                raise RuntimeError("missing resource test marker")
            panics = [line for line in text.splitlines() if "PANIC:" in line]
            if case == 0:
                ok = "B_KSTACK_SELFTEST: PASS" in text and not panics
            else:
                ok = (len(panics) == 1 and
                      panics[0].strip() == "PANIC: " + EXPECTED[case] and
                      "B_KSTACK_SELFTEST: PASS" not in text)
            if not ok:
                raise RuntimeError("unexpected success/panic markers")
            summary["cases"][case] = "PASS"
            print(f"{args.mode} case{case}: PASS", flush=True)
        if args.mode == "rv64":
            summary["A_B_target_integration"] = "PASS (isolated snapshot, not branch integration)"
        summary["result"] = "PASS"
        return 0
    except (OSError, RuntimeError, subprocess.SubprocessError) as exc:
        if active_case is not None:
            summary["cases"][active_case] = "FAIL_OR_ENV_ERROR"
        summary["result"] = "FAIL_OR_ENV_ERROR"
        summary["error"] = str(exc)
        print(str(exc), file=sys.stderr)
        return 1
    finally:
        save_json(out / "summary.json", summary)


if __name__ == "__main__":
    raise SystemExit(main())
