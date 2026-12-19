"""Build a disposable Console integration image using C's V1 disk layout.

Only direct-block-sized files are accepted. This is a test fixture, not mkfs
production code. Usage: python3 tools/p3_console_fixture.py BIN_DIR NEW_IMAGE
"""
import hashlib
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

source, output = map(Path, sys.argv[1:])
mkfs = Path(__file__).resolve().parent / "mkfs/mkfs.py"
names = ("init", "sh", "ls", "cat", "echo", "mkdir", "rm", "ps", "wc")
with tempfile.TemporaryDirectory() as tmp:
    subprocess.run([sys.executable, str(mkfs)], cwd=tmp, check=True)
    data = bytearray((Path(tmp) / "base.img").read_bytes())
    files = []
    for name in names:
        stripped = Path(tmp) / name
        subprocess.run(["riscv64-unknown-elf-objcopy", "--strip-all",
                        str(source / name), str(stripped)], check=True)
        image = bytearray(stripped.read_bytes())
        shoff = struct.unpack_from("<Q", image, 40)[0]
        if shoff:
            struct.pack_into("<Q", image, 40, 0)
            struct.pack_into("<HHH", image, 58, 0, 0, 0)
            del image[shoff:]
        if len(image) > 4096:
            raise ValueError(f"{name} exceeds C's direct-block limit")
        files.append(image)
    block = 61
    def alloc():
        global block
        result = block
        block += 1
        data[52 * 512 + result // 8] |= 1 << (result % 8)
        return result
    def inode(number, kind, size, blocks):
        struct.pack_into("<HHI8III4I", data, 20 * 512 + number * 64,
                         kind, 1, size, *(blocks + [0] * (8 - len(blocks))),
                         0, 0, 0, 0, 0, 0)
    def directory(b, entries):
        for i, (number, name) in enumerate(entries):
            struct.pack_into("<I28s", data, b * 512 + i * 32, number, name.encode())
    binblock = alloc()
    directory(60, [(1, "."), (1, ".."), (2, "bin"), (3, "init")])
    inode(2, 2, 512, [binblock])
    entries = [(2, "."), (1, "..")]
    for number, (name, image) in enumerate(zip(names, files), 3):
        blocks = []
        for offset in range(0, len(image), 512):
            b = alloc()
            blocks.append(b)
            chunk = image[offset:offset + 512]
            data[b * 512:b * 512 + len(chunk)] = chunk
        inode(number, 1, len(image), blocks)
        entries.append((number, name))
        print(name, len(image), hashlib.sha256(image).hexdigest())
    directory(binblock, entries)
    with output.open("xb") as f:
        f.write(data)
    print("image", hashlib.sha256(data).hexdigest())
