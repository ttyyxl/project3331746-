"""Populate a fresh V1 image with B's user programs. Never overwrite an image."""
import argparse
import hashlib
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

BLOCK = 512
SIZE = 32768 * BLOCK
INODES = 20 * BLOCK
BITMAP = 52 * BLOCK
DIRECT = 8
MAX_BYTES = (DIRECT + 128) * BLOCK
PROGRAMS = ("init", "sh", "ls", "cat", "echo", "mkdir", "rm", "ps", "wc",
            "meminfo", "fsstat")


def make_image(programs, output, mkfs, probe=False):
    if output.exists():
        raise FileExistsError(output)
    with tempfile.TemporaryDirectory(prefix="b-p4-mkfs-") as tmp:
        subprocess.run([sys.executable, "-B", str(mkfs.resolve())], cwd=tmp, check=True)
        disk = bytearray((Path(tmp) / "base.img").read_bytes())
    if len(disk) != SIZE:
        raise ValueError("invalid V1 image")
    # Use the fresh formatter's reserved blocks and root directory.
    used = set(i for i in range(32768) if disk[BITMAP+i//8] & (1 << (i%8)))
    cursor = 61

    def allocate(data):
        nonlocal cursor
        while cursor in used:
            cursor += 1
        if cursor >= 32768:
            raise ValueError("image full")
        block = cursor
        used.add(block)
        disk[BITMAP+block//8] |= 1 << (block%8)
        disk[block*BLOCK:(block+1)*BLOCK] = data.ljust(BLOCK, b"\0")
        cursor += 1
        return block

    def inode(number, kind, size, direct, indirect=0):
        pointers = list(direct) + [0] * (DIRECT-len(direct))
        data = struct.pack("<HHI8III4I", kind, 1, size, *pointers, indirect, 0, 0, 0, 0, 0)
        disk[INODES+number*64:INODES+(number+1)*64] = data

    def directory(entries):
        return b"".join(struct.pack("<I28s", ino, name.encode()) for ino, name in entries)

    bin_block = allocate(bytes(BLOCK))
    inode(2, 2, BLOCK, [bin_block])
    root = directory([(1, "."), (1, ".."), (2, "bin")])
    disk[60*BLOCK:61*BLOCK] = root.ljust(BLOCK, b"\0")
    entries = [(2, "."), (1, "..")]
    names = PROGRAMS + (("bprobe",) if probe else ())
    for number, name in enumerate(names, 3):
        payload = (programs / name).read_bytes()
        if not payload.startswith(b"\x7fELF") or not 0 < len(payload) <= MAX_BYTES:
            raise ValueError(f"{name}: invalid ELF size {len(payload)}")
        blocks = [allocate(payload[i:i+BLOCK]) for i in range(0, len(payload), BLOCK)]
        indirect = 0
        if len(blocks) > DIRECT:
            tail = blocks[DIRECT:]
            indirect = allocate(struct.pack("<128I", *tail, *([0] * (128-len(tail)))))
        inode(number, 1, len(payload), blocks[:DIRECT], indirect)
        entries.append((number, name))
    disk[bin_block*BLOCK:(bin_block+1)*BLOCK] = directory(entries).ljust(BLOCK, b"\0")
    with output.open("xb") as f:
        f.write(disk)
    return hashlib.sha256(disk).hexdigest()


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--programs", type=Path, required=True)
    parser.add_argument("--mkfs", type=Path, default=Path("tools/mkfs/mkfs.py"))
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--probe", action="store_true")
    args = parser.parse_args()
    print("image_sha256", make_image(args.programs, args.out, args.mkfs, args.probe))
