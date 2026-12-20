set -ex
mkdir -p build/b4
flags="-DB_C_FS_MOUNT -DB_FS_V1 -Itests/b_contract -Iinclude -Wall -Wextra -Werror -std=c11"
cc $flags -O2 -flto -ffunction-sections -Wl,--gc-sections -fsanitize=undefined -fno-sanitize-recover=all tests/b4_consumer.c kernel/fd.c kernel/workload.c -o build/b4/consumer
timeout 10 build/b4/consumer
for src in kernel/{init,exec,proc,fd,pipe_file,syscall,workload}.c; do
    riscv64-unknown-elf-gcc $flags -march=rv64ima -mabi=lp64 -mcmodel=medany -DB_WORKLOAD -DB_PHASE3 -DH2_BOOT -O2 -ffreestanding -c "$src" -o "build/b4/$(basename "$src").o"
done
riscv64-unknown-elf-nm -u build/b4/*.c.o
cc $flags -fsanitize=undefined -fno-sanitize-recover=all tests/b4_launch.c kernel/workload.c -o build/b4/launch
for mode in workload recovery-only; do
    for name in create overwrite append mkdir unlink reuse; do
        timeout 5 build/b4/launch "$mode" "$name"
    done
done
