"""Verify read-only A source files against the reviewed exact Git commit."""

import argparse
from pathlib import Path
import subprocess
import sys

COMMIT = "cbc45c572e3db8b09e2d87f5b4effc0d10768063"
FILES = ["include/kernel/arch.h", "include/kernel/panic.h", "include/kernel/uart.h",
         "arch/riscv/irq.c", "arch/riscv/entry.S", "arch/riscv/kernel.ld",
         "kernel/panic.c", "kernel/uart.c"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--a-root", type=Path, required=True)
    parser.add_argument("--memory", action="store_true",
                        help="check exact 30d2ce9 allocator sources instead")
    args = parser.parse_args()
    repo = Path(__file__).resolve().parents[1]
    try:
        commit = "30d2ce9552820f15dc0f17b236c06c8c95f05336" if args.memory else COMMIT
        files = ["include/kernel/mm.h", "mm/page.c"] if args.memory else FILES
        for rel in files:
            expected = subprocess.check_output(["git", "show", commit + ":" + rel], cwd=repo)
            actual = (args.a_root / rel).read_bytes()
            if actual.replace(b"\r\n", b"\n") != expected.replace(b"\r\n", b"\n"):
                raise ValueError("A source differs from reviewed commit: " + rel)
            print("A_SOURCE_MATCH " + rel)
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        print("A_DEPENDENCY_ERROR: " + str(exc), file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
