set -euxo pipefail
out=$1
mkdir "$out"
for mode in workload recovery-only; do
    target=$out/$mode
    make -B -f Makefile -f tests/b46_gate.mk MODE=phase3 B_WORKLOAD=runtime B46_MODE="$mode" BUILD="$target" all
    python3 -B tests/b46_boot.py blocked "$target/kernel.elf" "$target/result"
done
