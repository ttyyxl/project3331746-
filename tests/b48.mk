# Isolated B/C legacy mount and Console probe.
SOURCES := $(filter-out kernel/main.c kernel/init.c kernel/exec.c kernel/syscall.c \
    kernel/init_image.S mm/elf.c kernel/boot_p4.c,$(SOURCES))
SOURCES += kernel/fd.c kernel/fs.c kernel/journal.c kernel/console.c kernel/uart_rx.c kernel/fs_mount_b.c kernel/console_io_b.c tests/b48_console.c
CFLAGS += -DB_C_FS -DB_C_FS_MOUNT -DB_C_LEGACY_TEST -DB_C_LEGACY_MOUNT -Wl,--wrap=file_new_console

ifeq ($(B48_MAKE_TX),1)
CFLAGS += -DB48_MAKE_TX
endif
