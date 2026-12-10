"""Export A's reviewed page allocator snapshot for B's isolated target tests.

Reads only the exact Git objects from A's accepted memory commit. It does not
checkout, merge, cherry-pick, update refs/index, or copy files into production
source directories. Existing destinations are never overwritten.
"""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys

COMMIT = "30d2ce9552820f15dc0f17b236c06c8c95f05336"
FILES = ["include/kernel/mm.h", "mm/page.c"]


def main():
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=Path("build/a-30d2ce9"),
                        help="new output directory, relative to repository root")
    args = parser.parse_args()
    out = args.out if args.out.is_absolute() else root / args.out
    out = out.resolve()
    try:
        out.relative_to(root.resolve())
    except ValueError:
        parser.error("--out must remain inside the repository")
    if out.is_symlink():
        print("REFUSE_SYMLINK: " + str(out), file=sys.stderr)
        return 2

    try:
        blobs = {
            rel: subprocess.check_output(["git", "show", COMMIT + ":" + rel], cwd=root)
            for rel in FILES
        }
    except subprocess.CalledProcessError as exc:
        print("MISSING_GIT_OBJECT: " + str(exc), file=sys.stderr)
        return 2

    expected_manifest = {
        "source_commit": COMMIT,
        "purpose": "read-only A memory/page allocator snapshot for B target tests",
        "branch_integration": False,
        "sha256": {rel: hashlib.sha256(data).hexdigest()
                   for rel, data in blobs.items()},
    }
    if out.exists():
        try:
            actual_manifest = json.loads((out / "source-manifest.json").read_text(encoding="utf-8"))
            exact = actual_manifest == expected_manifest and all(
                (out / rel).read_bytes() == blobs[rel] for rel in FILES)
        except (OSError, ValueError):
            exact = False
        if exact:
            print("A_MEMORY_SNAPSHOT_ALREADY_VALID=" + str(out))
            print("BRANCH_INTEGRATION=False")
            return 0
        print("REFUSE_OVERWRITE: existing snapshot differs; preserved", file=sys.stderr)
        return 2

    out.mkdir(parents=True, exist_ok=False)
    for rel, data in blobs.items():
        target = out / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
    (out / "source-manifest.json").write_text(
        json.dumps(expected_manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print("A_MEMORY_SNAPSHOT=" + str(out))
    print("BRANCH_INTEGRATION=False")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
