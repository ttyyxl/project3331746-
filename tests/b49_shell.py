"""Exercise the real disk shell, commands, relative paths and pipes on RV64."""
import argparse
import json
import os
import shutil
import struct
from pathlib import Path
import subprocess
import time


def boot(kernel, disk, out, commands, markers):
    out.mkdir()
    pipe = out/"uart"
    for suffix in (".in", ".out"):
        os.mkfifo(str(pipe)+suffix)
    tx = os.open(str(pipe)+".in", os.O_RDWR | os.O_NONBLOCK)
    rx = os.open(str(pipe)+".out", os.O_RDWR | os.O_NONBLOCK)
    cmd = ["qemu-system-riscv64", "-machine", "virt", "-bios", "default", "-m", "128M",
           "-smp", "1", "-display", "none", "-monitor", "none",
           "-chardev", f"pipe,id=uart,path={pipe}", "-serial", "chardev:uart", "-qmp", "stdio",
           "-global", "virtio-mmio.force-legacy=false", "-kernel", str(kernel),
           "-drive", f"file={disk},format=raw,if=none,id=d,cache=writethrough",
           "-device", "virtio-blk-device,drive=d"]
    (out/"command.json").write_text(json.dumps(cmd, indent=2)+"\n")
    serial = out/"serial.log"
    with serial.open("wb") as log, (out/"qmp.log").open("wb") as qlog:
        q = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=qlog, stderr=subprocess.STDOUT)
        try:
            def wait_for(marker, seconds=30):
                deadline = time.monotonic()+seconds
                while time.monotonic() < deadline and q.poll() is None:
                    try:
                        chunk = os.read(rx, 65536)
                        if chunk:
                            log.write(chunk)
                            log.flush()
                    except BlockingIOError:
                        pass
                    text = serial.read_bytes()
                    if b"PANIC:" in text or b"KERNEL TRAP" in text:
                        raise RuntimeError("guest panic")
                    if marker in text:
                        return
                    time.sleep(.03)
                raise RuntimeError("missing "+repr(marker))
            wait_for(b"Init: embedded ELF published")
            (out/"input.txt").write_bytes(commands)
            os.write(tx, commands)
            wait_for(b"B49_DONE\n", seconds=120)
            q.communicate(b'{"execute":"qmp_capabilities"}\n{"execute":"quit"}\n', timeout=5)
        finally:
            if q.poll() is None:
                q.kill()
                q.wait()
            os.close(tx)
            os.close(rx)
            for suffix in (".in", ".out"):
                Path(str(pipe)+suffix).unlink()
            (out/"exit.txt").write_text(f"qemu_exit={q.returncode}\n")
    replies = [json.loads(line) for line in (out/"qmp.log").read_text().splitlines()]
    if q.returncode or not any(r.get("data",{}).get("reason")=="host-qmp-quit" for r in replies):
        raise RuntimeError("QMP exit")
    raw = serial.read_bytes().replace(b"\r", b"")
    for marker in (*markers, b"B49_DONE\n"):
        if marker not in raw: raise RuntimeError("missing shell output "+repr(marker))
    if b"unknown command" in raw or b"B49_USER_FAIL" in raw or b"panic" in raw.lower():
        raise RuntimeError("shell failure")


def main():
    p = argparse.ArgumentParser()
    for name in ("kernel", "image", "out", "fsck"):
        p.add_argument("--"+name, type=Path, required=True)
    a = p.parse_args()
    out = a.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    disk = out/"disk.img"
    shutil.copyfile(a.image, disk)
    boot(a.kernel, disk, out/"first",
         b"mkdir /tmp\ncd /tmp\necho B49_RELATIVE_OK > note\n"
         b"cat note\ncat note | wc\nls .\nfsstat\n/bin/bprobe\necho B49_DONE\n",
         (b"B49_RELATIVE_OK\n", b"1 1 16\n", b"note\n", b"B49_USER_PASS\n"))
    boot(a.kernel, disk, out/"reboot",
         b"cat < /tmp/note\n/bin/bprobe verify\necho B49_DONE\n",
         (b"B49_RELATIVE_OK\n", b"B49_REBOOT_PASS\n"))
    with (out/"fsck.log").open("wb") as log:
        subprocess.run(["python3", "-B", str(a.fsck), "--image", str(disk),
                        "--json", str(out/"fsck.json")], stdout=log,
                       stderr=subprocess.STDOUT, check=True)
    report = json.loads((out/"fsck.json").read_text())
    if not report["structural_ok"]: raise RuntimeError("fsck")
    # Independently read /tmp/note through the V1 direct pointers.
    data = disk.read_bytes()
    def inode(i):
        return struct.unpack_from("<HHI8III4I", data, 20*512+i*64)
    def lookup(i, name):
        node = inode(i)
        for n in range(node[2]//32):
            pos = node[3+n//16]*512+(n%16)*32
            ino, label = struct.unpack_from("<I28s", data, pos)
            if ino and label.rstrip(b"\0")==name: return ino
        raise RuntimeError("missing directory entry")
    note = inode(lookup(lookup(1,b"tmp"),b"note"))
    actual = b"".join(data[b*512:(b+1)*512] for b in note[3:11])[:note[2]]
    if actual != b"B49_RELATIVE_OK\n": raise RuntimeError(repr(actual))
    disk.unlink()
    print("B49_SHELL: PASS, both QEMU exits 0, fsck and reboot content verified")


if __name__ == "__main__":
    main()
