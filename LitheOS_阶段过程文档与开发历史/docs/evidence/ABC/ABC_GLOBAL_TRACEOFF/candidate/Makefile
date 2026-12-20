CROSS := riscv64-unknown-elf-
CC := $(CROSS)gcc

MODE ?= normal
VALID_MODES := h2-fork h2-fork-fault h2-user normal phase3 exec-probe page double-free invalid-free panic pt aspace context context-paging h2-irq h2-irq-paging h2-irq-fault h2-idle h2-idle-paging
ifeq ($(filter $(MODE),$(VALID_MODES)),)
$(error Unsupported MODE: $(MODE))
endif

BUILD := build/$(MODE)
ifeq ($(MODE):$(B_VERIFY),phase3:1)
BUILD := build/phase3-verify
endif
ifeq ($(B_FS_V1),1)
ifneq ($(MODE):$(B_VERIFY),phase3:)
$(error B_FS_V1 requires MODE=phase3 without B_VERIFY)
endif
BUILD := $(BUILD)-v1
endif
ifneq ($(B_WORKLOAD),)
ifneq ($(MODE):$(B_VERIFY),phase3:)
$(error B_WORKLOAD requires MODE=phase3 without B_VERIFY)
endif
ifneq ($(words $(B_WORKLOAD)),1)
$(error B_WORKLOAD requires exactly one scenario)
endif
ifneq ("$(B_WORKLOAD)","$(strip $(B_WORKLOAD))")
$(error Unexpected whitespace in B_WORKLOAD)
endif
ifeq ($(filter create overwrite append mkdir unlink reuse runtime,$(B_WORKLOAD)),)
$(error Unknown B_WORKLOAD)
endif
BUILD := $(BUILD)-workload-$(B_WORKLOAD)
endif
ifeq ($(B_A_P4),1)
ifneq ($(MODE):$(B_VERIFY),phase3:)
$(error B_A_P4 requires MODE=phase3 without B_VERIFY)
endif
ifneq ($(filter-out runtime,$(B_WORKLOAD)),)
$(error B_A_P4 requires B_WORKLOAD=runtime or no workload)
endif
BUILD := $(BUILD)-a-p4
endif
ifeq ($(B_P4_SHELL),1)
BUILD := $(BUILD)-shell
endif
KERNEL := $(BUILD)/kernel.elf

CFLAGS := -march=rv64ima -mabi=lp64 -mcmodel=medany -msmall-data-limit=0
CFLAGS += -ffreestanding -fno-builtin -fno-stack-protector -fno-pie
CFLAGS += -std=c11 -Wall -Wextra -Werror -O2 -g -Iinclude

SOURCES := arch/riscv/entry.S arch/riscv/irq.c
SOURCES += arch/riscv/context_switch.S arch/riscv/trampoline.S
SOURCES += kernel/main.c kernel/uart.c kernel/panic.c mm/page.c kernel/buf.c drivers/virtio_blk.c
HEADERS := $(wildcard include/kernel/*.h) $(wildcard mm/*.h drivers/*.h include/uapi/*.h include/shared/*.h)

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

ifneq ($(filter context context-paging,$(MODE)),)
SOURCES := $(filter-out kernel/main.c kernel/buf.c drivers/virtio_blk.c,$(SOURCES))
SOURCES += arch/riscv/trap.c arch/riscv/trap_entry.S
SOURCES += tests/context_switch_test.c tests/context_switch_regs.S
endif
ifeq ($(MODE),context-paging)
CFLAGS += -DTEST_CONTEXT_PAGING
SOURCES += arch/riscv/tlb.c mm/pt.c mm/kvm.c
endif

ifneq ($(filter h2-irq h2-irq-paging h2-irq-fault,$(MODE)),)
SOURCES := $(filter-out kernel/main.c kernel/buf.c drivers/virtio_blk.c,$(SOURCES))
CFLAGS += -DH2_KERNEL_IRQ -DH2_IRQ_PROBE -ffunction-sections -fdata-sections -Wl,--gc-sections
SOURCES += arch/riscv/trap.c arch/riscv/kernel_irq_entry.S arch/riscv/kernel_irq.c arch/riscv/timer.c
SOURCES += kernel/proc.c kernel/sync.c kernel/runqueue.c tests/h2_irq.c tests/kernel_irq_regs.S
HEADERS += $(wildcard kernel/*.h)
endif
ifeq ($(MODE),h2-irq-paging)
CFLAGS += -DH2_IRQ_PAGING
SOURCES += arch/riscv/tlb.c mm/pt.c mm/kvm.c
endif
ifeq ($(MODE),h2-irq-fault)
CFLAGS += -DH2_IRQ_FAULT
endif

ifneq ($(filter h2-idle h2-idle-paging,$(MODE)),)
SOURCES := $(filter-out kernel/main.c kernel/buf.c drivers/virtio_blk.c,$(SOURCES))
CFLAGS += -DH2_KERNEL_IRQ -DH2_IDLE_PROBE -ffunction-sections -fdata-sections -Wl,--gc-sections
SOURCES += arch/riscv/trap.c arch/riscv/kernel_irq_entry.S arch/riscv/kernel_irq.c arch/riscv/timer.c
SOURCES += kernel/proc.c kernel/sync.c kernel/runqueue.c mm/pt.c mm/aspace.c mm/uaccess.c tests/h2_idle.c
HEADERS += $(wildcard kernel/*.h)
endif
ifeq ($(MODE),h2-idle-paging)
CFLAGS += -DH2_IDLE_PAGING
SOURCES += arch/riscv/tlb.c mm/kvm.c
endif

ifeq ($(MODE),h2-user)
SOURCES := $(filter-out kernel/main.c kernel/buf.c drivers/virtio_blk.c,$(SOURCES))
CFLAGS += -DH2_KERNEL_IRQ -DH2_USER_PROBE -ffunction-sections -fdata-sections -Wl,--gc-sections
SOURCES += arch/riscv/trap.c arch/riscv/kernel_irq_entry.S arch/riscv/kernel_irq.c arch/riscv/timer.c
SOURCES += arch/riscv/user_trap_entry.S arch/riscv/user_return.c arch/riscv/proc_user_trap.c
SOURCES += kernel/proc.c kernel/sync.c kernel/runqueue.c kernel/syscall.c
SOURCES += mm/pt.c mm/kvm.c mm/aspace.c mm/uaccess.c arch/riscv/tlb.c
SOURCES += tests/h2_user.c tests/h2_user_probe.S
HEADERS += $(wildcard kernel/*.h)
endif

ifneq ($(filter h2-fork h2-fork-fault,$(MODE)),)
SOURCES := $(filter-out kernel/main.c kernel/buf.c drivers/virtio_blk.c,$(SOURCES))
CFLAGS += -DH2_KERNEL_IRQ -DH2_IDLE_PROBE -ffunction-sections -fdata-sections -Wl,--gc-sections
SOURCES += arch/riscv/trap.c arch/riscv/kernel_irq_entry.S arch/riscv/kernel_irq.c arch/riscv/timer.c
SOURCES += arch/riscv/user_trap_entry.S arch/riscv/user_return.c arch/riscv/proc_user_trap.c
SOURCES += kernel/proc.c kernel/sync.c kernel/runqueue.c kernel/syscall.c
SOURCES += mm/pt.c mm/kvm.c mm/aspace.c mm/uaccess.c arch/riscv/tlb.c
SOURCES += tests/h2_fork.c tests/h2_fork_probe.S
HEADERS += $(wildcard kernel/*.h)
endif

ifeq ($(MODE),h2-fork-fault)
CFLAGS += -DH2_CHILD_FAULT
endif

# normal and phase3 share A's H2_BOOT production path; exec-probe remains isolated.
ifneq ($(filter normal phase3 exec-probe,$(MODE)),)
CFLAGS += -DH2_KERNEL_IRQ -DH2_BOOT -ffunction-sections -fdata-sections -Wl,--gc-sections
SOURCES += arch/riscv/trap.c arch/riscv/kernel_irq_entry.S arch/riscv/kernel_irq.c arch/riscv/timer.c
SOURCES += kernel/proc.c kernel/sync.c kernel/runqueue.c mm/pt.c mm/kvm.c mm/aspace.c mm/uaccess.c arch/riscv/tlb.c
HEADERS += $(wildcard kernel/*.h)
SOURCES += arch/riscv/user_trap_entry.S arch/riscv/user_return.c arch/riscv/proc_user_trap.c
SOURCES += kernel/mutex.c kernel/pipe.c
CFLAGS += -Wl,-u,mutex_init,-u,mutex_lock,-u,mutex_unlock,-u,pipe_core_create,-u,pipe_read,-u,pipe_write,-u,pipe_end_close
ifeq ($(MODE),phase3)
CFLAGS += -DB_PHASE3
ifeq ($(B_FS_V1),1)
CFLAGS += -DB_FS_V1 -DB_C_FS_MOUNT
SOURCES += kernel/fd.c kernel/pipe_file.c kernel/console_io_b.c $(V1_PROVIDER_SOURCES)
endif
ifeq ($(B_P4_INTEGRATED),1)
ifneq ($(B_A_P4):$(B_FS_V1),1:1)
$(error B_P4_INTEGRATED requires B_A_P4=1 and B_FS_V1=1)
endif
CFLAGS += -DB_C_FS
SOURCES += kernel/fs.c kernel/journal.c kernel/console.c kernel/uart_rx.c
endif
ifeq ($(B_P4_SHELL),1)
ifneq ($(B_P4_INTEGRATED):$(B_WORKLOAD),1:)
$(error B_P4_SHELL requires B_P4_INTEGRATED=1 without B_WORKLOAD)
endif
CFLAGS += -DCONFIG_UART_RX -DTEST_PLIC
endif
ifeq ($(B_VERIFY),1)
CFLAGS += -DB_VERIFY
SOURCES += tests/b_verify.c
endif
endif
SOURCES += kernel/syscall.c kernel/exec.c kernel/init.c kernel/init_image.S mm/elf.c
INIT_ELF := $(BUILD)/init.elf
INIT_USER_SOURCE := user/init.c
ifeq ($(B_FS_V1),1)
INIT_USER_SOURCE := user/disk_boot.c
endif
ifneq ($(B_WORKLOAD),)
CFLAGS += -DB_WORKLOAD
INIT_USER_SOURCE := user/crash_workload.c
SOURCES += kernel/workload.c
ifneq ($(B_WORKLOAD),runtime)
CFLAGS += -DB_PROBE -DB_SCENARIO='"$(B_WORKLOAD)"'
SOURCES += tests/b_workload_probe.c
endif
endif
ifeq ($(B_A_P4),1)
B_TRACE_REV ?= $(shell git rev-parse HEAD)
CFLAGS += -DB_A_P4 -DTEST_BLOCK_PAGING -DB_TRACE_REV='"$(B_TRACE_REV)"' -DCONFIG_BLOCK_TRACE
# Global CONFIG_BLOCK_TRACE switch; boot identity/session output stays linked.
P4_TRACE ?= 1
ifeq ($(filter $(P4_TRACE),0 1),)
$(error P4_TRACE must be 0 or 1)
endif
ifeq ($(P4_TRACE),0)
CFLAGS += -UCONFIG_BLOCK_TRACE
BUILD := $(BUILD)-traceoff
KERNEL := $(BUILD)/kernel.elf
endif
CFLAGS += -Wl,--wrap=arch_kernel_irq_dispatch
SOURCES += kernel/boot_p4.c kernel/block_runtime_b.c kernel/boot_gate.c
SOURCES += drivers/boot_config.c drivers/trace.c drivers/trace_codec.c
ifneq ($(B_WORKLOAD),)
SOURCES += kernel/workload_a.c
endif
endif
ifeq ($(MODE):$(B_VERIFY),phase3:1)
INIT_USER_SOURCE += user/shell.c tests/shell_guest.c
INIT_USER_FLAGS_EXTRA := -DB_VERIFY
endif
INIT_USER_FLAGS := -march=rv64ima -mabi=lp64 -mcmodel=medany -msmall-data-limit=0
INIT_USER_FLAGS += -ffreestanding -fno-builtin -fno-stack-protector -fno-pie -std=c11 -Wall -Wextra -Werror -O2 -g -Iinclude -Iuser/include
CFLAGS += -DINIT_ELF_PATH='"$(INIT_ELF)"'
ifeq ($(MODE),exec-probe)
EXEC_TARGET_ELF := $(BUILD)/exec_target.elf
CFLAGS += -DH2_EXEC_PROBE -DEXEC_TARGET_ELF_PATH='"$(EXEC_TARGET_ELF)"'
INIT_USER_SOURCE := tests/exec_probe_init.c
SOURCES += tests/exec_probe_kernel.c tests/exec_probe_target_image.S
$(EXEC_TARGET_ELF): user/crt0.S tests/exec_probe_target.c user/syscall.c user/include/ulib.h user/user.ld include/uapi/syscall.h include/uapi/abi.h
	mkdir -p $(BUILD)
	$(CC) $(INIT_USER_FLAGS) $(INIT_USER_FLAGS_EXTRA) -nostdlib -nostartfiles -static -no-pie -Wl,--build-id=none -Wl,-T,user/user.ld user/crt0.S tests/exec_probe_target.c user/syscall.c -o $@
$(KERNEL): $(EXEC_TARGET_ELF)
endif
$(INIT_ELF): user/include/shell.h user/crt0.S $(INIT_USER_SOURCE) user/syscall.c user/include/ulib.h user/user.ld include/uapi/syscall.h include/uapi/abi.h include/uapi/errno.h
	mkdir -p $(BUILD)
	$(CC) $(INIT_USER_FLAGS) $(INIT_USER_FLAGS_EXTRA) -nostdlib -nostartfiles -static -no-pie -Wl,--build-id=none -Wl,-T,user/user.ld user/crt0.S $(INIT_USER_SOURCE) user/syscall.c -o $@
$(KERNEL): $(INIT_ELF)
ifeq ($(INIT_VERIFY),1)
CFLAGS += -DH2_INIT_PROBE -Wl,--wrap=page_alloc
SOURCES += tests/init_loader.c
endif
endif

# B consumes A's pinned provider without vendoring or editing A sources.
# A full clone needs origin/feat/a-p3-user-bytes. Fail closed if unavailable.
ifneq ($(filter normal phase3 exec-probe,$(MODE)),)
B_MM := $(BUILD)/b-mm
SOURCES := $(subst mm/aspace.c,$(B_MM)/mm/aspace.c,$(SOURCES))
CFLAGS := -DB_USER_BYTES -I$(B_MM)/include -Imm $(CFLAGS)
HEADERS += $(B_MM)/include/kernel/mm.h
$(B_MM)/mm/aspace.c $(B_MM)/include/kernel/mm.h &: tools/b_mm.py Makefile
	python3 -B tools/b_mm.py $(B_MM)
endif

.DEFAULT_GOAL := all
.PHONY: all run clean
all: $(KERNEL)

include/kernel/asm_offsets.h: tools/gen_asm_offsets.py include/kernel/proc.h include/kernel/sync.h include/uapi/abi.h
	python3 -B tools/gen_asm_offsets.py

$(KERNEL): include/kernel/asm_offsets.h $(SOURCES) $(HEADERS) arch/riscv/kernel.ld Makefile
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -nostdlib -nostartfiles -static -no-pie -Wl,--build-id=none -Wl,-T,arch/riscv/kernel.ld -Wl,-Map,$(BUILD)/kernel.map $(SOURCES) -o $@

run: $(KERNEL)
	qemu-system-riscv64 -machine virt -bios default -m 128M -smp 1 -nographic -kernel $(KERNEL)

clean:
	rm -f $(KERNEL) $(BUILD)/kernel.map

.PHONY: crash-test recovery-test report
crash-test:
	python3 tools/crash/run.py --cuts "$(CUTS)" --kernel "$(KERNEL)" --expect "$(EXPECT)" --out "$(OUT)" --fsck "$(or $(FSCK),tools/fsck/main.py)"
recovery-test:
	python3 tools/crash/recovery_again.py --run "$(RUN)" --out "$(OUT)"
report:
	python3 tools/crash/report.py --input "$(RUN)" --output "$(OUT)"

.PHONY: b4-consumer
b4-consumer:
	@mkdir -p build/b4
	$(CC) $(CFLAGS) -Itests/b_contract -DB_FS_V1 -DB_C_FS_MOUNT -c kernel/syscall.c -o build/b4/syscall.o
	$(CC) $(CFLAGS) -Itests/b_contract -DB_FS_V1 -DB_C_FS_MOUNT -c kernel/fd.c -o build/b4/fd.o

.PHONY: crash-workload
crash-workload:
	@mkdir -p build/b4
	$(CC) $(INIT_USER_FLAGS) -nostdlib -nostartfiles -static -no-pie -Wl,--build-id=none -Wl,-T,user/user.ld user/crt0.S user/crash_workload.c user/syscall.c -o build/b4/workload.elf
