.DEFAULT_GOAL := all

CROSS := riscv64-unknown-elf-
CC := $(CROSS)gcc

MODE ?= normal
VALID_MODES := config-probe normal page double-free invalid-free panic pt aspace trap paging text-write data-exec paging-aspace user-roundtrip user-kernel-read user-trapframe-read user-regs timer-pending user-timer virtio-probe block-read block-write block-paging-layout block-read-paging block-write-paging block-timeout block-timeout-paging block-bad-id block-bad-id-paging kernel-irq-return kernel-irq-return-paging kernel-irq-fault plic-paging block-read-irq-paging block-write-irq-paging block-write-trace block-write-trace-paging block-write-trace-timeout block-write-trace-timeout-paging
ifeq ($(filter $(MODE),$(VALID_MODES)),)
$(error Unsupported MODE: $(MODE))
endif

BUILD := build/$(MODE)
KERNEL := $(BUILD)/kernel.elf

CFLAGS := -march=rv64ima -mabi=lp64 -mcmodel=medany -msmall-data-limit=0
CFLAGS += -ffreestanding -fno-builtin -fno-stack-protector -fno-pie
CFLAGS += -std=c11 -Wall -Wextra -Werror -O2 -g -Iinclude

SOURCES := arch/riscv/entry.S arch/riscv/irq.c
SOURCES += arch/riscv/trap_entry.S arch/riscv/trap.c arch/riscv/tlb.c
SOURCES += arch/riscv/trampoline.S
SOURCES += kernel/main.c kernel/uart.c kernel/panic.c mm/page.c
HEADERS := $(wildcard include/kernel/*.h) $(wildcard mm/*.h) $(wildcard drivers/*.h) $(wildcard include/uapi/*.h)

ifeq ($(MODE),page)
CFLAGS += -DTEST_PAGE
SOURCES += mm/page_test.c
endif
ifeq ($(MODE),double-free)
CFLAGS += -DTEST_PAGE_DOUBLE_FREE
endif
ifeq ($(MODE),invalid-free)
CFLAGS += -DTEST_PAGE_INVALID_FREE
endif
ifeq ($(MODE),panic)
CFLAGS += -DTEST_PANIC
endif

ifeq ($(MODE),pt)
CFLAGS += -DTEST_PT
SOURCES += mm/pt.c mm/pt_test.c
endif

ifeq ($(MODE),aspace)
CFLAGS += -DTEST_ASPACE
SOURCES += mm/pt.c mm/aspace.c mm/uaccess.c mm/aspace_test.c
endif

ifeq ($(MODE),trap)
CFLAGS += -DTEST_KERNEL_TRAP
endif

ifneq ($(filter $(MODE),paging text-write data-exec),)
CFLAGS += -DTEST_KERNEL_PAGING
SOURCES += mm/pt.c mm/kvm.c
endif

ifeq ($(MODE),text-write)
CFLAGS += -DTEST_TEXT_WRITE
endif

ifeq ($(MODE),data-exec)
CFLAGS += -DTEST_DATA_EXEC
endif

ifeq ($(MODE),paging-aspace)
CFLAGS += -DTEST_KERNEL_PAGING -DTEST_ASPACE
SOURCES += mm/pt.c mm/kvm.c mm/aspace.c mm/uaccess.c mm/aspace_test.c
endif

ifneq ($(filter $(MODE),user-roundtrip user-kernel-read user-trapframe-read user-regs user-timer),)
CFLAGS += -DTEST_KERNEL_PAGING -DTEST_USER_ROUNDTRIP
SOURCES += mm/pt.c mm/kvm.c mm/aspace.c mm/user_probe.c
SOURCES += arch/riscv/user_trap_entry.S arch/riscv/user_probe.S arch/riscv/user_return.c
endif

ifeq ($(MODE),user-kernel-read)
CFLAGS += -DTEST_USER_KERNEL_READ
endif

ifeq ($(MODE),user-trapframe-read)
CFLAGS += -DTEST_USER_TRAPFRAME_READ
endif

# Regenerate only after verifying the shared RV64 C layout.
include/kernel/asm_offsets.h: tools/gen_asm_offsets.py include/kernel/proc.h include/kernel/sync.h include/uapi/abi.h
	python3 tools/gen_asm_offsets.py

ifeq ($(MODE),user-regs)
CFLAGS += -DTEST_USER_REGS
endif

ifeq ($(MODE),timer-pending)
CFLAGS += -DTEST_TIMER_PENDING
SOURCES += arch/riscv/timer.c arch/riscv/timer_test.c
endif

ifeq ($(MODE),user-timer)
CFLAGS += -DTEST_USER_TIMER
SOURCES += arch/riscv/timer.c
endif

ifeq ($(MODE),virtio-probe)
CFLAGS += -DTEST_VIRTIO_PROBE
SOURCES += drivers/virtio_probe.c
endif

ifeq ($(MODE),block-read)
CFLAGS += -DTEST_BLOCK_READ
SOURCES += drivers/virtio_blk.c drivers/block_read_test.c
endif

ifeq ($(MODE),block-write)
CFLAGS += -DTEST_BLOCK_WRITE
SOURCES += drivers/virtio_blk.c drivers/block_write_test.c
endif

ifeq ($(MODE),block-paging-layout)
CFLAGS += -DTEST_KERNEL_PAGING -DTEST_BLOCK_MMIO
SOURCES += mm/pt.c mm/kvm.c
endif

ifeq ($(MODE),block-read-paging)
CFLAGS += -DTEST_KERNEL_PAGING -DTEST_BLOCK_MMIO -DTEST_BLOCK_PAGING -DTEST_BLOCK_READ
SOURCES += mm/pt.c mm/kvm.c drivers/virtio_blk.c drivers/block_read_test.c
endif

ifeq ($(MODE),block-write-paging)
CFLAGS += -DTEST_KERNEL_PAGING -DTEST_BLOCK_MMIO -DTEST_BLOCK_PAGING -DTEST_BLOCK_WRITE
SOURCES += mm/pt.c mm/kvm.c drivers/virtio_blk.c drivers/block_write_test.c
endif

ifeq ($(MODE),block-timeout)
CFLAGS += -DTEST_BLOCK_READ -DTEST_BLOCK_TIMEOUT
SOURCES += drivers/virtio_blk.c drivers/block_timeout_test.c
endif

ifeq ($(MODE),block-timeout-paging)
CFLAGS += -DTEST_KERNEL_PAGING -DTEST_BLOCK_MMIO -DTEST_BLOCK_PAGING
CFLAGS += -DTEST_BLOCK_READ -DTEST_BLOCK_TIMEOUT
SOURCES += mm/pt.c mm/kvm.c drivers/virtio_blk.c drivers/block_timeout_test.c
endif

ifeq ($(MODE),block-bad-id)
CFLAGS += -DTEST_BLOCK_READ -DTEST_BLOCK_BAD_ID
SOURCES += drivers/virtio_blk.c drivers/block_bad_id_test.c
endif

ifeq ($(MODE),block-bad-id-paging)
CFLAGS += -DTEST_KERNEL_PAGING -DTEST_BLOCK_MMIO -DTEST_BLOCK_PAGING
CFLAGS += -DTEST_BLOCK_READ -DTEST_BLOCK_BAD_ID
SOURCES += mm/pt.c mm/kvm.c drivers/virtio_blk.c drivers/block_bad_id_test.c
endif

ifneq ($(filter $(MODE),kernel-irq-return kernel-irq-return-paging kernel-irq-fault),)
CFLAGS += -DTEST_KERNEL_IRQ_RETURN
SOURCES += arch/riscv/kernel_irq_entry.S arch/riscv/kernel_irq_test.c arch/riscv/timer.c arch/riscv/kernel_irq_regs.S
endif

ifeq ($(MODE),kernel-irq-return-paging)
CFLAGS += -DTEST_KERNEL_PAGING
SOURCES += mm/pt.c mm/kvm.c
endif

ifeq ($(MODE),kernel-irq-fault)
CFLAGS += -DTEST_KERNEL_TRAP
endif

ifeq ($(MODE),plic-paging)
CFLAGS += -DTEST_KERNEL_PAGING -DTEST_PLIC
SOURCES += mm/pt.c mm/kvm.c arch/riscv/plic.c arch/riscv/plic_test.c
endif

ifneq ($(filter $(MODE),block-read-irq-paging block-write-irq-paging),)
CFLAGS += -DTEST_KERNEL_PAGING -DTEST_BLOCK_MMIO -DTEST_BLOCK_PAGING -DTEST_PLIC -DTEST_BLOCK_IRQ
SOURCES += mm/pt.c mm/kvm.c drivers/virtio_blk.c arch/riscv/plic.c arch/riscv/kernel_irq_entry.S
endif

ifeq ($(MODE),block-read-irq-paging)
CFLAGS += -DTEST_BLOCK_READ
SOURCES += drivers/block_read_test.c
endif

ifeq ($(MODE),block-write-irq-paging)
CFLAGS += -DTEST_BLOCK_WRITE
SOURCES += drivers/block_write_test.c
endif

ifneq ($(filter $(MODE),block-write-trace block-write-trace-paging block-write-trace-timeout block-write-trace-timeout-paging),)
CFLAGS += -DTEST_BLOCK_WRITE -DCONFIG_BLOCK_TRACE
CFLAGS += -DTRACE_GIT_COMMIT=\"$(shell git rev-parse HEAD)\"
SOURCES += drivers/virtio_blk.c drivers/block_write_test.c
SOURCES += drivers/trace.c drivers/trace_codec.c drivers/trace_host.c
endif

ifneq ($(filter $(MODE),block-write-trace-paging block-write-trace-timeout-paging),)
CFLAGS += -DTEST_KERNEL_PAGING -DTEST_BLOCK_MMIO -DTEST_BLOCK_PAGING
SOURCES += mm/pt.c mm/kvm.c
endif

ifneq ($(filter $(MODE),block-write-trace-timeout block-write-trace-timeout-paging),)
CFLAGS += -DTEST_BLOCK_TIMEOUT -DTEST_TRACE_WRITE_TIMEOUT
endif

ifeq ($(MODE),config-probe)
SOURCES := arch/riscv/entry.S arch/riscv/irq.c arch/riscv/trampoline.S kernel/uart.c kernel/panic.c drivers/boot_config.c tests/boot_config_probe.c
endif

ifeq ($(WRITE_CONTEXT_VERIFY),1)
ifneq ($(MODE),block-write-trace)
$(error WRITE_CONTEXT_VERIFY requires MODE=block-write-trace)
endif
CFLAGS += -DTEST_WRITE_CONTEXT
endif

# Explicit standalone runtime probe; not a production B mutex integration.
ifeq ($(RUNTIME_PROBE),1)
ifneq ($(MODE),block-write)
$(error RUNTIME_PROBE requires MODE=block-write)
endif
SOURCES := arch/riscv/entry.S arch/riscv/irq.c arch/riscv/trampoline.S
SOURCES += arch/riscv/trap_entry.S arch/riscv/trap.c arch/riscv/kernel_irq_entry.S
SOURCES += arch/riscv/timer.c kernel/uart.c kernel/panic.c mm/page.c
SOURCES += drivers/virtio_blk.c tests/block_runtime_probe.c
CFLAGS += -DTEST_KERNEL_IRQ_RETURN -DBLOCK_RUNTIME_TEST
ifeq ($(RUNTIME_FAULT),timeout)
CFLAGS += -DTEST_BLOCK_TIMEOUT
endif
ifeq ($(RUNTIME_FAULT),bad-id)
CFLAGS += -DTEST_BLOCK_BAD_ID
endif
endif

.PHONY: all run clean
all: $(KERNEL)

$(KERNEL): $(SOURCES) $(HEADERS) arch/riscv/kernel.ld Makefile include/kernel/asm_offsets.h
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -nostdlib -nostartfiles -static -no-pie -Wl,--build-id=none -Wl,-T,arch/riscv/kernel.ld -Wl,-Map,$(BUILD)/kernel.map $(SOURCES) -o $@

run: $(KERNEL)
	qemu-system-riscv64 -machine virt -bios default -m 128M -smp 1 -nographic -kernel $(KERNEL)

clean:
	rm -f $(KERNEL) $(BUILD)/kernel.map
