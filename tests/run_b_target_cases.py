"""Run normal and expected-panic target cases.  Requires real RV64/QEMU tools."""

import argparse
import copy
import json
import os
import re
import subprocess
from pathlib import Path

from runner import run_case


def inspect_elf(exe, out, case):
    """Check target ELF metadata, unresolved symbols, and lock ordering."""
    tools = {
        "readelf": ["riscv64-unknown-elf-readelf", "-h", "-l", str(exe)],
        "objdump": ["riscv64-unknown-elf-objdump", "-d", str(exe)],
        "undefined": ["riscv64-unknown-elf-nm", "-u", str(exe)],
    }
    captured = {}
    for name, argv in tools.items():
        try:
            result = subprocess.run(argv, stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, timeout=30,
                                    check=False)
        except (OSError, subprocess.SubprocessError) as exc:
            return {"status": "ENV_ERROR", "detail": str(exc)}
        data = result.stdout
        (out / (name + ".log")).write_bytes(data)
        if result.returncode != 0:
            return {"status": "FAIL", "detail": name + " exit " + str(result.returncode)}
        captured[name] = data.decode("utf-8", errors="replace")

    header = captured["readelf"]
    if "ELF64" not in header or "RISC-V" not in header:
        return {"status": "FAIL", "detail": "ELF is not ELF64 RISC-V"}
    if captured["undefined"].strip():
        return {"status": "FAIL", "detail": "unresolved symbols in target ELF"}

    atomic = {"acquire_ordering": "NOT_CHECKED", "release_ordering": "NOT_CHECKED"}
    if case in (6, 7, 8, 9, 10):
        try:
            symbols = subprocess.run(
                ["riscv64-unknown-elf-nm", "-n", str(exe)],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                timeout=30, check=False)
        except (OSError, subprocess.SubprocessError) as exc:
            return {"status": "ENV_ERROR", "detail": str(exc)}
        (out / "defined-symbols.log").write_bytes(symbols.stdout)
        if symbols.returncode != 0 or not re.search(
                rb"\b[TR]\s+arch_context_switch\b", symbols.stdout):
            return {"status": "FAIL", "detail": "A3 arch_context_switch is not linked"}
    if case == 0:
        disassembly = captured["objdump"]

        def function_body(name):
            match = re.search(r"<" + re.escape(name) + r">:\s*\n(.*?)(?=\n[0-9a-fA-F]+ <|\Z)",
                              disassembly, re.S)
            return match.group(1) if match else ""

        lock_body = function_body("spin_lock")
        unlock_body = function_body("spin_unlock")
        acquire = re.search(
            r"\b(?:amo\w*|lr\.w)(?:\.\w+)*\.aq(?:rl)?\b", lock_body)
        release_rl = re.search(
            r"\b(?:amo\w*|sc\.w)(?:\.\w+)*\.rl(?:aq)?\b", unlock_body)
        unlock_lines = unlock_body.splitlines()
        fence_positions = [i for i, line in enumerate(unlock_lines)
                           if re.search(r"\bfence\s+[a-z]+\s*,\s*[a-z]+", line)]
        plain_store_positions = [i for i, line in enumerate(unlock_lines)
                                 if re.search(r"\bamoswap\.w(?:\s|$)", line)]
        release_fence = any(fence < store for fence in fence_positions
                            for store in plain_store_positions)
        release = bool(release_rl or release_fence)
        atomic = {"acquire_ordering": "PASS" if acquire else "FAIL",
                  "release_ordering": "PASS" if release else "FAIL",
                  "acquire_function_found": bool(lock_body),
                  "release_function_found": bool(unlock_body)}
        (out / "atomic-order.json").write_text(
            json.dumps(atomic, indent=2) + "\n", encoding="utf-8")
        if not acquire or not release:
            return {"status": "FAIL", "detail": "acquire/release not proven in spin_lock/spin_unlock disassembly",
                    "atomic_ordering": atomic}
    return {"status": "PASS", "atomic_ordering": atomic}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True,
                        help="fresh directory for logs/results")
    parser.add_argument("--build-out", type=Path, default=Path("build/b-selftest-v01"),
                        help="fresh build directory, relative to repository root")
    parser.add_argument("--a-root", type=Path, default=Path("build/a-cbc45c5"))
    parser.add_argument("--m-root", type=Path, default=Path("build/a-30d2ce9"))
    parser.add_argument("--a3-root", type=Path, default=Path("build/a3-674010f"))
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    out = args.out if args.out.is_absolute() else root / args.out
    build_out = args.build_out if args.build_out.is_absolute() else root / args.build_out
    a_root = args.a_root if args.a_root.is_absolute() else root / args.a_root
    m_root = args.m_root if args.m_root.is_absolute() else root / args.m_root
    a3_root = args.a3_root if args.a3_root.is_absolute() else root / args.a3_root
    out = out.resolve()
    build_out = build_out.resolve()
    a_root = a_root.resolve()
    m_root = m_root.resolve()
    a3_root = a3_root.resolve()
    for path, label in ((out, "results"), (build_out, "build")):
        try:
            path.relative_to(root.resolve())
        except ValueError:
            parser.error(label + " path must remain inside the repository")
        if path.exists() or path.is_symlink():
            parser.error(label + " path must be new; existing evidence is preserved")
    if not a_root.is_dir() or not m_root.is_dir() or not a3_root.is_dir():
        parser.error("A_ROOT/M_ROOT/A3_ROOT snapshots are missing; prepare the reviewed A snapshots first")
    out.mkdir(parents=True, exist_ok=False)
    base = json.loads((root / "tests/boot_b_v01.json").read_text(encoding="utf-8"))
    expected = {0: None, 1: "spin_lock: recursive lock",
                2: "spin_unlock: IRQ nesting underflow/unheld lock",
                3: "proc_exit: scheduler not started",
                4: "spin: SIE enabled inside critical section",
                5: "spin_unlock: SIE enabled while locked",
                6: None, 7: None, 8: None, 9: None, 10: None}
    def make_path(path):
        return Path(os.path.relpath(path, root / "tests")).as_posix()
    a_make = make_path(a_root)
    m_make = make_path(m_root)
    build_make = make_path(build_out)
    summary = []
    for case, message in expected.items():
        config = copy.deepcopy(base)
        config["build"][-1] = "CASE=" + str(case)
        a3_make = make_path(a3_root)
        config["build"].extend(["A_ROOT=" + a_make, "M_ROOT=" + m_make,
                                "A3_ROOT=" + a3_make, "OUT=" + build_make])
        config["qemu"][-1] = (build_out / f"kernel-case{case}.elf").relative_to(root).as_posix()
        case_out = out / f"case-{case}"
        result = run_case(root, config, case_out)
        if message is None:
            passed = result["status"] == "BOOT_OK"
            if case == 10:
                log = case_out / "serial.log"
                output = log.read_text(encoding="utf-8", errors="replace") if log.exists() else ""
                passed = passed and "B_PROCESS_EXIT_REAP: PASS" in output
        else:
            log = case_out / "serial.log"
            output = log.read_text(encoding="utf-8", errors="replace") if log.exists() else ""
            panic_lines = [line.strip() for line in output.splitlines()
                           if "PANIC:" in line]
            passed = (result["status"] == "PANIC" and
                      panic_lines == ["PANIC: " + message])
        inspection = {"status": "NOT_RUN"}
        if passed:
            exe = build_out / f"kernel-case{case}.elf"
            inspection = inspect_elf(exe, case_out, case)
            passed = inspection["status"] == "PASS"
        summary.append({"case": case, "expected_panic": message,
                        "actual_status": result["status"],
                        "inspection": inspection, "passed": passed})
        print(json.dumps(summary[-1]))
        if not passed:
            # Do not continue target execution after the first failed case.
            # Keep the unexecuted cases explicit rather than implying PASS.
            for pending, pending_message in expected.items():
                if pending > case:
                    summary.append({"case": pending, "expected_panic": pending_message,
                                    "actual_status": "NOT_RUN", "passed": False,
                                    "reason": "stopped after earlier failure"})
            break
    (out / "summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    return 0 if all(case["passed"] for case in summary) else 1


if __name__ == "__main__":
    raise SystemExit(main())
