set -euxo pipefail
out=$1
mkdir "$out"
cc -std=c11 -O2 -Wall -Wextra -Werror -fsanitize=undefined -fno-sanitize-recover=all -Iinclude tests/b46_launch.c kernel/workload.c -o "$out/launch"
cc -std=c11 -O2 -Wall -Wextra -Werror -fsanitize=undefined -fno-sanitize-recover=all -Iinclude tests/b4_launch.c kernel/workload.c -o "$out/old"
for mode in workload recovery-only; do
    for name in create overwrite append mkdir unlink reuse; do
        timeout 5 "$out/old" "$mode" "$name"
        for journal in log no-log; do
            timeout 5 "$out/launch" "$mode" "$name" "$journal"
        done
    done
done
for bad in 'create bogus' 'create mkdir' 'create ' 'unknown'; do
    rc=0
    make -n MODE=phase3 B_WORKLOAD="$bad" all || rc=$?
    test "$rc" = 2
done
for mode in phase3; do
    make -B MODE="$mode" all
    python3 -B tests/b46_boot.py "$mode" "build/$mode/kernel.elf" "$out/$mode"
done
make -B MODE=phase3 B_WORKLOAD=runtime all
python3 -B tests/b46_boot.py missing build/phase3-workload-runtime/kernel.elf "$out/missing"
bash docs/phase4/third/targets.sh "$out/guest"
