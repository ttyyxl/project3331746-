/*
 * Link-only stubs for B scheduler/ABI target tests.
 *
 * These tests use B's opaque-aspace test doubles and do not execute Fork,
 * Wait, or user-mode return.  This file must never be linked into production.
 * Real as_clone/copyout and arch_user_return come from A's production objects.
 */
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <kernel/panic.h>
#include <kernel/uaccess.h>
#include <uapi/errno.h>

int as_clone(struct aspace *src, struct aspace **out)
{
    (void)src;
    if (out != NULL)
        *out = NULL;
    return -ENOSYS;
}

int copyout(struct aspace *as, uint64_t dst, const void *src, size_t len)
{
    (void)as;
    (void)dst;
    (void)src;
    (void)len;
    return -EFAULT;
}

_Noreturn void arch_user_return(struct proc *p)
{
    (void)p;
    panic("target-test stub arch_user_return must not execute");
}
