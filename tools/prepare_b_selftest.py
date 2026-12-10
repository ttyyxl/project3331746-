"""Export reviewed A boot/IRQ source blobs into a fresh ignored build snapshot.

This helper reads exact Git objects only. It does not checkout, merge,
cherry-pick, update refs/index, modify A-owned source files, or overwrite
existing snapshots.
"""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys

COMMIT = "cbc45c572e3db8b09e2d87f5b4effc0d10768063"
FILES = [
    "Makefile",
    "kernel/main.c",
    "include/kernel/arch.h",
    "include/kernel/panic.h",
    "include/kernel/uart.h",
    "arch/riscv/irq.c",
    "arch/riscv/entry.S",
    "arch/riscv/kernel.ld",
    "kernel/panic.c",
    "kernel/uart.c",
]


def main() -> int:
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--out",
        type=Path,
        default=Path("build/a-cbc45c5"),
        help="new snapshot directory under build/; choose a fresh name if it exists",
    )
    args = parser.parse_args()

    build = root / "build"
    if build.is_symlink():
        parser.error("refusing symlinked build/ directory")
    if not build.exists() or not build.is_dir():
        parser.error("build/ must already exist as a real directory")

    requested = args.out if args.out.is_absolute() else root / args.out
    # Resolve the parent but preserve the final component so a final symlink
    # can be detected instead of silently following it.
    out_parent = requested.parent.resolve()
    out = out_parent / requested.name
    try:
        out.relative_to(build.resolve())
    except ValueError:
        parser.error("--out must be inside this repository's build/ directory")
    if out.is_symlink():
        parser.error("refusing symlinked snapshot destination")
    if out.exists():
        parser.error(
            f"snapshot destination already exists; choose a new name and preserve it: {out}"
        )

    try:
        blobs = {
            rel: subprocess.check_output(
                ["git", "show", COMMIT + ":" + rel],
                cwd=root,
                stderr=subprocess.STDOUT,
            )
            for rel in FILES
        }
    except subprocess.CalledProcessError as exc:
        print(
            "MISSING_GIT_OBJECT_OR_PATH: " +
            exc.output.decode("utf-8", errors="replace"),
            file=sys.stderr,
        )
        return 2

    manifest = {
        "source_commit": COMMIT,
        "purpose": "read-only A source snapshot for B tests",
        "branch_integration": False,
        "sha256": {
            rel: hashlib.sha256(blob).hexdigest()
            for rel, blob in blobs.items()
        },
    }

    out.mkdir(parents=False, exist_ok=False)
    try:
        for rel, blob in blobs.items():
            target = out / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(blob)
        (out / "source-manifest.json").write_text(
            json.dumps(manifest, indent=2, ensure_ascii=False) + "\n",
            encoding="utf-8",
        )
    except Exception:
        # Do not recursively delete partial output: preserve evidence for
        # diagnosis and require a new destination on retry.
        raise

    print("A_TEST_SNAPSHOT=" + str(out))
    print("SOURCE_COMMIT=" + COMMIT)
    print("FILES=" + str(len(FILES)))
    print("BRANCH_INTEGRATION=False")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
