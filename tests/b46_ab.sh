set -euxo pipefail
out=$1
tree=$out/tree
mkdir -p "$out"
mkdir "$tree"
git archive 917b504 Makefile arch include kernel mm drivers tools tests user | tar xf - -C "$tree"
git archive 6deeb29 include/kernel/mm.h mm/aspace.c | tar xf - -C "$tree"
cp kernel/proc.c kernel/init.c kernel/workload.c "$tree/kernel/"
cp tests/b46{.mk,_bytes.c,_exec.c} "$tree/tests/"
make -C "$tree" -f Makefile -f tests/b46.mk MODE=exec-probe all
git archive 721d762 arch/riscv/kernel_irq.c arch/riscv/proc_user_trap.c arch/riscv/user_return.c include/kernel/uart_rx.h kernel/main.c kernel/uart_rx.c mm/kvm.c | tar xf - -C "$tree"
make -C "$tree" -f Makefile -f tests/b4_uart.mk -f tests/b46.mk MODE=phase3 B_VERIFY=1 all
riscv64-unknown-elf-nm "$tree/build/phase3-verify/init.elf" | grep ' T __wrap_shell_guest$'
riscv64-unknown-elf-nm "$tree/build/phase3-verify/kernel.elf" | grep ' T as_user_bytes$'
python3 -B tests/b4_uart.py "$out"
