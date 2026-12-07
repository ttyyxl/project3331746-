CROSS := riscv64-unknown-elf-
CC := $(CROSS)gcc
CFLAGS := -march=rv64ima -mabi=lp64 -mcmodel=medany -msmall-data-limit=0
CFLAGS += -ffreestanding -fno-builtin -fno-stack-protector -fno-pie
CFLAGS += -Wall -Wextra -Werror -O2 -g

.PHONY: all run clean
all: build/kernel.elf

build/kernel.elf: arch/riscv/entry.S kernel/main.c arch/riscv/kernel.ld
	mkdir -p build
	$(CC) $(CFLAGS) -nostdlib -nostartfiles -static -no-pie -Wl,--build-id=none -Wl,-T,arch/riscv/kernel.ld -Wl,-Map,build/kernel.map arch/riscv/entry.S kernel/main.c -o $@

run: build/kernel.elf
	qemu-system-riscv64 -machine virt -bios default -m 128M -smp 1 -nographic -kernel build/kernel.elf

clean:
	rm -f build/kernel.elf build/kernel.map
