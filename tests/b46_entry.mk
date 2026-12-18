CFLAGS += -DB_PROBE -DB46_REV='"$(B46_REV)"' -Wl,--wrap=kernel_main
SOURCES += kernel/workload_a.c tests/b46_entry.c drivers/boot_config.c drivers/trace.c drivers/trace_codec.c
$(KERNEL): kernel/workload_a.c tests/b46_entry.c drivers/boot_config.c drivers/trace.c drivers/trace_codec.c
