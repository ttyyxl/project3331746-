set -ex
python3 tools/crash/capture.py --base build/zero.img --workload tests/workloads/block-probe.json --kernel build/a4/build/block-write-trace/kernel.elf --out build/probe2
python3 tools/crash/rebuild.py --base build/zero.img --trace build/probe2/trace.txt --all --out build/cuts
cmp build/zero.img build/cuts/cut-0.img
cmp build/probe2/disk.img build/cuts/cut-12.img
sha256sum build/cuts/*.img
