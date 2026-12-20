set -ex
out=$1
mkdir "$out"
make -B MODE=phase3 B_VERIFY=1 all
for n in 1 2; do
    python3 tools/crash/finish.py --kernel build/phase3-verify/kernel.elf --out "$out/idle$n"
done
bash docs/phase4/third/guest.sh "$out"
