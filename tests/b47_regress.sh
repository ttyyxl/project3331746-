#!/usr/bin/env bash
# Run the pre-existing B path in a fresh isolated tree.
set -euxo pipefail
out=$(realpath -m "$1")
mkdir "$out"
repo=$(git rev-parse --show-toplevel)
git -C "$repo" archive HEAD | tar xf - -C "$out"
for f in Makefile kernel/init.c kernel/main.c kernel/sync.c kernel/sync_internal.h \
         kernel/boot_p4.c kernel/boot_p4.h kernel/block_runtime_b.c \
         kernel/proc.c kernel/proc_internal.h kernel/mutex.c; do
    cp "$repo/$f" "$out/$f"
done
cd "$out"
make MODE=phase3 all
python3 -B tests/b46_boot.py phase3 build/phase3/kernel.elf phase3-result
make MODE=phase3 B_VERIFY=1 all
bash tests/b46_gate.sh gates
echo REGRESSION_PASS
