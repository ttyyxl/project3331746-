set -ex
make MODE=phase3 B_VERIFY=1 all
timeout 12 qemu-system-riscv64 -machine virt -bios default -m 128M -smp 1 -nographic -kernel build/phase3-verify/kernel.elf || test $? = 124
