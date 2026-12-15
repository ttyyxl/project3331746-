"""Run B phase-two host and RV64/QEMU acceptance against the pinned A2 snapshot.

A2 is pinned to commit 17058f02ee800e1f536132ea8630e6110cdf1245.
A-owned timer API/proc_tick runtime tests are not rerun here: the target flow
checks the immutable A2 source and its rearm-before-proc_tick contract, then
runs B's own P2-05B scheduler sleep/idle/WFI wakeup integration test.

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


A2_COMMIT = "17058f02ee800e1f536132ea8630e6110cdf1245"


def command_version(name, args):
    executable = shutil.which(name)
    if not executable:
        return {"available": False, "path": None, "version": "NOT_FOUND"}
    try:
        result = subprocess.run(
            [executable, *args],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            timeout=10,
            check=False,
        )
        lines = result.stdout.splitlines()
        first = lines[0] if lines else ""
        return {
            "available": result.returncode == 0,
            "path": executable,
            "version": first,
            "returncode": result.returncode,
        }
    except (OSError, subprocess.SubprocessError) as exc:
        return {
            "available": False,
            "path": executable,
            "version": "ERROR: " + str(exc),
        }


def git_value(root, *args):
    try:
        return subprocess.check_output(
            ["git", *args],
            cwd=root,
            text=True,
            stderr=subprocess.STDOUT,
        ).strip()
    except (OSError, subprocess.CalledProcessError) as exc:
        return "UNAVAILABLE: " + str(exc)


def run_step(root, out, name, argv, timeout=180):
    log = out / (name + ".log")
    try:
        result = subprocess.run(
            argv,
            cwd=root,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            timeout=timeout,
            check=False,
        )
        log.write_bytes(result.stdout)
        status = "PASS" if result.returncode == 0 else "FAIL"
        if name == "host-python-tests" and (
                b"skipped=" in result.stdout or b"Ran 0 tests" in result.stdout or
                b"skipped " in result.stdout):
            status = "INCOMPLETE"
        print(name, status, flush=True)
        return {
            "name": name,
            "status": status,
            "returncode": result.returncode,
            "command": argv,
            "log": str(log.relative_to(root)),
        }
    except subprocess.TimeoutExpired as exc:
        output = exc.stdout or b""
        if isinstance(output, str):
            output = output.encode("utf-8", errors="replace")
        log.write_bytes(output + b"\nTIMEOUT\n")
        return {
            "name": name,
            "status": "TIMEOUT",
            "returncode": None,
            "command": argv,
            "log": str(log.relative_to(root)),
        }
    except OSError as exc:
        log.write_text(str(exc), encoding="utf-8")
        return {
            "name": name,
            "status": "ENV_ERROR",
            "returncode": None,
            "command": argv,
            "log": str(log.relative_to(root)),
            "detail": str(exc),
        }


def add_not_run(results, names, reason):
    completed = {item["name"] for item in results}
    for name in names:
        if name not in completed:
            results.append({
                "name": name,
                "status": "NOT_RUN",
                "reason": reason,
            })


def main():
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--out",
        type=Path,
        default=None,
        help="new evidence directory, e.g. build/b-phase2-a2-acceptance-01",
    )
    parser.add_argument(
        "--target",
        action="store_true",
        help="also run A2-backed RV64/QEMU checks; intended for the Ubuntu VM",
    )
    parser.add_argument(
        "--a2-root",
        type=Path,
        default=Path("build/a2-17058f0"),
        help="immutable A2 17058f0 source snapshot",
    )
    args = parser.parse_args()

    if args.out is None:
        number = 1
        while True:
            candidate = root / "build" / f"b-phase2-final-acceptance-20261213-{number:02d}"
            if not candidate.exists() and not candidate.is_symlink():
                args.out = candidate
                break
            number += 1
    out = args.out if args.out.is_absolute() else root / args.out
    out = out.resolve()
    try:
        out.relative_to(root.resolve())
    except ValueError:
        parser.error("--out must remain inside the repository")
    if out.exists() or out.is_symlink():
        parser.error("--out must be a new directory; previous evidence is never overwritten")

    a2_root = args.a2_root if args.a2_root.is_absolute() else root / args.a2_root
    a2_root = a2_root.resolve()

    out.mkdir(parents=True, exist_ok=False)
    print("EVIDENCE=" + str(out), flush=True)
    import hashlib
    sources = {str(p.relative_to(root)): hashlib.sha256(p.read_bytes()).hexdigest()
               for folder in ("arch", "mm", "include", "tests", "kernel", "tools", "user")
               for p in sorted((root / folder).rglob("*"))
               if p.is_file() and (p.suffix in (".c", ".h", ".S", ".py", ".ld", ".json")
                                   or p.name == "Makefile")}
    (out / "sources.json").write_text(json.dumps(sources, indent=2) + "\n")

    environment = {
        "python": command_version(sys.executable, ["--version"]),
        "make": command_version("make", ["--version"]),
        "host_cc": command_version("cc", ["--version"]),
        "rv64_gcc": command_version("riscv64-unknown-elf-gcc", ["--version"]),
        "qemu": command_version("qemu-system-riscv64", ["--version"]),
        "A2_expected_commit": A2_COMMIT,
        "A2_snapshot": str(a2_root),
        "git_branch": git_value(root, "branch", "--show-current"),
        "git_head": git_value(root, "rev-parse", "HEAD"),
        "git_status": git_value(root, "status", "--short", "--branch"),
    }
    (out / "environment.json").write_text(
        json.dumps(environment, indent=2, ensure_ascii=False) + "\n",
        encoding="utf-8",
    )

    results = []
    py = sys.executable

    results.append(run_step(root, out, "host-python-tests", [
        py, "-B", "-m", "unittest", "discover",
        "-s", "tests", "-p", "test_*.py", "-v",
    ], 240))

    if results[-1]["status"] == "PASS":
        results.append(run_step(root, out, "kstack-host-tests", [
            py, "-B", "tests/run_proc_kstack_tests.py",
            "--mode", "host",
            "--out", str((out / "kstack-host").relative_to(root)),
        ], 180))

    target_steps = (
        "check-a2-snapshot",
        "kstack-rv64-qemu",
        "kernel-rv64-qemu-cases",
        "p2-05b-timer-idle-rv64-qemu",
        "phase2-life",
        "user-elf-check-inspect-embed",
    )

    if args.target and all(item["status"] == "PASS" for item in results):
        results.append(run_step(root, out, "check-a2-snapshot", [
            py, "-B", "tests/check_a2_dependency.py",
            "--a2-root", str(a2_root),
        ], 30))
        if not a2_root.is_dir():
            results[-1]["status"] = "BLOCKED_BY_A"

        if results[-1]["status"] == "PASS":
            results.append(run_step(root, out, "kstack-rv64-qemu", [
                py, "-B", "tests/run_proc_kstack_tests.py",
                "--mode", "rv64",
                "--a2-root", str(a2_root),
                "--out", str((out / "kstack-rv64").relative_to(root)),
            ], 300))

        if results[-1]["status"] == "PASS":
            build_out = out / "target-build"
            results.append(run_step(root, out, "kernel-rv64-qemu-cases", [
                py, "-B", "tests/run_b_target_cases.py",
                "--out", str((out / "target-results").relative_to(root)),
                "--build-out", str(build_out.relative_to(root)),
                "--a2-root", str(a2_root),
            ], 600))

        if results[-1]["status"] == "PASS":
            timer_idle_out = out / "p2-05b-timer-idle"
            timer_idle_build = out / "p2-05b-timer-idle-build"
            results.append(run_step(root, out, "p2-05b-timer-idle-rv64-qemu", [
                py, "-B", "tests/run_proc_timer_idle_rv64.py",
                "--a2-root", str(a2_root),
                "--out", str(timer_idle_out.relative_to(root)),
                "--build-out", str(timer_idle_build.relative_to(root)),
            ], 300))

        if results[-1]["status"] == "PASS":
            results.append(run_step(root, out, "phase2-life", [
                py, "-B", "tests/run_phase2_life.py", "--a2-root", str(a2_root),
                "--out", str(out / "phase2-life"),
            ], 240))

        if results[-1]["status"] == "PASS":
            user_out = out / "user-build"
            user_out_arg = os.path.relpath(user_out, root / "user")
            results.append(run_step(root, out, "user-elf-check-inspect-embed", [
                "make", "-C", "user", "check", "inspect", "embed",
                "OUT=" + Path(user_out_arg).as_posix(),
            ], 180))

    if args.target and not all(item["status"] == "PASS" for item in results):
        add_not_run(
            results,
            target_steps,
            "stopped after a previous host or target failure",
        )

    host_names = {"host-python-tests", "kstack-host-tests"}
    host_items = [item for item in results if item["name"] in host_names]
    host_ok = (
        len(host_items) == 2
        and all(item["status"] == "PASS" for item in host_items)
    )

    target_items = [item for item in results if item["name"] not in host_names]
    target_ok = (
        bool(target_items)
        and all(item["status"] == "PASS" for item in target_items)
        if args.target else False
    )

    blocked = any(item["status"] == "BLOCKED_BY_A" for item in results)
    summary = {
        "schema": 3,
        "production_user_trap": "BLOCKED_BY_A",
        "hardware_user_preemption": "BLOCKED_BY_A",
        "user_fork_return": "BLOCKED_BY_A",
        "FD_cwd": "DEPENDENT_ON_C",
        "started_utc": datetime.now(timezone.utc).isoformat(),
        "A2_commit": A2_COMMIT,
        "scope": (
            "B phase-two regression against immutable A2 17058f0: "
            "P2-01 FIFO/RR runqueue, P2-02A EMBRYO-to-RUNNABLE publication, "
            "P2-02B scheduler state transitions/first-run context, "
            "P2-02C scheduler-loop/proc_yield using A2 arch_context_switch, "
            "P2-03A channel sleep/wakeup plus sleeping mutex, "
            "P2-03B proc_tick-based sleep/wakeup, "
            "P2-04A/B process exit and deferred teardown (existing case 10 "
            "uses the B-side aspace API test double), and P2-05B B scheduler "
            "sleep/idle/WFI wakeup with A2 timer IRQ/rearm/context switch. "
            "A-owned timer API/proc_tick runtime evidence is not rerun; "
            "check-a2-snapshot verifies the pinned source hashes and "
            "rearm-before-proc_tick source contract only. "
            "Idle uses an aspace double. phase2-life links merged MM, fork/wait "
            "and injected quantum events on real stacks with wrapped user return. "
            "Overall status covers only B independent tests."
        ),
        "A_owned_timer_runtime_tests": "NOT_RERUN_BY_DESIGN",
        "host_status": "PASS" if host_ok else "FAIL",
        "target_status": (
            "BLOCKED_BY_A" if blocked else
            ("PASS" if target_ok else "FAIL") if args.target else "NOT_RUN"
        ),
        "overall_status": (
            "PASS" if host_ok and args.target and target_ok else
            "FAIL" if any(i["status"] in {"FAIL", "TIMEOUT", "ENV_ERROR"} for i in results)
            else "INCOMPLETE"
        ),
        "results": results,
        "evidence_directory": str(out.relative_to(root)),
    }
    (out / "summary.json").write_text(
        json.dumps(summary, indent=2, ensure_ascii=False) + "\n",
        encoding="utf-8",
    )
    print(json.dumps(summary, indent=2, ensure_ascii=False))
    if not args.target:
        return 0 if host_ok else 1
    return 0 if summary["overall_status"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
