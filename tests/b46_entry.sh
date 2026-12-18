set -euxo pipefail
a=$1
out=$2
tree=$out/tree
mkdir "$out"
mkdir "$tree"
git archive 917b504 Makefile arch include kernel mm drivers tools tests user | tar xf - -C "$tree"
git archive 79e07d8 include/kernel/{boot_config,trace,trace_codec}.h drivers/{boot_config,trace,trace_codec}.c | tar xf - -C "$tree"
cp Makefile "$tree/"
cp kernel/{init.c,proc.c,workload.c,workload_a.c,workload_a.h} "$tree/kernel/"
cp tests/b46_entry.{mk,c} "$tree/tests/"
make -C "$tree" -f Makefile -f tests/b46_entry.mk MODE=phase3 B_WORKLOAD=runtime B46_REV="$(git rev-parse HEAD)" all
python3 -B tests/b46_matrix.py "$a" "$tree/build/phase3-workload-runtime/kernel.elf" "$out/boots" ab
