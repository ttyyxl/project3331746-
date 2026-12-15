#include <ulib.h>
/* Verify that the ELF loader correctly zeroes the BSS segment. */
static volatile uint64_t probe_bss;

int main(void)
{
    /* BSS must be zero-initialized by the ELF loader. */
    if (probe_bss != 0)
        return 16;

    probe_bss = 0x50524f42455f4253ULL;

    if (probe_bss != 0x50524f42455f4253ULL)
        return 17;

    pid_t self = getpid();
    if (self <= 0)
        return 10;

    uint64_t before = uptime();
    if (sleep(1) < 0)
        return 11;
    uint64_t after = uptime();
    if (after < before)
        return 12;

    struct procinfo_v1 entries[4];
    ssize_t count = ps(entries, 4);
    if (count < 1 || count > 4)
        return 13;

    for (ssize_t i = 0; i < count; i++) {
        if (entries[i].version != UAPI_VERSION)
            return 14;
        if (entries[i].pid == self)
            return 0;
    }

    return 15;
}
