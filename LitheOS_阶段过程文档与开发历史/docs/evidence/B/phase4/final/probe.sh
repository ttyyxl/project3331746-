set -ex
out=$1
python3 -B tools/crash/capture.py --base build/zero.img --workload tests/workloads/block-probe.json --kernel build/a4/build/block-write-trace/kernel.elf --out "$out/probe"
python3 -B tools/crash/rebuild.py --base build/zero.img --trace "$out/probe/trace.txt" --all --out "$out/cuts"
cmp "$out/cuts/cut-12.img" "$out/probe/disk.img"
cat "$out/probe/metrics.json"
