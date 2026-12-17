"""Monitor-controlled termination. Only complete serial lines count."""
import json
import re
import subprocess as sp
import time

BAD = re.compile(r'panic|fail(?:ed)?\b|unexpected|fatal|unhandled|exception', re.I)

def verdict(text, markers):
    if BAD.search(text):
        return "failure"
    lines = text.split("\n")[:-1]
    lines = [s.rstrip("\r") for s in lines]
    last = -1
    for marker in markers:
        n = lines.count(marker)
        if n > 1:
            return "duplicate"
        if not n:
            return "pending"
        index = lines.index(marker)
        if index <= last:
            return "order"
        last = index
    return "complete"

def drive(args, cwd, serial, result, markers, timeout=120):
    end = time.monotonic()+timeout
    state = "startup"
    code = None
    with result.with_suffix(".monitor").open("xb") as log:
        try:
            with sp.Popen(args, cwd=cwd, stdin=sp.PIPE, stdout=log,
                          stderr=sp.STDOUT) as proc:
                try:
                    while True:
                        if proc.poll() is not None:
                            state = "early exit"
                            break
                        if time.monotonic() >= end:
                            state = "timeout"
                            break
                        state = verdict(serial.read_text(errors="replace"),markers)
                        if state != "pending":
                            break
                        time.sleep(.05)
                    proc.communicate(b"quit\n",timeout=5)
                    code = proc.returncode
                    if state == "complete":
                        state = verdict(serial.read_text(errors="replace"),markers)
                finally:
                    if proc.poll() is None:
                        proc.kill()
                    code = proc.wait(timeout=5)
        except (OSError,sp.TimeoutExpired) as exc:
            state = str(exc)
    ok = state == "complete" and code == 0
    result.write_text(json.dumps(dict(command=args,status=state,exit_code=code,
                                      required=markers,passed=ok),indent=2))
    return ok
