set -ex
head -1 /etc/os-release
riscv64-unknown-elf-gcc --version
qemu-system-riscv64 --version
python3 --version
cat /proc/loadavg
bash docs/phase4/third/check.sh
bash docs/phase4/check.sh
timeout 90 python3 -B tests/b4_flow.py
python3 -B -c 'import ast,pathlib; [ast.parse(p.read_text()) for p in pathlib.Path("tools/crash").glob("*.py")]'
make crash-workload
riscv64-unknown-elf-readelf -l build/b4/workload.elf
