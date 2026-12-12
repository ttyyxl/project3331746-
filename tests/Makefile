# B-only selftest build.  Read A's reviewed files in A_ROOT; never overwrite
# A's main.c or kernel Makefile.  Default fails clearly until A is available.
A_ROOT ?= ../build/a-cbc45c5
M_ROOT ?= ../build/a-30d2ce9
A3_ROOT ?= ../build/a3-674010f
CROSS_COMPILE ?= riscv64-unknown-elf-
CC := $(CROSS_COMPILE)gcc
OBJDUMP := $(CROSS_COMPILE)objdump
NM := $(CROSS_COMPILE)nm
PYTHON ?= python3
CASE ?= 0
OUT := ../build/b-selftest
TARGET := $(OUT)/kernel-case$(CASE).elf
CFLAGS := -march=rv64ima -mabi=lp64 -mcmodel=medany -msmall-data-limit=0
CFLAGS += -std=c11 -ffreestanding -fno-builtin -fno-stack-protector -fno-pie
CFLAGS += -Wall -Wextra -Werror -O2 -g -I../include -I$(A3_ROOT)/include -I$(M_ROOT)/include -I$(A_ROOT)/include
CFLAGS += -DB_TEST_CASE=$(CASE)
SOURCES := $(A_ROOT)/arch/riscv/entry.S $(A_ROOT)/arch/riscv/irq.c
SOURCES += $(A_ROOT)/kernel/uart.c $(A_ROOT)/kernel/panic.c
SOURCES += ../kernel/sync.c ../kernel/mutex.c ../kernel/proc.c ../kernel/syscall.c ../kernel/runqueue.c kernel_selftest.c
SOURCES += $(M_ROOT)/mm/page.c
SOURCES += $(A3_ROOT)/arch/riscv/context_switch.S

.PHONY: all dependency-check inspect
all: dependency-check $(TARGET)

dependency-check:
	$(PYTHON) check_a_dependency.py --a-root "$(A_ROOT)"
	$(PYTHON) check_a_dependency.py --a-root "$(M_ROOT)" --memory
	$(PYTHON) check_a_scheduler_dependency.py --a3-root "$(A3_ROOT)"

$(TARGET): $(SOURCES) $(A_ROOT)/arch/riscv/kernel.ld $(M_ROOT)/include/kernel/mm.h $(A3_ROOT)/include/kernel/arch.h $(A3_ROOT)/arch/riscv/context_switch.S $(wildcard ../include/kernel/*.h) ../kernel/proc_internal.h ../kernel/sync_internal.h Makefile
	mkdir -p "$(OUT)"
	$(CC) $(CFLAGS) -nostdlib -nostartfiles -static -no-pie -Wl,--build-id=none -Wl,-T,$(A_ROOT)/arch/riscv/kernel.ld -Wl,-Map,$(OUT)/kernel-case$(CASE).map $(SOURCES) -o $@

$(TARGET): | dependency-check

inspect: all
	$(OBJDUMP) -d $(TARGET)
	$(NM) -u $(TARGET)
