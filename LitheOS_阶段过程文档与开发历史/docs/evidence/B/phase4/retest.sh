set -ex
python3 tools/crash/capture.py --base build/zero.img --workload tests/workloads/block-probe.json --kernel build/a4/build/block-write-trace/kernel.elf --out build/probe3
python3 tools/crash/rebuild.py --base build/zero.img --trace build/probe3/trace.txt --all --out build/cuts3
cmp build/zero.img build/cuts3/cut-0.img
cmp build/probe3/disk.img build/cuts3/cut-12.img
sha256sum build/cuts3/*.img
