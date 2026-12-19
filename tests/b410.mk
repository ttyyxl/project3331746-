# Test-only wrappers. Normal B/C kernels do not link these objects.
SOURCES += tests/b410_fsstat.c
CFLAGS += -Wl,--wrap=fs_stats
