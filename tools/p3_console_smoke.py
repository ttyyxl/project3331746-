"""Run an interactive RV64 Console smoke test on a disposable image copy."""
import os
from pathlib import Path
import re
import select
import shutil
import subprocess
import sys
import tempfile
import time

kernel, image = map(Path, sys.argv[1:])
with tempfile.TemporaryDirectory() as tmp:
    disk = Path(tmp) / "disk.img"
    shutil.copyfile(image, disk)
    command = ["qemu-system-riscv64", "-machine", "virt", "-bios", "default",
               "-m", "128M", "-smp", "1", "-nographic", "-kernel", str(kernel),
               "-global", "virtio-mmio.force-legacy=false", "-drive",
               f"file={disk},if=none,format=raw,id=hd0",
               "-device", "virtio-blk-device,drive=hd0"]
    print("QEMU:", command, flush=True)
    process = subprocess.Popen(command, stdin=subprocess.PIPE,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    output = bytearray()
    sent = False
    deadline = time.monotonic() + 25
    try:
        while time.monotonic() < deadline:
            if select.select([process.stdout], [], [], 0.1)[0]:
                chunk = os.read(process.stdout.fileno(), 8192)
                if not chunk:
                    break
                output.extend(chunk)
                sys.stdout.buffer.write(chunk)
                sys.stdout.buffer.flush()
            if not sent and b"H2: starting scheduler" in output:
                time.sleep(1)
                process.stdin.write(b"echo hello\nps\n")
                process.stdin.flush()
                sent = True
            if sent and b"hello\n" in output and re.search(rb"\d+ init [1-9]\d*", output):
                print("\nCONSOLE_SMOKE: PASS", flush=True)
                break
        else:
            raise SystemExit("CONSOLE_SMOKE: TIMEOUT")
        if not sent or not re.search(rb"\d+ init [1-9]\d*", output):
            raise SystemExit("CONSOLE_SMOKE: FAIL")
    finally:
        process.terminate()
        process.wait(timeout=5)
