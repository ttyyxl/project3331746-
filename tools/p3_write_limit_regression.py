"""Run the offset-dependent EFBIG guest on a disposable VirtIO image."""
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
    def until(markers, seconds):
        output = bytearray()
        deadline = time.monotonic() + seconds
        while not any(marker in output for marker in markers):
            if time.monotonic() >= deadline:
                raise RuntimeError("TIMEOUT")
            if select.select([p.stdout], [], [], 0.1)[0]:
                data = os.read(p.stdout.fileno(), 8192)
                if not data:
                    raise RuntimeError("QEMU exited")
                output.extend(data)
                sys.stdout.buffer.write(data)
                sys.stdout.buffer.flush()
        return output
    try:
        until([b"H2: starting scheduler"], 30)
        time.sleep(1)
        p.stdin.write(b"mkdir /work\nprobe\n")
        p.stdin.flush()
        result = until([b"P3_WRITE_LIMIT PASS", b"P3_WRITE_LIMIT FAIL"], 120)
        if b"P3_WRITE_LIMIT PASS" not in result:
            raise SystemExit(1)
        print("\nP3_WRITE_LIMIT_REGRESSION: PASS", flush=True)
    finally:
        p.terminate()
        p.wait(timeout=5)
