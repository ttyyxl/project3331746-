# Include only with A's as_user_bytes declaration and implementation.
CFLAGS += -DB4_A_USER_BYTES
ifeq ($(MODE),exec-probe)
CFLAGS += -Wl,--wrap=proc_exec_commit
SOURCES += tests/b46_exec.c
$(KERNEL): tests/b46_exec.c
endif
ifeq ($(B_VERIFY),1)
INIT_USER_FLAGS_EXTRA += -Wl,--wrap=shell_guest tests/b46_bytes.c
$(INIT_ELF): tests/b46_bytes.c
endif
