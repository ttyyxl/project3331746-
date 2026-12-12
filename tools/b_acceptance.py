"""Run B's v0.1 host checks and, optionally, the Ubuntu RV64/QEMU checks.

The script is read-only with respect to Git. It never commits, pushes, merges,
cherry-picks, deletes prior evidence, or overwrites an existing output folder.
"""

import argparse
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys


def command_version(name, args):
    executable = shutil.which(name)
    if not executable:
        return {"available": False, "path": None, "version": "NOT_FOUND"}
    try:
        result = subprocess.run([executable, *args], stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, text=True, timeout=10,
                                check=False)
        first = result.stdout.splitlines()[0] if result.stdout.splitlines() else ""
        return {"available": result.returncode == 0, "path": executable,
                "version": first, "returncode": result.returncode}
    except (OSError, subprocess.SubprocessError) as exc:
        return {"available": False, "path": executable, "version": "ERROR: " + str(exc)}


def git_value(root, *args):
    try:
        return subprocess.check_output(["git", *args], cwd=root, text=True,
                                       stderr=subprocess.STDOUT).strip()
    except (OSError, subprocess.CalledProcessError) as exc:
        return "UNAVAILABLE: " + str(exc)


def run_step(root, out, name, argv, timeout=180):
    log = out / (name + ".log")
    try:
        result = subprocess.run(argv, cwd=root, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=timeout,
                                check=False)
        log.write_bytes(result.stdout)
        status = "PASS" if result.returncode == 0 else "FAIL"
        return {"name": name, "status": status, "returncode": result.returncode,
                "command": argv, "log": str(log.relative_to(root))}
    except subprocess.TimeoutExpired as exc:
        output = exc.stdout or b""
        if isinstance(output, str):
            output = output.encode("utf-8", errors="replace")
        log.write_bytes(output + b"\nTIMEOUT\n")
        return {"name": name, "status": "TIMEOUT", "returncode": None,
                "command": argv, "log": str(log.relative_to(root))}
    except OSError as exc:
        log.write_text(str(exc), encoding="utf-8")
        return {"name": name, "status": "ENV_ERROR", "returncode": None,
                "command": argv, "log": str(log.relative_to(root)), "detail": str(exc)}


def main():
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True,
                        help="new evidence directory, e.g. build/b-acceptance-v01-01")
    parser.add_argument("--target", action="store_true",
                        help="also run RV64/QEMU and user ELF builds; intended for Ubuntu VM")
    parser.add_argument("--a-root", type=Path, default=Path("build/a-cbc45c5"))
    parser.add_argument("--m-root", type=Path, default=Path("build/a-30d2ce9"))
    parser.add_argument("--a3-root", type=Path, default=Path("build/a3-674010f"))
    args = parser.parse_args()

    out = args.out if args.out.is_absolute() else root / args.out
    out = out.resolve()
    try:
        out.relative_to(root.resolve())
    except ValueError:
        parser.error("--out must remain inside the repository")
    if out.exists() or out.is_symlink():
        parser.error("--out must be a new directory; previous evidence is never overwritten")
    out.mkdir(parents=True, exist_ok=False)

    environment = {
        "python": command_version(sys.executable, ["--version"]),
        "make": command_version("make", ["--version"]),
        "host_cc": command_version("cc", ["--version"]),
        "rv64_gcc": command_version("riscv64-unknown-elf-gcc", ["--version"]),
        "qemu": command_version("qemu-system-riscv64", ["--version"]),
        "git_branch": git_value(root, "branch", "--show-current"),
        "git_head": git_value(root, "rev-parse", "HEAD"),
        "git_status": git_value(root, "status", "--short", "--branch"),
    }
    (out / "environment.json").write_text(
        json.dumps(environment, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    results = []
    py = sys.executable
    results.append(run_step(root, out, "host-python-tests", [
        py, "-B", "-m", "unittest", "discover", "-s", "tests", "-p", "test_*.py", "-v"], 180))
    if results[-1]["status"] == "PASS":
        results.append(run_step(root, out, "kstack-host-tests", [
            py, "-B", "tests/run_proc_kstack_tests.py", "--mode", "host",
            "--out", str((out / "kstack-host").relative_to(root))], 180))

    if args.target and all(item["status"] == "PASS" for item in results):
        a_root = args.a_root if args.a_root.is_absolute() else root / args.a_root
        m_root = args.m_root if args.m_root.is_absolute() else root / args.m_root
        a3_root = args.a3_root if args.a3_root.is_absolute() else root / args.a3_root
        results.append(run_step(root, out, "check-a-boot-snapshot", [
            py, "-B", "tests/check_a_dependency.py", "--a-root", str(a_root)], 30))
        if results[-1]["status"] == "PASS":
            results.append(run_step(root, out, "check-a-memory-snapshot", [
                py, "-B", "tests/check_a_dependency.py", "--a-root", str(m_root),
                "--memory"], 30))
        if results[-1]["status"] == "PASS":
            results.append(run_step(root, out, "check-a3-context-switch", [
                py, "-B", "tests/check_a_scheduler_dependency.py",
                "--a3-root", str(a3_root)], 30))
        if results[-1]["status"] == "PASS":
            results.append(run_step(root, out, "kstack-rv64-qemu", [
                py, "-B", "tests/run_proc_kstack_tests.py", "--mode", "rv64",
                "--a3-root", str(a3_root),
                "--out", str((out / "kstack-rv64").relative_to(root))], 300))
        if results[-1]["status"] == "PASS":
            build_out = out / "target-build"
            results.append(run_step(root, out, "kernel-rv64-qemu-cases", [
                py, "-B", "tests/run_b_target_cases.py",
                "--out", str((out / "target-results").relative_to(root)),
                "--build-out", str(build_out.relative_to(root)),
                "--a-root", str(a_root), "--m-root", str(m_root),
                "--a3-root", str(a3_root)], 600))
        if results[-1]["status"] == "PASS":
            user_out = out / "user-build"
            user_out_arg = os.path.relpath(user_out, root / "user")
            results.append(run_step(root, out, "user-elf-check-inspect-embed", [
                "make", "-C", "user", "check", "inspect", "embed",
                "OUT=" + Path(user_out_arg).as_posix()], 180))

    if args.target and not all(item["status"] == "PASS" for item in results):
        completed = {item["name"] for item in results}
        for name in ("check-a-boot-snapshot", "check-a-memory-snapshot",
                     "check-a3-context-switch", "kstack-rv64-qemu", "kernel-rv64-qemu-cases",
                     "user-elf-check-inspect-embed"):
            if name not in completed:
                results.append({"name": name, "status": "NOT_RUN",
                                "reason": "stopped after previous failure"})

    host_ok = all(item["status"] == "PASS" for item in results[:2])
    target_items = [item for item in results if item["name"] not in
                    ("host-python-tests", "kstack-host-tests")]
    target_ok = (all(item["status"] == "PASS" for item in target_items)
                 if args.target else False)
    summary = {
        "schema": 1,
        "started_utc": datetime.now(timezone.utc).isoformat(),
        "scope": "B regression plus P2-01 FIFO/RR runqueue, P2-02A EMBRYO-to-RUNNABLE publication, P2-02B scheduler state transitions/first-run context, P2-02C scheduler-loop/proc_yield integration with A3 arch_context_switch, P2-03A channel sleep/wakeup plus sleeping mutex, P2-03B proc_tick-based sleep/wakeup, and P2-04A/B process exit plus deferred stack/address-space teardown (Case 10 uses the B-side A-aspace API test double); no periodic hardware-timer integration, user-mode lifecycle, proc_wait/proc_fork, or C-owned FD/cwd teardown",
        "host_status": "PASS" if host_ok else "FAIL",
        "target_status": ("PASS" if target_ok else "FAIL") if args.target else "NOT_RUN",
        "overall_status": "PASS" if host_ok and args.target and target_ok else "INCOMPLETE",
        "results": results,
        "evidence_directory": str(out.relative_to(root)),
    }
    (out / "summary.json").write_text(
        json.dumps(summary, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(json.dumps(summary, indent=2, ensure_ascii=False))
    return 0 if summary["overall_status"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
