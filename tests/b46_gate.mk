CFLAGS += -DB46_MODE='"$(B46_MODE)"' -Wl,--wrap=init_boot_start
SOURCES += tests/b46_gate.c
$(KERNEL): tests/b46_gate.c
