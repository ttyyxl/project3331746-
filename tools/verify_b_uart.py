"""Isolated B + A UART candidate checks. No Console implementation or disk."""
from pathlib import Path
import json
import os
import shutil
import socket
import subprocess as sp
import tempfile
import time

from b_serial import verdict

ROOT = Path(__file__).resolve().parents[1]
A = "721d7627804b32cfb46fc696f6e4e2633ba027a4"



def prepare(src):
    os.environ["B_MM_REPO"] = str(ROOT)
    for folder in ("arch", "drivers", "include", "kernel", "mm", "tests", "tools", "user"):
        shutil.copytree(ROOT/folder, src/folder, ignore=shutil.ignore_patterns("__pycache__", "*.pyc"))
    for name in ("Makefile", "mkfs.py"):
        shutil.copyfile(ROOT/name, src/name)
    for name in ("arch/riscv/kernel_irq.c", "arch/riscv/proc_user_trap.c",
                 "arch/riscv/user_return.c", "mm/kvm.c", "mm/elf.c", "kernel/uart_rx.c",
                 "include/kernel/uart_rx.h", "tests/test_uart_rx_host.py",
                 "tests/uart_rx_host_selftest.c", "tests/uart_user_spin.c"):
        (src/name).write_bytes(sp.check_output(["git", "show", A+":"+name], cwd=ROOT))

    # Only take the UART hunks from the three shared files at the pinned SHA.
    def splice(name, anchor, start, end, replace=False):
        lines = sp.check_output(["git", "show", A+":"+name], cwd=ROOT).decode().splitlines(True)
        data = (src/name).read_text()
        if data.count(anchor) != 1:
            raise ValueError(anchor)
        block = "".join(lines[start-1:end])
        (src/name).write_text(data.replace(anchor, block if replace else anchor+block))

    splice("Makefile", "INIT_USER_SOURCE := user/init.c\n", 134, 140)
    splice("Makefile", "INIT_ELF := $(BUILD)/init.elf\n", 167, 178)
    splice("kernel/main.c", "#include <kernel/uart.h>\n", 8, 10)
    splice("kernel/main.c", "    proc_init();\n", 111, 113)
    splice("kernel/main.c", '            if (mask != (1UL << 5))\n'
           '                panic("H2 boot: STIE");\n', 188, 193, True)
    splice("kernel/init.c", "static struct proc *boot_init;\n", 21, 50)
    splice("kernel/init.c", "    error = proc_prepare_first_run(p, arch_user_return);\n",
           107, 111, True)


def boot(out, tag, elf, required):
    serial = out/(tag+".serial.log")
    cmd = ["qemu-system-riscv64", "-machine", "virt", "-bios", "default",
           "-smp", "1", "-m", "128M", "-display", "none", "-serial", "stdio",
           "-monitor", "unix:monitor.sock,server=on,wait=off", "-kernel", str(elf)]
    with tempfile.TemporaryDirectory() as tmp, serial.open("xb") as stream, \
            sp.Popen(cmd, cwd=tmp, stdin=sp.PIPE, stdout=stream, stderr=sp.STDOUT) as q:
        deadline = time.monotonic()+90

        def wait_for(check):
            while q.poll() is None and time.monotonic() < deadline:
                s = serial.read_text(errors="replace")
                state = verdict(s, required)
                if state not in ("pending", "complete"):
                    raise RuntimeError((tag, state))
                if check(s):
                    return
                time.sleep(.02)
            raise RuntimeError(tag+" ended early or timed out")

        try:
            if tag == "reader":
                wait_for(lambda s: "waiting for 600 bytes" in s)
                for i in range(6):
                    time.sleep(.15)
                    q.stdin.write(bytes(97+j % 26 for j in range(i*100, i*100+100)))
                    q.stdin.flush()
                    wait_for(lambda s: s.count("UART probe: chunk received") == i+1)
            elif tag == "user":
                wait_for(lambda s: "H2: starting scheduler" in s)
                time.sleep(.5)
                q.stdin.write(b"Z")
                q.stdin.flush()
            wait_for(lambda s: verdict(s, required) == "complete")
            with socket.socket(socket.AF_UNIX) as monitor:
                monitor.settimeout(5)
                monitor.connect(tmp+"/monitor.sock")
                monitor.recv(4096)
                monitor.sendall(b"quit\n")
                code = q.wait(timeout=5)
        finally:
            if q.poll() is None:
                q.kill()
    passed = code == 0 and verdict(serial.read_text(errors="replace"), required) == "complete"
    (out/(tag+".json")).write_text(json.dumps(dict(command=cmd, required=required,
                                                   exit_code=code, passed=passed), indent=2))
    if not passed:
        raise RuntimeError(tag)


def main():
    out = Path(tempfile.mkdtemp(prefix="b-uart-"))
    print(out, flush=True)
    src = out/"source"
    src.mkdir()
    prepare(src)

    def run(name, cmd):
        with (out/name).open("xb") as log:
            print(*cmd, flush=True)
            result = sp.run(cmd, cwd=src, stdout=log, stderr=sp.STDOUT, timeout=300)
            (out/(name+".exit")).write_text(str(result.returncode))
            result.check_returncode()

    for tool in ("riscv64-unknown-elf-gcc", "qemu-system-riscv64"):
        run(tool+".version", [tool, "--version"])
    run("user.log", ["make", "-B", "-C", "user", "all", "check"])
    retired = "Phase3: INIT retired"
    for tag, markers in [
        ("phase3", [retired]),
        ("verify", ["B verify: INIT reclaimed and shell returned",
                    "P3-03-B10: B-owned production runtime closure PASS"]),
        ("reader", ["UART probe: at least six sleep/resume cycles PASS",
                    "UART probe: 600 bytes ordered and reader resumed PASS", retired]),
        ("user", ["UART U-mode: external IRQ and byte Z PASS",
                  "UART U-mode: returned and next user timer PASS"])]:
        run(tag+".gcc.log", ["make", "-B", "MODE=phase3", "UART_INPUT=1",
                            "B_VERIFY="+str(int(tag == "verify")),
                            "UART_RX_VERIFY="+str(int(tag == "reader")),
                            "UART_USER_VERIFY="+str(int(tag == "user"))])
        elf = out/(tag+".elf")
        folder = "phase3-verify" if tag == "verify" else "phase3"
        shutil.copyfile(src/"build"/folder/"kernel.elf", elf)
        run(tag+".nm", ["riscv64-unknown-elf-nm", str(elf)])
        symbols = (out/(tag+".nm")).read_text()
        run(tag+".undefined", ["riscv64-unknown-elf-nm", "-u", str(elf)])
        if (" uart_external_irq\n" not in symbols or " as_user_bytes\n" not in symbols
                or (out/(tag+".undefined")).read_text().strip()):
            raise RuntimeError(tag+" missing IRQ or unresolved symbols")
        if tag in ("phase3", "verify") and any(x in symbols for x in
                ("uart_reader_probe", "uart_rx_verify_blocked", "uart_user_observed",
                 "uart_user_timer_reported")):
            raise RuntimeError("probe in regular kernel")
        boot(out, tag, elf, markers)
    run("host.log", ["python3", "-B", "-m", "unittest", "discover", "-s", "tests", "-v"])
    if "skipped=" in (out/"host.log").read_text():
        raise RuntimeError("skipped tests")
    (out/"result.txt").write_text("B + A UART checks passed (no Console)\n")


if __name__ == "__main__":
    main()
