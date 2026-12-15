# B phase-two target tests against one immutable A2 snapshot.
# No A1/M/A3 worktree is required; A2 supplies the reviewed architecture,
# allocator, timer, trap entry, context switch and linker script.
A2_ROOT ?= ../build/a2-17058f0
CROSS_COMPILE ?= riscv64-unknown-elf-
CC := $(CROSS_COMPILE)gcc
OBJDUMP := $(CROSS_COMPILE)objdump
NM := $(CROSS_COMPILE)nm
PYTHON ?= python3
CASE ?= 0
OUT ?= ../build/b-selftest-a2-17058f0
TARGET := $(OUT)/kernel-case$(CASE).elf
TIMER_TARGET := $(OUT)/kernel-timer-idle.elf

CFLAGS := -march=rv64ima -mabi=lp64 -mcmodel=medany -msmall-data-limit=0
CFLAGS += -std=c11 -ffreestanding -fno-builtin -fno-stack-protector -fno-pie
CFLAGS += -Wall -Wextra -Werror -O2 -g -I$(OUT)/arch-headers -I../include -I$(A2_ROOT)/include
CFLAGS += -DB_TEST_CASE=$(CASE)

COMMON_A2_SOURCES := $(A2_ROOT)/arch/riscv/entry.S \
                     $(A2_ROOT)/arch/riscv/irq.c \
                     $(A2_ROOT)/kernel/uart.c \
                     $(A2_ROOT)/kernel/panic.c \
                     $(A2_ROOT)/mm/page.c \
                     $(A2_ROOT)/arch/riscv/context_switch.S \
                     $(A2_ROOT)/arch/riscv/trampoline.S
COMMON_B_SOURCES := ../kernel/sync.c ../kernel/mutex.c ../kernel/proc.c \
                    ../kernel/syscall.c ../kernel/runqueue.c \
                    proc_lifecycle_target_stubs.c kernel_selftest.c

TIMER_A2_SOURCES := $(A2_ROOT)/arch/riscv/timer.c \
                    $(A2_ROOT)/arch/riscv/trap.c \
                    $(A2_ROOT)/arch/riscv/kernel_irq_entry.S \
                    $(A2_ROOT)/arch/riscv/trap_entry.S
TIMER_B_SOURCES := ../kernel/sync.c ../kernel/proc.c ../kernel/runqueue.c \
                   proc_lifecycle_target_stubs.c proc_timer_idle_rv64_selftest.c

.PHONY: all dependency-check inspect timer-idle
all: dependency-check $(TARGET)

dependency-check:
	$(PYTHON) check_a2_dependency.py --a2-root "$(A2_ROOT)"

$(TARGET): $(COMMON_A2_SOURCES) $(COMMON_B_SOURCES) \
           $(A2_ROOT)/arch/riscv/kernel.ld $(A2_ROOT)/include/kernel/arch.h \
           $(A2_ROOT)/include/kernel/asm_offsets.h $(A2_ROOT)/include/kernel/mm.h \
           $(wildcard ../include/kernel/*.h) ../include/uapi/abi.h ../include/uapi/errno.h \
           ../kernel/proc_internal.h ../kernel/sync_internal.h Makefile
	mkdir -p "$(OUT)/arch-headers/kernel"
	cp "$(A2_ROOT)/include/kernel/arch.h" "$(OUT)/arch-headers/kernel/arch.h"
	$(CC) $(CFLAGS) -nostdlib -nostartfiles -static -no-pie \
	  -Wl,--build-id=none -Wl,-T,$(A2_ROOT)/arch/riscv/kernel.ld \
	  -Wl,-Map,$(OUT)/kernel-case$(CASE).map \
	  $(COMMON_A2_SOURCES) $(COMMON_B_SOURCES) -o $@

$(TIMER_TARGET): dependency-check $(COMMON_A2_SOURCES) $(TIMER_A2_SOURCES) \
                 $(TIMER_B_SOURCES) $(A2_ROOT)/arch/riscv/kernel.ld \
                 $(A2_ROOT)/include/kernel/arch.h $(A2_ROOT)/include/kernel/asm_offsets.h \
                 $(A2_ROOT)/include/kernel/mm.h $(wildcard ../include/kernel/*.h) \
                 ../include/uapi/abi.h \
                 ../include/uapi/errno.h ../kernel/proc_internal.h \
                 ../kernel/sync_internal.h Makefile
	mkdir -p "$(OUT)/arch-headers/kernel"
	cp "$(A2_ROOT)/include/kernel/arch.h" "$(OUT)/arch-headers/kernel/arch.h"
	$(CC) $(CFLAGS) -DB_TEST_TIMER_IDLE -DTEST_KERNEL_IRQ_RETURN \
	  -ffunction-sections -fdata-sections -fno-inline -nostdlib -nostartfiles -static -no-pie \
	  -Wl,--build-id=none -Wl,--gc-sections \
	  -Wl,-T,$(A2_ROOT)/arch/riscv/kernel.ld \
	  -Wl,-Map,$(OUT)/kernel-timer-idle.map \
	  $(COMMON_A2_SOURCES) $(TIMER_A2_SOURCES) $(TIMER_B_SOURCES) -o $@

timer-idle: $(TIMER_TARGET)

# Use the merged allocator, address spaces, uaccess and B kernel.
# Only the missing user-return boundary is wrapped by this S-mode test.
.PHONY: phase2-life
phase2-life: dependency-check
	mkdir -p "$(OUT)"
	$(CC) $(CFLAGS) -ffunction-sections -fdata-sections -nostdlib -nostartfiles \
	  -static -no-pie -Wl,--gc-sections -Wl,--wrap=arch_user_return \
	  -Wl,--build-id=none -Wl,-T,$(A2_ROOT)/arch/riscv/kernel.ld \
	  -Wl,-Map,$(OUT)/life.map \
	  $(A2_ROOT)/arch/riscv/entry.S $(A2_ROOT)/arch/riscv/context_switch.S \
	  $(A2_ROOT)/arch/riscv/trampoline.S ../arch/riscv/irq.c \
	  ../kernel/uart.c ../kernel/panic.c ../mm/page.c ../mm/pt.c \
	  ../mm/aspace.c ../mm/uaccess.c ../kernel/sync.c ../kernel/proc.c \
	  ../kernel/runqueue.c ../kernel/syscall.c proc_phase2_rv64.c -o $(OUT)/life.elf

inspect: all
	$(OBJDUMP) -d $(TARGET)
	$(NM) -u $(TARGET)
