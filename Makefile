CROSS := riscv64-unknown-elf-
CC := $(CROSS)gcc

MODE ?= normal
VALID_MODES := h2-fork h2-fork-fault h2-user normal phase3 exec-probe bc-fs-probe bc-fs-lifecycle bc-fs-lifecycle-rv64 bc-fs-regression page double-free invalid-free panic pt aspace context context-paging h2-irq h2-irq-paging h2-irq-fault h2-idle h2-idle-paging
ifeq ($(filter $(MODE),$(VALID_MODES)),)
$(error Unsupported MODE: $(MODE))
endif

BUILD := build/$(MODE)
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

ifneq ($(filter normal phase3 exec-probe bc-fs-probe bc-fs-lifecycle bc-fs-lifecycle-rv64 bc-fs-regression,$(MODE)),)
CFLAGS += -DH2_KERNEL_IRQ -DH2_BOOT -ffunction-sections -fdata-sections -Wl,--gc-sections
SOURCES += arch/riscv/trap.c arch/riscv/kernel_irq_entry.S arch/riscv/kernel_irq.c arch/riscv/timer.c
SOURCES += kernel/proc.c kernel/sync.c kernel/runqueue.c mm/pt.c mm/kvm.c mm/aspace.c mm/uaccess.c arch/riscv/tlb.c
HEADERS += $(wildcard kernel/*.h)
SOURCES += arch/riscv/user_trap_entry.S arch/riscv/user_return.c arch/riscv/proc_user_trap.c
SOURCES += kernel/syscall.c kernel/exec.c kernel/init.c kernel/init_image.S mm/elf.c
ifeq ($(MODE),bc-fs-probe)
CFLAGS += -DB_C_FS_PROBE -DB_C_FS
SOURCES += kernel/fs.c kernel/journal.c kernel/mutex.c
endif
ifeq ($(MODE),bc-fs-lifecycle)
CFLAGS += -DB_C_FS
SOURCES += kernel/fs.c kernel/journal.c kernel/mutex.c
endif
ifeq ($(MODE),bc-fs-lifecycle-rv64)
CFLAGS += -DB_C_FS -DBC03_RV64_TEST
SOURCES += kernel/fs.c kernel/journal.c kernel/mutex.c tests/bc03_rv64.c
endif
ifeq ($(MODE),bc-fs-regression)
CFLAGS += -DB_C_FS -DBC_FS_REGRESSION
SOURCES += kernel/fs.c kernel/journal.c kernel/mutex.c tests/bc_fs_regression.c
endif
ifeq ($(FS_OP_VERIFY),1)
ifneq ($(JOURNAL_VERIFY),1)
$(error FS_OP_VERIFY requires JOURNAL_VERIFY=1)
endif
CFLAGS += -DFS_OP_VERIFY
endif
ifeq ($(C_FILES_VERIFY),1)
ifneq ($(MODE),bc-fs-probe)
$(error C_FILES_VERIFY requires MODE=bc-fs-probe)
endif
CFLAGS += -DC_FILES_VERIFY
SOURCES += tests/c_files_verify.c
endif
ifeq ($(FS_LOCK_VERIFY),1)
ifneq ($(MODE),bc-fs-probe)
$(error FS_LOCK_VERIFY requires MODE=bc-fs-probe)
endif
ifeq ($(JOURNAL_VERIFY),1)
$(error FS_LOCK_VERIFY conflicts with JOURNAL_VERIFY)
endif
CFLAGS += -DFS_LOCK_VERIFY
SOURCES += tests/fs_lock_verify.c
endif
ifeq ($(JOURNAL_VERIFY),1)
ifneq ($(MODE),bc-fs-probe)
$(error JOURNAL_VERIFY requires MODE=bc-fs-probe)
endif
CFLAGS += -DJOURNAL_VERIFY -DCONFIG_BLOCK_TRACE
SOURCES += drivers/trace.c drivers/trace_codec.c drivers/trace_host.c tests/journal_verify.c
endif
INIT_ELF := $(BUILD)/init.elf
INIT_USER_SOURCE := user/init.c
ifeq ($(UART_USER_VERIFY),1)
ifneq ($(UART_INPUT),1)
$(error UART_USER_VERIFY requires UART_INPUT=1)
endif
CFLAGS += -DUART_USER_VERIFY
INIT_USER_SOURCE := tests/uart_user_spin.c
endif
ifeq ($(MODE),bc-fs-lifecycle-rv64)
INIT_USER_SOURCE := tests/bc03_rv64_init.c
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
	$(CC) $(INIT_USER_FLAGS) -nostdlib -nostartfiles -static -no-pie -Wl,--build-id=none -Wl,-T,user/user.ld user/crt0.S tests/exec_probe_target.c user/syscall.c -o $@
$(KERNEL): $(EXEC_TARGET_ELF)
endif
$(INIT_ELF): user/crt0.S $(INIT_USER_SOURCE) user/syscall.c user/include/ulib.h user/user.ld include/uapi/syscall.h include/uapi/abi.h
	mkdir -p $(BUILD)
	$(CC) $(INIT_USER_FLAGS) -nostdlib -nostartfiles -static -no-pie -Wl,--build-id=none -Wl,-T,user/user.ld user/crt0.S $(INIT_USER_SOURCE) user/syscall.c -o $@
$(KERNEL): $(INIT_ELF)
ifeq ($(INIT_VERIFY),1)
CFLAGS += -DH2_INIT_PROBE -Wl,--wrap=page_alloc
SOURCES += tests/init_loader.c
endif
endif

# Opt-in until A/C Console integration is verified. No default mode change.
ifeq ($(UART_INPUT),1)
ifeq ($(filter normal phase3 exec-probe bc-fs-probe bc-fs-lifecycle bc-fs-lifecycle-rv64 bc-fs-regression,$(MODE)),)
$(error UART_INPUT=1 requires an H2_BOOT mode)
endif
CFLAGS += -DCONFIG_UART_RX
ifeq ($(UART_RX_VERIFY),1)
CFLAGS += -DUART_RX_VERIFY
endif
SOURCES += kernel/uart_rx.c
endif

# C Console 文件对象与自验探针：file 池（kernel/fs.c）只在 bc-* 模式编译，
# console.c 必须跟随；CONSOLE_VERIFY=1 额外要求 UART_INPUT=1 与 bc-* 模式。
# 探针在 init 进程 first-run 上下文运行，通过后回用户态（INIT exit 7）；
# 喂字节驱动见 tools/console_verify_feed.py。
ifneq ($(filter bc-fs-probe bc-fs-lifecycle bc-fs-lifecycle-rv64 bc-fs-regression,$(MODE)),)
SOURCES += kernel/console.c kernel/pipe.c kernel/pipe_file.c
endif
ifeq ($(CONSOLE_VERIFY),1)
ifeq ($(UART_INPUT),1)
ifneq ($(filter bc-fs-probe bc-fs-lifecycle bc-fs-lifecycle-rv64 bc-fs-regression,$(MODE)),)
CFLAGS += -DCONSOLE_VERIFY
SOURCES += kernel/console_verify.c
else
$(error CONSOLE_VERIFY requires a B_C_FS mode with fs.c such as bc-fs-probe)
endif
else
$(error CONSOLE_VERIFY requires UART_INPUT=1)
endif
endif

# The regression suite mutates its disk image. Run it on a disposable copy.
RUN_DISK_IMAGE := base.img
ifeq ($(MODE),bc-fs-regression)
RUN_DISK_IMAGE := $(BUILD)/fs-regression.img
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
ifneq ($(filter bc-fs-probe bc-fs-lifecycle bc-fs-lifecycle-rv64 bc-fs-regression,$(MODE)),)
	test -f base.img || python3 tools/mkfs/mkfs.py
ifeq ($(MODE),bc-fs-regression)
	cp base.img $(RUN_DISK_IMAGE)
endif
	qemu-system-riscv64 -machine virt -bios default -m 128M -smp 1 -nographic -kernel $(KERNEL) -global virtio-mmio.force-legacy=false -drive file=$(RUN_DISK_IMAGE),if=none,format=raw,id=hd0 -device virtio-blk-device,drive=hd0
else
	qemu-system-riscv64 -machine virt -bios default -m 128M -smp 1 -nographic -kernel $(KERNEL)
endif

clean:
	rm -f $(KERNEL) $(BUILD)/kernel.map
