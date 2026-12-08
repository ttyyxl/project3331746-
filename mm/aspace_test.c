#include <stddef.h>
#include <stdint.h>
#include <uapi/errno.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#include "aspace_internal.h"

static void require(int condition, const char *message)
{
    if (!condition)
        panic(message);
}

static void check_trapframe(struct aspace *as)
{
    uint64_t pa = 0;
    uint64_t permissions = 0;

    require(pt_lookup(as->root, AS_TRAPFRAME,
                      &pa, &permissions) == 0,
            "trapframe mapping missing");
    require(pa == (uintptr_t)as->trapframe,
            "trapframe physical address mismatch");
    require(permissions == (PT_R | PT_W),
            "trapframe must be supervisor read/write");

    const uint8_t *bytes = (const uint8_t *)as->trapframe;
    for (size_t i = 0; i < PAGE_SIZE; ++i)
        require(bytes[i] == 0, "trapframe page not zero");

    require((as_satp(as) >> 60) == 8,
            "satp mode is not Sv39");
    require((as_satp(as) & ((1UL << 44) - 1)) ==
            ((uintptr_t)as->root >> 12),
            "satp root PPN mismatch");
}

void aspace_selftest(void)
{
    uint64_t before = page_free_count();

    require(as_create(NULL) == -EINVAL,
            "as_create NULL output accepted");
    require(page_free_count() == before,
            "invalid create leaked pages");

    struct aspace *a = NULL;
    struct aspace *b = NULL;

    require(as_create(&a) == 0 && a != NULL,
            "first aspace creation failed");
    require(as_create(&b) == 0 && b != NULL,
            "second aspace creation failed");

    require(a != b && a->root != b->root &&
            a->trapframe != b->trapframe,
            "address spaces share private resources");

    check_trapframe(a);
    check_trapframe(b);

    a->trapframe->a0 = 0x1234;
    require(b->trapframe->a0 == 0,
            "trapframe isolation failed");

    as_destroy(a);
    as_destroy(b);
    as_destroy(NULL);

    require(page_free_count() == before,
            "aspace teardown leaked pages");

    for (unsigned i = 0; i < 32; ++i) {
        struct aspace *as = NULL;
        require(as_create(&as) == 0,
                "repeated aspace creation failed");
        as_destroy(as);
    }

    require(page_free_count() == before,
            "repeated aspace teardown leaked pages");

    uart_puts("Address space lifecycle selftest: OK\n");
}
