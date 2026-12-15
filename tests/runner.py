"""Build with A's Makefile and capture one explicitly configured QEMU boot.

No QEMU arguments or success markers are guessed.  Config JSON must contain
build/qemu argv arrays and success_pattern/panic_pattern from verified A logs.
This runner does not format, restore, or rebuild disk images.
"""

import argparse
import json
import math
import os
from pathlib import Path
import queue
import re
import signal
import subprocess
import threading
import time
from datetime import datetime, timezone


def stop_process(proc):
    """Terminate only this runner's child process tree, and wait for exit."""
    if proc.poll() is None:
        if os.name == "nt":
            result = subprocess.run(
                ["taskkill", "/PID", str(proc.pid), "/T", "/F"],
                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
            if result.returncode and proc.poll() is None:
                proc.kill()  # Restricted Windows hosts may deny taskkill.
        else:
            try:
                os.killpg(proc.pid, signal.SIGTERM)
            except ProcessLookupError:
                pass
        try:
            proc.wait(timeout=3)
        except subprocess.TimeoutExpired:
            if os.name == "nt":
                proc.kill()
            else:
                try:
                    os.killpg(proc.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
            proc.wait()


def capture(argv, cwd, logfile, timeout, success_pattern=None, panic_pattern=None):
    """Capture a subprocess.  Host fixture tests do not constitute QEMU tests."""
    if not isinstance(argv, list) or not argv or not all(isinstance(x, str) and x for x in argv):
        raise ValueError("command must be a nonempty argv array")
    if not isinstance(timeout, (int, float)) or not math.isfinite(timeout) or timeout <= 0:
        raise ValueError("timeout must be finite and positive")
    success = re.compile(success_pattern.encode("utf-8")) if success_pattern else None
    panic = re.compile(panic_pattern.encode("utf-8")) if panic_pattern else None
    options = ({"creationflags": subprocess.CREATE_NEW_PROCESS_GROUP}
               if os.name == "nt" else {"start_new_session": True})
    started = time.monotonic()
    with Path(logfile).open("xb") as log:
        try:
            proc = subprocess.Popen(argv, cwd=cwd, stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, shell=False, **options)
        except OSError as exc:
            log.write(str(exc).encode("utf-8"))
            return {"status": "ENV_ERROR", "returncode": None, "detail": str(exc)}
        chunks = queue.Queue()

        def read_output():
            try:
                while True:
                    data = os.read(proc.stdout.fileno(), 4096)
                    if not data:
                        break
                    chunks.put(data)
            finally:
                chunks.put(None)

        reader = threading.Thread(target=read_output, daemon=True)
        reader.start()
        tail = b""
        status = None
        panic_deadline = None
        try:
            while True:
                now = time.monotonic()
                remaining = timeout - (now - started)
                if panic_deadline is not None:
                    remaining = min(remaining, panic_deadline - now)
                if remaining <= 0:
                    status = "PANIC" if panic_deadline is not None else "TIMEOUT"
                    break
                try:
                    data = chunks.get(timeout=min(remaining, 0.05))
                except queue.Empty:
                    continue
                if data is None:
                    # A closed output pipe is not proof that the process exited.
                    try:
                        proc.wait(timeout=max(0.001, timeout - (time.monotonic() - started)))
                        status = "EXIT"
                    except subprocess.TimeoutExpired:
                        status = "TIMEOUT"
                    if panic_deadline is not None:
                        status = "PANIC"
                    break
                log.write(data)
                log.flush()
                tail = (tail + data)[-65536:]
                panic_match = panic.search(tail) if panic else None
                if panic_match:
                    if panic_deadline is None:
                        panic_deadline = time.monotonic() + 0.5
                    if bytes([10]) in tail[panic_match.end():]:
                        status = "PANIC"
                        break
                if panic_deadline is None and success and success.search(tail):
                    status = "MATCH"
                    break
        finally:
            stop_process(proc)
            reader.join(timeout=3)
            # Preserve output already emitted before termination; panic wins.
            while True:
                try:
                    data = chunks.get_nowait()
                except queue.Empty:
                    break
                if data:
                    log.write(data)
                    tail = (tail + data)[-65536:]
                    if panic and panic.search(tail):
                        status = "PANIC"
            proc.stdout.close()
    return {"status": status, "returncode": proc.returncode,
            "duration_ms": round((time.monotonic() - started) * 1000)}


def run_case(project, config, out):
    """Use the caller's reviewed build/QEMU commands, never a second Makefile."""
    project = Path(project).resolve()
    out = Path(out).resolve()
    out.mkdir(parents=True, exist_ok=False)
    result = {"schema": 1, "started_utc": datetime.now(timezone.utc).isoformat(),
              "project": str(project), "config": config,
              "scope": "boot only; not U-mode or full kernel acceptance"}
    try:
        makefile = Path(config.get("build_makefile", "Makefile"))
        if makefile.is_absolute() or ".." in makefile.parts:
            raise ValueError("build_makefile must be a project-relative path")
        if not (project / makefile).is_file():
            raise ValueError("the configured actual Makefile is absent")
        if config.get("schema") != 1:
            raise ValueError("config schema must be 1")
        for key in ("success_pattern", "panic_pattern"):
            if not isinstance(config.get(key), str) or not config[key]:
                raise ValueError(key + " must come from verified A output")
        build = capture(config["build"], project, out / "build.log",
                        config.get("build_timeout", 120))
        result["build"] = build
        if build["status"] != "EXIT" or build["returncode"] != 0:
            result["status"] = (build["status"] if build["status"] in ("ENV_ERROR", "TIMEOUT")
                                else "BUILD_FAIL")
        else:
            boot = capture(config["qemu"], project, out / "serial.log",
                           config.get("boot_timeout", 30),
                           config["success_pattern"], config["panic_pattern"])
            result["boot"] = boot
            result["status"] = ("BOOT_OK" if boot["status"] == "MATCH" else
                                "BOOT_FAIL" if boot["status"] == "EXIT" else boot["status"])
    except (ValueError, KeyError, TypeError, OSError, re.error) as exc:
        result.update(status="ENV_ERROR", detail=str(exc))
    (out / "result.json").write_text(json.dumps(result, ensure_ascii=False, indent=2),
                                     encoding="utf-8")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--project", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--config", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    try:
        config = json.loads(args.config.read_text(encoding="utf-8"))
        if not isinstance(config, dict):
            raise ValueError("config must be a JSON object")
        result = run_case(args.project, config, args.out)
    except (OSError, ValueError) as exc:
        print("ENV_ERROR: " + str(exc))
        return 2
    print(json.dumps(result, ensure_ascii=False, indent=2))
    return 0 if result["status"] == "BOOT_OK" else 2 if result["status"] == "ENV_ERROR" else 1


if __name__ == "__main__":
    raise SystemExit(main())
