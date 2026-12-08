#include <stddef.h>
#include <stdint.h>
#include <uapi/errno.h>
#include <kernel/panic.h>
#include "aspace_internal.h"

int as_create(struct aspace **out)
{
    if (out == NULL)
        return -EINVAL;
    *out = NULL;

    struct aspace *as = page_alloc();
    if (as == NULL)
        return -ENOMEM;

    as->root = pt_create();
    if (as->root == NULL) {
        page_free(as);
        return -ENOMEM;
    }

    as->trapframe = page_alloc();
    if (as->trapframe == NULL) {
        pt_destroy(as->root);
        page_free(as);
        return -ENOMEM;
    }

    /*
     * Supervisor-only trapframe mapping: no PT_U.
     * Trampoline code mapping will be added with the trap return path.
     */
    int result = pt_map(as->root, AS_TRAPFRAME,
                        (uintptr_t)as->trapframe, PT_R | PT_W);
    if (result != 0) {
        page_free(as->trapframe);
        pt_destroy(as->root);
        page_free(as);
        return result;
    }

    *out = as;
    return 0;
}

void as_destroy(struct aspace *as)
{
    if (as == NULL)
        return;

    /*
     * Current milestone contains only the trapframe mapping.
     * Extend teardown before adding user mappings.
     * Never call while this address space is active in satp.
     */
    if (pt_unmap(as->root, AS_TRAPFRAME) != 0)
        panic("as_destroy missing trapframe");

    page_free(as->trapframe);
    pt_destroy(as->root);
    page_free(as);
}

uint64_t as_satp(const struct aspace *as)
{
    /* ASID=0, MODE=Sv39. This function does not write the CSR. */
    return (8UL << 60) | ((uintptr_t)as->root >> 12);
}
