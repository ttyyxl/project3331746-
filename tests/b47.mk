# Isolated probe overlay, never part of a normal build.
ifeq ($(B47_RUNTIME),1)
SOURCES := $(filter-out kernel/main.c,$(SOURCES))
SOURCES += tests/b47_runtime.c
CFLAGS += -DBLOCK_RUNTIME_TEST -Wl,--wrap=arch_timer_rearm
ifeq ($(B47_FAULT),timeout)
CFLAGS += -DTEST_BLOCK_TIMEOUT
endif
ifeq ($(B47_FAULT),bad-id)
CFLAGS += -DTEST_BLOCK_BAD_ID
endif
endif
