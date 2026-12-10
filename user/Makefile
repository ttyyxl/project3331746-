# B-owned user build only; does not replace A's kernel Makefile.
CROSS_COMPILE ?= riscv64-unknown-elf-
CC := $(CROSS_COMPILE)gcc
LD := $(CROSS_COMPILE)ld
OBJCOPY := $(CROSS_COMPILE)objcopy
READELF := $(CROSS_COMPILE)readelf
PYTHON ?= python3
OUT ?= ../build/user

TARGET_FLAGS := -march=rv64ima -mabi=lp64 -mcmodel=medany -msmall-data-limit=0
CPPFLAGS := -I../include
CFLAGS := $(TARGET_FLAGS) -std=c11 -O2 -g -ffreestanding -fno-builtin \
          -fno-stack-protector -fno-pic -fno-pie -fno-asynchronous-unwind-tables \
          -Wall -Wextra -Werror
LDFLAGS := $(TARGET_FLAGS) -nostdlib -static -no-pie \
           -Wl,--build-id=none -Wl,-z,max-page-size=4096 -Wl,-T,user.ld

.PHONY: all check inspect embed
all: $(OUT)/init.elf

$(OUT):
	mkdir -p "$@"

$(OUT)/crt0.o: crt0.S ../include/uapi/syscall.h | $(OUT)
	$(CC) $(CPPFLAGS) $(TARGET_FLAGS) -ffreestanding -fno-pic -fno-pie -c $< -o $@

$(OUT)/init.o: init.c | $(OUT)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(OUT)/init.elf: $(OUT)/crt0.o $(OUT)/init.o user.ld
	$(CC) $(LDFLAGS) $(OUT)/crt0.o $(OUT)/init.o -o $@

check: $(OUT)/init.elf
	$(PYTHON) ../tools/check_user_elf.py $(OUT)/init.elf

inspect: $(OUT)/init.elf
	$(READELF) -h -l -s $(OUT)/init.elf

# Preparation only: A must explicitly integrate this object into its build.
# Symbols: _binary_init_elf_start / _binary_init_elf_end / _binary_init_elf_size.
embed: $(OUT)/init_blob.o

$(OUT)/init_blob.o: $(OUT)/init.elf
	cd "$(OUT)" && $(LD) -r -b binary init.elf -o init_blob.o
	$(OBJCOPY) --rename-section .data=.rodata.user_init,alloc,load,readonly,data,contents $@
