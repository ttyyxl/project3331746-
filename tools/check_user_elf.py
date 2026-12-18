"""Read-only checks for B's first static RV64 ELF; this is not an ELF loader."""

import argparse
import struct
import sys
from pathlib import Path


def check_elf(data):
    def require(condition, message):
        if not condition:
            raise ValueError(message)

    def region(offset, size):
        require(0 <= offset <= len(data) and 0 <= size <= len(data) - offset,
                "file range out of bounds")
        return data[offset:offset + size]

    require(len(data) >= 64, "truncated ELF header")
    require(data[:7] == b"\x7fELF\x02\x01\x01", "expected ELF64 little-endian v1")
    hdr = struct.unpack("<16sHHIQQQIHHHHHH", data[:64])
    _, kind, machine, version, entry, phoff, shoff, flags, ehsize, phsize, phnum, shsize, shnum, _ = hdr
    require((kind, machine, version, ehsize) == (2, 243, 1, 64),
            "expected RISC-V ET_EXEC")
    require(flags == 0, "expected RV64IMA soft-float ELF flags=0")
    require(phsize == 56 and 0 < phnum <= 64, "invalid program header table")
    region(phoff, phnum * phsize)
    loads = []
    for i in range(phnum):
        kind, perm, off, va, _, filesz, memsz, align = struct.unpack(
            "<IIQQQQQQ", region(phoff + i * phsize, phsize))
        require(kind not in (2, 3), "dynamic segment/interpreter is forbidden")
        if kind != 1:
            continue
        require(filesz <= memsz, "filesz exceeds memsz")
        region(off, filesz)
        require(perm and perm & ~7 == 0 and perm & 3 != 3, "invalid/W+X segment")
        require(not perm & 2 or perm & 4, "writable segment must be readable")
        require(not align or not (align & (align - 1)), "invalid segment alignment")
        # GNU ld may leave an empty RW placeholder at VA zero. It maps no page.
        if not memsz:
            continue
        require(0x1000 <= va and va + memsz <= 0x3fffb000,
                "segment outside user range or overlaps stack guard")
        require(align in (0, 1) or va % align == off % align,
                "invalid segment alignment")
        for old_va, old_end, _ in loads:
            require(va // 4096 > (old_end - 1) // 4096 or (va + memsz - 1) // 4096 < old_va // 4096,
                    "overlapping load segments")
        loads.append((va, va + memsz, perm))
    require(any(start <= entry < end and perm & 1 for start, end, perm in loads),
            "entry is not in an executable load segment")
    require(shsize == 64 and 0 < shnum <= 4096, "missing/invalid section headers")
    region(shoff, shnum * shsize)
    sections = [struct.unpack("<IIQQQQIIQQ", region(shoff + i * shsize, shsize))
                for i in range(shnum)]
    symbols = {}
    for section in sections:
        if section[1] != 2:
            continue
        _, _, _, _, offset, size, link, _, _, entsize = section
        require(entsize == 24 and size % entsize == 0 and link < shnum,
                "invalid symbol table")
        strings_header = sections[link]
        require(strings_header[1] == 3, "symbol names require a string table")
        strings = region(strings_header[4], strings_header[5])
        region(offset, size)
        for i in range(size // entsize):
            name, _, _, index, value, _ = struct.unpack(
                "<IBBHQQ", region(offset + i * entsize, entsize))
            require(name < len(strings), "invalid symbol name")
            end = strings.find(b"\0", name)
            require(end >= 0, "unterminated symbol name")
            text = strings[name:end].decode("ascii")
            require(not text or index != 0, "undefined symbol: " + text)
            if text:
                symbols[text] = value
    require(symbols.get("_start") == entry, "missing/mismatched _start")
    require("__global_pointer$" in symbols, "missing __global_pointer$")
    require("main" in symbols, "missing main")
    return {"machine": "RISC-V", "class": "ELF64", "endian": "little",
            "type": "ET_EXEC", "entry": hex(entry), "load_segments": len(loads),
            "static": True, "u_mode_execution": "NOT_RUN"}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    args = parser.parse_args()
    try:
        result = check_elf(args.elf.read_bytes())
    except (OSError, ValueError, UnicodeError, struct.error) as exc:
        print("ELF_CHECK_FAIL: " + str(exc), file=sys.stderr)
        return 1
    for key, value in result.items():
        print(f"{key}={value}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
