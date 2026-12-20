set -ex
d=$1
for scenario in create mkdir; do
    make MODE=phase3 B_WORKLOAD=$scenario all
    python3 tools/crash/finish.py --workload --kernel build/phase3-workload-$scenario/kernel.elf --out "$d/$scenario"
    f=$d/$scenario/serial.txt
    test "$(grep -ac '^B4 OP_' "$f")" = 2
    grep -a "B4 OP_BEGIN 1 $scenario /probe" "$f"
    grep -a "B4 OP_END 1 $scenario /probe result=-38 after_write_index=0" "$f"
    grep -a 'B4 workload exit=1' "$f"
done
