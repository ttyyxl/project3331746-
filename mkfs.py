"""Compatibility entry point for the current V1 filesystem formatter.

Creates base.img in the caller's working directory. The disk-format
implementation is maintained only in tools/mkfs/mkfs.py.
"""
from pathlib import Path
import runpy


if __name__ == "__main__":
    runpy.run_path(
        str(Path(__file__).resolve().parent / "tools" / "mkfs" / "mkfs.py"),
        run_name="__main__",
    )
