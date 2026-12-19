"""Exercise the B shell on a disposable VirtIO image."""
import os
from pathlib import Path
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
    cmd = ["qemu-system-riscv64", "-machine", "virt", "-bios", "default",
           "-m", "128M", "-smp", "1", "-nographic", "-kernel", str(kernel),
           "-global", "virtio-mmio.force-legacy=false", "-drive",
           f"file={disk},if=none,format=raw,id=hd0", "-device",
           "virtio-blk-device,drive=hd0"]
    print("QEMU:", cmd, flush=True)
    p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=subprocess.STDOUT)
    output = bytearray()
    def until(marker, seconds=30):
        start = len(output)
        deadline = time.monotonic() + seconds
        while marker not in output[start:]:
            if time.monotonic() >= deadline:
                raise RuntimeError("timeout waiting for " + repr(marker))
            if select.select([p.stdout], [], [], 0.1)[0]:
                data = os.read(p.stdout.fileno(), 8192)
                if not data: raise RuntimeError("QEMU exited")
                output.extend(data)
                sys.stdout.buffer.write(data)
                sys.stdout.buffer.flush()
        return bytes(output[start:])
    try:
        until(b"H2: starting scheduler")
        time.sleep(1)
        commands = [
            ("mkdir /work", None), ("cd /work", None),
            ("echo alpha > note", None), ("cat note", b"alpha"),
            ("echo short > note", None), ("cat note", b"short"),
            ("echo pipeok | wc", b"1 1 7"),
            ("echo pipeok | cat | wc", b"1 1 7"), ("ls /bin", b"probe"),
            ("probe", b"P3_FILES_GUEST PASS"), ("rm note", None),
            ("ls /work", None),
        ]
        for i, (line, expected) in enumerate(commands):
            marker = f"CHECK_END_{i}".encode()
            p.stdin.write((line + "\necho " + marker.decode() + "\n").encode())
            p.stdin.flush()
            data = until(marker)
            if expected and expected not in data:
                raise RuntimeError(f"{line}: missing {expected!r}")
            if b"FAIL" in data:
                raise RuntimeError(f"{line}: guest failure")
        print("\nP3_SHELL_REGRESSION: PASS", flush=True)
    finally:
        p.terminate()
        p.wait(timeout=5)
