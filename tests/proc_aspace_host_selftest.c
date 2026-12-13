#include <stdio.h>
#include <stdint.h>

#include <kernel/proc.h>
#include <kernel/mm.h>
#include <uapi/errno.h>

#include "../kernel/proc_internal.h"

struct aspace *host_test_aspace_create(void);
unsigned host_test_aspace_destroy_count(void);

static void require(int ok, const char *message)
{
    if (!ok) {
        fprintf(stderr, "FAIL: %s\n", message);
        __builtin_trap();
    }
}

int main(void)
{
    struct proc *p = NULL;
    struct proc *other = NULL;
    page_init(0);
    proc_init();

    require(proc_reserve_slot(&p) == 0 && p != NULL, "reserve first embryo");
    require(proc_reserve_slot(&other) == 0 && other != NULL, "reserve second embryo");
    struct aspace *as = host_test_aspace_create();

    require(proc_bind_aspace(NULL, as) == -EINVAL, "reject null proc");
    require(proc_bind_aspace(p, NULL) == -EINVAL, "reject null aspace");
    require(proc_bind_aspace(p, (struct aspace *)(uintptr_t)1) == -EINVAL,
            "reject aspace without public trapframe");
    require(proc_aspace(p) == NULL && proc_trapframe(p) == NULL,
            "failed bind preserves PCB");
    require(host_test_aspace_destroy_count() == 0,
            "failed bind leaves caller ownership intact");

    require(proc_bind_aspace(p, as) == 0, "bind valid aspace");
    require(proc_aspace(p) == as, "proc_aspace returns owned object");
    require(proc_trapframe(p) != NULL, "proc_trapframe returns borrowed object");
    require(proc_trapframe(p) == as_trapframe(as),
            "accessors return matching pair");
    require(proc_bind_aspace(p, as) == -EBUSY, "reject duplicate binding");
    require(proc_bind_aspace(other, as) == -EBUSY,
            "reject a second process owning the same aspace");
    require(proc_aspace(other) == NULL && proc_trapframe(other) == NULL,
            "duplicate ownership failure preserves second PCB");

    p->state = RUNNING;
    require(proc_unbind_aspace(p) == -EBUSY,
            "do not destroy an active process address space");
    require(proc_aspace(p) == as && proc_trapframe(p) == as_trapframe(as) &&
            host_test_aspace_destroy_count() == 0,
            "active-process rejection preserves ownership");
    p->state = EMBRYO;

    require(proc_unbind_aspace(p) == 0, "unbind address space");
    require(proc_aspace(p) == NULL && proc_trapframe(p) == NULL,
            "unbind clears both accessors");
    require(host_test_aspace_destroy_count() == 1,
            "unbind destroys owned address space exactly once");
    require(proc_unbind_aspace(p) == 0 &&
            host_test_aspace_destroy_count() == 1,
            "repeated unbind is harmless");

    proc_release_slot(other);
    proc_release_slot(p);
    require(page_free_count() == NPROC + 2,
            "release returns the kernel stack page");
    puts("PROC_ASPACE_BINDING_HOST_SELFTEST: PASS");
    return 0;
}
