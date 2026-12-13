"""Build and run B timed-sleep/idle wakeup against the immutable A2 snapshot."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys

from runner import capture

A2_COMMIT = "17058f02ee800e1f536132ea8630e6110cdf1245"


def write_json(path, value):
    path.write_text(json.dumps(value, indent=2, ensure_ascii=False) + "\n",
                    encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--a2-root", type=Path, default=Path("build/a2-17058f0"))
    parser.add_argument("--out", type=Path, required=True,
                        help="fresh evidence directory under repository root")
    parser.add_argument("--build-out", type=Path, required=True,
                        help="fresh build directory under repository root")
    parser.add_argument("--timeout", type=float, default=20)
    args = parser.parse_args()
    if args.timeout <= 0 or args.timeout > 120:
        parser.error("timeout must be in (0, 120]")

    root = Path(__file__).resolve().parents[1]
    a2_root = (args.a2_root if args.a2_root.is_absolute()
               else root / args.a2_root).resolve()
    out = (args.out if args.out.is_absolute() else root / args.out).resolve()
    build_out = (args.build_out if args.build_out.is_absolute()
                 else root / args.build_out).resolve()
    for path, label in ((out, "evidence"), (build_out, "build")):
        try:
            path.relative_to(root.resolve())
        except ValueError:
            parser.error(label + " path must remain inside repository")
        if path.exists() or path.is_symlink():
            parser.error(label + " path must be new; existing evidence is preserved")
    if not a2_root.is_dir():
        parser.error("A2 snapshot is missing: " + str(a2_root))

    out.mkdir(parents=True, exist_ok=False)
    summary = {
        "schema": 1,
        "scope": "B real scheduler timed sleep/idle/WFI wakeup with A2 real timer IRQ/rearm/return and A2 real context switch; address-space API is a test double; no user-mode, preemption, proc_wait/fork or FD/cwd teardown",
        "A2_commit": A2_COMMIT,
        "A2_root": str(a2_root),
        "build_status": "NOT_RUN",
        "elf_inspection": "NOT_RUN",
        "qemu_status": "NOT_RUN",
        "overall_status": "NOT_RUN",
    }
    commands = []
    write_json(out / "summary.json", summary)
    write_json(out / "commands.json", commands)

    try:
        check_cmd = [sys.executable, "-B", str(root / "tests/check_a2_dependency.py"),
                     "--a2-root", str(a2_root)]
        commands.append(check_cmd)
        check = subprocess.run(check_cmd, cwd=root, stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, check=False, text=True)
        (out / "a2-dependency-check.log").write_text(check.stdout, encoding="utf-8")
        write_json(out / "commands.json", commands)
        if check.returncode != 0:
            raise RuntimeError("A2 dependency check failed; see a2-dependency-check.log")

        make_cmd = ["make", "-B", "-C", "tests", "timer-idle",
                    "A2_ROOT=" + str(a2_root), "OUT=" + str(build_out)]
        commands.append(make_cmd)
        write_json(out / "commands.json", commands)
        build = subprocess.run(make_cmd, cwd=root, stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, check=False, text=True,
                               timeout=180)
        (out / "build.log").write_text(build.stdout, encoding="utf-8")
        summary["build_returncode"] = build.returncode
        summary["build_status"] = "PASS" if build.returncode == 0 else "FAIL"
        if build.returncode != 0:
            raise RuntimeError("RV64 timer/idle build failed; see build.log")

        elf = build_out / "kernel-timer-idle.elf"
        if not elf.is_file():
            raise RuntimeError("timer/idle ELF was not produced")
        inspect_cmds = {
            "readelf": ["riscv64-unknown-elf-readelf", "-h", "-l", str(elf)],
            "nm": ["riscv64-unknown-elf-nm", "-a", str(elf)],
            "undefined": ["riscv64-unknown-elf-nm", "-u", str(elf)],
            "objdump": ["riscv64-unknown-elf-objdump", "-d", str(elf)],
        }
        inspected = {}
        for label, cmd in inspect_cmds.items():
            commands.append(cmd)
            result = subprocess.run(cmd, cwd=root, stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, check=False, text=True,
                                    timeout=30)
            (out / (label + ".log")).write_text(result.stdout, encoding="utf-8")
            if result.returncode != 0:
                raise RuntimeError(label + " inspection failed")
            inspected[label] = result.stdout
        write_json(out / "commands.json", commands)

        if "ELF64" not in inspected["readelf"] or "RISC-V" not in inspected["readelf"]:
            raise RuntimeError("built image is not ELF64 RISC-V")
        if inspected["undefined"].strip():
            raise RuntimeError("ELF contains unresolved symbols")
        required_symbols = ["arch_context_switch", "arch_timer_init", "arch_timer_rearm",
                            "arch_timer_stop", "arch_kernel_irq_dispatch", "proc_tick",
                            "proc_scheduler_idle_wait", "proc_sleep_ticks"]
        absent = [symbol for symbol in required_symbols
                  if not re.search(r"\b" + re.escape(symbol) + r"\b", inspected["nm"])]
        if absent:
            raise RuntimeError("required A2/B target symbols absent: " + ", ".join(absent))
        idle_body = re.search(
            r"<proc_arch_idle_wait>:\s*\n(.*?)(?=\n[0-9a-fA-F]+ <|\Z)",
            inspected["objdump"], re.S)
        if idle_body is None or not re.search(r"\bwfi\b", idle_body.group(1)):
            raise RuntimeError("ELF does not show WFI inside proc_arch_idle_wait")
        summary["elf_inspection"] = "PASS"
        summary["ELF_sha256"] = hashlib.sha256(elf.read_bytes()).hexdigest()

        qemu_cmd = ["qemu-system-riscv64", "-machine", "virt", "-bios", "default",
                    "-m", "128M", "-smp", "1", "-nographic", "-kernel", str(elf)]
        commands.append(qemu_cmd)
        write_json(out / "commands.json", commands)
        qemu = capture(qemu_cmd, root, out / "serial.log", args.timeout,
                       success_pattern="B_P2_05B_TIMER_IDLE: PASS",
                       panic_pattern="PANIC:")
        summary["qemu_status"] = qemu["status"]
        summary["qemu_returncode"] = qemu.get("returncode")
        summary["qemu_duration_ms"] = qemu.get("duration_ms")
        if qemu["status"] != "MATCH":
            raise RuntimeError("QEMU did not reach the verified PASS marker: " + qemu["status"])
        serial = (out / "serial.log").read_text(encoding="utf-8", errors="replace")
        required_markers = ["A2_REAL_TIMER_IDLE_TEST: START", "B_P2_05B_SLEEP: ENTER",
                            "B_P2_05B_REPEAT: OK", "B_P2_05B_LAST_EXIT: OK",
                            "B_P2_05B_TIMER_IDLE: PASS"]
        if any(marker not in serial for marker in required_markers):
            raise RuntimeError("serial log is missing one or more required milestones")
        if "PANIC:" in serial:
            raise RuntimeError("panic marker found in serial log")

        summary["overall_status"] = "PASS"
        summary["result"] = "PASS"
        return 0
    except (OSError, RuntimeError, subprocess.SubprocessError) as exc:
        summary["overall_status"] = "FAIL_OR_ENV_ERROR"
        summary["error"] = str(exc)
        print(str(exc), file=sys.stderr)
        return 1
    finally:
        write_json(out / "summary.json", summary)
        write_json(out / "commands.json", commands)


if __name__ == "__main__":
    raise SystemExit(main())
