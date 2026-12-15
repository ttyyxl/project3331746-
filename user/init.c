#include <stdint.h>

#include <ulib.h>

_Static_assert(sizeof(void *) == 8, "init requires RV64 pointers");
_Static_assert(sizeof(long) == 8, "init requires LP64");

/* BSS must be zeroed by the production ELF loader before main(). */
static volatile uint64_t marker;

int main(void)
{
    if (marker != 0)
        return 1;

    marker = UINT64_C(0x4c495448);
    if (marker != UINT64_C(0x4c495448))
        return 2;

    pid_t self = getpid();
    if (self <= 0)
        return 3;

    uint64_t before = uptime();
    if (sleep(1) < 0)
        return 4;
    uint64_t after = uptime();
    if (after < before)
        return 5;

    struct procinfo_v1 entries[4];
    ssize_t count = ps(entries, 4);
    if (count < 1 || count > 4)
        return 6;

    for (ssize_t i = 0; i < count; ++i) {
        if (entries[i].version != UAPI_VERSION)
            return 8;
        if (entries[i].pid == self)
            return 7;
    }

    return 9;
}
