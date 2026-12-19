"""为旧版独立测试复制当前源码树的内存接口和实现。"""
from pathlib import Path
import shutil
import sys


def prepare(out):
    root = Path(__file__).resolve().parents[1]
    for source in ('include/kernel/mm.h', 'mm/aspace.c'):
        target = out / source
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(root / source, target)


if __name__ == '__main__':
    prepare(Path(sys.argv[1]))
