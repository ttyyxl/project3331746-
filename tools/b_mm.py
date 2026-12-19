"""Materialize A's exact user-byte provider in a private build directory."""
from pathlib import Path
import os
import subprocess
import sys

REV = '6deeb29da54548536e368966bfc53fee7ceb0527'


def prepare(out):
    repo = os.environ.get('B_MM_REPO', Path(__file__).resolve().parents[1])
    for source in ('include/kernel/mm.h', 'mm/aspace.c'):
        data = subprocess.check_output(['git', 'show', REV + ':' + source], cwd=repo)
        target = out / source
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)


if __name__ == '__main__':
    prepare(Path(sys.argv[1]))
