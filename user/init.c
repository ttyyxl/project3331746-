#include <stdbool.h>
#include <stdint.h>

#include <ulib.h>
#include <uapi/errno.h>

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

    /*
     * Exercise the production SYS_SBRK path backed by A's as_resize_heap().
     * Grow one page, write it, shrink it, and verify invalid boundaries do
     * not mutate the current break.
     */
    int64_t heap_base = sbrk(0);
    if (heap_base <= 0)
        return 10;

    int64_t old = sbrk(16);
    if (old != heap_base)
        return 11;

    volatile uint64_t *heap_slot =
        (volatile uint64_t *)(uintptr_t)old;
    const uint64_t parent_value = UINT64_C(0x504152454e545f31);
    const uint64_t child_value = UINT64_C(0x4348494c445f3031);
    *heap_slot = parent_value;
    if (*heap_slot != parent_value)
        return 12;

    old = sbrk(-16);
    if (old != heap_base + 16)
        return 13;
    if (sbrk(-1) != -(int64_t)EINVAL)
        return 14;
    if (sbrk(INT64_MAX) != -(int64_t)ENOMEM)
        return 15;
    if (sbrk(0) != heap_base)
        return 16;

    /* Recreate a private heap page for the fork-copy isolation check. */
    old = sbrk(16);
    if (old != heap_base)
        return 17;
    heap_slot = (volatile uint64_t *)(uintptr_t)old;
    *heap_slot = parent_value;

    /*
     * The kernel's H2 fork/wait path is already covered by its dedicated
     * probe mode.  This adds the public C wrappers and exercises that same
     * path through the production embedded-INIT boot.
     */
    pid_t child = fork();
    if (child < 0 || child == self)
        return 18;

    if (child == 0) {
        if (getpid() <= 0 || *heap_slot != parent_value)
            exit(41);
        *heap_slot = child_value;
        exit(42);
    }

    /*
     * First wait deliberately targets the RX-only text page.  copyout must
     * fail with EFAULT without consuming the zombie; a second wait succeeds.
     */
    if (wait((int *)(uintptr_t)0x1000) != -(pid_t)EFAULT)
        return 19;

    int status = -1;
    pid_t waited = wait(&status);
    if (waited != child || status != 42)
        return 20;

    /* as_clone must give the child a private copy of the writable heap. */
    if (*heap_slot != parent_value)
        return 21;

    if (wait(0) != -(pid_t)ECHILD)
        return 22;

    old = sbrk(-16);
    if (old != heap_base + 16 || sbrk(0) != heap_base)
        return 23;

    struct procinfo_v1 entries[4];
    ssize_t count = ps(entries, 4);
    if (count != 1)
        return 24;

    bool found_self = false;
    for (ssize_t i = 0; i < count; ++i) {
        if (entries[i].version != UAPI_VERSION)
            return 25;
        if (entries[i].pid == self)
            found_self = true;
    }
    if (!found_self)
        return 26;

    /* Keep the established P3-02 boot marker and exit status stable. */
    return 7;
}
