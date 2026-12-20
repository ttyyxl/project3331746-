set -ex
python3 -B tools/crash/suite.py --base build/b4/root.img --kernel build/a4/build/block-write-trace/kernel.elf --fsck build/a4/tools/fsck/main.py --names create --out build/b4/guard || test $? = 1
python3 -B tools/crash/report.py --input build/b4/guard --output build/b4/guard-report || test $? = 1
python3 -c 'import json; s=json.load(open("build/b4/guard-report/summary.json")); assert s["blocked_parents"]==2 and s["total"]==0'
