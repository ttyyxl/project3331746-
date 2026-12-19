# B-owned user build only; does not replace A's kernel Makefile.
CROSS_COMPILE ?= riscv64-unknown-elf-
CC := $(CROSS_COMPILE)gcc
LD := $(CROSS_COMPILE)ld
OBJCOPY := $(CROSS_COMPILE)objcopy
READELF := $(CROSS_COMPILE)readelf
PYTHON ?= python3
OUT ?= ../build/user

TARGET_FLAGS := -march=rv64ima -mabi=lp64 -mcmodel=medany -msmall-data-limit=0
CPPFLAGS := -Iinclude -I../include
CFLAGS := $(TARGET_FLAGS) -std=c11 -O2 -g -ffreestanding -fno-builtin \
          -fno-stack-protector -fno-pic -fno-pie -fno-asynchronous-unwind-tables \
          -Wall -Wextra -Werror
LDFLAGS := $(TARGET_FLAGS) -nostdlib -static -no-pie \
           -Wl,--build-id=none -Wl,-z,max-page-size=4096 -Wl,-T,user.ld

# Optional compact ELF layout for testing with C's direct-block-only filesystem.
ifeq ($(COMPACT),1)
CFLAGS := $(filter-out -O2 -g,$(CFLAGS)) -Os -flto -ffunction-sections -fdata-sections
LDFLAGS := $(TARGET_FLAGS) -flto -nostdlib -static -no-pie -Wl,--build-id=none,-z,max-page-size=16,--gc-sections -Wl,-T,compact.ld
endif

.DEFAULT_GOAL := all
.PHONY: all check inspect embed clean
$(OUT)/shell.o: CPPFLAGS += -DSH_FILES
$(OUT)/shell.o: shell.c include/shell.h include/ulib.h | $(OUT)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(OUT)/sh.elf: $(OUT)/crt0.o $(OUT)/shell.o foreground.c sh.c $(OUT)/ulib.o user.ld
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) $(OUT)/crt0.o $(OUT)/shell.o foreground.c sh.c $(OUT)/ulib.o -o $@

all: $(OUT)/sh.elf $(OUT)/init.elf $(OUT)/syscall_probe.elf

$(OUT):
	mkdir -p "$@"

$(OUT)/crt0.o: crt0.S | $(OUT)
	$(CC) $(CPPFLAGS) $(TARGET_FLAGS) -ffreestanding -fno-pic -fno-pie -c $< -o $@

$(OUT)/ulib.o: syscall.c include/ulib.h ../include/uapi/syscall.h ../include/uapi/abi.h | $(OUT)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(OUT)/init.o: init.c include/ulib.h ../include/uapi/errno.h ../include/uapi/abi.h | $(OUT)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(OUT)/syscall_probe.o: syscall_probe.c include/ulib.h ../include/uapi/abi.h | $(OUT)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(OUT)/init.elf: $(OUT)/crt0.o $(OUT)/init.o $(OUT)/ulib.o user.ld
	$(CC) $(LDFLAGS) $(OUT)/crt0.o $(OUT)/init.o $(OUT)/ulib.o -o $@

$(OUT)/syscall_probe.elf: $(OUT)/crt0.o $(OUT)/syscall_probe.o $(OUT)/ulib.o user.ld
	$(CC) $(LDFLAGS) $(OUT)/crt0.o $(OUT)/syscall_probe.o $(OUT)/ulib.o -o $@

check: $(OUT)/init.elf $(OUT)/syscall_probe.elf
	$(PYTHON) ../tools/check_user_elf.py $(OUT)/init.elf
	$(PYTHON) ../tools/check_user_elf.py $(OUT)/syscall_probe.elf

inspect: $(OUT)/init.elf $(OUT)/syscall_probe.elf
	$(READELF) -h -l -s $(OUT)/init.elf
	$(READELF) -h -l -s $(OUT)/syscall_probe.elf

# Preparation only: A must explicitly integrate this object into its build.
# Keep the existing init blob symbols stable for A's loader integration.
embed: $(OUT)/init_blob.o

$(OUT)/init_blob.o: $(OUT)/init.elf
	cd "$(OUT)" && $(LD) -r -b binary init.elf -o init_blob.o
	$(OBJCOPY) --rename-section .data=.rodata.user_init,alloc,load,readonly,data,contents $@

clean:
	rm -f $(PROGRAMS) "$(OUT)/sh.elf" "$(OUT)/shell.o" "$(OUT)/crt0.o" "$(OUT)/ulib.o" "$(OUT)/init.o" \
	      "$(OUT)/syscall_probe.o" "$(OUT)/init.elf" \
	      "$(OUT)/syscall_probe.elf" "$(OUT)/init_blob.o"

COMMANDS := ls cat echo mkdir rm ps wc meminfo fsstat
PROGRAMS := $(addprefix $(OUT)/bin/,$(COMMANDS) init sh)
all: $(PROGRAMS)
check: check-programs
.PHONY: check-programs
check-programs: $(PROGRAMS)
	@for elf in $^; do echo "$$elf"; $(PYTHON) ../tools/check_user_elf.py "$$elf" || exit 1; done
$(OUT)/bin:
	mkdir -p $@
$(OUT)/bin/init: service.c $(OUT)/crt0.o $(OUT)/ulib.o user.ld | $(OUT)/bin
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) $(OUT)/crt0.o $< $(OUT)/ulib.o -o $@
$(OUT)/bin/sh: $(OUT)/sh.elf | $(OUT)/bin
	cp $< $@
$(OUT)/bin/%: commands.c $(OUT)/crt0.o $(OUT)/ulib.o user.ld | $(OUT)/bin
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) $(OUT)/crt0.o $< $(OUT)/ulib.o -o $@
