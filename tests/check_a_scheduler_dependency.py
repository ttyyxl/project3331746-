"""Validate the exact A3 context-switch interface needed by B's scheduler."""

import argparse
from pathlib import Path
import re
import subprocess
import sys

EXPECTED_COMMIT = "674010f"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--a3-root", type=Path, required=True,
                        help="A3 Git worktree containing commit 674010f")
    parser.add_argument("--expected-commit", default=EXPECTED_COMMIT)
    args = parser.parse_args()
    root = args.a3_root.resolve()
    try:
        actual_commit = subprocess.check_output(
            ["git", "-C", str(root), "rev-parse", "HEAD"],
            text=True, stderr=subprocess.STDOUT).strip()
        if not actual_commit.startswith(args.expected_commit):
            raise ValueError(
                "A3 worktree HEAD mismatch: expected " + args.expected_commit +
                ", got " + actual_commit)

        header_path = root / "include/kernel/arch.h"
        asm_path = root / "arch/riscv/context_switch.S"
        header = header_path.read_text(encoding="utf-8")
        asm = asm_path.read_text(encoding="utf-8")

        has_context_forward = re.search(r"struct\s+context\s*;", header)
        has_switch_prototype = re.search(
            r"void\s+arch_context_switch\s*"
            r"\(\s*struct\s+context\s*\*\s*old\s*,\s*"
            r"const\s+struct\s+context\s*\*\s*next\s*\)\s*;",
            header, re.S)
        if not has_context_forward or not has_switch_prototype:
            raise ValueError("A3 arch.h lacks the agreed arch_context_switch prototype")
        if not re.search(r"^\s*\.(?:globl|global)\s+arch_context_switch\s*$",
                         asm, re.M):
            raise ValueError("A3 context_switch.S does not export arch_context_switch")
        if not re.search(r"^\s*arch_context_switch\s*:", asm, re.M):
            raise ValueError("A3 context_switch.S lacks arch_context_switch label")

        print("A3_COMMIT " + actual_commit)
        print("A3_SOURCE_MATCH include/kernel/arch.h (prototype)")
        print("A3_SOURCE_MATCH arch/riscv/context_switch.S (exported symbol)")
        print("A3_CONTEXT_SWITCH_API PASS")
        return 0
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        print("A3_SCHEDULER_DEPENDENCY_ERROR: " + str(exc), file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
