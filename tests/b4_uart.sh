set -euxo pipefail
out=$1
tree=$out/tree
mkdir -p "$out"
mkdir "$tree"
git archive 6ca4f06 Makefile arch include kernel mm drivers tools tests user | tar -x -C "$tree"
git archive 721d762 arch/riscv/kernel_irq.c arch/riscv/proc_user_trap.c arch/riscv/user_return.c include/kernel/uart_rx.h kernel/main.c kernel/uart_rx.c mm/kvm.c | tar -x -C "$tree"
cp user/shell.c "$tree/user/"
cp tests/{shell_guest.c,b4_uart.mk,b4_uart.c} "$tree/tests/"
make -C "$tree" -f Makefile -f tests/b4_uart.mk MODE=phase3 B_VERIFY=1 all
python3 -B tests/b4_uart.py "$out"
